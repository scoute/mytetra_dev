// Парсер построчного stdout tinyasr-cli (feat/302): кусок file_next
// -> сегмент со временем. Чистая логика без процессов: QTest без GUI.
#include <QtTest>

#include "libraries/TinyTranscriptRunner.h"


class TestTinyasr : public QObject
{
    Q_OBJECT

private slots:

    // Штатный кусок: границы min/max, текст склейкой
    void pieceOk(void)
    {
        VoiceTranscriptSegment seg;
        const QByteArray line("[{\"text\":\"В\",\"start\":33.32,\"end\":33.36},"
                             "{\"text\":\"эфире\",\"start\":33.72,\"end\":33.88},"
                             "{\"text\":\"Пингвинус\",\"start\":33.88,\"end\":34.56}]");
        QVERIFY(TinyTranscriptRunner::parsePieceLine(line, seg));
        QCOMPARE(seg.startMs, (qint64)33320);
        QCOMPARE(seg.endMs, (qint64)34560);
        QCOMPARE(seg.text, QStringLiteral("В эфире Пингвинус"));
    }

    // Пустые слова пропускаются, но кусок жив пока есть текст
    void pieceEmptyWords(void)
    {
        VoiceTranscriptSegment seg;
        QVERIFY(TinyTranscriptRunner::parsePieceLine(
            "[{\"text\":\"\",\"start\":1.0,\"end\":1.2},"
            "{\"text\":\"а\",\"start\":1.5,\"end\":1.6}]", seg));
        QCOMPARE(seg.text, QStringLiteral("а"));
        QCOMPARE(seg.startMs, (qint64)1500);
    }

    // Мусор: не JSON, не массив, пустой массив, кривой элемент,
    // нет полей, один пустой текст — всё не сегмент
    void pieceBroken(void)
    {
        VoiceTranscriptSegment seg;
        QVERIFY(!TinyTranscriptRunner::parsePieceLine("not json", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine("{\"text\":\"x\"}", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine("[]", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine("[42]", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine(
            "[{\"text\":\"x\",\"start\":1.0}]", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine(
            "[{\"text\":\"\",\"start\":1.0,\"end\":1.2}]", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine("", seg));
        QVERIFY(!TinyTranscriptRunner::parsePieceLine("   \n  ", seg));
    }
};

QTEST_MAIN(TestTinyasr)
#include "test_tinyasr.moc"
