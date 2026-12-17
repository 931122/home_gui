#include "modules/video/backends/libavvideobackend.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QImage>
#include <QMutexLocker>
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HOME_GUI_HAS_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioSink>
#include <QIODevice>
#include <QMediaDevices>
#endif

#if defined(HOME_GUI_HAS_FFMPEG)
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libswscale/swscale.h>
}

#if defined(Q_OS_ANDROID)
#include <QtCore/QJniEnvironment>
extern "C" {
#include <libavcodec/jni.h>
}
#endif

namespace {

QString avErrorToString(int errorCode)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(errorCode, buffer, sizeof(buffer));
    return QString::fromLocal8Bit(buffer);
}

int decodeInterruptCallback(void *opaque)
{
    LibavDecodeThread *thread = static_cast<LibavDecodeThread *>(opaque);
    return thread && thread->stopRequested() ? 1 : 0;
}

bool isVideoKeyframePacket(const AVPacket *pkt, AVCodecID codecId)
{
    if (!pkt || !pkt->data || pkt->size <= 0) {
        return false;
    }
    if (pkt->flags & AV_PKT_FLAG_KEY) {
        return true;
    }
    if (codecId != AV_CODEC_ID_HEVC && codecId != AV_CODEC_ID_H264) {
        return false;
    }
    const int scanLimit = qMin(pkt->size - 5, 128);
    for (int i = 0; i <= scanLimit; ++i) {
        int nalOffset = -1;
        if (pkt->data[i] == 0 && pkt->data[i + 1] == 0) {
            if (pkt->data[i + 2] == 1) {
                nalOffset = i + 3;
            } else if (pkt->data[i + 2] == 0 && pkt->data[i + 3] == 1) {
                nalOffset = i + 4;
            }
        }
        if (nalOffset < 0 || nalOffset >= pkt->size) {
            continue;
        }
        if (codecId == AV_CODEC_ID_HEVC) {
            const int nalType = (pkt->data[nalOffset] >> 1) & 0x3F;
            // BLA/IDR/CRA IRAP NAL units (16..21)
            if (nalType >= 16 && nalType <= 21) {
                return true;
            }
        } else if (codecId == AV_CODEC_ID_H264) {
            const int nalType = pkt->data[nalOffset] & 0x1F;
            if (nalType == 5) {
                return true;
            }
        }
    }
    return false;
}

int audioCodecParChannels(const AVCodecParameters *par)
{
    if (!par) {
        return 0;
    }
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
    return par->ch_layout.nb_channels;
#else
    return par->channels;
#endif
}

int audioFrameChannels(const AVFrame *f)
{
    if (!f) {
        return 0;
    }
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
    return f->ch_layout.nb_channels;
#else
    return f->channels;
#endif
}

// 内置 ITU-T G.711 A-law / u-law 解码兜底（兼容裁剪版 FFmpeg 未编入 pcm_alaw/pcm_mulaw 的嵌入式平台）
int16_t decodeAlawByte(uint8_t alaw)
{
    alaw ^= 0x55;
    int t = (alaw & 0x0F) << 4;
    const int seg = (alaw & 0x70) >> 4;
    switch (seg) {
    case 0: t += 8; break;
    case 1: t += 0x108; break;
    default: t += 0x108; t <<= (seg - 1); break;
    }
    return static_cast<int16_t>((alaw & 0x80) ? t : -t);
}

int16_t decodeUlawByte(uint8_t ulaw)
{
    ulaw = static_cast<uint8_t>(~ulaw);
    int t = ((ulaw & 0x0F) << 3) + 0x84;
    t <<= ((ulaw & 0x70) >> 4);
    return static_cast<int16_t>((ulaw & 0x80) ? (0x84 - t) : (t - 0x84));
}

int16_t floatToS16(double v)
{
    const double clamped = std::clamp(v, -1.0, 1.0);
    return static_cast<int16_t>(std::lrint(clamped * 32767.0));
}

// 零外部依赖（不依赖 libswresample）将任意 FFmpeg AVSampleFormat 转为交错 Int16 PCM，确保全平台编译与运行兼容
QByteArray convertAvFrameToS16Interleaved(const AVFrame *audioFrame, int &outRate, int &outChannels)
{
    if (!audioFrame || audioFrame->nb_samples <= 0) {
        return QByteArray();
    }
    const int srcChannels = audioFrameChannels(audioFrame);
    const int nbSamples = audioFrame->nb_samples;
    if (srcChannels <= 0 || nbSamples <= 0) {
        return QByteArray();
    }
    outRate = audioFrame->sample_rate;
    outChannels = (srcChannels >= 2) ? 2 : 1;

    QByteArray out(nbSamples * outChannels * static_cast<int>(sizeof(int16_t)), Qt::Uninitialized);
    auto *dst = reinterpret_cast<int16_t *>(out.data());
    const auto fmt = static_cast<AVSampleFormat>(audioFrame->format);

    auto readSampleS16 = [&](int ch, int i) -> int16_t {
        switch (fmt) {
        case AV_SAMPLE_FMT_U8:
            return static_cast<int16_t>((static_cast<int>(audioFrame->data[0][i * srcChannels + ch]) - 128) << 8);
        case AV_SAMPLE_FMT_U8P:
            return static_cast<int16_t>((static_cast<int>(audioFrame->extended_data[ch][i]) - 128) << 8);
        case AV_SAMPLE_FMT_S16:
            return reinterpret_cast<const int16_t *>(audioFrame->data[0])[i * srcChannels + ch];
        case AV_SAMPLE_FMT_S16P:
            return reinterpret_cast<const int16_t *>(audioFrame->extended_data[ch])[i];
        case AV_SAMPLE_FMT_S32:
            return static_cast<int16_t>(reinterpret_cast<const int32_t *>(audioFrame->data[0])[i * srcChannels + ch] >> 16);
        case AV_SAMPLE_FMT_S32P:
            return static_cast<int16_t>(reinterpret_cast<const int32_t *>(audioFrame->extended_data[ch])[i] >> 16);
        case AV_SAMPLE_FMT_FLT:
            return floatToS16(reinterpret_cast<const float *>(audioFrame->data[0])[i * srcChannels + ch]);
        case AV_SAMPLE_FMT_FLTP:
            return floatToS16(reinterpret_cast<const float *>(audioFrame->extended_data[ch])[i]);
        case AV_SAMPLE_FMT_DBL:
            return floatToS16(reinterpret_cast<const double *>(audioFrame->data[0])[i * srcChannels + ch]);
        case AV_SAMPLE_FMT_DBLP:
            return floatToS16(reinterpret_cast<const double *>(audioFrame->extended_data[ch])[i]);
        default:
            return 0;
        }
    };

    if (fmt == AV_SAMPLE_FMT_S16 && srcChannels == outChannels) {
        std::memcpy(dst, audioFrame->data[0], static_cast<size_t>(out.size()));
        return out;
    }

    for (int i = 0; i < nbSamples; ++i) {
        for (int ch = 0; ch < outChannels; ++ch) {
            dst[i * outChannels + ch] = readSampleS16(ch, i);
        }
    }
    return out;
}

#ifdef HOME_GUI_HAS_MULTIMEDIA
QByteArray resampleS16Interleaved(const QByteArray &inPcm, int inRate, int inCh, int outRate, int outCh)
{
    if (inPcm.isEmpty() || inRate <= 0 || inCh <= 0 || outRate <= 0 || outCh <= 0) {
        return QByteArray();
    }
    if (inRate == outRate && inCh == outCh) {
        return inPcm;
    }
    const int inFrames = inPcm.size() / (inCh * static_cast<int>(sizeof(int16_t)));
    if (inFrames <= 0) {
        return QByteArray();
    }
    const auto *src = reinterpret_cast<const int16_t *>(inPcm.constData());
    const int outFrames = qMax(1, static_cast<int>(std::llround(static_cast<double>(inFrames) * outRate / inRate)));
    QByteArray out(outFrames * outCh * static_cast<int>(sizeof(int16_t)), Qt::Uninitialized);
    auto *dst = reinterpret_cast<int16_t *>(out.data());

    const double step = static_cast<double>(inRate) / static_cast<double>(outRate);
    for (int i = 0; i < outFrames; ++i) {
        const double pos = i * step;
        const int idx0 = qBound(0, static_cast<int>(pos), inFrames - 1);
        const int idx1 = qMin(idx0 + 1, inFrames - 1);
        const double frac = pos - idx0;

        auto sampleAt = [&](int frameIdx, int ch) -> double {
            if (inCh == 1) {
                return static_cast<double>(src[frameIdx]);
            }
            if (outCh == 1) {
                return 0.5 * (static_cast<double>(src[frameIdx * inCh]) + static_cast<double>(src[frameIdx * inCh + 1]));
            }
            return static_cast<double>(src[frameIdx * inCh + qMin(ch, inCh - 1)]);
        };

        for (int ch = 0; ch < outCh; ++ch) {
            const double v = sampleAt(idx0, ch) * (1.0 - frac) + sampleAt(idx1, ch) * frac;
            dst[i * outCh + ch] = static_cast<int16_t>(std::clamp(std::lrint(v), -32768L, 32767L));
        }
    }
    return out;
}
#endif

}
#endif

LibavDecodeThread::LibavDecodeThread(QObject *parent)
    : QThread(parent)
{
#if defined(HOME_GUI_HAS_FFMPEG)
    static const bool logLevelInitialized = []() {
        av_log_set_level(AV_LOG_FATAL);
        return true;
    }();
    Q_UNUSED(logLevelInitialized)
#endif
}

void LibavDecodeThread::configure(const QUrl &source, const VideoConfig &config, const QSize &targetSize, bool networkOnline, bool startStandby, bool audioMuted)
{
    QMutexLocker locker(&m_mutex);
    m_source = source;
    m_config = config;
    m_targetSize = targetSize;
    m_targetWidth.store(targetSize.isValid() ? targetSize.width() : 0, std::memory_order_release);
    m_targetHeight.store(targetSize.isValid() ? targetSize.height() : 0, std::memory_order_release);
    m_networkOnline.store(networkOnline, std::memory_order_release);
    m_stopRequested.store(!networkOnline, std::memory_order_release);
    m_standby.store(startStandby, std::memory_order_release);
    m_promoteRequested.store(false, std::memory_order_release);
    m_audioMuted.store(audioMuted, std::memory_order_release);
    m_hasAudioStream.store(false, std::memory_order_release);
}

QUrl LibavDecodeThread::source() const
{
    QMutexLocker locker(&m_mutex);
    return m_source;
}

void LibavDecodeThread::setTargetSize(const QSize &targetSize)
{
    if (!targetSize.isValid() || targetSize.width() <= 0 || targetSize.height() <= 0) {
        return;
    }
    m_targetWidth.store(targetSize.width(), std::memory_order_release);
    m_targetHeight.store(targetSize.height(), std::memory_order_release);
}

void LibavDecodeThread::setStandby(bool standby)
{
    m_standby.store(standby, std::memory_order_release);
    if (!standby) {
        m_promoteRequested.store(true, std::memory_order_release);
    }
}

bool LibavDecodeThread::isStandby() const
{
    return m_standby.load(std::memory_order_acquire);
}

void LibavDecodeThread::setAudioMuted(bool muted)
{
    m_audioMuted.store(muted, std::memory_order_release);
}

bool LibavDecodeThread::isAudioMuted() const
{
    return m_audioMuted.load(std::memory_order_acquire);
}

bool LibavDecodeThread::hasAudioStream() const
{
    return m_hasAudioStream.load(std::memory_order_acquire);
}

void LibavDecodeThread::requestStop()
{
    m_stopRequested.store(true, std::memory_order_release);
}

void LibavDecodeThread::setNetworkOnline(bool online)
{
    m_networkOnline.store(online, std::memory_order_release);
    if (!online) {
        m_stopRequested.store(true, std::memory_order_release);
    }
}

bool LibavDecodeThread::stopRequested() const
{
    return m_stopRequested.load(std::memory_order_acquire)
        || !m_networkOnline.load(std::memory_order_acquire);
}

void LibavDecodeThread::run()
{
    bool retryable = false;
    if (!openStream(retryable)) {
        emit framePresentedChanged(false);
        emit finished(retryable);
    }
}

bool LibavDecodeThread::openStream(bool &retryable)
{
    retryable = false;
#if !defined(HOME_GUI_HAS_FFMPEG)
    emit statusTextChanged(tr("decoder unavailable"));
    emit errorTextChanged(tr("FFmpeg decoder not compiled in"));
    return false;
#else

    QUrl source;
    VideoConfig config;
    QSize targetSize;
    {
        QMutexLocker locker(&m_mutex);
        source = m_source;
        config = m_config;
        targetSize = m_targetSize;
        if (m_stopRequested.load(std::memory_order_acquire)) {
            return false;
        }
        if (!m_networkOnline.load(std::memory_order_acquire)) {
            emit statusTextChanged(tr("network offline"));
            return false;
        }
    }

    if (!source.isValid() || source.isEmpty()) {
        emit errorTextChanged(tr("Invalid video source"));
        return false;
    }

#if defined(HOME_GUI_HAS_FFMPEG) && defined(Q_OS_ANDROID)
    JavaVM *vm = QJniEnvironment::javaVM();
    if (vm) {
        av_jni_set_java_vm(vm, nullptr);
    }
#endif

    const QString decoderPreference = config.decoder.trimmed().toLower();
#if !defined(Q_OS_ANDROID)
    if (decoderPreference == QStringLiteral("hardware")) {
        emit errorTextChanged(tr("Hardware decoder is not available in libav backend on this platform"));
        emit statusTextChanged(tr("decoder unavailable"));
        emit decoderChanged(QStringLiteral("hardware"));
        return false;
    }
#endif

    emit statusTextChanged(tr("connecting"));
    emit errorTextChanged(QString());

    AVFormatContext *formatContext = avformat_alloc_context();
    AVCodecContext *codecContext = nullptr;
    AVCodecContext *audioCodecContext = nullptr;
    AVCodecContext *standbyThumbContext = nullptr;
    SwsContext *scaleContext = nullptr;
    SwsContext *standbyThumbScale = nullptr;
    AVFrame *frame = nullptr;
    AVFrame *catchupFrame = nullptr;
    AVFrame *audioFrame = nullptr;
    AVFrame *standbyThumbFrame = nullptr;
    AVPacket *packet = nullptr;
    QList<AVPacket *> gopPackets;
    QElapsedTimer standbyThumbTimer;
    bool standbyThumbDecodePending = false;
    int videoStreamIndex = -1;
    int audioStreamIndex = -1;
    AVStream *videoStream = nullptr;
    AVStream *audioStream = nullptr;
    bool audioUseBuiltinG711 = false;
    bool audioOpenAttempted = false;
    bool sdpHasVideoParams = false;
    bool presentedFrame = false;
    bool openOk = false;
    bool isHardware = false;
    int hwOpaqueFrameCount = 0;
    int hwStallPacketCount = 0;
    const AVCodec *codec = nullptr;
    QElapsedTimer frameThrottleTimer;
    qint64 lastFrameEmitMs = -1000;
#if defined(HOME_GUI_CROSS_COMPILE)
    const qint64 minFrameEmitIntervalMs = 75; // 嵌入式平台保留约 13~14fps，平衡流畅度与 CPU 负载
#else
    const qint64 minFrameEmitIntervalMs = 33; // 桌面/移动端支持最高 30fps，流畅呈现摄像头原生帧率
#endif

    if (!formatContext) {
        emit errorTextChanged(tr("Allocate format context failed"));
        return false;
    }
    formatContext->interrupt_callback.callback = decodeInterruptCallback;
    formatContext->interrupt_callback.opaque = this;

    AVDictionary *options = nullptr;
    av_dict_set(&options, "rtsp_transport", "tcp", 0);
    av_dict_set(&options, "timeout", "5000000", 0);         // 5秒网络超时 (FFmpeg 5+)
    av_dict_set(&options, "stimeout", "5000000", 0);        // 5秒网络超时 (FFmpeg 4 兼容)
    av_dict_set(&options, "probesize", "65536", 0);         // 64KB 快速探测（仅在 SDP 未给出参数时使用）
    av_dict_set(&options, "analyzeduration", "300000", 0);  // 300ms 探测上限，避免吞掉首帧 IDR
    av_dict_set(&options, "fflags", "nobuffer", 0);         // 禁用队列缓冲
    av_dict_set(&options, "flags", "low_delay", 0);         // 低延迟解码标志
    av_dict_set(&options, "max_delay", "200000", 0);        // 200ms 最大延迟
    av_dict_set(&options, "buffer_size", "524288", 0);      // 512KB 接收缓冲，杜绝积压
    av_dict_set(&options, "reorder_queue_size", "8", 0);

    formatContext->probesize = 65536;
    formatContext->max_analyze_duration = 300000;
    formatContext->flags |= AVFMT_FLAG_NOBUFFER;

    QElapsedTimer streamConnectTimer;
    streamConnectTimer.start();

    qInfo() << "[VideoDecoder] Connecting to stream:" << source.toDisplayString(QUrl::RemovePassword);
    const QByteArray sourceUtf8 = source.toString().toUtf8();
    int result = avformat_open_input(&formatContext, sourceUtf8.constData(), nullptr, &options);
    av_dict_free(&options);
    if (result < 0) {
        qWarning() << "[VideoDecoder] Open stream failed:" << avErrorToString(result) << source.toDisplayString(QUrl::RemovePassword);
        emit errorTextChanged(tr("Open stream failed: %1").arg(avErrorToString(result)));
        retryable = true;
        goto cleanup;
    }

    // 保留视频流并记录音轨索引；探测阶段以及静音/待机态默认丢弃音频包，保证切流零开销
    sdpHasVideoParams = false;
    for (unsigned int i = 0; i < formatContext->nb_streams; ++i) {
        AVStream *st = formatContext->streams[i];
        if (st && st->codecpar && st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            if (videoStreamIndex < 0) {
                videoStreamIndex = static_cast<int>(i);
            }
            if (st->codecpar->codec_id != AV_CODEC_ID_NONE && st->codecpar->extradata_size > 0) {
                sdpHasVideoParams = true;
            }
        } else if (st && st->codecpar && st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            if (audioStreamIndex < 0) {
                audioStreamIndex = static_cast<int>(i);
            }
            st->discard = AVDISCARD_ALL;
        } else if (st) {
            st->discard = AVDISCARD_ALL;
        }
    }

    // RTSP SDP 若已包含完整视频编码参数（SPS/PPS/VPS extradata），直接跳过 avformat_find_stream_info，
    // 省去 1~1.6 秒探测耗时并避免探测阶段吞掉摄像头首帧 IDR 关键帧。
    if (!sdpHasVideoParams) {
        result = avformat_find_stream_info(formatContext, nullptr);
        if (result < 0) {
            qWarning() << "[VideoDecoder] Read stream info failed:" << avErrorToString(result);
            emit errorTextChanged(tr("Read stream info failed: %1").arg(avErrorToString(result)));
            retryable = true;
            goto cleanup;
        }
        videoStreamIndex = av_find_best_stream(formatContext, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (audioStreamIndex < 0) {
            audioStreamIndex = av_find_best_stream(formatContext, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        }
    }

    if (videoStreamIndex < 0) {
        qWarning() << "[VideoDecoder] No video stream found:" << avErrorToString(videoStreamIndex);
        emit errorTextChanged(tr("No video stream found: %1").arg(avErrorToString(videoStreamIndex)));
        goto cleanup;
    }

    videoStream = formatContext->streams[videoStreamIndex];
    if (audioStreamIndex >= 0 && audioStreamIndex < static_cast<int>(formatContext->nb_streams)) {
        audioStream = formatContext->streams[audioStreamIndex];
    }
#ifdef HOME_GUI_HAS_MULTIMEDIA
    m_hasAudioStream.store(audioStream != nullptr, std::memory_order_release);
    if (!isStandby()) {
        emit hasAudioChanged(audioStream != nullptr);
    }
#else
    m_hasAudioStream.store(false, std::memory_order_release);
#endif
    frame = av_frame_alloc();
    catchupFrame = av_frame_alloc();
    audioFrame = av_frame_alloc();
    standbyThumbFrame = av_frame_alloc();
    packet = av_packet_alloc();
    if (!frame || !catchupFrame || !audioFrame || !standbyThumbFrame || !packet) {
        emit errorTextChanged(tr("Allocate frame buffers failed"));
        goto cleanup;
    }

    openOk = true;
    if (!isStandby()) {
        emit statusTextChanged(tr("buffering"));
    }
    frameThrottleTimer.start();

    {
    auto clearGopBuffer = [&]() {
        for (AVPacket *p : gopPackets) {
            av_packet_free(&p);
        }
        gopPackets.clear();
    };

    auto recordGopPacket = [&](const AVPacket *pkt) {
        if (!pkt || !videoStream || !videoStream->codecpar) {
            return;
        }
        if (isVideoKeyframePacket(pkt, videoStream->codecpar->codec_id)) {
            clearGopBuffer();
            if (AVPacket *cloned = av_packet_clone(pkt)) {
                gopPackets.append(cloned);
            }
        } else if (!gopPackets.isEmpty() && gopPackets.size() < 150) {
            if (AVPacket *cloned = av_packet_clone(pkt)) {
                gopPackets.append(cloned);
            }
        }
    };

    auto closeAudioDecoder = [&]() {
        if (audioCodecContext) {
            avcodec_free_context(&audioCodecContext);
        }
        audioUseBuiltinG711 = false;
        audioOpenAttempted = false;
        if (audioStream) {
            audioStream->discard = AVDISCARD_ALL;
        }
    };

    auto ensureAudioDecoderOpen = [&]() {
#ifdef HOME_GUI_HAS_MULTIMEDIA
        if (!audioStream || !audioStream->codecpar) {
            return;
        }
        if (isStandby() || isAudioMuted()) {
            if (audioCodecContext || audioUseBuiltinG711 || audioStream->discard != AVDISCARD_ALL) {
                closeAudioDecoder();
            }
            return;
        }
        audioStream->discard = AVDISCARD_DEFAULT;
        if (audioCodecContext || audioUseBuiltinG711 || audioOpenAttempted) {
            return;
        }
        audioOpenAttempted = true;
        const AVCodecID cid = audioStream->codecpar->codec_id;
        const AVCodec *aCodec = avcodec_find_decoder(cid);
        if (aCodec) {
            AVCodecContext *acc = avcodec_alloc_context3(aCodec);
            if (acc && avcodec_parameters_to_context(acc, audioStream->codecpar) >= 0
                && avcodec_open2(acc, aCodec, nullptr) >= 0) {
                audioCodecContext = acc;
                qInfo() << "[VideoDecoder] Audio decoder opened:" << aCodec->name
                        << "rate:" << acc->sample_rate
                        << "channels:" << audioCodecParChannels(audioStream->codecpar);
                return;
            }
            if (acc) {
                avcodec_free_context(&acc);
            }
        }
        if (cid == AV_CODEC_ID_PCM_ALAW || cid == AV_CODEC_ID_PCM_MULAW) {
            audioUseBuiltinG711 = true;
            qInfo() << "[VideoDecoder] Using built-in G.711 audio fallback decoder for codec:" << cid;
        } else {
            qWarning() << "[VideoDecoder] No audio decoder available for codec:" << cid;
        }
#endif
    };

    auto decodeAudioPacket = [&](const AVPacket *pkt) {
#ifdef HOME_GUI_HAS_MULTIMEDIA
        if (!pkt || !audioStream || !audioStream->codecpar || isStandby() || isAudioMuted()) {
            return;
        }
        ensureAudioDecoderOpen();
        if (audioUseBuiltinG711) {
            if (!pkt->data || pkt->size <= 0) {
                return;
            }
            const bool isAlaw = (audioStream->codecpar->codec_id == AV_CODEC_ID_PCM_ALAW);
            const int rate = audioStream->codecpar->sample_rate > 0 ? audioStream->codecpar->sample_rate : 8000;
            const int ch = audioCodecParChannels(audioStream->codecpar) > 0 ? audioCodecParChannels(audioStream->codecpar) : 1;
            QByteArray pcm(pkt->size * static_cast<int>(sizeof(int16_t)), Qt::Uninitialized);
            auto *dst = reinterpret_cast<int16_t *>(pcm.data());
            for (int i = 0; i < pkt->size; ++i) {
                dst[i] = isAlaw ? decodeAlawByte(pkt->data[i]) : decodeUlawByte(pkt->data[i]);
            }
            emit audioPcmReady(pcm, rate, ch);
            return;
        }
        if (!audioCodecContext) {
            return;
        }
        if (avcodec_send_packet(audioCodecContext, pkt) < 0) {
            return;
        }
        while (avcodec_receive_frame(audioCodecContext, audioFrame) == 0) {
            int rate = 0;
            int ch = 0;
            QByteArray pcm = convertAvFrameToS16Interleaved(audioFrame, rate, ch);
            if (rate <= 0) {
                rate = audioCodecContext->sample_rate > 0 ? audioCodecContext->sample_rate : 8000;
            }
            if (ch <= 0) {
                ch = audioCodecParChannels(audioStream->codecpar) > 0 ? audioCodecParChannels(audioStream->codecpar) : 1;
            }
            av_frame_unref(audioFrame);
            if (!pcm.isEmpty() && !isStandby() && !isAudioMuted()) {
                emit audioPcmReady(pcm, rate, ch);
            }
        }
#else
        Q_UNUSED(pkt);
#endif
    };

    auto closeDecoder = [&]() {
        closeAudioDecoder();
        if (codecContext) {
            avcodec_free_context(&codecContext);
        }
        if (scaleContext) {
            sws_freeContext(scaleContext);
            scaleContext = nullptr;
        }
        codec = nullptr;
        isHardware = false;
        hwOpaqueFrameCount = 0;
        hwStallPacketCount = 0;
    };

    auto openDecoder = [&]() -> bool {
        closeDecoder();
        codec = nullptr;
        isHardware = false;

#if defined(Q_OS_ANDROID)
        if (decoderPreference != QStringLiteral("software") && decoderPreference != QStringLiteral("cpu")) {
            JavaVM *vm = QJniEnvironment::javaVM();
            if (vm) {
                av_jni_set_java_vm(vm, nullptr);
            }
            if (videoStream->codecpar->codec_id == AV_CODEC_ID_H264) {
                codec = avcodec_find_decoder_by_name("h264_mediacodec");
            } else if (videoStream->codecpar->codec_id == AV_CODEC_ID_HEVC) {
                codec = avcodec_find_decoder_by_name("hevc_mediacodec");
            }
            if (codec) {
                isHardware = true;
                qInfo() << "[VideoDecoder] Attempting MediaCodec hardware decoder:" << codec->name;
            }
        }
#endif

        if (!codec) {
            codec = avcodec_find_decoder(videoStream->codecpar->codec_id);
            isHardware = false;
        }
        if (!codec) {
            emit errorTextChanged(tr("No decoder found for codec %1").arg(videoStream->codecpar->codec_id));
            return false;
        }

        codecContext = avcodec_alloc_context3(codec);
        if (!codecContext) {
            emit errorTextChanged(tr("Allocate decoder context failed"));
            return false;
        }

        int openRes = avcodec_parameters_to_context(codecContext, videoStream->codecpar);
        if (openRes < 0) {
            emit errorTextChanged(tr("Copy codec parameters failed: %1").arg(avErrorToString(openRes)));
            closeDecoder();
            return false;
        }

        if (isHardware) {
            codecContext->thread_count = 1;
        } else {
            codecContext->flags |= AV_CODEC_FLAG_LOW_DELAY;
            if (videoStream->codecpar->width > 0 && videoStream->codecpar->width <= 2560) {
                // 2.5K 及以下使用 slice 线程，0 帧流水线缓冲延迟，首帧立即可出
                codecContext->thread_count = qBound(2, QThread::idealThreadCount() / 2, 4);
                codecContext->thread_type = FF_THREAD_SLICE;
            } else {
                // 4K 或未知分辨率使用 2 线程帧并行（仅 1 帧延迟），兼顾首帧速度与高分辨率流畅度
                codecContext->thread_count = 2;
                codecContext->thread_type = FF_THREAD_FRAME;
            }
#if defined(HOME_GUI_CROSS_COMPILE)
            codecContext->flags2 |= AV_CODEC_FLAG2_FAST;
#endif
        }

        openRes = avcodec_open2(codecContext, codec, nullptr);

#if defined(Q_OS_ANDROID)
        if (openRes < 0 && isHardware) {
            qWarning() << "[VideoDecoder] MediaCodec hardware decoder open failed, falling back to software decoder:" << avErrorToString(openRes);
            avcodec_free_context(&codecContext);
            codec = avcodec_find_decoder(videoStream->codecpar->codec_id);
            isHardware = false;
            if (codec) {
                codecContext = avcodec_alloc_context3(codec);
                if (codecContext && avcodec_parameters_to_context(codecContext, videoStream->codecpar) >= 0) {
                    codecContext->thread_count = qBound(2, QThread::idealThreadCount() / 2, 4);
                    codecContext->thread_type = FF_THREAD_FRAME;
                    codecContext->flags2 |= AV_CODEC_FLAG2_FAST;
                    openRes = avcodec_open2(codecContext, codec, nullptr);
                }
            }
        }
#endif

        if (openRes < 0) {
            emit errorTextChanged(tr("Open decoder failed: %1").arg(avErrorToString(openRes)));
            closeDecoder();
            return false;
        }

        emit decoderChanged(isHardware ? QStringLiteral("hardware (mediacodec)") : QStringLiteral("software"));
        qInfo() << "[VideoDecoder] Video decoder successfully opened:" << codec->name
                << (isHardware ? "[Hardware Accelerated: Qualcomm Snapdragon / MediaTek Dimensity VPU]" : "[Software: ARM NEON]");
        return true;
    };

    auto switchToSoftwareDecoder = [&]() -> bool {
        avcodec_free_context(&codecContext);
        codec = avcodec_find_decoder(videoStream->codecpar->codec_id);
        isHardware = false;
        if (!codec) {
            return false;
        }
        codecContext = avcodec_alloc_context3(codec);
        if (!codecContext) {
            return false;
        }
        if (avcodec_parameters_to_context(codecContext, videoStream->codecpar) < 0) {
            avcodec_free_context(&codecContext);
            return false;
        }
        codecContext->thread_count = qBound(2, QThread::idealThreadCount() / 2, 4);
        codecContext->thread_type = FF_THREAD_FRAME;
        codecContext->flags2 |= AV_CODEC_FLAG2_FAST;
        if (avcodec_open2(codecContext, codec, nullptr) < 0) {
            avcodec_free_context(&codecContext);
            return false;
        }
        emit decoderChanged(QStringLiteral("software"));
        qInfo() << "[VideoDecoder] Fallback to Software Decoder successful:" << codec->name;
        return true;
    };

    auto renderAndEmitFrame = [&](AVFrame *srcFrame, bool bypassThrottle) {
        if (!srcFrame || srcFrame->width <= 0 || srcFrame->height <= 0 || srcFrame->format < 0) {
            return;
        }
        const qint64 nowMs = frameThrottleTimer.elapsed();
        if (!bypassThrottle && presentedFrame && nowMs - lastFrameEmitMs < minFrameEmitIntervalMs) {
            return;
        }

        int outputWidth = srcFrame->width;
        int outputHeight = srcFrame->height;
#if defined(HOME_GUI_CROSS_COMPILE)
        const int platformMaxW = 960;
        const int platformMaxH = 540;
        const int swsFlags = SWS_FAST_BILINEAR;
#elif defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
        const int platformMaxW = 1920;
        const int platformMaxH = 1080;
        const int swsFlags = SWS_FAST_BILINEAR;
#else
        const int platformMaxW = 2560;
        const int platformMaxH = 1440;
        const int swsFlags = SWS_BILINEAR;
#endif
        const int liveTargetW = m_targetWidth.load(std::memory_order_acquire);
        const int liveTargetH = m_targetHeight.load(std::memory_order_acquire);
        int maxTargetW = platformMaxW;
        int maxTargetH = platformMaxH;
        if (liveTargetW > 0 && liveTargetH > 0) {
            maxTargetW = qBound(320, liveTargetW, platformMaxW);
            maxTargetH = qBound(180, liveTargetH, platformMaxH);
        } else if (targetSize.isValid() && targetSize.width() > 0 && targetSize.height() > 0) {
            maxTargetW = qBound(320, targetSize.width(), platformMaxW);
            maxTargetH = qBound(180, targetSize.height(), platformMaxH);
        }
        if (outputWidth > maxTargetW || outputHeight > maxTargetH) {
            const double scale = qMin(static_cast<double>(maxTargetW) / outputWidth,
                                      static_cast<double>(maxTargetH) / outputHeight);
            outputWidth = static_cast<int>(std::round(outputWidth * scale));
            outputHeight = static_cast<int>(std::round(outputHeight * scale));
        }
        outputWidth = (outputWidth + 1) & ~1;
        outputHeight = (outputHeight + 1) & ~1;

        scaleContext = sws_getCachedContext(scaleContext,
                                            srcFrame->width,
                                            srcFrame->height,
                                            static_cast<AVPixelFormat>(srcFrame->format),
                                            outputWidth,
                                            outputHeight,
                                            AV_PIX_FMT_RGBA,
                                            swsFlags,
                                            nullptr,
                                            nullptr,
                                            nullptr);
        if (!scaleContext) {
            static int scalerFailCount = 0;
            if (++scalerFailCount <= 5) {
                qWarning() << "[VideoDecoder] Create scaler failed for format:" << srcFrame->format
                           << "w:" << srcFrame->width << "h:" << srcFrame->height;
            }
            return;
        }

        QImage image(outputWidth, outputHeight, QImage::Format_RGBA8888);
        uint8_t *dstData[4] = { image.bits(), nullptr, nullptr, nullptr };
        int dstLinesize[4] = { static_cast<int>(image.bytesPerLine()), 0, 0, 0 };

        QElapsedTimer swsTimer;
        swsTimer.start();
        sws_scale(scaleContext,
                  srcFrame->data,
                  srcFrame->linesize,
                  0,
                  srcFrame->height,
                  dstData,
                  dstLinesize);
        const qint64 swsElapsedUs = swsTimer.nsecsElapsed() / 1000;

        if (!presentedFrame) {
            presentedFrame = true;
            emit framePresentedChanged(true);
            emit statusTextChanged(tr("playing"));
            const char *pixFmtName = av_get_pix_fmt_name(static_cast<AVPixelFormat>(srcFrame->format));
            qInfo().nospace() << "[VideoDecoder] >>> FIRST VIDEO FRAME RENDERED <<<"
                              << " TimeToFirstFrame=" << streamConnectTimer.elapsed() << "ms"
                              << ", Decoder=" << (codec ? codec->name : "unknown")
                              << " (" << (isHardware ? "Qualcomm/MediaTek Hardware MediaCodec VPU" : "CPU Software NEON") << ")"
                              << ", PixelFormat=" << (pixFmtName ? pixFmtName : "unknown")
                              << ", VideoSize=" << srcFrame->width << "x" << srcFrame->height
                              << ", ScalerTarget=" << outputWidth << "x" << outputHeight
                              << ", swsScaleCost=" << swsElapsedUs << "us";
        } else {
            static int perfStatCounter = 0;
            if (++perfStatCounter >= 150) {
                perfStatCounter = 0;
                qInfo().nospace() << "[VideoDecoder] Pipeline perf: swsScaleCost=" << swsElapsedUs
                                  << "us (" << (swsElapsedUs / 1000.0) << "ms)"
                                  << ", targetSize=" << outputWidth << "x" << outputHeight;
            }
        }
        emit frameReady(image);
        emit errorTextChanged(QString());
        lastFrameEmitMs = nowMs;
        hwOpaqueFrameCount = 0;
    };

    auto emitStandbyThumbnail = [&](const AVPacket *pkt) {
        if (!pkt || !videoStream || !videoStream->codecpar || !standbyThumbFrame) {
            return;
        }
        const bool isKey = (pkt->flags & AV_PKT_FLAG_KEY) != 0;
        if (isKey) {
            const bool firstThumb = !standbyThumbTimer.isValid();
            if (firstThumb || standbyThumbTimer.elapsed() >= 2500) {
                standbyThumbDecodePending = true;
                if (standbyThumbContext) {
                    avcodec_flush_buffers(standbyThumbContext);
                }
            }
        }
        if (!standbyThumbDecodePending) {
            return;
        }
        if (!standbyThumbContext) {
            const AVCodec *thumbCodec = avcodec_find_decoder(videoStream->codecpar->codec_id);
            if (!thumbCodec) {
                standbyThumbDecodePending = false;
                return;
            }
            standbyThumbContext = avcodec_alloc_context3(thumbCodec);
            if (!standbyThumbContext
                || avcodec_parameters_to_context(standbyThumbContext, videoStream->codecpar) < 0) {
                avcodec_free_context(&standbyThumbContext);
                standbyThumbDecodePending = false;
                return;
            }
            standbyThumbContext->flags |= AV_CODEC_FLAG_LOW_DELAY;
            standbyThumbContext->thread_count = 1;
            if (avcodec_open2(standbyThumbContext, thumbCodec, nullptr) < 0) {
                avcodec_free_context(&standbyThumbContext);
                standbyThumbDecodePending = false;
                return;
            }
        }
        if (avcodec_send_packet(standbyThumbContext, pkt) >= 0) {
            if (avcodec_receive_frame(standbyThumbContext, standbyThumbFrame) == 0
                && standbyThumbFrame->width > 0
                && standbyThumbFrame->height > 0
                && standbyThumbFrame->format >= 0) {
                int thumbW = standbyThumbFrame->width;
                int thumbH = standbyThumbFrame->height;
                if (thumbW > 360 || thumbH > 204) {
                    const double scale = qMin(360.0 / thumbW, 204.0 / thumbH);
                    thumbW = qMax(2, static_cast<int>(std::round(thumbW * scale)) & ~1);
                    thumbH = qMax(2, static_cast<int>(std::round(thumbH * scale)) & ~1);
                }
                standbyThumbScale = sws_getCachedContext(standbyThumbScale,
                                                         standbyThumbFrame->width,
                                                         standbyThumbFrame->height,
                                                         static_cast<AVPixelFormat>(standbyThumbFrame->format),
                                                         thumbW,
                                                         thumbH,
                                                         AV_PIX_FMT_RGBA,
                                                         SWS_FAST_BILINEAR,
                                                         nullptr,
                                                         nullptr,
                                                         nullptr);
                if (standbyThumbScale) {
                    QImage thumb(thumbW, thumbH, QImage::Format_RGBA8888);
                    uint8_t *dstData[4] = { thumb.bits(), nullptr, nullptr, nullptr };
                    int dstLinesize[4] = { static_cast<int>(thumb.bytesPerLine()), 0, 0, 0 };
                    sws_scale(standbyThumbScale,
                              standbyThumbFrame->data,
                              standbyThumbFrame->linesize,
                              0,
                              standbyThumbFrame->height,
                              dstData,
                              dstLinesize);
                    emit standbyFrameReady(source.toString(), thumb);
                    standbyThumbTimer.restart();
                    standbyThumbDecodePending = false;
                    avcodec_flush_buffers(standbyThumbContext);
                }
                av_frame_unref(standbyThumbFrame);
            }
        }
    };

    if (!isStandby() && !openDecoder()) {
        goto cleanup;
    }

    int preKeyInvalidCount = 0;
    while (true) {
        if (stopRequested()) {
            break;
        }

        // 后台待机态（仅保活 GOP 并每 2.5s 解码 1 张关键帧缩略图供弹窗 0ms 预览）：
        if (isStandby()) {
            if (codecContext || audioCodecContext || audioUseBuiltinG711) {
                closeDecoder();
                presentedFrame = false;
            }
            result = av_read_frame(formatContext, packet);
            if (result < 0) {
                if (isStandby()) {
                    retryable = false;
                } else {
                    retryable = true;
                }
                break;
            }
            if (packet->stream_index == videoStreamIndex) {
                recordGopPacket(packet);
                emitStandbyThumbnail(packet);
            }
            av_packet_unref(packet);
            continue;
        }
        if (standbyThumbContext) {
            avcodec_free_context(&standbyThumbContext);
            standbyThumbDecodePending = false;
        }

        // 实时同步音频开关状态（静音时彻底关闭音频解码器并丢弃音轨包，零开销）
        ensureAudioDecoderOpen();

        // 从待机态唤醒切入前台：立即打开解码器并用已缓存的当前 GOP 首帧 IDR 实现毫秒级秒开。
        if (m_promoteRequested.exchange(false, std::memory_order_acq_rel) || !codecContext) {
            streamConnectTimer.restart();
            frameThrottleTimer.restart();
            lastFrameEmitMs = -1000;
            presentedFrame = false;
            preKeyInvalidCount = 0;
            if (!openDecoder()) {
                retryable = true;
                goto cleanup;
            }
            if (!gopPackets.isEmpty()) {
                bool hasLatestCatchup = false;
                for (int idx = 0; idx < gopPackets.size(); ++idx) {
                    if (stopRequested() || isStandby()) {
                        break;
                    }
                    AVPacket *gp = gopPackets.at(idx);
                    if (avcodec_send_packet(codecContext, gp) < 0) {
                        continue;
                    }
                    while (true) {
                        const int rcv = avcodec_receive_frame(codecContext, frame);
                        if (rcv == AVERROR(EAGAIN) || rcv == AVERROR_EOF || rcv < 0) {
                            break;
                        }
                        if (!presentedFrame) {
                            // 缓存的首个 IDR 立即出图（~25ms），后续追赶 P 帧跳过缩放仅保留最新帧
                            renderAndEmitFrame(frame, true);
                        } else {
                            av_frame_unref(catchupFrame);
                            av_frame_move_ref(catchupFrame, frame);
                            hasLatestCatchup = true;
                        }
                        av_frame_unref(frame);
                    }
                }
                if (hasLatestCatchup && !stopRequested() && !isStandby()) {
                    renderAndEmitFrame(catchupFrame, true);
                }
                av_frame_unref(catchupFrame);
            }
            if (stopRequested() || isStandby()) {
                continue;
            }
        }

        result = av_read_frame(formatContext, packet);
        if (result == AVERROR_EOF) {
            retryable = true;
            break;
        }
        if (result < 0) {
            emit errorTextChanged(tr("Read frame failed: %1").arg(avErrorToString(result)));
            retryable = true;
            break;
        }

        if (packet->stream_index == audioStreamIndex) {
            decodeAudioPacket(packet);
            av_packet_unref(packet);
            continue;
        }

        if (packet->stream_index != videoStreamIndex) {
            av_packet_unref(packet);
            continue;
        }

        // 零拷贝引用计数记录当前 GOP，便于快速切走又切回时同样毫秒级秒开。
        recordGopPacket(packet);

        result = avcodec_send_packet(codecContext, packet);
        av_packet_unref(packet);
        if (result < 0) {
            if (!presentedFrame && result == AVERROR_INVALIDDATA && ++preKeyInvalidCount <= 120) {
                continue;
            }
            qWarning() << "[VideoDecoder] Send packet failed:" << avErrorToString(result);
            emit errorTextChanged(tr("Send packet failed: %1").arg(avErrorToString(result)));
            retryable = true;
            break;
        }

        if (isHardware && !presentedFrame && ++hwStallPacketCount >= 25) {
            qWarning() << "[VideoDecoder] Hardware decoder stalled (no frames decoded after 25 packets), falling back to CPU software decoder";
            hwStallPacketCount = 0;
            if (!switchToSoftwareDecoder()) {
                emit errorTextChanged(tr("Software fallback decoder failed to open"));
                retryable = true;
                goto cleanup;
            }
            continue;
        }

        while (result >= 0) {
            result = avcodec_receive_frame(codecContext, frame);
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
                break;
            }
            if (result < 0) {
                emit errorTextChanged(tr("Decode frame failed: %1").arg(avErrorToString(result)));
                retryable = true;
                goto cleanup;
            }

            if (frame->width <= 0 || frame->height <= 0 || frame->format < 0) {
                av_frame_unref(frame);
                continue;
            }

            // 防御：若解码出纯硬件显存句柄（未附带 CPU 内存缓冲），不可直接送入 swscale
            if (frame->format == AV_PIX_FMT_MEDIACODEC) {
                hwOpaqueFrameCount++;
                av_frame_unref(frame);
                if (isHardware && hwOpaqueFrameCount >= 15) {
                    qWarning() << "[VideoDecoder] Hardware decoder only produces surface frames without memory buffer, falling back to CPU software decoder";
                    hwOpaqueFrameCount = 0;
                    if (!switchToSoftwareDecoder()) {
                        emit errorTextChanged(tr("Software fallback decoder failed to open"));
                        retryable = true;
                        goto cleanup;
                    }
                    break;
                }
                continue;
            }

            renderAndEmitFrame(frame, false);
            av_frame_unref(frame);
        }
    }
    }

cleanup:
    for (AVPacket *p : gopPackets) {
        av_packet_free(&p);
    }
    gopPackets.clear();

    if (!isStandby()) {
        if (!openOk && !retryable) {
            emit framePresentedChanged(false);
        } else if (!presentedFrame) {
            emit framePresentedChanged(false);
        }
    }

    if (packet) {
        av_packet_free(&packet);
    }
    if (audioFrame) {
        av_frame_free(&audioFrame);
    }
    if (catchupFrame) {
        av_frame_free(&catchupFrame);
    }
    if (standbyThumbFrame) {
        av_frame_free(&standbyThumbFrame);
    }
    if (frame) {
        av_frame_free(&frame);
    }
    if (standbyThumbScale) {
        sws_freeContext(standbyThumbScale);
    }
    if (scaleContext) {
        sws_freeContext(scaleContext);
    }
    if (standbyThumbContext) {
        avcodec_free_context(&standbyThumbContext);
    }
    if (audioCodecContext) {
        avcodec_free_context(&audioCodecContext);
    }
    if (codecContext) {
        avcodec_free_context(&codecContext);
    }
    if (formatContext) {
        avformat_close_input(&formatContext);
    }
    return false;
#endif
}

LibavVideoBackend::LibavVideoBackend(QObject *parent)
    : AbstractVideoBackend(parent)
{
}

LibavVideoBackend::~LibavVideoBackend()
{
    m_activePlaying = false;
    stopAudioOutput();
    retireCurrentThread();
    retireAllStandbyThreads();
    for (const QPointer<LibavDecodeThread> &thread : std::as_const(m_retiringThreads)) {
        if (!thread) {
            continue;
        }
        thread->disconnect(this);
        thread->requestStop();
        if (thread->isRunning() && !thread->wait(3000)) {
            qWarning() << "libav retiring decode thread did not stop in time during destruction";
            thread->wait();
        }
        delete thread.data();
    }
    m_retiringThreads.clear();
}

QString LibavVideoBackend::backendName() const
{
    return QStringLiteral("libav");
}

void LibavVideoBackend::connectActiveThread(LibavDecodeThread *thread)
{
    connect(thread, &LibavDecodeThread::frameReady,
            this, &AbstractVideoBackend::frameReady);
    connect(thread, &LibavDecodeThread::audioPcmReady,
            this, &LibavVideoBackend::handleAudioPcmReady);
    connect(thread, &LibavDecodeThread::hasAudioChanged,
            this, &AbstractVideoBackend::hasAudioChanged);
    connect(thread, &LibavDecodeThread::statusTextChanged,
            this, &AbstractVideoBackend::statusTextChanged);
    connect(thread, &LibavDecodeThread::errorTextChanged,
            this, &AbstractVideoBackend::errorTextChanged);
    connect(thread, &LibavDecodeThread::framePresentedChanged,
            this, &AbstractVideoBackend::framePresentedChanged);
    connect(thread, &LibavDecodeThread::finished,
            this, &AbstractVideoBackend::finished);
    connect(thread, &LibavDecodeThread::decoderChanged,
            this, &AbstractVideoBackend::decoderChanged);
}

void LibavVideoBackend::stopAudioOutput()
{
#ifdef HOME_GUI_HAS_MULTIMEDIA
    m_audioIo = nullptr;
    if (m_audioSink) {
        m_audioSink->stop();
        m_audioSink->deleteLater();
        m_audioSink = nullptr;
    }
    m_audioSinkFormat = QAudioFormat();
    m_audioSourceRate = 0;
    m_audioSourceChannels = 0;
#endif
}

void LibavVideoBackend::handleAudioPcmReady(const QByteArray &pcmData, int sampleRate, int channels)
{
#ifdef HOME_GUI_HAS_MULTIMEDIA
    if (m_audioMuted || !m_activePlaying || !m_networkOnline || pcmData.isEmpty() || sampleRate <= 0 || channels <= 0) {
        return;
    }

    if (!m_audioSink || !m_audioIo || m_audioSourceRate != sampleRate || m_audioSourceChannels != channels) {
        stopAudioOutput();

        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull()) {
            return;
        }

        QAudioFormat targetFmt;
        targetFmt.setSampleRate(sampleRate);
        targetFmt.setChannelCount(channels);
        targetFmt.setSampleFormat(QAudioFormat::Int16);

        if (!device.isFormatSupported(targetFmt)) {
            QAudioFormat fallback = device.preferredFormat();
            fallback.setSampleFormat(QAudioFormat::Int16);
            if (!device.isFormatSupported(fallback)) {
                fallback.setSampleRate(48000);
                fallback.setChannelCount(2);
                fallback.setSampleFormat(QAudioFormat::Int16);
            }
            if (!device.isFormatSupported(fallback)) {
                fallback.setSampleRate(44100);
                fallback.setChannelCount(2);
                fallback.setSampleFormat(QAudioFormat::Int16);
            }
            if (!device.isFormatSupported(fallback)) {
                qWarning() << "[LibavVideoBackend] Audio output device does not support Int16 PCM";
                return;
            }
            targetFmt = fallback;
        }

        m_audioSinkFormat = targetFmt;
        m_audioSourceRate = sampleRate;
        m_audioSourceChannels = channels;
        m_audioSink = new QAudioSink(device, targetFmt, this);
        m_audioSink->setVolume(1.0);
        // 控制约 160ms 的低延迟播放缓冲，避免音画漂移积压
        const int bytesPerSec = targetFmt.sampleRate() * targetFmt.channelCount() * static_cast<int>(sizeof(int16_t));
        m_audioSink->setBufferSize(qMax(4096, (bytesPerSec * 160) / 1000));
        m_audioIo = m_audioSink->start();
        if (!m_audioIo) {
            qWarning() << "[LibavVideoBackend] Failed to start QAudioSink";
            stopAudioOutput();
            return;
        }
        qInfo() << "[LibavVideoBackend] Started camera audio output: src=" << sampleRate << "Hz/" << channels
                << "ch -> sink=" << targetFmt.sampleRate() << "Hz/" << targetFmt.channelCount() << "ch";
    }

    QByteArray outPcm = resampleS16Interleaved(pcmData,
                                               sampleRate,
                                               channels,
                                               m_audioSinkFormat.sampleRate(),
                                               m_audioSinkFormat.channelCount());
    if (outPcm.isEmpty() || !m_audioIo || !m_audioSink) {
        return;
    }

    // 自适应音量增益 + 软限幅：提升摄像头拾音偏轻的下行音量，同时避免爆音
    const int outSamples = outPcm.size() / static_cast<int>(sizeof(int16_t));
    if (outSamples > 0) {
        auto *pcm = reinterpret_cast<int16_t *>(outPcm.data());
        int peak = 0;
        for (int i = 0; i < outSamples; ++i) {
            const int absVal = std::abs(static_cast<int>(pcm[i]));
            if (absVal > peak) {
                peak = absVal;
            }
        }
        if (peak > 160 && peak < 22000) {
            const double gain = qMin(2.4, 22000.0 / static_cast<double>(peak));
            for (int i = 0; i < outSamples; ++i) {
                double v = static_cast<double>(pcm[i]) * gain;
                if (v > 28000.0) {
                    v = 28000.0 + (v - 28000.0) / (1.0 + (v - 28000.0) / 4767.0);
                } else if (v < -28000.0) {
                    v = -28000.0 + (v + 28000.0) / (1.0 + (-v - 28000.0) / 4767.0);
                }
                pcm[i] = static_cast<int16_t>(std::clamp(std::lrint(v), -32768L, 32767L));
            }
        }
    }

    // 若缓冲区已满则丢弃多余片段，防止延迟越攒越大
    if (m_audioSink->bytesFree() >= outPcm.size()) {
        m_audioIo->write(outPcm);
    }
#else
    Q_UNUSED(pcmData);
    Q_UNUSED(sampleRate);
    Q_UNUSED(channels);
#endif
}

void LibavVideoBackend::retireThread(LibavDecodeThread *oldThread)
{
    if (!oldThread) {
        return;
    }
    oldThread->disconnect(this);
    oldThread->requestStop();

    if (oldThread->isRunning()) {
        if (!m_retiringThreads.contains(oldThread)) {
            m_retiringThreads.append(oldThread);
        }
        connect(oldThread, &QThread::finished, this, [this, oldThread]() {
            m_retiringThreads.removeAll(oldThread);
            oldThread->deleteLater();
        });
    } else {
        oldThread->deleteLater();
    }
}

void LibavVideoBackend::retireCurrentThread()
{
    if (!m_decodeThread) {
        return;
    }
    LibavDecodeThread *oldThread = m_decodeThread.data();
    m_decodeThread.clear();
    retireThread(oldThread);
}

void LibavVideoBackend::retireAllStandbyThreads()
{
    const auto threads = m_standbyThreads.values();
    m_standbyThreads.clear();
    for (const QPointer<LibavDecodeThread> &thread : threads) {
        retireThread(thread.data());
    }
}

void LibavVideoBackend::demoteCurrentThreadToStandby()
{
#if !defined(HOME_GUI_CROSS_COMPILE) && !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    if (!m_decodeThread || !m_decodeThread->isRunning()) {
        retireCurrentThread();
        return;
    }

    LibavDecodeThread *oldThread = m_decodeThread.data();
    m_decodeThread.clear();
    const QString key = oldThread->source().toString();
    if (key.isEmpty()) {
        retireThread(oldThread);
        return;
    }

    oldThread->disconnect(this);
    oldThread->setAudioMuted(true);
    oldThread->setStandby(true);

    if (m_standbyThreads.contains(key)) {
        retireThread(m_standbyThreads.take(key).data());
    }
    while (m_standbyThreads.size() >= 4) {
        const QString evictKey = m_standbyThreads.constBegin().key();
        retireThread(m_standbyThreads.take(evictKey).data());
    }

    m_standbyThreads.insert(key, oldThread);
    connect(oldThread, &LibavDecodeThread::standbyFrameReady,
            this, &AbstractVideoBackend::standbyFrameReady);
    connect(oldThread, &QThread::finished, this, [this, key, oldThread]() {
        if (m_standbyThreads.value(key) == oldThread) {
            m_standbyThreads.remove(key);
        }
        oldThread->deleteLater();
    });
#else
    retireCurrentThread();
#endif
}

void LibavVideoBackend::ensureStandbyThreads()
{
#if !defined(HOME_GUI_CROSS_COMPILE) && !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    if (!m_activePlaying || !m_networkOnline) {
        return;
    }
    const QString activeKey = m_decodeThread ? m_decodeThread->source().toString() : QString();
    for (const QUrl &url : std::as_const(m_standbySources)) {
        if (!url.isValid() || url.isEmpty()) {
            continue;
        }
        const QString key = url.toString();
        if (key == activeKey) {
            continue;
        }
        if (m_standbyThreads.contains(key) && m_standbyThreads.value(key) && m_standbyThreads.value(key)->isRunning()) {
            continue;
        }
        if (m_standbyThreads.size() >= 4) {
            break;
        }

        auto *standbyThread = new LibavDecodeThread();
        m_standbyThreads.insert(key, standbyThread);
        connect(standbyThread, &LibavDecodeThread::standbyFrameReady,
                this, &AbstractVideoBackend::standbyFrameReady);
        connect(standbyThread, &QThread::finished, this, [this, key, standbyThread]() {
            if (m_standbyThreads.value(key) == standbyThread) {
                m_standbyThreads.remove(key);
            }
            standbyThread->deleteLater();
        });
        standbyThread->configure(url, m_lastConfig, m_lastTargetSize, m_networkOnline, true, true);
        standbyThread->start();
    }
#endif
}

void LibavVideoBackend::start(const QUrl &source, const VideoConfig &config, const QSize &targetSize)
{
    m_activePlaying = true;
    m_lastConfig = config;
    m_lastTargetSize = targetSize;
    stopAudioOutput();

    const QString targetKey = source.toString();
    if (m_decodeThread && m_decodeThread->isRunning() && m_decodeThread->source().toString() != targetKey) {
        demoteCurrentThreadToStandby();
    } else {
        retireCurrentThread();
    }

#if !defined(HOME_GUI_CROSS_COMPILE) && !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    if (m_standbyThreads.contains(targetKey)) {
        QPointer<LibavDecodeThread> promoted = m_standbyThreads.take(targetKey);
        if (promoted && promoted->isRunning()) {
            promoted->disconnect(this);
            m_decodeThread = promoted;
            connectActiveThread(promoted.data());
            promoted->setTargetSize(targetSize);
            promoted->setAudioMuted(m_audioMuted);
            promoted->setStandby(false);
            emit hasAudioChanged(promoted->hasAudioStream());
            qInfo() << "[LibavVideoBackend::start] Promoted standby GOP stream for instant switch:"
                    << source.toDisplayString(QUrl::RemovePassword);
            ensureStandbyThreads();
            return;
        }
        retireThread(promoted.data());
    }
#endif

    emit hasAudioChanged(false);
    auto *thread = new LibavDecodeThread();
    m_decodeThread = thread;
    connectActiveThread(thread);
    thread->configure(source, config, targetSize, m_networkOnline, false, m_audioMuted);
    thread->start();
    ensureStandbyThreads();
}

void LibavVideoBackend::stop()
{
    m_activePlaying = false;
    stopAudioOutput();
    retireCurrentThread();
    retireAllStandbyThreads();
}

void LibavVideoBackend::setNetworkOnline(bool online)
{
    m_networkOnline = online;
    if (m_decodeThread) {
        m_decodeThread->setNetworkOnline(online);
    }
    if (!online) {
        stopAudioOutput();
        retireAllStandbyThreads();
    } else if (m_activePlaying) {
        ensureStandbyThreads();
    }
}

void LibavVideoBackend::setTargetSize(const QSize &targetSize)
{
    m_lastTargetSize = targetSize;
    if (m_decodeThread) {
        m_decodeThread->setTargetSize(targetSize);
    }
}

void LibavVideoBackend::setStandbySources(const QList<QUrl> &sources)
{
    m_standbySources = sources;
    if (m_activePlaying && m_networkOnline) {
        ensureStandbyThreads();
    }
}

void LibavVideoBackend::setAudioMuted(bool muted)
{
    if (m_audioMuted == muted) {
        return;
    }
    m_audioMuted = muted;
    if (m_audioMuted) {
        stopAudioOutput();
    }
    if (m_decodeThread) {
        m_decodeThread->setAudioMuted(m_audioMuted);
    }
}
