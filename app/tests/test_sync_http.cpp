// HTTP-парсер sync/1 на QTest (fix/411, fix/432).
// Без сокетов: чистая функция SyncHttp::parse. Проверяем лимиты
// заголовков и тела, фрагментацию, 100-continue и pipelining consumed.
#include <QtTest>
#include <QByteArray>

#include "libraries/sync/SyncHttp.h"

class TestSyncHttp : public QObject
{
    Q_OBJECT

private slots:

    void limitsConstants(void);
    void simpleGet(void);
    void fragmentedHeaders(void);
    void fragmentedBody(void);
    void expectContinue(void);
    void headersTooLargeIncomplete(void);
    void headersTooLargeComplete(void);
    void bodyTooLarge(void);
    void invalidContentLength(void);
    void invalidJsonBody(void);
    void consumedWithPipelineTail(void);
};

void TestSyncHttp::limitsConstants(void)
{
    // fix/432: тело уменьшено с 256МБ до 64МБ, заголовки 64КБ
    QCOMPARE(SyncHttp::maxHeaderBytes, 64*1024);
    QCOMPARE(SyncHttp::maxBodyBytes, 64*1024*1024);
}

void TestSyncHttp::simpleGet(void)
{
    const QByteArray raw="GET /ping HTTP/1.1\r\nHost: x\r\n\r\n";
    const SyncHttp::ParseResult r=SyncHttp::parse(raw);

    QCOMPARE(r.status, SyncHttp::Status::Ready);
    QCOMPARE(r.methodPath, QStringLiteral("GET /ping"));
    QVERIFY(r.body.isEmpty());
    QCOMPARE(r.consumed, raw.size());
}

void TestSyncHttp::fragmentedHeaders(void)
{
    // Неполные заголовки — NeedMore, НЕ Ready с пустым телом (TCP режет)
    const QByteArray raw="POST /hello HTTP/1.1\r\nHo";
    const SyncHttp::ParseResult r=SyncHttp::parse(raw);
    QCOMPARE(r.status, SyncHttp::Status::NeedMore);
    QVERIFY(!r.sendContinue);
}

void TestSyncHttp::fragmentedBody(void)
{
    const QByteArray body="{\"a\":1}";
    const QByteArray head="POST /hello HTTP/1.1\r\nContent-Length: "
        +QByteArray::number(body.size())+"\r\n\r\n";

    // Тело пришло только частично — ждем
    const SyncHttp::ParseResult partial=SyncHttp::parse(head+body.left(3));
    QCOMPARE(partial.status, SyncHttp::Status::NeedMore);

    // Тело целиком — разбирается
    const SyncHttp::ParseResult full=SyncHttp::parse(head+body);
    QCOMPARE(full.status, SyncHttp::Status::Ready);
    QCOMPARE(full.methodPath, QStringLiteral("POST /hello"));
    QCOMPARE(full.body.value(QStringLiteral("a")).toInt(), 1);
    QCOMPARE(full.consumed, head.size()+body.size());
}

void TestSyncHttp::expectContinue(void)
{
    const QByteArray head=
        "POST /push-note HTTP/1.1\r\nContent-Length: 10\r\n"
        "Expect: 100-continue\r\n\r\n";
    const SyncHttp::ParseResult r=SyncHttp::parse(head);
    QCOMPARE(r.status, SyncHttp::Status::NeedMore);
    QVERIFY2(r.sendContinue, "empty body with Expect must get 100 Continue");
}

void TestSyncHttp::headersTooLargeIncomplete(void)
{
    QByteArray raw="POST /x HTTP/1.1\r\nX: ";
    raw.append(QByteArray(SyncHttp::maxHeaderBytes+10, 'a'));

    const SyncHttp::ParseResult r=SyncHttp::parse(raw);
    QCOMPARE(r.status, SyncHttp::Status::Broken);
}

void TestSyncHttp::headersTooLargeComplete(void)
{
    // Заголовок завершен, но больше лимита (fix/411): тоже отказ
    QByteArray raw="POST /x HTTP/1.1\r\nX: ";
    raw.append(QByteArray(SyncHttp::maxHeaderBytes, 'a'));
    raw.append("\r\n\r\n");

    const SyncHttp::ParseResult r=SyncHttp::parse(raw);
    QCOMPARE(r.status, SyncHttp::Status::Broken);
}

void TestSyncHttp::bodyTooLarge(void)
{
    // Content-Length больше maxBodyBytes — Broken до чтения тела (fix/432)
    const QByteArray raw="POST /push-note HTTP/1.1\r\nContent-Length: "
        +QByteArray::number(SyncHttp::maxBodyBytes+1)+"\r\n\r\n";
    const SyncHttp::ParseResult r=SyncHttp::parse(raw);
    QCOMPARE(r.status, SyncHttp::Status::Broken);
}

void TestSyncHttp::invalidContentLength(void)
{
    const QByteArray negative=
        "POST /x HTTP/1.1\r\nContent-Length: -5\r\n\r\n";
    QCOMPARE(SyncHttp::parse(negative).status, SyncHttp::Status::Broken);

    const QByteArray garbage=
        "POST /x HTTP/1.1\r\nContent-Length: 12abc\r\n\r\n";
    QCOMPARE(SyncHttp::parse(garbage).status, SyncHttp::Status::Broken);
}

void TestSyncHttp::invalidJsonBody(void)
{
    const QByteArray body="{broken";
    const QByteArray raw="POST /x HTTP/1.1\r\nContent-Length: "
        +QByteArray::number(body.size())+"\r\n\r\n"+body;
    QCOMPARE(SyncHttp::parse(raw).status, SyncHttp::Status::Broken);

    // JSON-массив тоже не наш объект
    const QByteArray arrBody="[1,2,3]";
    const QByteArray arrRaw="POST /x HTTP/1.1\r\nContent-Length: "
        +QByteArray::number(arrBody.size())+"\r\n\r\n"+arrBody;
    QCOMPARE(SyncHttp::parse(arrRaw).status, SyncHttp::Status::Broken);
}

void TestSyncHttp::consumedWithPipelineTail(void)
{
    const QByteArray body="{\"ok\":true}";
    const QByteArray head="POST /x HTTP/1.1\r\nContent-Length: "
        +QByteArray::number(body.size())+"\r\n\r\n";
    const QByteArray tail="GET /ping HTTP/1.1\r\n\r\n";

    const SyncHttp::ParseResult r=SyncHttp::parse(head+body+tail);
    QCOMPARE(r.status, SyncHttp::Status::Ready);
    QCOMPARE(r.consumed, head.size()+body.size());
    QVERIFY(r.body.value(QStringLiteral("ok")).toBool());
}

QTEST_GUILESS_MAIN(TestSyncHttp)

#include "test_sync_http.moc"
