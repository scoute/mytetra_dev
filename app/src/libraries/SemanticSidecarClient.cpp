// Синхронный HTTP-клиент сайдкара (feat/282): только для worker-нити.

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include "libraries/SemanticSidecarClient.h"


SemanticSidecarClient::SemanticSidecarClient(QObject *parent) : QObject(parent)
{
}


SemanticSidecarClient::~SemanticSidecarClient(void)
{
}


void SemanticSidecarClient::configure(const QString &serverUrl)
{
    m_serverUrl=serverUrl;
}


QJsonObject SemanticSidecarClient::postJson(const QString &path, const QJsonObject &body,
                                            int timeoutMs, QString *error)
{
    QJsonObject empty;

    if(m_serverUrl.isEmpty())
    {
        if(error!=nullptr)
            *error=tr("Embeddings URL is not set");
        return empty;
    }

    QNetworkAccessManager net;
    QNetworkRequest req(QUrl(m_serverUrl+path));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QNetworkReply *reply=net.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

    // Кап ответа сайдкара в момент загрузки (fix/420): локальный
    // сервер может вернуть что угодно, readAll() без капа ел память
    QObject::connect(reply, &QNetworkReply::downloadProgress,
                     reply, [reply](qint64 bytesReceived, qint64) {
        if(bytesReceived>64*1024*1024)
            reply->abort();
    });

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();

    if(!timer.isActive())
    {
        reply->abort();
        reply->deleteLater();
        if(error!=nullptr)
            *error=tr("Embeddings timeout: %1").arg(m_serverUrl+path);
        return empty;
    }
    timer.stop();

    QByteArray data=reply->readAll();
    bool netOk=(reply->error()==QNetworkReply::NoError);
    QString netError=reply->errorString();
    reply->deleteLater();

    if(!netOk)
    {
        if(error!=nullptr)
            *error=tr("Embeddings request failed: %1").arg(netError);
        return empty;
    }

    QJsonDocument doc=QJsonDocument::fromJson(data);
    if(!doc.isObject())
    {
        if(error!=nullptr)
            *error=tr("Embeddings returned bad JSON");
        return empty;
    }

    return doc.object();
}


bool SemanticSidecarClient::checkHealth(QString *error)
{
    if(m_serverUrl.isEmpty())
    {
        if(error!=nullptr)
            *error=tr("Embeddings URL is not set");
        return false;
    }

    QNetworkAccessManager net;
    QNetworkReply *reply=net.get(QNetworkRequest(QUrl(m_serverUrl+"/health")));

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(10000);
    loop.exec();

    if(!timer.isActive())
    {
        reply->abort();
        reply->deleteLater();
        if(error!=nullptr)
            *error=tr("Embeddings timeout: %1").arg(m_serverUrl);
        return false;
    }
    timer.stop();

    bool ok=(reply->error()==QNetworkReply::NoError);
    if(!ok && error!=nullptr)
        *error=reply->errorString();
    reply->deleteLater();
    return ok;
}


bool SemanticSidecarClient::tokenizeIds(const QString &text, QVector<int> &ids, QString *error)
{
    QJsonObject body;
    body["content"]=text;
    body["add_special"]=false; // Без BOS: как add_special_tokens=False в probe

    QJsonObject answer=postJson("/tokenize", body, TIMEOUT_MS, error);
    if(answer.isEmpty())
        return false;

    QJsonArray arr=answer["tokens"].toArray();
    ids.resize(arr.size());
    for(int i=0; i<arr.size(); i++)
        ids[i]=arr[i].toInt();
    return true;
}


int SemanticSidecarClient::tokenCount(const QString &text, bool *ok)
{
    QVector<int> ids;
    QString error;
    bool good=tokenizeIds(text, ids, &error);

    if(ok!=nullptr)
        *ok=good;

    return good ? ids.size() : -1;
}


QString SemanticSidecarClient::detokenize(const QVector<int> &ids, bool *ok)
{
    QJsonObject body;
    QJsonArray arr;
    for(int id : ids)
        arr.append(id);
    body["tokens"]=arr;

    QString error;
    QJsonObject answer=postJson("/detokenize", body, TIMEOUT_MS, &error);

    if(ok!=nullptr)
        *ok=!answer.isEmpty();

    return answer.isEmpty() ? QString() : answer["content"].toString();
}


bool SemanticSidecarClient::embedTexts(const QStringList &texts, QList<QVector<float>> &vecs,
                                       int dim, QString *error)
{
    QJsonObject body;
    body["input"]=QJsonArray::fromStringList(texts);
    body["embd_normalize"]=-1; // Backbone без нормы: Dense применяется здесь

    QJsonObject answer=postJson("/v1/embeddings", body, TIMEOUT_MS, error);
    if(answer.isEmpty())
        return false;

    // Порядок ответов не гарантирован: сортировка по index как в probe
    QJsonArray arr=answer["data"].toArray();
    QList<QJsonObject> sorted;
    for(const QJsonValue &v : arr)
        sorted << v.toObject();
    std::sort(sorted.begin(), sorted.end(),
              [](const QJsonObject &a, const QJsonObject &b)
              { return a["index"].toInt()<b["index"].toInt(); });

    if(sorted.size()!=texts.size())
    {
        if(error!=nullptr)
            *error=tr("Embeddings returned %1 embeddings for %2 texts")
                   .arg(sorted.size()).arg(texts.size());
        return false;
    }

    vecs.clear();
    for(const QJsonObject &o : sorted)
    {
        QJsonArray emb=o["embedding"].toArray();
        if(emb.size()!=dim)
        {
            if(error!=nullptr)
                *error=tr("Bad embedding size: %1 (need %2)").arg(emb.size()).arg(dim);
            return false;
        }
        QVector<float> v(dim);
        for(int i=0; i<dim; i++)
            v[i]=static_cast<float>(emb[i].toDouble());
        vecs << v;
    }
    return true;
}
