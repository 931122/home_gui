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
    static TalkbackCapability parseBackchannelSdp(const QString &sdpText, const QString &baseUri);
    static QString buildAuthHeader(const QString &wwwAuth,
                                   const QString &method,
                                   const QString &uri,
                                   const QString &user,
                                   const QString &pass);
    static quint8 encodeAlawSample(int16_t pcm);
    static quint8 encodeUlawSample(int16_t pcm);
    static int16_t decodeAlawSample(quint8 alaw);
    static int16_t decodeUlawSample(quint8 ulaw);

    friend class TalkbackMicHub;
    void enqueuePcm16(const int16_t *samples, int frameCount, int srcRate, int srcChannels);

    bool isActive() const { return m_active; }
    bool localSpeaking() const { return m_localSpeaking.load(std::memory_order_acquire); }
    bool start(const TalkbackCapability &capability);
    void stop();

signals:
    void activeChanged(bool active);
    void localSpeakingChanged(bool speaking);
    void statusChanged(const QString &status);
    void errorOccurred(const QString &error);

private slots:
    void handleSenderConnected();
    void handleSenderError(const QString &message);
    void handleSenderFinished();

private:
    bool startMicCapture(int targetRate, int targetChannels);
    void stopMicCapture();

    TalkbackCapability m_capability;
    bool m_active = false;
    bool m_micSubscribed = false;
    std::atomic<bool> m_localSpeaking{false};
    int m_targetRate = 8000;
    int m_targetChannels = 1;
    double m_agcGain = 2.0;
    double m_gateEnv = 0.25;
    double m_hpPrevX[2] = {0.0, 0.0};
    double m_hpPrevY[2] = {0.0, 0.0};
    int m_speakingHangoverMs = 0;

    std::shared_ptr<TalkbackSharedQueue> m_sharedQueue;
    TalkbackSenderThread *m_senderThread = nullptr;
};

#endif // CAMERATALKBACKCLIENT_H
