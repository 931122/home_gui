#import "audiorecorder_ios.h"
#import "audiorecorder.h"

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include <QDebug>
#include <QtEndian>
#include <cmath>

namespace {

static AVAudioRecorder *sAudioRecorder = nil;
static NSString *sPcmFilePath = nil;

static void releaseRecorder()
{
    if (sAudioRecorder) {
        if ([sAudioRecorder isRecording]) {
            [sAudioRecorder stop];
        }
#if !__has_feature(objc_arc)
        [sAudioRecorder release];
#endif
        sAudioRecorder = nil;
    }
}

static NSString *getRecordFilePath()
{
    if (!sPcmFilePath) {
        NSString *tempDir = NSTemporaryDirectory();
        sPcmFilePath = [[tempDir stringByAppendingPathComponent:@"home_gui_intercom.wav"] copy];
    }
    return sPcmFilePath;
}

} // namespace

namespace AudioRecorderIos {

void requestPermissionIfNeeded()
{
    @autoreleasepool {
        AVAudioSession *session = [AVAudioSession sharedInstance];
        if ([session respondsToSelector:@selector(recordPermission)]) {
            if ([session recordPermission] == AVAudioSessionRecordPermissionUndetermined) {
                [session requestRecordPermission:^(BOOL granted) {
                    qInfo() << "[AudioRecorderIos] Pre-request mic permission result:" << granted;
                }];
            }
        }
    }
}

bool startRecording(AudioRecorder *recorder)
{
    if (!recorder) {
        return false;
    }

    @autoreleasepool {
        AVAudioSession *session = [AVAudioSession sharedInstance];
        NSError *err = nil;

        // Check permission if explicitly denied
        if ([session respondsToSelector:@selector(recordPermission)]) {
            AVAudioSessionRecordPermission perm = [session recordPermission];
            if (perm == AVAudioSessionRecordPermissionDenied) {
                qWarning() << "[AudioRecorderIos] Microphone permission denied";
                emit recorder->errorOccurred(QObject::tr("麦克风权限未授予，请在系统设置中允许使用麦克风"));
                return false;
            } else if (perm == AVAudioSessionRecordPermissionUndetermined) {
                [session requestRecordPermission:^(BOOL granted) {
                    qInfo() << "[AudioRecorderIos] Mic permission request result:" << granted;
                }];
                emit recorder->errorOccurred(QObject::tr("请授予麦克风权限后重试"));
                return false;
            }
        }

        // Configure audio session
        AVAudioSessionCategoryOptions opts = AVAudioSessionCategoryOptionDefaultToSpeaker | AVAudioSessionCategoryOptionAllowBluetooth;
        [session setCategory:AVAudioSessionCategoryPlayAndRecord withOptions:opts error:&err];
        if (err) {
            qWarning() << "[AudioRecorderIos] setCategory failed:" << QString::fromNSString(err.localizedDescription);
            err = nil;
        }

        [session setActive:YES error:&err];
        if (err) {
            qWarning() << "[AudioRecorderIos] setActive failed:" << QString::fromNSString(err.localizedDescription);
            emit recorder->errorOccurred(QObject::tr("初始化音频会话失败: %1").arg(QString::fromNSString(err.localizedDescription)));
            return false;
        }

        // Stop any previous recording
        releaseRecorder();

        NSString *filePath = getRecordFilePath();
        [[NSFileManager defaultManager] removeItemAtPath:filePath error:nil];
        NSURL *url = [NSURL fileURLWithPath:filePath];

        NSDictionary *settings = @{
            AVFormatIDKey: @(kAudioFormatLinearPCM),
            AVSampleRateKey: @(16000.0),
            AVNumberOfChannelsKey: @(1),
            AVLinearPCMBitDepthKey: @(16),
            AVLinearPCMIsBigEndianKey: @NO,
            AVLinearPCMIsFloatKey: @NO,
            AVLinearPCMIsNonInterleaved: @NO
        };

        sAudioRecorder = [[AVAudioRecorder alloc] initWithURL:url settings:settings error:&err];
        if (err || !sAudioRecorder) {
            releaseRecorder();
            [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil];
            qWarning() << "[AudioRecorderIos] AVAudioRecorder init failed:" << (err ? QString::fromNSString(err.localizedDescription) : "unknown");
            emit recorder->errorOccurred(QObject::tr("创建录音器失败: %1").arg(err ? QString::fromNSString(err.localizedDescription) : QString()));
            return false;
        }

        [sAudioRecorder setMeteringEnabled:YES];
        if (![sAudioRecorder prepareToRecord]) {
            qWarning() << "[AudioRecorderIos] prepareToRecord failed";
        }

        if (![sAudioRecorder record]) {
            releaseRecorder();
            [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil];
            qWarning() << "[AudioRecorderIos] record failed";
            emit recorder->errorOccurred(QObject::tr("启动录音失败"));
            return false;
        }

        qInfo() << "[AudioRecorderIos] AVAudioRecorder started recording to" << QString::fromNSString(filePath);
        return true;
    }
}

QByteArray stopRecording()
{
    @autoreleasepool {
        if (!sAudioRecorder) {
            return QByteArray();
        }

        releaseRecorder();

        NSString *filePath = getRecordFilePath();
        NSData *fileData = [NSData dataWithContentsOfFile:filePath];
        [[NSFileManager defaultManager] removeItemAtPath:filePath error:nil];

        AVAudioSession *session = [AVAudioSession sharedInstance];
        NSError *err = nil;
        [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:&err];

        if (!fileData || [fileData length] == 0) {
            qWarning() << "[AudioRecorderIos] Recorded file is empty or not found at" << QString::fromNSString(filePath);
            return QByteArray();
        }

        const char *raw = reinterpret_cast<const char *>([fileData bytes]);
        const int totalLen = static_cast<int>([fileData length]);
        qInfo() << "[AudioRecorderIos] Total recorded WAV bytes:" << totalLen;

        // 按 RIFF WAV 块结构遍历提取 data chunk，避免误匹配元数据或包含尾部 chunk
        QByteArray pcmData;
        if (totalLen >= 12 && memcmp(raw, "RIFF", 4) == 0 && memcmp(raw + 8, "WAVE", 4) == 0) {
            int offset = 12;
            while (offset + 8 <= totalLen) {
                const quint32 chunkSize = qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(raw + offset + 4));
                const int payloadStart = offset + 8;
                const int available = totalLen - payloadStart;
                const int clampedSize = static_cast<int>(qMin<quint64>(chunkSize, static_cast<quint64>(qMax(0, available))));
                if (memcmp(raw + offset, "data", 4) == 0) {
                    pcmData = QByteArray(raw + payloadStart, clampedSize);
                    break;
                }
                const quint64 step = 8ULL + static_cast<quint64>(chunkSize) + (chunkSize & 1U);
                if (step == 0 || static_cast<quint64>(offset) + step > static_cast<quint64>(totalLen)) {
                    break;
                }
                offset += static_cast<int>(step);
            }
        }
        if (pcmData.isEmpty()) {
            if (totalLen > 44) {
                pcmData = QByteArray(raw + 44, totalLen - 44);
            } else {
                pcmData = QByteArray(raw, totalLen);
            }
        }

        qInfo() << "[AudioRecorderIos] Extracted raw 16kHz mono PCM bytes:" << pcmData.size();
        return pcmData;
    }
}

void cancelRecording()
{
    @autoreleasepool {
        releaseRecorder();

        NSString *filePath = getRecordFilePath();
        [[NSFileManager defaultManager] removeItemAtPath:filePath error:nil];

        AVAudioSession *session = [AVAudioSession sharedInstance];
        NSError *err = nil;
        [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:&err];
    }
}

qreal currentAudioLevel()
{
    @autoreleasepool {
        if (!sAudioRecorder || ![sAudioRecorder isRecording]) {
            return 0.0;
        }
        [sAudioRecorder updateMeters];
        float power = [sAudioRecorder averagePowerForChannel:0];
        // Convert dB (-60 dB to 0 dB) to 0.0 - 1.0 linear level
        if (power < -60.0f) {
            return 0.0;
        }
        if (power >= 0.0f) {
            return 1.0;
        }
        return static_cast<qreal>((power + 60.0f) / 60.0f);
    }
}

} // namespace AudioRecorderIos
