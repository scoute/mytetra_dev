// Крипто-границы и проверка пароля на QTest.
// Покрывает fix/435 (constant-time сравнение хеша пароля), fix/371
// (AEAD-конверт data-маршрутов: привязка к маршруту/id/сессии + anti-replay),
// fix/428 (детерминированный helloMac), fix/419 (anti-replay plain data).
#include <QtTest>
#include <QApplication>
#include <QSettings>
#include <QDir>
#include <QTemporaryDir>
#include <QDateTime>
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
#include "libraries/crypt/Password.h"
#include "libraries/crypt/Pbkdf2Qt.h"
#include "libraries/sync/SyncDataCrypto.h"
#include "libraries/sync/SyncHandshake.h"
#include "libraries/sync/SyncIdentity.h"
#include "libraries/sync/SyncPairCrypto.h"

extern AppConfig mytetraConfig;
extern ShortcutManager shortcutManager;

class TestCryptoExtra : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void passwordCheck(void);
    void passwordShortHashRejected(void);
    void encryptedEnvelopeBound(void);
    void encryptedEnvelopeAntiReplay(void);
    void helloMacDeterministic(void);
    void plainDataAuthAntiReplay(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;
    AppConfig *m_client=nullptr;
    QSettings *m_clientSettings=nullptr;

    void resetServerPairing(const QString &secret);
};

void TestCryptoExtra::initTestCase(void)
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

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("cryptoextra.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;

    const QString dbDir=m_tmp.filePath(QStringLiteral("db"));
    QVERIFY2(QDir().mkpath(dbDir), "db dir must be created");
    m_settings->setValue(QStringLiteral("tetradir"), dbDir);
    AppContext::instance().dataBaseConfig()->init();

    m_settings->setValue(QStringLiteral("syncDeviceId"), QStringLiteral("server-x"));

    m_clientSettings=new QSettings(m_tmp.filePath(QStringLiteral("client.ini")),
                                   QSettings::IniFormat, this);
    m_clientSettings->setValue(QStringLiteral("syncDeviceId"),
                               QStringLiteral("client-x"));
    m_client=new AppConfig(this);
    m_client->m_conf=m_clientSettings;
}

void TestCryptoExtra::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

void TestCryptoExtra::resetServerPairing(const QString &secret)
{
    m_settings->remove(QStringLiteral("syncDevices"));
    m_settings->setValue(QStringLiteral("syncDeviceId"), QStringLiteral("server-x"));
    QVERIFY(SyncIdentity::adoptPairingSecret(&mytetraConfig,
                                             QStringLiteral("client-x"), secret));
}

void TestCryptoExtra::passwordCheck(void)
{
    // fix/435: сравнение хеша constant-time, но семантика прежняя
    const QByteArray salt=SyncPairCrypto::randomBytes(16);
    const QString password=QStringLiteral("s3cret-pass");
    Pbkdf2Qt pbkdf;
    const QByteArray hash=pbkdf.Pbkdf2(password.toUtf8(), salt,
                                       CRYPT_CHECK_ROUNDS,
                                       CRYPT_CHECK_HASH_LEN);
    QVERIFY2(!hash.isEmpty(), "pbkdf2 must produce a hash");

    DataBaseConfig *dbc=AppContext::instance().dataBaseConfig();
    dbc->set_crypt_check_salt(QString::fromLatin1(salt.toBase64()));
    dbc->set_crypt_check_hash(QString::fromLatin1(hash.toBase64()));

    Password p;
    QVERIFY2(p.checkPasswordWithExists(password), "right password must pass");
    QVERIFY2(!p.checkPasswordWithExists(QStringLiteral("wrong-pass")),
             "wrong password must fail");
    QVERIFY2(!p.checkPasswordWithExists(QStringLiteral("")),
             "empty password must fail");
    QVERIFY2(!p.checkPasswordWithExists(password+QStringLiteral(" ")),
             "trailing space must fail");
}

void TestCryptoExtra::passwordShortHashRejected(void)
{
    // Усеченный/битый хеш в конфиге не должен проходить и не ронять
    // цикл сравнения (разная длина — отказ до побайтового сравнения)
    DataBaseConfig *dbc=AppContext::instance().dataBaseConfig();
    dbc->set_crypt_check_salt(QString::fromLatin1(
        SyncPairCrypto::randomBytes(16).toBase64()));
    dbc->set_crypt_check_hash(QString::fromLatin1(QByteArray("AAAA").toBase64()));

    Password p;
    QVERIFY2(!p.checkPasswordWithExists(QStringLiteral("anything")),
             "short stored hash must be rejected");
}

void TestCryptoExtra::encryptedEnvelopeBound(void)
{
    const QString secret=SyncIdentity::generatePairingSecret();
    const QString session=QString::fromLatin1(
        SyncPairCrypto::randomBytes(16).toBase64());
    const qint64 ts=QDateTime::currentMSecsSinceEpoch();
    const QString route=QStringLiteral("POST /pull-note");
    const QJsonObject body{{QStringLiteral("id"), QStringLiteral("n1")}};

    const QJsonObject env=SyncDataCrypto::sealRequest(
        secret, QStringLiteral("client-x"), QStringLiteral("server-x"),
        session, route, ts, body);
    QVERIFY2(env.value(QStringLiteral("_enc")).toInt()==1, "envelope must be enc");

    QJsonObject opened;
    SyncDataCrypto::Context ctx;
    QString error;

    // Верный ключ/id/маршрут/сессия — открывается
    QVERIFY2(SyncDataCrypto::openRequestWithSecret(
                 secret, QStringLiteral("server-x"), route, env, ts,
                 opened, ctx, error),
             qPrintable(error));
    QCOMPARE(opened.value(QStringLiteral("id")).toString(), QStringLiteral("n1"));

    // Чужой секрет
    QJsonObject tmp;
    SyncDataCrypto::Context tmpCtx;
    QVERIFY(!SyncDataCrypto::openRequestWithSecret(
        SyncIdentity::generatePairingSecret(), QStringLiteral("server-x"),
        route, env, ts, tmp, tmpCtx, error));

    // Тот же конверт под другим маршрутом / сервером / сессией — отказ AAD
    const QString secret2=SyncIdentity::generatePairingSecret();
    const QString session2=QString::fromLatin1(
        SyncPairCrypto::randomBytes(16).toBase64());
    const QJsonObject env2=SyncDataCrypto::sealRequest(
        secret2, QStringLiteral("client-y"), QStringLiteral("server-x"),
        session2, route, ts, body);
    QVERIFY(!SyncDataCrypto::openRequestWithSecret(
        secret2, QStringLiteral("server-x"), QStringLiteral("POST /push-note"),
        env2, ts, tmp, tmpCtx, error));
    QVERIFY(!SyncDataCrypto::openRequestWithSecret(
        secret2, QStringLiteral("server-other"), route,
        env2, ts, tmp, tmpCtx, error));

    // Устаревшая метка времени вне окна
    QVERIFY(!SyncDataCrypto::openRequestWithSecret(
        secret2, QStringLiteral("server-x"), route, env2,
        ts+SyncHandshake::maxDataTsSkewMs+1, tmp, tmpCtx, error));

    // Подмена шифртекста (битый base64/байт) — отказ AEAD
    QJsonObject tampered=env2;
    QByteArray ct=QByteArray::fromBase64(
        tampered.value(QStringLiteral("_ct")).toString().toLatin1());
    QVERIFY(!ct.isEmpty());
    ct[ct.size()/2]=static_cast<char>(ct.at(ct.size()/2) ^ 0x01);
    tampered[QStringLiteral("_ct")]=QString::fromLatin1(ct.toBase64());
    QVERIFY(!SyncDataCrypto::openRequestWithSecret(
        secret2, QStringLiteral("server-x"), route, tampered, ts,
        tmp, tmpCtx, error));
}

void TestCryptoExtra::encryptedEnvelopeAntiReplay(void)
{
    // fix/371: повтор захваченного конверта внутри окна отклоняется
    const QString secret=SyncIdentity::generatePairingSecret();
    const QString session=QString::fromLatin1(
        SyncPairCrypto::randomBytes(16).toBase64());
    const qint64 ts=QDateTime::currentMSecsSinceEpoch();
    const QString route=QStringLiteral("POST /pull-note");

    const QJsonObject env=SyncDataCrypto::sealRequest(
        secret, QStringLiteral("client-replay"), QStringLiteral("server-x"),
        session, route, ts, QJsonObject{{QStringLiteral("k"), 1}});

    QJsonObject out;
    SyncDataCrypto::Context ctx;
    QString error;
    QVERIFY2(SyncDataCrypto::openRequestWithSecret(
                 secret, QStringLiteral("server-x"), route, env, ts,
                 out, ctx, error),
             qPrintable(error));
    QVERIFY2(!SyncDataCrypto::openRequestWithSecret(
                 secret, QStringLiteral("server-x"), route, env, ts,
                 out, ctx, error),
             "replayed envelope must be rejected");
}

void TestCryptoExtra::helloMacDeterministic(void)
{
    const QString secret=SyncIdentity::generatePairingSecret();
    const QByteArray input=SyncDataCrypto::helloResponseMacInput(
        QStringLiteral("client-x"), QStringLiteral("server-x"),
        QStringLiteral("sess"), 1000, 1001, true, true,
        QStringLiteral("group"), QStringLiteral("Server"),
        false, false, 0, QString(), QString(), QString());

    const QString mac1=SyncDataCrypto::helloMac(secret, input);
    const QString mac2=SyncDataCrypto::helloMac(secret, input);
    QVERIFY(!mac1.isEmpty());
    QCOMPARE(mac1, mac2);

    // Любое поле входа меняет MAC
    const QByteArray input2=SyncDataCrypto::helloResponseMacInput(
        QStringLiteral("client-x"), QStringLiteral("server-x"),
        QStringLiteral("sess"), 1000, 1001, true, false,
        QStringLiteral("group"), QStringLiteral("Server"),
        false, false, 0, QString(), QString(), QString());
    QVERIFY(SyncDataCrypto::helloMac(secret, input2)!=mac1);

    // Чужой секрет — другой MAC
    QVERIFY(SyncDataCrypto::helloMac(
                SyncIdentity::generatePairingSecret(), input)!=mac1);
}

void TestCryptoExtra::plainDataAuthAntiReplay(void)
{
    // fix/419: тот же proof второй раз в окне часов — отказ
    const QString secret=SyncIdentity::generatePairingSecret();
    resetServerPairing(secret);

    const QString route=QStringLiteral("POST /pull-note");
    const QJsonObject body=SyncHandshake::buildDataAuth(
        m_client, route, QJsonObject{{QStringLiteral("id"), QStringLiteral("n1")}},
        secret);
    const qint64 now=QDateTime::currentMSecsSinceEpoch();

    QString detail;
    QVERIFY2(SyncHandshake::checkDataAuth(&mytetraConfig, route, body, now,
                                          detail),
             qPrintable(detail));
    QVERIFY2(!SyncHandshake::checkDataAuth(&mytetraConfig, route, body, now,
                                           detail),
             "replayed plain data request must be rejected");
    QVERIFY2(detail.contains(QStringLiteral("replayed"), Qt::CaseInsensitive),
             qPrintable(detail));
}

QTEST_MAIN(TestCryptoExtra)

#include "test_crypto_extra.moc"
