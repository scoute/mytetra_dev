#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QTabWidget>
#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>

#include "libraries/AppContext.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"
#include "libraries/VoiceNoteHelper.h"
#include "libraries/audio/PlaylistPlayer.h"
#include "views/voiceNote/VoicePlayerDialog.h"

#include "views/playlistPanel/PlaylistPanel.h"


PlaylistPanel::PlaylistPanel(QWidget *parent) : QWidget(parent)
{
    tabs=new QTabWidget(this);

    // --- Вкладка плейлистов ---
    QWidget *playlistTab=new QWidget(this);
    playlistCombo=new QComboBox(playlistTab);
    playlistNewButton=new QPushButton(tr("New"), playlistTab);
    playlistRenameButton=new QPushButton(tr("Rename"), playlistTab);
    playlistDeleteButton=new QPushButton(tr("Delete"), playlistTab);

    QHBoxLayout *playlistTopLayout=new QHBoxLayout();
    playlistTopLayout->addWidget(playlistCombo, 1);
    playlistTopLayout->addWidget(playlistNewButton);
    playlistTopLayout->addWidget(playlistRenameButton);
    playlistTopLayout->addWidget(playlistDeleteButton);

    entryList=new QListWidget(playlistTab);

    entryUpButton=new QPushButton(tr("Up"), playlistTab);
    entryDownButton=new QPushButton(tr("Down"), playlistTab);
    entryRemoveButton=new QPushButton(tr("Remove"), playlistTab);

    QHBoxLayout *entryButtonLayout=new QHBoxLayout();
    entryButtonLayout->addWidget(entryUpButton);
    entryButtonLayout->addWidget(entryDownButton);
    entryButtonLayout->addWidget(entryRemoveButton);

    prevButton=new QPushButton(QStringLiteral("|<"), playlistTab);
    playButton=new QPushButton(tr("Play"), playlistTab);
    playButton->setCheckable(true);
    stopButton=new QPushButton(tr("Stop"), playlistTab);
    nextButton=new QPushButton(QStringLiteral(">|"), playlistTab);
    positionSlider=new QSlider(Qt::Horizontal, playlistTab);
    timeLabel=new QLabel(QStringLiteral("0:00"), playlistTab);

    QHBoxLayout *transportLayout=new QHBoxLayout();
    transportLayout->addWidget(prevButton);
    transportLayout->addWidget(playButton);
    transportLayout->addWidget(stopButton);
    transportLayout->addWidget(nextButton);

    QHBoxLayout *positionLayout=new QHBoxLayout();
    positionLayout->addWidget(positionSlider, 1);
    positionLayout->addWidget(timeLabel);

    statusLabel=new QLabel(playlistTab);

    QVBoxLayout *playlistLayout=new QVBoxLayout(playlistTab);
    playlistLayout->addLayout(playlistTopLayout);
    playlistLayout->addWidget(entryList, 1);
    playlistLayout->addLayout(entryButtonLayout);
    playlistLayout->addLayout(transportLayout);
    playlistLayout->addLayout(positionLayout);
    playlistLayout->addWidget(statusLabel);
    playlistTab->setLayout(playlistLayout);

    // --- Вкладка библиотеки ---
    QWidget *libraryTab=new QWidget(this);
    libraryCombo=new QComboBox(libraryTab);
    libraryAddButton=new QPushButton(tr("Add folder..."), libraryTab);
    libraryBrowseButton=new QPushButton(tr("Remap..."), libraryTab);

    QHBoxLayout *libraryTopLayout=new QHBoxLayout();
    libraryTopLayout->addWidget(libraryCombo, 1);
    libraryTopLayout->addWidget(libraryAddButton);
    libraryTopLayout->addWidget(libraryBrowseButton);

    librarySearchEdit=new QLineEdit(libraryTab);
    librarySearchEdit->setPlaceholderText(tr("Search files..."));
    librarySearchEdit->setClearButtonEnabled(true);

    libraryList=new QListWidget(libraryTab);

    libraryPlayButton=new QPushButton(tr("Play"), libraryTab);
    libraryAddFileButton=new QPushButton(tr("To playlist"), libraryTab);

    QHBoxLayout *libraryButtonLayout=new QHBoxLayout();
    libraryButtonLayout->addWidget(libraryPlayButton);
    libraryButtonLayout->addWidget(libraryAddFileButton);

    QVBoxLayout *libraryLayout=new QVBoxLayout(libraryTab);
    libraryLayout->addLayout(libraryTopLayout);
    libraryLayout->addWidget(librarySearchEdit);
    libraryLayout->addWidget(libraryList, 1);
    libraryLayout->addLayout(libraryButtonLayout);
    libraryTab->setLayout(libraryLayout);

    QVBoxLayout *centralLayout=new QVBoxLayout(this);
    centralLayout->addWidget(tabs);
    setLayout(centralLayout);

    tabs->addTab(playlistTab, tr("Playlists"));
    tabs->addTab(libraryTab, tr("Library"));

    engine=new PlaylistPlayer(this);

    connect(playlistCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,          &PlaylistPanel::onPlaylistChanged);
    connect(playlistNewButton, &QPushButton::clicked,
            this,              &PlaylistPanel::onNewPlaylist);
    connect(playlistRenameButton, &QPushButton::clicked,
            this,                 &PlaylistPanel::onRenamePlaylist);
    connect(playlistDeleteButton, &QPushButton::clicked,
            this,                &PlaylistPanel::onDeletePlaylist);

    connect(entryList, &QListWidget::itemDoubleClicked,
            this,      &PlaylistPanel::onEntryActivated);
    connect(entryUpButton, &QPushButton::clicked,
            this,          &PlaylistPanel::onEntryUp);
    connect(entryDownButton, &QPushButton::clicked,
            this,            &PlaylistPanel::onEntryDown);
    connect(entryRemoveButton, &QPushButton::clicked,
            this,             &PlaylistPanel::onEntryRemove);

    connect(prevButton, &QPushButton::clicked,
            this,       &PlaylistPanel::onPrev);
    connect(playButton, &QPushButton::toggled,
            this,       &PlaylistPanel::onPlayPause);
    connect(stopButton, &QPushButton::clicked,
            this,       &PlaylistPanel::onStop);
    connect(nextButton, &QPushButton::clicked,
            this,       &PlaylistPanel::onNext);
    connect(positionSlider, &QSlider::sliderMoved,
            this,           &PlaylistPanel::onSliderMoved);

    connect(engine, &PlaylistPlayer::trackChanged,
            this,  &PlaylistPanel::onTrackChanged);
    connect(engine, &PlaylistPlayer::positionChanged,
            this,  &PlaylistPanel::onPositionChanged);
    connect(engine, &PlaylistPlayer::stateChanged,
            this,  &PlaylistPanel::onPlayerStateChanged);

    connect(libraryCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,         &PlaylistPanel::onLibraryChanged);
    connect(libraryAddButton, &QPushButton::clicked,
            this,            &PlaylistPanel::onLibraryAdd);
    connect(libraryBrowseButton, &QPushButton::clicked,
            this,               &PlaylistPanel::onLibraryBrowse);
    connect(librarySearchEdit, &QLineEdit::textChanged,
            this,             &PlaylistPanel::onLibrarySearch);
    connect(libraryList, &QListWidget::itemDoubleClicked,
            this,        &PlaylistPanel::onLibraryActivated);
    connect(libraryPlayButton, &QPushButton::clicked,
            this,             &PlaylistPanel::onLibraryActivated);
    connect(libraryAddFileButton, &QPushButton::clicked,
            this,                &PlaylistPanel::onLibraryAddFile);

    reload();
}


PlaylistPanel::~PlaylistPanel(void)
{
}


QString PlaylistPanel::dataDir(void) const
{
    return AppContext::instance().appConfig()->storageSection()->get_tetradir();
}


QString PlaylistPanel::baseDir(void) const
{
    return dataDir()+QStringLiteral("/base");
}


void PlaylistPanel::reload(void)
{
    QString error;
    playlists=PlaylistStorage::load(dataDir(), &error);
    libraries=PlaylistStorage::loadLibraries(dataDir(), &error);

    if(!error.isEmpty())
        statusLabel->setText(error);

    rebuildPlaylists();
    rebuildLibraries();
}


void PlaylistPanel::retranslateUi(void)
{
    tabs->setTabText(0, tr("Playlists"));
    tabs->setTabText(1, tr("Library"));
    playlistNewButton->setText(tr("New"));
    playlistRenameButton->setText(tr("Rename"));
    playlistDeleteButton->setText(tr("Delete"));
    entryUpButton->setText(tr("Up"));
    entryDownButton->setText(tr("Down"));
    entryRemoveButton->setText(tr("Remove"));
    playButton->setText(playButton->isChecked() ? tr("Pause") : tr("Play"));
    stopButton->setText(tr("Stop"));
    libraryAddButton->setText(tr("Add folder..."));
    libraryBrowseButton->setText(tr("Remap..."));
    librarySearchEdit->setPlaceholderText(tr("Search files..."));
    libraryPlayButton->setText(tr("Play"));
    libraryAddFileButton->setText(tr("To playlist"));
    rebuildEntries();
    rebuildLibraryFiles();
}


bool PlaylistPanel::saveAll(void)
{
    QString error;

    if(!PlaylistStorage::save(dataDir(), playlists, libraries, &error))
    {
        statusLabel->setText(error);
        return false;
    }

    return true;
}


int PlaylistPanel::currentPlaylist(void) const
{
    const int index=playlistCombo->currentIndex();

    return (index>=0 && index<playlists.size()) ? index : -1;
}


int PlaylistPanel::currentLibrary(void) const
{
    const int index=libraryCombo->currentIndex();

    return (index>=0 && index<libraries.size()) ? index : -1;
}


void PlaylistPanel::rebuildPlaylists(void)
{
    playlistCombo->blockSignals(true);
    playlistCombo->clear();

    for(const PlaylistStorage::Playlist &playlist : playlists)
        playlistCombo->addItem(playlist.name);

    playlistCombo->blockSignals(false);

    if(!playlists.isEmpty())
        playlistCombo->setCurrentIndex(0);

    rebuildEntries();
}


void PlaylistPanel::rebuildEntries(void)
{
    entryList->clear();

    const int index=currentPlaylist();

    if(index<0)
        return;

    for(const PlaylistStorage::Entry &entry : playlists.at(index).entries)
    {
        QListWidgetItem *item=new QListWidgetItem(entryText(entry), entryList);

        // Видео: играет только звуковая дорожка (значок честно говорит)
        if(VoiceNoteHelper::isVideoFileName(entry.fileName))
            item->setText(QStringLiteral("[video] ")+item->text());

        entryList->addItem(item);
    }

    rebuildQueue();
}


QString PlaylistPanel::entryText(const PlaylistStorage::Entry &entry)
{
    if(entry.hasRange)
        return entry.fileName+QStringLiteral(" · ")+
               VoiceNoteHelper::formatDuration(entry.startMs)+
               QChar(0x2013)+
               VoiceNoteHelper::formatDuration(entry.endMs);

    return entry.fileName;
}


void PlaylistPanel::rebuildQueue(void)
{
    QList<PlaylistPlayer::Track> queue;

    const int index=currentPlaylist();

    if(index>=0)
    {
        for(const PlaylistStorage::Entry &entry : playlists.at(index).entries)
        {
            const QString path=PlaylistStorage::resolveEntry(baseDir(), entry);

            if(path.isEmpty())
            {
                statusLabel->setText(tr("File not found: %1").arg(entry.fileName));
                continue;
            }

            PlaylistPlayer::Track track;
            track.filePath=path;
            track.hasRange=entry.hasRange;
            track.startMs=entry.startMs;
            track.endMs=entry.endMs;
            track.title=entryText(entry);
            queue.append(track);
        }
    }

    engine->stop();
    engine->setQueue(queue);

    playButton->blockSignals(true);
    playButton->setChecked(false);
    playButton->blockSignals(false);
    playButton->setText(tr("Play"));
}


void PlaylistPanel::onPlaylistChanged(int index)
{
    Q_UNUSED(index);
    rebuildEntries();
}


void PlaylistPanel::onNewPlaylist(void)
{
    bool ok=false;
    const QString name=QInputDialog::getText(this, tr("New playlist"),
                                            tr("Playlist name:"),
                                            QLineEdit::Normal, QString(), &ok);

    if(!ok || name.trimmed().isEmpty())
        return;

    PlaylistStorage::Playlist playlist;
    playlist.name=name.trimmed();
    playlists.append(playlist);

    if(saveAll())
    {
        rebuildPlaylists();
        playlistCombo->setCurrentIndex(playlists.size()-1);
    }
}


void PlaylistPanel::onRenamePlaylist(void)
{
    const int index=currentPlaylist();

    if(index<0)
        return;

    bool ok=false;
    const QString name=QInputDialog::getText(this, tr("Rename playlist"),
                                            tr("Playlist name:"),
                                            QLineEdit::Normal,
                                            playlists.at(index).name, &ok);

    if(!ok || name.trimmed().isEmpty())
        return;

    playlists[index].name=name.trimmed();

    if(saveAll())
        rebuildPlaylists();
}


void PlaylistPanel::onDeletePlaylist(void)
{
    const int index=currentPlaylist();

    if(index<0)
        return;

    playlists.removeAt(index);

    if(saveAll())
        rebuildPlaylists();
}


void PlaylistPanel::onEntryActivated(void)
{
    const int row=entryList->currentRow();

    if(row<0)
        return;

    rebuildQueue();
    engine->play(row);
}


void PlaylistPanel::onEntryUp(void)
{
    const int playlist=currentPlaylist();
    const int row=entryList->currentRow();

    if(playlist<0 || row<=0 || row>=playlists.at(playlist).entries.size())
        return;

    playlists[playlist].entries.swapItemsAt(row, row-1);

    if(saveAll())
    {
        rebuildEntries();
        entryList->setCurrentRow(row-1);
    }
}


void PlaylistPanel::onEntryDown(void)
{
    const int playlist=currentPlaylist();
    const int row=entryList->currentRow();

    if(playlist<0 || row<0 || row+1>=playlists.at(playlist).entries.size())
        return;

    playlists[playlist].entries.swapItemsAt(row, row+1);

    if(saveAll())
    {
        rebuildEntries();
        entryList->setCurrentRow(row+1);
    }
}


void PlaylistPanel::onEntryRemove(void)
{
    const int playlist=currentPlaylist();
    const int row=entryList->currentRow();

    if(playlist<0 || row<0 || row>=playlists.at(playlist).entries.size())
        return;

    playlists[playlist].entries.removeAt(row);

    if(saveAll())
        rebuildEntries();
}


void PlaylistPanel::onPlayPause(void)
{
    if(playButton->isChecked())
    {
        playButton->setText(tr("Pause"));

        if(engine->isPaused())
            engine->resume();
        else if(!engine->isPlaying())
        {
            const int row=entryList->currentRow();
            engine->play(row>=0 ? row : 0);
        }
    }
    else
    {
        playButton->setText(tr("Play"));
        engine->pause();
    }
}


void PlaylistPanel::onStop(void)
{
    engine->stop();

    playButton->blockSignals(true);
    playButton->setChecked(false);
    playButton->blockSignals(false);
    playButton->setText(tr("Play"));
}


void PlaylistPanel::onPrev(void)
{
    engine->prev();
}


void PlaylistPanel::onNext(void)
{
    engine->next();
}


void PlaylistPanel::onSliderMoved(int positionMs)
{
    engine->seek(positionMs);
}


void PlaylistPanel::onTrackChanged(int index)
{
    entryList->blockSignals(true);
    entryList->setCurrentRow(index);
    entryList->blockSignals(false);

    if(index>=0 && index<engine->queue().size())
    {
        const qint64 end=engine->currentEndMs();
        positionSlider->setRange(0, static_cast<int>(end>0 ? end : 0));
    }
}


void PlaylistPanel::onPositionChanged(qint64 ms)
{
    const qint64 end=engine->currentEndMs();

    if(end>positionSlider->maximum())
        positionSlider->setMaximum(static_cast<int>(end));

    if(!positionSlider->isSliderDown())
        positionSlider->setValue(static_cast<int>(ms));

    timeLabel->setText(VoiceNoteHelper::formatDuration(ms)+
                       QStringLiteral(" / ")+
                       VoiceNoteHelper::formatDuration(engine->currentEndMs()));
}


void PlaylistPanel::onPlayerStateChanged(bool playing)
{
    playButton->blockSignals(true);
    playButton->setChecked(playing);
    playButton->blockSignals(false);
    playButton->setText(playing ? tr("Pause") : tr("Play"));
}


void PlaylistPanel::rebuildLibraries(void)
{
    libraryCombo->blockSignals(true);
    libraryCombo->clear();

    for(const PlaylistStorage::Library &library : libraries)
        libraryCombo->addItem(library.name+(QDir(library.path).exists() ?
                             QString() : tr(" (missing)")));

    libraryCombo->blockSignals(false);

    if(!libraries.isEmpty())
        libraryCombo->setCurrentIndex(0);

    rebuildLibraryFiles();
}


void PlaylistPanel::rebuildLibraryFiles(void)
{
    libraryList->clear();

    const int index=currentLibrary();

    if(index<0)
        return;

    const QString root=libraries.at(index).path;

    if(root.isEmpty() || !QDir(root).exists())
        return;

    const QString filter=librarySearchEdit->text().trimmed().toLower();

    // Лениво: только имена (без длительностей — их прощупывание
    // на 1000+ файлах убило бы открытие). Длительность — в плеере
    QStringList filters=VoiceNoteHelper::audioFileFilters();
    filters << QStringLiteral("*.mp4") << QStringLiteral("*.mkv")
            << QStringLiteral("*.avi") << QStringLiteral("*.mov")
            << QStringLiteral("*.webm");

    QDirIterator it(root, filters, QDir::Files,
                    QDirIterator::Subdirectories);

    while(it.hasNext())
    {
        it.next();
        const QString name=it.fileName();

        if(!filter.isEmpty() && !name.toLower().contains(filter))
            continue;

        QListWidgetItem *item=new QListWidgetItem(name, libraryList);
        item->setData(Qt::UserRole, it.filePath());

        if(VoiceNoteHelper::isVideoFileName(name))
            item->setText(QStringLiteral("[video] ")+name);

        libraryList->addItem(item);
    }
}


void PlaylistPanel::onLibraryChanged(int index)
{
    Q_UNUSED(index);
    rebuildLibraryFiles();
}


void PlaylistPanel::onLibrarySearch(const QString &text)
{
    Q_UNUSED(text);
    rebuildLibraryFiles();
}


void PlaylistPanel::onLibraryAdd(void)
{
    bool ok=false;
    const QString name=QInputDialog::getText(this, tr("New library"),
                                            tr("Library name:"),
                                            QLineEdit::Normal, QString(), &ok);

    if(!ok || name.trimmed().isEmpty())
        return;

    const QString path=QFileDialog::getExistingDirectory(this, tr("Library folder"));

    if(path.isEmpty())
        return;

    PlaylistStorage::Library library;
    library.name=name.trimmed();
    library.path=path;
    libraries.append(library);

    if(saveAll())
        rebuildLibraries();
}


void PlaylistPanel::onLibraryBrowse(void)
{
    const int index=currentLibrary();

    if(index<0)
        return;

    const QString path=QFileDialog::getExistingDirectory(this, tr("Library folder"),
                                                         libraries.at(index).path);

    if(path.isEmpty())
        return;

    libraries[index].path=path;

    if(saveAll())
        rebuildLibraries();
}


void PlaylistPanel::onLibraryActivated(void)
{
    QListWidgetItem *item=libraryList->currentItem();

    if(item==nullptr)
        return;

    // Игра напрямую из библиотеки: очередь из одного файла целиком
    PlaylistPlayer::Track track;
    track.filePath=item->data(Qt::UserRole).toString();
    track.title=item->text();

    engine->stop();
    engine->setQueue(QList<PlaylistPlayer::Track>() << track);
    engine->play(0);
}


void PlaylistPanel::onLibraryAddFile(void)
{
    QListWidgetItem *item=libraryList->currentItem();

    if(item==nullptr)
        return;

    const int playlist=currentPlaylist();

    if(playlist<0)
    {
        statusLabel->setText(tr("Create a playlist first"));
        return;
    }

    // Отрезок из библиотеки — через диалог плеера: там A/B и проверка.
    // Здесь быстрый путь: целый файл одной кнопкой
    PlaylistStorage::Entry entry;
    entry.library=libraries.at(currentLibrary()).name;
    entry.fileName=QFileInfo(item->data(Qt::UserRole).toString()).fileName();

    if(!entry.isValid())
        return;

    playlists[playlist].entries.append(entry);

    if(saveAll())
    {
        rebuildEntries();
        statusLabel->setText(tr("Added to %1").arg(playlists.at(playlist).name));
    }
}
