#ifndef VIDEOITEM_H
#define VIDEOITEM_H

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QTimer>
#include <QUrl>

class QQuickWindow;

class VideoItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString backend READ backend WRITE setBackend NOTIFY backendChanged)
    Q_PROPERTY(QString decoder READ decoder WRITE setDecoder NOTIFY decoderChanged)
    Q_PROPERTY(bool autoPlay READ autoPlay WRITE setAutoPlay NOTIFY autoPlayChanged)
    Q_PROPERTY(bool networkOnline READ networkOnline WRITE setNetworkOnline NOTIFY networkOnlineChanged)
    Q_PROPERTY(QString sharedFrameKey READ sharedFrameKey WRITE setSharedFrameKey NOTIFY sharedFrameKeyChanged)
    Q_PROPERTY(bool publishFrames READ publishFrames WRITE setPublishFrames NOTIFY publishFramesChanged)
    Q_PROPERTY(bool useSharedFrame READ useSharedFrame WRITE setUseSharedFrame NOTIFY useSharedFrameChanged)
    Q_PROPERTY(QStringList standbySources READ standbySources WRITE setStandbySources NOTIFY standbySourcesChanged)
    Q_PROPERTY(QStringList unmutedSources READ unmutedSources WRITE setUnmutedSources NOTIFY unmutedSourcesChanged)
    Q_PROPERTY(bool multiView READ multiView WRITE setMultiView NOTIFY multiViewChanged)
    Q_PROPERTY(bool audioMuted READ audioMuted WRITE setAudioMuted NOTIFY audioMutedChanged)
    Q_PROPERTY(bool audioDucking READ audioDucking WRITE setAudioDucking NOTIFY audioDuckingChanged)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY hasAudioChanged)
    Q_PROPERTY(bool sharedHasAudio READ sharedHasAudio NOTIFY sharedHasAudioChanged)
    Q_PROPERTY(bool hasSharedFrame READ hasSharedFrame NOTIFY hasSharedFrameChanged)
    Q_PROPERTY(bool framePresented READ framePresented NOTIFY framePresentedChanged)
    Q_PROPERTY(QString activeDecoder READ activeDecoder NOTIFY activeDecoderChanged)

public:
    explicit VideoItem(QQuickItem *parent = nullptr);
    ~VideoItem() override;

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

    QString sharedFrameKey() const;
    void setSharedFrameKey(const QString &sharedFrameKey);

    bool publishFrames() const;
    void setPublishFrames(bool publishFrames);

    bool useSharedFrame() const;
    void setUseSharedFrame(bool useSharedFrame);

    QStringList standbySources() const;
    void setStandbySources(const QStringList &sources);

    QStringList unmutedSources() const;
    void setUnmutedSources(const QStringList &sources);

    bool multiView() const;
    void setMultiView(bool active);

    bool audioMuted() const;
    void setAudioMuted(bool muted);
    bool audioDucking() const;
    void setAudioDucking(bool ducking);
    bool hasAudio() const;
    bool sharedHasAudio() const;

    bool framePresented() const;
    bool hasSharedFrame() const;
    QString activeDecoder() const;

signals:
    void sourceChanged();
    void backendChanged();
    void decoderChanged();
    void activeDecoderChanged();
    void autoPlayChanged();
    void networkOnlineChanged();
    void sharedFrameKeyChanged();
    void publishFramesChanged();
    void useSharedFrameChanged();
    void standbySourcesChanged();
    void unmutedSourcesChanged();
    void multiViewChanged();
    void audioMutedChanged();
    void audioDuckingChanged();
    void hasAudioChanged();
    void sharedHasAudioChanged();
    void hasSharedFrameChanged();
    void framePresentedChanged();

public slots:
    void play();
    void stop();
    void refreshSharedFrame();

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *updatePaintNodeData) override;

private slots:
    void handleFrameReady(const QImage &image);
    void handleStandbyFrameReady(const QString &sourceKey, const QImage &image);
    void handleStandbyHasAudioChanged(const QString &sourceKey, bool hasAudio);

private:
    QSize targetFrameSize() const;
    bool isPlaybackAllowedByWindow() const;
    void attachWindowSignals();
    void syncPlaybackState();

    QImage m_image;
    bool m_imageDirty = false;
    class VideoPlayer *m_player;
    QPointer<QQuickWindow> m_connectedWindow;
    QTimer m_resizeRestartTimer;
    QTimer m_sharedFrameTimer;
    QSize m_lastTargetFrameSize;
    QString m_sharedFrameKey;
    QStringList m_standbySources;
    QStringList m_unmutedSources;
    qint64 m_lastSharedInsertMs = 0;
    bool m_desiredAutoPlay = true;
    bool m_publishFrames = false;
    bool m_useSharedFrame = false;
};

#endif
