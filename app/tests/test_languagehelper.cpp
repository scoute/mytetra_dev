// LanguageHelper: Qt-переводчик следует за языком интерфейса (см. fix/642).
// Стандартные кнопки QDialogButtonBox переводятся кутёшным qt_*.qm,
// а не нашим .qm: проверяется реальный текст кнопки Cancel.
#include <QtTest>
#include <QApplication>
#include <QDialogButtonBox>
#include <QPushButton>

#include "libraries/helpers/LanguageHelper.h"


class TestLanguageHelper : public QObject
{
    Q_OBJECT

private:
    QString cancelText(void)
    {
        QDialogButtonBox box(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        QPushButton *cancelButton=box.button(QDialogButtonBox::Cancel);

        if(cancelButton==nullptr)
            return QStringLiteral("<no-button>");

        return cancelButton->text().remove(QStringLiteral("&"));
    }

private slots:
    // Немецкий: Qt поставляет qt_de.qm, Cancel -> Abbrechen
    void qtFollowsGerman(void)
    {
        QVERIFY(LanguageHelper::switchLanguage(QStringLiteral("de")));
        QCOMPARE(LanguageHelper::currentLanguage(), QStringLiteral("de"));
        QCOMPARE(cancelText(), QStringLiteral("Abbrechen"));
    }

    // Испанский: Qt поставляет qt_es.qm, Cancel -> Cancelar
    void qtFollowsSpanish(void)
    {
        QVERIFY(LanguageHelper::switchLanguage(QStringLiteral("es")));
        QCOMPARE(cancelText(), QStringLiteral("Cancelar"));
    }

    // Голландский: qt_nl.qm у Qt нет - кнопки остаются английскими,
    // а наш переводчик при этом исправно встает
    void qtFallbackDutch(void)
    {
        QVERIFY(LanguageHelper::switchLanguage(QStringLiteral("nl")));
        QCOMPARE(LanguageHelper::currentLanguage(), QStringLiteral("nl"));
        QCOMPARE(cancelText(), QStringLiteral("Cancel"));
    }

    // Английский: оба переводчика сняты, кнопки исходные
    void qtEnglish(void)
    {
        QVERIFY(LanguageHelper::switchLanguage(QStringLiteral("en")));
        QCOMPARE(cancelText(), QStringLiteral("Cancel"));
    }

    // Несуществующий язык: наш .qm не грузится, оба сняты
    void badLanguage(void)
    {
        QVERIFY(!LanguageHelper::switchLanguage(QStringLiteral("xx")));
        QCOMPARE(cancelText(), QStringLiteral("Cancel"));
    }
};


QTEST_MAIN(TestLanguageHelper)
#include "test_languagehelper.moc"
