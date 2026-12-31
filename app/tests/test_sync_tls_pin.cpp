// Транспорт SyncClient и TLS-пин на QTest (fix/394, fix/425).
// Локальный plain HTTP-сервер на 127.0.0.1: без пина в режиме Off
// запрос проходит; при заданном пине (в client или в AppConfig)
// клиент обязан идти только HTTPS и не слать HTTP-запрос даже в Off/Prefer.
#include <QtTest>
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonObject>
#include <QJsonDocument>

#include "libraries/sync/SyncClient.h"
#include "models/appConfig/AppConfig.h"

extern AppConfig mytetraConfig;

class TestSyncTlsPin : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void plainWorksWithoutPin(void);
    void pinBlocksHttpInOffMode(void);
    void pinFromConfigBlocksHttpInPreferMode(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;

    struct Server {
        QTcpServer *tcp=nullptr;
        quint16 port=0;
        int httpRequests=0;
        int tlsConnections=0;
    };

    static bool startPlainServer(QObject *owner, Server &srv);
    static void stopPlainServer(Server &srv);
};

void TestSyncTlsPin::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("tls.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
}

void TestSyncTlsPin::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

bool TestSyncTlsPin::startPlainServer(QObject *owner, Server &srv)
{
    srv.tcp=new QTcpServer(owner);

    if(!srv.tcp->listen(QHostAddress::LocalHost, 0))
        return false;

    srv.port=srv.tcp->serverPort();

    QObject::connect(srv.tcp, &QTcpServer::newConnection, owner, [&srv]() {
        while(QTcpSocket *sock=srv.tcp->nextPendingConnection())
        {
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [&srv, sock]() {
                const QByteArray data=sock->readAll();

                if(data.startsWith("GET ") || data.startsWith("POST "))
                {
                    ++srv.httpRequests;
                    const QByteArray body="{\"ok\":true}";
                    const QByteArray resp=
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: "+QByteArray::number(body.size())+"\r\n"
                        "Connection: close\r\n\r\n"+body;
                    sock->write(resp);
                    sock->flush();
                    sock->disconnectFromHost();
                }
                else if(!data.isEmpty())
                {
                    // Не HTTP: это TLS ClientHello на plain-порт
                    ++srv.tlsConnections;
                    sock->disconnectFromHost();
                }
            });
            QObject::connect(sock, &QTcpSocket::disconnected,
                             sock, &QObject::deleteLater);
        }
    });

    return true;
}

void TestSyncTlsPin::stopPlainServer(Server &srv)
{
    if(srv.tcp!=nullptr)
    {
        srv.tcp->close();
        delete srv.tcp;
        srv.tcp=nullptr;
    }
}

void TestSyncTlsPin::plainWorksWithoutPin(void)
{
    Server srv;
    QVERIFY(startPlainServer(this, srv));

    SyncClient client(&mytetraConfig);
    client.setTimeoutMs(3000);
    client.setTlsMode(SyncClient::TlsMode::Off);

    bool ok=false;
    const QJsonObject answer=client.postJson(
        QStringLiteral("127.0.0.1"), srv.port, QStringLiteral("/hello"),
        QJsonObject{{QStringLiteral("a"), 1}}, ok);

    QVERIFY2(ok, qPrintable(client.lastError()));
    QVERIFY(answer.value(QStringLiteral("ok")).toBool());
    QCOMPARE(srv.httpRequests, 1);
    QVERIFY2(!client.lastUsedTls(), "plain request must not be TLS");

    stopPlainServer(srv);
}

void TestSyncTlsPin::pinBlocksHttpInOffMode(void)
{
    Server srv;
    QVERIFY(startPlainServer(this, srv));

    SyncClient client(&mytetraConfig);
    client.setTimeoutMs(1500);
    client.setTlsMode(SyncClient::TlsMode::Off);
    // Пин задан, режим Off: fix/425 требует TLS, HTTP-откат запрещен
    client.setTlsPin(QString(64, QLatin1Char('a')));

    bool ok=false;
    client.postJson(QStringLiteral("127.0.0.1"), srv.port,
                    QStringLiteral("/hello"), QJsonObject(), ok);

    QVERIFY2(!ok, "pinned client must not succeed over plain HTTP");
    QVERIFY2(srv.httpRequests==0,
             "pinned client must not send an HTTP request in Off mode");
    QVERIFY2(client.lastError().contains(QStringLiteral("TLS is required")),
             qPrintable(client.lastError()));

    stopPlainServer(srv);
}

void TestSyncTlsPin::pinFromConfigBlocksHttpInPreferMode(void)
{
    Server srv;
    QVERIFY(startPlainServer(this, srv));

    // Пин хранится в AppConfig для host:port (как после TOFU)
    mytetraConfig.set_syncTlsPin(QStringLiteral("127.0.0.1"), srv.port,
                                 QString(64, QLatin1Char('b')));

    SyncClient client(&mytetraConfig);
    client.setTimeoutMs(1500);
    client.setTlsMode(SyncClient::TlsMode::Prefer);

    bool ok=false;
    client.postJson(QStringLiteral("127.0.0.1"), srv.port,
                    QStringLiteral("/hello"), QJsonObject(), ok);

    QVERIFY2(!ok, "pinned host must not fall back to HTTP in Prefer mode");
    QVERIFY2(srv.httpRequests==0,
             "pinned host must not send an HTTP request");
    QVERIFY2(client.lastError().contains(QStringLiteral("TLS is required")),
             qPrintable(client.lastError()));

    stopPlainServer(srv);
}

QTEST_GUILESS_MAIN(TestSyncTlsPin)

#include "test_sync_tls_pin.moc"
