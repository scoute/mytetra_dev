#include <QMediaPlayer>
#include <QTimer>
#include <QFileInfo>
#include <QUrl>

#include "libraries/OpusPlayer.h"

#include "libraries/audio/PlaylistPlayer.h"


PlaylistPlayer::PlaylistPlayer(QObject *parent) : QObject(parent),
    current(-1),
    useOpus(false)
{
    player=new QMediaPlayer(this);

    connect(player, &QMediaPlayer::stateChanged,
            this,   &PlaylistPlayer::onStateChanged);

    opusPlayer=new OpusPlayer(this);

    connect(opusPlayer, &OpusPlayer::finished,
            this,       &PlaylistPlayer::onOpusFinished);

    tick=new QTimer(this);
    tick->setInterval(300);

    connect(tick, &QTimer::timeout,
            this, &PlaylistPlayer::onTick);

    tick->start();
}


PlaylistPlayer::~PlaylistPlayer(void)
{
}


void PlaylistPlayer::setQueue(const QList<Track> &tracks)
{
    stop();
    this->tracks=tracks;
    current=tracks.isEmpty() ? -1 : 0;
    emit trackChanged(current);
}


QList<PlaylistPlayer::Track> PlaylistPlayer::queue(void) const
{
    return tracks;
}


int PlaylistPlayer::currentIndex(void) const
{
    return current;
}


void PlaylistPlayer::play(int index)
{
    if(index<0 || index>=tracks.size())
        return;

    current=index;
    emit trackChanged(current);
    loadCurrent();
    startCurrent();
}


void PlaylistPlayer::play(void)
{
    if(tracks.isEmpty() || current<0)
        return;

    startCurrent();
}


void PlaylistPlayer::pause(void)
{
    if(useOpus)
        opusPlayer->pause();
    else
        player->pause();

    emit stateChanged(false);
}


void PlaylistPlayer::resume(void)
{
    if(tracks.isEmpty() || current<0)
        return;

    if(useOpus)
        opusPlayer->play();
    else
        player->play();

    emit stateChanged(true);
}


void PlaylistPlayer::stop(void)
{
    player->stop();
    opusPlayer->stop();
    emit stateChanged(false);
}


void PlaylistPlayer::next(void)
{
    if(current+1<tracks.size())
        play(current+1);
    else
        stop();
}


void PlaylistPlayer::prev(void)
{
    // Как везде: в начале трека — на предыдущий, иначе в начало
    if(current>0 && playerPositionMs()-currentStartMs()<3000)
        play(current-1);
    else if(current>=0)
        seek(currentStartMs());
}


void PlaylistPlayer::seek(qint64 ms)
{
    if(current<0 || current>=tracks.size())
        return;

    const Track &track=tracks.at(current);
    qint64 target=ms;

    if(track.hasRange)
        target=qBound(track.startMs, target, track.endMs);
    else if(effectiveEndMs()>0)
        target=qBound(0LL, target, effectiveEndMs());

    if(useOpus)
        opusPlayer->setPosition(target);
    else
        player->setPosition(target);
}


bool PlaylistPlayer::isPlaying(void) const
{
    if(current<0)
        return false;

    if(useOpus)
        return opusPlayer->isPlaying();

    return player->state()==QMediaPlayer::PlayingState;
}


bool PlaylistPlayer::isPaused(void) const
{
    if(current<0 || tracks.isEmpty())
        return false;

    if(useOpus)
        return opusPlayer->isPaused();

    return player->state()==QMediaPlayer::PausedState;
}


qint64 PlaylistPlayer::positionMs(void) const
{
    return playerPositionMs();
}


qint64 PlaylistPlayer::currentStartMs(void) const
{
    if(current<0 || current>=tracks.size())
        return 0;

    const Track &track=tracks.at(current);

    return track.hasRange ? track.startMs : 0;
}


qint64 PlaylistPlayer::currentEndMs(void) const
{
    return effectiveEndMs();
}


void PlaylistPlayer::onTick(void)
{
    if(!isPlaying() || current<0 || current>=tracks.size())
        return;

    const qint64 pos=playerPositionMs();
    emit positionChanged(pos);

    // Конец трека (файла или отрезка): следующий или стоп.
    // Люфт тика 300 мс для минутных отрезков незаметен
    const qint64 end=effectiveEndMs();

    if(end>0 && pos>=end)
        next();
}


void PlaylistPlayer::onOpusFinished(void)
{
    // Доиграл opus до конца файла: следующий или стоп.
    // Отрезки ловит тик раньше (finished приходит только в конце)
    if(current>=0 && current<tracks.size() && !tracks.at(current).hasRange)
        next();
}


void PlaylistPlayer::onStateChanged(void)
{
    // Конец файла у бэкенда: StoppedState из PlayingState.
    // Отрезки тик перехватывает раньше; здесь только целые файлы
    if(player->state()==QMediaPlayer::StoppedState &&
       current>=0 && current<tracks.size() && !tracks.at(current).hasRange)
        next();
    else
        emit stateChanged(isPlaying());
}


void PlaylistPlayer::loadCurrent(void)
{
    if(current<0 || current>=tracks.size())
        return;

    const Track &track=tracks.at(current);
    useOpus=track.filePath.endsWith(QStringLiteral(".opus"), Qt::CaseInsensitive);

    if(useOpus)
        opusPlayer->setFile(QFileInfo(track.filePath).absoluteFilePath());
    else
        player->setMedia(QUrl::fromLocalFile(QFileInfo(track.filePath).absoluteFilePath()));
}


void PlaylistPlayer::startCurrent(void)
{
    if(current<0 || current>=tracks.size())
        return;

    const Track &track=tracks.at(current);

    if(useOpus)
    {
        opusPlayer->setPosition(track.hasRange ? track.startMs : 0);
        opusPlayer->play();
    }
    else
    {
        player->setPosition(track.hasRange ? track.startMs : 0);
        player->play();
    }

    emit stateChanged(true);
}


qint64 PlaylistPlayer::effectiveEndMs(void) const
{
    if(current<0 || current>=tracks.size())
        return 0;

    const Track &track=tracks.at(current);

    if(track.hasRange)
        return track.endMs;

    if(useOpus)
        return opusPlayer->durationMs();

    return player->duration();
}


qint64 PlaylistPlayer::playerPositionMs(void) const
{
    if(useOpus && opusPlayer!=nullptr)
        return opusPlayer->positionMs();

    if(player!=nullptr)
        return player->position();

    return 0;
}
