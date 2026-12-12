#ifndef _SEMANTICCHUNKER_H_
#define _SEMANTICCHUNKER_H_

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

class QMutex;

// Нативный чанкер (feat/282): порт kasya-probe/index_mytetra.py
// (BlockExtractor + Chunker) на Qt. Бюджеты и правила 1:1 с пробой:
// побайтовая идентичность чанков не требуется (индекс строится
// с нуля), требуется то же качество нарезки.
// Подсчет токенов — через интерфейс SemanticTokenizer: в проде
// серверный (/tokenize сайдкара), в QTest — детерминированный стаб.

// Один текстовый кирпичик из HTML заметки
struct SemanticTextBlock
{
    QString kind; // "text" | "code"
    QString text;
};


// Результат нарезки одной заметки
struct SemanticChunkResult
{
    QStringList chunks;
    QStringList warnings;
};


// Счетчик токенов: encode/decode для hard_cut, count для бюджетов
class SemanticTokenizer
{

public:

    virtual ~SemanticTokenizer(void) {}
    virtual QVector<int> encode(const QString &text, bool *ok=nullptr)=0;
    virtual QString decode(const QVector<int> &ids, bool *ok=nullptr)=0;

    // Количество токенов (обертка над encode)
    int count(const QString &text, bool *ok=nullptr);
};


// Серверный токенизатор: /tokenize + /detokenize сайдкара.
// Счетчик кэширует точные строки: одинаковые кирпичики
// в разных заметках считаются один раз.
// sharedCache/sharedMutex — общий кэш на весь прогон (chunk+audit,
// в chunk — между потоками пула). Без них — приватный кэш как раньше.
// HTTP-запрос выполняется ВНЕ мьютекса, под ним только lookup+insert,
// так что потоки ждут друг друга только на хеш-таблице, а не на сети
class ServerSemanticTokenizer : public SemanticTokenizer
{

public:

    explicit ServerSemanticTokenizer(class SemanticSidecarClient *client,
                                        QHash<QString, QVector<int>> *sharedCache=nullptr,
                                        QMutex *sharedMutex=nullptr);

    QVector<int> encode(const QString &text, bool *ok=nullptr) override;
    QString decode(const QVector<int> &ids, bool *ok=nullptr) override;

private:

    class SemanticSidecarClient *m_client;
    QHash<QString, QVector<int>> m_cache;
    QHash<QString, QVector<int>> *m_shared;
    QMutex *m_sharedMutex;
};


class SemanticChunker
{

public:

    // Бюджеты в ТОКЕНАХ — те же, что в probe
    static const int HARD_BUDGET=1800;
    static const int TARGET_SIZE=450;
    static const int OVERLAP_BLOCKS=1;
    static const int MAX_CHUNKS_PER_NOTE=200;
    static const int SENT_OVERLAP_TOK=50;

    // Мусорные кирпичики: отсеиваются до эмбеддинга
    static bool isGarbage(const QString &text);

    // Лексическое разнообразие: уникальные слова / все слова.
    // Генераторный word-salad почти не повторяется (TTR ~1.0),
    // живой текст переиспользует слова. -1 если слов мало (<20).
    // Чистая метрика для аудита (порог word-salad — там же)
    static double typeTokenRatio(const QString &text);

    // HTML заметки -> кирпичики. Строгий QXmlStreamReader +
    // предзамена HTML-сущностей; битый HTML — фолбэк одним
    // текстовым кирпичиком без тегов (не молча: варнинг в warnings)
    static QList<SemanticTextBlock> extractBlocks(const QString &html,
                                                 QStringList *warnings=nullptr);

    // Нарезка одной заметки. prefix = "заголовок\nветка" — тот же,
    // что в probe (заголовок+ветка подтягивают чанки друг к другу)
    static SemanticChunkResult chunkNote(const QString &title,
                                         const QString &branch,
                                         const QList<SemanticTextBlock> &blocks,
                                         SemanticTokenizer &tok);
};

#endif // _SEMANTICCHUNKER_H_
