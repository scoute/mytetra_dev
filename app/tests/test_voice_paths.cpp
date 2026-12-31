// Резолв путей голосовых/аудио-ссылок на QTest (fix/398).
// voicenote:// и attach:// обязаны оставаться внутри каталога записи:
// "../" и абсолютные имена из чужой/синкнутой заметки дают пусто.
#include <QtTest>
#include <QDir>
#include <QTemporaryDir>

#include "libraries/VoiceNoteHelper.h"

class TestVoicePaths : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);

    void voiceHrefContained(void);
    void attachHrefContained(void);
    void absoluteAndEmptyRejected(void);
    void fileHrefStillLocal(void);
    void fragmentsStripped(void);

private:

    QTemporaryDir m_tmp;
    QString m_workDir;
};

void TestVoicePaths::initTestCase(void)
{
    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_workDir=m_tmp.filePath(QStringLiteral("note-dir"));
    QVERIFY(QDir().mkpath(m_workDir));

    QFile inside(m_workDir+QStringLiteral("/voice.opus"));
    QVERIFY(inside.open(QIODevice::WriteOnly));
    inside.write("voice");
    inside.close();

    QFile outside(m_tmp.filePath(QStringLiteral("outside.opus")));
    QVERIFY(outside.open(QIODevice::WriteOnly));
    outside.write("outside");
    outside.close();
}

void TestVoicePaths::voiceHrefContained(void)
{
    const QString cleanWork=QDir::cleanPath(QDir(m_workDir).absolutePath());

    QCOMPARE(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("voicenote://voice.opus")),
             cleanWork+QStringLiteral("/voice.opus"));

    // Вложенный подкаталог внутри workDir допустим
    QCOMPARE(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("voicenote://sub/a.opus")),
             cleanWork+QStringLiteral("/sub/a.opus"));

    // Выход из каталога записи — отказ (fix/398)
    QVERIFY2(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("voicenote://../outside.opus")).isEmpty(),
             "voicenote traversal must be refused");
    QVERIFY2(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("voicenote://a/../../outside.opus")).isEmpty(),
             "nested voicenote traversal must be refused");
}

void TestVoicePaths::attachHrefContained(void)
{
    const QString cleanWork=QDir::cleanPath(QDir(m_workDir).absolutePath());

    QCOMPARE(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("attach://att1.bin")),
             cleanWork+QStringLiteral("/att1.bin"));

    QVERIFY2(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("attach://../outside.opus")).isEmpty(),
             "attach traversal must be refused");
    QVERIFY2(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("attach://../../outside.opus")).isEmpty(),
             "attach nested traversal must be refused");
}

void TestVoicePaths::absoluteAndEmptyRejected(void)
{
    QVERIFY2(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("voicenote:///etc/passwd")).isEmpty(),
             "absolute voicenote path must be refused");
    QVERIFY2(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("attach:///etc/passwd")).isEmpty(),
             "absolute attach path must be refused");

    QVERIFY(VoiceNoteHelper::resolveFilePath(QString(), QStringLiteral("voicenote://a.opus")).isEmpty());
    QVERIFY(VoiceNoteHelper::resolveFilePath(m_workDir, QStringLiteral("http://example.com/a.opus")).isEmpty());
    QVERIFY(VoiceNoteHelper::resolveFilePath(m_workDir, QStringLiteral("attach://")).isEmpty());
}

void TestVoicePaths::fileHrefStillLocal(void)
{
    // file:// — явный локальный путь (ручной перенос), не containment
    const QString outside=m_tmp.filePath(QStringLiteral("outside.opus"));
    const QString resolved=VoiceNoteHelper::resolveFilePath(
        m_workDir, QStringLiteral("file://")+outside);
    QCOMPARE(QDir::cleanPath(resolved), QDir::cleanPath(outside));
}

void TestVoicePaths::fragmentsStripped(void)
{
    const QString cleanWork=QDir::cleanPath(QDir(m_workDir).absolutePath());

    QCOMPARE(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("voicenote://voice.opus#t=1000,2000")),
             cleanWork+QStringLiteral("/voice.opus"));
    QCOMPARE(VoiceNoteHelper::resolveFilePath(
                 m_workDir, QStringLiteral("attach://att1.bin#t=1000,2000&h=abcdef12")),
             cleanWork+QStringLiteral("/att1.bin"));
}

QTEST_GUILESS_MAIN(TestVoicePaths)

#include "test_voice_paths.moc"
