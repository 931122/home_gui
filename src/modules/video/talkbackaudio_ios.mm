#import "modules/video/talkbackaudio_ios.h"

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <TargetConditionals.h>

#include <QDebug>
#include <QObject>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

struct TalkbackAudioIosPrivate
{
    AVAudioEngine *engine = nil;
    std::mutex mutex;
    TalkbackAudioIosCapture::PcmCallback callback;
    bool running = false;
};

TalkbackAudioIosCapture::TalkbackAudioIosCapture()
    : d(new TalkbackAudioIosPrivate)
{
}

TalkbackAudioIosCapture::~TalkbackAudioIosCapture()
{
    stop();
    delete d;
    d = nullptr;
}

bool TalkbackAudioIosCapture::start(int preferredSampleRate, PcmCallback callback, QString *errorOut)
{
    stop();
    if (!callback) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid PCM callback");
        }
        return false;
    }

    @autoreleasepool {
#if TARGET_OS_IPHONE
        AVAudioSession *session = [AVAudioSession sharedInstance];
        if ([session respondsToSelector:@selector(recordPermission)]) {
            AVAudioSessionRecordPermission perm = [session recordPermission];
            if (perm == AVAudioSessionRecordPermissionDenied) {
                if (errorOut) {
                    *errorOut = QObject::tr("麦克风权限未授予，请在系统设置中允许使用麦克风");
                }
                return false;
            }
            if (perm == AVAudioSessionRecordPermissionUndetermined) {
                [session requestRecordPermission:^(BOOL granted) {
                    qInfo() << "[TalkbackAudioIos] Mic permission result:" << granted;
                }];
                if (errorOut) {
                    *errorOut = QObject::tr("请授予麦克风权限后重试");
                }
                return false;
            }
        }

        NSError *err = nil;
        AVAudioSessionCategoryOptions opts = AVAudioSessionCategoryOptionDefaultToSpeaker
                | AVAudioSessionCategoryOptionAllowBluetooth;
        if (![session setCategory:AVAudioSessionCategoryPlayAndRecord
                             mode:AVAudioSessionModeVoiceChat
                          options:opts
                            error:&err]) {
            qWarning() << "[TalkbackAudioIos] setCategory(VoiceChat) failed:"
                       << (err ? QString::fromNSString(err.localizedDescription) : QStringLiteral("unknown"));
            err = nil;
        }
        if (preferredSampleRate > 0) {
            [session setPreferredSampleRate:static_cast<double>(preferredSampleRate) error:nil];
        }
        [session setPreferredIOBufferDuration:0.02 error:nil];
        if (![session setActive:YES error:&err]) {
            if (errorOut) {
                *errorOut = err
                        ? QString::fromNSString(err.localizedDescription)
                        : QObject::tr("初始化 iOS 音频会话失败");
            }
            return false;
        }
#endif

        AVAudioEngine *engine = [[AVAudioEngine alloc] init];
        AVAudioInputNode *inputNode = [engine inputNode];
        if (!inputNode) {
            if (errorOut) {
                *errorOut = QObject::tr("未检测到 iOS 麦克风输入节点");
            }
            return false;
        }

        NSError *vpErr = nil;
        if ([inputNode respondsToSelector:@selector(setVoiceProcessingEnabled:error:)]) {
            if (![inputNode setVoiceProcessingEnabled:YES error:&vpErr]) {
                qWarning() << "[TalkbackAudioIos] VoiceProcessing AEC enable failed:"
                           << (vpErr ? QString::fromNSString(vpErr.localizedDescription) : QStringLiteral("unknown"));
            }
        }

        AVAudioFormat *hwFormat = [inputNode outputFormatForBus:0];
        if (!hwFormat || hwFormat.sampleRate <= 0 || hwFormat.channelCount == 0) {
            hwFormat = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatFloat32
                                                        sampleRate:(preferredSampleRate > 0 ? preferredSampleRate : 16000)
                                                          channels:1
                                                       interleaved:NO];
        }

        {
            std::lock_guard<std::mutex> lock(d->mutex);
            d->callback = std::move(callback);
            d->engine = engine;
            d->running = true;
        }

        TalkbackAudioIosPrivate *priv = d;
        const double tapSampleRate = hwFormat.sampleRate > 0 ? hwFormat.sampleRate : 16000.0;
        const AVAudioFrameCount bufferFrames = static_cast<AVAudioFrameCount>(std::max(256.0, tapSampleRate * 0.02));

        [inputNode installTapOnBus:0
                        bufferSize:bufferFrames
                            format:hwFormat
                             block:^(AVAudioPCMBuffer *buffer, AVAudioTime *) {
            if (!buffer || buffer.frameLength == 0 || !priv) {
                return;
            }
            std::lock_guard<std::mutex> lock(priv->mutex);
            if (!priv->running || !priv->callback) {
                return;
            }

            const int frames = static_cast<int>(buffer.frameLength);
            const int channels = std::max(1, static_cast<int>(buffer.format.channelCount));
            const int rate = std::max(8000, static_cast<int>(std::llround(buffer.format.sampleRate)));
            std::vector<int16_t> interleaved(static_cast<size_t>(frames * channels));

            if (buffer.int16ChannelData) {
                int16_t *const *chData = buffer.int16ChannelData;
                if (buffer.format.isInterleaved) {
                    std::copy(chData[0], chData[0] + frames * channels, interleaved.begin());
                } else {
                    for (int f = 0; f < frames; ++f) {
                        for (int c = 0; c < channels; ++c) {
                            interleaved[f * channels + c] = chData[c][f];
                        }
                    }
                }
            } else if (buffer.floatChannelData) {
                float *const *chData = buffer.floatChannelData;
                if (buffer.format.isInterleaved) {
                    const float *src = chData[0];
                    for (int i = 0; i < frames * channels; ++i) {
                        const float clamped = std::clamp(src[i], -1.0f, 1.0f);
                        interleaved[i] = static_cast<int16_t>(std::lrintf(clamped * 32767.0f));
                    }
                } else {
                    for (int f = 0; f < frames; ++f) {
                        for (int c = 0; c < channels; ++c) {
                            const float clamped = std::clamp(chData[c][f], -1.0f, 1.0f);
                            interleaved[f * channels + c] = static_cast<int16_t>(std::lrintf(clamped * 32767.0f));
                        }
                    }
                }
            } else {
                return;
            }

            priv->callback(interleaved.data(), frames, rate, channels);
        }];

        NSError *startErr = nil;
        if (![engine startAndReturnError:&startErr]) {
            [inputNode removeTapOnBus:0];
            {
                std::lock_guard<std::mutex> lock(d->mutex);
                d->running = false;
                d->engine = nil;
                d->callback = {};
            }
            if (errorOut) {
                *errorOut = startErr
                        ? QString::fromNSString(startErr.localizedDescription)
                        : QObject::tr("启动 iOS 麦克风采集失败");
            }
            return false;
        }

        qInfo() << "[TalkbackAudioIos] VoiceProcessing capture started: rate=" << hwFormat.sampleRate
                << "ch=" << hwFormat.channelCount;
        return true;
    }
}

void TalkbackAudioIosCapture::stop()
{
    if (!d) {
        return;
    }
    AVAudioEngine *engineToStop = nil;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->running = false;
        d->callback = {};
        engineToStop = d->engine;
        d->engine = nil;
    }
    if (engineToStop) {
        @autoreleasepool {
            AVAudioInputNode *inputNode = [engineToStop inputNode];
            if (inputNode) {
                [inputNode removeTapOnBus:0];
            }
            [engineToStop stop];
        }
    }
}
