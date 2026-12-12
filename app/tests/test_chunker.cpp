// Нативный чанкер (feat/282): экстрактор блоков и бюджеты.
// Стаб-токенизатор вместо сайдкара: 1 символ = 1 токен
// (encode через UCS-4, decode обратно) — детерминирован,
// логика бюджетов проверяется без сети.
#include <QtTest>

#include "libraries/SemanticChunker.h"
#include "libraries/SemanticSidecarClient.h"

#include <QHash>
#include <QMutex>


// Детерминированный счетчик для тестов: токен = кодпоинт
class StubTokenizer : public SemanticTokenizer
{
public:

    QVector<int> encode(const QString &text, bool *ok=nullptr) override
    {
        if(ok!=nullptr)
            *ok=true;
        QVector<int> ids;
        for(uint c : text.toUcs4())
            ids << static_cast<int>(c);
        return ids;
    }

    QString decode(const QVector<int> &ids, bool *ok=nullptr) override
    {
        if(ok!=nullptr)
            *ok=true;
        QVector<uint> u;
        for(int c : ids)
            u << static_cast<uint>(c);
        return QString::fromUcs4(u.constData(), u.size());
    }
};


class TestChunker : public QObject
{
    Q_OBJECT

private slots:

    // Мусор: короткие и небуквенные кирпичики отсеиваются
    void garbage(void)
    {
        QVERIFY(SemanticChunker::isGarbage(QString()));
        QVERIFY(SemanticChunker::isGarbage(QStringLiteral("abc")));
        QVERIFY(SemanticChunker::isGarbage(QStringLiteral("... --- ... 12345")));
        QVERIFY(!SemanticChunker::isGarbage(QStringLiteral("Нормальный текст заметки")));
    }

    // Абзацы и заголовки — отдельными кирпичиками, мусор выкидывается
    void extractParagraphs(void)
    {
        StubTokenizer tok;
        Q_UNUSED(tok);
        QString html=QStringLiteral("<html><body><p>Первый абзац про кота.</p>"
                                    "<h1>Заголовок раздела</h1>"
                                    "<p>Второй абзац про собаку.</p></body></html>");
        QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(html);
        QCOMPARE(blocks.size(), 3);
        QCOMPARE(blocks[0].text, QStringLiteral("Первый абзац про кота."));
        QCOMPARE(blocks[1].text, QStringLiteral("Заголовок раздела"));
        QCOMPARE(blocks[2].kind, QStringLiteral("text"));
    }

    // Style/script режутся, br дает перенос, img — плейсхолдер с alt
    void extractDecorations(void)
    {
        QString html=QStringLiteral("<html><head><style>p{color:red}</style></head><body>"
                                    "<p>Строка<br/>разрыв.</p>"
                                    "<p><img alt=\"кот\"/></p>"
                                    "<p><img/></p></body></html>");
        QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(html);
        QCOMPARE(blocks.size(), 3);
        QVERIFY(blocks[0].text.contains("\n"));
        QCOMPARE(blocks[1].text, QStringLiteral("[изображение: кот]"));
        QCOMPARE(blocks[2].text, QStringLiteral("[изображение]"));
    }

    // Пустой якорь аудио -> имя файла; обычная пустая ссылка дропается
    void extractAudioLink(void)
    {
        QString html=QStringLiteral("<html><body>"
                                    "<p><a href=\"voicenote://song.mp3\"></a></p>"
                                    "<p><a href=\"https://example.com/x\"></a></p>"
                                    "<p><a href=\"voicenote://song.mp3\">слушать</a></p>"
                                    "</body></html>");
        QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(html);
        QCOMPARE(blocks.size(), 2);
        QVERIFY(blocks[0].text.contains(QStringLiteral("[аудио: song.mp3]")));
        QCOMPARE(blocks[1].text, QStringLiteral("слушать"));
    }

    // Таблица: шапка повторяется в каждой строке
    void extractTable(void)
    {
        QString html=QStringLiteral("<html><body><table>"
                                    "<tr><th>Имя</th><th>Возраст</th></tr>"
                                    "<tr><td>Кот</td><td>5</td></tr>"
                                    "<tr><td>Пес</td><td>7</td></tr>"
                                    "</table></body></html>");
        QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(html);
        QCOMPARE(blocks.size(), 2);
        QVERIFY(blocks[0].text.startsWith(QStringLiteral("Имя | Возраст ||")));
        QVERIFY(blocks[0].text.contains(QStringLiteral("Кот")));
    }

    // Дубли атрибутов (строгий XML на них падает): ретрай-пас
    // выкидывает повторы, кирпичики целы, не плоский фолбэк
    void extractDuplicateAttrs(void)
    {
        QString html=QStringLiteral("<html><body>"
                                    "<p style=\"a\" style=\"b\">Текст с дублем.</p>"
                                    "</body></html>");
        QStringList warnings;
        QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(html, &warnings);
        QCOMPARE(blocks.size(), 1);
        QCOMPARE(blocks[0].text, QStringLiteral("Текст с дублем."));
        QVERIFY(warnings.isEmpty());
    }

    // Битый HTML не роняет экстрактор: фолбэк плоским текстом
    void extractBrokenHtml(void)
    {
        QStringList warnings;
        QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(
            QStringLiteral("<p>Незакрытый абзац <b>и мусор &nbsp; вокруг"),
            &warnings);
        QVERIFY(!blocks.isEmpty());
        QVERIFY(!warnings.isEmpty());
        QVERIFY(blocks[0].text.contains(QStringLiteral("Незакрытый")));
    }

    // Чанк влезает в бюджеты: префикс + тело <= HARD, целевой ~TARGET
    void chunkBudgets(void)
    {
        StubTokenizer tok;
        QList<SemanticTextBlock> blocks;
        for(int i=0; i<10; i++)
        {
            SemanticTextBlock b;
            b.kind=QStringLiteral("text");
            b.text=QString(200, QChar('a'+i))+QStringLiteral(" слово %1 конец.").arg(i);
            blocks << b;
        }
        SemanticChunkResult r=SemanticChunker::chunkNote(QStringLiteral("Заметка"),
                                                        QStringLiteral("Ветка"),
                                                        blocks, tok);
        QVERIFY(!r.chunks.isEmpty());
        for(const QString &c : r.chunks)
        {
            QVERIFY(tok.count(c)<=SemanticChunker::HARD_BUDGET);
            QVERIFY(c.startsWith(QStringLiteral("Заметка\nВетка\n\n")));
        }
    }

    // Дублей нет: одинаковые кирпичики идут в индекс один раз.
    // Дубли ловятся между чанками (как в probe): длинные повторы —
    // каждый своим чанком, в индекс уходит первый
    void chunkDedup(void)
    {
        StubTokenizer tok;
        QList<SemanticTextBlock> blocks;
        for(int i=0; i<5; i++)
        {
            SemanticTextBlock b;
            b.kind=QStringLiteral("text");
            b.text=QStringLiteral("Одинаковый текст кирпичика про кота. ")+QString(500, QChar('x'));
            blocks << b;
        }
        SemanticChunkResult r=SemanticChunker::chunkNote(QStringLiteral("T"),
                                                        QString(), blocks, tok);
        QCOMPARE(r.chunks.size(), 1);
        QVERIFY(!r.warnings.isEmpty()); // про дубли честно сказано
    }

    // Стена текста режется по предложениям, каждый кусок в бюджете
    void chunkLongBlock(void)
    {
        StubTokenizer tok;
        QString wall;
        for(int i=0; i<60; i++)
            wall+=QStringLiteral("Предложение номер %1 про здоровье сердца. ").arg(i);
        QList<SemanticTextBlock> blocks;
        SemanticTextBlock b;
        b.kind=QStringLiteral("text");
        b.text=wall;
        blocks << b;
        SemanticChunkResult r=SemanticChunker::chunkNote(QStringLiteral("Лекция"),
                                                        QString(), blocks, tok);
        QVERIFY(r.chunks.size()>1);
        for(const QString &c : r.chunks)
            QVERIFY(tok.count(c)<=SemanticChunker::HARD_BUDGET);
    }

    // TTR: живой текст переиспользует слова, генератор — почти нет.
    // Мало слов — метрика неприменима (-1)
    void typeTokenRatio(void)
    {
        QVERIFY(SemanticChunker::typeTokenRatio(QStringLiteral("кот"))<0);
        double natural=SemanticChunker::typeTokenRatio(
            QStringLiteral("Кот пошёл к коту, и кот кота нашёл. "
                           "Кот и кот гуляли вместе, кот кота не обижал. "
                           "А потом пришёл другой кот и всё котам рассказал."));
        QVERIFY(natural>0 && natural<0.85);
        QString salad;
        for(int i=0; i<60; i++)
            salad+=QStringLiteral("термин%1%2 ").arg(QChar('а'+i/26)).arg(QChar('а'+i%26));
        double gen=SemanticChunker::typeTokenRatio(salad);
        QVERIFY(gen>0.85);
    }

    // Общий кэш: второй экземпляр читает без клиента (без HTTP),
    // мимо кэша без клиента — неуспех и кэш не портит
    void sharedCache(void)
    {
        QHash<QString, QVector<int>> cache;
        QMutex mutex;
        QVector<int> want;
        want << 1 << 2 << 3;
        cache.insert(QStringLiteral("привет"), want);
        ServerSemanticTokenizer a(nullptr, &cache, &mutex);
        ServerSemanticTokenizer b(nullptr, &cache, &mutex);
        bool ok=false;
        QCOMPARE(a.encode(QStringLiteral("привет"), &ok), want);
        QVERIFY(ok);
        QVERIFY(b.encode(QStringLiteral("новое"), &ok).isEmpty());
        QVERIFY(!ok);
        QVERIFY(!cache.contains(QStringLiteral("новое")));
    }

    // Простыня режется лимитом 200 с варнингом
    void chunkCap(void)
    {
        StubTokenizer tok;
        QList<SemanticTextBlock> blocks;
        for(int i=0; i<250; i++)
        {
            SemanticTextBlock b;
            b.kind=QStringLiteral("text");
            b.text=QStringLiteral("Уникальный кирпичик %1 ").arg(i)+QString(150, QChar('x'));
            blocks << b;
        }
        SemanticChunkResult r=SemanticChunker::chunkNote(QStringLiteral("Простыня"),
                                                        QString(), blocks, tok);
        QCOMPARE(r.chunks.size(), SemanticChunker::MAX_CHUNKS_PER_NOTE);
        QVERIFY(!r.warnings.isEmpty());
    }
};

QTEST_MAIN(TestChunker)

#include "test_chunker.moc"
