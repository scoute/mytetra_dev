// Прототип семантического поиска (feat/280): движок на Qt.
// Комментарии по шагам см. в kasya-probe/index_mytetra.py (чанкинг)
// и ask_mytetra.py (эталонный top-k на numpy).

#include <QtMath>
#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSet>
#include <QUrl>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>
#include <QtDebug>

#include "SemanticSearchEngine.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"


const char *SemanticSearchEngine::QUERY_PROMPT="Instruct: Given a query, retrieve relevant passages\nQuery: ";


SemanticSearchEngine::SemanticSearchEngine(QObject *parent) : QObject(parent)
{
    m_net=new QNetworkAccessManager(this);
}


SemanticSearchEngine::~SemanticSearchEngine(void)
{
}


// Прототипные дефолты: рядом с базой, переопределяются окружением.
// В боевом виде уйдут в настройки (сейчас ключ конфига не трогаем:
// новый ключ EditorConfig тянет версионирование get_parameter_table_N)
QString SemanticSearchEngine::defaultIndexPath(void)
{
    QString envPath=qEnvironmentVariable("SEMSIDE_INDEX");
    if(!envPath.isEmpty())
        return envPath;

    QString tetradir=AppContext::instance().appConfig()->storageSection()->get_tetradir();
    return QDir(tetradir).filePath("chunks.sqlite");
}


QString SemanticSearchEngine::defaultServerUrl(void)
{
    return qEnvironmentVariable("SEMSIDE_URL", "http://127.0.0.1:8090");
}


QString SemanticSearchEngine::defaultProbeDir(void)
{
    // Каталог AI-пака (индексация): env выше всего; дальше пак
    // (ai/embed рядом с бинарником — даблклик без .bat); иначе
    // стенд разработчика
    const QString env=qEnvironmentVariable("SEMSIDE_PROBE");
    if(!env.isEmpty())
        return env;
    const QString packed=QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("ai/embed"));
    if(QFileInfo::exists(packed))
        return packed;
    return QStringLiteral("/media/user/m2data/kasya-probe");
}


// Есть ли в probe-каталоге бинарь llama-server и модель Каси.
// Имена те же, что кладет портабл (kasya.gguf унифицировано
// в build_portable_windows_native.sh), плюс квантованные
// имена dev-стенда
bool SemanticSearchEngine::embedServerLaunchable(QString *binaryPath,
                                                  QString *modelPath,
                                                  QString *dirPath)
{
    const QString dir=defaultProbeDir();

    QString binary;
#ifdef Q_OS_WIN
    const QStringList binaries=QStringList()
        << QStringLiteral("llama-server.exe")
        << QStringLiteral("llama-server");
#else
    const QStringList binaries=QStringList()
        << QStringLiteral("llama-server");
#endif
    for(const QString &name : binaries)
    {
        const QString candidate=QDir(dir).filePath(name);
        if(QFileInfo::exists(candidate))
        {
            binary=candidate;
            break;
        }
    }

    QString model;
    const QStringList models=QStringList()
        << QStringLiteral("kasya.gguf")
        << QStringLiteral("kasya-q4.gguf")
        << QStringLiteral("kasya-q8_0.gguf")
        << QStringLiteral("kasya-f16.gguf");
    for(const QString &name : models)
    {
        const QString candidate=QDir(dir).filePath(name);
        if(QFileInfo::exists(candidate))
        {
            model=candidate;
            break;
        }
    }

    if(binaryPath!=nullptr)
        *binaryPath=binary;
    if(modelPath!=nullptr)
        *modelPath=model;
    if(dirPath!=nullptr)
        *dirPath=dir;

    return !binary.isEmpty() && !model.isEmpty();
}


// Запуск сервера векторизации detached-процессом (feat/333).
// Порт — из serverUrl (defaultServerUrl), аргументы как в
// start-embed.bat портабла. Ошибка — только про отсутствующий
// пак: занятый порт проявится сам (health так и не ответит)
bool SemanticSearchEngine::startEmbedServer(const QString &serverUrl,
                                            QString *error)
{
    QString binary, model, dir;
    if(!embedServerLaunchable(&binary, &model, &dir))
    {
        if(error!=nullptr)
            *error=tr("Embeddings server not found in %1 "
                      "(need llama-server and kasya GGUF)").arg(dir);
        return false;
    }

    const int port=QUrl(serverUrl).port(8090);

    QStringList args;
    args << QStringLiteral("-m") << model
         << QStringLiteral("--embeddings")
         << QStringLiteral("--pooling") << QStringLiteral("mean")
         << QStringLiteral("-c") << QStringLiteral("2048")
         << QStringLiteral("-ub") << QStringLiteral("2048")
         << QStringLiteral("--host") << QStringLiteral("127.0.0.1")
         << QStringLiteral("--port") << QString::number(port);

    const bool started=QProcess::startDetached(binary, args, dir);
    if(!started && error!=nullptr)
        *error=tr("Cannot start embeddings server: %1").arg(binary);
    return started;
}


bool SemanticSearchEngine::embedAutostartEnabled(void)
{
    return qEnvironmentVariable("SEMSIDE_AUTOSTART", "1")!=QStringLiteral("0");
}


bool SemanticSearchEngine::configure(const QString &indexPath,
                                     const QString &denseWPath,
                                     const QString &denseBPath,
                                     const QString &serverUrl)
{
    m_ready=false;
    m_error.clear();

    if(!QFile::exists(indexPath))
    {
        m_error=tr("Index file not found: %1").arg(indexPath);
        return false;
    }

    m_indexPath=indexPath;
    m_serverUrl=serverUrl;

    if(!loadDense(denseWPath, denseBPath))
        return false;

    m_ready=true;
    return true;
}


bool SemanticSearchEngine::isReady(void) const
{
    return m_ready;
}


QString SemanticSearchEngine::errorString(void) const
{
    return m_error;
}


bool SemanticSearchEngine::loadDense(const QString &wPath, const QString &bPath)
{
    QFile wFile(wPath);
    QFile bFile(bPath);

    if(!wFile.open(QIODevice::ReadOnly))
    {
        m_error=tr("Dense weights not found: %1").arg(wPath);
        return false;
    }
    if(!bFile.open(QIODevice::ReadOnly))
    {
        m_error=tr("Dense bias not found: %1").arg(bPath);
        return false;
    }

    QByteArray wData=wFile.readAll();
    QByteArray bData=bFile.readAll();

    // Формат probe-экспорта: raw float32 LE без заголовка
    if(wData.size()!=DIM*DIM*4 || bData.size()!=DIM*4)
    {
        m_error=tr("Bad Dense weights size (need %1x%1 float32 + %1 float32)").arg(DIM);
        return false;
    }

    m_matW.resize(DIM*DIM);
    memcpy(m_matW.data(), wData.constData(), wData.size());
    m_vecB.resize(DIM);
    memcpy(m_vecB.data(), bData.constData(), bData.size());

    return true;
}


QVector<float> SemanticSearchEngine::applyDense(const QVector<float> &raw,
                                               const QVector<float> &matW,
                                               const QVector<float> &vecB)
{
    QVector<float> out(DIM, 0.0f);

    for(int i=0; i<DIM; i++)
    {
        // y = Wx + b, матрица построчная
        double sum=vecB[i];
        const float *row=matW.constData()+i*DIM;
        for(int j=0; j<DIM; j++)
            sum+=static_cast<double>(row[j])*static_cast<double>(raw[j]);
        out[i]=static_cast<float>(sum);
    }

    // L2-норма: косинус нормированных = скалярное произведение
    double norm=0.0;
    for(int i=0; i<DIM; i++)
        norm+=static_cast<double>(out[i])*static_cast<double>(out[i]);
    norm=qSqrt(norm);
    if(norm>0.0)
        for(int i=0; i<DIM; i++)
            out[i]=static_cast<float>(static_cast<double>(out[i])/norm);

    return out;
}


float SemanticSearchEngine::cosineScore(const float *a, const float *b, int dim)
{
    double sum=0.0;
    for(int i=0; i<dim; i++)
        sum+=static_cast<double>(a[i])*static_cast<double>(b[i]);
    return static_cast<float>(sum);
}


QVector<float> SemanticSearchEngine::embedQuery(const QString &query)
{
    QVector<float> empty;

    QJsonObject body;
    body["input"]=QJsonArray::fromStringList(QStringList() << QString(QUERY_PROMPT)+query);
    body["embd_normalize"]=-1; // Backbone без нормы: Dense применяется здесь

    QNetworkRequest req(QUrl(m_serverUrl+"/v1/embeddings"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QNetworkReply *reply=m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

    // Локалхост-вызов ждется синхронно с таймаутом: прототип, UI-нить
    // блокируется только на доли секунды (замер: ~50мс на запрос)
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(30000);
    loop.exec();

    if(!timer.isActive())
    {
        // Сработал таймаут, а не finished
        reply->abort();
        reply->deleteLater();
        m_error=tr("Embeddings timeout (30s): %1").arg(m_serverUrl);
        return empty;
    }
    timer.stop();

    QByteArray data=reply->readAll();
    reply->deleteLater();

    if(reply->error()!=QNetworkReply::NoError)
    {
        m_error=tr("Embeddings request failed: %1").arg(reply->errorString());
        return empty;
    }

    QJsonDocument doc=QJsonDocument::fromJson(data);
    QJsonArray arr=doc.object()["data"].toArray();
    if(arr.isEmpty())
    {
        m_error=tr("Embeddings returned no embeddings");
        return empty;
    }

    // Индексная сортировка как в probe: порядок ответов не гарантирован
    QJsonObject first=arr[0].toObject();
    QJsonArray emb=first["embedding"].toArray();
    if(emb.size()!=DIM)
    {
        m_error=tr("Bad embedding size: %1 (need %2)").arg(emb.size()).arg(DIM);
        return empty;
    }

    QVector<float> raw(DIM);
    for(int i=0; i<DIM; i++)
        raw[i]=static_cast<float>(emb[i].toDouble());

    return applyDense(raw, m_matW, m_vecB);
}


QVector<SemanticHit> SemanticSearchEngine::search(const QString &query, int topK)
{
    QVector<SemanticHit> result;
    m_lastExcludedJunk=0;

    if(!m_ready)
    {
        m_error=tr("Engine is not configured");
        return result;
    }

    QVector<float> qvec=embedQuery(query.trimmed());
    if(qvec.isEmpty())
        return result; // Текст ошибки уже в m_error

    // Отдельное соединение: движок могут дергать из разных мест,
    // общее соединение QSqlDatabase на поток не делится
    QString connName="semsearch_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(m_indexPath);
    if(!db.open())
    {
        m_error=tr("Cannot open index: %1").arg(db.lastError().text());
        QSqlDatabase::removeDatabase(connName);
        return result;
    }

    // Отравленные чанки (vec NULL) пропускаются: в выдачу не попадают,
    // переиндексация чинит их дельтой без полного прогона
    // Word-salad (junk=1 в note_scores) из Meaning исключается, By-words
    // его находит как раньше. PRAGMA-чек: probe-индексы без колонки junk
    // читаются как раньше (денилист пуст, молчаливого вранья нет)
    QSet<QString> junkIds;
    {
        QSqlQuery pragma(db);
        bool hasJunk=false;
        if(pragma.exec("PRAGMA table_info(note_scores)"))
            while(pragma.next())
                if(pragma.value(1).toString()==QStringLiteral("junk"))
                { hasJunk=true; break; }
        if(hasJunk)
        {
            QSqlQuery jq(db);
            jq.setForwardOnly(true);
            if(jq.exec("SELECT note_id FROM note_scores WHERE junk=1"))
                while(jq.next())
                    junkIds.insert(jq.value(0).toString());
        }
    }
    QSqlQuery sel(db);
    sel.setForwardOnly(true);
    if(!sel.exec("SELECT note_id,title,branch,pos,text,vec FROM chunks WHERE vec IS NOT NULL"))
    {
        m_error=tr("Index query failed: %1").arg(sel.lastError().text());
        db.close();
        QSqlDatabase::removeDatabase(connName);
        return result;
    }

    // Группировка по заметке: скор заметки = max по ее чанкам
    QMap<QString, SemanticHit> best;
    QSet<QString> excludedIds;
    QVector<float> cvec(DIM);
    while(sel.next())
    {
        QString noteId=sel.value(0).toString();
        if(junkIds.contains(noteId))
        {
            excludedIds.insert(noteId);
            continue;
        }
        QByteArray blob=sel.value(5).toByteArray();
        if(blob.size()!=DIM*4)
            continue;
        memcpy(cvec.data(), blob.constData(), blob.size());

        float score=cosineScore(qvec.constData(), cvec.constData(), DIM);

        auto it=best.find(noteId);
        if(it==best.end() || score>it->score)
        {
            SemanticHit hit;
            hit.noteId=noteId;
            hit.title=sel.value(1).toString();
            hit.branch=sel.value(2).toString();
            // Путь ветки из строки "a / b / c": имена с " / " внутри
            // здесь разрежутся неверно (прототип, в боевом — обход дерева)
            hit.branchPath=hit.branch.split(" / ", QString::SkipEmptyParts);
            hit.score=score;
            hit.chunkPos=sel.value(3).toInt();
            QString text=sel.value(4).toString();
            QString body=text.section("\n\n", 1);
            hit.snippet=body.simplified().left(300);
            best[noteId]=hit;
        }
    }
    db.close();
    QSqlDatabase::removeDatabase(connName);
    m_lastExcludedJunk=excludedIds.size();

    QVector<SemanticHit> hits=best.values().toVector();
    std::sort(hits.begin(), hits.end(),
              [](const SemanticHit &a, const SemanticHit &b) { return a.score>b.score; });

    if(hits.size()>topK)
        hits.resize(topK);

    return hits;
}
