// Union-поиск: раскладка и транслит (см. 264).
// Чистая логика без AppContext: варианты SearchVariants и ядро
// FindScreen::matchWords (приватный статик, в тестах открыт
// через -Dprivate=public как во всех qtest).
// FTS-комбинация searchGroups здесь не гоняется (ей нужен живой
// индекс через AppContext): она тонкая арифметика множеств поверх
// проверенного search, корректность держится инвариантом
// "непригодный вариант дает ok=false".
#include <QtTest>
#include <QApplication>
#include <QStandardItemModel>

#include "libraries/SearchVariants.h"
#include "libraries/FtsTextIndex.h"
#include "views/findInBaseScreen/FindScreen.h"
#include "views/findInBaseScreen/VariantPrefixProxy.h"

class TestSearchVariants : public QObject
{
    Q_OBJECT

private slots:

    // Пример из постановки: набор в чужой раскладке
    void layoutSwapComputer(void)
    {
        QCOMPARE(SearchVariants::layoutEnToRu(QStringLiteral("computer")),
                 QStringLiteral("сщьзгеук"));
        QCOMPARE(SearchVariants::layoutRuToEn(QStringLiteral("сщьзгеук")),
                 QStringLiteral("computer"));
    }

    // Регистр не важен: сравнение в поиске case-insensitive,
    // варианты отдаются строчными
    void layoutSwapUppercase(void)
    {
        QCOMPARE(SearchVariants::layoutRuToEn(QStringLiteral("СЩЬЗГЕУК")),
                 QStringLiteral("computer"));
        QCOMPARE(SearchVariants::layoutEnToRu(QStringLiteral("COMPUTER")),
                 QStringLiteral("сщьзгеук"));
    }

    // Канонический транслит в обе стороны
    void translitBothWays(void)
    {
        QCOMPARE(SearchVariants::translitRuToEn(QStringLiteral("привет")),
                 QStringLiteral("privet"));
        QCOMPARE(SearchVariants::translitEnToRu(QStringLiteral("privet")),
                 QStringLiteral("привет"));
    }

    // Жадные диграфы: shch не должен съедаться как sh
    void translitDigraphs(void)
    {
        QCOMPARE(SearchVariants::translitEnToRu(QStringLiteral("shchuka")),
                 QStringLiteral("щука"));
        QCOMPARE(SearchVariants::translitRuToEn(QStringLiteral("щука")),
                 QStringLiteral("shchuka"));
        QCOMPARE(SearchVariants::translitEnToRu(QStringLiteral("yuriy")),
                 QStringLiteral("юрий"));
    }

    // Схлоп: ё->е и выброс ь/ъ
    void foldSearch(void)
    {
        QCOMPARE(SearchVariants::foldSearch(QStringLiteral("мёд")),
                 QStringLiteral("мед"));
        QCOMPARE(SearchVariants::foldSearch(QStringLiteral("конь")),
                 QStringLiteral("кон"));
        QCOMPARE(SearchVariants::foldSearch(QStringLiteral("подъезд")),
                 QStringLiteral("подезд"));
    }

    // Группа: первым оригинал, дальше варианты без дублей
    void expandWordGroup(void)
    {
        const QStringList group=SearchVariants::expandWord(QStringLiteral("computer"));

        QVERIFY(!group.isEmpty());
        QCOMPARE(group.first(), QStringLiteral("computer"));
        QVERIFY(group.contains(QStringLiteral("сщьзгеук")));
    }

    // Короткие слова не расширяются: варианты из 1-2 символов
    // дали бы кашу в подстроке
    void expandWordShort(void)
    {
        QCOMPARE(SearchVariants::expandWord(QStringLiteral("a1")),
                 QStringList(QStringLiteral("a1")));
    }

    // Union в подстроке: чужая раскладка находит оригинал
    void matchWordsLayoutSubstring(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("сщьзгеук")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("здесь лежит computer"),
                                       groups, false, false));
        QVERIFY(FindScreen::matchWords(QStringLiteral("здесь лежит computer"),
                                       groups, false, true));
    }

    // Целые слова: подстрока внутри большего слова не катит
    void matchWordsWholeWord(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("computer")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("computer"),
                                       groups, true, true));
        QVERIFY(!FindScreen::matchWords(QStringLiteral("computers"),
                                        groups, true, true));
    }

    // Режим "все слова": группы объединяются через AND
    void matchWordsAllWords(void)
    {
        const QList<QStringList> allFound=
            SearchVariants::expandWords(QStringList()
                                        << QStringLiteral("computer")
                                        << QStringLiteral("привет"));

        QVERIFY(FindScreen::matchWords(QStringLiteral("computer и привет"),
                                       allFound, false, true));

        const QList<QStringList> oneMissed=
            SearchVariants::expandWords(QStringList()
                                        << QStringLiteral("computer")
                                        << QStringLiteral("пока"));

        QVERIFY(!FindScreen::matchWords(QStringLiteral("computer и привет"),
                                        oneMissed, false, true));
        QVERIFY(FindScreen::matchWords(QStringLiteral("computer и привет"),
                                       oneMissed, false, false));
    }

    // Схлоп в деле: мед находит мёд и наоборот
    void matchWordsYoFold(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("мед")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("ложка мёда"),
                                       groups, false, true));

        const QList<QStringList> reverseGroups=
            SearchVariants::expandWords(QStringList(QStringLiteral("мёд")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("ложка меда"),
                                       reverseGroups, false, true));
    }

    // Мягкий знак не мешает: конь находится по кон и наоборот
    void matchWordsSoftSign(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("конь")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("скакал кон"),
                                       groups, false, true));

        const QList<QStringList> reverseGroups=
            SearchVariants::expandWords(QStringList(QStringLiteral("кон")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("скакал конь"),
                                       reverseGroups, false, true));
    }

    // Транслит в деле: privet находит привет
    void matchWordsTranslit(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("privet")));

        QVERIFY(FindScreen::matchWords(QStringLiteral("сказал привет"),
                                       groups, false, true));
    }

    // Русское к в заимствованиях двояко: клиппер это clipper,
    // канонический klipper мимо. Кейс с боевой базы
    void matchWordsKaAsC(void)
    {
        QCOMPARE(SearchVariants::translitRuToEn(QStringLiteral("клиппер"), true),
                 QStringLiteral("clipper"));

        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("клиппер")));

        QVERIFY(groups.first().contains(QStringLiteral("clipper")));
        QVERIFY(FindScreen::matchWords(QStringLiteral("clipper"),
                                       groups, false, true));
    }

    // Префиксы подсказки: клип дает clip, чужой раскладкой
    void completionPrefixesVariants(void)
    {
        const QStringList pres=
            SearchVariants::completionPrefixes(QStringLiteral("клип"));

        QVERIFY(pres.contains(QStringLiteral("клип")));
        QVERIFY(pres.contains(QStringLiteral("clip")));
    }

    // Короткий кусок без вариантов: буквально как раньше
    void completionPrefixesShort(void)
    {
        QCOMPARE(SearchVariants::completionPrefixes(QStringLiteral("ab")),
                 QStringList(QStringLiteral("ab")));
    }

    // Прокси отбирает вариантное: клип подсказывает clipper
    void proxyVariantMatch(void)
    {
        QStandardItemModel model;
        model.appendRow(new QStandardItem(QStringLiteral("clipper")));
        model.appendRow(new QStandardItem(QStringLiteral("ветка")));
        model.appendRow(new QStandardItem(QStringLiteral("компьютер")));

        VariantPrefixProxy proxy;
        proxy.setSourceModel(&model);
        proxy.setPrefixes(SearchVariants::completionPrefixes(QStringLiteral("клип")));

        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.index(0, 0).data(Qt::DisplayRole).toString(),
                 QStringLiteral("clipper"));
    }

    // Прокси со схлопом: мед подсказывает мёд
    void proxyFoldMatch(void)
    {
        QStandardItemModel model;
        model.appendRow(new QStandardItem(QStringLiteral("мёд")));
        model.appendRow(new QStandardItem(QStringLiteral("компьютер")));

        VariantPrefixProxy proxy;
        proxy.setSourceModel(&model);
        proxy.setPrefixes(SearchVariants::completionPrefixes(QStringLiteral("мед")));

        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.index(0, 0).data(Qt::DisplayRole).toString(),
                 QStringLiteral("мёд"));
    }

    // Вырожденный union для выключенной галки: только буквальное
    void singleGroupsLiteral(void)
    {
        const QList<QStringList> groups=
            SearchVariants::singleGroups(QStringList(QStringLiteral("сщьзгеук")));

        QCOMPARE(groups.size(), 1);
        QCOMPARE(groups.first(), QStringList(QStringLiteral("сщьзгеук")));

        // Без вариантов чужая раскладка не находится
        QVERIFY(!FindScreen::matchWords(QStringLiteral("computer"),
                                        groups, false, true));
        QVERIFY(FindScreen::matchWords(QStringLiteral("сщьзгеук"),
                                       groups, false, true));
    }

    // Известное ограничение: обратный транслит ь не восстанавливает,
    // компутер не равен компьютеру. Зафиксировано чтобы не чинили
    // вслепую: лечится только ь-нечувствительностью сравнения,
    // а не новыми вариантами
    void softSignLimitation(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList(QStringLiteral("computer")));

        QVERIFY(!FindScreen::matchWords(QStringLiteral("компьютер"),
                                        groups, false, true));
    }

    // Схлопанные граммы совпадают: кандидаты FTS не потеряют
    // ни одну из форм (см. gramsOf)
    void gramsFoldInvariant(void)
    {
        QCOMPARE(FtsTextIndex::wordGrams(QStringLiteral("мёд")),
                 FtsTextIndex::wordGrams(QStringLiteral("мед")));
        QCOMPARE(FtsTextIndex::wordGrams(QStringLiteral("конь")),
                 FtsTextIndex::wordGrams(QStringLiteral("кон")));
    }

    // Варианты пригодны для FTS: граммы непустые, иначе поиск
    // молча ушел бы в линейный (см. setupFtsSearch)
    void variantsFtsable(void)
    {
        const QList<QStringList> groups=
            SearchVariants::expandWords(QStringList()
                                        << QStringLiteral("computer")
                                        << QStringLiteral("привет")
                                        << QStringLiteral("мед"));

        foreach(const QStringList &group, groups)
            foreach(const QString &variant, group)
                QVERIFY2(!FtsTextIndex::wordGrams(variant).isEmpty(),
                         qPrintable(QStringLiteral("empty grams: ") + variant));
    }
};

QTEST_MAIN(TestSearchVariants)

#include "test_searchvariants.moc"
