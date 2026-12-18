#ifndef VIDEOMODULE_H
#define VIDEOMODULE_H

#include <QHash>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QThread>
#include <QUrl>
#include <atomic>

#include "core/imodule.h"
#include "modules/video/cameratalkbackclient.h"
#include "modules/video/onvifclient.h"

class TalkbackProbeWorker : public QObject
{
    Q_OBJECT

public:
    void setActiveGeneration(quint64 gen) { m_activeGeneration.store(gen, std::memory_order_release); }
    void requestShutdown() { m_shuttingDown.store(true, std::memory_order_release); }

public slots:
    void probeActive(const QUrl &authRtspUrl, quint64 generation);
    void prewarmUrls(const QStringList &urls, quint64 generation);
    void probeUrl(const QUrl &authRtspUrl);

signals:
    void talkbackCapabilityChanged(const QString &urlKey, const TalkbackCapability &capability);
    void cameraTalkbackCapabilityResolved(const QString &urlKey, const TalkbackCapability &capability);

private:
    struct CachedTalkbackEntry
    {
        TalkbackCapability cap;
        qint64 resolvedAtMs = 0;
    };

    QHash<QString, CachedTalkbackEntry> m_cache;
    std::atomic<quint64> m_activeGeneration{0};
    std::atomic<bool> m_shuttingDown{false};
};

class VideoWorker : public QObject
{
    Q_OBJECT

public:
    enum VideoStatus {
        Idle,
        Connecting,
        Detecting,
        Playing,
        ErrorAuth,
        ErrorAddress,
        ErrorTimeout,
        ErrorNetwork,
        ErrorUnknown
    };
    Q_ENUM(VideoStatus)

    quint64 nextGeneration() { return m_generation.fetch_add(1, std::memory_order_acq_rel) + 1; }
    quint64 currentGeneration() const { return m_generation.load(std::memory_order_acquire); }

public slots:
    // 初始化视频模块，必要时做 ONVIF 探测并产出最终流地址。
    void initialize(const VideoConfig &config, quint64 generation = 0);
    // 后台预解析其他 ONVIF 摄像头的流地址与 PTZ 能力，写入缓存以实现零延迟切流。
    void prewarmOnvifCameras(const QList<VideoConfig> &cameras, quint64 generation);
    void shutdown(quint64 generation = 0);
    void abort();
    // PTZ 方向控制和停止命令都从这里下发（严格 FIFO 串行，禁止嵌套事件循环重入倒序）。
    void movePtz(const QString &direction);

signals:
    void streamUriChanged(const QString &streamUri);
    void standbyStreamUrlsChanged(const QStringList &urls);
    void resolvedCameraStreamChanged(const QString &cameraUrl, const QString &streamUrl);
    void resolvedCameraPreviewChanged(const QString &cameraUrl, const QString &previewUrl);
    void onvifAvailabilityChanged(bool available);
    void onvifProfileSwitchSupportedChanged(bool supported);
    void onvifCurrentProfileChanged(const QString &profile);
    void ptzStatusChanged(const QString &status);
    void ptzAvailabilityChanged(bool available);
    void ptzZoomAvailabilityChanged(bool available);
    void activeStreamResolved(const QUrl &authRtspUrl, quint64 generation);
    void prewarmTalkbackRequested(const QStringList &urls, quint64 generation);

private:
    struct CachedOnvifEntry
    {
        OnvifStreamInfo info;
        qint64 resolvedAtMs = 0;
    };

    void resetUnavailable(const QString &ptzStatus);
    void applyResolvedOnvif(const OnvifStreamInfo &streamInfo, quint64 generation);
    void drainPtzQueue();

    VideoConfig m_config;
    QString m_profileToken;
    QString m_ptzServiceUrl;
    OnvifClient *m_onvifClient = nullptr;
    OnvifClient *m_ptzClient = nullptr;
    QHash<QString, CachedOnvifEntry> m_onvifCache;
    QStringList m_ptzQueue;
    std::atomic<quint64> m_generation{0};
    bool m_inOnvifCall = false;
    bool m_inPtzCall = false;
};

class VideoModule : public IModule
{
    Q_OBJECT

public:
    // 对外暴露的视频模块壳，真正耗时逻辑在 VideoWorker 线程里执行。
    explicit VideoModule(GlobalState *globalState, QObject *parent = nullptr);
    ~VideoModule() override;

    QString name() const override;
    void applyConfig(const AppConfig &config) override;
    void start() override;
    void stop() override;
    // 快速切换摄像头：直接中止旧 ONVIF 探测并切换到新配置，避免多一次空 URL 停播周期。
    void switchConfig(const VideoConfig &videoConfig);
    // 这两个接口由 AppController 调用，再转发给工作线程。
    void movePtz(const QString &direction);
    void toggleTalkback();
    void toggleTalkbackForUrl(const QUrl &authRtspUrl);
    void startTalkback();
    void stopTalkback();
    void stopTalkbackForKey(const QString &urlKey);

private:
    void startTalkbackForKey(const QString &urlKey, const TalkbackCapability &cap);
    void syncTalkbackGlobalState();

    VideoConfig m_config;
    QList<VideoConfig> m_cameras;
    QThread m_workerThread;
    VideoWorker *m_worker;
    QThread m_talkbackProbeThread;
    TalkbackProbeWorker *m_talkbackProbeWorker = nullptr;
    QHash<QString, CameraTalkbackClient *> m_talkbackClients;
    QHash<QString, TalkbackCapability> m_probedTalkbackCaps;
    QSet<QString> m_pendingTalkbackStartKeys;
    QString m_activeStreamKey;
    TalkbackCapability m_activeTalkbackCap;
};

#endif
