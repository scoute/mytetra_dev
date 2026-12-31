// Сайдкар синка на QTest (fix/412/418/423/424).
// Покрывает: усечение оборванного хвоста журнала при replay, восстановление
// битой базы из .bak с сохранением журнала, merge журнала/attachHashes
// при полном сейве, кламп mtime/tombstone с провода.
#include <QtTest>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QSettings>

#include "libraries/sync/SyncSidecar.h"
#include "models/appConfig/AppConfig.h"

extern AppConfig mytetraConfig;

class TestSyncSidecar : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void tornTailTruncated(void);
    void clampRemoteTimes(void);
    void mergeOnSaveKeepsForeignEntries(void);
    void mergeOnSaveWritesDiskOnlyAttachHashes(void);
    void corruptBaseRestoredFromBackupWithJournal(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;

    QString freshXml(const QString &subdir);
    static bool appendJournal(const QString &journalPath, const QByteArray &line);
    static QByteArray readFile(const QString &path);
    static bool writeFile(const QString &path, const QByteArray &data);
};

void TestSyncSidecar::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    // syncDbg читает настройку из mytetraConfig.m_conf: без него null deref
    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("sidecar.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
}

void TestSyncSidecar::cleanupTestCase(void)
{
    SyncSidecar::shutdown();
    mytetraConfig.m_conf=nullptr;
}

QString TestSyncSidecar::freshXml(const QString &subdir)
{
    const QString dir=m_tmp.filePath(subdir);
    if(!QDir().mkpath(dir))
        return QString();

    const QString xml=dir+QStringLiteral("/mytetra.xml");
    QFile f(xml);

    if(!f.open(QIODevice::WriteOnly))
        return QString();

    f.write("<mytetra/>");
    f.close();

    SyncSidecar::shutdown();
    return xml;
}

bool TestSyncSidecar::appendJournal(const QString &journalPath, const QByteArray &line)
{
    QFile j(journalPath);

    if(!j.open(QIODevice::WriteOnly | QIODevice::Append))
        return false;

    const bool ok=(j.write(line)==line.size());
    j.close();
    return ok;
}

QByteArray TestSyncSidecar::readFile(const QString &path)
{
    QFile f(path);

    if(!f.open(QIODevice::ReadOnly))
        return QByteArray();

    return f.readAll();
}

bool TestSyncSidecar::writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);

    if(!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    const bool ok=(f.write(data)==data.size());
    f.close();
    return ok;
}

void TestSyncSidecar::tornTailTruncated(void)
{
    const QString xml=freshXml(QStringLiteral("torn"));
    QVERIFY(!xml.isEmpty());

    SyncSidecar::init(xml);
    SyncSidecar::touchNote(QStringLiteral("base-note"), QByteArray("hello"));
    QVERIFY(SyncSidecar::instance().save());

    const QString journalPath=SyncSidecar::journalPathForXml(xml);

    // Валидная строка + оборванный хвост без перевода строки (краш)
    const QByteArray validLine=
        "{\"id\":\"n2\",\"mtime\":123,\"hash\":\"h2\",\"kind\":\"note\"}\n";
    QVERIFY(appendJournal(journalPath, validLine));
    QVERIFY(appendJournal(journalPath,
                          "{\"id\":\"n3\",\"mtime\":124,\"hash\":"));

    SyncSidecar::init(xml);
    SyncSidecar &s=SyncSidecar::instance();
    QVERIFY2(s.isLoaded(), "sidecar must load");
    QVERIFY2(s.hasEntry(QStringLiteral("base-note")), "base entry must survive");
    QVERIFY2(s.hasEntry(QStringLiteral("n2")), "valid journal line must apply");
    QVERIFY2(!s.hasEntry(QStringLiteral("n3")), "torn tail must be dropped");

    // Хвост усечен до последней валидной строки (fix/412): иначе
    // следующий append лег бы вплотную к оборванной записи
    QCOMPARE(QFileInfo(journalPath).size(), qint64(validLine.size()));
}

void TestSyncSidecar::clampRemoteTimes(void)
{
    const QString xml=freshXml(QStringLiteral("clamp"));
    QVERIFY(!xml.isEmpty());

    SyncSidecar::init(xml);
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    const qint64 farFuture=now+10LL*365*24*3600*1000;

    // mtime с провода не уходит в будущее (fix/424): иначе LWW
    // навсегда выигрывался пиром с «2046 годом»
    SyncSidecar::adopt(QStringLiteral("far"), farFuture,
                       QStringLiteral("h"), QStringLiteral("note"));
    const qint64 adopted=
        SyncSidecar::instance().entry(QStringLiteral("far")).mtime;
    QVERIFY2(adopted<=now+60*1000+5000, "remote mtime must be clamped");
    QVERIFY2(adopted>=now, "mtime must stay around now");

    SyncSidecar::adoptTombstone(QStringLiteral("gone"), farFuture);
    const qint64 deleted=
        SyncSidecar::instance().tombstones().value(QStringLiteral("gone"));
    QVERIFY2(deleted<=now+60*1000+5000, "remote tombstone time must be clamped");
    QVERIFY(deleted>0);
}

void TestSyncSidecar::mergeOnSaveKeepsForeignEntries(void)
{
    const QString xml=freshXml(QStringLiteral("merge"));
    QVERIFY(!xml.isEmpty());

    SyncSidecar::init(xml);
    SyncSidecar::touchNote(QStringLiteral("local"), QByteArray("L"));
    QVERIFY(SyncSidecar::instance().save());

    // Другой процесс (GUI/MCP/CLI) дописал свою строку в журнал
    const QString journalPath=SyncSidecar::journalPathForXml(xml);
    const QByteArray foreignLine=
        "{\"id\":\"foreign\",\"mtime\":100,\"hash\":\"hf\",\"kind\":\"note\"}\n";
    QVERIFY(appendJournal(journalPath, foreignLine));

    // Полный сейв нашего процесса не должен потерять чужую строку (418)
    QVERIFY(SyncSidecar::instance().save());

    // На диске остались обе записи, журнал сброшен после полной записи
    const QJsonObject root=QJsonDocument::fromJson(
        readFile(SyncSidecar::sidecarPathForXml(xml))).object();
    const QJsonObject entries=root.value(QStringLiteral("entries")).toObject();
    QVERIFY2(entries.contains(QStringLiteral("local")), "own entry must remain");
    QVERIFY2(entries.contains(QStringLiteral("foreign")),
             "foreign journal entry must be merged, not lost");
    QVERIFY2(QFileInfo(journalPath).size()==0,
             "journal must be empty after compaction");

    // Перезагрузка видит смержённое состояние целиком
    SyncSidecar::init(xml);
    SyncSidecar &s=SyncSidecar::instance();
    QVERIFY2(s.hasEntry(QStringLiteral("local")), "own entry must reload");
    QVERIFY2(s.hasEntry(QStringLiteral("foreign")),
             "foreign entry must reload from the merged base");
}

void TestSyncSidecar::mergeOnSaveWritesDiskOnlyAttachHashes(void)
{
    const QString xml=freshXml(QStringLiteral("attachmerge"));
    QVERIFY(!xml.isEmpty());

    SyncSidecar::init(xml);
    SyncSidecar::touchNote(QStringLiteral("a"), QByteArray("A"));
    QVERIFY(SyncSidecar::instance().save());

    // Другой процесс перезаписал базу с секцией attachHashes; в нашей
    // памяти кеш пуст. Старый баг 418 (fix/423): итератор одного QMap
    // сравнивался с end() другого -> UB/чтение за концом
    QJsonObject entries;
    QJsonObject e;
    e[QStringLiteral("mtime")]=111;
    e[QStringLiteral("hash")]=QStringLiteral("ha");
    e[QStringLiteral("kind")]=QStringLiteral("note");
    entries[QStringLiteral("a")]=e;

    QJsonObject attach;
    QJsonObject ah;
    ah[QStringLiteral("hash")]=QStringLiteral("hh");
    ah[QStringLiteral("size")]=1;
    ah[QStringLiteral("mtime")]=2;
    attach[QStringLiteral("p1")]=ah;

    QJsonObject root;
    root[QStringLiteral("version")]=1;
    root[QStringLiteral("entries")]=entries;
    root[QStringLiteral("tombstones")]=QJsonObject();
    root[QStringLiteral("attachHashes")]=attach;

    QVERIFY(writeFile(SyncSidecar::sidecarPathForXml(xml),
                      QJsonDocument(root).toJson(QJsonDocument::Compact)));
    QFile::remove(SyncSidecar::journalPathForXml(xml));

    QVERIFY(SyncSidecar::instance().save());

    const QJsonObject saved=QJsonDocument::fromJson(
        readFile(SyncSidecar::sidecarPathForXml(xml))).object();
    const QJsonObject savedHashes=
        saved.value(QStringLiteral("attachHashes")).toObject();
    QVERIFY2(savedHashes.contains(QStringLiteral("p1")),
             "disk-only attach hashes must be written back");
    QCOMPARE(savedHashes.value(QStringLiteral("p1")).toObject()
             .value(QStringLiteral("hash")).toString(), QStringLiteral("hh"));
}

void TestSyncSidecar::corruptBaseRestoredFromBackupWithJournal(void)
{
    const QString xml=freshXml(QStringLiteral("restore"));
    QVERIFY(!xml.isEmpty());

    SyncSidecar::init(xml);
    SyncSidecar::touchNote(QStringLiteral("a"), QByteArray("A"));
    QVERIFY(SyncSidecar::instance().save()); // base: a

    SyncSidecar::touchNote(QStringLiteral("b"), QByteArray("B"));
    QVERIFY(SyncSidecar::instance().save()); // .bak: a, base: a+b

    // Журнал с валидной строкой (пишется после последнего полного сейва)
    const QString journalPath=SyncSidecar::journalPathForXml(xml);
    QVERIFY(appendJournal(journalPath,
        "{\"id\":\"c\",\"mtime\":111,\"hash\":\"hc\",\"kind\":\"note\"}\n"));

    // Битой осталась основная база; init обязан поднять .bak и
    // проиграть поверх него журнал (fix/412: журнал не удаляется)
    QVERIFY(writeFile(SyncSidecar::sidecarPathForXml(xml),
                      "{not a json"));
    QVERIFY(QFile::exists(SyncSidecar::sidecarPathForXml(xml)
                          +QStringLiteral(".bak")));

    SyncSidecar::init(xml);
    SyncSidecar &s=SyncSidecar::instance();
    QVERIFY2(s.isLoaded(), "sidecar must recover from .bak");
    QVERIFY2(s.hasEntry(QStringLiteral("a")), "entry from .bak must be there");
    QVERIFY2(s.hasEntry(QStringLiteral("c")),
             "journal over restored .bak must apply");
    QVERIFY2(!s.hasEntry(QStringLiteral("b")),
             "entry newer than .bak but not in journal is expectedly gone");

    // Права файла сайдкара — только владелец, в т.ч. после восстановления
    // из .bak (fix/406, fix/446). QFile::permissions для 0600 возвращает
    // и owner, и user-синонимы, поэтому проверяем отсутствие group/other
    const QFile::Permissions perms=
        QFileInfo(SyncSidecar::sidecarPathForXml(xml)).permissions();
    QVERIFY(perms & QFile::ReadUser);
    QVERIFY(perms & QFile::WriteUser);
    QVERIFY2(!(perms & (QFile::ReadGroup | QFile::WriteGroup
                        | QFile::ReadOther | QFile::WriteOther)),
             "restored sidecar must not be group/other accessible");
}

QTEST_GUILESS_MAIN(TestSyncSidecar)

#include "test_sync_sidecar.moc"
