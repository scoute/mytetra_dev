// Прототип семантического поиска (feat/280): движок на Qt.
// Сайдкар (llama-server, см. /media/user/m2data/kasya-probe) считает
// backbone-вектор, Dense-голова (Wx+b) и норма применяются здесь:
// 768-мерный matvec, внешних зависимостей сверх Qt нет (правило Qt-only цело).

#ifndef _SEMANTICSEARCHENGINE_H_
#define _SEMANTICSEARCHENGINE_H_

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>


// Один хит выдачи: лучшая заметка с лучшим ее чанком
struct SemanticHit
{
    QString noteId;
    QString title;
    QString branch;
    QStringList branchPath;
    float score=-1.0f;
    QString snippet;
    int chunkPos=-1;
};


class QNetworkAccessManager;


class SemanticSearchEngine : public QObject
{
    Q_OBJECT

public:

    // Размерность вектора Каси
    static const int DIM=768;

    // Промпт запроса обязан совпадать с индексацией (см. kasya-probe):
    // документы индексировались без промпта, запрос с инструкцией.
    // Смена промпта требует полной переиндексации (вектора несовместимы)
    static const char *QUERY_PROMPT;

    explicit SemanticSearchEngine(QObject *parent=nullptr);
    virtual ~SemanticSearchEngine(void);

    // Пути: индекс chunks.sqlite, веса Dense (raw f32 LE), адрес сайдкара.
    // Dense грузится сразу: fail fast, а не в середине первого поиска
    bool configure(const QString &indexPath,
                   const QString &denseWPath,
                   const QString &denseBPath,
                   const QString &serverUrl);
    bool isReady(void) const;
    QString errorString(void) const;

    // Поиск: topK заметок (группировка по note_id, скор = max по чанкам).
    // Пустой вектор при недоступном сайдкаре или битом индексе
    QVector<SemanticHit> search(const QString &query, int topK=20);

    // Сколько заметок-пустышек (word-salad, junk=1) выкинуто из последней
    // выдачи. By-words их находит как раньше, Meaning — молча пропускает

    // Дефолтные пути прототипа: индекс рядом с mytetra.xml (боевой вариант),
    // переопределение через окружение чтобы не класть кэш в чужую базу.
    // Веса Dense лежат рядом с индексом (пишет probe-экспорт)
    static QString defaultIndexPath(void);
    static QString defaultServerUrl(void);
    static QString defaultProbeDir(void);

    // Запуск llama-server (Kasya) отдельным процессом: на Windows
    // дочерняя консольная программа получает собственное окно
    // терминала (родитель — GUI без консоли), на Linux висит
    // detached без терминала. Аргументы — те же, что в
    // start-embed.bat/.sh портабла. Бинарь и модель ищутся
    // в defaultProbeDir() (упакованный ai/embed рядом с бинарником
    // или env SEMSIDE_PROBE): kasya.gguf / kasya-q4.gguf / kasya-q8_0.gguf
    static bool embedServerLaunchable(QString *binaryPath=nullptr,
                                      QString *modelPath=nullptr,
                                      QString *dirPath=nullptr);
    static bool startEmbedServer(const QString &serverUrl,
                                 QString *error=nullptr);

    // Автостарт сервера векторизации при запуске программы
    // (feat/333): env SEMSIDE_AUTOSTART=0 отключает, иначе включен
    static bool embedAutostartEnabled(void);

    // Чистая математика для QTest: Dense + норма отдельно от сети
    static QVector<float> applyDense(const QVector<float> &raw,
                                     const QVector<float> &matW,
                                     const QVector<float> &vecB);
    static float cosineScore(const float *a, const float *b, int dim);

    int lastExcludedJunk(void) const { return m_lastExcludedJunk; }

private:

    // Вектор запроса через сайдкар; пустой при ошибке (текст в m_error)
    QVector<float> embedQuery(const QString &query);

    bool loadDense(const QString &wPath, const QString &bPath);

    QString m_indexPath;
    QString m_serverUrl;
    QVector<float> m_matW; // DIM x DIM, построчно
    QVector<float> m_vecB; // DIM
    bool m_ready=false;
    QString m_error;
    int m_lastExcludedJunk=0;

    QNetworkAccessManager *m_net=nullptr;
};

#endif // _SEMANTICSEARCHENGINE_H_
