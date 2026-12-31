#include <QtTest>
#include <QSettings>
#include <QTemporaryDir>
#include <QJsonObject>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include "main.h"

#include "libraries/sync/SyncSidecar.h"
#include "libraries/sync/SyncHandshake.h"
#include "libraries/sync/SyncPreview.h"
#include "libraries/sync/SyncManifest.h"
#include "libraries/sync/SyncPairQr.h"
#include "models/attachTable/Attach.h"
#include "models/tree/KnowTreeModel.h"
#include "models/recordTable/Record.h"
#include "models/recordTable/RecordTableData.h"
#include "models/tree/TreeItem.h"
#include "views/sync/SyncPreviewDialog.h"
#include <QRadioButton>
#include <QTreeView>
#include <QTreeWidget>
#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FixedParameters.h"
#include "models/appConfig/AppFiles.h"
#include "models/appConfig/AppConfig.h"
#include "models/dataBaseConfig/DataBaseConfig.h"
#include "libraries/TrashMonitoring.h"
#include "libraries/WalkHistory.h"
#include "libraries/VisitHistory.h"
#include "libraries/ActionLogger.h"
#include "libraries/ShortcutManager.h"
#include "libraries/PeriodicCheckBase.h"
#include "libraries/PeriodicSyncro.h"
#include "libraries/InternalClipboard.h"
#include "libraries/crypt/CryptKeyHolder.h"

extern AppConfig mytetraConfig;
extern ShortcutManager shortcutManager;

class TestSyncRender : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void)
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
        static InternalClipboard *ic=new InternalClipboard;
        AppContext::instance().init(fp, gp, &mytetraConfig, af, dbc, tm,
                                    wh, vh, al, &shortcutManager, pcb, ps,
                                    ic, nullptr, &gp->cryptHolder());

        QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");
        m_settings=new QSettings(m_tmp.filePath(QStringLiteral("test_syncrender.ini")),
                                 QSettings::IniFormat, this);
        mytetraConfig.m_conf=m_settings;

        // Свои tetradir/trashdir в QTemporaryDir (fix/443): без них
        // product-пути удаления записей уходили в /opt/mytetra/trash и
        // тест падал на criticalError в чужом окружении
        const QString dataDir=m_tmp.filePath(QStringLiteral("data"));
        const QString trashDir=m_tmp.filePath(QStringLiteral("trash"));
        QVERIFY2(QDir().mkpath(dataDir+QStringLiteral("/base")),
                 "data dir must be created");
        QVERIFY2(QDir().mkpath(trashDir), "trash dir must be created");
        m_settings->setValue(QStringLiteral("tetradir"), dataDir);
        m_settings->setValue(QStringLiteral("trashdir"), trashDir);
    }

    void cleanupTestCase(void)
    {
        mytetraConfig.m_conf=nullptr;
    }

    void qrRenders(void)
    {
        // QR спаривания: URI mytetra://pair и непустая картинка
        const QString uri=SyncPairQr::buildUri(
            QStringLiteral("192.168.1.2"), 47777,
            QStringLiteral("ABCD2345EFGH2345"), true,
            QString(64, QLatin1Char('a')), QStringLiteral("mint-pc"));
        QVERIFY2(uri.startsWith(QStringLiteral("mytetra://pair?")),
                 "pair URI scheme must be mytetra://pair");
        QVERIFY2(uri.contains(QStringLiteral("code=ABCD2345EFGH2345")) ||
                 uri.contains(QStringLiteral("ABCD2345EFGH2345")),
                 "code must be in URI");

        const QPixmap qr=SyncPairQr::render(uri);
        QVERIFY2(!qr.isNull(), "QR must render");
        QVERIFY2(qr.width()>100 && qr.height()>100, "QR must have size");
    }

    void meldStartsOnNonEmptyTab(void)
    {
        // Только входящие новые записи (раздел «↓ Безопасно назад»):
        // стартовая вкладка не должна быть пустой, иначе в «Сравнении»
        // фильтр показывает пустой список
        SyncPreview::Preview preview;
        SyncPreview::Item item;
        item.id=QStringLiteral("n1");
        item.name=QStringLiteral("Запись");
        item.category=SyncPreview::Category::Create;
        item.fromLocal=false;
        preview.items << item;

        auto fetcher=[](const SyncPreview::Item &, bool *ok) -> QString {
            if(ok!=nullptr) *ok=false;
            return QString();
        };

        SyncPreviewDialog dialog(preview,
                                 SyncPreview::Decisions::defaults(),
                                 fetcher, fetcher, nullptr);

        QRadioButton *meldRadio=nullptr;
        for(QRadioButton *rb : dialog.findChildren<QRadioButton *>())
            if(rb->text()==QStringLiteral("Сравнение"))
                meldRadio=rb;

        QVERIFY2(meldRadio!=nullptr, "meld radio must exist");
        meldRadio->click();

        QTreeView *meldView=nullptr;
        for(QTreeView *v : dialog.findChildren<QTreeView *>())
            if(qobject_cast<QTreeWidget *>(v)==nullptr
               && v->model()!=nullptr && v->model()->columnCount()==3)
            {
                meldView=v;
                break;
            }

        QVERIFY2(meldView!=nullptr, "meld view must exist");
        QVERIFY2(meldView->model()->rowCount()>0,
                 "meld list must not be empty for incoming creates");
    }

    void previewBulkThreshold(void)
    {
        SyncPreview::Preview p;

        for(int i=0; i<SyncPreview::BULK_PREVIEW_THRESHOLD; ++i)
        {
            SyncPreview::Item item;
            item.id=QStringLiteral("n%1").arg(i);
            item.category=SyncPreview::Category::Create;
            item.fromLocal=true;
            p.items << item;
        }

        QVERIFY2(!p.needsAttention(), "pure creates are not attention");
        QVERIFY2(!SyncPreview::needsPreview(p),
                 "at threshold preview stays silent");

        SyncPreview::Item extra;
        extra.id=QStringLiteral("extra");
        extra.category=SyncPreview::Category::Create;
        extra.fromLocal=true;
        p.items << extra;

        QVERIFY2(SyncPreview::needsPreview(p),
                 "more than 1000 changes must open preview");
    }

    // Регрессия fix/334: кэш id-индекса дерева не инвалидировался
    // при создании записи в обход модели (insertNewRecord и др.)
    // после первого ensureIdIndex: getRecordPath новой записи
    // возвращал пусто, и семантический поиск молча выбрасывал
    // такие хиты как «протухшие», хотя запись в индексе векторов есть
    void idIndexSeesSessionCreatedRecord(void)
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString xml=dir.filePath(QStringLiteral("mytetra.xml"));
        QFile xmlFile(xml);
        QVERIFY(xmlFile.open(QIODevice::WriteOnly));
        xmlFile.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<root><format version=\"1\" subversion=\"2\" />"
                      "<content><node id=\"b1\" name=\"Branch\" crypt=\"\">"
                      "<recordtable>"
                      "<record id=\"r1\" name=\"Old\" dir=\"r1\" file=\"text.html\"/>"
                      "</recordtable></node></content></root>\n");
        xmlFile.close();

        KnowTreeModel model(AppContext::instance().backlinkIndex(),
                            AppContext::instance().dispatcher());
        model.initFromXML(xml);

        // Первый запрос строит кэш индекса (старая запись видна)
        QVERIFY2(!model.getRecordPath(QStringLiteral("r1")).isEmpty(),
                 "loaded record must resolve its path");

        // Новая запись — напрямую в таблицу ветки, как со всех
        // мест создания (диалог, клиппер, MCP, синк)
        TreeItem *branch=model.getItemById(QStringLiteral("b1"));
        QVERIFY(branch!=nullptr);
        RecordTableData *table=branch->recordtableGetTableData();
        QVERIFY(table!=nullptr);

        Record rec;
        rec.setField(QStringLiteral("id"), QStringLiteral("r2"));
        rec.setField(QStringLiteral("name"), QStringLiteral("New"));
        rec.setField(QStringLiteral("dir"), QStringLiteral("r2"));
        rec.setField(QStringLiteral("file"), QStringLiteral("text.html"));
        table->appendSyncedRecord(rec);

        // Кэш обязан перестроиться по поколению членства
        QVERIFY2(!model.getRecordPath(QStringLiteral("r2")).isEmpty(),
                 "session-created record must resolve its path");
        QVERIFY2(model.getRecord(QStringLiteral("r2"))!=nullptr,
                 "session-created record must be found by id");

        // И удаление тоже видно без перезапуска
        table->deleteRecordById(QStringLiteral("r2"));
        QVERIFY2(model.getRecord(QStringLiteral("r2"))==nullptr,
                 "deleted record must disappear from id index");
    }

    void sidecarLoadedOnXmlLoad(void)
    {
        // initFromXML обязан поднимать mytetra.sync рядом с базой:
        // иначе tombstone'ы и история правок теряются при каждом старте
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString xml=dir.filePath(QStringLiteral("mytetra.xml"));
        const QString sync=dir.filePath(QStringLiteral("mytetra.sync"));

        QFile xmlFile(xml);
        QVERIFY(xmlFile.open(QIODevice::WriteOnly));
        xmlFile.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<root><format version=\"1\" subversion=\"2\" />"
                      "<content><node id=\"b1\" name=\"Branch\" crypt=\"\"/>"
                      "</content></root>\n");
        xmlFile.close();

        QFile syncFile(sync);
        QVERIFY(syncFile.open(QIODevice::WriteOnly));
        syncFile.write("{\"version\":1,"
                       "\"entries\":{\"e1\":{\"mtime\":1,\"hash\":\"h\",\"kind\":\"note\"}},"
                       "\"tombstones\":{\"gone\":123}}");
        syncFile.close();

        KnowTreeModel model(AppContext::instance().backlinkIndex(),
                            AppContext::instance().dispatcher());
        model.initFromXML(xml);

        QVERIFY2(SyncSidecar::instance().isLoaded(), "sidecar must load on XML open");
        QVERIFY2(SyncSidecar::instance().hasEntry(QStringLiteral("e1")),
                 "sidecar entries must be read");
        QVERIFY2(SyncSidecar::instance().tombstones().contains(QStringLiteral("gone")),
                 "sidecar tombstones must be read");
    }

    void encryptedNamesHidden(void)
    {
        // У шифрованных веток/заметок в манифесте сырой шифртекст:
        // предпросмотр не должен показывать его как имя
        SyncManifest local, remote;
        SyncBranchInfo lb, rb;
        lb.id=QStringLiteral("b1");
        lb.fields.insert(QStringLiteral("crypt"), QStringLiteral("1"));
        lb.fields.insert(QStringLiteral("name"),
                         QStringLiteral("UkM1U0lNUAMz//KDSXuE91BmcOi2qOLN"));
        rb=lb;
        rb.fields.insert(QStringLiteral("name"),
                         QStringLiteral("UkM1U0lNUANyRjy1LVCz2OK7kwJKh"));
        local.branches.insert(lb.id, lb);
        remote.branches.insert(rb.id, rb);

        SyncNoteInfo ln, rn;
        ln.id=QStringLiteral("n1");
        ln.branchId=QStringLiteral("b1");
        ln.crypt=true;
        ln.fields.insert(QStringLiteral("crypt"), QStringLiteral("1"));
        ln.fields.insert(QStringLiteral("name"),
                         QStringLiteral("UkM1U0lNUAPliAaJe+bXnG9vbE/O/J"));
        ln.hash=QStringLiteral("h");
        ln.fhash=QStringLiteral("f");
        ln.mtime=100;
        local.notes.insert(ln.id, ln);
        remote.notes.insert(ln.id, ln);

        SyncPlan plan;
        plan.uploadNotes << QStringLiteral("n1");
        plan.uploadBranches << QStringLiteral("b1");

        const SyncPreview::Preview preview=
            SyncPreview::classify(plan, local, remote);
        QCOMPARE(preview.items.size(), 2);

        for(const SyncPreview::Item &item : preview.items)
        {
            QVERIFY2(!item.name.startsWith(QStringLiteral("UkM1")),
                     "ciphertext must not leak into preview name");
            QCOMPARE(item.name, QStringLiteral("(зашифровано)"));
        }

        const SyncPreview::Item &branchItem=preview.items.at(1);
        QVERIFY2(!branchItem.ownName.startsWith(QStringLiteral("UkM1")),
                 "own ciphertext must not leak");
        QVERIFY2(!branchItem.otherName.startsWith(QStringLiteral("UkM1")),
                 "other ciphertext must not leak");
    }

    void encryptedLinkNoPhantom(void)
    {
        // Шифрованный link-аттач: старый пир отдаёт пустую ссылку,
        // новый — сырой шифртекст. Это не причина вечного Rename
        SyncManifest local, remote;
        SyncNoteInfo ln, rn;
        ln.id=QStringLiteral("n1");
        ln.branchId=QStringLiteral("b1");
        ln.crypt=true;
        ln.hash=QStringLiteral("same");
        ln.fhash=QStringLiteral("same");
        ln.mtime=123;
        ln.fields.insert(QStringLiteral("crypt"), QStringLiteral("1"));

        SyncAttachInfo la, ra;
        la.id=QStringLiteral("a1");
        la.type=QStringLiteral("link");
        la.fileName=QStringLiteral("UkM1fileName");
        la.link=QStringLiteral("UkM1link");
        la.hash=SyncManifestBuilder::sha256Bytes(la.link.toUtf8());

        ra.id=la.id;
        ra.type=QStringLiteral("link");
        ra.link=QString();
        ra.hash=SyncManifestBuilder::sha256Bytes(QByteArray());

        ln.attaches << la;
        rn=ln;
        rn.attaches.clear();
        rn.attaches << ra;
        local.notes.insert(ln.id, ln);
        remote.notes.insert(rn.id, rn);

        const SyncPlan plan=SyncManifestBuilder::compare(local, remote, false);
        QVERIFY2(plan.empty(),
                 "encrypted link ciphertext vs empty old-peer link must not plan");

        // Обратная сторона: локально ссылка потеряна, у пира шифртекст —
        // тянем и чиним, а не считаем равным
        const SyncPlan repair=SyncManifestBuilder::compare(remote, local, false);
        QCOMPARE(repair.downloadNotes.size(), 1);
        QCOMPARE(repair.downloadNotes.first(), QStringLiteral("n1"));
    }

    void findAttachFileWithoutName(void)
    {
        // Шифрованный аттач без пароля: поле fileName недоступно,
        // но файл на диске должен находиться по id (id.ext)
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile f(dir.filePath(QStringLiteral("att123.pdf")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();

        const QString found=Attach::findExistingFile(
            dir.path(), QStringLiteral("file"), QStringLiteral("att123"),
            QString());

        QCOMPARE(QFileInfo(found).fileName(), QStringLiteral("att123.pdf"));
    }

    void detectSecret(void)
    {
        const QString html=QStringLiteral("<p>pass <a href=\"secret\">***</a></p>");
        QCOMPARE(SyncSidecar::noteContentFeatures(html),
                 QStringList() << QStringLiteral("secret"));
    }

    void detectHeadings(void)
    {
        QCOMPARE(SyncSidecar::noteContentFeatures(QStringLiteral("<h2>Title</h2>")),
                 QStringList() << QStringLiteral("headings"));
        QCOMPARE(SyncSidecar::noteContentFeatures(QStringLiteral("<H4>x</H4>")),
                 QStringList() << QStringLiteral("headings"));
    }

    void detectVoice(void)
    {
        const QString html=QStringLiteral("<a href=\"voicenote://abc.opus\">x</a>");
        QCOMPARE(SyncSidecar::noteContentFeatures(html),
                 QStringList() << QStringLiteral("voice") << QStringLiteral("audio"));
    }

    void detectPlain(void)
    {
        QVERIFY2(SyncSidecar::noteContentFeatures(
                     QStringLiteral("<p>Обычный текст</p>")).isEmpty(),
                 "plain note must report no features");
        QVERIFY2(SyncSidecar::noteContentFeatures(
                     QString::fromLatin1("\x01\x02\x03\xff\xfe binary")).isEmpty(),
                 "ciphertext must report no features");
    }

    void sidecarFeaturesRoundtrip(void)
    {
        // touchNote считает фичи из контента и кладёт в entry;
        // save/load их переживают (feat/619)
        const QString xmlPath=m_tmp.filePath(QStringLiteral("t.sync.xml"));
        SyncSidecar::init(xmlPath);

        SyncSidecar::touchNote(QStringLiteral("r1"),
            QStringLiteral("<p>x <a href=\"secret\">y</a></p>").toUtf8());

        SyncSidecar::Entry e=SyncSidecar::instance().entry(QStringLiteral("r1"));
        QCOMPARE(e.features, QStringList() << QStringLiteral("secret"));

        QVERIFY2(SyncSidecar::instance().save(), "sidecar must save");

        // Перечитываем с диска в тот же синглтон
        QVERIFY2(SyncSidecar::instance().load(xmlPath), "sidecar must reload");
        SyncSidecar::Entry e2=SyncSidecar::instance().entry(QStringLiteral("r1"));
        QCOMPARE(e2.features, QStringList() << QStringLiteral("secret"));
    }

    void attachHashCache(void)
    {
        // Кеш хешей вложений (feat/325): манифест не должен перечитывать
        // неизменённые файлы. Попадание — только при точном совпадении
        // size+mtime, любое расхождение — промах и пересчет вызывающим
        const QString xmlPath=m_tmp.filePath(QStringLiteral("attach.sync.xml"));
        SyncSidecar::init(xmlPath);

        // Пустой кеш: промах
        QCOMPARE(SyncSidecar::instance().cachedAttachHash(
                     QStringLiteral("x://a.bin"), 100, 12345), QString());

        // Первое запоминание поднимает грязный флаг (обход выучил новое)
        SyncSidecar::instance().setAttachHash(QStringLiteral("x://a.bin"),
                                             QStringLiteral("h1"),
                                             100, 12345);
        QCOMPARE(SyncSidecar::instance().takeAttachHashesDirty(), true);

        // Точное совпадение — попадание
        QCOMPARE(SyncSidecar::instance().cachedAttachHash(
                     QStringLiteral("x://a.bin"), 100, 12345),
                 QStringLiteral("h1"));

        // Идемпотентный обход: флаг не поднимается, файл не перезаписывается
        SyncSidecar::instance().setAttachHash(QStringLiteral("x://a.bin"),
                                             QStringLiteral("h1"),
                                             100, 12345);
        QCOMPARE(SyncSidecar::instance().takeAttachHashesDirty(), false);

        // Другой размер — перезаписан, пересчет
        QCOMPARE(SyncSidecar::instance().cachedAttachHash(
                     QStringLiteral("x://a.bin"), 101, 12345), QString());

        // Другое mtime — пересчет
        QCOMPARE(SyncSidecar::instance().cachedAttachHash(
                     QStringLiteral("x://a.bin"), 100, 12346), QString());

        // Перезаписанный файл: новый хеш запоминается и отдается
        SyncSidecar::instance().setAttachHash(QStringLiteral("x://a.bin"),
                                             QStringLiteral("h2"),
                                             101, 12346);
        QCOMPARE(SyncSidecar::instance().cachedAttachHash(
                     QStringLiteral("x://a.bin"), 101, 12346),
                 QStringLiteral("h2"));

        // Секция переживает сейв/лоад сайдкара
        QVERIFY2(SyncSidecar::instance().save(), "sidecar must save");
        QVERIFY2(SyncSidecar::instance().load(xmlPath), "sidecar must reload");
        QCOMPARE(SyncSidecar::instance().cachedAttachHash(
                     QStringLiteral("x://a.bin"), 101, 12346),
                 QStringLiteral("h2"));
        QCOMPARE(SyncSidecar::instance().takeAttachHashesDirty(), false);
    }

    void touchJournal(void)
    {
        // Append-журнал (feat/326): правка заметки не переписывает весь
        // сайдкар; состояние восстанавливается реплеем при загрузке,
        // оборванный после краша хвост отбрасывается.
        // Сайдкар зовется mytetra.sync по каталогу XML: у каждого теста
        // свой подкаталог, иначе сосед оставит "чужой" сайдкар
        const QString dir=m_tmp.path()+QStringLiteral("/jdir");
        QVERIFY2(QDir().mkpath(dir), "journal test dir must be created");
        const QString xmlPath=dir+QStringLiteral("/journal.sync.xml");
        SyncSidecar::init(xmlPath);
        const QString journalPath=SyncSidecar::journalPathForXml(xmlPath);
        const QString sidecarPath=SyncSidecar::sidecarPathForXml(xmlPath);

        // Первая правка: журнальная строка, полного файла еще нет
        SyncSidecar::touchNote(QStringLiteral("r1"),
            QStringLiteral("<p>hello</p>").toUtf8());
        QVERIFY2(QFile::exists(journalPath),
                 "journal must appear after touch");
        QVERIFY2(!QFile::exists(sidecarPath),
                 "single touch must not rewrite the full sidecar");

        // Правка той же записи: в журнале обе, реплей берет последнюю
        SyncSidecar::touchNote(QStringLiteral("r1"),
            QStringLiteral("<p>world</p>").toUtf8());

        QVERIFY2(SyncSidecar::instance().load(xmlPath),
                 "sidecar must reload");
        const SyncSidecar::Entry e=SyncSidecar::instance().entry(
            QStringLiteral("r1"));
        QCOMPARE(e.kind, QStringLiteral("note"));
        QCOMPARE(e.hash, SyncManifestBuilder::sha256Bytes(
                     QStringLiteral("<p>world</p>").toUtf8()));
        QVERIFY2(e.mtime>0, "replay must restore mtime");

        // Обрыв хвоста (краш посреди записи): недописанная строка
        // отбрасывается, ранние строки выживают
        {
            QFile journal(journalPath);
            QVERIFY2(journal.open(QIODevice::Append),
                     "journal must open for torn tail");
            journal.write("{\"id\":\"r2\",\"mti"); // без перевода строки
            journal.close();
        }
        QVERIFY2(SyncSidecar::instance().load(xmlPath),
                 "sidecar must reload after torn tail");
        QVERIFY2(SyncSidecar::instance().hasEntry(QStringLiteral("r1")),
                 "good lines must survive torn tail");
        QVERIFY2(!SyncSidecar::instance().hasEntry(QStringLiteral("r2")),
                 "torn line must be dropped");

        // Полная запись поглощает журнал
        QVERIFY2(SyncSidecar::instance().save(), "sidecar must save");
        QVERIFY2(!QFile::exists(journalPath),
                 "full save must truncate journal");
        QVERIFY2(QFile::exists(sidecarPath), "full save must write base");
        QVERIFY2(SyncSidecar::instance().load(xmlPath),
                 "sidecar must reload after compaction");
        QVERIFY2(SyncSidecar::instance().hasEntry(QStringLiteral("r1")),
                 "entry must survive compaction");
    }

    void touchJournalCompaction(void)
    {
        // Пороговый размер журнала включает компакцию: полная запись
        // и очистка. Порог не хардкодим - ждем исчезновения файла.
        // Отдельный подкаталог: сайдкар зовется mytetra.sync по каталогу
        const QString dir=m_tmp.path()+QStringLiteral("/cdir");
        QVERIFY2(QDir().mkpath(dir), "compaction test dir must be created");
        const QString xmlPath=dir+QStringLiteral("/compact.sync.xml");
        SyncSidecar::init(xmlPath);
        const QString journalPath=SyncSidecar::journalPathForXml(xmlPath);
        const QString sidecarPath=SyncSidecar::sidecarPathForXml(xmlPath);

        int touches=0;

        // Журнал создается первым же touch, поэтому do-while:
        // крутим, пока компакция не уберет файл (или лимит итераций)
        do
        {
            SyncSidecar::touchNote(QStringLiteral("compact-r%1").arg(touches),
                QByteArray("x"));
            ++touches;
        }
        while(QFile::exists(journalPath) && touches<20000);

        QVERIFY2(!QFile::exists(journalPath),
                 "journal must compact at threshold");
        QVERIFY2(QFile::exists(sidecarPath), "compaction must write base");
        QVERIFY2(touches>0, "compaction test must do some touches");
    }

    void firstStartUniqueIds(void)
    {
        // Стартовые ветка/заметка/каталог раньше получали фиксированные
        // id шаблона (1300000000aaaaaaaaa1/a2/a3) — на двух установках
        // это давало коллизию id после переименования/переноса/правки.
        // Теперь гибрид: цифры шаблона на месте, буквенный блок случаен
        const QString dirA=m_tmp.path()+QStringLiteral("/firstA");
        const QString dirB=m_tmp.path()+QStringLiteral("/firstB");
        QVERIFY(QDir().mkpath(dirA));
        QVERIFY(QDir().mkpath(dirB));

        AppFiles files;
        files.createFirstAppFiles(dirA,
                                  AppFiles::DB | AppFiles::APP_CONFIG);
        files.createFirstAppFiles(dirB,
                                  AppFiles::DB | AppFiles::APP_CONFIG);

        auto readFile=[&](const QString &path) -> QByteArray {
            QFile f(path);
            if(!f.open(QIODevice::ReadOnly))
                return QByteArray();
            return f.readAll();
        };

        const QByteArray xmlA=readFile(dirA+"/data/mytetra.xml");
        const QByteArray xmlB=readFile(dirB+"/data/mytetra.xml");
        QVERIFY2(!xmlA.isEmpty() && !xmlB.isEmpty(),
                 "first-start XML must be created");
        QVERIFY2(!xmlA.contains("aaaaaaaaa") && !xmlB.contains("aaaaaaaaa"),
                 "template letter block must be replaced");

        const QRegularExpression idRe(QStringLiteral(
            "id=\"(1300000000[a-z]{9}[123])\""));
        const QRegularExpression dirRe(QStringLiteral(
            "dir=\"(1300000000[a-z]{9}2)\""));

        QStringList idsA, idsB;
        {
            auto it=idRe.globalMatch(QString::fromLatin1(xmlA));
            while(it.hasNext())
                idsA << it.next().captured(1);
        }
        {
            auto it=idRe.globalMatch(QString::fromLatin1(xmlB));
            while(it.hasNext())
                idsB << it.next().captured(1);
        }
        QCOMPARE(idsA.size(), 2); // ветка + запись
        QCOMPARE(idsB.size(), 2);
        QVERIFY2(idsA.at(0)!=idsA.at(1) && idsA.at(0).endsWith('1')
                     && idsA.at(1).endsWith('3'),
                 "branch/record must keep 1/3 distinction");

        const QRegularExpressionMatch dirMatchA=
            dirRe.match(QString::fromLatin1(xmlA));
        const QRegularExpressionMatch dirMatchB=
            dirRe.match(QString::fromLatin1(xmlB));
        QVERIFY2(dirMatchA.hasMatch() && dirMatchB.hasMatch(),
                 "record dir must be hybrid too");
        const QString dirIdA=dirMatchA.captured(1);
        const QString dirIdB=dirMatchB.captured(1);
        QVERIFY2(dirIdA!=dirIdB, "two installs must not share starter dir");
        QVERIFY2(!idsA.contains(dirIdA) && dirIdA.endsWith('2'),
                 "dir id must differ from branch/record");

        // Текстовая заметка лежит в сгенерированном каталоге
        QVERIFY2(QFile::exists(dirA+"/data/base/"+dirIdA+"/text.html"),
                 "starter text must live in generated dir");
        QVERIFY2(QFile::exists(dirB+"/data/base/"+dirIdB+"/text.html"),
                 "starter text must live in generated dir (B)");

        // Каталог записи из XML совпадает с каталогом на диске
        const QString dirFieldQName=QStringLiteral("dir=\"")+dirIdA+
            QStringLiteral("\"");
        QVERIFY2(QString::fromLatin1(xmlA).contains(dirFieldQName),
                 "XML dir field must match generated directory");

        // conf.ini открывает стартовую ветку по новому id
        const QString confPath=dirA+"/conf.ini";
        const QString conf=QString::fromLatin1(readFile(confPath));
        QVERIFY2(conf.contains(idsA.at(0)), "tree_position must use new id");
        QVERIFY2(!conf.contains("1300000000aaaaaaaaa1"),
                 "template branch id must not remain in conf.ini");

        // Записи разных установок не совпадают (разные случайные блоки)
        QVERIFY2(idsA.at(0)!=idsB.at(0) && dirIdA!=dirIdB,
                 "starter ids must differ between installs");
    }

    void tombDropJournal(void)
    {
        // Журнальные строки надгробий и выкидываний (fix/330): массовое
        // удаление ветки раньше переписывало весь сайдкар на каждый id
        const QString dir=m_tmp.path()+QStringLiteral("/tdir");
        QVERIFY2(QDir().mkpath(dir), "tomb test dir must be created");
        const QString xmlPath=dir+QStringLiteral("/tomb.sync.xml");
        SyncSidecar::init(xmlPath);
        const QString journalPath=SyncSidecar::journalPathForXml(xmlPath);
        const QString sidecarPath=SyncSidecar::sidecarPathForXml(xmlPath);

        // Живые записи + удаление: надгробие ветки, запись без надгробия
        SyncSidecar::touchNote(QStringLiteral("r1"),
            QStringLiteral("<p>a</p>").toUtf8());
        SyncSidecar::touchNote(QStringLiteral("r2"),
            QStringLiteral("<p>b</p>").toUtf8());
        SyncSidecar::adoptTombstone(QStringLiteral("br1"), 111000);
        SyncSidecar::dropEntry(QStringLiteral("r2"));

        // Ни одной полной записи: сайдкара нет, только журнал
        QVERIFY2(!QFile::exists(sidecarPath),
                 "tomb/drop must not rewrite the full sidecar");
        QVERIFY2(QFile::exists(journalPath), "journal must hold the lines");

        // Реплей: r2 выкинута без надгробия, br1 удалена со временем
        QVERIFY2(SyncSidecar::instance().load(xmlPath), "sidecar must reload");
        QVERIFY2(SyncSidecar::instance().hasEntry(QStringLiteral("r1")),
                 "live entry must survive replay");
        QVERIFY2(!SyncSidecar::instance().hasEntry(QStringLiteral("r2")),
                 "dropped entry must stay gone");
        QVERIFY2(SyncSidecar::instance().tombstones()
                     .value(QStringLiteral("r2"), 0)==0,
                 "drop must not create a tombstone");
        QVERIFY2(SyncSidecar::instance().tombstones()
                     .value(QStringLiteral("br1"), 0)==111000,
                 "adopted tombstone must replay with its time");

        // Воскрешение записью: журнал снимает надгробие
        SyncSidecar::touchNote(QStringLiteral("br1"),
            QStringLiteral("<p>new life</p>").toUtf8());
        QVERIFY2(SyncSidecar::instance().load(xmlPath), "sidecar must reload");
        QVERIFY2(SyncSidecar::instance().hasEntry(QStringLiteral("br1")),
                 "resurrected entry must exist");
        QVERIFY2(SyncSidecar::instance().tombstones()
                     .value(QStringLiteral("br1"), 0)==0,
                 "resurrection must remove the tombstone");

        // Полная запись поглощает журнал, состояние то же
        QVERIFY2(SyncSidecar::instance().save(), "sidecar must save");
        QVERIFY2(!QFile::exists(journalPath), "full save must truncate journal");
        QVERIFY2(SyncSidecar::instance().load(xmlPath), "sidecar must reload");
        QVERIFY2(SyncSidecar::instance().tombstones()
                     .value(QStringLiteral("br1"), 0)==0,
                 "state must survive compaction");
    }

    void classifyWarnsDownload(void)
    {
        // Чужой манифест: заметка с секретом. У меня базовый набор
        // (как classic): скачать скачаю, но показать как у автора — нет
        SyncManifest local, remote;
        SyncNoteInfo rn;
        rn.id=QStringLiteral("n1");
        rn.hash=QStringLiteral("h2");
        rn.features=QStringList() << QStringLiteral("secret");
        remote.notes.insert(rn.id, rn);

        SyncPlan plan;
        plan.downloadNotes << QStringLiteral("n1");

        const SyncPreview::Preview preview=
            SyncPreview::classify(plan, local, remote,
                                  QStringList(), QStringList());

        QCOMPARE(preview.items.size(), 1);
        QCOMPARE(preview.items.first().missingRender,
                 QStringList() << QStringLiteral("secret"));
        QVERIFY2(preview.needsAttention(), "render warn must force attention");
    }

    void classifyWarnsUpload(void)
    {
        // Моя заметка с заголовком едет пиру с базовым набором
        SyncManifest local, remote;
        SyncNoteInfo ln;
        ln.id=QStringLiteral("n1");
        ln.hash=QStringLiteral("h1");
        ln.features=QStringList() << QStringLiteral("headings");
        local.notes.insert(ln.id, ln);

        SyncPlan plan;
        plan.uploadNotes << QStringLiteral("n1");

        const SyncPreview::Preview preview=
            SyncPreview::classify(plan, local, remote,
                                  QStringList(), syncRenderFeatures());

        QCOMPARE(preview.items.size(), 1);
        QCOMPARE(preview.items.first().missingRender,
                 QStringList() << QStringLiteral("headings"));
    }

    void classifySilentWhenSupported(void)
    {
        SyncManifest local, remote;
        SyncNoteInfo rn;
        rn.id=QStringLiteral("n1");
        rn.hash=QStringLiteral("h2");
        rn.features=QStringList() << QStringLiteral("secret");
        remote.notes.insert(rn.id, rn);

        SyncPlan plan;
        plan.downloadNotes << QStringLiteral("n1");

        // Пир и мы умеем секреты — предупреждений нет
        const QStringList both=QStringList() << QStringLiteral("secret");
        const SyncPreview::Preview preview=
            SyncPreview::classify(plan, local, remote, both, both);

        QVERIFY2(preview.items.first().missingRender.isEmpty(),
                 "supported feature must not warn");
    }

    void gateAcceptsOwnVersion(void)
    {
        // Своя версия принимается всегда: иначе каждый бамп ронял бы
        // синк внутри линейки (регрессия feat/619: allowlist отставал)
        const qint64 now=QDateTime::currentMSecsSinceEpoch();

        QJsonObject hello;
        hello[QStringLiteral("proto")]=QStringLiteral("sync/1");
        hello[QStringLiteral("groupId")]=QString();
        hello[QStringLiteral("clientTime")]=now;

        QJsonObject own=hello;
        own[QStringLiteral("app")]=QStringLiteral("9.99");
        own[QStringLiteral("format")]=QStringLiteral("1.2");
        QCOMPARE(SyncHandshake::checkHello(own, &mytetraConfig, now).errorCode,
                 QStringLiteral("version-mismatch"));

        QJsonObject good=hello;
        good[QStringLiteral("app")]=QStringLiteral("1.44");
        good[QStringLiteral("format")]=QStringLiteral("1.2");
        QVERIFY2(SyncHandshake::checkHello(good, &mytetraConfig, now).ok,
                 "classic peer must pass the gate");

        // Своя текущая версия — всегда (ловит отставание allowlist
        // от бампа: гейт собирается из тех же макросов, что бинарь)
        QJsonObject self=hello;
        self[QStringLiteral("app")]=QStringLiteral("%1.%2")
            .arg(APPLICATION_RELEASE_VERSION)
            .arg(APPLICATION_RELEASE_SUBVERSION);
        self[QStringLiteral("format")]=QStringLiteral("%1.%2")
            .arg(CURRENT_FORMAT_VERSION)
            .arg(CURRENT_FORMAT_SUBVERSION);
        QVERIFY2(SyncHandshake::checkHello(self, &mytetraConfig, now).ok,
                 "own version must always pass the gate");

        // Кросс-микро внутри heavy-линейки: 1.242 <-> 1.243 обязаны
        // стыковаться (регрессия fix/621: захардкоженный список отставал
        // от бампа уже на следующем микро-релизе)
        QJsonObject older=hello;
        older[QStringLiteral("app")]=QStringLiteral("1.242");
        older[QStringLiteral("format")]=QStringLiteral("1.2");
        QVERIFY2(SyncHandshake::checkHello(older, &mytetraConfig, now).ok,
                 "previous heavy micro must pass the gate");

        // Чужой мажор и слишком старый минор — отказ
        QJsonObject future=hello;
        future[QStringLiteral("app")]=QStringLiteral("2.0");
        future[QStringLiteral("format")]=QStringLiteral("1.2");
        QCOMPARE(SyncHandshake::checkHello(future, &mytetraConfig, now).errorCode,
                 QStringLiteral("version-mismatch"));

        QJsonObject ancient=hello;
        ancient[QStringLiteral("app")]=QStringLiteral("1.43");
        ancient[QStringLiteral("format")]=QStringLiteral("1.2");
        QCOMPARE(SyncHandshake::checkHello(ancient, &mytetraConfig, now).errorCode,
                 QStringLiteral("version-mismatch"));
    }

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;
};

QTEST_MAIN(TestSyncRender)

#include "test_syncrender.moc"
