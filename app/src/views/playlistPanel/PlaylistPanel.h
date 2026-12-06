#ifndef _PLAYLISTPANEL_H_
#define _PLAYLISTPANEL_H_

#include <QWidget>

#include "libraries/audio/PlaylistStorage.h"

class QComboBox;
class QListWidget;
class QPushButton;
class QSlider;
class QLabel;
class QLineEdit;
class QTabWidget;
class PlaylistPlayer;

// Панель плейлистов аудио (feat/275): правый док, как теги.
// Плейлисты — отдельное строгое хранилище base/playlists.xml,
// НЕ заметки: там нет стандартов и пользователь nacудит.
// Вкладка плейлистов: списки отрезков/файлов, транспорт, порядок.
// Вкладка библиотеки: именованные корни папок с 1000+ медиа
// (вне дерева, синк их не видит), поиск, добавление в плейлист
class PlaylistPanel : public QWidget
{
    Q_OBJECT

public:

    explicit PlaylistPanel(QWidget *parent=nullptr);
    ~PlaylistPanel(void) override;

    // Перечитать файл с диска (смена базы): зовется снаружи
    void reload(void);

    void retranslateUi(void);

private slots:

    void onPlaylistChanged(int index);
    void onNewPlaylist(void);
    void onRenamePlaylist(void);
    void onDeletePlaylist(void);

    void onEntryActivated(void);
    void onEntryUp(void);
    void onEntryDown(void);
    void onEntryRemove(void);

    void onPlayPause(void);
    void onStop(void);
    void onPrev(void);
    void onNext(void);
    void onSliderMoved(int positionMs);

    void onTrackChanged(int index);
    void onPositionChanged(qint64 ms);
    void onPlayerStateChanged(bool playing);

    void onLibraryChanged(int index);
    void onLibraryAdd(void);
    void onLibraryBrowse(void);
    void onLibrarySearch(const QString &text);
    void onLibraryActivated(void);
    void onLibraryAddFile(void);

private:

    // Корень данных (рядом с mytetra.xml): тут playlists.xml.
    // baseDir() ниже — корень записей (поиск файлов для игры)
    QString dataDir(void) const;
    QString baseDir(void) const;

    // Сохранить плейлисты+корни, статус при ошибке
    bool saveAll(void);

    // Текущий плейлист (-1 нет), текущий корень (-1 нет)
    int currentPlaylist(void) const;
    int currentLibrary(void) const;

    // Перестроить виджеты из данных
    void rebuildPlaylists(void);
    void rebuildEntries(void);
    void rebuildLibraries(void);
    void rebuildLibraryFiles(void);

    // Текст позиции: "имя · 2:00–5:00" или "имя"
    static QString entryText(const PlaylistStorage::Entry &entry);

    // Собрать очередь движка из текущего плейлиста.
    // Ненайденные файлы пропускаются (первый — в статус)
    void rebuildQueue(void);

    QList<PlaylistStorage::Playlist> playlists;
    QList<PlaylistStorage::Library> libraries;

    QTabWidget *tabs;
    QComboBox *playlistCombo;
    QPushButton *playlistNewButton;
    QPushButton *playlistRenameButton;
    QPushButton *playlistDeleteButton;
    QListWidget *entryList;
    QPushButton *entryUpButton;
    QPushButton *entryDownButton;
    QPushButton *entryRemoveButton;

    QPushButton *prevButton;
    QPushButton *playButton;
    QPushButton *stopButton;
    QPushButton *nextButton;
    QSlider *positionSlider;
    QLabel *timeLabel;
    QLabel *statusLabel;

    QComboBox *libraryCombo;
    QPushButton *libraryAddButton;
    QPushButton *libraryBrowseButton;
    QLineEdit *librarySearchEdit;
    QListWidget *libraryList;
    QPushButton *libraryPlayButton;
    QPushButton *libraryAddFileButton;

    PlaylistPlayer *engine;
};

#endif /* _PLAYLISTPANEL_H_ */
