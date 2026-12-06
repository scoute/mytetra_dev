#ifndef _PLAYLISTPLAYER_H_
#define _PLAYLISTPLAYER_H_

#include <QObject>
#include <QList>

class QMediaPlayer;
class QTimer;
class OpusPlayer;

// Очередь воспроизведения плейлиста (feat/275): файлы целиком или
// отрезки #t=start,end, подряд без участия пользователя. Движок без UI:
// панель и диалоги только показывают состояние. Видео не दिखываем —
// QMediaPlayer без видеовиджета играет звуковую дорожку, для лекций
// этого достаточно (помечается значком в панели)
class PlaylistPlayer : public QObject
{
    Q_OBJECT

public:

    // Трек очереди: локальный файл + опциональный отрезок.
    // Точность границ — как у плееров (opus почти сэмпл-точный,
    // mp3 — десятки миллисекунд): для лекций хватает
    struct Track
    {
        QString filePath;
        bool hasRange=false;
        qint64 startMs=0;
        qint64 endMs=0;
        QString title;
    };

    explicit PlaylistPlayer(QObject *parent=nullptr);
    ~PlaylistPlayer(void) override;

    void setQueue(const QList<Track> &tracks);
    QList<Track> queue(void) const;
    int currentIndex(void) const;

    // Играть трек (индекс или текущий), пауза, стоп. Пустая очередь —
    // тихо ничего не делают. Старт отрезка — всегда с его начала,
    // продолжение паузы — с места
    void play(int index);
    void play(void);
    void resume(void);
    void pause(void);
    void stop(void);
    void next(void);
    void prev(void);

    // Мотание внутри текущего трека (кламп в границы отрезка/файла)
    void seek(qint64 ms);

    bool isPlaying(void) const;
    bool isPaused(void) const;
    qint64 positionMs(void) const;
    qint64 currentStartMs(void) const;
    qint64 currentEndMs(void) const;

signals:

    void trackChanged(int index);
    void positionChanged(qint64 ms);
    void stateChanged(bool playing);

private slots:

    void onTick(void);
    void onOpusFinished(void);
    void onStateChanged(void);

private:

    void loadCurrent(void);
    void startCurrent(void);
    qint64 effectiveEndMs(void) const;
    qint64 playerPositionMs(void) const;

    QMediaPlayer *player;
    OpusPlayer *opusPlayer;
    QTimer *tick;

    QList<Track> tracks;
    int current;
    bool useOpus;
};

#endif /* _PLAYLISTPLAYER_H_ */
