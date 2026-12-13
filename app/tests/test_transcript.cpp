// Формат расшифровок (feat/281): порог, имена файлов,
// inline-блок, заглушка с TOC, текст вложения, автотайтл.
// Чистая логика без редактора и процессов: QTest без GUI.
#include <QtTest>

#include "libraries/VoiceTranscript.h"
#include "libraries/VoiceTranscriptRunner.h"


static QList<VoiceTranscriptSegment> twoSegments(void)
{
    VoiceTranscriptSegment a, b;
    a.startMs=0; a.endMs=60000;
    a.text=QStringLiteral("Посмотрите на опушке ля-ля-ля, показались чьи-то ушки.");
    b.startMs=60000; b.endMs=85680;
    b.text=QStringLiteral("Скок-да-скок, это заинька-дружок.");
    return QList<VoiceTranscriptSegment>() << a << b;
}


class TestTranscript : public QObject
{
    Q_OBJECT

private slots:

    // Короткое — молча блоком, длинное — через вопрос.
    // Граница 3 мин: 179999 молчит, 180000 спрашивает
    void decideByDuration(void)
    {
        QCOMPARE(VoiceTranscript::decidePlace(1000, 100),
                 VoiceTranscript::PlaceInline);
        QCOMPARE(VoiceTranscript::decidePlace(179999, 100),
                 VoiceTranscript::PlaceInline);
        QCOMPARE(VoiceTranscript::decidePlace(180000, 100),
                 VoiceTranscript::PlaceAsk);
        QCOMPARE(VoiceTranscript::decidePlace(3600000, 100),
                 VoiceTranscript::PlaceAsk);
    }

    // Без длительности решает длина: простыня всегда через вопрос
    void decideByLength(void)
    {
        QCOMPARE(VoiceTranscript::decidePlace(-1, 100),
                 VoiceTranscript::PlaceInline);
        QCOMPARE(VoiceTranscript::decidePlace(-1, 4001),
                 VoiceTranscript::PlaceAsk);
        QCOMPARE(VoiceTranscript::decidePlace(1000, 5000),
                 VoiceTranscript::PlaceAsk);
    }

    // song.mp3 -> song.transcript.txt, без точки — суффикс
    void transcriptFileName(void)
    {
        QCOMPARE(VoiceTranscript::transcriptFileName(QStringLiteral("song.mp3")),
                 QStringLiteral("song.transcript.txt"));
        QCOMPARE(VoiceTranscript::transcriptFileName(QStringLiteral("a.b.opus")),
                 QStringLiteral("a.b.transcript.txt"));
        QVERIFY(VoiceTranscript::isTranscriptFileName(QStringLiteral("song.transcript.txt")));
        QVERIFY(!VoiceTranscript::isTranscriptFileName(QStringLiteral("song.mp3")));
        QVERIFY(!VoiceTranscript::isTranscriptFileName(QStringLiteral("transcript.txt")));
    }

    // Диапазоны в формате m:ss–m:ss
    void formatRange(void)
    {
        QCOMPARE(VoiceTranscript::formatRange(0, 60000), QStringLiteral("0:00–1:00"));
        QCOMPARE(VoiceTranscript::formatRange(60000, 85680), QStringLiteral("1:00–1:25"));
        QCOMPARE(VoiceTranscript::formatRange(3600000, 3723000), QStringLiteral("60:00–62:03"));
    }

    // Inline-блок: маркер тем же префиксом "[аудио: файл",
    // что в пробе (антидубль), сегменты с диапазонами
    void inlineHtml(void)
    {
        const QString html=VoiceTranscript::inlineHtml(QStringLiteral("song.mp3"),
                                                       twoSegments());
        QVERIFY(html.contains(QStringLiteral("[аудио: song.mp3")));
        QVERIFY(html.contains(QStringLiteral("0:00–1:00")));
        QVERIFY(html.contains(QStringLiteral("1:00–1:25")));
        QVERIFY(html.contains(QStringLiteral("заинька-дружок")));
        // Экранирование: угловые скобки текста не рвут HTML
        QList<VoiceTranscriptSegment> evil;
        VoiceTranscriptSegment e;
        e.startMs=0; e.endMs=1000; e.text=QStringLiteral("<b>не тег</b>");
        evil << e;
        QVERIFY(!VoiceTranscript::inlineHtml(QStringLiteral("x.mp3"), evil)
                .contains(QStringLiteral("<b>не тег</b>")));
        // Метки выкл (feat/303): чистый текст без диапазонов
        const QString plain=VoiceTranscript::inlineHtml(QStringLiteral("song.mp3"),
                                                       twoSegments(), false);
        QVERIFY(!plain.contains(QStringLiteral("0:00–1:00")));
        QVERIFY(plain.contains(QStringLiteral("заинька-дружок")));
    }

    // Заглушка: маркер + превью + TOC якорями на диапазоны.
    // Пустые сегменты якорей не дают
    void stubHtml(void)
    {
        const QString html=VoiceTranscript::stubHtml(QStringLiteral("voicenote://song.mp3"),
                                                    QStringLiteral("song.mp3"),
                                                    QStringLiteral("song.transcript.txt"),
                                                    twoSegments());
        QVERIFY(html.contains(QStringLiteral("[аудио: song.mp3")));
        QVERIFY(html.contains(QStringLiteral("song.transcript.txt")));
        QVERIFY(html.contains(QStringLiteral("voicenote://song.mp3#t=0,60000")));
        QVERIFY(html.contains(QStringLiteral("voicenote://song.mp3#t=60000,85680")));
        QVERIFY(html.contains(QStringLiteral("0:00–1:00")));

        QList<VoiceTranscriptSegment> withEmpty=twoSegments();
        VoiceTranscriptSegment e;
        e.startMs=90000; e.endMs=95000; e.text=QString();
        withEmpty << e;
        QVERIFY(!VoiceTranscript::stubHtml(QStringLiteral("voicenote://s.mp3"),
                                           QStringLiteral("s.mp3"),
                                           QStringLiteral("s.transcript.txt"),
                                           withEmpty).contains(QStringLiteral("#t=90000,95000")));
        // Метки выкл (feat/303): превью есть, TOC-списка нет
        const QString plain=VoiceTranscript::stubHtml(QStringLiteral("voicenote://song.mp3"),
                                                     QStringLiteral("song.mp3"),
                                                     QStringLiteral("song.transcript.txt"),
                                                     twoSegments(), false);
        QVERIFY(plain.contains(QStringLiteral("song.transcript.txt")));
        QVERIFY(!plain.contains(QStringLiteral("#t=")));
        QVERIFY(!plain.contains(QStringLiteral("0:00–1:00")));
    }

    // TOC держит схему исходника (feat/314): вложение и внешний
    // файл не пересобираются в voicenote://, иначе клик играл
    // opus из каталога записи вместо вложения по ссылке
    void stubHtmlKeepsScheme(void)
    {
        const QString attachHtml=VoiceTranscript::stubHtml(
            QStringLiteral("attach://clip.mp4"),
            QStringLiteral("clip.mp4"),
            QStringLiteral("clip.transcript.txt"),
            twoSegments());
        QVERIFY(attachHtml.contains(QStringLiteral("attach://clip.mp4#t=0,60000")));
        QVERIFY(!attachHtml.contains(QStringLiteral("voicenote://")));

        const QString fileHtml=VoiceTranscript::stubHtml(
            QStringLiteral("file:///storage/video/clip.mp4"),
            QStringLiteral("clip.mp4"),
            QStringLiteral("clip.transcript.txt"),
            twoSegments());
        QVERIFY(fileHtml.contains(
            QStringLiteral("file:///storage/video/clip.mp4#t=0,60000")));
        QVERIFY(!fileHtml.contains(QStringLiteral("voicenote://")));

        // Диапазон на входе режется: двойного фрагмента нет
        const QString rangedHtml=VoiceTranscript::stubHtml(
            QStringLiteral("attach://clip.mp4#t=0,1000"),
            QStringLiteral("clip.mp4"),
            QStringLiteral("clip.transcript.txt"),
            twoSegments());
        QVERIFY(rangedHtml.contains(QStringLiteral("attach://clip.mp4#t=0,60000")));
        QVERIFY(!rangedHtml.contains(QStringLiteral("#t=0,1000#t=")));
    }

    // Вложение: шапка с движком и файл, сегменты с [m:ss–m:ss]
    void attachmentText(void)
    {
        const QString text=VoiceTranscript::attachmentText(QStringLiteral("song.mp3"),
                                                           QStringLiteral("gigaam-v4"),
                                                           twoSegments());
        QVERIFY(text.startsWith(QStringLiteral("# transcript of song.mp3, engine gigaam-v4")));
        QVERIFY(text.contains(QStringLiteral("[0:00–1:00]")));
        QVERIFY(text.contains(QStringLiteral("заинька-дружок")));
        // Метки выкл (feat/303): шапка есть, диапазонов нет
        const QString plain=VoiceTranscript::attachmentText(QStringLiteral("song.mp3"),
                                                           QStringLiteral("tinyasr"),
                                                           twoSegments(), false);
        QVERIFY(plain.startsWith(QStringLiteral("# transcript of song.mp3, engine tinyasr")));
        QVERIFY(!plain.contains(QStringLiteral("[0:00–1:00]")));
        QVERIFY(plain.contains(QStringLiteral("заинька-дружок")));
    }

    // Автотайтл: первые слова, пунктуация по краям чистится
    void suggestTitle(void)
    {
        QCOMPARE(VoiceTranscript::suggestTitle(twoSegments()),
                 QStringLiteral("Посмотрите на опушке ля-ля-ля показались чьи-то"));
        QVERIFY(VoiceTranscript::suggestTitle(QList<VoiceTranscriptSegment>()).isEmpty());
    }

    // Склейка пропускает пустые сегменты без двойных пробелов
    void fullText(void)
    {
        QList<VoiceTranscriptSegment> segs=twoSegments();
        VoiceTranscriptSegment e;
        e.text=QStringLiteral("   ");
        segs << e;
        QVERIFY(!VoiceTranscript::fullText(segs).contains(QStringLiteral("  ")));
        QVERIFY(VoiceTranscript::fullText(segs).startsWith(QStringLiteral("Посмотрите")));
    }

    // Строка stdout sherpa (feat/316): объект с text — текст
    // с триммингом, мусор/пустота — не сегмент, объекта без text —
    // пустой текст (тихий кусок пропускает вызывающий)
    void sherpaLine(void)
    {
        QString text;
        QVERIFY(VoiceTranscriptRunner::parseSherpaLine(
            QStringLiteral("{\"text\":\"  Привет  \"}"), text));
        QCOMPARE(text, QStringLiteral("Привет"));
        QVERIFY(VoiceTranscriptRunner::parseSherpaLine(
            QStringLiteral("{\"text\":\"\"}"), text));
        QVERIFY(text.isEmpty());
        QVERIFY(VoiceTranscriptRunner::parseSherpaLine(
            QStringLiteral("{\"lang\":\"\"}"), text));
        QVERIFY(text.isEmpty());
        QVERIFY(!VoiceTranscriptRunner::parseSherpaLine(
            QStringLiteral("not json"), text));
        QVERIFY(!VoiceTranscriptRunner::parseSherpaLine(
            QStringLiteral("[1,2]"), text));
        QVERIFY(!VoiceTranscriptRunner::parseSherpaLine(
            QString(), text));
    }

    // Оценка готовых кусков по времени (feat/317): доля в кусках,
    // потолок total-1 (100% только по finished), мусор — 0
    void sherpaEta(void)
    {
        QCOMPARE(VoiceTranscriptRunner::estimateDone(0.0, 10.0, 37), 0);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(5.0, 10.0, 40), 20);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(10.0, 10.0, 40), 39);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(99.0, 10.0, 40), 39);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(5.0, 10.0, 1), 0);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(5.0, 0.0, 40), 0);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(-1.0, 10.0, 40), 0);
        QCOMPARE(VoiceTranscriptRunner::estimateDone(5.0, 10.0, 0), 0);
    }

    // Разбор ответа transcribe-server (feat/300): штатный JSON
    void serverReplyOk(void)
    {
        const QByteArray body("{\"engine\":\"gigaam-v4\",\"segments\":["
                             "{\"startMs\":0,\"endMs\":60000,\"text\":\"aaa\"},"
                             "{\"startMs\":60000,\"endMs\":85680,\"text\":\"ббб\"}],"
                             "\"elapsedMs\":1906}");
        const VoiceTranscript::ServerReply r=
            VoiceTranscript::parseServerReply(body);
        QVERIFY(!r.broken);
        QVERIFY(r.serverError.isEmpty());
        QCOMPARE(r.segments.size(), 2);
        QCOMPARE(r.segments.at(0).startMs, (qint64)0);
        QCOMPARE(r.segments.at(0).endMs, (qint64)60000);
        QCOMPARE(r.segments.at(0).text, QStringLiteral("aaa"));
        QCOMPARE(r.segments.at(1).text, QStringLiteral("ббб"));
    }

    // Штатный отказ сервера: {"error":"..."} — не broken, текст наружу
    void serverReplyError(void)
    {
        const VoiceTranscript::ServerReply r=
            VoiceTranscript::parseServerReply("{\"error\":\"engine busy, try later\"}");
        QVERIFY(!r.broken);
        QCOMPARE(r.serverError, QStringLiteral("engine busy, try later"));
        QVERIFY(r.segments.isEmpty());
    }

    // Мусор: не JSON, пусто, не объект, сегменты не массив,
    // кривой сегмент — все broken
    void serverReplyBroken(void)
    {
        QVERIFY(VoiceTranscript::parseServerReply("not json").broken);
        QVERIFY(VoiceTranscript::parseServerReply("").broken);
        QVERIFY(VoiceTranscript::parseServerReply("[1,2]").broken);
        QVERIFY(VoiceTranscript::parseServerReply("{\"engine\":\"x\"}").broken);
        QVERIFY(VoiceTranscript::parseServerReply(
            "{\"segments\":[{\"startMs\":0}]}").broken);
        QVERIFY(VoiceTranscript::parseServerReply(
            "{\"segments\":[42]}").broken);
        // Пустые сегменты — валидно (тишина), не broken
        const VoiceTranscript::ServerReply e=
            VoiceTranscript::parseServerReply("{\"segments\":[]}");
        QVERIFY(!e.broken);
        QVERIFY(e.segments.isEmpty());
    }
};

QTEST_MAIN(TestTranscript)

#include "test_transcript.moc"
