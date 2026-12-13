#ifndef _SEMANTICINDEXER_H_
#define _SEMANTICINDEXER_H_

#include <atomic>

#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

// Нативный индексатор (feat/282): полный цикл без питона.
// Живет в worker-нити (блокирующие HTTP-вызовы сайдкара!),
// диалог дергает через сигналы. Стадии по порядку:
// transcribe (кэш transcripts.sqlite рядом с индексом),
// chunk (chunks.sqlite с нуля — пул потоков по пачкам заметок,
// SQLite-запись серийно в нити индексатора),
// embed (дельта по vec IS NULL),
// audit (note_scores + audit.md рядом с индексом).
// Кэш токенизатора (/tokenize) общий на chunk+audit и между
// потоками chunk: повторные подсчеты — без HTTP вообще.
// Формат выхода 1:1 с probe (index_mytetra.py): таблицы chunks,
// transcripts, meta, note_scores — индекс, собранный пробой,
// читается поиском и наоборот. Отличие: note_scores нативного
// аудита имеет колонку junk (word-salad, 0/1); движок проверяет
// ее наличие через PRAGMA, probe-индексы без нее читаются как раньше.

class SemanticIndexer : public QObject
{
    Q_OBJECT

public:

    explicit SemanticIndexer(QObject *parent=nullptr);
    virtual ~SemanticIndexer(void);

    // Каталог базы (где mytetra.xml), путь индекса, адрес сайдкара.
    // Вызывать до moveToThread/start
    void configure(const QString &baseDir,
                   const QString &indexPath,
                   const QString &serverUrl);

    // ETA-строка из остатка мс: "45 s", "1:52", "1:02:03".
    // Чистая функция для QTest
    static QString formatEta(qint64 remainMs);

    // Минуты на units единиц при скорости unitsPerSec.
    // Скорость <=0 — считать не по чему, возврат -1. Чистая для QTest
    static double estimateMinutes(int units, double unitsPerSec);

    // Просьба остановиться: проверяется между заметками/батчами.
    // Текущий HTTP-запрос/прогон doctикивается до конца
    void cancel(void);

public slots:

    // Точка входа worker-нити: весь цикл, в конце finished(ok)
    void run(void);

signals:

    // Прогресс стадии: done/total (total=0 — количество неизвестно).
    // eta — человекочитаемый остаток ("1:52"), пусто если рано считать
    void progress(const QString &stage, int done, int total,
                  const QString &eta=QString());

    // Строка в лог диалога (уже отформатирована)
    void logLine(const QString &line);

    // Готово: ok=false — стадия упала, детали в логе
    void finished(bool ok);

private:

    struct NoteRec
    {
        QString id;
        QString title;
        QString branch;
        QString dir;
        QString file;
    };

    // Готовая нарезка одной заметки — снэпшот из пула в нить
    // индексатора (сигналы из потоков пула не шлем, только возврат)
    struct ChunkedNote
    {
        QString id;
        QString dir;
        QString title;
        QString branch;
        QStringList chunks;
        QList<int> tokens;
        QStringList warnings;
        int voiceBlocks=0;
        int voiceInlined=0;
        int voiceEmpty=0;
        bool missing=false;
        bool empty=false;
    };

    // Пачка записей + все нужное воркеру (указатели, не копии).
    // Клиент сайдкара и коннект transcripts — свои на пачку
    struct ChunkPackParam
    {
        QList<NoteRec> records;
        QString baseDir;
        QString serverUrl;
        QString transcriptsPath; // Пусто если кэша расшифровок нет
        QHash<QString, QVector<int>> *tokCache=nullptr;
        QMutex *tokMutex=nullptr;
        std::atomic<bool> *cancel=nullptr;
        std::atomic<int> *done=nullptr;
    };

    // Нарезка пачки (чистая функция потока пула): файл, кирпичики,
    // расшифровки, чанкер. Частичный возврат при cancel — норма
    static QList<ChunkedNote> chunkPack(ChunkPackParam param);

    // Обход mytetra.xml: открытые записи с путем ветки.
    // Шифрованные ветки/записи отсекаются целиком (как в probe)
    QList<NoteRec> walkXml(bool *ok, int *skippedCrypt=nullptr);

    // Стадии; ложь — отказ (причина уже в логе), дальше не идем.
    // chunk/audit делят кэш токенизатора всего прогона
    bool runTranscribe(void);
    bool runChunk(QHash<QString, QVector<int>> *tokCache, QMutex *tokMutex);
    bool runEmbed(void);
    bool runAudit(QHash<QString, QVector<int>> *tokCache, QMutex *tokMutex);

    // Веса Dense (raw float32 LE рядом с индексом, как у движка).
    // Ложь если файлов нет или размер не DIMxDIM+DIM
    bool loadDenseWeights(QVector<float> &matW, QVector<float> &vecB);

    QString m_baseDir;
    QString m_indexPath;
    QString m_serverUrl;
    std::atomic<bool> m_cancel{false};

    // Калибровка с прошлого прогона (meta индекса, feat/304):
    // чанков/с, чанков на заметку, секунд на аудиофайл.
    // <0 — данных нет, берутся пессимистичные дефолты с пометкой
    // "грубая оценка" в логе
    double m_calCps=-1.0;
    double m_calCpn=-1.0;
    double m_calSps=-1.0;
    // Замерено в этом прогоне (пишется в meta в конце embed)
    double m_runCps=-1.0;
    double m_runSps=-1.0;

    void readCalibration(void);
    void writeCalibration(void);

    // Строки предварительной оценки (notes/audio уже известны):
    // чанки/минуты/embed + минуты на 1000 заметок + аудио
    QString estimateText(int notes, int audioFiles) const;
};

#endif // _SEMANTICINDEXER_H_
