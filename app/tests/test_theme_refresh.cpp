// Живое обновление иконок при смене темы (fix/475).
// Пункты QComboBox и составные иконки (цвет текста/фона) должны
// перерисовываться вместе с остальными действиями и кнопками.
#include <QtTest>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QObject>
#include <QToolBar>
#include <QToolButton>

#include "libraries/helpers/IconHelper.h"
#include "libraries/wyedit/EditorDropDownButton.h"
#include "views/record/MetaEditor.h"

class TestThemeRefresh : public QObject
{
    Q_OBJECT

private slots:

    void init(void);
    void cleanup(void);

    void comboItemIconFollowsTheme(void);
    void themeCallbackRefreshesAndDropsDeadOwners(void);
    void dropDownButtonMatchesToolbarIconSize(void);
    void darkThemeUsesSeparateIconSet(void);
    void darkThemeNoteAreaUsesLightPaper(void);
};

void TestThemeRefresh::init(void)
{
    IconHelper::setIconTheme(QString());
}

void TestThemeRefresh::cleanup(void)
{
    IconHelper::setIconTheme(QString());
}

void TestThemeRefresh::comboItemIconFollowsTheme(void)
{
    const QString path=QStringLiteral(":/resource/pic/find_in_base_any.svg");

    QComboBox combo;
    combo.addItem(IconHelper::icon(path), QStringLiteral("Any word"));

    const QIcon standardIcon=IconHelper::icon(path);
    QCOMPARE(combo.itemIcon(0).cacheKey(), standardIcon.cacheKey());

    IconHelper::setIconTheme(QStringLiteral("juicy"));
    const QIcon juicyIcon=IconHelper::icon(path);
    QVERIFY(juicyIcon.cacheKey()!=standardIcon.cacheKey());
    QCOMPARE(combo.itemIcon(0).cacheKey(), juicyIcon.cacheKey());

    IconHelper::setIconTheme(QString());
    QCOMPARE(combo.itemIcon(0).cacheKey(), IconHelper::icon(path).cacheKey());
}

void TestThemeRefresh::themeCallbackRefreshesAndDropsDeadOwners(void)
{
    int calls=0;
    QObject *owner=new QObject;

    IconHelper::addThemeChangeCallback(owner, [&calls]() {
        ++calls;
    });

    IconHelper::setIconTheme(QStringLiteral("juicy"));
    QCOMPARE(calls, 1);

    IconHelper::setIconTheme(QString());
    QCOMPARE(calls, 2);

    delete owner;
    IconHelper::setIconTheme(QStringLiteral("juicy"));
    QCOMPARE(calls, 2);

    IconHelper::setIconTheme(QString());
}

void TestThemeRefresh::dropDownButtonMatchesToolbarIconSize(void)
{
    QToolBar bar;
    bar.setIconSize(QSize(24, 24));

    EditorDropDownButton *dropDown=new EditorDropDownButton(&bar);
    bar.addWidget(dropDown);
    bar.show();
    QCoreApplication::processEvents();

    QToolButton *button=dropDown->findChild<QToolButton *>();
    QVERIFY(button!=nullptr);
    QCOMPARE(button->iconSize(), QSize(24, 24));
}

void TestThemeRefresh::darkThemeUsesSeparateIconSet(void)
{
    const QString path=QStringLiteral(":/resource/pic/find_in_base_any.svg");

    IconHelper::setIconTheme(QStringLiteral("juicy"));
    const QIcon lightIcon=IconHelper::icon(path);
    QVERIFY(IconHelper::resolve(path).contains(QStringLiteral("/JuicyDuotone/")));

    QComboBox combo;
    combo.addItem(lightIcon, QStringLiteral("Any word"));

    IconHelper::setIconTheme(QStringLiteral("juicy_dark"));
    QVERIFY(IconHelper::resolve(path).contains(QStringLiteral("/JuicyDuotoneDark/")));

    const QIcon darkIcon=IconHelper::icon(path);
    QVERIFY(darkIcon.cacheKey()!=lightIcon.cacheKey());
    QCOMPARE(combo.itemIcon(0).cacheKey(), darkIcon.cacheKey());
}

void TestThemeRefresh::darkThemeNoteAreaUsesLightPaper(void)
{
    QCOMPARE(MetaEditor::effectiveNotePaperColor(QStringLiteral("juicy_dark"), QString()),
             QStringLiteral("#9da9ba"));
    QCOMPARE(MetaEditor::effectiveNoteFontColor(QStringLiteral("juicy_dark"), QString()),
             QStringLiteral("#000000"));

    QFile css(QStringLiteral(":/resource/standartconfig/any/themes/juicy_dark/stylesheet.css"));
    QVERIFY(css.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text=QString::fromUtf8(css.readAll());
    QVERIFY(text.contains(QStringLiteral("QWidget[objectName=\"textArea\"]")));
    QVERIFY(text.contains(QStringLiteral("background-color: #9da9ba")));
    QVERIFY(text.contains(QStringLiteral("color: #000000")));
}

QTEST_MAIN(TestThemeRefresh)

#include "test_theme_refresh.moc"
