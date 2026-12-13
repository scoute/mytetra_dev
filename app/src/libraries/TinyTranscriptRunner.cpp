// Быстрый контур транскрипции (feat/302): ffmpeg + tinyasr-cli.

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include "libraries/TinyTranscriptRunner.h"


const char *TinyTranscriptRunner::ENGINE="tinyasr";


// Стенд разработчика (feat/312): unpacked модель рядом с .gz.
// Порядок везде один: env → пак (ai/ рядом с бинарником) → стенд.
// На машинах пользователей стенда нет — ветка молча не срабатывает
static const char *DEFAULT_PROBE="/media/user/m2data/mytetra-tmp-workspace/tinyasr-probe";


// Дефолт портабла: ai/asr/tinyasr рядом с бинарником программы.
// Порядок везде один: env → пак → стенд (тот же, что GIGAAM_*)
static QString portableTinyDir(void)
{
    return QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("ai/asr/tinyasr"));
}


TinyTranscriptRunner::TinyTranscriptRunner(QObject *parent) : QObject(parent)
{
    // Песочница под системным tmp: артефакты волатильны,
    // в репо и в базу ничего не пишется
    m_tmp.setAutoRemove(true);
}


TinyTranscriptRunner::~TinyTranscriptRunner(void)
{
    cancel();
}


QString TinyTranscriptRunner::tinyBinPath(void)
{
    const QString env=qEnvironmentVariable("TINYASR_BIN");

    if(!env.isEmpty())
        return env;

#ifdef Q_OS_WIN
    const QString packed=QDir(portableTinyDir()).filePath(QStringLiteral("tinyasr-cli.exe"));
#else
    const QString packed=QDir(portableTinyDir()).filePath(QStringLiteral("tinyasr-cli"));
#endif

    if(QFileInfo::exists(packed))
        return packed;

    return QDir(QString::fromLatin1(DEFAULT_PROBE)).filePath(QStringLiteral("bin/tinyasr-cli"));
}


QString TinyTranscriptRunner::tinyModelPath(void)
{
    const QString env=qEnvironmentVariable("TINYASR_MODEL");

    if(!env.isEmpty())
        return env;

    const QString packed=QDir(portableTinyDir()).filePath(QStringLiteral("en-ru-uk.tzf"));

    if(QFileInfo::exists(packed))
        return packed;

    return QDir(QString::fromLatin1(DEFAULT_PROBE)).filePath(QStringLiteral("models/en-ru-uk.tzf"));
}


QString TinyTranscriptRunner::tinyVadPath(void)
{
    const QString env=qEnvironmentVariable("TINYASR_VAD");

    if(!env.isEmpty())
        return env;

    const QString packed=QDir(portableTinyDir()).filePath(QStringLiteral("silero_vad.onnx"));

    if(QFileInfo::exists(packed))
        return packed;

    return QDir(QString::fromLatin1(DEFAULT_PROBE)).filePath(QStringLiteral("models/silero_vad.onnx"));
}


bool TinyTranscriptRunner::isAvailable(void)
{
    return QFileInfo::exists(tinyBinPath()) &&
           QFileInfo::exists(tinyModelPath()) &&
           QFileInfo::exists(tinyVadPath());
}


bool TinyTranscriptRunner::parsePieceLine(const QByteArray &line,
                                          VoiceTranscriptSegment &seg)
{
    // Пустота и мусор — не сегмент, вызывающий пропускает молча:
    // тишина кусков не дает, рваный хвост добирается построчно
    const QJsonDocument doc=QJsonDocument::fromJson(line.trimmed());

    if(!doc.isArray())
        return false;

    const QJsonArray arr=doc.array();

    if(arr.isEmpty())
        return false;

    QStringList words;
    double firstStart=-1.0, lastEnd=-1.0;

    for(const QJsonValue &v : arr)
    {
        if(!v.isObject())
            return false;

        const QJsonObject obj=v.toObject();

        if(!obj.contains(QStringLiteral("text")) ||
           !obj.contains(QStringLiteral("start")) ||
           !obj.contains(QStringLiteral("end")))
            return false;

        const QString text=obj.value(QStringLiteral("text")).toString();

        if(text.isEmpty())
            continue;

        words << text;

        const double s=obj.value(QStringLiteral("start")).toDouble();
        const double e=obj.value(QStringLiteral("end")).toDouble();

        if(firstStart<0.0 || s<firstStart)
            firstStart=s;

        if(e>lastEnd)
            lastEnd=e;
    }

    if(words.isEmpty() || firstStart<0.0)
        return false;

    seg.startMs=static_cast<qint64>(firstStart*1000.0);
    seg.endMs=static_cast<qint64>(lastEnd*1000.0);
    seg.text=words.join(QStringLiteral(" "));
    return true;
}


void TinyTranscriptRunner::start(const QString &audioPath)
{
    if(isRunning())
        return;

    m_cancelRequested=false;
    m_segments.clear();
    m_tail.clear();
    m_wavPath.clear();

    // Сайдкар проверяется до старта песочницы: честная ошибка
    // вместо молчаливого пустого прогона
    if(!isAvailable())
    {
        emit failed(QCoreApplication::translate("TinyTranscriptRunner",
            "Fast transcription tools not found (TINYASR_BIN/TINYASR_MODEL/TINYASR_VAD)"));
        return;
    }

    if(!m_tmp.isValid())
    {
        emit failed(QCoreApplication::translate("TinyTranscriptRunner",
            "Cannot create temp dir for transcription"));
        return;
    }

    m_proc=new QProcess(this);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TinyTranscriptRunner::onDecodeFinished);
    // Незапуск (FailedToStart) finished не дает — без этого
    // коннекта отказ превращается в вечный «Расшифровка...»
    connect(m_proc, &QProcess::errorOccurred,
            this, &TinyTranscriptRunner::onProcError);

    // Фаза 1: любой вход (opus/m4a/mp3/wav) -> wav 16kHz mono s16.
    // Частоту требует tinyasr-cli (иначе громкий отказ там)
    m_wavPath=QDir(m_tmp.path()).absoluteFilePath(QStringLiteral("tiny.wav"));

    QStringList args;
    args << QStringLiteral("-v") << QStringLiteral("error")
         << QStringLiteral("-y")
         << QStringLiteral("-i") << audioPath
         << QStringLiteral("-ac") << QStringLiteral("1")
         << QStringLiteral("-ar") << QStringLiteral("16000")
         << QStringLiteral("-c:a") << QStringLiteral("pcm_s16le")
         << m_wavPath;

    m_phase=QStringLiteral("decode");
    emit progress(0, 0);

#ifdef Q_OS_WIN
    // Windows: ffmpeg.exe из PATH (проставляет портабл-.bat)
    m_proc->start(QStringLiteral("ffmpeg"), args);
#else
    m_proc->start(QStringLiteral("ffmpeg"), args);
#endif
}


void TinyTranscriptRunner::cancel(void)
{
    m_cancelRequested=true;

    if(m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning)
    {
        m_proc->kill();
        m_proc->waitForFinished(3000);
    }
}


bool TinyTranscriptRunner::isRunning(void) const
{
    return m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning;
}


// Процесс не стартовал: finished не будет вообще, поэтому failed
// прямо здесь. Краши после старта сюда не заходят — их разбирают
// finished-обработчики со stderr как раньше
void TinyTranscriptRunner::onProcError(QProcess::ProcessError error)
{
    if(m_cancelRequested)
        return;

    if(error!=QProcess::FailedToStart)
        return;

    // Дальше никакой finished не придет (и никакой не должен:
    // отказ уже оглашен здесь)
    m_cancelRequested=true;

    const QString reason=(m_proc!=nullptr) ? m_proc->errorString() : QString();

    if(m_phase==QStringLiteral("decode"))
        emit failed(QCoreApplication::translate("TinyTranscriptRunner",
            "Cannot start audio decoder: %1").arg(reason));
    else
        emit failed(QCoreApplication::translate("TinyTranscriptRunner",
            "Cannot start fast transcription engine: %1").arg(reason));
}


void TinyTranscriptRunner::onDecodeFinished(int exitCode,
                                            QProcess::ExitStatus exitStatus)
{
    if(m_cancelRequested)
        return;

    const QString stderrText=QString::fromUtf8(m_proc->readAllStandardError()).trimmed();

    if(exitStatus!=QProcess::NormalExit || exitCode!=0 ||
       !QFileInfo::exists(m_wavPath))
    {
        // Видео без звуковой дорожки — штатный отказ декодера,
        // переводится человеческим текстом вместо ffmpeg-простыни
        if(stderrText.contains(QStringLiteral("no audio stream")) ||
           stderrText.contains(QStringLiteral("does not contain any stream")))
            emit failed(QCoreApplication::translate("TinyTranscriptRunner",
                "No audio track in this file, nothing to transcribe"));
        else
            emit failed(QCoreApplication::translate("TinyTranscriptRunner",
                "Audio decoder failed: %1").arg(stderrText.left(200)));

        return;
    }

    runTiny(m_wavPath);
}


void TinyTranscriptRunner::runTiny(const QString &wavPath)
{
    if(m_cancelRequested)
        return;

    disconnect(m_proc, nullptr, this, nullptr);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TinyTranscriptRunner::onTinyFinished);
    connect(m_proc, &QProcess::errorOccurred,
            this, &TinyTranscriptRunner::onProcError);

    const int threads=qMax(1, qMin(8, QThread::idealThreadCount()));

    // Язык прибит к ru: паритет с GigaAM-контуром (RU-продукт),
    // auto по всем языкам модели стоил бы в разы дороже
    QStringList args;
    args << tinyModelPath()
         << tinyVadPath()
         << wavPath
         << QStringLiteral("ru")
         << QStringLiteral("0")
         << QString::number(threads);

    m_phase=QStringLiteral("tiny");
    emit progress(0, 0);
    m_proc->start(tinyBinPath(), args);
}


void TinyTranscriptRunner::onTinyFinished(int exitCode,
                                          QProcess::ExitStatus exitStatus)
{
    if(m_cancelRequested)
        return;

    const QByteArray out=m_proc->readAllStandardOutput();
    const QString stderrText=QString::fromUtf8(m_proc->readAllStandardError()).trimmed();

    if(exitStatus!=QProcess::NormalExit || exitCode!=0)
    {
        emit failed(QCoreApplication::translate("TinyTranscriptRunner",
            "Fast transcription failed: %1").arg(stderrText.left(200)));
        return;
    }

    // По одному JSON-массиву на строку (verbatim file_next).
    // Хвост без \n добирается: движок всегда кончает строку,
    // но оборванный вывод краша тоже разбираем честно
    m_tail.append(out);
    QList<QByteArray> lines=m_tail.split('\n');
    m_tail=lines.takeLast();

    for(const QByteArray &line : lines)
    {
        if(line.trimmed().isEmpty())
            continue;

        VoiceTranscriptSegment seg;

        if(parsePieceLine(line, seg))
            m_segments << seg;
    }

    if(!m_tail.trimmed().isEmpty())
    {
        VoiceTranscriptSegment seg;

        if(parsePieceLine(m_tail, seg))
            m_segments << seg;

        m_tail.clear();
    }

    // Пустой finished — тишина: вызывающий скажет «пусто»
    // так же, как для GigaAM-контура
    emit progress(m_segments.size(), 0);
    emit finished(m_segments);
}
