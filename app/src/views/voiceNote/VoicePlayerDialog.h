#ifndef _VOICEPLAYERDIALOG_H_
#define _VOICEPLAYERDIALOG_H_

#include <QDialog>
#include <QMediaPlayer>

class QLabel;
class QPushButton;
class QSlider;
class OpusPlayer;

// Небольшой проигрыватель голосовой заметки: играть/пауза,
// ползунок позиции, время. Открывается кликом по ссылке [voice]
class VoicePlayerDialog : public QDialog
{
    Q_OBJECT

public:

    explicit VoicePlayerDialog(const QString &filePath, const QString &title,
                               QWidget *parent=nullptr);

    // Отрезок #t=start,end (feat/274): играть только его. Без вызова —
    // весь файл, как раньше. Миллисекунды, точность — как у плееров
    void setRange(qint64 startMs, qint64 endMs);

    // Текст отрезка для заголовка: "[voice 2:00-5:00]", пусто без отрезка
    static QString rangeTitle(qint64 startMs, qint64 endMs);

private slots:

    void onPlayToggled(bool checked);
    void onPositionChanged(qint64 positionMs);
    void onDurationChanged(qint64 durationMs);
    void onStateChanged(QMediaPlayer::State state);
    void onMediaStatusChanged(QMediaPlayer::MediaStatus status);
    void onPlayerError(QMediaPlayer::Error error);
    void onSliderMoved(int positionMs);

    // Нарезка отрезка (feat/275): A — начало с текущей позиции,
    // B — конец (и пауза), −/+ — нудж последней тронутой границы на 1с
    void onMarkStart(void);
    void onMarkEnd(void);
    void onNudgeBack(void);
    void onNudgeFwd(void);

    // Добавить файл/отрезок в плейлист (выбор плейлиста менюшкой)
    void onAddToPlaylist(void);

    // Финал собственного Opus-проигрывателя
    void onOpusFinished(void);

private:

    static QString formatTime(qint64 ms, qint64 totalMs);

    qint64 currentPositionMs(void) const;
    void refreshRangeTitle(void);
    void nudgeRange(qint64 deltaMs);

    QMediaPlayer *player;

    // Собственный Opus-проигрыватель для .opus: бэкенд Qt opus
    // на Windows/Wine не умеет, здесь декодер свой
    OpusPlayer *opusPlayer;
    bool useOpusPlayer;

    QLabel *titleLabel;
    QPushButton *playButton;
    QSlider *positionSlider;
    QLabel *timeLabel;
    QLabel *statusLabel;
    QPushButton *closeButton;

    // Нарезка: A/B границы, −/+ нудж, в плейлист
    QPushButton *markStartButton;
    QPushButton *markEndButton;
    QPushButton *nudgeBackButton;
    QPushButton *nudgeFwdButton;
    QPushButton *toPlaylistButton;

    qint64 totalMs;

    // Активный отрезок: has=false — весь файл
    bool rangeHas;
    qint64 rangeStartMs;
    qint64 rangeEndMs;

    // Какая граница тронута последней (для нуджа)
    bool lastTouchedStart;

    QString filePath;
};

#endif /* _VOICEPLAYERDIALOG_H_ */
