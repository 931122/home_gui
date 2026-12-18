#include "videoitem.h"

#include <QColor>
#include <QDateTime>
#include <QGuiApplication>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QQuickWindow>

#include "modules/video/videoplayer.h"

namespace {

QHash<QString, QImage> &sharedFrames()
{
    static QHash<QString, QImage> frames;
    return frames;
}

QHash<QString, bool> &sharedAudioFlags()
{
    static QHash<QString, bool> audioFlags;
    return audioFlags;
}

QMutex &sharedFramesMutex()
{
    static QMutex mutex;
    return mutex;
}

void removeSharedFrame(const QString &key)
{
    if (key.isEmpty()) {
        return;
    }

    QMutexLocker locker(&sharedFramesMutex());
    sharedFrames().remove(key);
}

QList<VideoItem *> &sharedFrameListeners()
{
    static QList<VideoItem *> listeners;
    return listeners;
}

void notifySharedFrameListeners(const QString &key)
{
    if (key.isEmpty()) {
        return;
    }
    const auto listeners = sharedFrameListeners();
    for (VideoItem *item : listeners) {
        if (item && item->useSharedFrame() && item->sharedFrameKey() == key) {
            QMetaObject::invokeMethod(item, &VideoItem::refreshSharedFrame, Qt::QueuedConnection);
        }
    }
}

void notifySharedAudioListeners(const QString &key)
{
    if (key.isEmpty()) {
        return;
    }
    const auto listeners = sharedFrameListeners();
    for (VideoItem *item : listeners) {
        if (item && item->sharedFrameKey() == key) {
            emit item->sharedHasAudioChanged();
        }
    }
}

}

VideoItem::VideoItem(QQuickItem *parent)
    : QQuickItem(parent)
    , m_player(new VideoPlayer(this))
{
    sharedFrameListeners().append(this);
    qInfo() << "[VideoItem::VideoItem] Instance created!";
    setFlag(ItemHasContents, true);
    // 挂入可见窗口前先不启动解码，避免窗口隐藏或 DPR 未就绪时白拉流
    m_player->setAutoPlay(false);
    m_resizeRestartTimer.setSingleShot(true);
    m_resizeRestartTimer.setInterval(250);
    m_sharedFrameTimer.setInterval(250);
    connect(m_player, &VideoPlayer::frameReady,
            this, &VideoItem::handleFrameReady);
    connect(m_player, &VideoPlayer::standbyFrameReady,
            this, &VideoItem::handleStandbyFrameReady);
    connect(m_player, &VideoPlayer::standbyHasAudioChanged,
            this, &VideoItem::handleStandbyHasAudioChanged);
    connect(m_player, &VideoPlayer::framePresentedChanged,
            this, &VideoItem::framePresentedChanged);
    connect(m_player, &VideoPlayer::activeDecoderChanged,
            this, &VideoItem::activeDecoderChanged);
    connect(m_player, &VideoPlayer::hasAudioChanged,
            this, &VideoItem::hasAudioChanged);
    connect(m_player, &VideoPlayer::hasAudioChanged,
            this, &VideoItem::sharedHasAudioChanged);
    connect(&m_resizeRestartTimer, &QTimer::timeout, this, [this]() {
        if (m_desiredAutoPlay && isPlaybackAllowedByWindow() && !m_player->source().isEmpty()) {
            play();
        }
    });
    connect(&m_sharedFrameTimer, &QTimer::timeout,
            this, &VideoItem::refreshSharedFrame);
    if (qApp) {
        connect(qApp, &QGuiApplication::applicationStateChanged,
                this, [this](Qt::ApplicationState) {
                    syncPlaybackState();
                });
    }
}

VideoItem::~VideoItem()
{
    sharedFrameListeners().removeAll(this);
    stop();
}

QUrl VideoItem::source() const
{
    return m_player->source();
}

void VideoItem::setSource(const QUrl &source)
{
    qInfo() << "[VideoItem::setSource] New source:" << source.toDisplayString(QUrl::RemovePassword)
            << "current player source:" << m_player->source().toDisplayString(QUrl::RemovePassword);
    if (m_player->source() == source) {
        return;
    }

    m_player->setTargetSize(targetFrameSize());
    if (!m_useSharedFrame) {
        // 切流时先丢掉本地旧帧并尝试预填目标路已缓存的待机帧，避免短暂串画面或黑闪。
        const bool hadImage = !m_image.isNull();
        m_lastSharedInsertMs = 0;
        m_image = QImage();
        if (!m_sharedFrameKey.isEmpty() && m_sharedFrameKey == source.toString()) {
            QMutexLocker locker(&sharedFramesMutex());
            const QImage cached = sharedFrames().value(m_sharedFrameKey);
            if (!cached.isNull()) {
                m_image = cached;
            }
        }
        m_imageDirty = true;
        update();
        if (hadImage != !m_image.isNull()) {
            emit framePresentedChanged();
        }
    }
    m_player->setSource(source);
    emit sourceChanged();
}

QString VideoItem::backend() const
{
    return m_player->backend();
}

void VideoItem::setBackend(const QString &backend)
{
    if (m_player->backend() == backend.trimmed().toLower()) {
        return;
    }
    m_player->setBackend(backend);
    emit backendChanged();
}

QString VideoItem::decoder() const
{
    return m_player->decoder();
}

QString VideoItem::activeDecoder() const
{
    return m_player->activeDecoder();
}

void VideoItem::setDecoder(const QString &decoder)
{
    if (m_player->decoder() == decoder.trimmed().toLower()) {
        return;
    }
    m_player->setDecoder(decoder);
    emit decoderChanged();
}

bool VideoItem::autoPlay() const
{
    return m_desiredAutoPlay;
}

void VideoItem::setAutoPlay(bool autoPlay)
{
    qInfo() << "[VideoItem::setAutoPlay]" << autoPlay;
    if (m_desiredAutoPlay == autoPlay) {
        syncPlaybackState();
        return;
    }
    m_desiredAutoPlay = autoPlay;
    syncPlaybackState();
    emit autoPlayChanged();
}

bool VideoItem::networkOnline() const
{
    return m_player->networkOnline();
}

void VideoItem::setNetworkOnline(bool networkOnline)
{
    if (m_player->networkOnline() == networkOnline) {
        return;
    }
    m_player->setNetworkOnline(networkOnline);
    emit networkOnlineChanged();
}

QString VideoItem::sharedFrameKey() const
{
    return m_sharedFrameKey;
}

void VideoItem::setSharedFrameKey(const QString &sharedFrameKey)
{
    const QString nextKey = sharedFrameKey.trimmed();
    if (m_sharedFrameKey == nextKey) {
        return;
    }

    // 切到另一路摄像头时不删除旧路共享帧，多画面退回待机槽位时可无缝保持最后一帧显示；仅清空置空时移除。
    if (m_publishFrames && nextKey.isEmpty() && !m_sharedFrameKey.isEmpty()) {
        removeSharedFrame(m_sharedFrameKey);
    }
    m_sharedFrameKey = nextKey;
    m_lastSharedInsertMs = 0;
    emit sharedFrameKeyChanged();
    emit hasSharedFrameChanged();
    emit sharedHasAudioChanged();
    if (m_useSharedFrame) {
        const bool hadImage = !m_image.isNull();
        m_image = QImage();
        refreshSharedFrame();
        if (hadImage && m_image.isNull()) {
            m_imageDirty = true;
            update();
            emit framePresentedChanged();
        }
    } else if (m_publishFrames && m_image.isNull()
               && !m_sharedFrameKey.isEmpty()
               && m_player->source().toString() == m_sharedFrameKey) {
        QMutexLocker locker(&sharedFramesMutex());
        const QImage cached = sharedFrames().value(m_sharedFrameKey);
        if (!cached.isNull()) {
            m_image = cached;
            m_imageDirty = true;
            update();
            emit framePresentedChanged();
        }
    }
}

bool VideoItem::publishFrames() const
{
    return m_publishFrames;
}

void VideoItem::setPublishFrames(bool publishFrames)
{
    if (m_publishFrames == publishFrames) {
        return;
    }
    m_publishFrames = publishFrames;
    emit publishFramesChanged();
}

bool VideoItem::useSharedFrame() const
{
    return m_useSharedFrame;
}

void VideoItem::setUseSharedFrame(bool useSharedFrame)
{
    if (m_useSharedFrame == useSharedFrame) {
        return;
    }
    m_useSharedFrame = useSharedFrame;
    if (m_useSharedFrame) {
        m_player->setStandbySources({});
        m_player->setUnmutedSources({});
    }
    syncPlaybackState();
    emit useSharedFrameChanged();
}

QStringList VideoItem::unmutedSources() const
{
    return m_unmutedSources;
}

void VideoItem::setUnmutedSources(const QStringList &sources)
{
    if (m_unmutedSources == sources) {
        return;
    }
    m_unmutedSources = sources;
    if (!m_useSharedFrame) {
        m_player->setUnmutedSources(m_unmutedSources);
    }
    emit unmutedSourcesChanged();
}

QStringList VideoItem::standbySources() const
{
    return m_standbySources;
}

void VideoItem::setStandbySources(const QStringList &sources)
{
    if (m_standbySources == sources) {
        return;
    }
    m_standbySources = sources;
    if (!m_useSharedFrame) {
        QList<QUrl> urls;
        urls.reserve(sources.size());
        for (const QString &s : sources) {
            const QUrl u = QUrl::fromUserInput(s.trimmed());
            if (u.isValid() && !u.isEmpty()) {
                urls.append(u);
            }
        }
        m_player->setStandbySources(urls);
    }
    emit standbySourcesChanged();
}

bool VideoItem::framePresented() const
{
    return m_useSharedFrame ? !m_image.isNull() : m_player->framePresented();
}

bool VideoItem::multiView() const
{
    return m_player->multiView();
}

void VideoItem::setMultiView(bool active)
{
    if (m_player->multiView() == active) {
        return;
    }
    m_player->setMultiView(m_useSharedFrame ? false : active);
    emit multiViewChanged();
}

bool VideoItem::audioMuted() const
{
    return m_player->audioMuted();
}

void VideoItem::setAudioMuted(bool muted)
{
    if (m_player->audioMuted() == muted) {
        return;
    }
    m_player->setAudioMuted(muted);
    emit audioMutedChanged();
}

bool VideoItem::audioDucking() const
{
    return m_player->audioDucking();
}

void VideoItem::setAudioDucking(bool ducking)
{
    if (m_player->audioDucking() == ducking) {
        return;
    }
    m_player->setAudioDucking(ducking);
    emit audioDuckingChanged();
}

bool VideoItem::hasAudio() const
{
    return m_player->hasAudio();
}

bool VideoItem::sharedHasAudio() const
{
    if (!m_useSharedFrame && m_player->hasAudio()) {
        return true;
    }
    if (m_sharedFrameKey.isEmpty()) {
        return false;
    }
    QMutexLocker locker(&sharedFramesMutex());
    return sharedAudioFlags().value(m_sharedFrameKey, false);
}

QSGNode *VideoItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    if (m_image.isNull()) {
        delete oldNode;
        return nullptr;
    }

    QSGSimpleTextureNode *node = static_cast<QSGSimpleTextureNode *>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setFiltering(QSGTexture::Linear);
    }

    if (m_imageDirty) {
        QSGTexture *texture = window()->createTextureFromImage(m_image, QQuickWindow::TextureIsOpaque);
        node->setTexture(texture);
        node->setOwnsTexture(true);
        node->markDirty(QSGNode::DirtyMaterial);
        m_imageDirty = false;
    }

    if (node->texture()) {
        const QRectF target = boundingRect();
        const qreal imageRatio = qreal(m_image.width()) / qMax(1, m_image.height());
        const qreal targetRatio = target.width() / qMax<qreal>(1.0, target.height());
        QRectF drawRect = target;
        if (imageRatio > targetRatio) {
            const qreal height = target.width() / imageRatio;
            drawRect.setY(target.y() + (target.height() - height) / 2.0);
            drawRect.setHeight(height);
        } else {
            const qreal width = target.height() * imageRatio;
            drawRect.setX(target.x() + (target.width() - width) / 2.0);
            drawRect.setWidth(width);
        }
        node->setRect(drawRect);
    }

    return node;
}

void VideoItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    const QSize nextSize = targetFrameSize();
    if (nextSize != m_lastTargetFrameSize) {
        m_lastTargetFrameSize = nextSize;
        m_player->setTargetSize(nextSize);
    }
}

void VideoItem::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        attachWindowSignals();
        syncPlaybackState();
    }
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged) {
        const QSize nextSize = targetFrameSize();
        if (nextSize != m_lastTargetFrameSize) {
            m_lastTargetFrameSize = nextSize;
            m_player->setTargetSize(nextSize);
        }
    }
}

void VideoItem::play()
{
    m_resizeRestartTimer.stop();
    if (!isPlaybackAllowedByWindow()) {
        return;
    }
    if (m_useSharedFrame) {
        refreshSharedFrame();
        return;
    }
    m_lastTargetFrameSize = targetFrameSize();
    m_player->play(m_lastTargetFrameSize);
}

void VideoItem::stop()
{
    m_resizeRestartTimer.stop();
    if (m_useSharedFrame) {
        const bool hadImage = !m_image.isNull();
        m_sharedFrameTimer.stop();
        m_image = QImage();
        m_imageDirty = true;
        update();
        if (hadImage) {
            emit framePresentedChanged();
        }
        return;
    }
    m_player->stop();
    m_image = QImage();
    m_imageDirty = true;
    update();
}

void VideoItem::handleFrameReady(const QImage &image)
{
    if (m_useSharedFrame) {
        return;
    }
    m_image = image;
    m_imageDirty = true;
    const QString activeSourceKey = m_player ? m_player->source().toString() : QString();
    if (m_publishFrames && !m_sharedFrameKey.isEmpty() && activeSourceKey == m_sharedFrameKey) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (nowMs - m_lastSharedInsertMs >= 500) { // 缩略图共享帧降频至 2fps，彻底消除每帧高频全局锁竞争
            m_lastSharedInsertMs = nowMs;
            bool becameAvailable = false;
            {
                QMutexLocker locker(&sharedFramesMutex());
                becameAvailable = !sharedFrames().contains(m_sharedFrameKey);
                sharedFrames().insert(m_sharedFrameKey, m_image);
            }
            if (becameAvailable) {
                emit hasSharedFrameChanged();
            }
            notifySharedFrameListeners(m_sharedFrameKey);
        }
    }
    update();
}

void VideoItem::handleStandbyFrameReady(const QString &sourceKey, const QImage &image)
{
    if (sourceKey.isEmpty() || image.isNull()) {
        return;
    }
    {
        QMutexLocker locker(&sharedFramesMutex());
        sharedFrames().insert(sourceKey, image);
    }
    emit hasSharedFrameChanged();
    notifySharedFrameListeners(sourceKey);
}

void VideoItem::handleStandbyHasAudioChanged(const QString &sourceKey, bool hasAudio)
{
    if (sourceKey.isEmpty()) {
        return;
    }
    bool changed = false;
    {
        QMutexLocker locker(&sharedFramesMutex());
        auto &flags = sharedAudioFlags();
        if (!flags.contains(sourceKey) || flags.value(sourceKey) != hasAudio) {
            flags.insert(sourceKey, hasAudio);
            changed = true;
        }
    }
    if (changed) {
        notifySharedAudioListeners(sourceKey);
    }
}

bool VideoItem::hasSharedFrame() const
{
    if (m_sharedFrameKey.isEmpty()) {
        return false;
    }
    QMutexLocker locker(&sharedFramesMutex());
    return sharedFrames().contains(m_sharedFrameKey);
}

void VideoItem::refreshSharedFrame()
{
    if (!m_useSharedFrame || m_sharedFrameKey.isEmpty()) {
        return;
    }

    QImage sharedImage;
    {
        QMutexLocker locker(&sharedFramesMutex());
        sharedImage = sharedFrames().value(m_sharedFrameKey);
    }

    if (!sharedImage.isNull() && sharedImage.cacheKey() != m_image.cacheKey()) {
        const bool wasNull = m_image.isNull();
        m_image = sharedImage;
        m_imageDirty = true;
        update();
        if (wasNull) {
            emit framePresentedChanged();
        }
    }
}

bool VideoItem::isPlaybackAllowedByWindow() const
{
    if (qApp) {
        const Qt::ApplicationState appState = QGuiApplication::applicationState();
        if (appState == Qt::ApplicationHidden || appState == Qt::ApplicationSuspended) {
            return false;
        }
    }

    QQuickWindow *win = window();
    if (!win || !win->isVisible()) {
        return false;
    }
    if (win->windowStates().testFlag(Qt::WindowMinimized) || win->visibility() == QWindow::Minimized) {
        return false;
    }
    return true;
}

void VideoItem::attachWindowSignals()
{
    QQuickWindow *win = window();
    if (m_connectedWindow == win) {
        return;
    }
    if (m_connectedWindow) {
        disconnect(m_connectedWindow, nullptr, this, nullptr);
    }
    m_connectedWindow = win;
    if (m_connectedWindow) {
        connect(m_connectedWindow, &QWindow::visibleChanged, this, [this](bool) {
            syncPlaybackState();
        });
        connect(m_connectedWindow, &QWindow::windowStateChanged, this, [this](Qt::WindowState) {
            syncPlaybackState();
        });
        connect(m_connectedWindow, &QWindow::visibilityChanged, this, [this](QWindow::Visibility) {
            syncPlaybackState();
        });
    }
}

void VideoItem::syncPlaybackState()
{
    const bool allowed = isPlaybackAllowedByWindow();

    if (m_useSharedFrame) {
        if (m_player->autoPlay()) {
            m_player->setAutoPlay(false);
        }
        if (allowed) {
            if (!m_sharedFrameTimer.isActive()) {
                m_sharedFrameTimer.start();
            }
            refreshSharedFrame();
        } else {
            m_sharedFrameTimer.stop();
        }
        return;
    }

    m_sharedFrameTimer.stop();

    const bool effectiveAutoPlay = m_desiredAutoPlay && allowed;
    if (m_player->autoPlay() == effectiveAutoPlay) {
        return;
    }

    if (effectiveAutoPlay) {
        m_lastTargetFrameSize = targetFrameSize();
        m_player->setTargetSize(m_lastTargetFrameSize);
        qInfo() << "[VideoItem] Resuming playback (window visible), source:"
                << m_player->source().toDisplayString(QUrl::RemovePassword);
    } else if (!m_player->source().isEmpty()) {
        qInfo() << "[VideoItem] Pausing playback (window hidden/background), source:"
                << m_player->source().toDisplayString(QUrl::RemovePassword);
    }

    m_player->setAutoPlay(effectiveAutoPlay);
}

QSize VideoItem::targetFrameSize() const
{
    const qreal devicePixelRatio = window() ? qMax<qreal>(1.0, window()->effectiveDevicePixelRatio()) : 1.0;
    const int width = qMax(1, qRound(this->width() * devicePixelRatio));
    const int height = qMax(1, qRound(this->height() * devicePixelRatio));
    if (width > 1 && height > 1) {
        return QSize(width, height);
    }
#if defined(HOME_GUI_CROSS_COMPILE)
    return QSize(640, 360);
#else
    return QSize(1280, 720);
#endif
}
