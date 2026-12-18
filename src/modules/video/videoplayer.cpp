#include "modules/video/videoplayer.h"

#include "modules/video/backends/abstractvideobackend.h"
#include "modules/video/videobackendfactory.h"

VideoPlayer::VideoPlayer(QObject *parent)
    : QObject(parent)
{
    m_restartTimer.setInterval(1200);
    m_restartTimer.setSingleShot(true);
    connect(&m_restartTimer, &QTimer::timeout, this, &VideoPlayer::restartPlayback);
}

VideoPlayer::~VideoPlayer()
{
    stop();
}

QUrl VideoPlayer::source() const
{
    return m_source;
}

void VideoPlayer::setSource(const QUrl &source)
{
    if (m_source == source) {
        return;
    }

    const bool willSwitchDirectly = m_autoPlay && m_networkOnline && source.isValid() && !source.isEmpty();
    if (m_videoBackend) {
        m_restartTimer.stop();
        if (!willSwitchDirectly) {
            m_videoBackend->stop();
        }
        setFramePresented(false);
    }

    m_source = source;
    emit sourceChanged();

    if (m_autoPlay) {
        play(m_targetSize);
    }
}

QString VideoPlayer::backend() const
{
    return m_backend;
}

void VideoPlayer::setBackend(const QString &backend)
{
    const QString normalized = backend.trimmed().toLower();
    const QString nextBackend = normalized.isEmpty() ? QStringLiteral("auto") : normalized;
    if (m_backend == nextBackend) {
        return;
    }

    m_backend = nextBackend;
    emit backendChanged();
    ensureBackend();
    if (m_autoPlay) {
        play(m_targetSize);
    }
}

QString VideoPlayer::decoder() const
{
    return m_decoder;
}

QString VideoPlayer::activeDecoder() const
{
    return m_activeDecoder;
}

void VideoPlayer::setDecoder(const QString &decoder)
{
    const QString normalized = decoder.trimmed().toLower();
    const QString nextDecoder = normalized.isEmpty() ? QStringLiteral("auto") : normalized;
    if (m_decoder == nextDecoder) {
        return;
    }

    m_decoder = nextDecoder;
    emit decoderChanged();
    if (m_autoPlay) {
        play(m_targetSize);
    }
}

bool VideoPlayer::autoPlay() const
{
    return m_autoPlay;
}

void VideoPlayer::setAutoPlay(bool autoPlay)
{
    if (m_autoPlay == autoPlay) {
        return;
    }

    m_autoPlay = autoPlay;
    emit autoPlayChanged();
    if (m_autoPlay) {
        play(m_targetSize);
    } else {
        stop();
    }
}

bool VideoPlayer::networkOnline() const
{
    return m_networkOnline;
}

void VideoPlayer::setNetworkOnline(bool networkOnline)
{
    if (m_networkOnline == networkOnline) {
        return;
    }

    m_networkOnline = networkOnline;
    emit networkOnlineChanged();
    if (m_videoBackend) {
        m_videoBackend->setNetworkOnline(networkOnline);
    }
    if (networkOnline) {
        if (m_autoPlay) {
            play(m_targetSize);
        }
    } else {
        stop();
        resetFrameState();
    }
}

bool VideoPlayer::framePresented() const
{
    return m_framePresented;
}

bool VideoPlayer::audioMuted() const
{
    return m_audioMuted;
}

void VideoPlayer::setAudioMuted(bool muted)
{
    if (m_audioMuted == muted) {
        return;
    }
    m_audioMuted = muted;
    if (m_videoBackend) {
        m_videoBackend->setAudioMuted(m_audioMuted);
    }
    emit audioMutedChanged();
}

bool VideoPlayer::audioDucking() const
{
    return m_audioDucking;
}

void VideoPlayer::setAudioDucking(bool ducking)
{
    if (m_audioDucking == ducking) {
        return;
    }
    m_audioDucking = ducking;
    if (m_videoBackend) {
        m_videoBackend->setAudioDucking(m_audioDucking);
    }
    emit audioDuckingChanged();
}

bool VideoPlayer::multiView() const
{
    return m_multiView;
}

void VideoPlayer::setMultiView(bool active)
{
    if (m_multiView == active) {
        return;
    }
    m_multiView = active;
    if (m_videoBackend) {
        m_videoBackend->setMultiViewActive(m_multiView);
    }
    emit multiViewChanged();
}

bool VideoPlayer::hasAudio() const
{
    return m_hasAudio;
}

void VideoPlayer::play(const QSize &targetSize)
{
    m_targetSize = targetSize.isValid() ? targetSize : QSize(640, 360);
    m_stopRequested = false;

    qInfo() << "[VideoPlayer::play] source:" << m_source.toDisplayString()
            << "autoPlay:" << m_autoPlay
            << "networkOnline:" << m_networkOnline
            << "targetSize:" << m_targetSize;

    if (!m_networkOnline) {
        qWarning() << "[VideoPlayer::play] Ignored because networkOffline";
        resetFrameState();
        return;
    }
    if (!m_source.isValid() || m_source.isEmpty()) {
        qWarning() << "[VideoPlayer::play] Ignored because source is empty or invalid";
        resetFrameState();
        return;
    }

    ensureBackend();
    if (!m_videoBackend) {
        qWarning() << "[VideoPlayer::play] Ignored because no videoBackend created";
        return;
    }

    m_restartTimer.stop();
    setFramePresented(false);

    VideoConfig config;
    config.backend = m_backend;
    config.decoder = m_decoder;
    qInfo() << "[VideoPlayer::play] Calling backend->start with backend:" << m_backend << "decoder:" << m_decoder;
    m_videoBackend->start(m_source, config, m_targetSize);
}

void VideoPlayer::stop()
{
    m_stopRequested = true;
    m_restartTimer.stop();
    if (m_videoBackend) {
        m_videoBackend->stop();
    }
    resetFrameState();
}

void VideoPlayer::setTargetSize(const QSize &targetSize)
{
    if (!targetSize.isValid() || targetSize.width() <= 0 || targetSize.height() <= 0) {
        return;
    }
    if (m_targetSize == targetSize) {
        return;
    }
    m_targetSize = targetSize;
    if (m_videoBackend) {
        m_videoBackend->setTargetSize(m_targetSize);
    }
}

void VideoPlayer::setStandbySources(const QList<QUrl> &sources)
{
    if (m_standbySources == sources) {
        return;
    }
    m_standbySources = sources;
    if (m_videoBackend) {
        m_videoBackend->setStandbySources(m_standbySources);
    }
}

void VideoPlayer::setUnmutedSources(const QStringList &sources)
{
    if (m_unmutedSources == sources) {
        return;
    }
    m_unmutedSources = sources;
    if (m_videoBackend) {
        m_videoBackend->setUnmutedSources(m_unmutedSources);
    }
}

void VideoPlayer::restartPlayback()
{
    if (m_autoPlay && m_networkOnline && !m_source.isEmpty()) {
        play(m_targetSize);
    }
}

void VideoPlayer::handleBackendFrame(const QImage &image)
{
    if (m_stopRequested) {
        return;
    }
    setFramePresented(true);
    emit frameReady(image);
}

void VideoPlayer::handleBackendFinished(bool retryable)
{
    if (m_stopRequested) {
        return;
    }
    if (!m_networkOnline) {
        resetFrameState();
        return;
    }
    if (!retryable) {
        setFramePresented(false);
        return;
    }
    if (m_autoPlay && !m_source.isEmpty()) {
        setFramePresented(false);
        m_restartTimer.start();
    }
}

void VideoPlayer::ensureBackend()
{
    const QString requestedBackend = m_backend.trimmed().isEmpty()
            ? QStringLiteral("auto")
            : m_backend.trimmed().toLower();
    const QString resolvedBackend = requestedBackend == QStringLiteral("auto")
            ? VideoBackendFactory::defaultBackendName()
            : requestedBackend;
    if (m_videoBackend && m_videoBackend->backendName() == resolvedBackend) {
        return;
    }

    if (m_videoBackend) {
        m_videoBackend->stop();
        delete m_videoBackend;
        m_videoBackend = nullptr;
    }

    m_videoBackend = VideoBackendFactory::create(requestedBackend, this);
    if (!m_videoBackend) {
        return;
    }

    connect(m_videoBackend, &AbstractVideoBackend::frameReady,
            this, &VideoPlayer::handleBackendFrame);
    connect(m_videoBackend, &AbstractVideoBackend::standbyFrameReady,
            this, &VideoPlayer::standbyFrameReady);
    connect(m_videoBackend, &AbstractVideoBackend::standbyHasAudioChanged,
            this, &VideoPlayer::standbyHasAudioChanged);
    connect(m_videoBackend, &AbstractVideoBackend::framePresentedChanged,
            this, &VideoPlayer::setFramePresented);
    connect(m_videoBackend, &AbstractVideoBackend::decoderChanged,
            this, &VideoPlayer::handleBackendDecoderChanged);
    connect(m_videoBackend, &AbstractVideoBackend::finished,
            this, &VideoPlayer::handleBackendFinished);
    connect(m_videoBackend, &AbstractVideoBackend::hasAudioChanged,
            this, &VideoPlayer::setHasAudio);
    m_videoBackend->setNetworkOnline(m_networkOnline);
    m_videoBackend->setAudioMuted(m_audioMuted);
    m_videoBackend->setAudioDucking(m_audioDucking);
    m_videoBackend->setMultiViewActive(m_multiView);
    if (!m_standbySources.isEmpty()) {
        m_videoBackend->setStandbySources(m_standbySources);
    }
    if (!m_unmutedSources.isEmpty()) {
        m_videoBackend->setUnmutedSources(m_unmutedSources);
    }
}

void VideoPlayer::setHasAudio(bool hasAudio)
{
    if (m_hasAudio == hasAudio) {
        return;
    }
    m_hasAudio = hasAudio;
    emit hasAudioChanged();
}

void VideoPlayer::handleBackendDecoderChanged(const QString &decoderName)
{
    if (m_activeDecoder == decoderName) {
        return;
    }
    m_activeDecoder = decoderName;
    emit activeDecoderChanged(m_activeDecoder);
}

void VideoPlayer::resetFrameState()
{
    setFramePresented(false);
}

void VideoPlayer::setFramePresented(bool framePresented)
{
    if (m_framePresented == framePresented) {
        return;
    }
    m_framePresented = framePresented;
    emit framePresentedChanged();
}
