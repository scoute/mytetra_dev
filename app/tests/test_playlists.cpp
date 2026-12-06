// Плейлисты аудио (feat/275): отдельное строгое хранилище,
// НЕ заметка (там нет стандартов — чинить замучаемся).
// base/playlists.xml: плейлисты + именованные корни медиатек.
// Папка с 1000+ файлов не импортируется в заметки (синк бы умер):
// библиотека живет вне дерева, синк ее не видит, длительности лениво
#include <QtTest>
#include <QApplication>

#include "libraries/audio/PlaylistStorage.h"


class TestPlaylists : public QObject
{
    Q_OBJECT

private slots:

    // Круговая сериализация: плейлисты, отрезки, целые файлы, корни
    void roundTrip(void)
    {
        PlaylistStorage::Library lib;
        lib.name=QStringLiteral("lectures");
        lib.path=QStringLiteral("/media/lectures");

        PlaylistStorage::Entry full;
        full.library=QStringLiteral("lectures");
        full.fileName=QStringLiteral("talk01.mp3");

        PlaylistStorage::Entry segment;
        segment.recordId=QStringLiteral("17961556358s609ia5op");
        segment.fileName=QStringLiteral("voice-20261202-000738.opus");
        segment.hasRange=true;
        segment.startMs=120000;
        segment.endMs=300000;

        PlaylistStorage::Playlist playlist;
        playlist.name=QStringLiteral("My lectures");
        playlist.entries << full << segment;

        const QString data=PlaylistStorage::serialize(
            QList<PlaylistStorage::Playlist>() << playlist,
            QList<PlaylistStorage::Library>() << lib);

        QVERIFY(data.contains(QStringLiteral("mytetra-playlists")));
        QVERIFY(data.contains(QStringLiteral("talk01.mp3")));

        QString error;
        const QList<PlaylistStorage::Library> libs=
            PlaylistStorage::parseLibraries(data, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(libs.size(), 1);
        QCOMPARE(libs.first().name, QStringLiteral("lectures"));
        QCOMPARE(libs.first().path, QStringLiteral("/media/lectures"));

        const QList<PlaylistStorage::Playlist> back=
            PlaylistStorage::parse(data, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(back.size(), 1);
        QCOMPARE(back.first().name, QStringLiteral("My lectures"));
        QCOMPARE(back.first().entries.size(), 2);

        const PlaylistStorage::Entry &backFull=back.first().entries.at(0);
        QCOMPARE(backFull.library, QStringLiteral("lectures"));
        QCOMPARE(backFull.fileName, QStringLiteral("talk01.mp3"));
        QVERIFY(!backFull.hasRange);

        const PlaylistStorage::Entry &backSegment=back.first().entries.at(1);
        QCOMPARE(backSegment.recordId, QStringLiteral("17961556358s609ia5op"));
        QVERIFY(backSegment.hasRange);
        QCOMPARE(backSegment.startMs, 120000LL);
        QCOMPARE(backSegment.endMs, 300000LL);
    }

    // Битые записи отбрасываются, хорошие выживают
    void brokenEntriesDropped(void)
    {
        const QString data=QStringLiteral(
            "<mytetra-playlists version=\"1\">"
            "<playlist name=\"P\">"
            "<entry library=\"L\" file=\"a.mp3\"/>"
            "<entry file=\"\"/>"
            "<entry file=\"b.mp3\" start=\"9\" end=\"5\"/>"
            "<entry file=\"c.mp3\" start=\"1000\" end=\"2000\"/>"
            "</playlist>"
            "</mytetra-playlists>");

        QString error;
        const QList<PlaylistStorage::Playlist> back=
            PlaylistStorage::parse(data, &error);

        QVERIFY(error.isEmpty());
        QCOMPARE(back.size(), 1);
        // пустая и с концом раньше начала — выкинуты
        QCOMPARE(back.first().entries.size(), 2);
        QCOMPARE(back.first().entries.at(1).fileName, QStringLiteral("c.mp3"));
        QVERIFY(back.first().entries.at(1).hasRange);
    }

    // Битый XML — пусто с причиной, а не падение
    void brokenXmlFailsSoftly(void)
    {
        QString error;
        QVERIFY(PlaylistStorage::parse(QStringLiteral("<mytetra-playlists><oops"), &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }
};


QTEST_MAIN(TestPlaylists)
#include "test_playlists.moc"
