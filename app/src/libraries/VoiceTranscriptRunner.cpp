// Прогон транскрипции (feat/281): чанкер + sherpa через QProcess.

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include "libraries/VoiceTranscriptRunner.h"


const char *VoiceTranscriptRunner::ENGINE="gigaam-v4";


// Оценка скорости счета (feat/317): секунд работы на секунду аудио.
// Стартовая — замер стенда (8 потоков, RTF~0.03, взято с запасом),
// дальше самокалибруется по каждому прогону в сессии. Хранится
// только в памяти: ради прогресс-бара версионировать конфиг
// (EditorConfig-таблицы + миграции) — избыточно
static double s_rtfEstimate=0.06;


// Дефолты probe-стенда (перекрываются env, см. gigaam_paths
// в kasya-probe/index_mytetra.py — тот же набор имен)
static const char *DEFAULT_PROBE="/media/user/m2data/gigaam-probe";
static const char *DEFAULT_CHUNKER="chunk_audio.sh";
static const char *DEFAULT_SHERPA="sherpa-onnx-v2.0.4-linux-x64-static/bin/sherpa-onnx-offline";
static const char *DEFAULT_MODEL="model.int8.onnx";
static const char *DEFAULT_TOKENS="tokens.txt";


// Дефолт портабла (feat/309): ai/asr рядом с бинарником — даблклик
// по mytetra.exe работает без .bat. Порядок: env выше всего, дальше
// пак (файл на месте → пак), иначе стенд разработчика
static QString portableGigaamDir(void)
{
    return QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("ai/asr"));
}


static QString resolveGigaamFile(const char *packRel, const char *standRel)
{
    const QString inPack=QDir(portableGigaamDir())
        .filePath(QString::fromLatin1(packRel));
    if(QFileInfo::exists(inPack))
        return inPack;
    return QDir(QString::fromLatin1(DEFAULT_PROBE))
        .filePath(QString::fromLatin1(standRel));
}


// sh для чанкера: env выше всего; на Windows — boxed sh.exe из пака
// (toolbox едет только с GigaAM-контуром); иначе системный sh
static QString transcribeSh(void)
{
    const QString env=qEnvironmentVariable("TRANSCRIBE_SH");
    if(!env.isEmpty())
        return env;
#ifdef Q_OS_WIN
    const QString boxed=QDir(portableGigaamDir())
        .filePath(QStringLiteral("toolbox/sh.exe"));
    if(QFileInfo::exists(boxed))
        return boxed;
#endif
    return QStringLiteral("sh");
}


VoiceTranscriptRunner::VoiceTranscriptRunner(QObject *parent) : QObject(parent)
{
    // Песочница под системным tmp: артефакты волатильны,
    // в репо и в базу ничего не пишется
    m_tmp.setAutoRemove(true);

    // ETA-тикер (feat/317): полсекунды, оценка — в слоте
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout,
            this, &VoiceTranscriptRunner::onProgressTick);
}


VoiceTranscriptRunner::~VoiceTranscriptRunner(void)
{
    cancel();
}


bool VoiceTranscriptRunner::isAvailable(void)
{
    return QFileInfo::exists(chunkerPath()) &&
           QFileInfo::exists(sherpaPath()) &&
           QFileInfo::exists(modelPath()) &&
           QFileInfo::exists(tokensPath());
}


QString VoiceTranscriptRunner::chunkerPath(void)
{
    const QString env=qEnvironmentVariable("GIGAAM_CHUNKER");

    if(!env.isEmpty())
        return env;

    return resolveGigaamFile("chunk_audio.sh", DEFAULT_CHUNKER);
}


QString VoiceTranscriptRunner::sherpaPath(void)
{
    const QString env=qEnvironmentVariable("GIGAAM_BIN");

    if(!env.isEmpty())
        return env;

#ifdef Q_OS_WIN
    return resolveGigaamFile("sherpa-onnx-offline.exe", DEFAULT_SHERPA);
#else
    return resolveGigaamFile("sherpa-onnx-offline", DEFAULT_SHERPA);
#endif
}


QString VoiceTranscriptRunner::modelPath(void)
{
    const QString env=qEnvironmentVariable("GIGAAM_MODEL");

    if(!env.isEmpty())
        return env;

    return resolveGigaamFile("gigaam/model.int8.onnx", DEFAULT_MODEL);
}


QString VoiceTranscriptRunner::tokensPath(void)
{
    const QString env=qEnvironmentVariable("GIGAAM_TOKENS");

    if(!env.isEmpty())
        return env;

    return resolveGigaamFile("gigaam/tokens.txt", DEFAULT_TOKENS);
}


void VoiceTranscriptRunner::start(const QString &audioPath)
{
    if(isRunning())
        return;

    m_cancelRequested=false;
    m_audioPath=audioPath;
    m_chunks.clear();
    m_cutStarts.clear();
    m_cutEnds.clear();
    m_segments.clear();

    // Сайдкары проверяются до старта песочницы: честная ошибка
    // вместо молчаливого пустого прогона
    if(!QFileInfo::exists(chunkerPath()) ||
       !QFileInfo::exists(sherpaPath()) ||
       !QFileInfo::exists(modelPath()) ||
       !QFileInfo::exists(tokensPath()))
    {
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Transcription tools not found (GIGAAM_CHUNKER/GIGAAM_BIN/GIGAAM_MODEL/GIGAAM_TOKENS)"));
        return;
    }

    if(!m_tmp.isValid())
    {
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Cannot create temp dir for transcription"));
        return;
    }

    m_proc=new QProcess(this);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &VoiceTranscriptRunner::onChunkerFinished);
    // Незапуск (FailedToStart) finished не дает — без этого
    // коннекта отказ превращается в вечный «Расшифровка...»
    connect(m_proc, &QProcess::errorOccurred,
            this, &VoiceTranscriptRunner::onProcError);

    // Фрагменты ~30 сек по правилам longform GigaAM (feat/297):
    // короткие куски с полным контекстом декодируются чище длинных.
    // A/B на 10 мин русской речи: короткие вернули +8% слов, согласие
    // с длинными 0.89 (старые 180±30/240 теряли слова на длинном
    // контексте — то же явление, что замеры 0.894 vs 0.839).
    // Окно 10/хардмакс 45: вынужденных резок 2-3 на 10 мин
    QStringList args;
    args << m_audioPath << m_tmp.path() << QStringLiteral("30")
         << QStringLiteral("10") << QStringLiteral("45");

    emit progress(0, 0);

#ifdef Q_OS_WIN
    // Windows не знает shebang: CreateProcess не запустит .sh напрямую.
    // sh.exe — из env, иначе boxed из пака (toolbox едет с GigaAM),
    // иначе bare "sh" из PATH
    QStringList shArgs;
    shArgs << chunkerPath() << args;
    m_proc->start(transcribeSh(), shArgs);
#else
    m_proc->start(chunkerPath(), args);
#endif
}


void VoiceTranscriptRunner::cancel(void)
{
    m_cancelRequested=true;
    m_tick.stop();

    if(m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning)
    {
        m_proc->kill();
        m_proc->waitForFinished(3000);
    }
}


bool VoiceTranscriptRunner::isRunning(void) const
{
    return m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning;
}


bool VoiceTranscriptRunner::readCuts(const QString &cutsFileName)
{
    // cuts.log: секунды начала кусков + финальная длительность,
    // строки с # — служебные (forced cuts)
    QList<double> cuts;
    QFile file(cutsFileName);

    if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    while(!file.atEnd())
    {
        const QString line=QString::fromUtf8(file.readLine()).trimmed();

        if(line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;

        bool ok=false;
        const double value=line.toDouble(&ok);

        if(!ok)
            return false;

        cuts << value;
    }

    if(cuts.size()<2)
        return false;

    m_cutStarts.clear();
    m_cutEnds.clear();

    for(int i=0; i+1<cuts.size(); ++i)
    {
        m_cutStarts << static_cast<qint64>(cuts.at(i)*1000.0);
        m_cutEnds << static_cast<qint64>(cuts.at(i+1)*1000.0);
    }

    return !m_cutStarts.isEmpty();
}


void VoiceTranscriptRunner::onChunkerFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if(m_cancelRequested)
        return;

    const QString stderrText=QString::fromUtf8(m_proc->readAllStandardError()).trimmed();

    if(exitStatus!=QProcess::NormalExit || exitCode!=0)
    {
        // Видео без звуковой дорожки — штатный отказ чанкера,
        // переводится человеческим текстом вместо ffmpeg-простыни
        if(stderrText.contains(QStringLiteral("no audio stream")))
            emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
                "No audio track in this file, nothing to transcribe"));
        else
            emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
                "Audio splitter failed: %1").arg(stderrText.left(200)));

        return;
    }

    QDir tmpDir(m_tmp.path());
    m_chunks.clear();

    for(const QString &name : tmpDir.entryList(QStringList() << QStringLiteral("p_*.wav"),
                                               QDir::Files, QDir::Name))
        m_chunks << tmpDir.absoluteFilePath(name);

    if(m_chunks.isEmpty() || !readCuts(tmpDir.absoluteFilePath(QStringLiteral("cuts.log"))))
    {
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Audio splitter produced no chunks"));
        return;
    }

    // Кусков может быть больше меток при хвосте-клейке: лишним —
    // границы последнего известного отрезка
    while(m_cutStarts.size()<m_chunks.size())
    {
        m_cutStarts << m_cutStarts.last();
        m_cutEnds << m_cutEnds.last();
    }

    disconnect(m_proc, nullptr, this, nullptr);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &VoiceTranscriptRunner::onSherpaFinished);

    m_segments.clear();
    emit progress(0, m_chunks.size());
    runAllChunks();
}


// Процесс не стартовал: finished не будет вообще, поэтому failed
// прямо здесь. Краши после старта сюда не заходят — их разбирают
// finished-обработчики со stderr как раньше
void VoiceTranscriptRunner::onProcError(QProcess::ProcessError error)
{
    if(m_cancelRequested)
        return;

    if(error!=QProcess::FailedToStart)
        return;

    // Дальше никакой finished не придет (и никакой не должен:
    // отказ уже оглашен здесь)
    m_cancelRequested=true;

    const QString reason=(m_proc!=nullptr) ? m_proc->errorString() : QString();

    // Кусков еще нет — лег чанкер (под Windows/Wine это .sh без баша).
    // Куски есть — лег движок распознавания
    if(m_chunks.isEmpty())
    {
#ifdef Q_OS_WIN
        Q_UNUSED(reason);
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Audio splitter needs a Unix toolchain (bash, ffmpeg, python3), transcription is not available in Windows builds"));
#else
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Cannot start audio splitter: %1").arg(reason));
#endif
    }
    else
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Cannot start recognition engine: %1").arg(reason));
}


void VoiceTranscriptRunner::runAllChunks(void)
{
    if(m_cancelRequested)
        return;

    if(m_chunks.isEmpty())
    {
        emit finished(m_segments);
        return;
    }

    const int threads=qMax(1, qMin(8, QThread::idealThreadCount()));

    QStringList args;
    args << QStringLiteral("--tokens=")+tokensPath()
         << QStringLiteral("--nemo-ctc-model=")+modelPath()
         << QStringLiteral("--num-threads=%1").arg(threads)
         << QStringLiteral("--decoding-method=greedy_search");

    // Все куски одним запуском: sherpa печатает по одному JSON
    // на файл в порядке аргументов (проверено пробой feat/316) —
    // модель греется один раз вместо N перезапусков
    args << m_chunks;

    // ETA по времени (feat/317): стриминг-прогресса sherpa не дает,
    // поэтому бар едет оценкой (калибруется по прогонам в сессии),
    // 100% — только по finished
    const double totalAudioSec=m_cutEnds.isEmpty() ? 0.0 :
        (static_cast<double>(m_cutEnds.last())/1000.0);
    m_expectedSec=totalAudioSec*s_rtfEstimate;
    m_lastTickDone=0;
    m_clock.start();
    m_tick.start();

    emit progress(0, m_chunks.size());
    m_proc->start(sherpaPath(), args);
}


// Оценка готовых кусков по времени: доля elapsed/expected
// в кусках, потолок total-1 (см. шапку). Пустой total — 0
int VoiceTranscriptRunner::estimateDone(double elapsedSec,
                                        double expectedSec,
                                        int total)
{
    if(total<=0 || expectedSec<=0.0 || elapsedSec<=0.0)
        return 0;

    const int done=static_cast<int>((elapsedSec/expectedSec)*
                                    static_cast<double>(total));
    return qBound(0, done, total-1);
}


// Тик ETA: часы в оценку, сигнал — только если продвинулись
void VoiceTranscriptRunner::onProgressTick(void)
{
    if(m_cancelRequested || m_chunks.isEmpty())
        return;

    const double elapsedSec=static_cast<double>(m_clock.elapsed())/1000.0;
    const int done=estimateDone(elapsedSec, m_expectedSec, m_chunks.size());

    if(done>m_lastTickDone)
    {
        m_lastTickDone=done;
        emit progress(done, m_chunks.size());
    }
}


// Строка stdout sherpa -> текст сегмента. Пустота и мусор —
// не сегмент (та же строгость что раньше: вызывающий роняет
// прогон с номером куска, тихих пропусков нет)
bool VoiceTranscriptRunner::parseSherpaLine(const QString &line, QString &text)
{
    const QJsonDocument doc=QJsonDocument::fromJson(line.trimmed().toUtf8());

    if(!doc.isObject())
        return false;

    text=doc.object().value(QStringLiteral("text")).toString().trimmed();
    return true;
}


void VoiceTranscriptRunner::onSherpaFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if(m_cancelRequested)
        return;

    // Тикер больше не нужен в любом исходе (успех/отказ/обрыв)
    m_tick.stop();

    const QString out=QString::fromUtf8(m_proc->readAllStandardOutput()).trimmed();

    if(exitStatus!=QProcess::NormalExit || exitCode!=0 || out.isEmpty())
    {
        emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
            "Recognition failed"));
        return;
    }

    // Один JSON на файл, строки идут в порядке аргументов (feat/316).
    // Пустые строки пропускаются, мусор и недостача роняют прогон
    // с номером куска — как раньше, тихих пропусков нет
    QStringList jsonLines;

    for(const QString &rawLine : out.split(QLatin1Char('\n')))
    {
        const QString line=rawLine.trimmed();

        if(!line.isEmpty())
            jsonLines << line;
    }

    m_segments.clear();

    for(int i=0; i<m_chunks.size(); ++i)
    {
        if(i>=jsonLines.size())
        {
            emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
                "Recognition failed on chunk %1").arg(i+1));
            return;
        }

        QString text;

        if(!parseSherpaLine(jsonLines.at(i), text))
        {
            emit failed(QCoreApplication::translate("VoiceTranscriptRunner",
                "Recognition returned garbage on chunk %1").arg(i+1));
            return;
        }

        VoiceTranscriptSegment seg;
        seg.startMs=m_cutStarts.at(i);
        seg.endMs=m_cutEnds.at(i);
        seg.text=text;

        // Тихий кусок — сегмент без текста, границу времени сохраняем
        // только если текст есть (иначе TOC засоряется пустыми якорями)
        if(!seg.text.isEmpty())
            m_segments << seg;
    }

    // Самокалибровка ETA (feat/317): замер этого прогона — оценка
    // следующих в сессии. Деление guard'ится: нулевая длина/время
    // оценку не портят
    if(!m_cutEnds.isEmpty() && m_cutEnds.last()>0 && m_clock.isValid())
    {
        const double elapsedSec=static_cast<double>(m_clock.elapsed())/1000.0;
        const double totalAudioSec=static_cast<double>(m_cutEnds.last())/1000.0;

        if(elapsedSec>0.0)
            s_rtfEstimate=elapsedSec/totalAudioSec;
    }

    emit finished(m_segments);
}
