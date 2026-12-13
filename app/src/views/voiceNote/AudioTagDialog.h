#ifndef _AUDIOTAGDIALOG_H_
#define _AUDIOTAGDIALOG_H_

#include <QDialog>
#include <QList>
#include <QSlider>
#include <QVector>
#include <QWidget>
#include <QMediaPlayer>

#include "libraries/VoiceTranscript.h"
#include "libraries/VoiceTranscriptRunner.h"

class TinyTranscriptRunner;

class QComboBox;
class QLabel;
class QPushButton;
class QTimeEdit;
class QCheckBox;
class QMediaPlayer;
class OpusPlayer;


// Полоса позиции с волной (вариант A).
// .opus — настоящая волна: полный проход собственным декодером
// (min/max корзин). Остальные форматы — серая заглушка теми же
// тонкими линиями: цвет честно говорит, настоящее это или нет.
// Линейный сик кликом/тасканием, синяя подложка между A и B,
// пунктирные границы, точка-головка. Решает макет, не анализ
class WaveStrip : public QWidget
{
    Q_OBJECT

public:

    explicit WaveStrip(QWidget *parent=nullptr);

    // Полная длительность файла, мс (<=0 — нет данных)
    void setTotal(qint64 totalMs);

    // Текущая позиция, мс
    void setPosition(qint64 posMs);

    // Границы отрезка, мс; has=false — отрезок не задан
    void setSegment(bool has, qint64 startMs, qint64 endMs);

    // Зерно псевдо-волны (хеш имени файла): картинка стабильна
    // между открытиями одного файла
    void setSeed(uint seed);

    // Окно просмотра [startMs, endMs): по умолчанию весь файл.
    // Зум под отрезок и ручные +/− — для длинных аудио, где весь
    // файл в полосе дает секунды на пиксель и резать вслепую
    void setViewWindow(qint64 startMs, qint64 endMs);
    void resetView(void);
    void zoomIn(void);
    void zoomOut(void);
    // Окно просмотра сдвигается чтобы точка была видна
    // (нудж границы за край при зуме), весь файл — без сдвига
    void centerOn(qint64 posMs);
    bool isFullView(void) const;

    // Настоящие пики файла: mins/maxs — диапазон сэмплов (-1..1)
    // по корзинам всего файла. Пустые вектора — серая заглушка.
    // Пересчет — через computeOpusPeaks
    void setPeaks(const QVector<float> &mins, const QVector<float> &maxs);
    void clearPeaks(void);
    bool hasPeaks(void) const;

    // Пики .opus для волны: полный проход собственным ридером.
    // Частота декода 8 кГц — для картинки хватает, в 6 раз быстрее.
    // Ложь если не открылось, пусто, дольше лимита или в файле нет
    // аудио-данных (частичные корзины при этом не возвращаются —
    // либо все, либо нет). Причина отказа — в error, если задан
    static bool computeOpusPeaks(const QString &filePath, int buckets,
                                 QVector<float> &mins, QVector<float> &maxs,
                                 QString *error=nullptr);

    // Корзин пиков на файл и потолок длины для синхронного прохода
    // (голосовые короткие; лекции пусть сначала подождут потоков)
    static const int PEAK_BUCKETS=8192;
    static const qint64 PEAK_MAX_MS=30*60*1000;

    // Подпись точки B ("остановка" — задает диалог со своим tr)
    void setStopWord(const QString &word);

signals:

    // Клик/таскание: запрошенная позиция, мс
    void seekRequested(qint64 posMs);

protected:

    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:

    // Доля позиции в ширине полосы
    qreal frac(qint64 posMs) const;

    // Позиция по x-координате
    qint64 posAt(int x) const;

    // Высота серой псевдо-корзины i: хеш абсолютной 40-мс корзины,
    // стабильна при зуме и смене окна. Только для не-opus:
    // серый цвет честно говорит, что это заглушка, а не сигнал
    qreal barHeight(int i, int count) const;

    qint64 totalMs;
    qint64 posMs;
    bool segHas;
    qint64 segStartMs;
    qint64 segEndMs;
    QString stopWord;

    // Пики всего файла (min/max сэмплов по корзинам).
    // Пусто — волны нет
    QVector<float> peakMins;
    QVector<float> peakMaxs;

    // Окно просмотра: full=true — весь файл, иначе [viewStart, viewEnd)
    bool viewFull;
    qint64 viewStartMs;
    qint64 viewEndMs;
};


// Единый диалог аудио-тега (вариант A): файл + плеер + волна +
// нарезка + вставка. Заменяет пару VoiceRangeDialog/VoicePlayerDialog:
// слушать, отметить A/B на слух, подправить цифры руками, вставить
// отрезок или файл целиком — всё в одном окне, один плеер внутри.
// Возврат: Accepted — вставить отрезок (rangeHref),
// ResultInsertFile — вставить файл целиком с хэшем (hashHref),
// Rejected — отмена
class AudioTagDialog : public QDialog
{
    Q_OBJECT

public:

    // Код возврата для вставки целого файла (accept()=отрезок)
    // Код возврата для готовой расшифровки (транскрибированный файл)
    enum { ResultInsertFile=2, ResultTranscript=3 };

    // presetHref — базовый href без фрагмента (voicenote://файл
    // из каталога записи или file:// внешнего файла), presetStartMs/
    // presetEndMs — предвыбранный диапазон (<0 — нет)
    explicit AudioTagDialog(const QString &workDir,
                            const QString &presetHref=QString(),
                            qint64 presetStartMs=-1,
                            qint64 presetEndMs=-1,
                            QWidget *parent=nullptr);
    ~AudioTagDialog(void) override;

    // Режим только прослушивания (переход по ссылке): кнопки
    // вставки и "Весь файл" прячутся, вместо Отмены — Закрыть.
    // Нарезка и "В плейлист" остаются рабочими
    void setAllowInsert(bool allow);

    // Вставка целого файла имеет смысл только для voicenote://
    // (внешний file:// целиком — это сама ссылка). Вызывается
    // создателем, знающим контекст (дубликат целого бабла)
    void setAllowFileInsert(bool allow);

    // Итоговый href отрезка (с #t=... и &h=hex оригинала),
    // пусто если диалог не принят
    QString rangeHref(void) const;

    // Href целого файла с голым хэшем (#h=...): для вставки
    // файла целиком с проверкой подлинности
    QString hashHref(void) const;

    // Базовый href без диапазона (как выбран: voicenote:// или
    // file:// — combo хранит готовые href)
    QString baseHref(void) const;

    // Расшифровка текущего файла: пусто если диалог принят
    // не через транскрипцию
    QString transcribedHref(void) const;

    // Сегменты расшифровки (со временем), пусто если
    // диалог принят не через транскрипцию
    QList<VoiceTranscriptSegment> transcriptSegments(void) const;

    qint64 startMs(void) const;
    qint64 endMs(void) const;

    // Пробленная длительность файла, -1 если еще неизвестна
    qint64 fileDurationMs(void) const;

    // Чистая проверка для кнопки и тестов: отрезок валиден
    // и целиком внутри известной длительности
    static bool isValidSegment(qint64 startMs, qint64 endMs,
                               qint64 totalMs);

    // Состояние кнопок (для тестов smoke)
    bool isSegmentInsertEnabled(void) const;
    bool isFileInsertEnabled(void) const;

private slots:

    void onFileChanged(int index);
    void onPlayToggled(bool checked);
    void onPositionChanged(qint64 positionMs);
    void onDurationChanged(qint64 durationMs);
    void onStateChanged(QMediaPlayer::State state);
    void onMediaStatusChanged(QMediaPlayer::MediaStatus status);
    void onPlayerError(QMediaPlayer::Error error);
    void onSliderSeek(qint64 positionMs);
    void onMarkStart(void);
    void onMarkEnd(void);
    void onFromStart(void);
    void onFromEnd(void);
    void onNudgeBack(void);
    void onNudgeFwd(void);
    void onZoomIn(void);
    void onZoomOut(void);
    void onZoomAll(void);
    void onRangeEdited(void);
    void onWholeFileToggled(bool checked);
    void onAddToPlaylist(void);
    void onInsertSegment(void);
    void onInsertFile(void);
    void onOpusFinished(void);

    // Транскрипция текущего файла сайдкаром (кнопка дергается
    // туда-сюда: старт/отмена), прогресс — в строке статуса
    void onTranscribe(void);
    void onTranscriptProgress(int done, int total);
    void onTranscriptFinished(const QList<VoiceTranscriptSegment> &segments);
    void onTranscriptFailed(const QString &message);

private:

    // Текущая позиция плеера (оба бэкенда)
    qint64 currentPositionMs(void) const;

    // Пересчитать заголовок, волну, длину отрезка, кнопки
    void refreshSegment(void);

    // Сдвиг последней тронутой границы на deltaMs (кнопки −/+1с)
    void nudgeRangeHelper(qint64 deltaMs);

    // Доступность кнопок из текущего состояния
    void updateButtons(void);

    // Загрузить медиа для текущего файла combo (движок+волна)
    void loadCurrentFile(void);

    // Остановить оба бэкенда перед сменой файла/закрытием
    void stopPlayback(void);

    QString workDir;
    QString filePath;

    QComboBox *fileCombo;
    QPushButton *playButton;
    QLabel *timeLabel;
    QCheckBox *loopCheck;
    WaveStrip *wave;
    QPushButton *markStartButton;
    QPushButton *markEndButton;
    QPushButton *nudgeBackButton;
    QPushButton *nudgeFwdButton;
    QPushButton *zoomInButton;
    QPushButton *zoomOutButton;
    QPushButton *zoomAllButton;
    QLabel *srcHintLabel;
    QTimeEdit *startEdit;
    QTimeEdit *endEdit;
    QPushButton *fromStartButton;
    QPushButton *fromEndButton;
    QLabel *segLenLabel;
    QCheckBox *wholeCheck;
    QLabel *statusLabel;
    QPushButton *toPlaylistButton;
    QPushButton *transcribeButton;
    QPushButton *cancelButton;
    QPushButton *insertFileButton;
    QPushButton *insertSegmentButton;

    QMediaPlayer *player;
    OpusPlayer *opusPlayer;
    bool useOpusPlayer;

    // Прогон транскрипции и его итог: какой файл расшифрован
    // и сегменты. Пустой transcribedHref — транскрипции не было.
    // Два раннера (feat/311): точный GigaAM + быстрый tinyasr,
    // выбор — окном TranscribeEngineDialog
    VoiceTranscriptRunner *transcriptRunner=nullptr;
    TinyTranscriptRunner *transcriptTiny=nullptr;
    QString transcribedHrefValue;
    QList<VoiceTranscriptSegment> transcriptSegmentsValue;
    qint64 totalMs;

    // Отрезок задан руками (A/B/поля/пресет), а не авто-значения
    bool segTouched;

    // Конец трогали (иначе авто-подстановка длительности)
    bool endTouched;

    // Какая граница тронута последней (для нуджа)
    bool lastTouchedStart;

    bool allowInsert;
    bool allowFileInsert;
};

#endif /* _AUDIOTAGDIALOG_H_ */
