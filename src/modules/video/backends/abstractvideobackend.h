#ifndef ABSTRACTVIDEOBACKEND_H
#define ABSTRACTVIDEOBACKEND_H

#include <QImage>
#include <QList>
#include <QObject>
#include <QSize>
#include <QUrl>

#include "core/appconfig.h"

class AbstractVideoBackend : public QObject
{
    Q_OBJECT

public:
    explicit AbstractVideoBackend(QObject *parent = nullptr) : QObject(parent) {}
    ~AbstractVideoBackend() override = default;

    virtual QString backendName() const = 0;

public slots:
    virtual void start(const QUrl &source, const VideoConfig &config, const QSize &targetSize) = 0;
    virtual void stop() = 0;
    virtual void setNetworkOnline(bool online) = 0;
    virtual void setTargetSize(const QSize &targetSize) { Q_UNUSED(targetSize); }
    virtual void setStandbySources(const QList<QUrl> &sources) { Q_UNUSED(sources); }
    virtual void setUnmutedSources(const QStringList &sources) { Q_UNUSED(sources); }
    virtual void setMultiViewActive(bool active) { Q_UNUSED(active); }
    virtual void setAudioMuted(bool muted) { Q_UNUSED(muted); }
    virtual void setAudioDucking(bool ducking) { Q_UNUSED(ducking); }

signals:
    void frameReady(const QImage &image);
    void standbyFrameReady(const QString &sourceKey, const QImage &image);
    void standbyHasAudioChanged(const QString &sourceKey, bool hasAudio);
    void statusTextChanged(const QString &statusText);
    void errorTextChanged(const QString &errorText);
    void framePresentedChanged(bool framePresented);
    void finished(bool retryable);
    void decoderChanged(const QString &decoderName);
    void hasAudioChanged(bool hasAudio);
};

#endif
