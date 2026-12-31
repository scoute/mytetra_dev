// Валидация недоверенных данных синка на QTest.
// Покрывает fix/390 (id/type вложения из XML), fix/410/433 (deviceId
// в хранилище AppConfig), fix/421 (nonce discovery + кап пробы 4 КиБ).
// Без сети и GUI: чистая логика SyncValidation/SyncDiscovery/Attach/AppConfig.
#include <QtTest>
#include <QSettings>
#include <QTemporaryDir>
#include <QDomDocument>

#include "libraries/sync/SyncValidation.h"
#include "libraries/sync/SyncDiscovery.h"
#include "models/attachTable/Attach.h"
#include "models/appConfig/AppConfig.h"

extern AppConfig mytetraConfig;

class TestSyncValidation : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void safeFileNames(void);
    void safeRecordDirs(void);
    void insideDir(void);
    void discoveryNonce(void);
    void discoveryProbeCap(void);
    void attachIdSanitized(void);
    void attachNameNoSeparators(void);
    void deviceIdStorageRejected(void);
    void deviceIdStorageAccepted(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;
};

void TestSyncValidation::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("validation.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
}

void TestSyncValidation::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

void TestSyncValidation::safeFileNames(void)
{
    // Обычные имена проходят
    QVERIFY(SyncValidation::isSafeFileName(QStringLiteral("text.html")));
    QVERIFY(SyncValidation::isSafeFileName(QStringLiteral("note 1.txt")));

    // Сегменты/абсолютные/Windows-ловушки — нет (fix/390, SyncNoteIo)
    const QStringList bad=QStringList()
        << QString() << QStringLiteral(".") << QStringLiteral("..")
        << QStringLiteral("../x") << QStringLiteral("a/b")
        << QStringLiteral("a\\b") << QStringLiteral("a:b")
        << QStringLiteral("CON") << QStringLiteral("con.txt")
        << QStringLiteral("NUL") << QStringLiteral("COM1")
        << QStringLiteral("LPT9") << QStringLiteral("trail.")
        << QStringLiteral("trail ") << QStringLiteral("nul") ;

    for(const QString &name : bad)
        QVERIFY2(!SyncValidation::isSafeFileName(name), qPrintable(name));
}

void TestSyncValidation::safeRecordDirs(void)
{
    QVERIFY(SyncValidation::isSafeRecordDir(QStringLiteral("abc123")));
    QVERIFY(SyncValidation::isSafeRecordDir(QStringLiteral("abc123_Name")));
    QVERIFY(SyncValidation::isSafeRecordDir(QStringLiteral("parent/child")));

    const QStringList bad=QStringList()
        << QString() << QStringLiteral(".") << QStringLiteral("..")
        << QStringLiteral("../x") << QStringLiteral("a/../b")
        << QStringLiteral("/abs") << QStringLiteral("a/./b")
        << QStringLiteral("a/.");

    for(const QString &dir : bad)
        QVERIFY2(!SyncValidation::isSafeRecordDir(dir), qPrintable(dir));
}

void TestSyncValidation::insideDir(void)
{
    QVERIFY(SyncValidation::isInsideDir(QStringLiteral("/base/note"),
                                        QStringLiteral("/base/note/text.html")));
    QVERIFY(SyncValidation::isInsideDir(QStringLiteral("/base/note"),
                                        QStringLiteral("/base/note")));
    QVERIFY(!SyncValidation::isInsideDir(QStringLiteral("/base/note"),
                                         QStringLiteral("/base/note2/text.html")));
    QVERIFY(!SyncValidation::isInsideDir(QStringLiteral("/base/note"),
                                         QStringLiteral("/base/note/../other")));
}

void TestSyncValidation::discoveryNonce(void)
{
    // Проба несет случайный nonce, ответ без эха отклоняется (fix/421)
    const QByteArray probe=SyncDiscovery::buildProbe(QStringLiteral("me"));
    const QJsonObject parsedProbe=SyncDiscovery::parseProbe(probe);
    const QString nonce=parsedProbe.value(QStringLiteral("nonce")).toString();
    QVERIFY2(!nonce.isEmpty(), "probe must carry a nonce");

    const QByteArray probe2=SyncDiscovery::buildProbe(QStringLiteral("me"));
    QVERIFY2(probe!=probe2, "nonce must be random per probe");

    const QByteArray reply=SyncDiscovery::buildReply(
        QStringLiteral("hub"), QStringLiteral("Hub"), 47777, false,
        QString(), nonce);

    const QHostAddress from(QStringLiteral("127.0.0.1"));

    // Эхо nonce совпало — устройство принято
    const SyncDiscoveredDevice ok=SyncDiscovery::parseReply(reply, from, nonce);
    QCOMPARE(ok.deviceId, QStringLiteral("hub"));
    QCOMPARE(ok.port, quint16(47777));

    // Чужой/пустой nonce — не ответ на нашу пробу
    QVERIFY(SyncDiscovery::parseReply(reply, from,
                                      QStringLiteral("other")).deviceId.isEmpty());
    QVERIFY(SyncDiscovery::parseReply(
        SyncDiscovery::buildReply(QStringLiteral("hub"), QStringLiteral("Hub"),
                                  47777, false, QString(), QString()),
        from, nonce).deviceId.isEmpty());
}

void TestSyncValidation::discoveryProbeCap(void)
{
    // Датаграмма длиннее 4 КиБ не разбирается (fix/421): кап до JSON
    QByteArray big=SyncDiscovery::buildProbe(QStringLiteral("me"));
    big.append(QByteArray(5000, ' '));
    QVERIFY(SyncDiscovery::parseProbe(big).isEmpty());
}

void TestSyncValidation::attachIdSanitized(void)
{
    QDomDocument doc;
    QVERIFY(doc.setContent(QStringLiteral(
        "<file id=\"../../evil\" type=\"bogus\" fileName=\"a.txt\"/>")));

    Attach attach(nullptr);
    attach.setupDataFromDom(doc.documentElement());

    const QString id=attach.getField(QStringLiteral("id"));
    QVERIFY2(!id.contains(QLatin1Char('/')), qPrintable(id));
    QVERIFY2(!id.contains(QLatin1Char('\\')), qPrintable(id));
    QVERIFY2(id!=QStringLiteral("..") && id!=QStringLiteral("."), qPrintable(id));
    QCOMPARE(attach.getField(QStringLiteral("type")), QStringLiteral("file"));

    // ".." целиком -> безопасная заглушка
    QDomDocument doc2;
    QVERIFY(doc2.setContent(QStringLiteral(
        "<file id=\"..\" type=\"file\" fileName=\"b.txt\"/>")));
    Attach attach2(nullptr);
    attach2.setupDataFromDom(doc2.documentElement());
    QVERIFY(attach2.getField(QStringLiteral("id"))!=QStringLiteral(".."));
    QVERIFY(!attach2.isEmpty());
}

void TestSyncValidation::attachNameNoSeparators(void)
{
    // Защита в глубину в конструкторах имен (fix/390): даже сырой id
    // с разделителями не дает выйти из каталога записи
    const QString legacy=Attach::constructLegacyFileName(
        QStringLiteral("file"), QStringLiteral("../evil"), QStringLiteral("a.txt"));
    QVERIFY2(!legacy.contains(QLatin1Char('/')), qPrintable(legacy));
    QVERIFY2(!legacy.contains(QLatin1Char('\\')), qPrintable(legacy));

    const QString human=Attach::constructHumanFileName(
        QStringLiteral("file"), QStringLiteral("x/../../y"), QStringLiteral("b.txt"));
    QVERIFY2(!human.contains(QLatin1Char('/')), qPrintable(human));
    QVERIFY2(!human.contains(QLatin1Char('\\')), qPrintable(human));

    const QString dotdot=Attach::constructLegacyFileName(
        QStringLiteral("file"), QStringLiteral(".."), QStringLiteral("c.txt"));
    QVERIFY2(!dotdot.startsWith(QStringLiteral("../")), qPrintable(dotdot));
}

void TestSyncValidation::deviceIdStorageRejected(void)
{
    // Валидация id во всех сеттерах syncDevices (fix/410/427): иначе
    // QSettings-группа создавалась в обход touch_syncDevice
    const QStringList bad=QStringList()
        << QStringLiteral("a/b") << QStringLiteral("a\\b")
        << QStringLiteral("a%2Fb") << QStringLiteral("a[b]")
        << QString(129, QLatin1Char('x'));

    for(const QString &id : bad)
    {
        mytetraConfig.set_syncDeviceSecret(id, QStringLiteral("secret"));
        mytetraConfig.set_syncDevicePendingSecret(id, QStringLiteral("pending"));
        mytetraConfig.set_syncDeviceOffer(id, false);
        mytetraConfig.set_syncDeviceMutual(id);
        mytetraConfig.set_syncDeviceEnc(id, true);
    }

    QVERIFY2(mytetraConfig.get_syncDevices().isEmpty(),
             "malformed device ids must not create storage entries");
    m_settings->beginGroup(QStringLiteral("syncDevices"));
    QVERIFY2(m_settings->childGroups().isEmpty(), "no syncDevices groups");
    m_settings->endGroup();
}

void TestSyncValidation::deviceIdStorageAccepted(void)
{
    mytetraConfig.set_syncDeviceOffer(QStringLiteral("peer-ok-1"), false);

    bool found=false;
    for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
        if(info.id==QStringLiteral("peer-ok-1"))
            found=true;

    QVERIFY2(found, "valid device id must be stored");
    QVERIFY2(mytetraConfig.get_syncDevices().size()<=64,
             "unknown device cap must hold");
}

QTEST_GUILESS_MAIN(TestSyncValidation)

#include "test_sync_validation.moc"
