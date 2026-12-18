#include "videomodule.h"

#include <QDateTime>
#include <QDebug>
#include <QMetaObject>
#include <QUrl>

#include "core/globalstate.h"

namespace {

constexpr qint64 kOnvifCacheTtlMs = 15LL * 60 * 1000;

QUrl cameraUrlFromConfig(const VideoConfig &config)
{
    return QUrl::fromUserInput(config.url.trimmed());
}

bool isRtspCameraUrl(const QUrl &url)
{
    const QString scheme = url.scheme().trimmed().toLower();
    return scheme == QStringLiteral("rtsp") || scheme == QStringLiteral("rtsps");
}

QString onvifCacheKey(const VideoConfig &config)
{
    return QStringLiteral("%1|%2|%3|%4")
            .arg(config.url.trimmed(),
                 config.username.trimmed(),
                 config.password,
                 config.onvifProfile.trimmed().toLower());
}

QUrl applyCameraCredentials(const QString &rawUrl, const QString &username, const QString &password)
{
    QUrl url = QUrl::fromUserInput(rawUrl.trimmed());
    if (!url.isValid() || url.isEmpty()) {
        return QUrl();
    }
    if (url.userName().isEmpty() && !username.trimmed().isEmpty()) {
        url.setUserName(username.trimmed());
        if (!password.isEmpty()) {
            url.setPassword(password);
        }
    }
    return url;
}

} // namespace

void TalkbackProbeWorker::probeActive(const QUrl &authRtspUrl, quint64 generation)
{
    if (m_shuttingDown.load(std::memory_order_acquire)) {
        return;
    }
    if (generation != 0 && generation != m_activeGeneration.load(std::memory_order_acquire)) {
        return;
    }
    if (!authRtspUrl.isValid() || authRtspUrl.isEmpty() || !CameraTalkbackClient::isAudioCaptureSupported()) {
        emit talkbackCapabilityChanged(QString(), TalkbackCapability{});
        return;
    }

    const QString key = authRtspUrl.toString();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const auto it = m_cache.constFind(key);
    if (it != m_cache.constEnd() && (nowMs - it->resolvedAtMs) < kOnvifCacheTtlMs) {
        emit cameraTalkbackCapabilityResolved(key, it->cap);
        emit talkbackCapabilityChanged(key, it->cap);
        return;
    }

    // 切到未探测的摄像头时先清空当前页对讲可用标识，再在独立线程异步探测。
    emit talkbackCapabilityChanged(key, TalkbackCapability{});

    const TalkbackCapability cap = CameraTalkbackClient::probe(authRtspUrl, 1500);
    m_cache.insert(key, CachedTalkbackEntry{cap, QDateTime::currentMSecsSinceEpoch()});
    emit cameraTalkbackCapabilityResolved(key, cap);

    if (m_shuttingDown.load(std::memory_order_acquire)) {
        return;
    }
    if (generation != 0 && generation != m_activeGeneration.load(std::memory_order_acquire)) {
        return;
    }
    emit talkbackCapabilityChanged(key, cap);
}

void TalkbackProbeWorker::prewarmUrls(const QStringList &urls, quint64 generation)
{
    if (!CameraTalkbackClient::isAudioCaptureSupported()) {
        return;
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (const QString &urlStr : urls) {
        if (m_shuttingDown.load(std::memory_order_acquire)) {
            return;
        }
        if (generation != 0 && generation != m_activeGeneration.load(std::memory_order_acquire)) {
            return;
        }
        const auto it = m_cache.constFind(urlStr);
        if (it != m_cache.constEnd() && (nowMs - it->resolvedAtMs) < kOnvifCacheTtlMs) {
            emit cameraTalkbackCapabilityResolved(urlStr, it->cap);
            continue;
        }
        const TalkbackCapability cap = CameraTalkbackClient::probe(QUrl(urlStr), 1500);
        m_cache.insert(urlStr, CachedTalkbackEntry{cap, QDateTime::currentMSecsSinceEpoch()});
        emit cameraTalkbackCapabilityResolved(urlStr, cap);
    }
}

void TalkbackProbeWorker::probeUrl(const QUrl &authRtspUrl)
{
    if (m_shuttingDown.load(std::memory_order_acquire)
        || !authRtspUrl.isValid() || authRtspUrl.isEmpty()
        || !CameraTalkbackClient::isAudioCaptureSupported()) {
        return;
    }
    const QString key = authRtspUrl.toString();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const auto it = m_cache.constFind(key);
    if (it != m_cache.constEnd() && (nowMs - it->resolvedAtMs) < kOnvifCacheTtlMs) {
        emit cameraTalkbackCapabilityResolved(key, it->cap);
        return;
    }
    const TalkbackCapability cap = CameraTalkbackClient::probe(authRtspUrl, 1500);
    m_cache.insert(key, CachedTalkbackEntry{cap, QDateTime::currentMSecsSinceEpoch()});
    if (!m_shuttingDown.load(std::memory_order_acquire)) {
        emit cameraTalkbackCapabilityResolved(key, cap);
    }
}

void VideoWorker::applyResolvedOnvif(const OnvifStreamInfo &streamInfo, quint64 generation)
{
    m_profileToken = streamInfo.profileToken;
    m_ptzServiceUrl = streamInfo.ptzServiceUrl;
    const bool ptzAvailable = !m_ptzServiceUrl.isEmpty();
    const bool ptzZoomAvailable = ptzAvailable && streamInfo.ptzZoomAvailable;

    const QUrl authUri = applyCameraCredentials(streamInfo.streamUri, m_config.username, m_config.password);
    if (authUri.isValid() && !authUri.isEmpty()) {
        emit resolvedCameraStreamChanged(m_config.url.trimmed(), authUri.toString());
    }
    const QUrl authPreviewUri = applyCameraCredentials(
            streamInfo.previewStreamUri.isEmpty() ? streamInfo.streamUri : streamInfo.previewStreamUri,
            m_config.username,
            m_config.password);
    if (authPreviewUri.isValid() && !authPreviewUri.isEmpty()) {
        emit resolvedCameraPreviewChanged(m_config.url.trimmed(), authPreviewUri.toString());
    }
    emit streamUriChanged(streamInfo.streamUri);
    emit onvifAvailabilityChanged(true);
    emit onvifProfileSwitchSupportedChanged(streamInfo.profileSwitchSupported);
    emit onvifCurrentProfileChanged(streamInfo.currentProfile);
    emit ptzAvailabilityChanged(ptzAvailable);
    emit ptzZoomAvailabilityChanged(ptzZoomAvailable);
    emit ptzStatusChanged(ptzAvailable ? tr("PTZ idle") : tr("PTZ unavailable"));
    emit activeStreamResolved(authUri, generation);
}

void VideoWorker::initialize(const VideoConfig &config, quint64 generation)
{
    if (generation != 0 && generation != m_generation.load(std::memory_order_acquire)) {
        return;
    }
    if (m_inOnvifCall || m_inPtzCall) {
        abort();
        QMetaObject::invokeMethod(this, [this, config, generation]() {
            initialize(config, generation);
        }, Qt::QueuedConnection);
        return;
    }

    qInfo() << "[VideoWorker::initialize] Starting for URL:" << config.url << "enabled:" << config.enabled;
    m_ptzQueue.clear();
    if (m_ptzClient) {
        m_ptzClient->abortCurrentReply();
    }
    m_config = config;
    m_profileToken.clear();
    m_ptzServiceUrl.clear();

    if (!m_onvifClient) {
        m_onvifClient = new OnvifClient(this);
    }
    if (!m_ptzClient) {
        m_ptzClient = new OnvifClient(this);
    }

    if (!config.enabled) {
        qInfo() << "[VideoWorker::initialize] Video disabled in config";
        resetUnavailable(tr("PTZ disabled"));
        return;
    }

    const QUrl cameraUrl = cameraUrlFromConfig(config);
    if (!cameraUrl.isValid() || cameraUrl.isEmpty()) {
        qWarning() << "[VideoWorker::initialize] Invalid camera URL:" << config.url;
        resetUnavailable(tr("PTZ unavailable"));
        return;
    }

    if (isRtspCameraUrl(cameraUrl)) {
        qInfo() << "[VideoWorker::initialize] RTSP URL detected directly:" << cameraUrl.toString();
        emit streamUriChanged(cameraUrl.toString());
        emit onvifAvailabilityChanged(false);
        emit onvifProfileSwitchSupportedChanged(false);
        emit onvifCurrentProfileChanged(QString());
        emit ptzAvailabilityChanged(false);
        emit ptzZoomAvailabilityChanged(false);
        emit ptzStatusChanged(tr("PTZ unavailable"));
        const QUrl authUri = applyCameraCredentials(cameraUrl.toString(), config.username, config.password);
        emit activeStreamResolved(authUri, generation);
        return;
    }

    if (!OnvifClient::isOnvifUrl(cameraUrl)) {
        qWarning() << "[VideoWorker::initialize] Not an ONVIF URL:" << cameraUrl.toString();
        resetUnavailable(tr("PTZ unavailable"));
        return;
    }

    const QString cacheKey = onvifCacheKey(config);
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const auto cachedIt = m_onvifCache.constFind(cacheKey);
    const bool hasCachedEntry = (cachedIt != m_onvifCache.constEnd() && !cachedIt->info.streamUri.isEmpty());
    const OnvifStreamInfo cachedInfo = hasCachedEntry ? cachedIt->info : OnvifStreamInfo{};
    if (hasCachedEntry && (nowMs - cachedIt->resolvedAtMs) < kOnvifCacheTtlMs) {
        qInfo() << "[VideoWorker::initialize] Using cached ONVIF stream:"
                << QUrl(cachedInfo.streamUri).toDisplayString(QUrl::RemovePassword)
                << "profileToken:" << cachedInfo.profileToken
                << "ptzZoomAvailable:" << cachedInfo.ptzZoomAvailable;
        applyResolvedOnvif(cachedInfo, generation);
        return;
    }

    // 缓存未命中且即将发起网络探测期间，先禁用旧摄像头的 PTZ，避免误操作。
    if (!hasCachedEntry) {
        emit ptzAvailabilityChanged(false);
        emit ptzZoomAvailabilityChanged(false);
    }

    qInfo() << "[VideoWorker::initialize] Resolving stream via ONVIF for:" << cameraUrl.toString();
    OnvifStreamInfo streamInfo;
    m_inOnvifCall = true;
    const bool resolved = m_onvifClient->resolveStream(config, streamInfo);
    m_inOnvifCall = false;
    if (!resolved) {
        if (generation != 0 && generation != m_generation.load(std::memory_order_acquire)) {
            qInfo() << "[VideoWorker::initialize] Superseded by newer camera switch, ignoring aborted ONVIF result";
            return;
        }
        if (hasCachedEntry) {
            qWarning() << "[VideoWorker::initialize] ONVIF refresh failed, reusing cached profile/PTZ for:"
                       << cameraUrl.toString();
            applyResolvedOnvif(cachedInfo, generation);
            return;
        }
        qWarning() << "[VideoWorker::initialize] ONVIF resolveStream failed for:" << cameraUrl.toString();
        resetUnavailable(tr("PTZ unavailable"));
        return;
    }

    m_onvifCache.insert(cacheKey, CachedOnvifEntry{streamInfo, QDateTime::currentMSecsSinceEpoch()});

    if (generation != 0 && generation != m_generation.load(std::memory_order_acquire)) {
        return;
    }

    qInfo() << "[VideoWorker::initialize] ONVIF stream resolved successfully:"
            << QUrl(streamInfo.streamUri).toDisplayString(QUrl::RemovePassword)
            << "profileToken:" << streamInfo.profileToken
            << "ptzAvailable:" << !streamInfo.ptzServiceUrl.isEmpty()
            << "ptzZoomAvailable:" << (!streamInfo.ptzServiceUrl.isEmpty() && streamInfo.ptzZoomAvailable);
    applyResolvedOnvif(streamInfo, generation);
}

void VideoWorker::prewarmOnvifCameras(const QList<VideoConfig> &cameras, quint64 generation)
{
    if (!m_onvifClient) {
        m_onvifClient = new OnvifClient(this);
    }
    QStringList standbyUrls;
    const auto appendUniqueUrl = [&standbyUrls](const QUrl &u) {
        if (!u.isValid() || u.isEmpty()) {
            return;
        }
        const QString s = u.toString();
        if (!standbyUrls.contains(s)) {
            standbyUrls.append(s);
        }
    };

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (const VideoConfig &cam : cameras) {
        if (generation != m_generation.load(std::memory_order_acquire)) {
            return;
        }
        if (!cam.enabled) {
            continue;
        }
        const QUrl url = cameraUrlFromConfig(cam);
        if (!url.isValid() || url.isEmpty()) {
            continue;
        }
        if (isRtspCameraUrl(url)) {
            appendUniqueUrl(applyCameraCredentials(url.toString(), cam.username, cam.password));
            continue;
        }
        if (!OnvifClient::isOnvifUrl(url)) {
            continue;
        }
        const QString key = onvifCacheKey(cam);
        const auto it = m_onvifCache.constFind(key);
        if (it != m_onvifCache.constEnd()
            && !it->info.streamUri.isEmpty()
            && (nowMs - it->resolvedAtMs) < kOnvifCacheTtlMs) {
            const QUrl authUri = applyCameraCredentials(it->info.streamUri, cam.username, cam.password);
            appendUniqueUrl(authUri);
            if (authUri.isValid() && !authUri.isEmpty()) {
                emit resolvedCameraStreamChanged(cam.url.trimmed(), authUri.toString());
            }
            const QUrl authPreviewUri = applyCameraCredentials(
                    it->info.previewStreamUri.isEmpty() ? it->info.streamUri : it->info.previewStreamUri,
                    cam.username,
                    cam.password);
            if (authPreviewUri.isValid() && !authPreviewUri.isEmpty()) {
                emit resolvedCameraPreviewChanged(cam.url.trimmed(), authPreviewUri.toString());
            }
            continue;
        }
        OnvifStreamInfo info;
        m_inOnvifCall = true;
        const bool resolved = m_onvifClient->resolveStream(cam, info);
        m_inOnvifCall = false;
        if (resolved && !info.streamUri.isEmpty()) {
            m_onvifCache.insert(key, CachedOnvifEntry{info, QDateTime::currentMSecsSinceEpoch()});
            const QUrl authUri = applyCameraCredentials(info.streamUri, cam.username, cam.password);
            appendUniqueUrl(authUri);
            if (authUri.isValid() && !authUri.isEmpty()) {
                emit resolvedCameraStreamChanged(cam.url.trimmed(), authUri.toString());
            }
            const QUrl authPreviewUri = applyCameraCredentials(
                    info.previewStreamUri.isEmpty() ? info.streamUri : info.previewStreamUri,
                    cam.username,
                    cam.password);
            if (authPreviewUri.isValid() && !authPreviewUri.isEmpty()) {
                emit resolvedCameraPreviewChanged(cam.url.trimmed(), authPreviewUri.toString());
            }
            qInfo() << "[VideoWorker::prewarmOnvifCameras] Pre-cached ONVIF camera:" << cam.cameraName
                    << "zoom:" << info.ptzZoomAvailable;
        }
    }

    if (generation == m_generation.load(std::memory_order_acquire) && !standbyUrls.isEmpty()) {
        emit standbyStreamUrlsChanged(standbyUrls);
        // 对讲预探测交给独立线程，彻底避免阻塞 VideoWorker 的 PTZ 控制与切流。
        emit prewarmTalkbackRequested(standbyUrls, generation);
    }
}

void VideoWorker::abort()
{
    m_ptzQueue.clear();
    if (m_onvifClient) {
        m_onvifClient->abortCurrentReply();
    }
    if (m_ptzClient) {
        m_ptzClient->abortCurrentReply();
    }
}

void VideoWorker::shutdown(quint64 generation)
{
    if (generation != 0 && generation != m_generation.load(std::memory_order_acquire)) {
        return;
    }
    abort();
    m_ptzQueue.clear();
    if (m_ptzClient) {
        m_ptzClient->abortCurrentReply();
    }
    m_profileToken.clear();
    m_ptzServiceUrl.clear();
    emit streamUriChanged(QString());
    emit onvifAvailabilityChanged(false);
    emit onvifProfileSwitchSupportedChanged(false);
    emit onvifCurrentProfileChanged(QString());
    emit ptzAvailabilityChanged(false);
    emit ptzZoomAvailabilityChanged(false);
    emit ptzStatusChanged(tr("PTZ stopped"));
    emit activeStreamResolved(QUrl(), generation);
}

void VideoWorker::movePtz(const QString &direction)
{
    if (!m_config.enabled || m_ptzServiceUrl.isEmpty()) {
        qWarning() << "[VideoWorker::movePtz] Ignored" << direction
                   << "enabled:" << m_config.enabled << "ptzServiceUrl:" << m_ptzServiceUrl;
        emit ptzStatusChanged(tr("PTZ unavailable"));
        return;
    }

    QString command = direction.trimmed().toLower();
    if (command.isEmpty()) {
        command = QStringLiteral("stop");
    }
    if (m_profileToken.isEmpty()) {
        emit ptzStatusChanged(tr("PTZ profile missing"));
        return;
    }

    // 合并相邻重复方向，同时严格保留 移动 -> stop 的顺序。
    if (!m_ptzQueue.isEmpty() && m_ptzQueue.last() == command) {
        return;
    }
    m_ptzQueue.append(command);

    // OnvifClient::sendSoapRequest 使用 QEventLoop；若当前已在发 PTZ 请求，直接入队返回，
    // 禁止重入导致 stop 抢在 ContinuousMove 之前执行或指令倒序。
    if (m_inPtzCall) {
        return;
    }

    drainPtzQueue();
}

void VideoWorker::drainPtzQueue()
{
    if (!m_ptzClient) {
        m_ptzClient = new OnvifClient(this);
    }
    m_inPtzCall = true;
    while (!m_ptzQueue.isEmpty()) {
        const QString command = m_ptzQueue.takeFirst();
        if (!m_config.enabled || m_ptzServiceUrl.isEmpty() || m_profileToken.isEmpty()) {
            m_ptzQueue.clear();
            break;
        }

        const VideoConfig cfg = m_config;
        const QString token = m_profileToken;
        const QString ptzUrl = m_ptzServiceUrl;
        QString errorMessage;
        const bool isStopCommand = (command == QStringLiteral("stop")
                                    || command == QStringLiteral("stop_pantilt")
                                    || command == QStringLiteral("stop_zoom"));
        if (!m_ptzClient->sendPtzCommand(cfg, token, ptzUrl, command, errorMessage)) {
            if (isStopCommand) {
                emit ptzStatusChanged(tr("PTZ stop failed: %1").arg(errorMessage));
            } else if (command == QStringLiteral("home")) {
                emit ptzStatusChanged(tr("PTZ home failed: %1").arg(errorMessage));
            } else if (errorMessage == QStringLiteral("unknown PTZ command")) {
                emit ptzStatusChanged(tr("PTZ unknown command"));
            } else {
                emit ptzStatusChanged(tr("PTZ %1 failed: %2").arg(command, errorMessage));
            }
            qWarning() << "[VideoWorker::movePtz] Command" << command << "failed:" << errorMessage;
            continue;
        }

        if (isStopCommand) {
            emit ptzStatusChanged(tr("PTZ stopped"));
        } else if (command == QStringLiteral("home")) {
            emit ptzStatusChanged(tr("PTZ moving home"));
        } else if (command == QStringLiteral("zoom_in")) {
            emit ptzStatusChanged(tr("PTZ zooming in"));
        } else if (command == QStringLiteral("zoom_out")) {
            emit ptzStatusChanged(tr("PTZ zooming out"));
        } else {
            emit ptzStatusChanged(tr("PTZ moving %1").arg(command));
        }
        qInfo() << "[VideoWorker::movePtz] Command" << command << "succeeded on" << ptzUrl;
    }
    m_inPtzCall = false;
}

void VideoWorker::resetUnavailable(const QString &ptzStatus)
{
    emit streamUriChanged(QString());
    emit onvifAvailabilityChanged(false);
    emit onvifProfileSwitchSupportedChanged(false);
    emit onvifCurrentProfileChanged(QString());
    emit ptzAvailabilityChanged(false);
    emit ptzZoomAvailabilityChanged(false);
    emit ptzStatusChanged(ptzStatus);
    emit activeStreamResolved(QUrl(), m_generation.load(std::memory_order_acquire));
}

VideoModule::VideoModule(GlobalState *globalState, QObject *parent)
    : IModule(globalState, parent)
    , m_worker(new VideoWorker)
    , m_talkbackProbeWorker(new TalkbackProbeWorker)
{
    qRegisterMetaType<TalkbackCapability>("TalkbackCapability");

    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    m_talkbackProbeWorker->moveToThread(&m_talkbackProbeThread);
    connect(&m_talkbackProbeThread, &QThread::finished, m_talkbackProbeWorker, &QObject::deleteLater);

    connect(m_worker, &VideoWorker::streamUriChanged, globalState, &GlobalState::setVideoStreamUrl);
    connect(m_worker, &VideoWorker::standbyStreamUrlsChanged, globalState, &GlobalState::setStandbyVideoStreamUrls);
    connect(m_worker, &VideoWorker::resolvedCameraStreamChanged, globalState, &GlobalState::setResolvedCameraStreamUrl);
    connect(m_worker, &VideoWorker::resolvedCameraPreviewChanged, globalState, &GlobalState::setResolvedCameraPreviewUrl);
    connect(m_worker, &VideoWorker::onvifAvailabilityChanged, globalState, &GlobalState::setOnvifAvailable);
    connect(m_worker, &VideoWorker::onvifProfileSwitchSupportedChanged, globalState, &GlobalState::setOnvifProfileSwitchSupported);
    connect(m_worker, &VideoWorker::onvifCurrentProfileChanged, globalState, &GlobalState::setOnvifCurrentProfile);
    connect(m_worker, &VideoWorker::ptzStatusChanged, globalState, &GlobalState::setPtzStatus);
    connect(m_worker, &VideoWorker::ptzAvailabilityChanged, globalState, &GlobalState::setPtzAvailable);
    connect(m_worker, &VideoWorker::ptzZoomAvailabilityChanged, globalState, &GlobalState::setPtzZoomAvailable);

    connect(m_worker, &VideoWorker::activeStreamResolved,
            m_talkbackProbeWorker, &TalkbackProbeWorker::probeActive, Qt::QueuedConnection);
    connect(m_worker, &VideoWorker::prewarmTalkbackRequested,
            m_talkbackProbeWorker, &TalkbackProbeWorker::prewarmUrls, Qt::QueuedConnection);

    connect(m_talkbackProbeWorker, &TalkbackProbeWorker::cameraTalkbackCapabilityResolved, this,
            [this, globalState](const QString &urlKey, const TalkbackCapability &capability) {
        m_probedTalkbackCaps.insert(urlKey, capability);
        if (globalState) {
            globalState->setResolvedCameraTalkback(urlKey, capability.isSupported());
        }
        if (m_pendingTalkbackStartKeys.remove(urlKey) && capability.isSupported()) {
            startTalkbackForKey(urlKey, capability);
        }
    });

    connect(m_talkbackProbeWorker, &TalkbackProbeWorker::talkbackCapabilityChanged, this,
            [this, globalState](const QString &urlKey, const TalkbackCapability &capability) {
        m_activeStreamKey = urlKey;
        m_activeTalkbackCap = capability;
        if (globalState) {
            globalState->setTalkbackAvailable(capability.isSupported());
        }
    });

    // 小爱对讲或 VoIP 通话占用麦克风时，自动停止摄像头语音对讲。
    connect(globalState, &GlobalState::intercomRecordingChanged, this, [this, globalState]() {
        if (globalState && globalState->intercomRecording()) {
            stopTalkback();
        }
    });
    connect(globalState, &GlobalState::voipStateChanged, this, [this, globalState]() {
        if (globalState && globalState->voipActive()) {
            stopTalkback();
        }
    });

    m_workerThread.start();
    m_talkbackProbeThread.start();
}

VideoModule::~VideoModule()
{
    if (m_talkbackProbeWorker) {
        m_talkbackProbeWorker->requestShutdown();
    }
    stop();
    m_workerThread.quit();
    m_workerThread.wait();
    m_talkbackProbeThread.quit();
    if (!m_talkbackProbeThread.wait(3000)) {
        m_talkbackProbeThread.terminate();
        m_talkbackProbeThread.wait();
    }
}

QString VideoModule::name() const
{
    return QStringLiteral("video");
}

void VideoModule::applyConfig(const AppConfig &config)
{
    m_config = config.video;
    m_cameras = config.cameras;
}

void VideoModule::start()
{
    const quint64 gen = m_worker->nextGeneration();
    if (m_talkbackProbeWorker) {
        m_talkbackProbeWorker->setActiveGeneration(gen);
    }
    const VideoConfig config = m_config;
    const QList<VideoConfig> cameras = m_cameras;
    qInfo() << "[VideoModule::start] Invoking VideoWorker::initialize with url:" << config.url;
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, config, cameras, gen]() {
        worker->initialize(config, gen);
        if (cameras.size() > 1) {
            worker->prewarmOnvifCameras(cameras, gen);
        }
    }, Qt::QueuedConnection);
}

void VideoModule::switchConfig(const VideoConfig &videoConfig)
{
    // 切换当前控制/查看的摄像头时，不强制关闭已开启的对讲通道，允许跨路同时保持声音与对讲。
    m_config = videoConfig;
    if (!m_worker) {
        return;
    }
    const quint64 gen = m_worker->nextGeneration();
    if (m_talkbackProbeWorker) {
        m_talkbackProbeWorker->setActiveGeneration(gen);
    }
    const VideoConfig config = m_config;
    qInfo() << "[VideoModule::switchConfig] Switching camera to url:" << config.url;
    QMetaObject::invokeMethod(m_worker, [worker = m_worker]() {
        worker->abort();
    }, Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, config, gen]() {
        worker->initialize(config, gen);
    }, Qt::QueuedConnection);
}

void VideoModule::stop()
{
    stopTalkback();
    if (m_worker) {
        const quint64 gen = m_worker->nextGeneration();
        if (m_talkbackProbeWorker) {
            m_talkbackProbeWorker->setActiveGeneration(gen);
        }
        QMetaObject::invokeMethod(m_worker, [worker = m_worker]() {
            worker->abort();
        }, Qt::QueuedConnection);
        QMetaObject::invokeMethod(m_worker, [worker = m_worker, gen]() {
            worker->shutdown(gen);
        }, Qt::QueuedConnection);
    }
}

void VideoModule::movePtz(const QString &direction)
{
    QMetaObject::invokeMethod(m_worker, "movePtz", Qt::QueuedConnection,
                              Q_ARG(QString, direction));
}

void VideoModule::syncTalkbackGlobalState()
{
    GlobalState *gs = globalState();
    if (!gs) {
        return;
    }
    QStringList activeUrls;
    bool anySpeaking = false;
    for (auto it = m_talkbackClients.constBegin(); it != m_talkbackClients.constEnd(); ++it) {
        CameraTalkbackClient *client = it.value();
        if (client && client->isActive()) {
            activeUrls.append(it.key());
            anySpeaking = anySpeaking || client->localSpeaking();
        }
    }
    gs->setActiveTalkbackUrls(activeUrls);
    gs->setTalkbackActive(!activeUrls.isEmpty());
    gs->setTalkbackSpeaking(anySpeaking);
}

void VideoModule::startTalkbackForKey(const QString &urlKey, const TalkbackCapability &cap)
{
    if (urlKey.isEmpty() || !cap.isSupported()) {
        return;
    }
    CameraTalkbackClient *client = m_talkbackClients.value(urlKey, nullptr);
    if (!client) {
        client = new CameraTalkbackClient(this);
        m_talkbackClients.insert(urlKey, client);
        connect(client, &CameraTalkbackClient::activeChanged, this, [this](bool) {
            syncTalkbackGlobalState();
        });
        connect(client, &CameraTalkbackClient::localSpeakingChanged, this, [this](bool) {
            syncTalkbackGlobalState();
        });
        connect(client, &CameraTalkbackClient::statusChanged, this, [this](const QString &status) {
            if (globalState()) {
                globalState()->setTalkbackStatus(status);
            }
        });
        connect(client, &CameraTalkbackClient::errorOccurred, this, [this](const QString &err) {
            if (globalState()) {
                globalState()->setTalkbackStatus(err);
            }
            syncTalkbackGlobalState();
        });
    }
    if (!client->isActive()) {
        client->start(cap);
    }
    syncTalkbackGlobalState();
}

void VideoModule::toggleTalkback()
{
    if (m_activeStreamKey.isEmpty()) {
        return;
    }
    toggleTalkbackForUrl(QUrl(m_activeStreamKey));
}

void VideoModule::toggleTalkbackForUrl(const QUrl &authRtspUrl)
{
    if (!authRtspUrl.isValid() || authRtspUrl.isEmpty()) {
        return;
    }
    const QString key = authRtspUrl.toString();
    CameraTalkbackClient *existing = m_talkbackClients.value(key, nullptr);
    if (existing && existing->isActive()) {
        stopTalkbackForKey(key);
        return;
    }
    if (m_probedTalkbackCaps.contains(key)) {
        const TalkbackCapability cap = m_probedTalkbackCaps.value(key);
        if (cap.isSupported()) {
            startTalkbackForKey(key, cap);
            return;
        }
    }
    if (key == m_activeStreamKey && m_activeTalkbackCap.isSupported()) {
        startTalkbackForKey(key, m_activeTalkbackCap);
        return;
    }
    if (m_talkbackProbeWorker) {
        m_pendingTalkbackStartKeys.insert(key);
        QMetaObject::invokeMethod(m_talkbackProbeWorker, "probeUrl", Qt::QueuedConnection,
                                  Q_ARG(QUrl, authRtspUrl));
    }
}

void VideoModule::startTalkback()
{
    if (!m_activeStreamKey.isEmpty() && m_activeTalkbackCap.isSupported()) {
        startTalkbackForKey(m_activeStreamKey, m_activeTalkbackCap);
    }
}

void VideoModule::stopTalkbackForKey(const QString &urlKey)
{
    m_pendingTalkbackStartKeys.remove(urlKey);
    CameraTalkbackClient *client = m_talkbackClients.value(urlKey, nullptr);
    if (client) {
        client->stop();
    }
    syncTalkbackGlobalState();
}

void VideoModule::stopTalkback()
{
    m_pendingTalkbackStartKeys.clear();
    const auto clients = m_talkbackClients.values();
    for (CameraTalkbackClient *client : clients) {
        if (client) {
            client->stop();
        }
    }
    syncTalkbackGlobalState();
}
