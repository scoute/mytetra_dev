#ifndef _SEMANTICSIDECARCLIENT_H_
#define _SEMANTICSIDECARCLIENT_H_

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

// Синхронный HTTP-клиент сайдкара (feat/282): токенизация и эмбеддинги
// для нативного индексатора. Вызовы блокирующие с таймаутом —
// предназначены для worker-нити (НЕ для UI-нити).
// Эндпоинты официальные, см. llama.cpp tools/server/README:
// POST /tokenize {content, add_special:false} -> {tokens:[...]},
// POST /detokenize {tokens} -> {content}, POST /v1/embeddings.

class SemanticSidecarClient : public QObject
{
    Q_OBJECT

public:

    explicit SemanticSidecarClient(QObject *parent=nullptr);
    virtual ~SemanticSidecarClient(void);

    // Базовый URL сайдкара (http://127.0.0.1:8090)
    void configure(const QString &serverUrl);

    // Жив ли сайдкар (GET /health, 200 = ok)
    bool checkHealth(QString *error=nullptr);

    // Токены текста без спецтокенов (add_special=false —
    // то же, что add_special_tokens=False в probe)
    bool tokenizeIds(const QString &text, QVector<int> &ids, QString *error=nullptr);

    // Только количество (обертка над tokenizeIds)
    int tokenCount(const QString &text, bool *ok=nullptr);

    // Обратное: токены в текст (для hard_cut чанкера)
    QString detokenize(const QVector<int> &ids, bool *ok=nullptr);

    // Backbone-вектора пачки (embd_normalize:-1, Dense применяется
    // вызывающей стороной через SemanticSearchEngine::applyDense).
    // Порядок ответов не гарантирован — сортировка по index как в probe
    bool embedTexts(const QStringList &texts, QList<QVector<float>> &vecs,
                    int dim, QString *error=nullptr);

private:

    // POST JSON с таймаутом, блокирующий. Пустой объект при отказе
    // (текст в error)
    QJsonObject postJson(const QString &path, const QJsonObject &body,
                         int timeoutMs, QString *error);

    QString m_serverUrl;

    // Общий таймаут: локалхост доли секунды, но пачка эмбеддингов
    // на 2048 контекста может думать дольше
    static const int TIMEOUT_MS=120000;
};

#endif // _SEMANTICSIDECARCLIENT_H_
