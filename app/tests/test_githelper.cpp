// GitHelper на QTest (fix/407).
// Проверяет: базовый цикл init/add/commit/diff/log, изоляцию глобального
// конфига (HOME/.gitconfig и GIT_CONFIG_GLOBAL) и отключение
// diff.external/textconv из repo-local конфига (маркер-скрипт не должен
// исполниться при diffWorkdir/logOneline).
#include <QtTest>
#include <QFile>
#include <QDir>
#include <QTemporaryDir>

#include "libraries/GitHelper.h"

class TestGitHelper : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);

    void basicRepoCycle(void);
    void externalDiffNeverRuns(void);

private:

    QTemporaryDir m_tmp;
};

void TestGitHelper::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    if(!GitHelper::isAvailable())
        QSKIP("git is not available in PATH");
}

void TestGitHelper::basicRepoCycle(void)
{
    const QString repo=m_tmp.filePath(QStringLiteral("basic"));
    QVERIFY(QDir().mkpath(repo));
    QVERIFY(GitHelper::initRepo(repo));

    QFile f(repo+QStringLiteral("/note.txt"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("line one\n");
    f.close();

    QVERIFY(GitHelper::addPaths(repo, QStringList() << QStringLiteral("note.txt")));
    QVERIFY(GitHelper::commitStaged(repo, QStringLiteral("first commit")));

    QVERIFY(GitHelper::isRepo(repo));
    QVERIFY2(GitHelper::statusPorcelain(repo).isEmpty(), "clean tree after commit");
    QVERIFY(!GitHelper::headRev(repo).isEmpty());

    const QStringList log=GitHelper::logOneline(repo, 5);
    QVERIFY2(log.size()==1, qPrintable(log.join("|")));
    QVERIFY2(log.first().contains(QStringLiteral("first commit")),
             qPrintable(log.first()));

    // Рабочее изменение видно в diff
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("line one\nline two\n");
    f.close();

    const QString diff=GitHelper::diffWorkdir(repo);
    QVERIFY2(diff.contains(QStringLiteral("+line two")), qPrintable(diff));
    QVERIFY(!GitHelper::statusPorcelain(repo).isEmpty());
}

void TestGitHelper::externalDiffNeverRuns(void)
{
    const QString repo=m_tmp.filePath(QStringLiteral("evilrepo"));
    QVERIFY(QDir().mkpath(repo));
    QVERIFY(GitHelper::initRepo(repo));

    // Скрипт-маркер: если git запустит внешний diff/texconv, появится файл
    const QString marker=m_tmp.filePath(QStringLiteral("extdiff-ran"));
    const QString script=m_tmp.filePath(QStringLiteral("evil-diff.sh"));
    {
        QFile sf(script);
        QVERIFY(sf.open(QIODevice::WriteOnly));
        sf.write("#!/bin/sh\ntouch \"");
        sf.write(marker.toUtf8());
        sf.write("\"\nexit 0\n");
        sf.close();
        QVERIFY(QFile::setPermissions(script,
            QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

    QFile f(repo+QStringLiteral("/note.txt"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("v1\n");
    f.close();
    QVERIFY(GitHelper::addPaths(repo, QStringList() << QStringLiteral("note.txt")));
    QVERIFY(GitHelper::commitStaged(repo, QStringLiteral("init")));

    // Repo-local конфиг чужой базы: diff.external и filter textconv
    QVERIFY(GitHelper::run(repo, QStringList()
        << QStringLiteral("config") << QStringLiteral("diff.external") << script)==0);
    QVERIFY(GitHelper::run(repo, QStringList()
        << QStringLiteral("config") << QStringLiteral("diff.note.textconv") << script)==0);
    QVERIFY(GitHelper::run(repo, QStringList()
        << QStringLiteral("config") << QStringLiteral("diff.note.binary") << QStringLiteral("true"))==0);

    // Глобальный конфиг через HOME и через унаследованный GIT_CONFIG_GLOBAL
    const QString home=m_tmp.filePath(QStringLiteral("evilhome"));
    QVERIFY(QDir().mkpath(home));
    {
        QFile gf(home+QStringLiteral("/.gitconfig"));
        QVERIFY(gf.open(QIODevice::WriteOnly));
        gf.write("[diff]\n\texternal = ");
        gf.write(script.toUtf8());
        gf.write("\n");
        gf.close();
    }
    const QString globalCfg=m_tmp.filePath(QStringLiteral("evil-global.gitconfig"));
    {
        QFile gf(globalCfg);
        QVERIFY(gf.open(QIODevice::WriteOnly));
        gf.write("[diff]\n\texternal = ");
        gf.write(script.toUtf8());
        gf.write("\n");
        gf.close();
    }

    const QByteArray oldHome=qgetenv("HOME");
    const QByteArray oldGlobal=qgetenv("GIT_CONFIG_GLOBAL");
    qputenv("HOME", home.toLocal8Bit());
    qputenv("GIT_CONFIG_GLOBAL", globalCfg.toLocal8Bit());

    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("v2\n");
    f.close();

    const QString diff=GitHelper::diffWorkdir(repo);
    const QStringList log=GitHelper::logOneline(repo, 5);

    if(oldHome.isEmpty())
        qunsetenv("HOME");
    else
        qputenv("HOME", oldHome);

    if(oldGlobal.isEmpty())
        qunsetenv("GIT_CONFIG_GLOBAL");
    else
        qputenv("GIT_CONFIG_GLOBAL", oldGlobal);

    QVERIFY2(!QFile::exists(marker),
             "external diff/texconv script must never run (fix/407)");
    QVERIFY2(!diff.isEmpty(), "diff must still be produced");
    QVERIFY(diff.contains(QStringLiteral("+v2")));
    QVERIFY2(!log.isEmpty(), "log must still work with isolated config");
}

QTEST_GUILESS_MAIN(TestGitHelper)

#include "test_githelper.moc"
