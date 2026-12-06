// Диапазоны аудио #t=start,end (см. feat/274).
// Чистая логика VoiceNoteHelper без AppContext и виджетов:
// парсинг фрагмента, сборка ссылок, тексты, резолв путей.
// linkText/linkTextRange/parseDuration/formatDuration лежат рядом
// и тоже покрыты: на них держится текст бабла и его длительность.
#include <QtTest>
#include <QApplication>

#include "libraries/VoiceNoteHelper.h"


class TestVoiceRange : public QObject
{
    Q_OBJECT

private slots:

    // Базовый формат без диапазона — как раньше
    void plainHrefUnchanged(void)
    {
        const QString href=QStringLiteral("voicenote://voice-20261202-000738.opus");

        QVERIFY(VoiceNoteHelper::isVoiceHref(href));
        QCOMPARE(VoiceNoteHelper::fileNameFromHref(href),
                 QStringLiteral("voice-20261202-000738.opus"));
        QCOMPARE(VoiceNoteHelper::stripRange(href), href);
        QVERIFY(!VoiceNoteHelper::rangeFromHref(href).has);
    }

    // Диапазон парсится, имя файла — без фрагмента
    void rangeParses(void)
    {
        const QString href=QStringLiteral("voicenote://lecture.opus#t=120000,300000");
        const VoiceNoteHelper::Range range=VoiceNoteHelper::rangeFromHref(href);

        QVERIFY(range.has);
        QCOMPARE(range.startMs, 120000LL);
        QCOMPARE(range.endMs, 300000LL);
        QCOMPARE(VoiceNoteHelper::stripRange(href),
                 QStringLiteral("voicenote://lecture.opus"));
        QCOMPARE(VoiceNoteHelper::fileNameFromHref(href),
                 QStringLiteral("lecture.opus"));
    }

    // Битые диапазоны — не диапазон (играет весь файл, как раньше)
    void brokenRangeIsIgnored(void)
    {
        // нет запятой
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=120000")).has);
        // конец раньше начала
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=300000,120000")).has);
        // конец равен началу
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=5000,5000")).has);
        // отрицательное начало
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=-5,5000")).has);
        // мусор вместо чисел
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=ab,cd")).has);
        // пустой фрагмент
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=")).has);
    }

    // Сборка ссылки из базы и диапазона
    void makeRangeHref(void)
    {
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus"), 120000, 300000),
                 QStringLiteral("voicenote://lecture.opus#t=120000,300000"));
        // повторная сборка не дублирует фрагмент
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus#t=0,1000"), 120000, 300000),
                 QStringLiteral("voicenote://lecture.opus#t=120000,300000"));
        // невалидный диапазон — голая база
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus"), 300000, 120000),
                 QStringLiteral("voicenote://lecture.opus"));
    }

    // Текст ссылки отрезка
    void linkTextRange(void)
    {
        QCOMPARE(VoiceNoteHelper::linkTextRange(120000, 300000),
                 QStringLiteral("[voice 2:00-5:00]"));
        QCOMPARE(VoiceNoteHelper::linkTextRange(0, 7000),
                 QStringLiteral("[voice 0:00-0:07]"));
        QCOMPARE(VoiceNoteHelper::linkText(7000),
                 QStringLiteral("[voice 0:07]"));
    }

    // file://-аудио с диапазоном — инлайн-бабл (ручной перенос),
    // без диапазона — как раньше (внешний плеер, не бабл)
    void fileAudioRangeIsBubble(void)
    {
        const QString ranged=QStringLiteral("file:///storage/music/lecture.mp3#t=60000,120000");
        const QString plain=QStringLiteral("file:///storage/music/lecture.mp3");
        const QString text=QStringLiteral("file:///storage/music/notes.txt#t=1000,2000");

        QVERIFY(!VoiceNoteHelper::isVoiceHref(ranged));
        QVERIFY(VoiceNoteHelper::isAudioFileHref(ranged));
        QVERIFY(VoiceNoteHelper::isBubbleHref(ranged));
        QVERIFY(!VoiceNoteHelper::isBubbleHref(plain));
        QVERIFY(!VoiceNoteHelper::isAudioFileHref(text));
        QVERIFY(!VoiceNoteHelper::isBubbleHref(text));

        // Локальный путь — без фрагмента, обычный путь с пробелами ест
        QCOMPARE(VoiceNoteHelper::localPathFromHref(
                     QStringLiteral("file:///storage/my%20music/a.mp3#t=1000,2000")),
                 QStringLiteral("/storage/my music/a.mp3"));
        QCOMPARE(VoiceNoteHelper::stripRange(plain), plain);
    }

    // Резолв путей: voicenote — каталогом записи, file — локальным путем
    void resolveFilePath(void)
    {
        QCOMPARE(VoiceNoteHelper::resolveFilePath(
                     QStringLiteral("/base/rec"),
                     QStringLiteral("voicenote://lecture.opus#t=1000,2000")),
                 QStringLiteral("/base/rec/lecture.opus"));
        QCOMPARE(VoiceNoteHelper::resolveFilePath(
                     QStringLiteral("/base/rec"),
                     QStringLiteral("file:///storage/music/a.mp3#t=1000,2000")),
                 QStringLiteral("/storage/music/a.mp3"));
        // чужой схеме тут нечего делать
        QVERIFY(VoiceNoteHelper::resolveFilePath(
                    QStringLiteral("/base/rec"),
                    QStringLiteral("https://example.com/a.mp3#t=1,2")).isEmpty());
    }
};


QTEST_MAIN(TestVoiceRange)
#include "test_voicerange.moc"
