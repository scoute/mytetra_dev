#ifndef _TINYTRANSCRIPTRUNNER_H_
#define _TINYTRANSCRIPTRUNNER_H_

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include "libraries/VoiceTranscript.h"

// Быстрый контур транскрипции (feat/302): ffmpeg раскладывает аудио
// в wav 16kHz mono, tinyasr-cli считает файл целиком одним проходом.
// Чанкера нет (библиотека длинные файлы ест сама — 18.5 мин за 18с).
// Сигналы 1:1 как у VoiceTranscriptRunner: AudioFormatter цепляет
// тот же trio finished/failed/progress без разницы движка.
// Пути — env TINYASR_BIN/TINYASR_MODEL/TINYASR_VAD, иначе ai/asr/tinyasr
// рядом с бинарником программы (портабл), иначе стенд разработчика.
// Нет файлов — громкий failed, тихих пустых прогонов нет (правило feat/294).
// Отдельный процесс: GPL-3.0 tinyasr границу процесса не пересекает.

class TinyTranscriptRunner : public QObject
{
    Q_OBJECT

public:

    // Метка движка для шапки вложения (*.transcript.txt)
    static const char *ENGINE;

    explicit TinyTranscriptRunner(QObject *parent=nullptr);
    virtual ~TinyTranscriptRunner(void);

    // Есть ли чем считать: бинарь + модель + VAD на месте
    static bool isAvailable(void);

    // Запуск на аудиофайл (абсолютный путь). Повторный старт
    // во время работы игнорируется
    void start(const QString &audioPath);

    // Остановка: текущий процесс убивается, finished не приходит
    void cancel(void);

    // Идет ли прогон прямо сейчас
    bool isRunning(void) const;

    // Пути сайдкара: env выше дефолтов. Чистые для QTest
    static QString tinyBinPath(void);
    static QString tinyModelPath(void);
    static QString tinyVadPath(void);

    // Строка stdout tinyasr-cli (JSON-массив слов file_next) -> сегмент.
    // Чистая для QTest. Пустой массив/мусор -> ok=false (пропустить).
    // Границы: min start / max end слов, текст — склейка через пробел
    static bool parsePieceLine(const QByteArray &line,
                               VoiceTranscriptSegment &seg);

signals:

    // Прогресс по кускам: done/total, total всегда 0 (busy — как фаза
    // нарезки у GigaAM-раннера: сервер/движок долго молчит)
    void progress(int done, int total);

    // Готово: сегменты со временем (по одному на кусок file_next)
    void finished(const QList<VoiceTranscriptSegment> &segments);

    // Отказ: файлов нет, процесс не стартовал, движок упал, мусор
    // в stdout. FailedToStart — тоже сюда (finished при незапуске
    // не приходит, иначе вечный «Расшифровка...»)
    void failed(const QString &message);

private slots:

    // ffmpeg отработал: wav готов (или отказ) -> старт tinyasr-cli
    void onDecodeFinished(int exitCode, QProcess::ExitStatus exitStatus);

    // tinyasr-cli отработал: разбор stdout (или отказ)
    void onTinyFinished(int exitCode, QProcess::ExitStatus exitStatus);

    // Процесс не стартовал: честный failed вместо вечного ожидания
    void onProcError(QProcess::ProcessError error);

private:

    // Старт tinyasr-cli на готовом wav (вторая фаза)
    void runTiny(const QString &wavPath);

    QProcess *m_proc=nullptr;

    // Песочница: декодированный wav 16kHz mono. Член класса чтобы
    // жила весь прогон, в конце стирается деструктором
    QTemporaryDir m_tmp;
    QString m_wavPath;

    // Накопленные сегменты + необработанный хвост stdout
    QList<VoiceTranscriptSegment> m_segments;
    QByteArray m_tail;

    // Что запущено: decode | tiny (для честных текстов отказов)
    QString m_phase;

    bool m_cancelRequested=false;
};

#endif // _TINYTRANSCRIPTRUNNER_H_
