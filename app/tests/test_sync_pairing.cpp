// Рукопожатие/спаривание sync/1 на QTest.
// Покрывает: plain-hello proof и helloMac (fix/428), pending-секрет не
// открывает data-маршруты (fix/426), lockout кода по источнику (fix/430),
// отказ кода по pairRequest для уже спаренного deviceId (fix/427).
// Без сети: обработчики SyncServer вызываются напрямую, маршруты
// регистрируются в fake-SyncServer (без start()).
#include <QtTest>
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>

#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FixedParameters.h"
#include "libraries/TrashMonitoring.h"
#include "libraries/WalkHistory.h"
#include "libraries/VisitHistory.h"
#include "libraries/ActionLogger.h"
#include "libraries/ShortcutManager.h"
#include "libraries/PeriodicCheckBase.h"
#include "libraries/PeriodicSyncro.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppFiles.h"
#include "models/dataBaseConfig/DataBaseConfig.h"
#include "libraries/sync/SyncHandshake.h"
#include "libraries/sync/SyncIdentity.h"
#include "libraries/sync/SyncPairing.h"
#include "libraries/sync/SyncPairCrypto.h"
#include "libraries/sync/SyncServer.h"

extern AppConfig mytetraConfig;
extern ShortcutManager shortcutManager;

class TestSyncPairing : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void plainHelloProof(void);
    void plainHelloMacInResponse(void);
    void pendingSecretNotDataAuth(void);
    void pairingLockoutPerSource(void);
    void pairRequestNotIssuedForPairedId(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;

    void resetServer(void);
    AppConfig *makeClient(QObject *owner, const QString &fileName,
                                 const QString &id, const QString &name);
};

void TestSyncPairing::initTestCase(void)
{
    static FixedParameters *fp=new FixedParameters;
    static GlobalParameters *gp=new GlobalParameters;
    static AppFiles *af=new AppFiles;
    static DataBaseConfig *dbc=new DataBaseConfig;
    static TrashMonitoring *tm=new TrashMonitoring;
    static WalkHistory *wh=new WalkHistory;
    static VisitHistory *vh=new VisitHistory;
    static ActionLogger *al=new ActionLogger;
    static ShortcutManager *sm=new ShortcutManager;
    static PeriodicCheckBase *pcb=new PeriodicCheckBase;
    static PeriodicSyncro *ps=new PeriodicSyncro;
    AppContext::instance().init(fp, gp, &mytetraConfig, af, dbc, tm,
                                wh, vh, al, sm, pcb, ps,
                                nullptr, nullptr, &gp->cryptHolder());

    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("pairing.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
    resetServer();
}

void TestSyncPairing::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

void TestSyncPairing::resetServer(void)
{
    m_settings->clear();
    m_settings->setValue(QStringLiteral("syncDeviceId"), QStringLiteral("server-1"));
    m_settings->setValue(QStringLiteral("syncDeviceName"), QStringLiteral("Server"));
    m_settings->setValue(QStringLiteral("syncGroupId"), QStringLiteral("group-1"));
    m_settings->sync();
}

AppConfig *TestSyncPairing::makeClient(QObject *owner, const QString &fileName,
                                       const QString &id, const QString &name)
{
    QSettings *cs=new QSettings(m_tmp.filePath(fileName),
                                QSettings::IniFormat, owner);
    cs->clear();
    cs->setValue(QStringLiteral("syncDeviceId"), id);
    cs->setValue(QStringLiteral("syncDeviceName"), name);
    cs->setValue(QStringLiteral("syncGroupId"), QStringLiteral("group-1"));
    cs->sync();

    AppConfig *client=new AppConfig(owner);
    client->m_conf=cs;
    return client;
}

void TestSyncPairing::plainHelloProof(void)
{
    resetServer();
    const QString secret=SyncIdentity::generatePairingSecret();

    QVERIFY(SyncIdentity::adoptPairingSecret(&mytetraConfig,
                                             QStringLiteral("client-1"), secret));

    AppConfig *client=makeClient(this, QStringLiteral("client-a.ini"),
                                 QStringLiteral("client-1"), QStringLiteral("Client"));
    QVERIFY(SyncIdentity::adoptPairingSecret(client,
                                             QStringLiteral("server-1"), secret));

    const qint64 now=QDateTime::currentMSecsSinceEpoch();

    // Верный секрет: сервер узнает клиента и возвращает проверенный секрет
    const QJsonObject hello=SyncHandshake::buildHello(client, now, false, secret);
    const SyncHelloResult ok=SyncHandshake::checkHello(hello, &mytetraConfig, now);
    QVERIFY2(ok.ok, qPrintable(ok.errorCode));
    QCOMPARE(ok.verifiedSecret, secret);

    // Чужой секрет: auth-failed (никакого verifiedSecret)
    const QString wrong=SyncIdentity::generatePairingSecret();
    const QJsonObject bad=SyncHandshake::buildHello(client, now, false, wrong);
    const SyncHelloResult fail=SyncHandshake::checkHello(bad, &mytetraConfig, now);
    QVERIFY(!fail.ok);
    QCOMPARE(fail.errorCode, QStringLiteral("auth-failed"));
    QVERIFY(fail.verifiedSecret.isEmpty());
}

void TestSyncPairing::plainHelloMacInResponse(void)
{
    resetServer();
    const QString secret=SyncIdentity::generatePairingSecret();
    QVERIFY(SyncIdentity::adoptPairingSecret(&mytetraConfig,
                                             QStringLiteral("client-1"), secret));

    AppConfig *client=makeClient(this, QStringLiteral("client-b.ini"),
                                 QStringLiteral("client-1"), QStringLiteral("Client"));
    QVERIFY(SyncIdentity::adoptPairingSecret(client,
                                             QStringLiteral("server-1"), secret));

    SyncServer server;
    SyncHandshake::registerRoutes(&server, &mytetraConfig);

    // private=public в тестах: обработчик маршрута вызывается напрямую
    QVERIFY2(server.routes.contains(QStringLiteral("POST /hello")),
             "hello route must be registered");
    const SyncServer::Handler helloHandler=server.routes.value(QStringLiteral("POST /hello"));

    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    const QJsonObject hello=SyncHandshake::buildHello(client, now, false, secret);
    const QJsonObject answer=helloHandler(hello);

    // fix/428: plain-ответ несет helloMac (раньше MAC был только в enc)
    QVERIFY2(answer.value(QStringLiteral("ok")).toBool(),
             qPrintable(QString::fromUtf8(QJsonDocument(answer).toJson(
                 QJsonDocument::Compact))));
    QVERIFY2(!answer.value(QStringLiteral("helloMac")).toString().isEmpty(),
             "plain hello response must carry helloMac");
    QVERIFY2(!answer.value(QStringLiteral("enc")).toBool(),
             "this test exercises the plain path");

    // Неверный proof: ошибка, MAC ответа не выдается
    const QJsonObject bad=SyncHandshake::buildHello(
        client, now, false, SyncIdentity::generatePairingSecret());
    const QJsonObject badAnswer=helloHandler(bad);
    QVERIFY(!badAnswer.value(QStringLiteral("ok")).toBool());
    QCOMPARE(badAnswer.value(QStringLiteral("error")).toString(),
             QStringLiteral("auth-failed"));
    QVERIFY(badAnswer.value(QStringLiteral("helloMac")).toString().isEmpty());
}

void TestSyncPairing::pendingSecretNotDataAuth(void)
{
    resetServer();
    const QString current=SyncIdentity::generatePairingSecret();
    const QString pending=SyncIdentity::generatePairingSecret();

    QVERIFY(SyncIdentity::adoptPairingSecret(&mytetraConfig,
                                             QStringLiteral("client-1"), current));
    mytetraConfig.set_syncDevicePendingSecret(QStringLiteral("client-1"), pending);

    AppConfig *client=makeClient(this, QStringLiteral("client-c.ini"),
                                 QStringLiteral("client-1"), QStringLiteral("Client"));
    QVERIFY(SyncIdentity::adoptPairingSecret(client,
                                             QStringLiteral("server-1"), current));

    // Кандидаты hello включают pending, data-маршруты — только текущий (426)
    const QStringList all=SyncIdentity::candidateSecrets(&mytetraConfig,
                                                         QStringLiteral("client-1"));
    QVERIFY(all.contains(current));
    QVERIFY(all.contains(pending));

    const QStringList data=SyncIdentity::candidateDataSecrets(&mytetraConfig,
                                                              QStringLiteral("client-1"));
    QCOMPARE(data.size(), 1);
    QCOMPARE(data.first(), current);

    qint64 now=QDateTime::currentMSecsSinceEpoch();
    QString detail;

    const QJsonObject pendingReq=SyncHandshake::buildDataAuth(
        client, QStringLiteral("POST /pull-note"), QJsonObject(), pending);
    QVERIFY2(!SyncHandshake::checkDataAuth(&mytetraConfig,
                                           QStringLiteral("POST /pull-note"),
                                           pendingReq, now, detail),
             "pending secret must not authorize data routes");

    const QJsonObject currentReq=SyncHandshake::buildDataAuth(
        client, QStringLiteral("POST /pull-manifest"), QJsonObject(), current);
    QVERIFY2(SyncHandshake::checkDataAuth(&mytetraConfig,
                                          QStringLiteral("POST /pull-manifest"),
                                          currentReq, now, detail),
             qPrintable(detail));

    // После подтверждения pending становится текущим и data-доступ открыт
    QVERIFY(SyncIdentity::promotePendingSecret(&mytetraConfig,
                                               QStringLiteral("client-1")));
    QVERIFY(mytetraConfig.get_syncDevicePendingSecret(QStringLiteral("client-1"))
                .isEmpty());

    now=QDateTime::currentMSecsSinceEpoch();
    const QJsonObject promotedReq=SyncHandshake::buildDataAuth(
        client, QStringLiteral("POST /promoted-check"), QJsonObject(), pending);
    QVERIFY2(SyncHandshake::checkDataAuth(&mytetraConfig,
                                          QStringLiteral("POST /promoted-check"),
                                          promotedReq, now, detail),
             qPrintable(detail));
}

void TestSyncPairing::pairingLockoutPerSource(void)
{
    SyncPairing::clearAll();

    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    const QString code=SyncPairing::ensureCode(
        QStringLiteral("victim-peer"), now, QStringLiteral("10.0.0.1"), true,
        nullptr, nullptr);
    QVERIFY2(!code.isEmpty(), "code must be issued");

    QByteArray clientPriv, clientPub;
    QVERIFY(SyncPairCrypto::generateX25519(clientPriv, clientPub));
    const QByteArray nonce=SyncPairCrypto::randomBytes(16);
    const QString wrongCode=SyncPairCrypto::generateCode();
    QVERIFY(!wrongCode.isEmpty());
    QVERIFY(wrongCode!=SyncPairCrypto::normalizeCode(code));

    QMap<QString, QString> pending;
    SyncPairing::PendingGetter get=[&pending](const QString &id) {
        return pending.value(id);
    };
    SyncPairing::PendingSetter set=[&pending](const QString &id,
                                              const QString &secret) {
        pending[id]=secret;
    };

    const QJsonObject badReq=SyncPairing::buildBegin(
        QStringLiteral("victim-peer"), QStringLiteral("attacker"),
        QStringLiteral("server-1"), SyncPairCrypto::normalizeCode(wrongCode),
        clientPub, nonce);

    // Пять неверных попыток с одного источника: блокируется пара
    // (peerId, источник), а не сам пир целиком (fix/430)
    for(int i=0; i<5; ++i)
    {
        const QJsonObject ans=SyncPairing::handleBegin(
            QStringLiteral("server-1"), badReq, now,
            QStringLiteral("10.0.0.1"), true, get, set);
        QVERIFY(!ans.value(QStringLiteral("ok")).toBool());
    }

    qint64 lockedUntil=0;
    QVERIFY2(SyncPairing::ensureCode(QStringLiteral("victim-peer"), now,
                                     QStringLiteral("10.0.0.1"), true,
                                     nullptr, &lockedUntil).isEmpty(),
             "the flooding source must be locked out");
    QVERIFY(lockedUntil>now);

    // Другой адрес (сама жертва) не заблокирован чужими попытками
    QVERIFY2(!SyncPairing::ensureCode(QStringLiteral("victim-peer"), now,
                                      QStringLiteral("10.0.0.2"), true,
                                      nullptr, nullptr).isEmpty(),
             "a different source must not inherit the lockout");

    // Некорректный peerId не получает код и не разбирается
    QVERIFY(SyncPairing::ensureCode(QStringLiteral("bad/id"), now,
                                    QStringLiteral("10.0.0.2")).isEmpty());
    QVERIFY(SyncPairing::ensureCode(QString(129, QLatin1Char('x')), now,
                                    QStringLiteral("10.0.0.2")).isEmpty());

    SyncPairing::clearAll();
}

void TestSyncPairing::pairRequestNotIssuedForPairedId(void)
{
    resetServer();
    SyncPairing::clearAll();

    const QString secret=SyncIdentity::generatePairingSecret();
    QVERIFY(SyncIdentity::adoptPairingSecret(&mytetraConfig,
                                             QStringLiteral("client-1"), secret));

    SyncServer server;
    SyncHandshake::registerRoutes(&server, &mytetraConfig);
    const SyncServer::Handler helloHandler=server.routes.value(QStringLiteral("POST /hello"));

    const qint64 now=QDateTime::currentMSecsSinceEpoch();

    // Атакующий представляется УЖЕ спаренным deviceId без proof:
    // сервер отвечает auth-failed и код не выдает (fix/427)
    AppConfig *attacker=makeClient(this, QStringLiteral("client-d.ini"),
                                   QStringLiteral("client-1"), QStringLiteral("Fake"));
    const QJsonObject spoof=SyncHandshake::buildHello(attacker, now, true, QString());
    const QJsonObject spoofAnswer=helloHandler(spoof);
    QVERIFY(!spoofAnswer.value(QStringLiteral("ok")).toBool());
    QVERIFY2(!spoofAnswer.value(QStringLiteral("pairCodeRequired")).toBool(),
             "paired device id must not get a new pairing code");
    QCOMPARE(spoofAnswer.value(QStringLiteral("error")).toString(),
             QStringLiteral("auth-failed"));

    // Новый (не спаренный) deviceId по-прежнему получает код
    AppConfig *fresh=makeClient(this, QStringLiteral("client-e.ini"),
                                QStringLiteral("new-client-1"), QStringLiteral("New"));
    const QJsonObject request=SyncHandshake::buildHello(fresh, now, true, QString());
    const QJsonObject answer=helloHandler(request);
    QVERIFY2(answer.value(QStringLiteral("pairCodeRequired")).toBool(),
             "unknown device must get pairCodeRequired");

    SyncPairing::clearAll();
}

QTEST_MAIN(TestSyncPairing)

#include "test_sync_pairing.moc"
