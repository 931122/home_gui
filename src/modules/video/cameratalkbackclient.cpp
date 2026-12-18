#include "modules/video/cameratalkbackclient.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QElapsedTimer>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QUrlQuery>
#include <QUuid>
#include <QWaitCondition>
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HOME_GUI_HAS_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libavutil/version.h>
}
#endif

#ifdef HOME_GUI_HAS_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSource>
#include <QIODevice>
#include <QMediaDevices>
#elif defined(Q_OS_ANDROID)
#include <aaudio/AAudio.h>
#elif defined(Q_OS_IOS)
#include "modules/video/talkbackaudio_ios.h"
#endif

class TalkbackMicHub
{
public:
    static TalkbackMicHub &instance()
    {
        static TalkbackMicHub s_hub;
        return s_hub;
    }

    bool subscribe(CameraTalkbackClient *client, int preferredRate, QString *errorOut)
    {
        if (!client) {
            return false;
        }

        {
            QMutexLocker locker(&m_mutex);
            if (!m_clients.contains(client)) {
                m_clients.append(client);
            }
            if (m_hardwareRunning) {
                return true;
            }
        }

        QString startErr;
        if (!startHardware(preferredRate, &startErr)) {
            QMutexLocker locker(&m_mutex);
            m_clients.removeAll(client);
            if (errorOut) {
                *errorOut = startErr;
            }
            return false;
        }
        return true;
    }

    void unsubscribe(CameraTalkbackClient *client)
    {
        bool shouldStop = false;
        {
            QMutexLocker locker(&m_mutex);
            m_clients.removeAll(client);
            shouldStop = m_clients.isEmpty() && m_hardwareRunning;
        }
        if (shouldStop) {
            stopHardware();
        }
    }

private:
    TalkbackMicHub() = default;
    ~TalkbackMicHub() { stopHardware(); }

    void deliverPcm(const int16_t *samples, int frameCount, int sampleRate, int channels)
    {
        QMutexLocker locker(&m_mutex);
        for (CameraTalkbackClient *client : std::as_const(m_clients)) {
            if (client && client->isActive()) {
                client->enqueuePcm16(samples, frameCount, sampleRate, channels);
            }
        }
    }

    bool startHardware(int preferredRate, QString *errorOut)
    {
#ifdef HOME_GUI_HAS_MULTIMEDIA
        const QAudioDevice defaultDevice = QMediaDevices::defaultAudioInput();
        if (defaultDevice.isNull()) {
            if (errorOut) {
                *errorOut = QObject::tr("未检测到麦克风设备");
            }
            return false;
        }

        QAudioFormat fmt;
        fmt.setSampleRate(preferredRate >= 16000 ? preferredRate : 48000);
        fmt.setChannelCount(1);
        fmt.setSampleFormat(QAudioFormat::Int16);

        if (!defaultDevice.isFormatSupported(fmt)) {
            fmt.setSampleRate(16000);
            fmt.setChannelCount(1);
            fmt.setSampleFormat(QAudioFormat::Int16);
        }
        if (!defaultDevice.isFormatSupported(fmt)) {
            fmt = defaultDevice.preferredFormat();
            fmt.setSampleFormat(QAudioFormat::Int16);
        }
        if (!defaultDevice.isFormatSupported(fmt)) {
            fmt.setSampleRate(48000);
            fmt.setChannelCount(2);
            fmt.setSampleFormat(QAudioFormat::Int16);
        }
        if (!defaultDevice.isFormatSupported(fmt)) {
            fmt = defaultDevice.preferredFormat();
        }

        m_micFormat = fmt;
        m_audioSource = new QAudioSource(defaultDevice, m_micFormat);
        m_audioSource->setVolume(1.0);
        const int bytesPerSample = m_micFormat.bytesPerSample() > 0 ? m_micFormat.bytesPerSample() : 2;
        const int bytesPerSec = m_micFormat.sampleRate() * qMax(1, m_micFormat.channelCount()) * bytesPerSample;
        m_audioSource->setBufferSize(qMax(2048, (bytesPerSec * 80) / 1000));
        m_audioIo = m_audioSource->start();
        if (!m_audioIo) {
            delete m_audioSource;
            m_audioSource = nullptr;
            if (errorOut) {
                *errorOut = QObject::tr("麦克风启动失败，请检查麦克风权限");
            }
            return false;
        }

        QObject::connect(m_audioIo, &QIODevice::readyRead, m_audioIo, [this]() {
            onMultimediaReadyRead();
        });
        m_hardwareRunning = true;
        qInfo() << "[CameraTalkback] Shared microphone started: rate=" << m_micFormat.sampleRate()
                << "ch=" << m_micFormat.channelCount();
        return true;
#elif defined(Q_OS_ANDROID)
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) {
            if (errorOut) {
                *errorOut = QObject::tr("初始化 Android 麦克风失败");
            }
            return false;
        }
        m_androidMicRate = (preferredRate >= 16000) ? preferredRate : 16000;
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
        AAudioStreamBuilder_setSampleRate(builder, m_androidMicRate);
        AAudioStreamBuilder_setChannelCount(builder, 1);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setInputPreset(builder, AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION);
        AAudioStreamBuilder_setDataCallback(builder, &TalkbackMicHub::androidMicCallback, this);
        const aaudio_result_t openRes = AAudioStreamBuilder_openStream(builder, &m_aaudioStream);
        AAudioStreamBuilder_delete(builder);
        if (openRes != AAUDIO_OK || !m_aaudioStream) {
            m_aaudioStream = nullptr;
            if (errorOut) {
                *errorOut = QObject::tr("打开 Android 麦克风失败");
            }
            return false;
        }
        m_androidMicRate = AAudioStream_getSampleRate(m_aaudioStream);
        if (AAudioStream_requestStart(m_aaudioStream) != AAUDIO_OK) {
            AAudioStream_close(m_aaudioStream);
            m_aaudioStream = nullptr;
            if (errorOut) {
                *errorOut = QObject::tr("启动 Android 麦克风失败");
            }
            return false;
        }
        m_hardwareRunning = true;
        return true;
#elif defined(Q_OS_IOS)
        m_iosCapture = std::make_unique<TalkbackAudioIosCapture>();
        const bool ok = m_iosCapture->start(preferredRate,
                                            [this](const int16_t *samples, int frameCount, int sampleRate, int channels) {
            deliverPcm(samples, frameCount, sampleRate, channels);
        }, errorOut);
        if (!ok) {
            m_iosCapture.reset();
            return false;
        }
        m_hardwareRunning = true;
        return true;
#else
        Q_UNUSED(preferredRate);
        if (errorOut) {
            *errorOut = QObject::tr("当前平台未启用音频采集支持");
        }
        return false;
#endif
    }

    void stopHardware()
    {
        m_hardwareRunning = false;
#ifdef HOME_GUI_HAS_MULTIMEDIA
        if (m_audioIo) {
            m_audioIo->disconnect();
            m_audioIo = nullptr;
        }
        if (m_audioSource) {
            m_audioSource->stop();
            m_audioSource->deleteLater();
            m_audioSource = nullptr;
        }
#elif defined(Q_OS_ANDROID)
        if (m_aaudioStream) {
            AAudioStream_requestStop(m_aaudioStream);
            AAudioStream_close(m_aaudioStream);
            m_aaudioStream = nullptr;
        }
#elif defined(Q_OS_IOS)
        if (m_iosCapture) {
            m_iosCapture->stop();
            m_iosCapture.reset();
        }
#endif
    }

#ifdef HOME_GUI_HAS_MULTIMEDIA
    void onMultimediaReadyRead()
    {
        if (!m_audioIo || !m_hardwareRunning) {
            return;
        }
        const QByteArray raw = m_audioIo->readAll();
        const int srcCh = qMax(1, m_micFormat.channelCount());
        if (m_micFormat.sampleFormat() == QAudioFormat::Float) {
            const int sampleCount = raw.size() / static_cast<int>(sizeof(float));
            const int frameCount = sampleCount / srcCh;
            if (frameCount <= 0) {
                return;
            }
            const auto *fSrc = reinterpret_cast<const float *>(raw.constData());
            QByteArray pcm16(frameCount * srcCh * static_cast<int>(sizeof(int16_t)), Qt::Uninitialized);
            auto *iDst = reinterpret_cast<int16_t *>(pcm16.data());
            for (int i = 0; i < frameCount * srcCh; ++i) {
                const float clamped = std::clamp(fSrc[i], -1.0f, 1.0f);
                iDst[i] = static_cast<int16_t>(std::lrintf(clamped * 32767.0f));
            }
            deliverPcm(iDst, frameCount, m_micFormat.sampleRate(), srcCh);
            return;
        }
        const int frameCount = raw.size() / (srcCh * static_cast<int>(sizeof(int16_t)));
        if (frameCount <= 0) {
            return;
        }
        deliverPcm(reinterpret_cast<const int16_t *>(raw.constData()),
                   frameCount,
                   m_micFormat.sampleRate(),
                   srcCh);
    }
#elif defined(Q_OS_ANDROID)
    static aaudio_data_callback_result_t androidMicCallback(AAudioStream *,
                                                            void *userData,
                                                            void *audioData,
                                                            int32_t numFrames)
    {
        auto *self = static_cast<TalkbackMicHub *>(userData);
        if (self && self->m_hardwareRunning && audioData && numFrames > 0) {
            self->deliverPcm(static_cast<const int16_t *>(audioData), numFrames, self->m_androidMicRate, 1);
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
#endif

    QMutex m_mutex;
    QList<CameraTalkbackClient *> m_clients;
    bool m_hardwareRunning = false;
#ifdef HOME_GUI_HAS_MULTIMEDIA
    QAudioSource *m_audioSource = nullptr;
    QIODevice *m_audioIo = nullptr;
    QAudioFormat m_micFormat;
#elif defined(Q_OS_ANDROID)
    AAudioStream *m_aaudioStream = nullptr;
    int m_androidMicRate = 16000;
#elif defined(Q_OS_IOS)
    std::unique_ptr<TalkbackAudioIosCapture> m_iosCapture;
#endif
};

namespace {

constexpr double kPi = 3.14159265358979323846;

QByteArray encodeRtpPayload(const int16_t *samples, int sampleCount, const QString &codecName)
{
    const QString upper = codecName.trimmed().toUpper();
    if (upper == QStringLiteral("PCMU")) {
        QByteArray out(sampleCount, Qt::Uninitialized);
        for (int i = 0; i < sampleCount; ++i) {
            out[i] = static_cast<char>(CameraTalkbackClient::encodeUlawSample(samples[i]));
        }
        return out;
    }
    if (upper == QStringLiteral("L16")) {
        QByteArray out(sampleCount * 2, Qt::Uninitialized);
        for (int i = 0; i < sampleCount; ++i) {
            const uint16_t v = static_cast<uint16_t>(samples[i]);
            out[i * 2] = static_cast<char>((v >> 8) & 0xFF);
            out[i * 2 + 1] = static_cast<char>(v & 0xFF);
        }
        return out;
    }
    // 默认 PCMA (G.711 A-law)
    QByteArray out(sampleCount, Qt::Uninitialized);
    for (int i = 0; i < sampleCount; ++i) {
        out[i] = static_cast<char>(CameraTalkbackClient::encodeAlawSample(samples[i]));
    }
    return out;
}

bool isOpusEncoderAvailable()
{
#ifdef HOME_GUI_HAS_FFMPEG
    static const bool available = []() {
        return avcodec_find_encoder_by_name("libopus") != nullptr
                || avcodec_find_encoder(AV_CODEC_ID_OPUS) != nullptr;
    }();
    return available;
#else
    return false;
#endif
}

class OpusTalkbackEncoder
{
public:
    OpusTalkbackEncoder() = default;
    ~OpusTalkbackEncoder() { close(); }

    bool open(int sampleRate, int channels)
    {
        close();
#ifdef HOME_GUI_HAS_FFMPEG
        m_sampleRate = sampleRate > 0 ? sampleRate : 48000;
        m_channels = (channels == 2) ? 2 : 1;

        auto tryOpenCodec = [&](const AVCodec *codec, AVSampleFormat fmt, bool experimental) -> bool {
            if (!codec) {
                return false;
            }
            AVCodecContext *ctx = avcodec_alloc_context3(codec);
            if (!ctx) {
                return false;
            }
            ctx->sample_rate = m_sampleRate;
            ctx->sample_fmt = fmt;
            ctx->bit_rate = (m_channels == 2) ? 48000 : 32000;
            if (experimental) {
                ctx->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
            }
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
            av_channel_layout_default(&ctx->ch_layout, m_channels);
#else
            ctx->channels = m_channels;
            ctx->channel_layout = av_get_default_channel_layout(m_channels);
#endif
            av_opt_set(ctx->priv_data, "application", "voip", 0);
            av_opt_set(ctx->priv_data, "frame_duration", "20", 0);

            if (avcodec_open2(ctx, codec, nullptr) < 0) {
                avcodec_free_context(&ctx);
                return false;
            }
            m_ctx = ctx;
            m_sampleFmt = fmt;
            m_frameSize = ctx->frame_size > 0 ? ctx->frame_size : qMax(160, (m_sampleRate * 20) / 1000);
            return true;
        };

        const AVCodec *libopus = avcodec_find_encoder_by_name("libopus");
        const AVCodec *nativeOpus = avcodec_find_encoder(AV_CODEC_ID_OPUS);
        const bool opened = tryOpenCodec(libopus, AV_SAMPLE_FMT_S16, false)
                            || tryOpenCodec(libopus, AV_SAMPLE_FMT_FLT, false)
                            || tryOpenCodec(nativeOpus, AV_SAMPLE_FMT_FLTP, true)
                            || tryOpenCodec(nativeOpus, AV_SAMPLE_FMT_S16, true);
        if (!opened) {
            return false;
        }

        m_frame = av_frame_alloc();
        m_pkt = av_packet_alloc();
        if (!m_frame || !m_pkt) {
            close();
            return false;
        }
        m_frame->nb_samples = m_frameSize;
        m_frame->format = m_sampleFmt;
        m_frame->sample_rate = m_sampleRate;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
        av_channel_layout_copy(&m_frame->ch_layout, &m_ctx->ch_layout);
#else
        m_frame->channels = m_channels;
        m_frame->channel_layout = m_ctx->channel_layout;
#endif
        if (av_frame_get_buffer(m_frame, 0) < 0) {
            close();
            return false;
        }
        m_nextPts = 0;
        qInfo() << "[CameraTalkback] Opened FFmpeg Opus encoder:" << m_ctx->codec->name
                << "rate:" << m_sampleRate << "ch:" << m_channels << "frameSize:" << m_frameSize;
        return true;
#else
        Q_UNUSED(sampleRate);
        Q_UNUSED(channels);
        return false;
#endif
    }

    int frameSize() const { return m_frameSize; }

    QList<QByteArray> encode(const int16_t *interleavedPcm, int frames)
    {
        QList<QByteArray> packets;
#ifdef HOME_GUI_HAS_FFMPEG
        if (!m_ctx || !m_frame || !m_pkt || !interleavedPcm || frames <= 0) {
            return packets;
        }
        if (av_frame_make_writable(m_frame) < 0) {
            return packets;
        }
        const int n = qMin(frames, m_frameSize);
        m_frame->nb_samples = m_frameSize;
        m_frame->pts = m_nextPts;
        m_nextPts += m_frameSize;

        if (m_sampleFmt == AV_SAMPLE_FMT_S16) {
            auto *dst = reinterpret_cast<int16_t *>(m_frame->data[0]);
            std::memcpy(dst, interleavedPcm, static_cast<size_t>(n * m_channels) * sizeof(int16_t));
            if (n < m_frameSize) {
                std::memset(dst + n * m_channels, 0, static_cast<size_t>((m_frameSize - n) * m_channels) * sizeof(int16_t));
            }
        } else if (m_sampleFmt == AV_SAMPLE_FMT_FLT) {
            auto *dst = reinterpret_cast<float *>(m_frame->data[0]);
            for (int i = 0; i < n * m_channels; ++i) {
                dst[i] = static_cast<float>(interleavedPcm[i]) / 32768.0f;
            }
            for (int i = n * m_channels; i < m_frameSize * m_channels; ++i) {
                dst[i] = 0.0f;
            }
        } else if (m_sampleFmt == AV_SAMPLE_FMT_FLTP) {
            for (int ch = 0; ch < m_channels; ++ch) {
                auto *dst = reinterpret_cast<float *>(m_frame->data[ch]);
                for (int i = 0; i < n; ++i) {
                    dst[i] = static_cast<float>(interleavedPcm[i * m_channels + ch]) / 32768.0f;
                }
                for (int i = n; i < m_frameSize; ++i) {
                    dst[i] = 0.0f;
                }
            }
        } else {
            return packets;
        }

        if (avcodec_send_frame(m_ctx, m_frame) < 0) {
            return packets;
        }
        while (avcodec_receive_packet(m_ctx, m_pkt) == 0) {
            if (m_pkt->size > 0 && m_pkt->data) {
                packets.append(QByteArray(reinterpret_cast<const char *>(m_pkt->data), m_pkt->size));
            }
            av_packet_unref(m_pkt);
        }
#else
        Q_UNUSED(interleavedPcm);
        Q_UNUSED(frames);
#endif
        return packets;
    }

    void close()
    {
#ifdef HOME_GUI_HAS_FFMPEG
        if (m_pkt) {
            av_packet_free(&m_pkt);
        }
        if (m_frame) {
            av_frame_free(&m_frame);
        }
        if (m_ctx) {
            avcodec_free_context(&m_ctx);
        }
#endif
        m_nextPts = 0;
    }

private:
#ifdef HOME_GUI_HAS_FFMPEG
    AVCodecContext *m_ctx = nullptr;
    AVFrame *m_frame = nullptr;
    AVPacket *m_pkt = nullptr;
    AVSampleFormat m_sampleFmt = AV_SAMPLE_FMT_NONE;
#endif
    int m_sampleRate = 48000;
    int m_channels = 2;
    int m_frameSize = 960;
    int64_t m_nextPts = 0;
};

QString cleanRtspUri(const QUrl &url)
{
    QUrl clean = url;
    clean.setUserInfo(QString());
    if (clean.scheme().isEmpty()) {
        clean.setScheme(QStringLiteral("rtsp"));
    }
    if (clean.port() <= 0) {
        clean.setPort(554);
    }
    if (clean.path().isEmpty()) {
        clean.setPath(QStringLiteral("/"));
    }
    return clean.toString(QUrl::FullyEncoded);
}

QString md5Hex(const QString &input)
{
    return QString::fromLatin1(QCryptographicHash::hash(input.toUtf8(), QCryptographicHash::Md5).toHex());
}

QString buildAuthHeader(const QString &wwwAuth,
                        const QString &method,
                        const QString &uri,
                        const QString &user,
                        const QString &pass)
{
    return CameraTalkbackClient::buildAuthHeader(wwwAuth, method, uri, user, pass);
}

struct RtspResponse
{
    int statusCode = 0;
    QString statusLine;
    QHash<QString, QString> headers;
    QByteArray body;
};

bool readRtspResponse(QTcpSocket &socket, RtspResponse &resp, int timeoutMs)
{
    resp = {};
    QByteArray buffer;
    QElapsedTimer timer;
    timer.start();

    int headerEnd = -1;
    while (headerEnd < 0) {
        const int remaining = timeoutMs - static_cast<int>(timer.elapsed());
        if (remaining <= 0) {
            return false;
        }
        if (socket.bytesAvailable() <= 0 && !socket.waitForReadyRead(remaining)) {
            return false;
        }
        buffer.append(socket.readAll());
        // 跳过可能夹杂在流里的 RTSP 交错帧 ($ + ch + 2B len + payload)
        while (!buffer.isEmpty() && buffer.at(0) == '$') {
            if (buffer.size() < 4) {
                break;
            }
            const int frameLen = (static_cast<unsigned char>(buffer.at(2)) << 8)
                                 | static_cast<unsigned char>(buffer.at(3));
            if (buffer.size() < 4 + frameLen) {
                break;
            }
            buffer.remove(0, 4 + frameLen);
        }
        headerEnd = buffer.indexOf("\r\n\r\n");
        if (buffer.size() > 65536 && headerEnd < 0) {
            return false;
        }
    }

    const QByteArray headerPart = buffer.left(headerEnd);
    QByteArray bodyPart = buffer.mid(headerEnd + 4);
    const QList<QByteArray> lines = headerPart.split('\n');
    if (lines.isEmpty()) {
        return false;
    }

    resp.statusLine = QString::fromUtf8(lines.first()).trimmed();
    const QRegularExpression statusRe(QStringLiteral("RTSP/\\d+\\.\\d+\\s+(\\d+)"));
    const QRegularExpressionMatch sm = statusRe.match(resp.statusLine);
    if (!sm.hasMatch()) {
        return false;
    }
    resp.statusCode = sm.captured(1).toInt();

    for (int i = 1; i < lines.size(); ++i) {
        const QString line = QString::fromUtf8(lines.at(i)).trimmed();
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            const QString key = line.left(colon).trimmed().toLower();
            const QString val = line.mid(colon + 1).trimmed();
            if (!resp.headers.contains(key)) {
                resp.headers.insert(key, val);
            }
        }
    }

    const int contentLength = resp.headers.value(QStringLiteral("content-length")).toInt();
    while (bodyPart.size() < contentLength) {
        const int remaining = timeoutMs - static_cast<int>(timer.elapsed());
        if (remaining <= 0) {
            return false;
        }
        if (socket.bytesAvailable() <= 0 && !socket.waitForReadyRead(remaining)) {
            return false;
        }
        bodyPart.append(socket.readAll());
    }
    resp.body = (contentLength > 0) ? bodyPart.left(contentLength) : QByteArray();
    return true;
}

bool sendRtspWithAuth(QTcpSocket &socket,
                      const QString &method,
                      const QString &uri,
                      int &cseq,
                      const QString &extraHeaders,
                      const QByteArray &body,
                      const QString &user,
                      const QString &pass,
                      QString &cachedWwwAuth,
                      RtspResponse &resp,
                      int timeoutMs)
{
    auto doOnce = [&](const QString &authHdr) -> bool {
        QString req = QStringLiteral("%1 %2 RTSP/1.0\r\nCSeq: %3\r\nUser-Agent: HomeGui\r\n")
                              .arg(method, uri)
                              .arg(cseq++);
        if (!authHdr.isEmpty()) {
            req += authHdr;
        }
        req += extraHeaders;
        if (!body.isEmpty()) {
            req += QStringLiteral("Content-Length: %1\r\n").arg(body.size());
        }
        req += QStringLiteral("\r\n");
        QByteArray raw = req.toUtf8();
        if (!body.isEmpty()) {
            raw.append(body);
        }
        if (socket.write(raw) != raw.size() || !socket.waitForBytesWritten(timeoutMs)) {
            return false;
        }
        return readRtspResponse(socket, resp, timeoutMs);
    };

    const QString initialAuth = (!cachedWwwAuth.isEmpty() && (!user.isEmpty() || !pass.isEmpty()))
                                        ? buildAuthHeader(cachedWwwAuth, method, uri, user, pass)
                                        : QString();
    if (!doOnce(initialAuth)) {
        return false;
    }

    if (resp.statusCode == 401 && (!user.isEmpty() || !pass.isEmpty())) {
        const QString challenge = resp.headers.value(QStringLiteral("www-authenticate"));
        if (!challenge.isEmpty()) {
            cachedWwwAuth = challenge;
            const QString authHdr = buildAuthHeader(challenge, method, uri, user, pass);
            return doOnce(authHdr);
        }
    }
    return true;
}

TalkbackCapability parseBackchannelSdp(const QString &sdpText, const QString &baseUri)
{
    return CameraTalkbackClient::parseBackchannelSdp(sdpText, baseUri);
}

} // namespace

struct TalkbackSharedQueue
{
    QMutex mutex;
    QWaitCondition cond;
    QByteArray pcmQueue;
};

class TalkbackSenderThread : public QThread
{
    Q_OBJECT

public:
    TalkbackSenderThread(const TalkbackCapability &cap,
                         std::shared_ptr<TalkbackSharedQueue> sharedQueue,
                         QObject *parent = nullptr)
        : QThread(parent)
        , m_cap(cap)
        , m_sharedQueue(std::move(sharedQueue))
    {
    }

    void requestStop()
    {
        m_stopRequested.store(true, std::memory_order_release);
        if (m_sharedQueue) {
            QMutexLocker locker(&m_sharedQueue->mutex);
            m_sharedQueue->cond.wakeAll();
        }
    }

signals:
    void connected();
    void failed(const QString &message);

protected:
    void run() override
    {
        const QUrl url(m_cap.streamUrl);
        const QString host = url.host();
        const int port = url.port(554);
        const QString user = url.userName();
        const QString pass = url.password();
        const QString cleanUri = cleanRtspUri(url);

        if (host.isEmpty()) {
            emit failed(QObject::tr("摄像头地址无效"));
            return;
        }

        QTcpSocket socket;
        socket.connectToHost(host, static_cast<quint16>(port));
        if (!socket.waitForConnected(4000)) {
            emit failed(QObject::tr("连接摄像头对讲端口失败: %1").arg(socket.errorString()));
            return;
        }
        // 禁用 TCP Nagle 算法，保证 20ms 小音频 RTP 包立即发出，消除 40~200ms 攒包卡顿
        socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);

        QString session;
        QString cachedAuth;
        int cseq = 1;
        int interleavedChannel = 0;

        if (m_cap.protocol == TalkbackProtocol::TpLinkMultitrans) {
            const QString multiUri = QStringLiteral("rtsp://%1:%2/multitrans").arg(host).arg(port);
            const QString clientUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const QString uuidHdr = QStringLiteral("X-Client-UUID: %1\r\n").arg(clientUuid);
            cseq = 0;

            RtspResponse r1;
            if (!sendRtspWithAuth(socket,
                                  QStringLiteral("MULTITRANS"),
                                  multiUri,
                                  cseq,
                                  uuidHdr,
                                  QByteArray(),
                                  user,
                                  pass,
                                  cachedAuth,
                                  r1,
                                  4000)
                || r1.statusCode != 200) {
                emit failed(QObject::tr("TP-Link 对讲握手失败 (%1)").arg(r1.statusCode));
                return;
            }

            session = r1.headers.value(QStringLiteral("session")).section(QLatin1Char(';'), 0, 0).trimmed();
            if (session.isEmpty()) {
                emit failed(QObject::tr("TP-Link 对讲未返回 Session"));
                return;
            }

            const QByteArray talkJson = QByteArrayLiteral("{\"type\":\"request\",\"seq\":0,\"params\":{\"method\":\"get\",\"talk\":{\"mode\":\"full_duplex\"}}}");
            const QString talkHdrs = QStringLiteral("Session: %1\r\nContent-Type: application/json\r\n").arg(session);
            RtspResponse r2;
            if (!sendRtspWithAuth(socket,
                                  QStringLiteral("MULTITRANS"),
                                  multiUri,
                                  cseq,
                                  talkHdrs,
                                  talkJson,
                                  user,
                                  pass,
                                  cachedAuth,
                                  r2,
                                  4000)
                || r2.statusCode != 200
                || !r2.body.contains("\"error_code\":0")) {
                emit failed(QObject::tr("TP-Link 开启语音对讲通道被拒绝"));
                return;
            }
            interleavedChannel = 1; // TP-Link MULTITRANS 固定使用 Channel 1 传输 PCMA RTP
            qInfo() << "[CameraTalkback] TP-Link MULTITRANS talk channel opened on" << host << "session:" << session;
        } else {
            // 标准 ONVIF RTSP Backchannel: DESCRIBE -> SETUP -> PLAY
            const QString backchannelReq = QStringLiteral("Require: www.onvif.org/ver20/backchannel\r\n");
            RtspResponse rDesc;
            if (!sendRtspWithAuth(socket,
                                  QStringLiteral("DESCRIBE"),
                                  cleanUri,
                                  cseq,
                                  QStringLiteral("Accept: application/sdp\r\n") + backchannelReq,
                                  QByteArray(),
                                  user,
                                  pass,
                                  cachedAuth,
                                  rDesc,
                                  4000)
                || rDesc.statusCode != 200) {
                emit failed(QObject::tr("RTSP 对讲协商失败 (%1)").arg(rDesc.statusCode));
                return;
            }

            QString controlUrl = m_cap.controlUrl;
            const QString contentBase = rDesc.headers.value(QStringLiteral("content-base"), cleanUri);
            const TalkbackCapability freshCap = parseBackchannelSdp(QString::fromUtf8(rDesc.body), contentBase);
            if (freshCap.isSupported()) {
                controlUrl = freshCap.controlUrl;
                m_cap.codecName = freshCap.codecName;
                m_cap.payloadType = freshCap.payloadType;
                m_cap.sampleRate = freshCap.sampleRate;
                m_cap.channels = freshCap.channels;
            }
            if (controlUrl.isEmpty()) {
                emit failed(QObject::tr("摄像头未提供对讲音轨地址"));
                return;
            }

            RtspResponse rSetup;
            if (!sendRtspWithAuth(socket,
                                  QStringLiteral("SETUP"),
                                  controlUrl,
                                  cseq,
                                  QStringLiteral("Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n") + backchannelReq,
                                  QByteArray(),
                                  user,
                                  pass,
                                  cachedAuth,
                                  rSetup,
                                  4000)
                || rSetup.statusCode != 200) {
                emit failed(QObject::tr("RTSP 对讲 SETUP 失败 (%1)").arg(rSetup.statusCode));
                return;
            }

            session = rSetup.headers.value(QStringLiteral("session")).section(QLatin1Char(';'), 0, 0).trimmed();
            const QString transport = rSetup.headers.value(QStringLiteral("transport"));
            const QRegularExpression ilRe(QStringLiteral("interleaved=(\\d+)"));
            const QRegularExpressionMatch ilm = ilRe.match(transport);
            interleavedChannel = ilm.hasMatch() ? ilm.captured(1).toInt() : 0;

            RtspResponse rPlay;
            const QString playHdrs = QStringLiteral("Session: %1\r\n").arg(session) + backchannelReq;
            if (!sendRtspWithAuth(socket,
                                  QStringLiteral("PLAY"),
                                  cleanUri,
                                  cseq,
                                  playHdrs,
                                  QByteArray(),
                                  user,
                                  pass,
                                  cachedAuth,
                                  rPlay,
                                  4000)
                || rPlay.statusCode != 200) {
                emit failed(QObject::tr("RTSP 对讲 PLAY 失败 (%1)").arg(rPlay.statusCode));
                return;
            }
            qInfo() << "[CameraTalkback] RTSP Backchannel opened on" << host
                    << "codec:" << m_cap.codecName << "pt:" << m_cap.payloadType
                    << "ch:" << interleavedChannel;
        }

        const int sampleRate = m_cap.sampleRate > 0 ? m_cap.sampleRate : 8000;
        const int channels = m_cap.channels > 0 ? m_cap.channels : 1;
        const bool useOpus = (m_cap.codecName.compare(QStringLiteral("OPUS"), Qt::CaseInsensitive) == 0);

        OpusTalkbackEncoder opusEncoder;
        int framesPerPacket = qMax(80, (sampleRate * 20) / 1000); // 20ms per RTP packet (160 @ 8kHz, 960 @ 48kHz)
        if (useOpus) {
            if (!opusEncoder.open(sampleRate, channels)) {
                emit failed(QObject::tr("当前环境不支持 Opus 对讲编码"));
                return;
            }
            framesPerPacket = opusEncoder.frameSize();
        }
        const int bytesPerPacket = framesPerPacket * channels * static_cast<int>(sizeof(int16_t));

        // 丢弃握手期间积压的旧采集数据，只保留最近 2 包（40ms），避免起播追帧引发抖动
        if (m_sharedQueue) {
            QMutexLocker locker(&m_sharedQueue->mutex);
            const int initialKeep = bytesPerPacket * 2;
            if (m_sharedQueue->pcmQueue.size() > initialKeep) {
                m_sharedQueue->pcmQueue.remove(0, m_sharedQueue->pcmQueue.size() - initialKeep);
            }
        }

        emit connected();

        uint16_t rtpSeq = static_cast<uint16_t>(QRandomGenerator::global()->bounded(0xFFFF));
        uint32_t rtpTimestamp = QRandomGenerator::global()->generate();
        const uint32_t rtpSsrc = QRandomGenerator::global()->generate();
        bool firstPacket = true;

        while (!m_stopRequested.load(std::memory_order_acquire)) {
            if (socket.state() != QAbstractSocket::ConnectedState) {
                emit failed(QObject::tr("摄像头对讲连接已断开"));
                break;
            }

            // 排空对端可能下发的心跳/RTCP 数据，避免接收缓冲写满
            if (socket.bytesAvailable() > 0) {
                socket.readAll();
            }

            QByteArray pcmChunk;
            if (m_sharedQueue) {
                QMutexLocker locker(&m_sharedQueue->mutex);
                if (m_sharedQueue->pcmQueue.size() < bytesPerPacket && !m_stopRequested.load(std::memory_order_acquire)) {
                    m_sharedQueue->cond.wait(&m_sharedQueue->mutex, 15);
                }
                if (m_sharedQueue->pcmQueue.size() >= bytesPerPacket) {
                    pcmChunk = m_sharedQueue->pcmQueue.left(bytesPerPacket);
                    m_sharedQueue->pcmQueue.remove(0, bytesPerPacket);
                }
            }

            if (pcmChunk.isEmpty()) {
                continue;
            }

            QList<QByteArray> encodedPayloads;
            if (useOpus) {
                encodedPayloads = opusEncoder.encode(
                        reinterpret_cast<const int16_t *>(pcmChunk.constData()),
                        framesPerPacket);
            } else {
                encodedPayloads.append(encodeRtpPayload(
                        reinterpret_cast<const int16_t *>(pcmChunk.constData()),
                        framesPerPacket * channels,
                        m_cap.codecName));
            }

            bool writeFailed = false;
            for (const QByteArray &encoded : encodedPayloads) {
                if (encoded.isEmpty()) {
                    continue;
                }
                const int rtpSize = 12 + encoded.size();
                QByteArray frame(4 + rtpSize, Qt::Uninitialized);
                auto *p = reinterpret_cast<uint8_t *>(frame.data());

                // 4-byte RTSP TCP Interleaved header
                p[0] = '$';
                p[1] = static_cast<uint8_t>(interleavedChannel & 0xFF);
                p[2] = static_cast<uint8_t>((rtpSize >> 8) & 0xFF);
                p[3] = static_cast<uint8_t>(rtpSize & 0xFF);

                // 12-byte RTP header
                p[4] = 0x80; // V=2, P=0, X=0, CC=0
                p[5] = static_cast<uint8_t>((firstPacket ? 0x80 : 0x00) | (m_cap.payloadType & 0x7F));
                p[6] = static_cast<uint8_t>((rtpSeq >> 8) & 0xFF);
                p[7] = static_cast<uint8_t>(rtpSeq & 0xFF);
                p[8] = static_cast<uint8_t>((rtpTimestamp >> 24) & 0xFF);
                p[9] = static_cast<uint8_t>((rtpTimestamp >> 16) & 0xFF);
                p[10] = static_cast<uint8_t>((rtpTimestamp >> 8) & 0xFF);
                p[11] = static_cast<uint8_t>(rtpTimestamp & 0xFF);
                p[12] = static_cast<uint8_t>((rtpSsrc >> 24) & 0xFF);
                p[13] = static_cast<uint8_t>((rtpSsrc >> 16) & 0xFF);
                p[14] = static_cast<uint8_t>((rtpSsrc >> 8) & 0xFF);
                p[15] = static_cast<uint8_t>(rtpSsrc & 0xFF);
                std::memcpy(p + 16, encoded.constData(), static_cast<size_t>(encoded.size()));

                firstPacket = false;
                ++rtpSeq;
                rtpTimestamp += static_cast<uint32_t>(framesPerPacket);

                if (socket.write(frame) != frame.size()) {
                    if (!m_stopRequested.load(std::memory_order_acquire)) {
                        emit failed(QObject::tr("发送对讲音频失败"));
                    }
                    writeFailed = true;
                    break;
                }
            }
            if (writeFailed) {
                break;
            }
            // 仅当写缓冲积压较多时才等待刷出，避免每包同步等待引入阻塞抖动
            if (socket.bytesToWrite() > 16384 && !socket.waitForBytesWritten(1000)) {
                if (!m_stopRequested.load(std::memory_order_acquire)) {
                    emit failed(QObject::tr("发送对讲音频超时"));
                }
                break;
            }
            // 一包写完后若未触发等待，显式 flush 促发 QTcpSocket 立即下发内核
            if (socket.bytesToWrite() > 0) {
                socket.flush();
            }
        }

        if (m_cap.protocol == TalkbackProtocol::RtspBackchannel
            && !session.isEmpty()
            && socket.state() == QAbstractSocket::ConnectedState) {
            RtspResponse rTear;
            sendRtspWithAuth(socket,
                             QStringLiteral("TEARDOWN"),
                             cleanUri,
                             cseq,
                             QStringLiteral("Session: %1\r\n").arg(session),
                             QByteArray(),
                             user,
                             pass,
                             cachedAuth,
                             rTear,
                             400);
        }
        socket.disconnectFromHost();
        if (socket.state() != QAbstractSocket::UnconnectedState) {
            socket.waitForDisconnected(500);
        }
    }

private:
    TalkbackCapability m_cap;
    std::shared_ptr<TalkbackSharedQueue> m_sharedQueue;
    std::atomic<bool> m_stopRequested{false};
};

CameraTalkbackClient::CameraTalkbackClient(QObject *parent)
    : QObject(parent)
{
}

CameraTalkbackClient::~CameraTalkbackClient()
{
    stopMicCapture();
    m_sharedQueue.reset();
    if (m_senderThread) {
        TalkbackSenderThread *thread = m_senderThread;
        m_senderThread = nullptr;
        thread->disconnect(this);
        thread->requestStop();
        if (thread->isRunning()) {
            thread->wait(1500);
        }
        delete thread;
    }
    m_active = false;
}

bool CameraTalkbackClient::isAudioCaptureSupported()
{
#if defined(HOME_GUI_HAS_MULTIMEDIA) || defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    return true;
#else
    return false;
#endif
}

quint8 CameraTalkbackClient::encodeAlawSample(int16_t pcm)
{
    // ITU-T G.711 A-law operates on 13-bit signed linear PCM (pcm >> 3)
    int sample = (pcm >= 0) ? (static_cast<int>(pcm) >> 3) : ((-static_cast<int>(pcm) - 1) >> 3);
    const int mask = (pcm >= 0) ? 0xD5 : 0x55;
    if (sample > 0xFFF) {
        sample = 0xFFF;
    }

    int seg = 0;
    static constexpr int kSegEnd[8] = {0x1F, 0x3F, 0x7F, 0xFF, 0x1FF, 0x3FF, 0x7FF, 0xFFF};
    while (seg < 8 && sample > kSegEnd[seg]) {
        ++seg;
    }
    if (seg >= 8) {
        return static_cast<quint8>(0x7F ^ mask);
    }

    int aval = seg << 4;
    if (seg < 2) {
        aval |= (sample >> 1) & 0x0F;
    } else {
        aval |= (sample >> seg) & 0x0F;
    }
    return static_cast<quint8>(aval ^ mask);
}

quint8 CameraTalkbackClient::encodeUlawSample(int16_t pcm)
{
    static constexpr int kBias = 0x84;
    static constexpr int kClip = 32635;
    int sample = pcm;
    int sign = 0;
    if (sample < 0) {
        sample = -sample;
        sign = 0x80;
    }
    if (sample > kClip) {
        sample = kClip;
    }
    sample += kBias;

    int exponent = 7;
    for (int expMask = 0x4000; (sample & expMask) == 0 && exponent > 0; --exponent, expMask >>= 1) {
    }
    const int mantissa = (sample >> (exponent + 3)) & 0x0F;
    return static_cast<quint8>(~(sign | (exponent << 4) | mantissa));
}

int16_t CameraTalkbackClient::decodeAlawSample(quint8 alaw)
{
    uint8_t val = alaw ^ 0x55U;
    int t = (val & 0x0FU) << 4;
    const int seg = (val & 0x70U) >> 4;
    switch (seg) {
    case 0:
        t += 8;
        break;
    case 1:
        t += 0x108;
        break;
    default:
        t += 0x108;
        t <<= (seg - 1);
        break;
    }
    return static_cast<int16_t>((val & 0x80U) ? t : -t);
}

int16_t CameraTalkbackClient::decodeUlawSample(quint8 ulaw)
{
    const uint8_t val = ~ulaw;
    int t = ((val & 0x0FU) << 3) + 0x84;
    t <<= (val & 0x70U) >> 4;
    return static_cast<int16_t>((val & 0x80U) ? (0x84 - t) : (t - 0x84));
}

QString CameraTalkbackClient::buildAuthHeader(const QString &wwwAuth,
                                              const QString &method,
                                              const QString &uri,
                                              const QString &user,
                                              const QString &pass)
{
    if (wwwAuth.contains(QStringLiteral("Digest"), Qt::CaseInsensitive)) {
        const QRegularExpression realmRe(QStringLiteral("realm=\"([^\"]+)\""));
        const QRegularExpression nonceRe(QStringLiteral("nonce=\"([^\"]+)\""));
        const QString realm = realmRe.match(wwwAuth).captured(1);
        const QString nonce = nonceRe.match(wwwAuth).captured(1);
        if (!realm.isEmpty() && !nonce.isEmpty()) {
            const QString ha1 = md5Hex(QStringLiteral("%1:%2:%3").arg(user, realm, pass));
            const QString ha2 = md5Hex(QStringLiteral("%1:%2").arg(method, uri));
            const QString resp = md5Hex(QStringLiteral("%1:%2:%3").arg(ha1, nonce, ha2));
            return QStringLiteral("Authorization: Digest username=\"%1\", realm=\"%2\", nonce=\"%3\", uri=\"%4\", response=\"%5\"\r\n")
                    .arg(user, realm, nonce, uri, resp);
        }
    }
    const QByteArray creds = QStringLiteral("%1:%2").arg(user, pass).toUtf8().toBase64();
    return QStringLiteral("Authorization: Basic %1\r\n").arg(QString::fromLatin1(creds));
}

TalkbackCapability CameraTalkbackClient::parseBackchannelSdp(const QString &sdpText, const QString &baseUri)
{
    TalkbackCapability cap;
    QString contentBase = baseUri;

    const QStringList lines = sdpText.split(QRegularExpression(QStringLiteral("\r?\n")));
    bool inAudio = false;
    bool isSendTrack = false;
    int defaultPt = -1;
    QString control;
    QHash<int, QString> rtpmap;

    auto flushTrack = [&]() {
        if (!inAudio || !isSendTrack || control.isEmpty()) {
            return;
        }
        // 优先选择 PCMU(0) / PCMA(8) / L16
        int chosenPt = -1;
        QString chosenCodec;
        int chosenRate = 8000;
        int chosenChannels = 1;

        auto tryFormat = [&](int pt, const QString &mapVal) -> bool {
            const QStringList parts = mapVal.split(QLatin1Char('/'));
            const QString cname = parts.value(0).trimmed().toUpper();
            const bool isG711OrL16 = (cname == QStringLiteral("PCMU")
                                      || cname == QStringLiteral("PCMA")
                                      || cname == QStringLiteral("L16"));
            const bool isOpus = (cname == QStringLiteral("OPUS") && isOpusEncoderAvailable());
            if (!isG711OrL16 && !isOpus) {
                return false;
            }
            chosenPt = pt;
            chosenCodec = cname;
            const int defaultRate = isOpus ? 48000 : 8000;
            const int defaultCh = isOpus ? 2 : 1;
            chosenRate = parts.value(1).toInt() > 0 ? parts.value(1).toInt() : defaultRate;
            chosenChannels = parts.value(2).toInt() > 0 ? parts.value(2).toInt() : defaultCh;
            return true;
        };

        if (defaultPt >= 0 && rtpmap.contains(defaultPt)) {
            tryFormat(defaultPt, rtpmap.value(defaultPt));
        }
        if (chosenPt < 0) {
            for (auto it = rtpmap.constBegin(); it != rtpmap.constEnd(); ++it) {
                if (tryFormat(it.key(), it.value())) {
                    break;
                }
            }
        }
        if (chosenPt < 0 && (defaultPt == 0 || defaultPt == 8)) {
            chosenPt = defaultPt;
            chosenCodec = (defaultPt == 0) ? QStringLiteral("PCMU") : QStringLiteral("PCMA");
            chosenRate = 8000;
            chosenChannels = 1;
        }
        if (chosenPt < 0) {
            return;
        }

        QString fullControl = control;
        if (!control.startsWith(QStringLiteral("rtsp://"), Qt::CaseInsensitive)) {
            QString base = contentBase;
            if (!base.endsWith(QLatin1Char('/'))) {
                base += QLatin1Char('/');
            }
            if (control.startsWith(QLatin1Char('/'))) {
                control.remove(0, 1);
            }
            fullControl = base + control;
        }

        cap.protocol = TalkbackProtocol::RtspBackchannel;
        cap.controlUrl = fullControl;
        cap.codecName = chosenCodec;
        cap.payloadType = chosenPt;
        cap.sampleRate = chosenRate;
        cap.channels = chosenChannels;
    };

    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.startsWith(QStringLiteral("m="))) {
            flushTrack();
            if (cap.isSupported()) {
                return cap;
            }
            inAudio = line.startsWith(QStringLiteral("m=audio "));
            isSendTrack = false;
            control.clear();
            rtpmap.clear();
            defaultPt = -1;
            if (inAudio) {
                const QStringList tokens = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (tokens.size() >= 4) {
                    defaultPt = tokens.at(3).toInt();
                }
            }
        } else if (!inAudio) {
            if (line.startsWith(QStringLiteral("a=control:")) && line != QStringLiteral("a=control:*")) {
                const QString c = line.mid(10).trimmed();
                if (c.startsWith(QStringLiteral("rtsp://"), Qt::CaseInsensitive)) {
                    contentBase = c;
                }
            }
        } else {
            if (line == QStringLiteral("a=sendonly") || line == QStringLiteral("a=sendrecv")) {
                isSendTrack = true;
            } else if (line.startsWith(QStringLiteral("a=control:"))) {
                control = line.mid(10).trimmed();
            } else if (line.startsWith(QStringLiteral("a=rtpmap:"))) {
                const QString rest = line.mid(9).trimmed();
                const int sp = rest.indexOf(QLatin1Char(' '));
                if (sp > 0) {
                    const int pt = rest.left(sp).toInt();
                    const QString mapVal = rest.mid(sp + 1).trimmed();
                    rtpmap.insert(pt, mapVal);
                }
            }
        }
    }
    flushTrack();
    return cap;
}

TalkbackCapability CameraTalkbackClient::probe(const QUrl &rtspUrl, int timeoutMs)
{
    TalkbackCapability none;
    if (!isAudioCaptureSupported() || !rtspUrl.isValid() || rtspUrl.isEmpty()) {
        return none;
    }

    const QString host = rtspUrl.host();
    const int port = rtspUrl.port(554);
    const QString user = rtspUrl.userName();
    const QString pass = rtspUrl.password();
    if (host.isEmpty()) {
        return none;
    }

    const QString cleanUri = cleanRtspUri(rtspUrl);

    // 1. 先探测标准 ONVIF RTSP Backchannel (Require: www.onvif.org/ver20/backchannel)
    bool isGo2Rtc = false;
    {
        QTcpSocket socket;
        socket.connectToHost(host, static_cast<quint16>(port));
        if (socket.waitForConnected(timeoutMs)) {
            int cseq = 1;
            QString cachedAuth;
            RtspResponse resp;
            const QString hdrs = QStringLiteral("Accept: application/sdp\r\nRequire: www.onvif.org/ver20/backchannel\r\n");
            if (sendRtspWithAuth(socket,
                                 QStringLiteral("DESCRIBE"),
                                 cleanUri,
                                 cseq,
                                 hdrs,
                                 QByteArray(),
                                 user,
                                 pass,
                                 cachedAuth,
                                 resp,
                                 timeoutMs)
                && resp.statusCode == 200) {
                const QString sdpText = QString::fromUtf8(resp.body);
                isGo2Rtc = sdpText.contains(QStringLiteral("s=go2rtc"), Qt::CaseInsensitive);
                const QString contentBase = resp.headers.value(QStringLiteral("content-base"), cleanUri);
                TalkbackCapability cap = parseBackchannelSdp(sdpText, contentBase);
                if (cap.isSupported()) {
                    cap.streamUrl = rtspUrl.toString();
                    qInfo() << "[CameraTalkback::probe] Detected RTSP Backchannel on" << host
                            << "codec:" << cap.codecName << "rate:" << cap.sampleRate;
                    return cap;
                }
            }
        }
    }

    // 1b. 若服务端是 go2rtc，自动探测带 ?audio=all&backchannel=1（优先探测对应 _raw 源流）
    if (isGo2Rtc) {
        QList<QUrl> candidates;
        const auto makeBackchannelUrl = [](const QUrl &base, bool appendRawSuffix) {
            QUrl u = base;
            if (appendRawSuffix) {
                const QString path = u.path();
                if (!path.isEmpty() && !path.endsWith(QStringLiteral("_raw"))) {
                    u.setPath(path + QStringLiteral("_raw"));
                }
            }
            QUrlQuery q(u);
            if (!q.hasQueryItem(QStringLiteral("audio"))) {
                q.addQueryItem(QStringLiteral("audio"), QStringLiteral("all"));
            }
            q.removeAllQueryItems(QStringLiteral("backchannel"));
            q.addQueryItem(QStringLiteral("backchannel"), QStringLiteral("1"));
            u.setQuery(q);
            return u;
        };

        if (!rtspUrl.path().endsWith(QStringLiteral("_raw"))) {
            candidates.append(makeBackchannelUrl(rtspUrl, true));
        }
        candidates.append(makeBackchannelUrl(rtspUrl, false));

        const int go2rtcTimeout = qMax(timeoutMs, 2500);
        for (const QUrl &candUrl : candidates) {
            QTcpSocket socket;
            socket.connectToHost(host, static_cast<quint16>(port));
            if (!socket.waitForConnected(go2rtcTimeout)) {
                continue;
            }
            const QString candCleanUri = cleanRtspUri(candUrl);
            int cseq = 1;
            QString cachedAuth;
            RtspResponse resp;
            const QString hdrs = QStringLiteral("Accept: application/sdp\r\nRequire: www.onvif.org/ver20/backchannel\r\n");
            if (sendRtspWithAuth(socket,
                                 QStringLiteral("DESCRIBE"),
                                 candCleanUri,
                                 cseq,
                                 hdrs,
                                 QByteArray(),
                                 user,
                                 pass,
                                 cachedAuth,
                                 resp,
                                 go2rtcTimeout)
                && resp.statusCode == 200) {
                const QString contentBase = resp.headers.value(QStringLiteral("content-base"), candCleanUri);
                TalkbackCapability cap = parseBackchannelSdp(QString::fromUtf8(resp.body), contentBase);
                if (cap.isSupported()) {
                    cap.streamUrl = candUrl.toString();
                    qInfo() << "[CameraTalkback::probe] Detected go2rtc RTSP Backchannel on"
                            << host << candUrl.path()
                            << "codec:" << cap.codecName << "rate:" << cap.sampleRate << "ch:" << cap.channels;
                    return cap;
                }
            }
        }
        // go2rtc 服务端无需再探测 TP-Link MULTITRANS
        return none;
    }

    // 2. 再探测 TP-Link 国内 IPC 私有 MULTITRANS 对讲协议 (rtsp://<host>:<port>/multitrans)
    {
        QTcpSocket socket;
        socket.connectToHost(host, static_cast<quint16>(port));
        if (socket.waitForConnected(timeoutMs)) {
            const QString multiUri = QStringLiteral("rtsp://%1:%2/multitrans").arg(host).arg(port);
            const QString uuidHdr = QStringLiteral("X-Client-UUID: %1\r\n")
                                            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
            int cseq = 0;
            QString cachedAuth;
            RtspResponse resp;
            if (sendRtspWithAuth(socket,
                                 QStringLiteral("MULTITRANS"),
                                 multiUri,
                                 cseq,
                                 uuidHdr,
                                 QByteArray(),
                                 user,
                                 pass,
                                 cachedAuth,
                                 resp,
                                 timeoutMs)
                && resp.statusCode == 200
                && !resp.headers.value(QStringLiteral("session")).trimmed().isEmpty()) {
                TalkbackCapability cap;
                cap.protocol = TalkbackProtocol::TpLinkMultitrans;
                cap.streamUrl = rtspUrl.toString();
                cap.controlUrl = multiUri;
                cap.codecName = QStringLiteral("PCMA");
                cap.payloadType = 8;
                cap.sampleRate = 8000;
                cap.channels = 1;
                qInfo() << "[CameraTalkback::probe] Detected TP-Link MULTITRANS talkback on" << host;
                return cap;
            }
        }
    }

    return none;
}

bool CameraTalkbackClient::start(const TalkbackCapability &capability)
{
    stop();

    if (!capability.isSupported()) {
        emit errorOccurred(tr("当前摄像头不支持语音对讲"));
        return false;
    }

    m_capability = capability;
    m_targetRate = capability.sampleRate > 0 ? capability.sampleRate : 8000;
    m_targetChannels = capability.channels > 0 ? capability.channels : 1;
    m_agcGain = 2.0;
    m_gateEnv = 0.25;
    m_hpPrevX[0] = m_hpPrevX[1] = 0.0;
    m_hpPrevY[0] = m_hpPrevY[1] = 0.0;
    m_speakingHangoverMs = 0;
    if (m_localSpeaking.exchange(false, std::memory_order_acq_rel)) {
        emit localSpeakingChanged(false);
    }
    m_sharedQueue = std::make_shared<TalkbackSharedQueue>();

    m_active = true;
    emit activeChanged(true);
    emit statusChanged(tr("正在连接对讲..."));

    if (!startMicCapture(m_targetRate, m_targetChannels)) {
        m_active = false;
        emit activeChanged(false);
        m_sharedQueue.reset();
        return false;
    }

    m_senderThread = new TalkbackSenderThread(m_capability, m_sharedQueue, this);
    connect(m_senderThread, &TalkbackSenderThread::connected,
            this, &CameraTalkbackClient::handleSenderConnected);
    connect(m_senderThread, &TalkbackSenderThread::failed,
            this, &CameraTalkbackClient::handleSenderError);
    connect(m_senderThread, &QThread::finished,
            this, &CameraTalkbackClient::handleSenderFinished);
    m_senderThread->start();
    return true;
}

void CameraTalkbackClient::stop()
{
    stopMicCapture();

    if (m_senderThread) {
        TalkbackSenderThread *thread = m_senderThread;
        m_senderThread = nullptr;
        thread->disconnect(this);
        thread->requestStop();
        if (thread->isRunning()) {
            thread->setParent(nullptr);
            connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        } else {
            thread->deleteLater();
        }
    }

    if (m_sharedQueue) {
        QMutexLocker locker(&m_sharedQueue->mutex);
        m_sharedQueue->pcmQueue.clear();
        m_sharedQueue->cond.wakeAll();
        m_sharedQueue.reset();
    }

    if (m_localSpeaking.exchange(false, std::memory_order_acq_rel)) {
        emit localSpeakingChanged(false);
    }

    if (m_active) {
        m_active = false;
        emit activeChanged(false);
        emit statusChanged(tr("对讲已关闭"));
    }
}

bool CameraTalkbackClient::startMicCapture(int targetRate, int targetChannels)
{
    Q_UNUSED(targetChannels);
    QString err;
    if (!TalkbackMicHub::instance().subscribe(this, targetRate, &err)) {
        emit errorOccurred(err.isEmpty() ? tr("当前平台未启用音频采集支持") : err);
        return false;
    }
    m_micSubscribed = true;
    return true;
}

void CameraTalkbackClient::stopMicCapture()
{
    if (m_micSubscribed) {
        m_micSubscribed = false;
        TalkbackMicHub::instance().unsubscribe(this);
    }
}

void CameraTalkbackClient::enqueuePcm16(const int16_t *samples, int frameCount, int srcRate, int srcChannels)
{
    if (!samples || frameCount <= 0 || srcRate <= 0 || srcChannels <= 0) {
        return;
    }

    const int dstRate = m_targetRate > 0 ? m_targetRate : 8000;
    const int dstCh = m_targetChannels > 0 ? m_targetChannels : 1;

    QByteArray converted;
    if (srcRate == dstRate && srcChannels == dstCh) {
        converted = QByteArray(reinterpret_cast<const char *>(samples),
                               frameCount * dstCh * static_cast<int>(sizeof(int16_t)));
    } else {
        // 下采样使用盒式抗混叠滤波，上采样使用线性插值，零外部依赖
        const int outFrames = qMax(1, static_cast<int>(std::llround(static_cast<double>(frameCount) * dstRate / srcRate)));
        converted.resize(outFrames * dstCh * static_cast<int>(sizeof(int16_t)));
        auto *dst = reinterpret_cast<int16_t *>(converted.data());
        const double ratio = static_cast<double>(srcRate) / static_cast<double>(dstRate);

        auto readSrcSample = [&](int frameIdx, int dstChannel) -> int32_t {
            if (srcChannels == 1) {
                return samples[frameIdx];
            }
            if (dstCh == 1) {
                return (static_cast<int32_t>(samples[frameIdx * srcChannels])
                        + static_cast<int32_t>(samples[frameIdx * srcChannels + 1])) / 2;
            }
            return samples[frameIdx * srcChannels + qMin(dstChannel, srcChannels - 1)];
        };

        for (int i = 0; i < outFrames; ++i) {
            if (srcRate >= dstRate) {
                const int startIdx = qBound(0, static_cast<int>(std::floor(i * ratio)), frameCount - 1);
                const int endIdx = qBound(startIdx + 1, static_cast<int>(std::floor((i + 1) * ratio)), frameCount);
                const int span = qMax(1, endIdx - startIdx);

                for (int ch = 0; ch < dstCh; ++ch) {
                    int64_t acc = 0;
                    for (int s = startIdx; s < endIdx; ++s) {
                        acc += readSrcSample(s, ch);
                    }
                    const long avg = static_cast<long>(acc / span);
                    dst[i * dstCh + ch] = static_cast<int16_t>(std::clamp(avg, -32768L, 32767L));
                }
            } else {
                const double srcPos = i * ratio;
                const int idx0 = qBound(0, static_cast<int>(std::floor(srcPos)), frameCount - 1);
                const int idx1 = qMin(idx0 + 1, frameCount - 1);
                const double frac = srcPos - idx0;

                for (int ch = 0; ch < dstCh; ++ch) {
                    const double s0 = static_cast<double>(readSrcSample(idx0, ch));
                    const double s1 = static_cast<double>(readSrcSample(idx1, ch));
                    const long val = std::lround(s0 + (s1 - s0) * frac);
                    dst[i * dstCh + ch] = static_cast<int16_t>(std::clamp(val, -32768L, 32767L));
                }
            }
        }
    }

    // 直流阻断高通滤波 + 噪声门 + 平滑连续 AGC + 软限幅 + 说话检测（联动下行音频闪避）
    const int totalSamples = converted.size() / static_cast<int>(sizeof(int16_t));
    if (totalSamples > 0) {
        auto *pcm = reinterpret_cast<int16_t *>(converted.data());
        const double hpCoeff = std::exp(-2.0 * kPi * 90.0 / static_cast<double>(qMax(8000, dstRate)));
        int peak = 0;
        double sumSq = 0.0;
        for (int i = 0; i < totalSamples; ++i) {
            const int cIdx = (dstCh > 1) ? qMin(i % dstCh, 1) : 0;
            const double x = static_cast<double>(pcm[i]);
            const double y = x - m_hpPrevX[cIdx] + hpCoeff * m_hpPrevY[cIdx];
            m_hpPrevX[cIdx] = x;
            m_hpPrevY[cIdx] = y;
            const long filtered = std::clamp(std::lrint(y), -32768L, 32767L);
            pcm[i] = static_cast<int16_t>(filtered);
            const int absVal = static_cast<int>(std::abs(filtered));
            if (absVal > peak) {
                peak = absVal;
            }
            sumSq += static_cast<double>(filtered) * static_cast<double>(filtered);
        }
        const double rms = std::sqrt(sumSq / static_cast<double>(totalSamples));
        const int chunkMs = qMax(5, (totalSamples * 1000) / qMax(1, dstRate * dstCh));
        const bool speechBurst = (rms >= 240.0) || (peak >= 850);
        if (speechBurst) {
            m_speakingHangoverMs = 380;
        } else {
            m_speakingHangoverMs = qMax(0, m_speakingHangoverMs - chunkMs);
        }
        const bool speakingNow = (m_speakingHangoverMs > 0);
        if (m_localSpeaking.exchange(speakingNow, std::memory_order_acq_rel) != speakingNow) {
            QMetaObject::invokeMethod(this, [this, speakingNow]() {
                if (m_active) {
                    emit localSpeakingChanged(speakingNow);
                }
            }, Qt::QueuedConnection);
        }

        const double gateTarget = (speakingNow || peak >= 180) ? 1.0 : 0.40;
        const double gateAlpha = (gateTarget > m_gateEnv) ? 0.50 : 0.12;
        m_gateEnv = m_gateEnv + gateAlpha * (gateTarget - m_gateEnv);

        double targetGain = 1.8;
        if ((speakingNow || peak >= 180) && peak > 140) {
            targetGain = qBound(1.0, 21000.0 / static_cast<double>(peak), 3.5);
        } else if (m_agcGain < 1.8) {
            targetGain = m_agcGain;
        }
        // 遇到突发大声快速衰减（attack 0.4），音量回落时缓慢恢复（release 0.08）
        const double alpha = (targetGain < m_agcGain) ? 0.40 : 0.08;
        m_agcGain = m_agcGain + alpha * (targetGain - m_agcGain);

        const double totalGain = m_agcGain * m_gateEnv;
        for (int i = 0; i < totalSamples; ++i) {
            double v = static_cast<double>(pcm[i]) * totalGain;
            if (v > 28000.0) {
                v = 28000.0 + (v - 28000.0) / (1.0 + (v - 28000.0) / 4767.0);
            } else if (v < -28000.0) {
                v = -28000.0 + (v + 28000.0) / (1.0 + (-v - 28000.0) / 4767.0);
            }
            pcm[i] = static_cast<int16_t>(std::clamp(std::lrint(v), -32768L, 32767L));
        }
    }

    // 允许最多 600ms 正常抖动缓冲，避免偶然系统回调抖动被硬砍丢字；极端超限时保留最新 160ms
    const int frameBytes = dstRate * dstCh * static_cast<int>(sizeof(int16_t));
    const int maxQueueBytes = (frameBytes * 6) / 10;
    const int trimKeepBytes = (frameBytes * 16) / 100;
    auto queue = m_sharedQueue;
    if (!queue) {
        return;
    }
    QMutexLocker locker(&queue->mutex);
    queue->pcmQueue.append(converted);
    if (queue->pcmQueue.size() > maxQueueBytes) {
        queue->pcmQueue.remove(0, queue->pcmQueue.size() - trimKeepBytes);
    }
    queue->cond.wakeOne();
}

void CameraTalkbackClient::handleSenderConnected()
{
    if (m_active) {
        emit statusChanged(tr("语音对讲中..."));
    }
}

void CameraTalkbackClient::handleSenderError(const QString &message)
{
    qWarning() << "[CameraTalkback] Error:" << message;
    emit errorOccurred(message);
    stop();
}

void CameraTalkbackClient::handleSenderFinished()
{
    if (sender() == m_senderThread) {
        stop();
    }
}

#include "cameratalkbackclient.moc"
