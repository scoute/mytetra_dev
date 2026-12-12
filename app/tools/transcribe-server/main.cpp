// transcribe-server: localhost HTTP вокруг VoiceTranscriptRunner.
// Точка входа: порт, проверка инструментов, лог старта

#include <QCoreApplication>
#include <QFileInfo>
#include <QTextStream>

#include "TranscribeServer.h"
#include "libraries/VoiceTranscriptRunner.h"


int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("transcribe-server"));

    quint16 port=0;

    const QByteArray envPort=qgetenv("TRANSCRIBE_PORT");
    if(!envPort.isEmpty())
        port=envPort.toUShort();

    for(int i=1; i+1<argc; ++i)
        if(QByteArray(argv[i])=="--port")
            port=QByteArray(argv[i+1]).toUShort();

    if(port==0)
        port=8091;

    // Честный старт вместо молчаливого пустого прогона:
    // без инструментов сервер не поднимается
    const QString missing=
        !QFileInfo::exists(VoiceTranscriptRunner::chunkerPath()) ? QStringLiteral("GIGAAM_CHUNKER ") :
        !QFileInfo::exists(VoiceTranscriptRunner::sherpaPath()) ? QStringLiteral("GIGAAM_BIN ") :
        !QFileInfo::exists(VoiceTranscriptRunner::modelPath()) ? QStringLiteral("GIGAAM_MODEL ") :
        !QFileInfo::exists(VoiceTranscriptRunner::tokensPath()) ? QStringLiteral("GIGAAM_TOKENS ") :
        QString();

    if(!missing.isEmpty())
    {
        QTextStream(stderr) << "transcribe-server: нет инструментов ("
                            << missing.trimmed()
                            << "), проверьте GIGAAM_* в окружении" << Qt::endl;
        return 1;
    }

    TranscribeServer server(port);

    if(!server.isListening())
    {
        QTextStream(stderr) << "transcribe-server: порт " << port
                            << " занят" << Qt::endl;
        return 1;
    }

    QTextStream(stderr) << "transcribe-server слушает http://127.0.0.1:"
                        << port << " (gigaam-v4)" << Qt::endl;

    return app.exec();
}
