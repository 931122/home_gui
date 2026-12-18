#ifndef VIDEOPLAYER_H
#define VIDEOPLAYER_H

#include <QImage>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUrl>

#include "core/appconfig.h"

class AbstractVideoBackend;

class VideoPlayer : public QObject
{
    Q_OBJECT

public:
    explicit VideoPlayer(QObject *parent = nullptr);
    ~VideoPlayer() override;

    QUrl source() const;
    void setSource(const QUrl &source);

    QString backend() const;
    void setBackend(const QString &backend);

    QString decoder() const;
    void setDecoder(const QString &decoder);

    bool autoPlay() const;
    void setAutoPlay(bool autoPlay);

    bool networkOnline() const;
    void setNetworkOnline(bool networkOnline);

    bool framePresented() const;
    QString activeDecoder() const;
    bool audioMuted() const;
    void setAudioMuted(bool muted);
    bool audioDucking() const;
    void setAudioDucking(bool ducking);
    bool multiView() const;
    void setMultiView(bool active);
    bool hasAudio() const;

public slots:
    void play(const QSize &targetSize);
    void stop();
    void setTargetSize(const QSize &targetSize);
    void setStandbySources(const QList<QUrl> &sources);
    void setUnmutedSources(const QStringList &sources);

signals:
    void sourceChanged();
    void backendChanged();
    void decoderChanged();
    void activeDecoderChanged(const QString &activeDecoder);
    void autoPlayChanged();
    void networkOnlineChanged();
    void framePresentedChanged();
    void frameReady(const QImage &image);
    void standbyFrameReady(const QString &sourceKey, const QImage &image);
    void standbyHasAudioChanged(const QString &sourceKey, bool hasAudio);
    void audioMutedChanged();
    void audioDuckingChanged();
    void multiViewChanged();
    void hasAudioChanged();

private slots:
    void restartPlayback();
    void handleBackendFrame(const QImage &image);
    void handleBackendFinished(bool retryable);
    void handleBackendDecoderChanged(const QString &decoderName);
    void setHasAudio(bool hasAudio);

private:
    void ensureBackend();
    void resetFrameState();
    void setFramePresented(bool framePresented);

    QUrl m_source;
    QString m_backend = QStringLiteral("auto");
    QString m_decoder = QStringLiteral("auto");
    QString m_activeDecoder;
    bool m_autoPlay = true;
    bool m_networkOnline = true;
    bool m_framePresented = false;
    bool m_audioMuted = true;
    bool m_audioDucking = false;
    bool m_multiView = false;
    bool m_hasAudio = false;
    QSize m_targetSize = QSize(640, 360);
    QList<QUrl> m_standbySources;
    QStringList m_unmutedSources;
    QTimer m_restartTimer;
    AbstractVideoBackend *m_videoBackend = nullptr;
    bool m_stopRequested = true;
};

#endif
