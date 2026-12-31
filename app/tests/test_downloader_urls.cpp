// Валидация URL загрузчика на QTest (fix/408).
// Неподдерживаемые схемы (file://, ftp://, относительные) отсекаются
// до сетевого запроса; редиректы допускаются только http(s) и без
// немедленного повторения того же адреса.
#include <QtTest>
#include <QApplication>
#include <QUrl>

#include "libraries/Downloader.h"

// Подкласс открывает protected-члены для теста (в тестовой сборке
// private=public, но protected=protected)
class TestDownloader : public Downloader
{
public:
    using Downloader::startNextDownload;
    using Downloader::checkedRedirectUrl;
    bool hasErrors(void) const { return downloadHasErrors; }
};

class TestDownloaderUrls : public QObject
{
    Q_OBJECT

private slots:

    void invalidUrlsSkippedBeforeRequest(void);
    void redirectSchemeRestricted(void);
    void redirectLoopSameUrlBlocked(void);
};

void TestDownloaderUrls::invalidUrlsSkippedBeforeRequest(void)
{
    TestDownloader d;
    d.setDownloadMode(Downloader::memory);

    const QStringList refs=QStringList()
        << QStringLiteral("file:///etc/passwd")
        << QStringLiteral("ftp://example.com/x.bin")
        << QStringLiteral("relative/path.png")
        << QStringLiteral("javascript:alert(1)")
        << QStringLiteral("http://")
        << QStringLiteral("http:///nohost");

    d.setReferencesList(refs);

    // startNextDownload сам по себе (без run/exec): все ссылки
    // невалидны, цикл обязан их пропустить и вернуться без сети
    QElapsedTimer timer;
    timer.start();
    d.startNextDownload();
    QVERIFY2(timer.elapsed()<2000, "invalid URLs must not start a request");

    QVERIFY2(!d.isSuccess(), "download with only invalid URLs is not success");
    QVERIFY2(d.hasErrors(), "errors must be flagged");
    QVERIFY2(d.getErrorLog().contains(QStringLiteral("Unsupported or invalid URL")),
             qPrintable(d.getErrorLog()));
}

void TestDownloaderUrls::redirectSchemeRestricted(void)
{
    TestDownloader d;

    QVERIFY2(d.checkedRedirectUrl(QUrl(QStringLiteral("file:///etc/passwd"))).isEmpty(),
             "file:// redirect must be rejected");
    QVERIFY2(d.checkedRedirectUrl(QUrl(QStringLiteral("ftp://example.com/x"))).isEmpty(),
             "ftp:// redirect must be rejected");
    QVERIFY2(d.checkedRedirectUrl(QUrl(QStringLiteral("data:text/plain,x"))).isEmpty(),
             "data: redirect must be rejected");

    const QUrl http=QUrl(QStringLiteral("http://example.com/a.png"));
    QCOMPARE(d.checkedRedirectUrl(http), http);

    const QUrl https=QUrl(QStringLiteral("https://example.com/b.png"));
    QCOMPARE(d.checkedRedirectUrl(https), https);
}

void TestDownloaderUrls::redirectLoopSameUrlBlocked(void)
{
    TestDownloader d;

    const QUrl same=QUrl(QStringLiteral("http://example.com/loop.png"));
    QCOMPARE(d.checkedRedirectUrl(same), same);
    QVERIFY2(d.checkedRedirectUrl(same).isEmpty(),
             "redirect to the same url must be rejected (loop)");
}

QTEST_MAIN(TestDownloaderUrls)

#include "test_downloader_urls.moc"
