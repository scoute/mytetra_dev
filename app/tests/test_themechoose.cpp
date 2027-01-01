// Первый запуск: окно выбора темы (ThemeChooseDialog).
// Четыре карточки с превью, клик применяет тему (сигнал),
// ОК закрывает диалог; выбранная по умолчанию тема отмечается.
#include <QtTest>
#include <QApplication>
#include <QAbstractButton>
#include <QDialogButtonBox>
#include <QSignalSpy>
#include <QPushButton>

#include "views/themeChooseDialog/ThemeChooseDialog.h"

class TestThemeChoose : public QObject
{
    Q_OBJECT

private slots:

    void hasFourThemeCards(void);
    void clickEmitsThemeAndChecksCard(void);
    void okAcceptsDialog(void);
};

void TestThemeChoose::hasFourThemeCards(void)
{
    ThemeChooseDialog dialog(QStringLiteral("juicy"));

    const QList<ThemePreviewButton *> cards=dialog.findChildren<ThemePreviewButton *>();
    QCOMPARE(cards.size(), 4);

    QStringList names;
    QStringList titles;
    for(ThemePreviewButton *card : cards)
    {
        names << card->themeName();
        titles << card->text();
    }
    names.sort();
    QCOMPARE(names,
             QStringList({QStringLiteral("dark"),
                          QStringLiteral("default"),
                          QStringLiteral("juicy"),
                          QStringLiteral("juicy_dark")}));

    // Текущая тема изначально отмечена
    QCOMPARE(dialog.selectedTheme(), QStringLiteral("juicy"));

    bool foundChecked=false;
    for(ThemePreviewButton *card : cards)
        if(card->themeName()==QStringLiteral("juicy"))
            foundChecked=card->isChecked();
    QVERIFY2(foundChecked, "current theme card must be selected");
}

void TestThemeChoose::clickEmitsThemeAndChecksCard(void)
{
    ThemeChooseDialog dialog(QStringLiteral("default"));
    QSignalSpy spy(&dialog, &ThemeChooseDialog::themeSelected);

    ThemePreviewButton *darkCard=nullptr;
    ThemePreviewButton *juicyDarkCard=nullptr;
    const QList<ThemePreviewButton *> cards=dialog.findChildren<ThemePreviewButton *>();
    for(ThemePreviewButton *card : cards)
    {
        if(card->themeName()==QStringLiteral("dark"))
            darkCard=card;
        if(card->themeName()==QStringLiteral("juicy_dark"))
            juicyDarkCard=card;
    }
    QVERIFY(darkCard!=nullptr);
    QVERIFY(juicyDarkCard!=nullptr);

    darkCard->click();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toString(), QStringLiteral("dark"));
    QCOMPARE(dialog.selectedTheme(), QStringLiteral("dark"));
    QVERIFY(darkCard->isChecked());

    juicyDarkCard->click();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toString(), QStringLiteral("juicy_dark"));
    QCOMPARE(dialog.selectedTheme(), QStringLiteral("juicy_dark"));
    QVERIFY(juicyDarkCard->isChecked());
    QVERIFY(!darkCard->isChecked());
}

void TestThemeChoose::okAcceptsDialog(void)
{
    ThemeChooseDialog dialog(QStringLiteral("default"));
    dialog.show();
    QApplication::processEvents();

    QDialogButtonBox *box=dialog.findChild<QDialogButtonBox *>();
    QVERIFY(box!=nullptr);
    QPushButton *ok=box->button(QDialogButtonBox::Ok);
    QVERIFY(ok!=nullptr);

    ok->click();
    QVERIFY(dialog.result()==QDialog::Accepted);
}

QTEST_MAIN(TestThemeChoose)

#include "test_themechoose.moc"
