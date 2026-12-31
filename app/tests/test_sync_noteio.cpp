// Приём заметки SyncNoteIo::applyNote на QTest (fix/360/390/403).
// Проверяет: happy-path создание записи, отказ на небезопасные пути
// и имена, отказ на плохие attach id/type, и превалидацию ВСЕХ вложений
// до записи текста на диск (битый хеш второго вложения не оставляет
// никаких файлов на диске).
#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QSettings>
#include <QTemporaryDir>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QCryptographicHash>

#include "libraries/sync/SyncNoteIo.h"
#include "libraries/sync/SyncManifest.h"
#include "libraries/sync/SyncSidecar.h"
#include "libraries/mcp/McpTools.h"
#include "models/tree/KnowTreeModel.h"
#include "libraries/BacklinkIndex.h"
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
#include "libraries/wyedit/EditorShowTextDispatcher.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppFiles.h"
#include "models/dataBaseConfig/DataBaseConfig.h"

extern AppConfig mytetraConfig;
extern ShortcutManager shortcutManager;

class TestSyncNoteIo : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void applyValidNote(void);
    void rejectsUnsafePaths(void);
    void rejectsBadAttach(void);
    void prevalidatesAttachesBeforeWrite(void);
    void rejectsBadDirFile(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;
    QString m_dbDir;
    QString m_xmlPath;

    KnowTreeModel *makeModel(void);
    QJsonObject noteRequest(const QString &id, const QString &branch,
                            const QByteArray &text,
                            const QString &dir=QString(),
                            const QString &file=QStringLiteral("text.html"));
    static QJsonObject attachItem(const QString &id, const QString &type,
                                  const QString &file, const QByteArray &data,
                                  const QString &hashOverride=QString());
};

void TestSyncNoteIo::initTestCase(void)
{
    static FixedParameters *fp=new FixedParameters;
    static GlobalParameters *gp=new GlobalParameters;
    static AppFiles *af=new AppFiles;
    static DataBaseConfig *dbc=new DataBaseConfig;
    static TrashMonitoring *tm=new TrashMonitoring;
    static WalkHistory *wh=new WalkHistory;
    static VisitHistory *vh=new VisitHistory;
    static ActionLogger *al=new ActionLogger;
    static PeriodicCheckBase *pcb=new PeriodicCheckBase;
    static PeriodicSyncro *ps=new PeriodicSyncro;
    AppContext::instance().init(fp, gp, &mytetraConfig, af, dbc, tm,
                                wh, vh, al, &shortcutManager, pcb, ps,
                                nullptr, nullptr, &gp->cryptHolder());

    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_dbDir=m_tmp.filePath(QStringLiteral("noteiodb"));
    QVERIFY(QDir().mkpath(m_dbDir+QStringLiteral("/trash")));
    QVERIFY(QDir().mkpath(m_dbDir+QStringLiteral("/base")));

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("noteio.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
    m_settings->setValue(QStringLiteral("tetradir"), m_dbDir);
    m_settings->setValue(QStringLiteral("trashdir"), m_dbDir+QStringLiteral("/trash"));

    m_xmlPath=m_dbDir+QStringLiteral("/mytetra.xml");
    QFile xml(m_xmlPath);
    QVERIFY(xml.open(QIODevice::WriteOnly | QIODevice::Text));
    {
        QTextStream out(&xml);
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               "<mytetra>\n  <format version=\"1\" subversion=\"2\"/>\n</mytetra>\n";
    }
}

void TestSyncNoteIo::cleanupTestCase(void)
{
    SyncSidecar::shutdown();
    mytetraConfig.m_conf=nullptr;
}

KnowTreeModel *TestSyncNoteIo::makeModel(void)
{
    BacklinkIndex *backlinks=AppContext::instance().backlinkIndex();
    EditorShowTextDispatcher *dispatcher=AppContext::instance().dispatcher();

    KnowTreeModel *model=new KnowTreeModel(backlinks, dispatcher);

    if(!model->initFromXML(m_xmlPath))
    {
        delete model;
        return nullptr;
    }

    backlinks->setTreeModel(model);
    SyncSidecar::init(m_xmlPath);

    QString error;
    McpTools::applyCreateBranch(model, QString(), QStringLiteral("nio-branch"),
                                QStringLiteral("NoteIO Branch"), error);

    return model;
}

QJsonObject TestSyncNoteIo::attachItem(const QString &id, const QString &type,
                                       const QString &file, const QByteArray &data,
                                       const QString &hashOverride)
{
    QJsonObject a;
    a[QStringLiteral("id")]=id;
    a[QStringLiteral("type")]=type;
    a[QStringLiteral("file")]=file;
    a[QStringLiteral("data")]=QString::fromLatin1(data.toBase64());
    a[QStringLiteral("hash")]=hashOverride.isEmpty()
        ? SyncManifestBuilder::sha256Bytes(data) : hashOverride;
    a[QStringLiteral("size")]=data.size();
    return a;
}

QJsonObject TestSyncNoteIo::noteRequest(const QString &id, const QString &branch,
                                        const QByteArray &text,
                                        const QString &dir,
                                        const QString &file)
{
    const QString actualDir=dir.isEmpty() ? id : dir;

    QJsonObject fields;
    fields[QStringLiteral("id")]=id;
    fields[QStringLiteral("name")]=QStringLiteral("Note ")+id;
    fields[QStringLiteral("dir")]=actualDir;
    fields[QStringLiteral("file")]=file;
    fields[QStringLiteral("crypt")]=QString();

    QJsonObject req;
    req[QStringLiteral("id")]=id;
    req[QStringLiteral("branch")]=branch;
    req[QStringLiteral("fields")]=fields;
    req[QStringLiteral("text")]=QString::fromLatin1(text.toBase64());
    req[QStringLiteral("mtime")]=QDateTime::currentMSecsSinceEpoch();
    req[QStringLiteral("hash")]=SyncManifestBuilder::sha256Bytes(text);
    req[QStringLiteral("attaches")]=QJsonArray();
    return req;
}

void TestSyncNoteIo::applyValidNote(void)
{
    KnowTreeModel *model=makeModel();
    QVERIFY(model!=nullptr);

    const QByteArray text="<p>hello noteio</p>";
    const QJsonObject req=noteRequest(QStringLiteral("note1"),
                                      QStringLiteral("nio-branch"), text);

    const QString error=SyncNoteIo::applyNote(model, m_dbDir, req);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY2(model->isRecordIdExists(QStringLiteral("note1")),
             "record must be added to model");

    QFile f(m_dbDir+QStringLiteral("/base/note1/text.html"));
    QVERIFY2(f.open(QIODevice::ReadOnly), "text file must exist on disk");
    QCOMPARE(f.readAll(), text);

    delete model;
    SyncSidecar::shutdown();
}

void TestSyncNoteIo::rejectsUnsafePaths(void)
{
    KnowTreeModel *model=makeModel();
    QVERIFY(model!=nullptr);

    const QByteArray text="<p>bad</p>";

    // dir с traversal
    {
        const QJsonObject req=noteRequest(QStringLiteral("bad1"),
            QStringLiteral("nio-branch"), text, QStringLiteral("../../escape"));
        QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
                 QStringLiteral("unsafe record path"));
        QVERIFY2(!model->isRecordIdExists(QStringLiteral("bad1")),
                 "unsafe dir must not create a record");
    }

    // file-сегмент с разделителем
    {
        const QJsonObject req=noteRequest(QStringLiteral("bad2"),
            QStringLiteral("nio-branch"), text, QString(), QStringLiteral("a/b"));
        QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
                 QStringLiteral("unsafe record path"));
        QVERIFY(!model->isRecordIdExists(QStringLiteral("bad2")));
    }

    // Windows-зарезервированное имя файла
    {
        const QJsonObject req=noteRequest(QStringLiteral("bad3"),
            QStringLiteral("nio-branch"), text, QString(), QStringLiteral("CON"));
        QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
                 QStringLiteral("unsafe record path"));
    }

    // dir новой записи не привязан к её id
    {
        const QJsonObject req=noteRequest(QStringLiteral("bad4"),
            QStringLiteral("nio-branch"), text, QStringLiteral("otherdir"));
        QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
                 QStringLiteral("dir not bound to record id"));
    }

    delete model;
    SyncSidecar::shutdown();
}

void TestSyncNoteIo::rejectsBadAttach(void)
{
    KnowTreeModel *model=makeModel();
    QVERIFY(model!=nullptr);

    const QByteArray text="<p>attach bad</p>";

    // traversal в attach id — отказ до любых записей (fix/390)
    {
        QJsonObject req=noteRequest(QStringLiteral("bad_att1"),
                                    QStringLiteral("nio-branch"), text);
        QJsonArray attaches;
        attaches.append(attachItem(QStringLiteral("../evil"),
                                   QStringLiteral("file"), QStringLiteral("x.bin"),
                                   QByteArray("abc")));
        req[QStringLiteral("attaches")]=attaches;

        QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
                 QStringLiteral("bad attach id"));
        QVERIFY2(!QFile::exists(m_dbDir+QStringLiteral("/base/bad_att1/text.html")),
                 "text must not be written on bad attach id");
    }

    // тип вне белого списка (иначе criticalError в Attach)
    {
        QJsonObject req=noteRequest(QStringLiteral("bad_att2"),
                                    QStringLiteral("nio-branch"), text);
        QJsonArray attaches;
        attaches.append(attachItem(QStringLiteral("a1"),
                                   QStringLiteral("script"), QStringLiteral("a.bin"),
                                   QByteArray("abc")));
        req[QStringLiteral("attaches")]=attaches;

        QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
                 QStringLiteral("bad attach type"));
        QVERIFY(!QFile::exists(m_dbDir+QStringLiteral("/base/bad_att2/text.html")));
    }

    delete model;
    SyncSidecar::shutdown();
}

void TestSyncNoteIo::prevalidatesAttachesBeforeWrite(void)
{
    KnowTreeModel *model=makeModel();
    QVERIFY(model!=nullptr);

    const QByteArray text="<p>prevalidate</p>";

    // Первое вложение валидно, второе — с неверным хешем (fix/403):
    // текст и первое вложение НЕ должны появиться на диске
    QJsonObject req=noteRequest(QStringLiteral("preval1"),
                                QStringLiteral("nio-branch"), text);
    QJsonArray attaches;
    attaches.append(attachItem(QStringLiteral("a1"), QStringLiteral("file"),
                               QStringLiteral("a1.bin"), QByteArray("aaa")));
    attaches.append(attachItem(QStringLiteral("a2"), QStringLiteral("file"),
                               QStringLiteral("a2.bin"), QByteArray("bbb"),
                               QString(64, QLatin1Char('0'))));
    req[QStringLiteral("attaches")]=attaches;

    const QString error=SyncNoteIo::applyNote(model, m_dbDir, req);
    QVERIFY2(error.contains(QStringLiteral("attach hash mismatch")),
             qPrintable(error));

    const QString noteDir=m_dbDir+QStringLiteral("/base/preval1");
    QVERIFY2(!QFile::exists(noteDir+QStringLiteral("/text.html")),
             "text must not be written before all attach hashes validate");
    QVERIFY2(!QFile::exists(noteDir+QStringLiteral("/a1.bin")),
             "first attach must not be written on later attach mismatch");
    QVERIFY2(!model->isRecordIdExists(QStringLiteral("preval1")),
             "record must not be inserted on prevalidation failure");

    delete model;
    SyncSidecar::shutdown();
}

void TestSyncNoteIo::rejectsBadDirFile(void)
{
    KnowTreeModel *model=makeModel();
    QVERIFY(model!=nullptr);

    const QByteArray text="<p>dirfile</p>";
    QJsonObject req=noteRequest(QStringLiteral("bad_dirfile"),
                                QStringLiteral("nio-branch"), text);
    QJsonArray dirFiles;
    QJsonObject df;
    df[QStringLiteral("file")]=QStringLiteral("../x.bin");
    df[QStringLiteral("data")]=QString::fromLatin1(QByteArray("x").toBase64());
    df[QStringLiteral("hash")]=SyncManifestBuilder::sha256Bytes(QByteArray("x"));
    df[QStringLiteral("size")]=1;
    dirFiles.append(df);
    req[QStringLiteral("dirFiles")]=dirFiles;

    QCOMPARE(SyncNoteIo::applyNote(model, m_dbDir, req),
             QStringLiteral("bad note file"));
    QVERIFY(!QFile::exists(m_dbDir+QStringLiteral("/base/bad_dirfile/text.html")));

    delete model;
    SyncSidecar::shutdown();
}

QTEST_MAIN(TestSyncNoteIo)

#include "test_sync_noteio.moc"
