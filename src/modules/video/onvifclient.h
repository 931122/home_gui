#ifndef ONVIFCLIENT_H
#define ONVIFCLIENT_H

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include "core/appconfig.h"

struct OnvifProfileInfo
{
    QString token;
    QString name;
    int width = 0;
    int height = 0;
    bool zoomSupported = false;
};

struct SelectedOnvifProfile
{
    QString token;
    QString uiProfile;
};

struct OnvifStreamInfo
{
    QString streamUri;
    QString previewStreamUri;
    QString profileToken;
    QString ptzServiceUrl;
    QString currentProfile;
    bool profileSwitchSupported = false;
    bool ptzZoomAvailable = false;
};

class OnvifClient : public QObject
{
    Q_OBJECT

public:
    explicit OnvifClient(QObject *parent = nullptr);

    static bool isOnvifUrl(const QUrl &url);
    static QString deviceServiceUrl(const VideoConfig &config);
    static QHash<QString, QString> parseCapabilities(const QByteArray &xml);
    static bool parseNodesZoomSupport(const QByteArray &xml);
    static QList<OnvifProfileInfo> parseProfiles(const QByteArray &xml);
    static SelectedOnvifProfile selectProfileToken(const QList<OnvifProfileInfo> &profiles,
                                                   const QString &profilePreference);
    static bool supportsProfileSwitch(const QList<OnvifProfileInfo> &profiles);
    static QString extractSoapFault(const QByteArray &xml);

    bool resolveStream(const VideoConfig &config, OnvifStreamInfo &streamInfo);
    bool sendPtzCommand(const VideoConfig &config,
                        const QString &profileToken,
                        const QString &ptzServiceUrl,
                        const QString &command,
                        QString &errorMessage);
    void abortCurrentReply();

private:
    bool sendSoapRequest(const QUrl &url,
                         const QString &action,
                         const QString &securityHeader,
                         const QString &body,
                         QByteArray &responseBody,
                         QString &errorMessage,
                         int timeoutMs = 4000,
                         bool retryOnTimeout = true);
    bool sendSoapRequestOnce(const QUrl &url,
                             const QString &action,
                             const QByteArray &envelope,
                             QByteArray &responseBody,
                             QString &errorMessage,
                             bool &shouldRetry,
                             int timeoutMs);

    class QNetworkAccessManager *m_networkManager = nullptr;
    QPointer<class QNetworkReply> m_currentReply;
    bool m_aborted = false;
};

#endif
