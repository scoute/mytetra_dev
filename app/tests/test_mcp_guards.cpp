// MCP-гарды и поведение инструментов на QTest.
// Покрывает fix/391 (htmlToPlain не зависает на числовых сущностях),
// fix/392 (операции над псевдо-корнем ветки "0" отклоняются),
// fix/414 (обновление индекса бэклинков после MCP create/update).
#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QSettings>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QStringList>

#include "libraries/mcp/McpTools.h"
#include "models/tree/KnowTreeModel.h"
#include "models/tree/TreeItem.h"
#include "models/recordTable/RecordTableData.h"
#include "models/recordTable/Record.h"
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

class TestMcpGuards : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void htmlToPlainNoHang(void);
    void htmlToPlainEntities(void);
    void rootBranchOpsRefused(void);
    void backlinksUpdatedOnCreateAndUpdate(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;
    QString m_xmlPath;
};

void TestMcpGuards::initTestCase(void)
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

    const QString dbDir=m_tmp.filePath(QStringLiteral("mcpdb"));
    QVERIFY(QDir().mkpath(dbDir+QStringLiteral("/trash")));
    QVERIFY(QDir().mkpath(dbDir+QStringLiteral("/base")));

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("mcpguards.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;
    m_settings->setValue(QStringLiteral("tetradir"), dbDir);
    m_settings->setValue(QStringLiteral("trashdir"), dbDir+QStringLiteral("/trash"));

    m_xmlPath=dbDir+QStringLiteral("/mytetra.xml");
    QFile xml(m_xmlPath);
    QVERIFY(xml.open(QIODevice::WriteOnly | QIODevice::Text));
    {
        QTextStream out(&xml);
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               "<mytetra>\n  <format version=\"1\" subversion=\"2\"/>\n</mytetra>\n";
    }
}

void TestMcpGuards::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

void TestMcpGuards::htmlToPlainNoHang(void)
{
    // fix/391: раньше while(match) на модифицируемой строке крутился
    // вечно на &#0;/&#128512;. Проверяем быстрый возврат и результат
    QElapsedTimer timer;
    timer.start();

    const QString plain=McpTools::htmlToPlain(
        QStringLiteral("<p>a&#0;b&#128512;c&#x110000;d&#xD800;e&#;f</p>"));

    QVERIFY2(timer.elapsed()<1000, "htmlToPlain must not hang on entities");
    QVERIFY2(plain.contains(QStringLiteral("a")), qPrintable(plain));
    QVERIFY2(plain.contains(QStringLiteral("b")), qPrintable(plain));
    QVERIFY2(plain.contains(QStringLiteral("c")), qPrintable(plain));
    QVERIFY2(plain.contains(QString::fromUcs4(
                 QVector<uint>{0x1F600}.constData(), 1)),
             "astral entity must decode to surrogate pair");
    // Невалидные числовые сущности выброшены, а не заменены сами на себя
    QVERIFY2(!plain.contains(QStringLiteral("&#0;")), qPrintable(plain));
    QVERIFY2(!plain.contains(QStringLiteral("&#128512;")), qPrintable(plain));
    QVERIFY2(!plain.contains(QStringLiteral("&#x110000;")), qPrintable(plain));
    QVERIFY2(!plain.contains(QStringLiteral("&#xD800;")), qPrintable(plain));
}

void TestMcpGuards::htmlToPlainEntities(void)
{
    QCOMPARE(McpTools::htmlToPlain(
                 QStringLiteral("<p>Hello &amp; &lt;world&gt;</p>")),
             QStringLiteral("Hello & <world>"));

    QCOMPARE(McpTools::htmlToPlain(QStringLiteral("&#65;&#x42;")),
             QStringLiteral("AB"));

    QCOMPARE(McpTools::htmlToPlain(QStringLiteral("&#0;ok")),
             QStringLiteral("ok"));

    // script/style вырезаются вместе с содержимым
    const QString stripped=McpTools::htmlToPlain(
        QStringLiteral("<script>alert(1)</script><style>p{}</style><b>x</b>"));
    QVERIFY2(!stripped.contains(QStringLiteral("alert")), qPrintable(stripped));
    QVERIFY2(!stripped.contains(QStringLiteral("p{}")), qPrintable(stripped));
    QVERIFY2(stripped.contains(QStringLiteral("x")), qPrintable(stripped));
}

void TestMcpGuards::rootBranchOpsRefused(void)
{
    BacklinkIndex *backlinks=AppContext::instance().backlinkIndex();
    EditorShowTextDispatcher *dispatcher=AppContext::instance().dispatcher();
    QVERIFY(backlinks!=nullptr && dispatcher!=nullptr);

    KnowTreeModel model(backlinks, dispatcher);
    QVERIFY(model.initFromXML(m_xmlPath));
    backlinks->setTreeModel(&model);

    QString error;

    // Создаем обычную ветку для целей move
    const QJsonObject made=McpTools::applyCreateBranch(
        &model, QString(), QStringLiteral("branch-1"),
        QStringLiteral("Branch 1"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // fix/392: getItemById("0") — корень; удалять/переименовывать/
    // переносить его нельзя
    error.clear();
    McpTools::applyDeleteBranch(&model, QStringLiteral("0"), error);
    QVERIFY2(!error.isEmpty(), "delete of root branch must be refused");
    QVERIFY(model.getRootItem()!=nullptr);

    error.clear();
    McpTools::applyRenameBranch(&model, QStringLiteral("0"),
                                QStringLiteral("RenamedRoot"), error);
    QVERIFY2(!error.isEmpty(), "rename of root branch must be refused");
    QVERIFY(model.getRootItem()!=nullptr);

    error.clear();
    McpTools::applyMoveBranch(&model, QStringLiteral("0"),
                              QStringLiteral("branch-1"), true, error);
    QVERIFY2(!error.isEmpty(), "move of root branch must be refused");
    QVERIFY(model.getRootItem()!=nullptr);

    // Псевдо-корень как цель переноса (asChild=true) — это обычный
    // верхний уровень, вызов не должен ломать модель/корень
    error.clear();
    McpTools::applyMoveBranch(&model, QStringLiteral("branch-1"),
                              QStringLiteral("0"), true, error);
    QVERIFY(model.getRootItem()!=nullptr);
}

void TestMcpGuards::backlinksUpdatedOnCreateAndUpdate(void)
{
    BacklinkIndex *backlinks=AppContext::instance().backlinkIndex();
    EditorShowTextDispatcher *dispatcher=AppContext::instance().dispatcher();

    KnowTreeModel model(backlinks, dispatcher);
    QVERIFY(model.initFromXML(m_xmlPath));
    backlinks->setTreeModel(&model);

    QString error;
    McpTools::applyCreateBranch(&model, QString(), QStringLiteral("bl-branch"),
                                QStringLiteral("Links"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // Создаем целевую заметку и источник
    const QJsonObject n1=McpTools::applyCreateNote(
        &model, QStringLiteral("bl-branch"), QStringLiteral("bl-target"),
        QStringLiteral("Target"), QStringLiteral("<p>target</p>"), QString(), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QString targetId=n1.value(QStringLiteral("id")).toString();
    QVERIFY(!targetId.isEmpty());

    const QJsonObject n2=McpTools::applyCreateNote(
        &model, QStringLiteral("bl-branch"), QStringLiteral("bl-source"),
        QStringLiteral("Source"), QStringLiteral("<p>no links yet</p>"), QString(), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QString sourceId=n2.value(QStringLiteral("id")).toString();
    QVERIFY(!sourceId.isEmpty());

    // Update с ссылкой: индекс должен обновиться сразу (fix/414)
    QStringList updated;
    const bool ok=McpTools::applyUpdateNote(
        &model, sourceId,
        false, QString(), true,
        QStringLiteral("<a href=\"mytetra://note/%1\">to target</a>").arg(targetId),
        false, QString(), error, updated);
    QVERIFY2(ok, qPrintable(error));
    QVERIFY2(updated.contains(QStringLiteral("text")), "text must be updated");
    QVERIFY2(backlinks->backlinksOf(targetId).contains(sourceId),
             "update must refresh outgoing backlinks");

    // Create с ссылкой: тоже сразу
    const QJsonObject n3=McpTools::applyCreateNote(
        &model, QStringLiteral("bl-branch"), QStringLiteral("bl-third"),
        QStringLiteral("Third"),
        QStringLiteral("<a href=\"mytetra://note/%1\">link</a>").arg(targetId),
        QString(), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QString thirdId=n3.value(QStringLiteral("id")).toString();
    QVERIFY(!thirdId.isEmpty());
    QVERIFY2(backlinks->backlinksOf(targetId).contains(thirdId),
             "create must refresh outgoing backlinks");
}

QTEST_MAIN(TestMcpGuards)

#include "test_mcp_guards.moc"
