// SSRF-гард клипера на QTest (fix/409).
// fetchUrl обязан отказать непубличным http(s)-хостам (loopback,
// RFC1918, link-local, CGNAT, IPv6 loopback, localhost) и не-http
// схемам ДО любого сетевого запроса; file:// по явному пути работает.
#include <QtTest>
#include <QFile>
#include <QTemporaryDir>

#include "libraries/Clipper.h"

class TestClipperSsrf : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);

    void refusesNonPublicHosts(void);
    void refusesNonHttpSchemes(void);
    void fileUrlStillWorks(void);

private:

    QTemporaryDir m_tmp;
};

void TestClipperSsrf::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");
}

void TestClipperSsrf::refusesNonPublicHosts(void)
{
    Clipper clipper;

    const QStringList refused=QStringList()
        << QStringLiteral("http://127.0.0.1:9/x.png")
        << QStringLiteral("http://127.1.2.3/x.png")
        << QStringLiteral("http://localhost/x.png")
        << QStringLiteral("http://10.0.0.1/x.png")
        << QStringLiteral("http://172.16.0.1/x.png")
        << QStringLiteral("http://172.31.255.255/x.png")
        << QStringLiteral("http://192.168.1.1/x.png")
        << QStringLiteral("http://169.254.169.254/latest/meta-data/")
        << QStringLiteral("http://100.64.0.1/x.png")
        << QStringLiteral("http://[::1]:8080/x.png")
        << QStringLiteral("http://[fe80::1]/x.png")
        << QStringLiteral("http:///x.png")
        << QStringLiteral("http://");

    for(const QString &url : refused)
    {
        bool ok=true;
        const QByteArray data=clipper.fetchUrl(url, &ok);
        QVERIFY2(!ok && data.isEmpty(),
                 qPrintable(QStringLiteral("must refuse: ")+url));
    }
}

void TestClipperSsrf::refusesNonHttpSchemes(void)
{
    Clipper clipper;

    const QStringList refused=QStringList()
        << QStringLiteral("ftp://example.com/x.png")
        << QStringLiteral("gopher://example.com/x")
        << QStringLiteral("data:image/png;base64,AAAA")
        << QStringLiteral("javascript:alert(1)")
        << QStringLiteral("relative/path.png");

    for(const QString &url : refused)
    {
        bool ok=true;
        const QByteArray data=clipper.fetchUrl(url, &ok);
        QVERIFY2(!ok && data.isEmpty(),
                 qPrintable(QStringLiteral("must refuse: ")+url));
    }
}

void TestClipperSsrf::fileUrlStillWorks(void)
{
    // Локальный file:// остаётся штатной вставкой своей картинки
    const QString path=m_tmp.filePath(QStringLiteral("local-image.png"));
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray("\x89PNG\r\n\x1a\n", 8));
    f.close();

    Clipper clipper;
    bool ok=false;
    const QByteArray data=clipper.fetchUrl(
        QStringLiteral("file://")+path, &ok);
    QVERIFY2(ok, "local file:// image must load");
    QCOMPARE(data, QByteArray("\x89PNG\r\n\x1a\n", 8));
}

QTEST_GUILESS_MAIN(TestClipperSsrf)

#include "test_clipper_ssrf.moc"
