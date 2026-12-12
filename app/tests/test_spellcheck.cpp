// Проверка орфографии RU+EN (см. 265).
// Движок на мини-словарях из репо (app/tests/data/spell):
// боевые 4 МБ в юнит-тесте не нужны, логика та же.
// Пути переопределены конструктором: AppContext не трогается.
#include <QtTest>
#include <QApplication>
#include <QTemporaryDir>

#include "libraries/SpellChecker.h"
#include "libraries/VoiceNoteHelper.h"

class TestSpellCheck : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    // Мини-словари грузятся, движок готов
    void loadsDictionaries(void);

    // Верно если есть хотя бы в одном словаре
    void dualDictOr(void);

    // Свой список: добавил, запомнил, пережил пересоздание
    void customWords(void);

    // Подсказки из обоих словарей, без дублей, с лимитом
    void suggestMerged(void);

    // Активные языки решают: французский видит bonjour,
    // английский при выключенном не видит hello
    void activeLanguagesGate(void);

    // Пустой набор языков: проверка молча выключена
    void noLanguagesFailOpen(void);

    // Аудио не слово: баблы и аудио-ссылки словарю не отдаются,
    // обычный текст и обычные ссылки — как раньше
    void audioSkipped(void);

    // Без словарей проверка молча выключена: все верно, подсказок нет
    void missingDictsFailOpen(void);

private:

    QTemporaryDir m_tmp;
    QString m_dictDir;
    QString m_customPath;
};

void TestSpellCheck::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_dictDir=QStringLiteral(TEST_DATA_DIR "/spell");
    m_customPath=m_tmp.filePath(QStringLiteral("custom.txt"));
}

void TestSpellCheck::cleanupTestCase(void)
{
}

void TestSpellCheck::loadsDictionaries(void)
{
    SpellChecker checker(nullptr, m_dictDir, m_customPath);

    QVERIFY(checker.isAvailable());
}

void TestSpellCheck::dualDictOr(void)
{
    SpellChecker checker(nullptr, m_dictDir, m_customPath);

    QVERIFY(checker.isCorrect(QStringLiteral("привет")));
    QVERIFY(checker.isCorrect(QStringLiteral("hello")));
    QVERIFY(!checker.isCorrect(QStringLiteral("абракадабра")));
    QVERIFY(checker.isCorrect(QString()));
}

void TestSpellCheck::customWords(void)
{
    {
        SpellChecker checker(nullptr, m_dictDir, m_customPath);

        QVERIFY(!checker.isCorrect(QStringLiteral("абракадабра")));

        checker.addCustomWord(QStringLiteral("Абракадабра"));

        QVERIFY(checker.isCorrect(QStringLiteral("абракадабра")));
        QVERIFY(checker.customWords().contains(QStringLiteral("абракадабра")));
    }

    // Новое создание читает тот же файл
    {
        SpellChecker checker(nullptr, m_dictDir, m_customPath);

        QVERIFY(checker.isCorrect(QStringLiteral("абракадабра")));
    }

    QFile::remove(m_customPath);
}

void TestSpellCheck::suggestMerged(void)
{
    SpellChecker checker(nullptr, m_dictDir, m_customPath);

    const QStringList fixes=checker.suggest(QStringLiteral("helo"));

    QVERIFY(fixes.contains(QStringLiteral("hello")));

    // Лимит держится
    QCOMPARE(checker.suggest(QStringLiteral("helo"), 1).size(), 1);

    // Пустое слово и нулевой лимит без падений
    QVERIFY(checker.suggest(QString()).isEmpty());
    QVERIFY(checker.suggest(QStringLiteral("helo"), 0).isEmpty());
}

void TestSpellCheck::missingDictsFailOpen(void)
{
    SpellChecker checker(nullptr,
                         m_tmp.filePath(QStringLiteral("nope")),
                         m_tmp.filePath(QStringLiteral("custom2.txt")));

    QVERIFY(!checker.isAvailable());
    QVERIFY(checker.isCorrect(QStringLiteral("абракадабра")));
    QVERIFY(checker.suggest(QStringLiteral("helo")).isEmpty());
}

void TestSpellCheck::activeLanguagesGate(void)
{
    SpellChecker checker(nullptr, m_dictDir, m_customPath);
    checker.setActiveLanguages(QStringList() << QStringLiteral("fr"));

    QVERIFY(checker.isCorrect(QStringLiteral("bonjour")));
    QVERIFY(!checker.isCorrect(QStringLiteral("hello")));
    QVERIFY(!checker.isCorrect(QStringLiteral("привет")));
    QVERIFY(!checker.isCorrect(QStringLiteral("ciao")));
    QVERIFY(!checker.isCorrect(QString::fromUtf8("բարև")));

    // Армянский словарь отдельный: видит свое, не видит чужое.
    // Чекер новый: языки только догружаются, назад не выгружаются
    SpellChecker hyChecker(nullptr, m_dictDir, m_customPath);
    hyChecker.setActiveLanguages(QStringList() << QStringLiteral("hy"));

    QVERIFY(hyChecker.isCorrect(QString::fromUtf8("բարև")));
    QVERIFY(!hyChecker.isCorrect(QStringLiteral("bonjour")));
    QVERIFY(!hyChecker.isCorrect(QStringLiteral("hello")));
}

void TestSpellCheck::noLanguagesFailOpen(void)
{
    SpellChecker checker(nullptr, m_dictDir, m_customPath);
    checker.setActiveLanguages(QStringList());

    QVERIFY(!checker.isAvailable());
    QVERIFY(checker.isCorrect(QStringLiteral("bonjour")));
    QVERIFY(checker.suggest(QStringLiteral("bonjour")).isEmpty());
}

void TestSpellCheck::audioSkipped(void)
{
    // Бабл целиком: имя файла и время — не слово для словаря
    QVERIFY(VoiceNoteHelper::isSpellSkippedFormat(
        VoiceNoteHelper::bubbleCharFormat(QStringLiteral("voicenote://x.opus"),
                                          10000,
                                          QStringLiteral("x.opus"))));

    // Голосовая ссылка и внешняя аудио-ссылка: тоже не слово
    QTextCharFormat voiceLink;
    voiceLink.setAnchor(true);
    voiceLink.setAnchorHref(QStringLiteral("voicenote://x.opus#t=1,2"));
    QVERIFY(VoiceNoteHelper::isSpellSkippedFormat(voiceLink));

    QTextCharFormat audioLink;
    audioLink.setAnchor(true);
    audioLink.setAnchorHref(QStringLiteral("file:///tmp/subsea.mp3"));
    QVERIFY(VoiceNoteHelper::isSpellSkippedFormat(audioLink));

    // Обычный текст и обычная ссылка проверяются как раньше
    QVERIFY(!VoiceNoteHelper::isSpellSkippedFormat(QTextCharFormat()));

    QTextCharFormat webLink;
    webLink.setAnchor(true);
    webLink.setAnchorHref(QStringLiteral("https://example.com"));
    QVERIFY(!VoiceNoteHelper::isSpellSkippedFormat(webLink));
}

QTEST_MAIN(TestSpellCheck)

#include "test_spellcheck.moc"
