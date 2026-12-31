// Нативный индексатор (feat/282): worker-реализация без питона.

#include <algorithm>
#include <functional>

#include <QCoreApplication>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QtConcurrent>
#include <QThread>
#include <QThreadPool>
#include <QtMath>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTextStream>
#include <QTimer>
#include <QUuid>

#include "libraries/SemanticIndexer.h"
#include "libraries/SemanticChunker.h"
#include "libraries/SemanticSearchEngine.h"
#include "libraries/SemanticSidecarClient.h"
#include "libraries/VoiceTranscript.h"
#include "libraries/sync/SyncValidation.h"
#include "libraries/VoiceTranscriptRunner.h"


// Аудио-расширения как в probe (AUDIO_EXTS): звук + видео
// (видео движок играет звуковой дорожкой, ffmpeg его декодит)
static bool isIndexableAudio(const QString &fileName)
{
    static const char *exts[]={
        "opus", "mp3", "ogg", "oga", "wav", "m4a", "flac",
        "mp4", "mkv", "avi", "mov", "webm", nullptr
    };
    int dotPos=fileName.lastIndexOf(QLatin1Char('.'));
    if(dotPos<0)
        return false;
    QString ext=fileName.mid(dotPos+1).toLower();
    for(int i=0; exts[i]!=nullptr; i++)
        if(ext==QString::fromLatin1(exts[i]))
            return true;
    return false;
}


SemanticIndexer::SemanticIndexer(QObject *parent) : QObject(parent)
{
}


SemanticIndexer::~SemanticIndexer(void)
{
}


void SemanticIndexer::configure(const QString &baseDir,
                                const QString &indexPath,
                                const QString &serverUrl)
{
    m_baseDir=baseDir;
    m_indexPath=indexPath;
    m_serverUrl=serverUrl;
    m_cancel=false;
}


void SemanticIndexer::cancel(void)
{
    m_cancel=true;
}


// Длительность стадии человекочитаемо: "12.3 s" или "2m 30s"
static QString formatStageSecs(qint64 ms)
{
    const double s=ms/1000.0;
    if(s<60.0)
        return QString::number(s, 'f', 1)+QStringLiteral(" s");
    const int m=static_cast<int>(s)/60;
    const int rest=static_cast<int>(s)%60;
    return QString::number(m)+QStringLiteral("m ")+
           QString::number(rest)+QStringLiteral("s");
}


// ETA-остаток: секунды как есть, минуты m:ss, часы h:mm:ss.
// Отрицательный/нулевой — "0 s" (прогресс только начался)
QString SemanticIndexer::formatEta(qint64 remainMs)
{
    const qint64 s=remainMs/1000;
    if(s<60)
        return QString::number(qMax<qint64>(s, 0))+QStringLiteral(" s");
    const qint64 m=s/60;
    if(m<60)
        return QString::number(m)+QStringLiteral(":")+
               QString::number(s%60).rightJustified(2, QLatin1Char('0'));
    return QString::number(m/60)+QStringLiteral(":")+
           QString::number(m%60).rightJustified(2, QLatin1Char('0'))+QStringLiteral(":")+
           QString::number(s%60).rightJustified(2, QLatin1Char('0'));
}


double SemanticIndexer::estimateMinutes(int units, double unitsPerSec)
{
    if(units<=0 || unitsPerSec<=0.0)
        return -1.0;
    return units/unitsPerSec/60.0;
}


// Дефолты калибровки (пессимистичные, только для первого прогона):
// 4.0 чанка/заметку — замерено на xintrea-базе (16416 чанков / 3997);
// 10 чанков/с и 90 с/аудио — заведомо снизу, лог честно пишет "грубо"
static const double CAL_DEFAULT_CPN=4.0;
static const double CAL_DEFAULT_CPS=10.0;
static const double CAL_DEFAULT_SPS=90.0;


// Meta читается ДО chunk-стадии (она пересоздает таблицы):
// нет файла или ключей — остаются -1 (дефолты estimateText)
void SemanticIndexer::readCalibration(void)
{
    m_calCps=m_calCpn=m_calSps=-1.0;
    if(!QFileInfo::exists(m_indexPath))
        return;

    QString connName="semcal_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(m_indexPath);
    if(!db.open())
    {
        QSqlDatabase::removeDatabase(connName);
        return;
    }
    QSqlQuery q(db);
    if(db.tables().contains(QStringLiteral("meta")))
    {
        q.exec("SELECT key, val FROM meta WHERE key IN "
               "('cal_cps','cal_cpn','cal_sps')");
        while(q.next())
        {
            const double v=q.value(1).toDouble();
            if(v>0.0)
            {
                const QString k=q.value(0).toString();
                if(k==QStringLiteral("cal_cps"))
                    m_calCps=v;
                else if(k==QStringLiteral("cal_cpn"))
                    m_calCpn=v;
                else if(k==QStringLiteral("cal_sps"))
                    m_calSps=v;
            }
        }
    }
    db.close();
    QSqlDatabase::removeDatabase(connName);
}


// Пишется в конце embed (meta уже пересоздана chunk-стадией):
// свежезамеренное плюс несвежее, но лучше дефолтов
void SemanticIndexer::writeCalibration(void)
{
    const double cps=m_runCps>0.0 ? m_runCps : m_calCps;
    const double sps=m_runSps>0.0 ? m_runSps : m_calSps;

    QSqlQuery q;
    // chunks.sqlite открыт вызывающей стадией? Нет — открываем сами:
    // embed уже закрыл свой коннект к этому моменту
    QString connName="semcal_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(m_indexPath);
    if(!db.open())
    {
        QSqlDatabase::removeDatabase(connName);
        return;
    }
    QSqlQuery w(db);
    // Чанков на заметку — по факту из свежей базы, а не оценка
    double cpn=m_calCpn;
    w.exec("SELECT COUNT(*), COUNT(DISTINCT note_id) FROM chunks");
    if(w.next() && w.value(1).toInt()>0)
        cpn=w.value(0).toDouble()/w.value(1).toDouble();
    if(cps>0.0)
    {
        w.prepare("INSERT OR REPLACE INTO meta VALUES('cal_cps', ?)");
        w.addBindValue(QString::number(cps, 'f', 2));
        w.exec();
    }
    if(cpn>0.0)
    {
        w.prepare("INSERT OR REPLACE INTO meta VALUES('cal_cpn', ?)");
        w.addBindValue(QString::number(cpn, 'f', 2));
        w.exec();
    }
    if(sps>0.0)
    {
        w.prepare("INSERT OR REPLACE INTO meta VALUES('cal_sps', ?)");
        w.addBindValue(QString::number(sps, 'f', 1));
        w.exec();
    }
    db.close();
    QSqlDatabase::removeDatabase(connName);
}


QString SemanticIndexer::estimateText(int notes, int audioFiles) const
{
    const bool rough=m_calCps<=0.0 || m_calCpn<=0.0;
    const double cpn=m_calCpn>0.0 ? m_calCpn : CAL_DEFAULT_CPN;
    const double cps=m_calCps>0.0 ? m_calCps : CAL_DEFAULT_CPS;
    const double sps=m_calSps>0.0 ? m_calSps : CAL_DEFAULT_SPS;
    const QString src=rough ? tr("first run, rough") : tr("from last run");

    const int estChunks=qMax(1, static_cast<int>(notes*cpn));
    const double embedMin=estimateMinutes(estChunks, cps);
    const double per1000=estimateMinutes(static_cast<int>(1000*cpn), cps);

    QString out=tr("Estimate: ~%1 chunks -> ~%2 min embed "
                   "(~%3 min per 1000 notes at %4 chunks/s, %5)")
                .arg(estChunks)
                .arg(embedMin<0.0 ? QStringLiteral("?") : QString::number(embedMin, 'f', 1))
                .arg(per1000<0.0 ? QStringLiteral("?") : QString::number(per1000, 'f', 1))
                .arg(QString::number(cps, 'f', 1))
                .arg(src);
    if(audioFiles>0)
    {
        const double audioMin=estimateMinutes(audioFiles, 1.0/sps);
        out+=tr("; + %1 audio files -> ~%2 min transcribe")
             .arg(audioFiles)
             .arg(audioMin<0.0 ? QStringLiteral("?") : QString::number(audioMin, 'f', 1));
    }
    return out;
}


void SemanticIndexer::run(void)
{
    m_cancel=false;
    m_runCps=-1.0;
    m_runSps=-1.0;

    // Калибровка прошлого прогона читается до chunk (он сносит meta)
    readCalibration();

    // Кэш /tokenize на весь прогон: chunk греет через общий кэш,
    // audit доедает из него же почти без HTTP
    QHash<QString, QVector<int>> tokCache;
    QMutex tokMutex;

    QElapsedTimer totalTimer;
    QElapsedTimer stageTimer;
    totalTimer.start();
    stageTimer.start();

    if(!runTranscribe())
    {
        emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("transcribe"))
                                           .arg(formatStageSecs(stageTimer.elapsed())));
        emit finished(false);
        return;
    }
    emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("transcribe"))
                                       .arg(formatStageSecs(stageTimer.restart())));
    if(m_cancel)
    {
        emit logLine(tr("Build cancelled by user."));
        emit finished(false);
        return;
    }
    if(!runChunk(&tokCache, &tokMutex))
    {
        emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("chunk"))
                                           .arg(formatStageSecs(stageTimer.elapsed())));
        emit finished(false);
        return;
    }
    emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("chunk"))
                                       .arg(formatStageSecs(stageTimer.restart())));
    if(m_cancel)
    {
        emit logLine(tr("Build cancelled by user."));
        emit finished(false);
        return;
    }
    if(!runEmbed())
    {
        emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("embed"))
                                           .arg(formatStageSecs(stageTimer.elapsed())));
        emit finished(false);
        return;
    }
    emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("embed"))
                                       .arg(formatStageSecs(stageTimer.restart())));
    if(m_cancel)
    {
        emit logLine(tr("Build cancelled by user."));
        emit finished(false);
        return;
    }
    if(!runAudit(&tokCache, &tokMutex))
    {
        emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("audit"))
                                           .arg(formatStageSecs(stageTimer.elapsed())));
        emit finished(false);
        return;
    }
    emit logLine(tr("Stage %1 took %2").arg(QStringLiteral("audit"))
                                       .arg(formatStageSecs(stageTimer.elapsed())));
    emit logLine(tr("Total build time: %1").arg(formatStageSecs(totalTimer.elapsed())));
    emit finished(true);
}


QList<SemanticIndexer::NoteRec> SemanticIndexer::walkXml(bool *ok, int *skippedCrypt)
{
    QList<NoteRec> records;

    if(ok!=nullptr)
        *ok=false;
    if(skippedCrypt!=nullptr)
        *skippedCrypt=0;

    QFile xmlFile(QDir(m_baseDir).filePath("mytetra.xml"));
    if(!xmlFile.open(QIODevice::ReadOnly))
    {
        emit logLine(tr("Cannot open mytetra.xml in %1").arg(m_baseDir));
        return records;
    }

    QDomDocument doc;
    QString xmlError;
    if(!doc.setContent(&xmlFile, &xmlError))
    {
        emit logLine(tr("mytetra.xml parse error: %1").arg(xmlError));
        return records;
    }

    // Рекурсия по веткам с цепочкой шифрования (как в probe)
    std::function<void(const QDomElement &, const QStringList &, bool)> walk;
    walk=[&](const QDomElement &node, const QStringList &path, bool cryptChain)
    {
        bool crypt=(node.attribute("crypt")==QStringLiteral("1")) || cryptChain;
        QString name=node.attribute("name");
        if(node.attribute("crypt")==QStringLiteral("1"))
            name=QStringLiteral("<шифровано>");
        QStringList here=path;
        if(!name.isEmpty())
            here << name;

        QDomElement rt=node.firstChildElement("recordtable");
        if(!rt.isNull())
        {
            QDomElement rec=rt.firstChildElement("record");
            while(!rec.isNull())
            {
                if(crypt || rec.attribute("crypt")==QStringLiteral("1"))
                {
                    if(skippedCrypt!=nullptr)
                        (*skippedCrypt)++;
                }
                else
                {
                    NoteRec r;
                    r.id=rec.attribute("id");
                    r.title=rec.attribute("name");
                    r.branch=here.join(" / ");
                    r.dir=rec.attribute("dir");
                    r.file=rec.attribute("file", "text.html");
                    if(r.file.isEmpty())
                        r.file=QStringLiteral("text.html");

                    // dir/file из mytetra.xml недоверенны: запись с
                    // выходом за base/ не индексируем, иначе внешний
                    // файл попал бы в индекс поиском (fix/343)
                    if(!SyncValidation::isSafeRecordDir(r.dir)
                       || !SyncValidation::isSafeFileName(r.file))
                        continue;

                    records << r;
                }
                rec=rec.nextSiblingElement("record");
            }
        }

        QDomElement child=node.firstChildElement("node");
        while(!child.isNull())
        {
            walk(child, here, crypt);
            child=child.nextSiblingElement("node");
        }
    };

    QDomElement content=doc.documentElement().firstChildElement("content");
    QDomElement top=content.firstChildElement("node");
    while(!top.isNull())
    {
        walk(top, QStringList(), false);
        top=top.nextSiblingElement("node");
    }

    if(ok!=nullptr)
        *ok=true;
    return records;
}


// Имена аудио заметки: voicenote-ссылки + loose-файлы каталога.
// file://-ссылки не транскрибируются (не синкаются — см. feat/274),
// loose-файлы подхватываются по расширению
static QStringList discoverAudioFiles(const QString &baseDir, const QString &noteDir,
                                     const QString &rawHtml)
{
    QStringList found;

    static QRegularExpression voiceRe("voicenote://([^\"#\\s'<>]+)");
    QRegularExpressionMatchIterator it=voiceRe.globalMatch(rawHtml);
    while(it.hasNext())
    {
        QString name=it.next().captured(1).split("?").first().split("/").last();
        if(!name.isEmpty() && !found.contains(name))
            found << name;
    }

    QDir dir(QDir(baseDir).filePath("base/"+noteDir));
    for(const QString &fn : dir.entryList(QDir::Files, QDir::Name))
        if(isIndexableAudio(fn) && !found.contains(fn))
            found << fn;

    return found;
}


bool SemanticIndexer::runTranscribe(void)
{
    emit progress("transcribe", 0, 0);

    bool ok=false;
    int skippedCrypt=0;
    QList<NoteRec> records=walkXml(&ok, &skippedCrypt);
    if(!ok)
        return false;

    emit logLine(tr("Notes found: %1, encrypted skipped: %2").arg(records.size()).arg(skippedCrypt));

    // Какие файлы вообще надо считать
    struct Job { QString dir; QString file; QString absPath; };
    QList<Job> jobs;
    for(const NoteRec &rec : records)
    {
        QString textPath=QDir(m_baseDir).filePath("base/"+rec.dir+"/"+rec.file);
        QFile f(textPath);
        QString raw=f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        for(const QString &fn : discoverAudioFiles(m_baseDir, rec.dir, raw))
        {
            QString ap=QDir(m_baseDir).absoluteFilePath("base/"+rec.dir+"/"+fn);
            if(QFileInfo::exists(ap))
                jobs << Job{rec.dir, fn, ap};
            else
                emit logLine(tr("Audio file missing: %1/%2").arg(rec.dir).arg(fn));
        }
    }

    emit logLine(tr("Audio files to transcribe: %1").arg(jobs.size()));
    emit progress("transcribe", 0, jobs.size());

    // Предварительная оценка всего прогона: заметки и аудио уже
    // известны, чанки — по калибровке (feat/304). Целевая аудитория
    // 5k+ заметок: молча уходить в получасовой прогон нельзя
    emit logLine(estimateText(records.size(), jobs.size()));

    if(jobs.isEmpty())
        return true;

    QString indexDir=QFileInfo(m_indexPath).absolutePath();
    QDir().mkpath(indexDir);
    QString tdbPath=QDir(indexDir).filePath("transcripts.sqlite");

    QString connName="semtr_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(tdbPath);
    if(!db.open())
    {
        emit logLine(tr("Cannot open transcripts cache: %1").arg(db.lastError().text()));
        return false;
    }
    QSqlQuery q(db);
    q.exec("CREATE TABLE IF NOT EXISTS transcripts(dir TEXT, file TEXT, mtime INTEGER, "
           "size INTEGER, engine TEXT, text TEXT, segs TEXT, PRIMARY KEY(dir, file, engine))");

    int done=0, fresh=0, wrote=0;
    QElapsedTimer transcribeTimer;
    transcribeTimer.start();
    for(const Job &job : jobs)
    {
        if(m_cancel)
            break;

        QFileInfo fi(job.absPath);
        q.prepare("SELECT mtime, size FROM transcripts WHERE dir=? AND file=? AND engine=?");
        q.addBindValue(job.dir);
        q.addBindValue(job.file);
        q.addBindValue(QString::fromLatin1(VoiceTranscriptRunner::ENGINE));
        bool cached=false;
        if(q.exec() && q.next())
            cached=(q.value(0).toLongLong()==fi.lastModified().toMSecsSinceEpoch()/1000 &&
                    q.value(1).toLongLong()==fi.size());
        if(cached)
        {
            done++;
            fresh++;
            emit progress("transcribe", done, jobs.size());
            continue;
        }

        // Прогон в этой же нити: finished/failed раннера гасят локальный цикл.
        // Отмена — тиком таймера (runner.cancel молча давит свой процесс,
        // сигналов при этом не шлет — ждать их нельзя)
        VoiceTranscriptRunner runner;
        QList<VoiceTranscriptSegment> segments;
        bool failed=true, finished=false;
        QEventLoop loop;
        QObject::connect(&runner, &VoiceTranscriptRunner::finished,
                         [&](const QList<VoiceTranscriptSegment> &s)
                         { segments=s; failed=false; finished=true; loop.quit(); });
        QObject::connect(&runner, &VoiceTranscriptRunner::failed,
                         [&](const QString &) { failed=true; finished=true; loop.quit(); });
        QTimer ticker;
        ticker.setInterval(300);
        QObject::connect(&ticker, &QTimer::timeout, [&]()
                         { if(m_cancel) loop.quit(); });
        ticker.start();
        runner.start(job.absPath);
        // Гонка: start() при отсутствующих сайдкарах (gigaam-пак не
        // установлен, напр. дефолтный Windows-портабл с одним tinyasr)
        // эмитит failed СИНХРОННО, до loop.exec(). quit() тогда тонет,
        // и exec() висит вечно (выход — только cancel по тикеру):
        // окно «висит на 0%», до chunk/embed дело не доходит.
        // На dev-стенде файлы gigaam-probe есть — путь асинхронен
        // и бага не видно. Не крутим цикл, если уже финишировали
        if(!finished)
            loop.exec();
        ticker.stop();

        if(m_cancel)
        {
            runner.cancel();
            break;
        }
        if(!finished || failed)
        {
            emit logLine(tr("Transcription failed, skipped: %1/%2").arg(job.dir).arg(job.file));
            done++;
            emit progress("transcribe", done, jobs.size());
            continue;
        }

        QString full=VoiceTranscript::fullText(segments);
        // Сегменты — JSON [[start_ms, end_ms, text]] (тот же формат,
        // что пишет probe: читается chunk-стадией и поиском)
        QJsonArray segsArr;
        for(const VoiceTranscriptSegment &s : segments)
        {
            QJsonArray row;
            row.append(static_cast<qint64>(s.startMs));
            row.append(static_cast<qint64>(s.endMs));
            row.append(s.text);
            segsArr.append(row);
        }
        QString segsJson=QString::fromUtf8(QJsonDocument(segsArr).toJson(QJsonDocument::Compact));

        q.prepare("INSERT OR REPLACE INTO transcripts VALUES(?,?,?,?,?,?,?)");
        q.addBindValue(job.dir);
        q.addBindValue(job.file);
        q.addBindValue(fi.lastModified().toMSecsSinceEpoch()/1000);
        q.addBindValue(fi.size());
        q.addBindValue(QString::fromLatin1(VoiceTranscriptRunner::ENGINE));
        q.addBindValue(full);
        q.addBindValue(segsJson);
        q.exec();

        done++;
        wrote++;
        emit logLine(tr("Transcribed %1/%2: %3 chars").arg(job.dir).arg(job.file).arg(full.length()));
        emit progress("transcribe", done, jobs.size());
    }

    db.close();
    QSqlDatabase::removeDatabase(connName);

    if(m_cancel)
    {
        emit logLine(tr("Transcription cancelled, cached: %1").arg(fresh+wrote));
        return true; // Отмена — не ошибка стадии, run() остановится сам
    }
    emit logLine(tr("Transcription done: %1, cached: %2, new: %3").arg(done).arg(fresh).arg(wrote));
    // Секунд на файл — калибровка следующего прогона (только свежие,
    // кэш в замер не входит). Ноль файлов — калибровку не трогаем
    if(wrote>0)
        m_runSps=transcribeTimer.elapsed()/1000.0/wrote;
    return true;
}


bool SemanticIndexer::loadDenseWeights(QVector<float> &matW, QVector<float> &vecB)
{
    // Веса рядом с индексом (те же файлы, что ест движок).
    // Нет на месте — тянем из probe-каталога (там их пишет экспорт
    // probe) и КЛАДЕМ рядом с индексом копией: поиску они нужны
    // там же. Источник — в лог открытым текстом, не молча
    QString indexDir=QFileInfo(m_indexPath).absolutePath();
    QString wPath=QDir(indexDir).filePath("dense_w.f32");
    QString bPath=QDir(indexDir).filePath("dense_b.f32");

    if(!QFileInfo::exists(wPath) || !QFileInfo::exists(bPath))
    {
        // Источник Dense-весов: env выше всего, дальше пак (ai/embed
        // рядом с бинарником), иначе стенд разработчика (feat/309)
        QString probeDir=qEnvironmentVariable("SEMSIDE_PROBE");
        if(probeDir.isEmpty())
        {
            const QString packed=QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("ai/embed"));
            probeDir=QFileInfo::exists(packed)
                     ? packed : QStringLiteral("/media/user/m2data/kasya-probe");
        }
        QString srcW=QDir(probeDir).filePath("dense_w.f32");
        QString srcB=QDir(probeDir).filePath("dense_b.f32");
        if(QFileInfo::exists(srcW) && QFileInfo::exists(srcB) &&
           QFile::copy(srcW, wPath) && QFile::copy(srcB, bPath))
            emit logLine(tr("Dense weights copied next to index from %1").arg(probeDir));
    }

    // Формат probe-экспорта: raw float32 LE без заголовка
    QFile wFile(wPath);
    QFile bFile(bPath);

    if(!wFile.open(QIODevice::ReadOnly) || !bFile.open(QIODevice::ReadOnly))
    {
        emit logLine(tr("Dense weights not found next to index (need dense_w.f32 + dense_b.f32)"));
        return false;
    }

    QByteArray wData=wFile.readAll();
    QByteArray bData=bFile.readAll();
    const int dim=SemanticSearchEngine::DIM;

    if(wData.size()!=dim*dim*4 || bData.size()!=dim*4)
    {
        emit logLine(tr("Bad Dense weights size"));
        return false;
    }

    matW.resize(dim*dim);
    vecB.resize(dim);
    memcpy(matW.data(), wData.constData(), wData.size());
    memcpy(vecB.data(), bData.constData(), bData.size());
    return true;
}


// Расшифровки заметки: сначала кэш transcripts.sqlite, потом
// loose-файлы <аудио>.transcript.txt (их пишет приложение, см. 281).
// Вшитая в текст расшифровка глушит оба источника (антидубль)
// Счетчики пропусков — в лог итогом, чтобы было видно куда делись
// файлы (встроено в текст / пустая расшифровка)
struct VoiceSkip { int inlined=0; int empty=0; };

static QList<SemanticTextBlock> voiceBlocks(const QString &noteDirRel, const QString &noteDirAbs,
                                            const QString &rawHtml, QSqlDatabase &tdb,
                                            VoiceSkip *skip=nullptr)
{
    QList<SemanticTextBlock> out;

    QMap<QString, QList<SemanticTextBlock>> byFile;

    QSqlQuery q(tdb);
    q.exec("SELECT dir, file, text, segs FROM transcripts WHERE text <> ''");
    while(q.next())
    {
        if(q.value(0).toString()!=noteDirRel)
            continue;
        QString fn=q.value(1).toString();
        if(rawHtml.contains("[аудио: "+fn))
        {
            if(skip!=nullptr)
                skip->inlined++;
            continue; // Уже вшита приложением — кэш не дублируем
        }

        QList<SemanticTextBlock> segs;
        bool parsed=false;
        QJsonDocument doc=QJsonDocument::fromJson(q.value(3).toString().toUtf8());
        if(doc.isArray())
        {
            for(const QJsonValue &v : doc.array())
            {
                QJsonArray row=v.toArray();
                if(row.size()<3)
                    continue;
                qint64 s=row[0].toVariant().toLongLong();
                qint64 e=row[1].toVariant().toLongLong();
                QString t=row[2].toString().trimmed();
                if(t.isEmpty())
                    continue;
                SemanticTextBlock b;
                b.kind=QStringLiteral("text");
                if(s>=0 && e>s)
                    b.text=QString("[аудио: %1 %2]\n%3").arg(fn)
                             .arg(VoiceTranscript::formatRange(s, e)).arg(t);
                else
                    b.text=QString("[аудио: %1]\n%2").arg(fn).arg(t);
                segs << b;
            }
            parsed=!segs.isEmpty();
        }
        QString cachedText=q.value(2).toString().trimmed();
        if(cachedText.isEmpty())
        {
            if(skip!=nullptr)
                skip->empty++;
            continue;
        }
        if(!parsed && !cachedText.isEmpty())
        {
            SemanticTextBlock b;
            b.kind=QStringLiteral("text");
            b.text=QString("[аудио: %1]\n%2").arg(fn).arg(cachedText);
            segs << b;
        }
        if(!segs.isEmpty())
            byFile[fn]=segs;
    }

    // Фолбэк вложений-приложений поверх кэша нет — наоборот:
    // кэш свежее (mismatch mtime чистится транскрибацией), файл —
    // только если кэша по этому аудио нет
    QDir dir(noteDirAbs);
    for(const QString &fn : dir.entryList(QStringList() << "*.transcript.txt", QDir::Files))
    {
        QString base=fn.left(fn.length()-QString(".transcript.txt").length());
        if(byFile.contains(base) || rawHtml.contains("[аудио: "+base))
        {
            if(skip!=nullptr && rawHtml.contains("[аудио: "+base))
                skip->inlined++;
            continue;
        }
        QFile f(dir.absoluteFilePath(fn));
        if(!f.open(QIODevice::ReadOnly))
            continue;
        QString t=QString::fromUtf8(f.readAll()).trimmed();
        if(t.isEmpty())
        {
            if(skip!=nullptr)
                skip->empty++;
            continue;
        }
        SemanticTextBlock b;
        b.kind=QStringLiteral("text");
        b.text=QString("[аудио: %1]\n%2").arg(base).arg(t);
        byFile[base]=QList<SemanticTextBlock>() << b;
    }

    for(auto it=byFile.constBegin(); it!=byFile.constEnd(); ++it)
        out+=it.value();
    return out;
}


// Воркер пула (см. ChunkPackParam в заголовке): нарезка своей пачки.
// Клиент сайдкара и коннект transcripts — свои на пачку, кэш
// токенизатора — общий. Сигналов из потока пула нет, итог — возврат.
// При cancel — частичный возврат, это норма
QList<SemanticIndexer::ChunkedNote> SemanticIndexer::chunkPack(ChunkPackParam param)
{
    QList<ChunkedNote> out;

    SemanticSidecarClient client;
    client.configure(param.serverUrl);
    ServerSemanticTokenizer tok(&client, param.tokCache, param.tokMutex);

    // Свой коннект к кэшу расшифровок на пачку (QSqlDatabase —
    // по одному соединению на поток)
    QString tconnName;
    QSqlDatabase tdb;
    bool haveTranscripts=false;
    if(!param.transcriptsPath.isEmpty())
    {
        tconnName="semtrxp_"+QUuid::createUuid().toString();
        tdb=QSqlDatabase::addDatabase("QSQLITE", tconnName);
        tdb.setDatabaseName(param.transcriptsPath);
        haveTranscripts=tdb.open();
    }

    for(const NoteRec &rec : param.records)
    {
        if(param.cancel!=nullptr && param.cancel->load())
            break;

        ChunkedNote cn;
        cn.id=rec.id;
        cn.dir=rec.dir;
        cn.title=rec.title;
        cn.branch=rec.branch;

        QString textPath=QDir(param.baseDir).filePath("base/"+rec.dir+"/"+rec.file);
        QFile f(textPath);
        if(!f.open(QIODevice::ReadOnly))
        {
            cn.missing=true;
            cn.warnings << QString("нет файла: %1").arg(rec.id);
            out << cn;
            if(param.done!=nullptr)
                param.done->fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        QString raw=QString::fromUtf8(f.readAll());

        QList<SemanticTextBlock> blocks;
        QStringList warnings;
        if(rec.file.endsWith(".html"))
            blocks=SemanticChunker::extractBlocks(raw, &warnings);
        else if(!raw.trimmed().isEmpty())
        {
            SemanticTextBlock b;
            b.kind=QStringLiteral("text");
            b.text=raw.trimmed();
            blocks << b;
        }

        for(const QString &w : warnings)
            cn.warnings << QString("%1: %2").arg(rec.id).arg(w);

        // Расшифровки — обычными кирпичиками (маркер [аудио: файл],
        // дальше общий чанкер)
        if(haveTranscripts)
        {
            VoiceSkip skip;
            QList<SemanticTextBlock> vb=voiceBlocks(
                rec.dir, QDir(param.baseDir).absoluteFilePath("base/"+rec.dir),
                raw, tdb, &skip);
            blocks+=vb;
            cn.voiceBlocks=vb.size();
            cn.voiceInlined=skip.inlined;
            cn.voiceEmpty=skip.empty;
        }

        if(blocks.isEmpty())
        {
            cn.empty=true;
            out << cn;
            if(param.done!=nullptr)
                param.done->fetch_add(1, std::memory_order_relaxed);
            continue;
        }

        SemanticChunkResult r=SemanticChunker::chunkNote(rec.title, rec.branch, blocks, tok);
        if(r.chunks.isEmpty())
        {
            cn.empty=true;
            out << cn;
            if(param.done!=nullptr)
                param.done->fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        for(const QString &w : r.warnings)
            cn.warnings << QString("%1: %2").arg(rec.id).arg(w);

        cn.chunks=r.chunks;
        cn.tokens.reserve(r.chunks.size());
        for(const QString &c : r.chunks)
            cn.tokens << tok.count(c);
        out << cn;
        if(param.done!=nullptr)
            param.done->fetch_add(1, std::memory_order_relaxed);
    }

    if(haveTranscripts)
    {
        tdb.close();
        QSqlDatabase::removeDatabase(tconnName);
    }
    return out;
}


bool SemanticIndexer::runChunk(QHash<QString, QVector<int>> *tokCache, QMutex *tokMutex)
{
    emit progress("chunk", 0, 0);

    SemanticSidecarClient client;
    client.configure(m_serverUrl);
    QString healthError;
    if(!client.checkHealth(&healthError))
    {
        emit logLine(tr("Embeddings are unreachable, token counting needs them: %1").arg(healthError));
        return false;
    }

    bool ok=false;
    int skippedCrypt=0;
    QList<NoteRec> records=walkXml(&ok, &skippedCrypt);
    if(!ok)
        return false;

    emit logLine(tr("Notes found: %1, encrypted skipped: %2").arg(records.size()).arg(skippedCrypt));

    // Дубли id в XML — сразу здесь, раньше ловились по ходу дела
    QSet<QString> seenIds;
    QList<NoteRec> uniq;
    QStringList dupeLog;
    uniq.reserve(records.size());
    for(const NoteRec &rec : records)
    {
        if(seenIds.contains(rec.id))
        {
            dupeLog << QString("дубль записи в XML, пропуск: %1").arg(rec.id);
            continue;
        }
        seenIds.insert(rec.id);
        uniq << rec;
    }
    records.swap(uniq);

    QString indexDir=QFileInfo(m_indexPath).absolutePath();
    QDir().mkpath(indexDir);

    // Кэш расшифровок (пишет transcribe-стадия): нет файла —
    // обычная текстовая база, молча без него
    QString tdbPath=QDir(indexDir).filePath("transcripts.sqlite");
    QString transcriptsPath=QFileInfo::exists(tdbPath) ? tdbPath : QString();

    // Пул по пачкам записей: стадия упирается в HTTP /tokenize,
    // не в CPU, так что потоков берем с запасом, но сайдкар
    // не резиновый — потолок 8. Запись в SQLite серийно ниже
    int workers=qBound(2, QThread::idealThreadCount(), 8);
    QThreadPool pool;
    pool.setMaxThreadCount(qMax(1, workers));

    std::atomic<int> done{0};
    QList<QFuture<QList<ChunkedNote>>> futures;
    if(!records.isEmpty())
    {
        int packSize=(records.size()+workers-1)/workers;
        for(int w=0; w*packSize<records.size(); w++)
        {
            ChunkPackParam p;
            p.records=records.mid(w*packSize, packSize);
            p.baseDir=m_baseDir;
            p.serverUrl=m_serverUrl;
            p.transcriptsPath=transcriptsPath;
            p.tokCache=tokCache;
            p.tokMutex=tokMutex;
            p.cancel=&m_cancel;
            p.done=&done;
            futures << QtConcurrent::run(&pool, &SemanticIndexer::chunkPack, p);
        }
    }
    emit logLine(tr("Chunk workers: %1").arg(futures.size()));

    bool allDone=false;
    while(!allDone)
    {
        QThread::msleep(50);
        emit progress("chunk", done.load(), records.size());
        allDone=true;
        for(const QFuture<QList<ChunkedNote>> &fu : futures)
            if(!fu.isFinished())
            {
                allDone=false;
                break;
            }
    }

    // Результаты в порядке пачек, внутри пачки — порядок записей
    QList<ChunkedNote> notes;
    for(QFuture<QList<ChunkedNote>> &fu : futures)
        notes+=fu.result();

    if(m_cancel)
    {
        emit logLine(tr("Chunking cancelled"));
        return true;
    }

    QString connName="semch_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(m_indexPath);
    if(!db.open())
    {
        emit logLine(tr("Cannot open index for writing: %1").arg(db.lastError().text()));
        return false;
    }

    // Пересборка с нуля как в probe (дельта — на embed-стадии)
    QSqlQuery q(db);
    q.exec("DROP TABLE IF EXISTS chunks");
    q.exec("CREATE TABLE chunks(id INTEGER PRIMARY KEY, note_id TEXT, dir TEXT, "
           "title TEXT, branch TEXT, pos INTEGER, tokens INTEGER, text TEXT, vec BLOB)");
    q.exec("CREATE INDEX idx_note ON chunks(note_id)");
    q.exec("DROP TABLE IF EXISTS meta");
    q.exec("CREATE TABLE meta(key TEXT PRIMARY KEY, val TEXT)");

    int missing=0, empty=0, notesOk=0, nChunks=0, nVoice=0;
    int voiceInlined=0, voiceEmpty=0;
    QStringList log=dupeLog;

    // Одна транзакция на все вставки вместо autocommit на строку
    db.transaction();
    for(const ChunkedNote &cn : notes)
    {
        if(cn.missing)
        {
            missing++;
            log+=cn.warnings;
            continue;
        }
        if(cn.empty)
        {
            empty++;
            continue;
        }
        log+=cn.warnings;

        for(int pos=0; pos<cn.chunks.size(); pos++)
        {
            q.prepare("INSERT INTO chunks(note_id,dir,title,branch,pos,tokens,text,vec)"
                      " VALUES(?,?,?,?,?,?,?,NULL)");
            q.addBindValue(cn.id);
            q.addBindValue(cn.dir);
            q.addBindValue(cn.title);
            q.addBindValue(cn.branch);
            q.addBindValue(pos);
            q.addBindValue(cn.tokens.value(pos, -1));
            q.addBindValue(cn.chunks.at(pos));
            q.exec();
        }
        notesOk++;
        nChunks+=cn.chunks.size();
        nVoice+=cn.voiceBlocks;
        voiceInlined+=cn.voiceInlined;
        voiceEmpty+=cn.voiceEmpty;
    }

    q.prepare("INSERT INTO meta VALUES('prompt_query',?)");
    q.addBindValue("Instruct: Given a query, retrieve relevant passages\nQuery: ");
    q.exec();
    q.prepare("INSERT INTO meta VALUES('budget', ?)");
    q.addBindValue(QString("%1/%2").arg(SemanticChunker::TARGET_SIZE).arg(SemanticChunker::HARD_BUDGET));
    q.exec();
    q.prepare("INSERT INTO meta VALUES('native', ?)");
    q.addBindValue("1");
    q.exec();
    db.commit();
    db.close();
    QSqlDatabase::removeDatabase(connName);

    emit logLine(tr("Notes indexed: %1, chunks: %2").arg(notesOk).arg(nChunks));
    // Точная картина после чанкера (feat/304): оценка выше была
    // по калибровке, теперь счет известен — минуты уточняются
    {
        const double cps=m_calCps>0.0 ? m_calCps : CAL_DEFAULT_CPS;
        const double exactMin=estimateMinutes(nChunks, cps);
        const QString src=(m_calCps>0.0) ? tr("from last run") : tr("first run, rough");
        emit logLine(tr("Exact: %1 chunks -> ~%2 min embed at %3 chunks/s (%4)")
                     .arg(nChunks)
                     .arg(exactMin<0.0 ? QStringLiteral("?") : QString::number(exactMin, 'f', 1))
                     .arg(QString::number(cps, 'f', 1))
                     .arg(src));
    }
    emit logLine(tr("Missing files: %1, empty: %2, voice blocks: %3").arg(missing).arg(empty).arg(nVoice));
    if(voiceInlined>0 || voiceEmpty>0)
        emit logLine(tr("Voice skipped: already inline %1, empty transcripts %2")
                     .arg(voiceInlined).arg(voiceEmpty));
    if(tokCache!=nullptr)
        emit logLine(tr("Tokenizer cache: %1 entries (shared with audit)").arg(tokCache->size()));
    emit logLine(tr("--- warnings (first 30) ---"));
    for(int i=0; i<qMin(30, log.size()); i++)
        emit logLine(" "+log[i]);
    if(log.size()>30)
        emit logLine(tr("... %1 more").arg(log.size()-30));
    emit progress("chunk", records.size(), records.size());
    return true;
}

bool SemanticIndexer::runEmbed(void)
{
    emit progress("embed", 0, 0);

    QVector<float> matW, vecB;
    if(!loadDenseWeights(matW, vecB))
        return false;

    SemanticSidecarClient client;
    client.configure(m_serverUrl);
    QString healthError;
    if(!client.checkHealth(&healthError))
    {
        emit logLine(tr("Embeddings are unreachable: %1").arg(healthError));
        return false;
    }

    QString connName="semem_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(m_indexPath);
    if(!db.open())
    {
        emit logLine(tr("Cannot open index: %1").arg(db.lastError().text()));
        return false;
    }

    QSqlQuery q(db);
    q.exec("SELECT id, text FROM chunks WHERE vec IS NULL ORDER BY id");
    struct Row { qint64 id; QString text; };
    QList<Row> rows;
    while(q.next())
        rows << Row{q.value(0).toLongLong(), q.value(1).toString()};

    emit logLine(tr("Chunks to vectorize: %1").arg(rows.size()));
    if(rows.isEmpty())
    {
        db.close();
        QSqlDatabase::removeDatabase(connName);
        return true;
    }

    const int dim=SemanticSearchEngine::DIM;
    const int batch=16;
    int done=0;
    QStringList poison;

    // Живой замер скорости: ETA после каждого батча, веха в лог
    // каждые 10% (спам строками на чанк при 20k чанков никому не нужен)
    QElapsedTimer embedTimer;
    embedTimer.start();
    int nextMilestone=10;

    // Один батч целиком; битый батч — бисекция до конкретных чанков
    std::function<bool(const QList<Row> &, QList<QVector<float>> &)> postBatch;
    postBatch=[&](const QList<Row> &part, QList<QVector<float>> &out) -> bool
    {
        QStringList texts;
        for(const Row &r : part)
            texts << r.text;
        QList<QVector<float>> raw;
        QString error;
        if(!client.embedTexts(texts, raw, dim, &error))
        {
            emit logLine(tr("Embed batch failed: %1").arg(error.left(100)));
            return false;
        }
        out.clear();
        for(const QVector<float> &v : raw)
            out << SemanticSearchEngine::applyDense(v, matW, vecB);
        return true;
    };

    for(int i=0; i<rows.size(); i+=batch)
    {
        if(m_cancel)
            break;

        QList<Row> part=rows.mid(i, batch);
        QList<QVector<float>> vecs;
        if(postBatch(part, vecs))
        {
            for(int k=0; k<part.size(); k++)
            {
                QByteArray blob(reinterpret_cast<const char *>(vecs[k].constData()),
                                dim*static_cast<int>(sizeof(float)));
                q.prepare("UPDATE chunks SET vec=? WHERE id=?");
                q.addBindValue(blob);
                q.addBindValue(part[k].id);
                q.exec();
            }
            done+=part.size();
        }
        else
        {
            // Бисекция: спускаемся до конкретных отравленных чанков
            emit logLine(tr("Batch %1 broken, bisecting...").arg(i));
            int okCount=0;
            QList<QList<Row>> stack;
            stack << part;
            while(!stack.isEmpty())
            {
                QList<Row> cur=stack.takeLast();
                if(m_cancel)
                    break;
                if(cur.size()>1)
                {
                    if(postBatch(cur, vecs))
                    {
                        for(int k=0; k<cur.size(); k++)
                        {
                            QByteArray blob(reinterpret_cast<const char *>(vecs[k].constData()),
                                            dim*static_cast<int>(sizeof(float)));
                            q.prepare("UPDATE chunks SET vec=? WHERE id=?");
                            q.addBindValue(blob);
                            q.addBindValue(cur[k].id);
                            q.exec();
                        }
                        okCount+=cur.size();
                        continue;
                    }
                    stack << cur.mid(0, cur.size()/2) << cur.mid(cur.size()/2);
                }
                else
                {
                    if(postBatch(cur, vecs))
                    {
                        QByteArray blob(reinterpret_cast<const char *>(vecs[0].constData()),
                                        dim*static_cast<int>(sizeof(float)));
                        q.prepare("UPDATE chunks SET vec=? WHERE id=?");
                        q.addBindValue(blob);
                        q.addBindValue(cur[0].id);
                        q.exec();
                        okCount++;
                    }
                    else
                    {
                        poison << QString::number(cur[0].id);
                        emit logLine(tr("Poison chunk %1 skipped").arg(cur[0].id));
                    }
                }
            }
            done+=okCount;
        }
        // ETA по живой скорости (первые полсекунды — тишина, рано)
        QString eta;
        double rate=0.0;
        const double elapsedS=embedTimer.elapsed()/1000.0;
        if(done>0 && elapsedS>0.5)
        {
            rate=done/elapsedS;
            eta=formatEta(static_cast<qint64>((rows.size()-done)/rate*1000.0));
        }
        emit progress("embed", done, rows.size(), eta);
        const int pct=rows.size()>0 ? done*100/rows.size() : 100;
        if(pct>=nextMilestone && done<rows.size())
        {
            emit logLine(tr("Embed %1/%2 (%3%), %4 chunks/s, ETA %5")
                         .arg(done).arg(rows.size()).arg(pct)
                         .arg(QString::number(rate, 'f', 1))
                         .arg(eta.isEmpty() ? QStringLiteral("?") : eta));
            nextMilestone+=10;
        }
    }

    if(m_cancel)
    {
        emit logLine(tr("Embedding cancelled at %1/%2").arg(done).arg(rows.size()));
        db.close();
        QSqlDatabase::removeDatabase(connName);
        return true;
    }

    if(!poison.isEmpty())
    {
        q.prepare("INSERT OR REPLACE INTO meta VALUES('poison_chunks', ?)");
        q.addBindValue(poison.join(","));
        q.exec();
    }

    q.exec("SELECT COUNT(*) FROM chunks WHERE vec IS NULL");
    int left=q.next() ? q.value(0).toInt() : -1;
    q.exec("SELECT COUNT(DISTINCT note_id) FROM chunks WHERE vec IS NOT NULL");
    int covered=q.next() ? q.value(0).toInt() : 0;

    db.close();
    QSqlDatabase::removeDatabase(connName);

    emit logLine(tr("Embedded: %1, left without vectors: %2, notes covered: %3")
                 .arg(done).arg(left).arg(covered));
    // Живая скорость этого прогона — калибровка следующего
    if(done>0 && embedTimer.elapsed()>0)
        m_runCps=done/(embedTimer.elapsed()/1000.0);
    writeCalibration();
    return true;
}


bool SemanticIndexer::runAudit(QHash<QString, QVector<int>> *tokCache, QMutex *tokMutex)
{
    emit progress("audit", 0, 0);

    SemanticSidecarClient client;
    client.configure(m_serverUrl);
    // Тот же кэш, что грел chunk: повторные подсчеты — без HTTP
    ServerSemanticTokenizer tok(&client, tokCache, tokMutex);

    QString connName="semau_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(m_indexPath);
    if(!db.open())
    {
        emit logLine(tr("Cannot open index: %1").arg(db.lastError().text()));
        return false;
    }

    // Заметки с чанками и векторами
    struct Note { QString title; QString branch; QString dir; QList<QVector<float>> vecs; int tokens=0; QStringList texts; };
    QMap<QString, Note> notes;
    QSqlQuery q(db);
    q.exec("SELECT note_id,title,branch,dir,tokens,vec,text FROM chunks ORDER BY note_id");
    while(q.next())
    {
        QString nid=q.value(0).toString();
        Note &n=notes[nid];
        n.title=q.value(1).toString();
        n.branch=q.value(2).toString();
        n.dir=q.value(3).toString();
        n.tokens+=q.value(4).toInt();
        n.texts << q.value(6).toString();
        QByteArray blob=q.value(5).toByteArray();
        const int dim=SemanticSearchEngine::DIM;
        if(blob.size()==dim*4)
        {
            QVector<float> v(dim);
            memcpy(v.data(), blob.constData(), blob.size());
            n.vecs << v;
        }
    }
    emit logLine(tr("Notes in index: %1").arg(notes.size()));
    if(notes.isEmpty())
    {
        db.close();
        QSqlDatabase::removeDatabase(connName);
        return true;
    }

    // Центроиды для почти-дублей
    QStringList ids=notes.keys();
    int dim=SemanticSearchEngine::DIM;
    QVector<double> centr(ids.size()*dim, 0.0);
    for(int k=0; k<ids.size(); k++)
    {
        const QList<QVector<float>> &vecs=notes[ids[k]].vecs;
        if(vecs.isEmpty())
            continue;
        for(const QVector<float> &v : vecs)
            for(int i=0; i<dim; i++)
                centr[k*dim+i]+=v[i]/vecs.size();
        double norm=0.0;
        for(int i=0; i<dim; i++)
            norm+=centr[k*dim+i]*centr[k*dim+i];
        norm=qSqrt(norm);
        if(norm>0)
            for(int i=0; i<dim; i++)
                centr[k*dim+i]/=norm;
    }

    // Связность чанков внутри заметок + p5 базы
    QMap<QString, double> cohOf;
    for(const QString &nid : ids)
    {
        const QList<QVector<float>> &vecs=notes[nid].vecs;
        if(vecs.size()<2)
            continue;
        double sum=0.0;
        int pairs=0;
        for(int i=0; i<vecs.size(); i++)
            for(int j=i+1; j<vecs.size(); j++)
            {
                double s=0.0;
                for(int d=0; d<dim; d++)
                    s+=static_cast<double>(vecs[i][d])*vecs[j][d];
                sum+=s;
                pairs++;
            }
        if(pairs>0)
            cohOf[nid]=sum/pairs;
    }
    QList<double> cohVals=cohOf.values();
    std::sort(cohVals.begin(), cohVals.end());
    double cohThr=0.65;
    if(!cohVals.isEmpty())
        cohThr=qMin(0.65, cohVals[cohVals.size()/20]);

    emit logLine(tr("Diversity threshold (p5): %1").arg(cohThr, 0, 'f', 3));

    struct Scored { QString id; int score; QString grade; int chunks; int tokens; int heads; double coh; int junk; QStringList reasons; };
    QList<Scored> results;
    QMap<QString, int> dist;

    int processed=0;
    for(const QString &nid : ids)
    {
        if(m_cancel)
            break;

        const Note &n=notes[nid];
        int score=100;
        int junk=0;
        QStringList reasons;

        // Структурные сигналы: перечитываем исходник
        int nHeads=0, maxBlock=0, nBlocks=0;
        QString textPath=QDir(m_baseDir).filePath("base/"+n.dir+"/text.html");
        QFile f(textPath);
        if(f.open(QIODevice::ReadOnly))
        {
            QString raw=QString::fromUtf8(f.readAll());
            nHeads=raw.count(QRegularExpression("(?i)<h[1-6][\\s>]"));
            QList<SemanticTextBlock> blocks=SemanticChunker::extractBlocks(raw);
            nBlocks=blocks.size();
            for(const SemanticTextBlock &b : blocks)
                maxBlock=qMax(maxBlock, tok.count(b.text));
        }

        int nChunks=0;
        {
            QSqlQuery cq(db);
            cq.prepare("SELECT COUNT(*) FROM chunks WHERE note_id=?");
            cq.addBindValue(nid);
            if(cq.exec() && cq.next())
                nChunks=cq.value(0).toInt();
        }

        if(nChunks>=SemanticChunker::MAX_CHUNKS_PER_NOTE)
        {
            score-=25;
            reasons << QString("простыня: хвост обрезан лимитом %1 чанков — в поиске только начало")
                           .arg(SemanticChunker::MAX_CHUNKS_PER_NOTE);
        }
        if(nHeads==0 && n.tokens>1500)
        {
            score-=20;
            reasons << QString("длинная (%1 ток.) без единого заголовка — хуже ищется, разбей на разделы").arg(n.tokens);
        }
        else if(nHeads==0 && n.tokens>500)
        {
            score-=10;
            reasons << QString("средняя (%1 ток.) без заголовков").arg(n.tokens);
        }
        // Word-salad: генераторный мусор почти не повторяет слова.
        // Порог консервативный (TTR>0.85 при 300+ токенах и без структуры):
        // живой текст, даже плотный, переиспользует слова. Глоссарий
        // со структурой сюда не попадает (правило справочник-перечень ниже
        // такие щадит, а тут нужен nHeads<5)
        double ttr=SemanticChunker::typeTokenRatio(n.texts.join("\n"));
        if(n.tokens>300 && nHeads<5 && ttr>0.85)
        {
            junk=1;
            score-=40;
            reasons << QString("word-salad (лексическое разнообразие %1 при %2 ток.): "
                               "генераторный мусор, из смыслового поиска исключена")
                           .arg(ttr, 0, 'f', 2).arg(n.tokens);
        }
        if(maxBlock>1000)
        {
            score-=15;
            reasons << QString("стена текста одним куском (%1 ток.)").arg(maxBlock);
        }
        if(cohOf.contains(nid) && cohOf[nid]<cohThr)
        {
            if(nHeads>=5)
                reasons << QString("справочник-перечень (связность %1, заголовков %2): резать не надо, "
                                    "поиск отдаёт кусками — так и должно быть")
                             .arg(cohOf[nid], 0, 'f', 2).arg(nHeads);
            else
            {
                score-=20;
                reasons << QString("разношёрстная (связность чанков %1 при пороге %2) — несколько тем, разбей по смыслу")
                             .arg(cohOf[nid], 0, 'f', 2).arg(cohThr, 0, 'f', 2);
            }
        }

        // Почти-дубль другой заметки?
        int selfIdx=ids.indexOf(nid);
        int bestJ=-1;
        double bestSim=-2.0;
        for(int j=0; j<ids.size(); j++)
        {
            if(j==selfIdx)
                continue;
            double s=0.0;
            for(int d=0; d<dim; d++)
                s+=centr[selfIdx*dim+d]*centr[j*dim+d];
            if(s>bestSim)
            {
                bestSim=s;
                bestJ=j;
            }
        }
        if(bestJ>=0 && bestSim>0.93)
        {
            score-=10;
            reasons << QString("почти дубль заметки «%1» (сходство %2) — кандидаты на слияние")
                             .arg(notes[ids[bestJ]].title.left(40)).arg(bestSim, 0, 'f', 2);
        }

        score=qMax(0, score);
        QString grade=(score>=80) ? QStringLiteral("хорошо") : (score>=50 ? QStringLiteral("так себе") : QStringLiteral("плохо"));
        dist[grade]++;
        Scored s{nid, score, grade, nChunks, n.tokens, nHeads,
                 cohOf.contains(nid) ? cohOf[nid] : -1.0, junk, reasons};
        results << s;
        processed++;
        emit progress("audit", processed, ids.size());
    }

    if(m_cancel)
    {
        emit logLine(tr("Audit cancelled"));
        db.close();
        QSqlDatabase::removeDatabase(connName);
        return true;
    }

    std::sort(results.begin(), results.end(),
              [](const Scored &a, const Scored &b)
              { return a.score!=b.score ? a.score<b.score : a.tokens>b.tokens; });

    QSqlQuery w(db);
    w.exec("DROP TABLE IF EXISTS note_scores");
    w.exec("CREATE TABLE note_scores(note_id TEXT PRIMARY KEY, title TEXT, score INTEGER, "
           "grade TEXT, chunks INTEGER, tokens INTEGER, heads INTEGER, coherence REAL, junk INTEGER, reasons TEXT)");
    for(const Scored &r : results)
    {
        w.prepare("INSERT INTO note_scores VALUES(?,?,?,?,?,?,?,?,?,?)");
        w.addBindValue(r.id);
        w.addBindValue(notes[r.id].title);
        w.addBindValue(r.score);
        w.addBindValue(r.grade);
        w.addBindValue(r.chunks);
        w.addBindValue(r.tokens);
        w.addBindValue(r.heads);
        w.addBindValue(r.coh);
        w.addBindValue(r.junk);
        w.addBindValue(r.reasons.join("\n"));
        w.exec();
    }
    db.close();
    QSqlDatabase::removeDatabase(connName);

    // Отчет рядом с индексом: худшие сверху
    QString indexDir=QFileInfo(m_indexPath).absolutePath();
    QFile report(QDir(indexDir).filePath("audit.md"));
    if(report.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QTextStream out(&report);
        out.setCodec("UTF-8");
        out << "# Аудит заметок (рейтинг чанкера)\n\n";
        out << QString("Заметок: %1 (хорошо %2, так себе %3, плохо %4).\n\n")
                  .arg(results.size()).arg(dist.value(QString("хорошо")))
                  .arg(dist.value(QString("так себе"))).arg(dist.value(QString("плохо")));
        for(const Scored &r : results)
        {
            if(r.grade==QStringLiteral("хорошо") && r.score==100)
                continue;
            out << QString("## %1 — %2\n").arg(r.score).arg(notes[r.id].title);
            out << QString("ветка: `%1`, чанков: %2, токенов: %3, заголовков: %4")
                      .arg(notes[r.id].branch).arg(r.chunks).arg(r.tokens).arg(r.heads);
            if(r.coh>=0)
                out << QString(", связность %1").arg(r.coh, 0, 'f', 2);
            out << "\n";
            if(r.reasons.isEmpty())
                out << "- мелких замечаний нет\n";
            else
                for(const QString &rs : r.reasons)
                    out << "- " << rs << "\n";
            out << "\n";
        }
    }

    emit logLine(tr("Audit: good %1, so-so %2, bad %3")
                 .arg(dist.value("хорошо")).arg(dist.value("так себе")).arg(dist.value("плохо")));
    int shown=0;
    for(const Scored &r : results)
    {
        if(shown>=5)
            break;
        if(r.grade==QStringLiteral("хорошо") && r.score==100)
            continue;
        emit logLine(QString("  %1 %2: %3").arg(r.score).arg(notes[r.id].title.left(40))
                     .arg(r.reasons.join("; ").left(120)));
        shown++;
    }
    return true;
}
