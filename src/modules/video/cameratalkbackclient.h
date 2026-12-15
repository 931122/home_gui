#ifndef CAMERATALKBACKCLIENT_H
#define CAMERATALKBACKCLIENT_H

#include <QByteArray>
#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>
#include <QUrl>
#include <atomic>
#include <memory>

#ifdef HOME_GUI_HAS_MULTIMEDIA
#include <QAudioFormat>
class QAudioSource;
class QIODevice;
#elif defined(Q_OS_ANDROID)
#include <aaudio/AAudio.h>
#endif

enum class TalkbackProtocol
{
    None,
    RtspBackchannel,
    TpLinkMultitrans
};

struct TalkbackCapability
{
    TalkbackProtocol protocol = TalkbackProtocol::None;
    QString streamUrl;
    QString controlUrl;
    QString codecName;
    int payloadType = 8;
    int sampleRate = 8000;
    int channels = 1;

    bool isSupported() const { return protocol != TalkbackProtocol::None; }

    bool operator==(const TalkbackCapability &other) const
    {
        return protocol == other.protocol
                && streamUrl == other.streamUrl
                && controlUrl == other.controlUrl
                && codecName == other.codecName
                && payloadType == other.payloadType
                && sampleRate == other.sampleRate
                && channels == other.channels;
    }
    bool operator!=(const TalkbackCapability &other) const { return !(*this == other); }
};

Q_DECLARE_METATYPE(TalkbackCapability)

class TalkbackSenderThread;
struct TalkbackSharedQueue;

class CameraTalkbackClient : public QObject
{
    Q_OBJECT

public:
    explicit CameraTalkbackClient(QObject *parent = nullptr);
    ~CameraTalkbackClient() override;

    static bool isAudioCaptureSupported();
    static TalkbackCapability probe(const QUrl &rtspUrl, int timeoutMs = 2000);

    bool isActive() const { return m_active; }
    bool start(const TalkbackCapability &capability);
    void stop();

signals:
    void activeChanged(bool active);
    void statusChanged(const QString &status);
    void errorOccurred(const QString &error);

private slots:
    void handleMicDataReady();
    void handleSenderConnected();
    void handleSenderError(const QString &message);
    void handleSenderFinished();

private:
    bool startMicCapture(int targetRate, int targetChannels);
    void stopMicCapture();
    void enqueuePcm16(const int16_t *samples, int frameCount, int srcRate, int srcChannels);

#if !defined(HOME_GUI_HAS_MULTIMEDIA) && defined(Q_OS_ANDROID)
    static aaudio_data_callback_result_t androidMicCallback(AAudioStream *stream,
                                                            void *userData,
                                                            void *audioData,
                                                            int32_t numFrames);
#endif

    TalkbackCapability m_capability;
    bool m_active = false;
    int m_targetRate = 8000;
    int m_targetChannels = 1;
    double m_agcGain = 2.0;

    std::shared_ptr<TalkbackSharedQueue> m_sharedQueue;
    TalkbackSenderThread *m_senderThread = nullptr;

#ifdef HOME_GUI_HAS_MULTIMEDIA
    QAudioSource *m_audioSource = nullptr;
    QIODevice *m_audioIo = nullptr;
    QAudioFormat m_micFormat;
#elif defined(Q_OS_ANDROID)
    AAudioStream *m_aaudioStream = nullptr;
    int m_androidMicRate = 16000;
#endif
};

#endif // CAMERATALKBACKCLIENT_H
