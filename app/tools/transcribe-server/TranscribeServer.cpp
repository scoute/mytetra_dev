// HTTP-сайдкар транскрибации (feat/295): тонкая обертка над
// VoiceTranscriptRunner — тот же прогон чанкер+sherpa, что в UI,
// но вход — байты POST, выход — JSON. Qt-only (TcpServer + JSON),
// внешних зависимостей нет.

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

#include "TranscribeServer.h"


static const char *ENGINE="gigaam-v4";

// Голосовые короткие, но лимит с запасом под длинные файлы:
// 30 мин opus ~10-15 МБ, 256 МБ — с большим запасом, от жирных
// тел режемся честным 413
static const int MAX_BODY=256*1024*1024;


TranscribeServer::TranscribeServer(quint16 port, QObject *parent) : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection,
            this, &TranscribeServer::onNewConnection);

    // Только петля: аудио личное, в LAN ему делать нечего
    m_server.listen(QHostAddress::LocalHost, port);
}


bool TranscribeServer::isListening(void) const
{
    return m_server.isListening();
}


void TranscribeServer::onNewConnection(void)
{
    while(m_server.hasPendingConnections())
    {
        QTcpSocket *socket=m_server.nextPendingConnection();

        // Кап соединений и idle-таймер (fix/367): недочитанное тело
        // не висит вечно, флуд сокетами не забивает сервер
        if(m_jobs.size()>=8)
        {
            socket->disconnectFromHost();
            socket->deleteLater();
            continue;
        }

        socket->setParent(this);

        QTimer *idleTimer=new QTimer(socket);
        idleTimer->setSingleShot(true);
        idleTimer->setInterval(60000);
        connect(idleTimer, &QTimer::timeout,
                socket, &QTcpSocket::disconnectFromHost);
        idleTimer->start();
        socket->setProperty("idleTimer", QVariant::fromValue<QTimer *>(idleTimer));

        Job *job=new Job;
        job->socket=socket;
        m_jobs.insert(socket, job);

        connect(socket, &QTcpSocket::readyRead,
                this, &TranscribeServer::onReadyRead);
        connect(socket, &QTcpSocket::disconnected,
                this, &TranscribeServer::onDisconnected);
    }
}


void TranscribeServer::onReadyRead(void)
{
    QTcpSocket *socket=qobject_cast<QTcpSocket*>(sender());

    if(socket==nullptr || !m_jobs.contains(socket))
        return;

    Job *job=m_jobs.value(socket);

    if(job->replied)
        return;

    if(QTimer *idleTimer=socket->property("idleTimer").value<QTimer *>())
        idleTimer->start();

    job->buffer+=socket->readAll();
    readRequest(job);
}


void TranscribeServer::onDisconnected(void)
{
    QTcpSocket *socket=qobject_cast<QTcpSocket*>(sender());

    if(socket==nullptr)
        return;

    // Ответ уже ушел: disconnectFromHost() на localhost отрабатывает
    // синхронно, и этот disconnected вложен внутрь replyJson — задача
    // еще жива, но принадлежит пути ответа (finishJob ее приберет).
    // Трогать runner/job здесь = двойное удаление. Только отцепляем
    // сокет (finishJob свой remove сделает сам — повторный no-op)
    if(!m_jobs.contains(socket))
    {
        socket->deleteLater();
        return;
    }

    Job *job=m_jobs.value(socket);

    if(job->replied)
    {
        m_jobs.remove(socket);
        socket->deleteLater();
        return;
    }

    // Клиент отвалился посреди прогона: отмена вместо висяка
    log(QStringLiteral("клиент отключился, отменяю: ")+job->inputName);

    if(job->runner!=nullptr)
    {
        m_byRunner.remove(job->runner);
        job->runner->cancel();
        job->runner->deleteLater();
        job->runner=nullptr;
    }

    if(m_active==job)
        m_active=nullptr;

    m_jobs.remove(socket);
    delete job;
    socket->deleteLater();
}


void TranscribeServer::readRequest(Job *job)
{
    if(!job->headersDone)
    {
        const int end=job->buffer.indexOf("\r\n\r\n");

        if(end<0)
        {
            if(job->buffer.size()>65536)
                replyJson(job, 400, "Bad Request",
                          "{\"error\":\"headers too large\"}");
            return;
        }

        if(!parseHeaders(job))
            return;

        job->headersDone=true;
    }

    if(job->method==QStringLiteral("POST"))
    {
        if(job->contentLength<0)
        {
            replyJson(job, 400, "Bad Request",
                      "{\"error\":\"POST needs Content-Length\"}");
            return;
        }

        if(job->contentLength==0 || job->buffer.isEmpty())
        {
            replyJson(job, 400, "Bad Request",
                      "{\"error\":\"empty body\"}");
            return;
        }

        // Тело еще не долетело — ждем (лимит проверен в parseHeaders)
        const int bodyStart=job->buffer.indexOf("\r\n\r\n")+4;
        if(job->buffer.size()-bodyStart<job->contentLength)
            return;
    }

    routeJob(job);
}


bool TranscribeServer::parseHeaders(Job *job)
{
    const int end=job->buffer.indexOf("\r\n\r\n");
    const QString head=QString::fromLatin1(job->buffer.left(end));

    const QStringList lines=head.split(QStringLiteral("\r\n"));

    if(lines.isEmpty())
    {
        replyJson(job, 400, "Bad Request",
                  "{\"error\":\"bad request line\"}");
        return false;
    }

    const QStringList req=lines.first().split(QLatin1Char(' '));

    if(req.size()!=3)
    {
        replyJson(job, 400, "Bad Request",
                  "{\"error\":\"bad request line\"}");
        return false;
    }

    job->method=req.at(0).toUpper();

    QString fullPath=req.at(1);
    job->path=fullPath.section(QLatin1Char('?'), 0, 0);
    job->inputName=QStringLiteral("audio.bin");

    // ?name= — только подсказка расширения для временного файла
    // (ffmpeg и так нюхает содержимое, но суффикс не помешает).
    // Грязь из имени выкидываем: только имя, без путей
    if(fullPath.contains(QLatin1Char('?')))
    {
        const QString query=fullPath.section(QLatin1Char('?'), 1);
        for(const QString &pair : query.split(QLatin1Char('&')))
        {
            if(!pair.startsWith(QStringLiteral("name=")))
                continue;
            // Пары уже без '&' (split выше), декодить нечего:
            // нужен только суффикс, остальное выкидывает fileName
            const QString name=QFileInfo(pair.mid(5)).fileName();
            if(!name.isEmpty() && !name.contains(QStringLiteral("..")))
                job->inputName=name.left(64);
        }
    }

    job->contentLength=-1;

    QString hostHeader;
    bool hasOrigin=false;
    QString tokenHeader;

    for(int i=1; i<lines.size(); ++i)
    {
        const int colon=lines.at(i).indexOf(QLatin1Char(':'));

        if(colon<0)
            continue;

        const QString name=lines.at(i).left(colon).trimmed();
        const QString value=lines.at(i).mid(colon+1).trimmed();

        if(name.compare(QStringLiteral("Content-Length"), Qt::CaseInsensitive)==0)
            job->contentLength=value.toInt();
        else if(name.compare(QStringLiteral("Host"), Qt::CaseInsensitive)==0)
            hostHeader=value;
        else if(name.compare(QStringLiteral("Origin"), Qt::CaseInsensitive)==0)
            hasOrigin=true;
        else if(name.compare(QStringLiteral("X-MyTetra-Token"), Qt::CaseInsensitive)==0)
            tokenHeader=value;
    }

    // Анти-CSRF для localhost (fix/367): браузерный POST всегда несет
    // Origin, клиент Qt — никогда; Host обязан быть петлевым
    if(hasOrigin)
    {
        replyJson(job, 403, "Forbidden", "{\"error\":\"origin not allowed\"}");
        return false;
    }

    const QString hostOnly=hostHeader.section(QLatin1Char(':'), 0, 0).trimmed().toLower();

    if(hostHeader.isEmpty()
       || (hostOnly!=QStringLiteral("127.0.0.1")
           && hostOnly!=QStringLiteral("localhost")
           && hostOnly!=QStringLiteral("[::1]")))
    {
        replyJson(job, 403, "Forbidden", "{\"error\":\"bad host\"}");
        return false;
    }

    // Опциональный общий секрет лаунчера: задан только через env
    const QString expectedToken=qEnvironmentVariable("MYTETRA_TRANSCRIBE_TOKEN");

    if(!expectedToken.isEmpty() && tokenHeader!=expectedToken)
    {
        replyJson(job, 403, "Forbidden", "{\"error\":\"bad token\"}");
        return false;
    }

    if(job->method==QStringLiteral("POST") && job->contentLength>MAX_BODY)
    {
        replyJson(job, 413, "Payload Too Large",
                  "{\"error\":\"body over 256M\"}");
        return false;
    }

    return true;
}


void TranscribeServer::routeJob(Job *job)
{
    if(job->method==QStringLiteral("GET") && job->path==QStringLiteral("/health"))
    {
        replyJson(job, 200, "OK",
                  QByteArray("{\"status\":\"ok\",\"engine\":\"")+ENGINE+"\"}");
        return;
    }

    if(job->method==QStringLiteral("POST") && job->path==QStringLiteral("/transcribe"))
    {
        if(m_active!=nullptr)
        {
            replyJson(job, 429, "Too Many Requests",
                      "{\"error\":\"engine busy, try later\"}");
            return;
        }

        if(!job->inputDir.isValid())
        {
            replyJson(job, 500, "Internal Server Error",
                      "{\"error\":\"no temp dir\"}");
            return;
        }

        // Тело — во временный файл с родным расширением
        const int bodyStart=job->buffer.indexOf("\r\n\r\n")+4;
        const QByteArray audio=job->buffer.mid(bodyStart, job->contentLength);
        job->buffer.clear();

        QString suffix=QFileInfo(job->inputName).suffix();
        if(suffix.isEmpty() || suffix.size()>5)
            suffix=QStringLiteral("bin");

        const QString filePath=QDir(job->inputDir.path()).absoluteFilePath(
            QStringLiteral("input.")+suffix);

        QFile file(filePath);
        if(!file.open(QIODevice::WriteOnly) || file.write(audio)!=audio.size())
        {
            replyJson(job, 500, "Internal Server Error",
                      "{\"error\":\"cannot store upload\"}");
            return;
        }
        file.close();

        if(QTimer *idleTimer=job->socket->property("idleTimer").value<QTimer *>())
            idleTimer->stop();

        job->runner=new VoiceTranscriptRunner(this);
        m_byRunner.insert(job->runner, job);

        connect(job->runner, &VoiceTranscriptRunner::progress,
                this, &TranscribeServer::onRunnerProgress);
        connect(job->runner, &VoiceTranscriptRunner::finished,
                this, &TranscribeServer::onRunnerFinished);
        connect(job->runner, &VoiceTranscriptRunner::failed,
                this, &TranscribeServer::onRunnerFailed);

        job->timer.start();

        // failed может прийти синхронно (нет инструментов):
        // тогда finishJob уже сработал и job удален — дальше
        // только по сохраненным socket/name, сам job не трогаем
        QTcpSocket *socket=job->socket;
        const QString inputName=job->inputName;
        const int audioSize=audio.size();

        job->runner->start(filePath);

        if(m_jobs.contains(socket))
        {
            m_active=job;
            log(QStringLiteral("старт ")+inputName+
                QStringLiteral(" (%1 байт)").arg(audioSize));
        }
        return;
    }

    replyJson(job, 404, "Not Found",
              "{\"error\":\"use GET /health or POST /transcribe\"}");
}


void TranscribeServer::onRunnerProgress(int done, int total)
{
    Job *job=jobByRunner(qobject_cast<VoiceTranscriptRunner*>(sender()));

    if(job==nullptr)
        return;

    log(QStringLiteral("кусок %1/%2 (%3 мс)").arg(done).arg(total)
        .arg(job->timer.elapsed()));
}


void TranscribeServer::onRunnerFinished(const QList<VoiceTranscriptSegment> &segments)
{
    VoiceTranscriptRunner *runner=qobject_cast<VoiceTranscriptRunner*>(sender());
    Job *job=jobByRunner(runner);

    if(job==nullptr)
        return;

    const qint64 elapsed=job->timer.elapsed();

    QJsonArray arr;
    for(const VoiceTranscriptSegment &seg : segments)
    {
        QJsonObject obj;
        obj[QStringLiteral("startMs")]=static_cast<qint64>(seg.startMs);
        obj[QStringLiteral("endMs")]=static_cast<qint64>(seg.endMs);
        obj[QStringLiteral("text")]=seg.text;
        arr.append(obj);
    }

    QJsonObject root;
    root[QStringLiteral("engine")]=QString::fromLatin1(ENGINE);
    root[QStringLiteral("segments")]=arr;
    root[QStringLiteral("elapsedMs")]=elapsed;

    replyJson(job, 200, "OK",
              QJsonDocument(root).toJson(QJsonDocument::Compact));

    log(QStringLiteral("готово: %1 сегментов, %2 мс").arg(segments.size())
        .arg(elapsed));
}


void TranscribeServer::onRunnerFailed(const QString &message)
{
    Job *job=jobByRunner(qobject_cast<VoiceTranscriptRunner*>(sender()));

    if(job==nullptr)
        return;

    QJsonObject root;
    root[QStringLiteral("error")]=message;

    replyJson(job, 500, "Internal Server Error",
              QJsonDocument(root).toJson(QJsonDocument::Compact));

    log(QStringLiteral("отказ: ")+message);
}


TranscribeServer::Job *TranscribeServer::jobByRunner(VoiceTranscriptRunner *runner) const
{
    if(runner==nullptr)
        return nullptr;

    return m_byRunner.value(runner, nullptr);
}


// Ответ + вежливое закрытие: данные дописываются, дальше —
// disconnected, там сокет и приберется. Запись в m_jobs чистим
// здесь, чтобы повторный disconnected прошел по пустому пути
void TranscribeServer::replyJson(Job *job, int code, const char *text,
                                 const QByteArray &body)
{
    job->replied=true;

    QByteArray head("HTTP/1.1 ");
    head+=QByteArray::number(code);
    head+=" ";
    head+=text;
    head+="\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: ";
    head+=QByteArray::number(body.size());
    head+="\r\nConnection: close\r\n\r\n";

    job->socket->write(head+body);
    job->socket->flush();
    job->socket->disconnectFromHost();

    // Все вызовы replyJson терминальные: прибираемся сразу.
    // Вложенный disconnected (localhost!) упрется в replied-гард,
    // повторный finishJob — в done-флаг
    finishJob(job);
}


void TranscribeServer::finishJob(Job *job)
{
    // Идемпотентность: вызывается и из replyJson, и явно, в т.ч.
    // вложенно (sync-disconnect на localhost). Повтор = no-op,
    // иначе двойное удаление и смерть в QTemporaryDir
    if(job->done)
        return;

    job->done=true;

    if(m_active==job)
        m_active=nullptr;

    m_byRunner.remove(job->runner);

    if(job->runner!=nullptr)
    {
        job->runner->deleteLater();
        job->runner=nullptr;
    }

    // Сокет уже закрывается (replyJson), запись убираем сразу —
    // грядущий disconnected пройдет мимо по пустому пути
    m_jobs.remove(job->socket);
    delete job;
}


void TranscribeServer::log(const QString &line)
{
    static QTextStream err(stderr);
    err << line << Qt::endl;
}
