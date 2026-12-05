// Галки поиска по базе (см. 266): дефолты и раундтрип.
// AppConfigFind работает на прямом QSettings без AppContext,
// хост геттерам не нужен
#include <QtTest>
#include <QApplication>
#include <QTemporaryDir>
#include <QSettings>

#include "models/appConfig/AppConfigFind.h"

class TestSearchConfig : public QObject
{
    Q_OBJECT

private slots:

    // Все три галки по умолчанию включены
    void defaultsTrue(void)
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        QSettings conf(tmp.filePath(QStringLiteral("test.ini")),
                       QSettings::IniFormat);

        AppConfigFind findSection;
        findSection.setBackend(&conf, nullptr);

        QVERIFY(findSection.get_findscreen_autocomplete());
        QVERIFY(findSection.get_findscreen_layout_translit());
        QVERIFY(findSection.get_findscreen_fts_text());
    }

    // Запись читается обратно
    void roundtrip(void)
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        QSettings conf(tmp.filePath(QStringLiteral("test.ini")),
                       QSettings::IniFormat);

        AppConfigFind findSection;
        findSection.setBackend(&conf, nullptr);

        findSection.set_findscreen_autocomplete(false);
        findSection.set_findscreen_layout_translit(false);
        findSection.set_findscreen_fts_text(false);

        QVERIFY(!findSection.get_findscreen_autocomplete());
        QVERIFY(!findSection.get_findscreen_layout_translit());
        QVERIFY(!findSection.get_findscreen_fts_text());

        findSection.set_findscreen_autocomplete(true);
        findSection.set_findscreen_layout_translit(true);
        findSection.set_findscreen_fts_text(true);

        QVERIFY(findSection.get_findscreen_autocomplete());
        QVERIFY(findSection.get_findscreen_layout_translit());
        QVERIFY(findSection.get_findscreen_fts_text());
    }
};

QTEST_MAIN(TestSearchConfig)

#include "test_searchconfig.moc"
