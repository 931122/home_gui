#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest/QtTest>
#include <memory>

#include "modules/video/onvifclient.h"

class TestOnvifClient : public QObject
{
    Q_OBJECT

private slots:
    void testUrlRecognitionAndDeviceService();
    void testParseCapabilities();
    void testParseNodesZoomSupport();
    void testParseProfilesAndZoomFlags();
    void testSelectProfileToken();
    void testPtzCommandValidation();
    void testExtractSoapFault();
    void testPtzRetryAndConnectionClose();
};

void TestOnvifClient::testUrlRecognitionAndDeviceService()
{
    QVERIFY(OnvifClient::isOnvifUrl(QUrl(QStringLiteral("onvif://10.0.0.71:8080"))));
    QVERIFY(OnvifClient::isOnvifUrl(QUrl(QStringLiteral("http://10.0.0.71/onvif/device_service"))));
    QVERIFY(OnvifClient::isOnvifUrl(QUrl(QStringLiteral("https://10.0.0.71:443/onvif/device_service"))));
    QVERIFY(!OnvifClient::isOnvifUrl(QUrl(QStringLiteral("rtsp://10.0.0.71:554/stream1"))));

    VideoConfig cfg;
    cfg.url = QStringLiteral("onvif://10.0.0.71:2020");
    QCOMPARE(OnvifClient::deviceServiceUrl(cfg), QStringLiteral("http://10.0.0.71:2020/onvif/device_service"));

    cfg.url = QStringLiteral("onvif://10.0.0.72/custom/device");
    QCOMPARE(OnvifClient::deviceServiceUrl(cfg), QStringLiteral("http://10.0.0.72:80/custom/device"));

    cfg.url = QStringLiteral("http://10.0.0.73:8899/onvif/device_service");
    QCOMPARE(OnvifClient::deviceServiceUrl(cfg), QStringLiteral("http://10.0.0.73:8899/onvif/device_service"));
}

void TestOnvifClient::testParseCapabilities()
{
    const QByteArray soapXml = R"XML(
        <s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns:tt="http://www.onvif.org/ver10/schema">
          <s:Body>
            <tds:GetCapabilitiesResponse xmlns:tds="http://www.onvif.org/ver10/device/wsdl">
              <tds:Capabilities>
                <tt:Media><tt:XAddr>http://10.0.0.71:8080/onvif/media_service</tt:XAddr></tt:Media>
                <tt:PTZ><tt:XAddr>http://10.0.0.71:8080/onvif/ptz_service</tt:XAddr></tt:PTZ>
              </tds:Capabilities>
            </tds:GetCapabilitiesResponse>
          </s:Body>
        </s:Envelope>
    )XML";

    const QHash<QString, QString> caps = OnvifClient::parseCapabilities(soapXml);
    QCOMPARE(caps.value(QStringLiteral("Media")), QStringLiteral("http://10.0.0.71:8080/onvif/media_service"));
    QCOMPARE(caps.value(QStringLiteral("PTZ")), QStringLiteral("http://10.0.0.71:8080/onvif/ptz_service"));
    QVERIFY(!caps.contains(QStringLiteral("Media2")));
}

void TestOnvifClient::testParseNodesZoomSupport()
{
    const QByteArray zoomSupportedXml = R"XML(
        <tptz:GetNodesResponse xmlns:tptz="http://www.onvif.org/ver20/ptz/wsdl" xmlns:tt="http://www.onvif.org/ver10/schema">
          <tptz:PTZNode token="PTZNodeToken">
            <tt:SupportedPTZSpaces>
              <tt:ContinuousZoomVelocitySpace>
                <tt:XRange><tt:Min>-1.0</tt:Min><tt:Max>1.0</tt:Max></tt:XRange>
              </tt:ContinuousZoomVelocitySpace>
            </tt:SupportedPTZSpaces>
          </tptz:PTZNode>
        </tptz:GetNodesResponse>
    )XML";
    QVERIFY(OnvifClient::parseNodesZoomSupport(zoomSupportedXml));

    const QByteArray degenerateZoomXml = R"XML(
        <tptz:GetNodesResponse xmlns:tptz="http://www.onvif.org/ver20/ptz/wsdl" xmlns:tt="http://www.onvif.org/ver10/schema">
          <tptz:PTZNode token="PTZNodeToken">
            <tt:SupportedPTZSpaces>
              <tt:ContinuousZoomVelocitySpace>
                <tt:XRange><tt:Min>0.0</tt:Min><tt:Max>0.0</tt:Max></tt:XRange>
              </tt:ContinuousZoomVelocitySpace>
            </tt:SupportedPTZSpaces>
          </tptz:PTZNode>
        </tptz:GetNodesResponse>
    )XML";
    QVERIFY(!OnvifClient::parseNodesZoomSupport(degenerateZoomXml));
}

void TestOnvifClient::testParseProfilesAndZoomFlags()
{
    const QByteArray profilesXml = R"XML(
        <trt:GetProfilesResponse xmlns:trt="http://www.onvif.org/ver10/media/wsdl" xmlns:tt="http://www.onvif.org/ver10/schema">
          <trt:Profiles token="profile_1">
            <tt:Name>mainStream</tt:Name>
            <tt:VideoEncoderConfiguration>
              <tt:Resolution><tt:Width>2560</tt:Width><tt:Height>1440</tt:Height></tt:Resolution>
            </tt:VideoEncoderConfiguration>
            <tt:PTZConfiguration token="ptz_1">
              <tt:DefaultContinuousZoomVelocitySpace>http://www.onvif.org/ver10/tptz/ZoomSpaces/VelocityGenericSpace</tt:DefaultContinuousZoomVelocitySpace>
            </tt:PTZConfiguration>
          </trt:Profiles>
          <trt:Profiles token="profile_2">
            <tt:Name>subStream</tt:Name>
            <tt:VideoEncoderConfiguration>
              <tt:Resolution><tt:Width>640</tt:Width><tt:Height>360</tt:Height></tt:Resolution>
            </tt:VideoEncoderConfiguration>
          </trt:Profiles>
        </trt:GetProfilesResponse>
    )XML";

    const QList<OnvifProfileInfo> profiles = OnvifClient::parseProfiles(profilesXml);
    QCOMPARE(profiles.size(), 2);
    QCOMPARE(profiles.at(0).token, QStringLiteral("profile_1"));
    QCOMPARE(profiles.at(0).name, QStringLiteral("mainStream"));
    QCOMPARE(profiles.at(0).width, 2560);
    QCOMPARE(profiles.at(0).height, 1440);
    QVERIFY(profiles.at(0).zoomSupported);

    QCOMPARE(profiles.at(1).token, QStringLiteral("profile_2"));
    QCOMPARE(profiles.at(1).name, QStringLiteral("subStream"));
    QCOMPARE(profiles.at(1).width, 640);
    QCOMPARE(profiles.at(1).height, 360);
    QVERIFY(!profiles.at(1).zoomSupported);
    QVERIFY(OnvifClient::supportsProfileSwitch(profiles));
}

void TestOnvifClient::testSelectProfileToken()
{
    const QList<OnvifProfileInfo> profiles = {
        {QStringLiteral("token_hd"), QStringLiteral("MainStream"), 2560, 1440, true},
        {QStringLiteral("token_sd"), QStringLiteral("MinorStream"), 640, 360, false}
    };

    const SelectedOnvifProfile autoSel = OnvifClient::selectProfileToken(profiles, QStringLiteral("auto"));
    QCOMPARE(autoSel.token, QStringLiteral("token_sd"));
    QCOMPARE(autoSel.uiProfile, QStringLiteral("minor"));

    const SelectedOnvifProfile mainSel = OnvifClient::selectProfileToken(profiles, QStringLiteral("main"));
    QCOMPARE(mainSel.token, QStringLiteral("token_hd"));
    QCOMPARE(mainSel.uiProfile, QStringLiteral("main"));

    const SelectedOnvifProfile minorSel = OnvifClient::selectProfileToken(profiles, QStringLiteral("minor"));
    QCOMPARE(minorSel.token, QStringLiteral("token_sd"));
    QCOMPARE(minorSel.uiProfile, QStringLiteral("minor"));

    const SelectedOnvifProfile exactSel = OnvifClient::selectProfileToken(profiles, QStringLiteral("token_hd"));
    QCOMPARE(exactSel.token, QStringLiteral("token_hd"));
    QCOMPARE(exactSel.uiProfile, QStringLiteral("main"));
}

void TestOnvifClient::testPtzCommandValidation()
{
    OnvifClient client;
    VideoConfig cfg;
    QString err;

    QVERIFY(!client.sendPtzCommand(cfg, QString(), QStringLiteral("http://127.0.0.1:9/ptz"), QStringLiteral("left"), err));
    QVERIFY(!err.isEmpty());

    err.clear();
    QVERIFY(!client.sendPtzCommand(cfg, QStringLiteral("token_1"), QString(), QStringLiteral("left"), err));
    QVERIFY(!err.isEmpty());
}

void TestOnvifClient::testExtractSoapFault()
{
    const QByteArray okXml = R"XML(
        <s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns:tptz="http://www.onvif.org/ver20/ptz/wsdl">
          <s:Body><tptz:ContinuousMoveResponse /></s:Body>
        </s:Envelope>
    )XML";
    QVERIFY(OnvifClient::extractSoapFault(okXml).isEmpty());

    const QByteArray faultXml = R"XML(
        <s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope">
          <s:Body>
            <s:Fault>
              <s:Code><s:Value>s:Receiver</s:Value></s:Code>
              <s:Reason><s:Text xml:lang="en">PTZ motor busy</s:Text></s:Reason>
            </s:Fault>
          </s:Body>
        </s:Envelope>
    )XML";
    QCOMPARE(OnvifClient::extractSoapFault(faultXml), QStringLiteral("PTZ motor busy (s:Receiver)"));
}

void TestOnvifClient::testPtzRetryAndConnectionClose()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));

    int requestCount = 0;
    QByteArray firstHeaders;
    QByteArray lastBody;
    QObject::connect(&server, &QTcpServer::newConnection, this, [&]() {
        while (QTcpSocket *socket = server.nextPendingConnection()) {
            const int seq = ++requestCount;
            auto reqBuf = std::make_shared<QByteArray>();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket, seq, reqBuf]() {
                reqBuf->append(socket->readAll());
                const int headerEnd = reqBuf->indexOf("\r\n\r\n");
                if (headerEnd < 0) {
                    return;
                }
                if (seq == 1) {
                    firstHeaders = reqBuf->left(headerEnd).toLower();
                    // 模拟对端空闲长连接提前关闭，触发 RemoteHostClosedError。
                    socket->abort();
                    socket->deleteLater();
                    return;
                }
                if (!reqBuf->contains("</s:Envelope>")) {
                    return;
                }
                lastBody = reqBuf->mid(headerEnd + 4);
                const QByteArray xml = (seq == 3)
                        ? QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?><s:Envelope xmlns:s=\"http://www.w3.org/2003/05/soap-envelope\"><s:Body><s:Fault><s:Code><s:Value>s:Sender</s:Value></s:Code><s:Reason><s:Text>Limit reached</s:Text></s:Reason></s:Fault></s:Body></s:Envelope>")
                        : QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?><s:Envelope xmlns:s=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:tptz=\"http://www.onvif.org/ver20/ptz/wsdl\"><s:Body><tptz:ContinuousMoveResponse /></s:Body></s:Envelope>");
                const QByteArray resp = QByteArrayLiteral("HTTP/1.1 200 OK\r\nContent-Type: application/soap+xml; charset=utf-8\r\nConnection: close\r\nContent-Length: ")
                        + QByteArray::number(xml.size())
                        + QByteArrayLiteral("\r\n\r\n")
                        + xml;
                socket->write(resp);
                socket->flush();
                socket->disconnectFromHost();
            });
        }
    });

    OnvifClient client;
    VideoConfig cfg;
    QString err;
    const QString ptzUrl = QStringLiteral("http://127.0.0.1:%1/onvif/ptz_service").arg(server.serverPort());

    QVERIFY(client.sendPtzCommand(cfg, QStringLiteral("token_1"), ptzUrl, QStringLiteral("left"), err));
    QCOMPARE(requestCount, 2);
    QVERIFY(firstHeaders.contains("connection: close"));

    err.clear();
    QVERIFY(!client.sendPtzCommand(cfg, QStringLiteral("token_1"), ptzUrl, QStringLiteral("left"), err));
    QVERIFY(err.contains(QStringLiteral("Limit reached")));

    err.clear();
    QVERIFY(client.sendPtzCommand(cfg, QStringLiteral("token_1"), ptzUrl, QStringLiteral("stop_zoom"), err));
    QVERIFY(lastBody.contains("<tptz:PanTilt>false</tptz:PanTilt><tptz:Zoom>true</tptz:Zoom>"));

    err.clear();
    QVERIFY(client.sendPtzCommand(cfg, QStringLiteral("token_1"), ptzUrl, QStringLiteral("stop_pantilt"), err));
    QVERIFY(lastBody.contains("<tptz:PanTilt>true</tptz:PanTilt><tptz:Zoom>false</tptz:Zoom>"));
}

QTEST_MAIN(TestOnvifClient)
#include "test_onvif_client.moc"
