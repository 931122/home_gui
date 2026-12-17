#ifndef LIBAVVIDEOBACKEND_H
#define LIBAVVIDEOBACKEND_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QPointer>
#include <QSize>
#include <QThread>
#include <QUrl>
#include <atomic>

#ifdef HOME_GUI_HAS_MULTIMEDIA
#include <QAudioFormat>
class QAudioSink;
class QIODevice;
#endif

#include "modules/video/backends/abstractvideobackend.h"

class LibavDecodeThread : public QThread
{
    Q_OBJECT

public:
    explicit LibavDecodeThread(QObject *parent = nullptr);

    void configure(const QUrl &source, const VideoConfig &config, const QSize &targetSize, bool networkOnline, bool startStandby = false, bool audioMuted = true);
    QUrl source() const;
    void setTargetSize(const QSize &targetSize);
    void setStandby(bool standby);
    bool isStandby() const;
    void setAudioMuted(bool muted);
    bool isAudioMuted() const;
    bool hasAudioStream() const;
    void requestStop();
    void setNetworkOnline(bool online);
    bool stopRequested() const;

signals:
    void frameReady(const QImage &image);
    void standbyFrameReady(const QString &sourceKey, const QImage &image);
    void audioPcmReady(const QByteArray &pcmData, int sampleRate, int channels);
    void hasAudioChanged(bool hasAudio);
    void statusTextChanged(const QString &statusText);
    void errorTextChanged(const QString &errorText);
    void framePresentedChanged(bool framePresented);
    void finished(bool retryable);
    void decoderChanged(const QString &decoderName);

protected:
    void run() override;

private:
    bool openStream(bool &retryable);

    mutable QMutex m_mutex;
    QUrl m_source;
    VideoConfig m_config;
    QSize m_targetSize;
    std::atomic<int> m_targetWidth{0};
    std::atomic<int> m_targetHeight{0};
    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_networkOnline{true};
    std::atomic<bool> m_standby{false};
    std::atomic<bool> m_promoteRequested{false};
    std::atomic<bool> m_audioMuted{true};
    std::atomic<bool> m_hasAudioStream{false};
};

class LibavVideoBackend : public AbstractVideoBackend
{
    Q_OBJECT

public:
    explicit LibavVideoBackend(QObject *parent = nullptr);
    ~LibavVideoBackend() override;

    QString backendName() const override;

public slots:
    void start(const QUrl &source, const VideoConfig &config, const QSize &targetSize) override;
    void stop() override;
    void setNetworkOnline(bool online) override;
    void setTargetSize(const QSize &targetSize) override;
    void setStandbySources(const QList<QUrl> &sources) override;
    void setAudioMuted(bool muted) override;

private:
    void connectActiveThread(LibavDecodeThread *thread);
    void retireThread(LibavDecodeThread *thread);
    void retireCurrentThread();
    void retireAllStandbyThreads();
    void demoteCurrentThreadToStandby();
    void ensureStandbyThreads();
    void handleAudioPcmReady(const QByteArray &pcmData, int sampleRate, int channels);
    void stopAudioOutput();

    QPointer<LibavDecodeThread> m_decodeThread;
    QHash<QString, QPointer<LibavDecodeThread>> m_standbyThreads;
    QList<QPointer<LibavDecodeThread>> m_retiringThreads;
    QList<QUrl> m_standbySources;
    VideoConfig m_lastConfig;
    QSize m_lastTargetSize;
    bool m_activePlaying = false;
    bool m_networkOnline = true;
    bool m_audioMuted = true;
#ifdef HOME_GUI_HAS_MULTIMEDIA
    QAudioSink *m_audioSink = nullptr;
    QIODevice *m_audioIo = nullptr;
    QAudioFormat m_audioSinkFormat;
    int m_audioSourceRate = 0;
    int m_audioSourceChannels = 0;
#endif
};

#endif
