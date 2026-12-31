// Сокетный уровень SyncServer на QTest (fix/369, 393, 421, 432).
// Реальный loopback: HTTP ping/404/битый запрос/лимит заголовков,
// stop() закрывает активные сокеты, UDP-discovery отвечает с эхом nonce.
#include <QtTest>
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QNetworkDatagram>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QEventLoop>

#include "libraries/sync/SyncServer.h"
#include "libraries/sync/SyncHttp.h"
#include "libraries/sync/SyncDiscovery.h"
#include "models/appConfig/AppConfig.h"

extern AppConfig mytetraConfig;

class TestSyncServer : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void pingAndNotFound(void);
    void badRequests(void);
    void stopClosesActiveSockets(void);
    void discoveryReplyEchoesNonce(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;

    static quint16 freePort(void);
    static QByteArray sendHttp(quint16 port, const QByteArray &request,
                               int timeoutMs=3000);
};

void TestSyncServer::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    // syncDbg читает настройку из mytetraConfig.m_conf
    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("server.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
}

void TestSyncServer::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

quint16 TestSyncServer::freePort(void)
{
    QTcpServer probe;

    if(!probe.listen(QHostAddress::LocalHost, 0))
        return 0;

    const quint16 port=probe.serverPort();
    probe.close();
    return port;
}

QByteArray TestSyncServer::sendHttp(quint16 port, const QByteArray &request,
                                    int timeoutMs)
{
    QTcpSocket sock;
    QByteArray response;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);

    QObject::connect(&sock, &QTcpSocket::readyRead, &loop, [&]() {
        response+=sock.readAll();

        // Дождаться полного тела по Content-Length (keep-alive не рвется)
        const int headerEnd=response.indexOf("\r\n\r\n");

        if(headerEnd>=0)
        {
            int len=0;
            const QByteArray head=response.left(headerEnd);

            for(const QByteArray &line : head.split('\n'))
                if(line.toLower().startsWith("content-length:"))
                    len=line.mid(line.indexOf(':')+1).trimmed().toInt();

            if(response.size()>=headerEnd+4+len)
                loop.quit();
        }
    });

    QObject::connect(&sock, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);

    sock.connectToHost(QHostAddress::LocalHost, port);

    // Ждем подключения (короткий вложенный цикл событий)
    if(!sock.waitForConnected(1000))
        return QByteArray();

    sock.write(request);
    sock.flush();
    loop.exec();

    return response;
}

void TestSyncServer::pingAndNotFound(void)
{
    const quint16 port=freePort();
    QVERIFY(port!=0);

    SyncServer server;
    QVERIFY(server.start(port));
    QVERIFY(server.isRunning());

    // /ping встроен: service/proto, без версии приложения (fix/369)
    const QByteArray ping=sendHttp(port,
        "GET /ping HTTP/1.1\r\nHost: x\r\n\r\n");
    QVERIFY2(ping.startsWith("HTTP/1.1 200 OK"), ping.constData());
    const int bodyStart=ping.indexOf("\r\n\r\n")+4;
    QVERIFY(bodyStart>=4);
    const QJsonObject pingBody=
        QJsonDocument::fromJson(ping.mid(bodyStart)).object();
    QCOMPARE(pingBody.value(QStringLiteral("service")).toString(),
             QStringLiteral("mytetrasync"));
    QCOMPARE(pingBody.value(QStringLiteral("proto")).toString(),
             QStringLiteral("sync/1"));
    QVERIFY2(!pingBody.contains(QStringLiteral("version")),
             "ping must not leak app version");

    // Неизвестный маршрут — 404 + JSON error
    const QByteArray unknown=sendHttp(port,
        "POST /no-such-route HTTP/1.1\r\nContent-Length: 2\r\n\r\n{}");
    QVERIFY2(unknown.startsWith("HTTP/1.1 404 Not Found"), unknown.constData());
    QVERIFY(unknown.contains("unknown route"));

    server.stop();
    QVERIFY(!server.isRunning());
}

void TestSyncServer::badRequests(void)
{
    const quint16 port=freePort();
    QVERIFY(port!=0);

    SyncServer server;
    QVERIFY(server.start(port));

    // Битый JSON
    const QByteArray badJson=sendHttp(port,
        "POST /ping HTTP/1.1\r\nContent-Length: 7\r\n\r\n{broken");
    QVERIFY2(badJson.startsWith("HTTP/1.1 400 Bad Request"),
             badJson.constData());

    // Заголовки больше лимита (fix/411/432)
    QByteArray over="POST /ping HTTP/1.1\r\nX: ";
    over.append(QByteArray(SyncHttp::maxHeaderBytes+10, 'a'));
    over.append("\r\n\r\n");
    const QByteArray badHeaders=sendHttp(port, over);
    QVERIFY2(badHeaders.startsWith("HTTP/1.1 400 Bad Request"),
             badHeaders.constData());

    // Content-Length больше допустимого тела
    const QByteArray huge="POST /ping HTTP/1.1\r\nContent-Length: "
        +QByteArray::number(SyncHttp::maxBodyBytes+1)+"\r\n\r\n";
    const QByteArray badBody=sendHttp(port, huge);
    QVERIFY2(badBody.startsWith("HTTP/1.1 400 Bad Request"),
             badBody.constData());

    server.stop();
}

void TestSyncServer::stopClosesActiveSockets(void)
{
    const quint16 port=freePort();
    QVERIFY(port!=0);

    SyncServer server;
    QVERIFY(server.start(port));

    QTcpSocket sock;
    sock.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(sock.waitForConnected(1000));

    // Частичный запрос: соединение висит в activeSockets/pendingRequests
    sock.write("POST /ping HTTP/1.1\r\nContent-Length: 100\r\n\r\n");
    sock.flush();
    QCoreApplication::processEvents();
    QTest::qWait(50);

    // stop() обязан закрыть уже установленный сокет (fix/393)
    server.stop();

    QTRY_VERIFY_WITH_TIMEOUT(
        sock.state()==QAbstractSocket::UnconnectedState, 2000);
    QVERIFY(!server.isRunning());
}

void TestSyncServer::discoveryReplyEchoesNonce(void)
{
    const quint16 port=freePort();
    QVERIFY(port!=0);

    SyncServer server;
    server.setDiscoveryIdentity([]() -> QJsonObject {
        QJsonObject id;
        id[QStringLiteral("deviceId")]=QStringLiteral("hub-self");
        id[QStringLiteral("deviceName")]=QStringLiteral("Hub");
        return id;
    });
    QVERIFY(server.start(port));

    const QByteArray probe=SyncDiscovery::buildProbe(QStringLiteral("asker"));
    const QString nonce=SyncDiscovery::parseProbe(probe)
                             .value(QStringLiteral("nonce")).toString();
    QVERIFY(!nonce.isEmpty());

    QUdpSocket udp;
    QVERIFY(udp.bind(QHostAddress(QHostAddress::LocalHost), 0));
    QCOMPARE(udp.writeDatagram(probe, QHostAddress::LocalHost, port),
             qint64(probe.size()));

    // Сервер слушает UDP в этом же потоке: крутим event loop, а не
    // блокирующий waitForReadyRead (иначе сервер не обработает пробу)
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&udp, &QUdpSocket::readyRead, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(2000);
    loop.exec();
    QVERIFY2(udp.hasPendingDatagrams(), "discovery reply must arrive");

    QNetworkDatagram datagram=udp.receiveDatagram();
    const SyncDiscoveredDevice found=SyncDiscovery::parseReply(
        datagram.data(), datagram.senderAddress(), nonce);

    QCOMPARE(found.deviceId, QStringLiteral("hub-self"));
    QCOMPARE(found.deviceName, QStringLiteral("Hub"));
    QCOMPARE(found.port, port);

    server.stop();
}

QTEST_GUILESS_MAIN(TestSyncServer)

#include "test_sync_server.moc"
