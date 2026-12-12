#ifndef _TRANSCRIBESERVER_H_
#define _TRANSCRIBESERVER_H_

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include "libraries/VoiceTranscriptRunner.h"

// HTTP-сайдкар транскрибации (feat/295): localhost-сервер вокруг
// VoiceTranscriptRunner (чанкер + sherpa), чтобы движок был доступен
// любому UI по HTTP — в т.ч. Windows/Wine-сборкам, которые .sh сами
// не запустят. Протокол:
//   GET  /health -> {"status":"ok","engine":"gigaam-v4"}
//   POST /transcribe[?name=файл.opus] (тело — байты аудио) ->
//     {"engine":"gigaam-v4","segments":[{"startMs","endMs","text"}],
//      "chunks":N,"elapsedMs":M} | {"error":"..."} + код 500/429/404
// Один прогон за раз, второй получает 429. Слушает только 127.0.0.1,
// наружу ничего не торчит (аудио — личное).

class TranscribeServer : public QObject
{
    Q_OBJECT

public:

    explicit TranscribeServer(quint16 port, QObject *parent=nullptr);
    bool isListening(void) const;

private slots:

    void onNewConnection(void);
    void onReadyRead(void);
    void onDisconnected(void);
    void onRunnerProgress(int done, int total);
    void onRunnerFinished(const QList<VoiceTranscriptSegment> &segments);
    void onRunnerFailed(const QString &message);

private:

    struct Job
    {
        QTcpSocket *socket=nullptr;
        QTemporaryDir inputDir;
        VoiceTranscriptRunner *runner=nullptr;
        QElapsedTimer timer;
        QString inputName;
        QByteArray buffer;
        QString method;
        QString path;
        int contentLength=-1;
        bool headersDone=false;
        bool replied=false;
        bool done=false; // finishJob уже отработал (идемпотентность)
    };

    void readRequest(Job *job);
    bool parseHeaders(Job *job);
    void routeJob(Job *job);
    void replyJson(Job *job, int code, const char *text, const QByteArray &body);
    void finishJob(Job *job);
    Job *jobByRunner(VoiceTranscriptRunner *runner) const;
    void log(const QString &line);

    QTcpServer m_server;
    QHash<QTcpSocket*, Job*> m_jobs;
    QHash<VoiceTranscriptRunner*, Job*> m_byRunner;
    Job *m_active=nullptr; // прогон, занявший движок
};

#endif // _TRANSCRIBESERVER_H_
