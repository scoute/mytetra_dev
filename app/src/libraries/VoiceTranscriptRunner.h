#ifndef _VOICETRANSCRIPTRUNNER_H_
#define _VOICETRANSCRIPTRUNNER_H_

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QTimer>

#include "libraries/VoiceTranscript.h"

// Прогон транскрипции (feat/281): chunk_audio.sh режет по тишине,
// sherpa-onnx-offline считает все куски за один запуск (feat/316:
// один прогрев модели вместо перезапуска процесса на кусок).
// Всё локально (Qt-only, внешних зависимостей сверх Qt нет —
// правило Qt-only цело), UI не блокируется: шаги идут
// по finished-процесса, отмена убивает текущий процесс.
// Пути — env GIGAAM_CHUNKER/GIGAAM_BIN/GIGAAM_MODEL/GIGAAM_TOKENS,
// иначе пак (ai/asr рядом с бинарником — даблклик без .bat),
// иначе дефолты probe-стенда. sh для чанкера — env TRANSCRIBE_SH,
// иначе boxed toolbox/sh.exe из пака, иначе системный sh.

class VoiceTranscriptRunner : public QObject
{
    Q_OBJECT

public:

    // Метка движка для шапки вложения (*.transcript.txt)
    static const char *ENGINE;

    explicit VoiceTranscriptRunner(QObject *parent=nullptr);
    virtual ~VoiceTranscriptRunner(void);

    // Запуск на аудиофайл (абсолютный путь). Повторный старт
    // во время работы игнорируется
    void start(const QString &audioPath);

    // Остановка: текущий процесс убивается, finished не приходит
    void cancel(void);

    // Идет ли прогон прямо сейчас
    bool isRunning(void) const;

    // Есть ли чем считать: чанкер + бинарь + модель + токены на месте
    // (env/пак/стенд — те же пути что ниже). Чистая для QTest
    static bool isAvailable(void);

    // Строка stdout sherpa -> текст ("text" из {"text": "..."}).
    // Пустота/мусор — false, вызывающий роняет прогон с номером
    // куска (та же строгость что раньше, feat/316). Чистая для QTest
    static bool parseSherpaLine(const QString &line, QString &text);

    // Оценка готовых кусков по времени (feat/317): elapsed/expected
    // в куски, потолок total-1 (100% только по finished — иначе
    // QProgressDialog с autoClose закроется раньше времени).
    // Чистая для QTest
    static int estimateDone(double elapsedSec, double expectedSec, int total);

    // Пути сайдкаров: env выше дефолтов. Чистые для QTest
    static QString chunkerPath(void);
    static QString sherpaPath(void);
    static QString modelPath(void);
    static QString tokensPath(void);

signals:

    // Прогресс по кускам: done/total (total известен после нарезки,
    // до нее total=0)
    void progress(int done, int total);

    // Готово: сегменты со временем (границы из cuts.log чанкера)
    void finished(const QList<VoiceTranscriptSegment> &segments);

    // Отказ: бинаря/модели нет, процесс не стартовал, чанкер упал,
    // в файле нет звука. Нестарты (FailedToStart: .sh без баша под
    // Windows/Wine) тоже сюда — иначе вечный «Расшифровка...»,
    // т. к. finished при незапуске не приходит
    void failed(const QString &message);

private slots:

    void onChunkerFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onSherpaFinished(int exitCode, QProcess::ExitStatus exitStatus);

    // Тик ETA во время длинного прогона (feat/317): оценка по времени
    // вместо тишины — sherpa стриминг-прогресса не дает
    void onProgressTick(void);

    // Процесс не стартовал: честный failed вместо вечного ожидания.
    // Остальные ошибки (краш после старта) разбирают finished-обработчики
    void onProcError(QProcess::ProcessError error);

private:

    // Все куски в sherpa одним запуском, или finished если их нет.
    // Потоки — те же min(8, ideal) что у tiny: рывки были не от
    // потоков, а от перезапуска процесса с прогревом модели на кусок
    // (замер feat/316: 1.45 сек прогрева на запуск, ~60 сек на файле)
    void runAllChunks(void);

    // Строка cuts.log -> секунды (комментарии #... пропускаются)
    bool readCuts(const QString &cutsFileName);

    QProcess *m_proc=nullptr;

    // Временная песочница чанкера (_norm.wav + p_*.wav + cuts.log).
    // Член класса чтобы жила весь прогон, в конце cancel/finish
    // стирается деструктором
    QTemporaryDir m_tmp;

    QString m_audioPath;

    // Куски на транскрипцию и накопленные сегменты
    QStringList m_chunks;
    QList<qint64> m_cutStarts;
    QList<qint64> m_cutEnds;
    QList<VoiceTranscriptSegment> m_segments;

    // ETA-тикер длинного прогона (feat/317): часы + интервал,
    // последнее показанное (чтобы не спамить), ожидание в секундах
    QTimer m_tick;
    QElapsedTimer m_clock;
    int m_lastTickDone=0;
    double m_expectedSec=0.0;

    bool m_cancelRequested=false;
};

#endif // _VOICETRANSCRIPTRUNNER_H_
