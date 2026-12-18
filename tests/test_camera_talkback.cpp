#include <QCryptographicHash>
#include <QtTest/QtTest>
#include <QSignalSpy>
#include <cmath>

#include "modules/video/cameratalkbackclient.h"

class TestCameraTalkback : public QObject
{
    Q_OBJECT

private slots:
    void testAlawRoundtrip();
    void testUlawRoundtrip();
    void testParseBackchannelSdpRtsp();
    void testParseBackchannelSdpSendRecvAbsoluteUrl();
    void testBuildAuthHeaderDigestAndBasic();
    void testClientLifecycleGuards();
};

void TestCameraTalkback::testAlawRoundtrip()
{
    const QList<int16_t> samples = {0, 120, -120, 1200, -1200, 8000, -8000, 24000, -24000};
    for (int16_t src : samples) {
        const quint8 encoded = CameraTalkbackClient::encodeAlawSample(src);
        const int16_t decoded = CameraTalkbackClient::decodeAlawSample(encoded);
        const int absErr = std::abs(static_cast<int>(decoded) - static_cast<int>(src));
        const int maxAllowed = qMax(48, std::abs(static_cast<int>(src)) / 10);
        QVERIFY2(absErr <= maxAllowed,
                 qPrintable(QStringLiteral("A-law mismatch src=%1 enc=%2 dec=%3 err=%4")
                            .arg(src).arg(encoded).arg(decoded).arg(absErr)));
    }
}

void TestCameraTalkback::testUlawRoundtrip()
{
    const QList<int16_t> samples = {0, 150, -150, 1500, -1500, 9000, -9000, 26000, -26000};
    for (int16_t src : samples) {
        const quint8 encoded = CameraTalkbackClient::encodeUlawSample(src);
        const int16_t decoded = CameraTalkbackClient::decodeUlawSample(encoded);
        const int absErr = std::abs(static_cast<int>(decoded) - static_cast<int>(src));
        const int maxAllowed = qMax(64, std::abs(static_cast<int>(src)) / 10);
        QVERIFY2(absErr <= maxAllowed,
                 qPrintable(QStringLiteral("u-law mismatch src=%1 enc=%2 dec=%3 err=%4")
                            .arg(src).arg(encoded).arg(decoded).arg(absErr)));
    }
}

void TestCameraTalkback::testParseBackchannelSdpRtsp()
{
    const QString sdp = QStringLiteral(
        "v=0\r\n"
        "o=- 1 1 IN IP4 10.0.0.71\r\n"
        "s=IPC\r\n"
        "a=control:rtsp://10.0.0.71:554/stream1\r\n"
        "m=video 0 RTP/AVP 96\r\n"
        "a=control:trackID=0\r\n"
        "m=audio 0 RTP/AVP 8\r\n"
        "a=rtpmap:8 PCMA/8000\r\n"
        "a=recvonly\r\n"
        "a=control:trackID=1\r\n"
        "m=audio 0 RTP/AVP 0\r\n"
        "a=rtpmap:0 PCMU/8000\r\n"
        "a=sendonly\r\n"
        "a=control:trackID=2\r\n");

    const TalkbackCapability cap = CameraTalkbackClient::parseBackchannelSdp(
            sdp, QStringLiteral("rtsp://10.0.0.71:554/stream1"));
    QVERIFY(cap.isSupported());
    QCOMPARE(cap.protocol, TalkbackProtocol::RtspBackchannel);
    QCOMPARE(cap.codecName, QStringLiteral("PCMU"));
    QCOMPARE(cap.payloadType, 0);
    QCOMPARE(cap.sampleRate, 8000);
    QCOMPARE(cap.channels, 1);
    QCOMPARE(cap.controlUrl, QStringLiteral("rtsp://10.0.0.71:554/stream1/trackID=2"));
}

void TestCameraTalkback::testParseBackchannelSdpSendRecvAbsoluteUrl()
{
    const QString sdp = QStringLiteral(
        "v=0\r\n"
        "m=audio 0 RTP/AVP 8\r\n"
        "a=rtpmap:8 PCMA/8000\r\n"
        "a=sendrecv\r\n"
        "a=control:rtsp://10.0.0.75:554/backchannel/track2\r\n");

    const TalkbackCapability cap = CameraTalkbackClient::parseBackchannelSdp(
            sdp, QStringLiteral("rtsp://10.0.0.75:554/stream1"));
    QVERIFY(cap.isSupported());
    QCOMPARE(cap.codecName, QStringLiteral("PCMA"));
    QCOMPARE(cap.payloadType, 8);
    QCOMPARE(cap.controlUrl, QStringLiteral("rtsp://10.0.0.75:554/backchannel/track2"));
}

void TestCameraTalkback::testBuildAuthHeaderDigestAndBasic()
{
    const QString digestChallenge = QStringLiteral("Digest realm=\"IP Camera\", nonce=\"deadbeef1234\"");
    const QString digestHdr = CameraTalkbackClient::buildAuthHeader(
            digestChallenge,
            QStringLiteral("SETUP"),
            QStringLiteral("rtsp://10.0.0.71:554/stream1/trackID=2"),
            QStringLiteral("admin"),
            QStringLiteral("secret"));

    const auto md5 = [](const QString &s) {
        return QString::fromLatin1(QCryptographicHash::hash(s.toUtf8(), QCryptographicHash::Md5).toHex());
    };
    const QString ha1 = md5(QStringLiteral("admin:IP Camera:secret"));
    const QString ha2 = md5(QStringLiteral("SETUP:rtsp://10.0.0.71:554/stream1/trackID=2"));
    const QString expectedResp = md5(QStringLiteral("%1:deadbeef1234:%2").arg(ha1, ha2));

    QVERIFY(digestHdr.startsWith(QStringLiteral("Authorization: Digest ")));
    QVERIFY(digestHdr.contains(QStringLiteral("response=\"%1\"").arg(expectedResp)));

    const QString basicHdr = CameraTalkbackClient::buildAuthHeader(
            QStringLiteral("Basic realm=\"IPC\""),
            QStringLiteral("DESCRIBE"),
            QStringLiteral("rtsp://10.0.0.71:554/stream1"),
            QStringLiteral("user"),
            QStringLiteral("pass"));
    QCOMPARE(basicHdr, QStringLiteral("Authorization: Basic dXNlcjpwYXNz\r\n"));
}

void TestCameraTalkback::testClientLifecycleGuards()
{
    CameraTalkbackClient client;
    QVERIFY(!client.isActive());
    QVERIFY(!client.localSpeaking());

    QSignalSpy errorSpy(&client, &CameraTalkbackClient::errorOccurred);
    TalkbackCapability none;
    QVERIFY(!client.start(none));
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!client.isActive());
}

QTEST_MAIN(TestCameraTalkback)
#include "test_camera_talkback.moc"
