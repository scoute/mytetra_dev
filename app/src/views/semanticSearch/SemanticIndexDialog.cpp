// Прототип семантического поиска (feat/280): диалог индекса.

#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QtDebug>

#include "views/semanticSearch/SemanticIndexDialog.h"
#include "libraries/SemanticSearchEngine.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"


SemanticIndexDialog::SemanticIndexDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Semantic index"));
    resize(640, 480);

    m_net=new QNetworkAccessManager(this);

    setupUI();
    setupSignals();
    refreshStatus();
}


SemanticIndexDialog::~SemanticIndexDialog(void)
{
    if(m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning)
    {
        m_proc->kill();
        m_proc->waitForFinished(3000);
    }
}


bool SemanticIndexDialog::parseEmbedProgress(const QString &line, int &done, int &total)
{
    static const QRegularExpression re("^\\s*(\\d+)/(\\d+)\\s*\\(");
    QRegularExpressionMatch m=re.match(line);
    if(!m.hasMatch())
        return false;

    done=m.captured(1).toInt();
    total=m.captured(2).toInt();
    return total>0 && done>=0 && done<=total;
}


void SemanticIndexDialog::setupUI(void)
{
    QVBoxLayout *layout=new QVBoxLayout(this);

    QFormLayout *fields=new QFormLayout();
    m_indexEdit=new QLineEdit(this);
    m_indexEdit->setText(SemanticSearchEngine::defaultIndexPath());
    m_indexEdit->setReadOnly(true); // Прототип: путь вычисляется, руками не правится
    fields->addRow(tr("Index file:"), m_indexEdit);

    m_serverEdit=new QLineEdit(this);
    m_serverEdit->setText(SemanticSearchEngine::defaultServerUrl());
    fields->addRow(tr("Sidecar URL:"), m_serverEdit);

    m_pythonEdit=new QLineEdit(this);
    m_pythonEdit->setText(qEnvironmentVariable("SEMSIDE_PYTHON", "python3"));
    fields->addRow(tr("Python:"), m_pythonEdit);

    m_probeEdit=new QLineEdit(this);
    m_probeEdit->setText(SemanticSearchEngine::defaultProbeDir());
    fields->addRow(tr("Index scripts:"), m_probeEdit);
    layout->addLayout(fields);

    m_sidecarLabel=new QLabel(this);
    m_indexLabel=new QLabel(this);
    m_auditLabel=new QLabel(this);
    m_transcriptLabel=new QLabel(this);
    m_sidecarLabel->setWordWrap(true);
    m_indexLabel->setWordWrap(true);
    m_auditLabel->setWordWrap(true);
    m_transcriptLabel->setWordWrap(true);
    layout->addWidget(m_sidecarLabel);
    layout->addWidget(m_indexLabel);
    layout->addWidget(m_auditLabel);
    layout->addWidget(m_transcriptLabel);

    QHBoxLayout *buttons=new QHBoxLayout();
    m_checkButton=new QPushButton(tr("&Check"), this);
    m_rebuildButton=new QPushButton(tr("&Rebuild index"), this);
    m_cancelButton=new QPushButton(tr("&Cancel build"), this);
    m_cancelButton->setEnabled(false);
    m_closeButton=new QPushButton(tr("Close"), this);
    buttons->addWidget(m_checkButton);
    buttons->addWidget(m_rebuildButton);
    buttons->addWidget(m_cancelButton);
    buttons->addStretch();
    buttons->addWidget(m_closeButton);
    layout->addLayout(buttons);

    m_progress=new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    layout->addWidget(m_progress);

    m_log=new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(500);
    layout->addWidget(m_log);
}


void SemanticIndexDialog::setupSignals(void)
{
    connect(m_checkButton, &QPushButton::clicked, this, &SemanticIndexDialog::onCheck);
    connect(m_rebuildButton, &QPushButton::clicked, this, &SemanticIndexDialog::onRebuild);
    connect(m_cancelButton, &QPushButton::clicked, this, &SemanticIndexDialog::onCancelBuild);
    connect(m_closeButton, &QPushButton::clicked, this, &SemanticIndexDialog::accept);
}


void SemanticIndexDialog::onCheck(void)
{
    refreshStatus();
}


void SemanticIndexDialog::refreshStatus(void)
{
    checkSidecar();
    readIndexStats();
}


void SemanticIndexDialog::checkSidecar(void)
{
    // Короткий синхронный опрос: локалхост, доли секунды
    QNetworkRequest req(QUrl(m_serverEdit->text().trimmed()+"/health"));
    QNetworkReply *reply=m_net->get(req);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(5000);
    loop.exec();

    bool ok=timer.isActive() && reply->error()==QNetworkReply::NoError;
    timer.stop();
    reply->deleteLater();

    if(ok)
        m_sidecarLabel->setText(tr("Sidecar: online"));
    else
        m_sidecarLabel->setText(tr("Sidecar: unreachable (start llama-server with embeddings first)"));
}


void SemanticIndexDialog::readIndexStats(void)
{
    QString indexPath=m_indexEdit->text().trimmed();
    if(!QFileInfo::exists(indexPath))
    {
        m_indexLabel->setText(tr("Index: missing (press Rebuild)"));
        m_auditLabel->setText(QString());
        m_transcriptLabel->setText(QString());
        return;
    }

    QString connName="semidx_"+QUuid::createUuid().toString();
    QSqlDatabase db=QSqlDatabase::addDatabase("QSQLITE", connName);
    db.setDatabaseName(indexPath);
    if(!db.open())
    {
        m_indexLabel->setText(tr("Index: cannot open (%1)").arg(db.lastError().text()));
        m_auditLabel->setText(QString());
        m_transcriptLabel->setText(QString());
        QSqlDatabase::removeDatabase(connName);
        return;
    }

    QSqlQuery q(db);
    q.exec("SELECT COUNT(*) FROM chunks");
    int chunks=q.next() ? q.value(0).toInt() : 0;
    q.exec("SELECT COUNT(*) FROM chunks WHERE vec IS NOT NULL");
    int withVec=q.next() ? q.value(0).toInt() : 0;
    q.exec("SELECT COUNT(DISTINCT note_id) FROM chunks WHERE vec IS NOT NULL");
    int notes=q.next() ? q.value(0).toInt() : 0;

    m_indexLabel->setText(tr("Index: %1 chunks, %2 with vectors, %3 notes covered")
                          .arg(chunks).arg(withVec).arg(notes));

    // Итоги аудита, если прогонялся (таблица note_scores)
    QStringList grades;
    QStringList tables=db.tables();
    if(tables.contains("note_scores"))
    {
        q.exec("SELECT grade, COUNT(*) FROM note_scores GROUP BY grade");
        QMap<QString, int> byGrade;
        while(q.next())
            byGrade[q.value(0).toString()]=q.value(1).toInt();
        if(!byGrade.isEmpty())
        {
            foreach(const QString &g, byGrade.keys())
                grades << QString("%1: %2").arg(g).arg(byGrade[g]);
        }
    }
    db.close();
    QSqlDatabase::removeDatabase(connName);

    if(!grades.isEmpty())
        m_auditLabel->setText(tr("Audit: %1").arg(grades.join(", ")));
    else
        m_auditLabel->setText(QString());

    // Кэш расшифровок живет не в индексе, а рядом со скриптами
    // (пишет стадия transcribe): сколько файлов готово к подмесу
    m_transcriptLabel->setText(QString());
    const QString transcriptsPath=QDir(m_probeEdit->text().trimmed())
                                  .filePath("transcripts.sqlite");
    if(QFileInfo::exists(transcriptsPath))
    {
        QString tconnName="semtr_"+QUuid::createUuid().toString();
        QSqlDatabase tdb=QSqlDatabase::addDatabase("QSQLITE", tconnName);
        tdb.setDatabaseName(transcriptsPath);
        if(tdb.open())
        {
            QSqlQuery tq(tdb);
            tq.exec("SELECT COUNT(*), COUNT(DISTINCT dir) FROM transcripts WHERE text <> ''");
            if(tq.next() && tq.value(0).toInt()>0)
                m_transcriptLabel->setText(
                    tr("Transcripts: %1 files in %2 notes").arg(tq.value(0).toInt())
                                                           .arg(tq.value(1).toInt()));
            tdb.close();
        }
        QSqlDatabase::removeDatabase(tconnName);
    }
}


void SemanticIndexDialog::onRebuild(void)
{
    if(m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning)
        return;

    // Пересборка всегда идет по живой базе (tetradir), а не по пути
    // индекса: скрипт пишет chunks.sqlite рядом с mytetra.xml.
    // Расхождение с SEMSIDE_INDEX — ограничение прототипа, честно в лог
    m_stages << "chunk" << "transcribe" << "embed" << "audit";
    m_stageIdx=-1;
    m_cancelRequested=false;
    m_log->clear();

    QString tetradir=AppContext::instance().appConfig()->storageSection()->get_tetradir();
    if(QDir(tetradir).filePath("chunks.sqlite")!=m_indexEdit->text().trimmed())
        appendLog(tr("Note: SEMSIDE_INDEX overrides the index path; rebuild writes next to mytetra.xml"));

    setBuilding(true);
    runNextStage();
}


void SemanticIndexDialog::runNextStage(void)
{
    m_stageIdx++;
    if(m_stageIdx>=m_stages.size())
    {
        appendLog(tr("Done."));
        setBuilding(false);
        refreshStatus();
        return;
    }

    QString stage=m_stages[m_stageIdx];
    QString tetradir=AppContext::instance().appConfig()->storageSection()->get_tetradir();
    QString script=QDir(m_probeEdit->text().trimmed()).filePath("index_mytetra.py");

    QStringList args;
    args << script << "--base" << tetradir;
    if(stage=="embed")
        args << "--server" << m_serverEdit->text().trimmed();
    args << stage;

    appendLog(tr("=== Stage %1 ===").arg(stage));

    if(m_proc==nullptr)
    {
        m_proc=new QProcess(this);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, &SemanticIndexDialog::onProcOutput);
        connect(m_proc, &QProcess::readyReadStandardError, this, &SemanticIndexDialog::onProcOutput);
        connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &SemanticIndexDialog::onProcFinished);
    }

    // Чанкинг без прогресса построчно: busy-режим; транскрипция
    // и эмбеддинг дают доли
    if(stage=="embed" || stage=="transcribe")
        m_progress->setRange(0, 100);
    else
        m_progress->setRange(0, 0);

    m_proc->start(m_pythonEdit->text().trimmed(), args);
    if(!m_proc->waitForStarted(10000))
    {
        appendLog(tr("Failed to start Python: %1").arg(m_pythonEdit->text().trimmed()));
        setBuilding(false);
        return;
    }
}


void SemanticIndexDialog::onProcOutput(void)
{
    if(m_proc==nullptr)
        return;

    QByteArray out=m_proc->readAllStandardOutput();
    QByteArray err=m_proc->readAllStandardError();
    QString text=QString::fromUtf8(out+err);

    // Прогресс эмбеддинга и транскрипции вида "  176/235 (79 s)":
    // строка за строкой. Формат общий для стадий (см. probe),
    // парсер один на всех
    QStringList lines=text.split('\n', QString::SkipEmptyParts);
    foreach(const QString &line, lines)
    {
        int done=0, total=0;
        if(m_stageIdx>=0 && m_stageIdx<m_stages.size() &&
           (m_stages[m_stageIdx]=="embed" || m_stages[m_stageIdx]=="transcribe") &&
           parseEmbedProgress(line, done, total))
            m_progress->setValue(done*100/total);
    }

    appendLog(text.trimmed());
}


void SemanticIndexDialog::onProcFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if(m_cancelRequested)
    {
        appendLog(tr("Build cancelled by user."));
        setBuilding(false);
        refreshStatus();
        return;
    }

    if(exitStatus!=QProcess::NormalExit || exitCode!=0)
    {
        appendLog(tr("Stage failed (exit %1). Fix the log above and retry.").arg(exitCode));
        setBuilding(false);
        refreshStatus();
        return;
    }

    m_progress->setRange(0, 100);
    m_progress->setValue(100);
    runNextStage();
}


void SemanticIndexDialog::onCancelBuild(void)
{
    m_cancelRequested=true;
    if(m_proc!=nullptr && m_proc->state()!=QProcess::NotRunning)
        m_proc->kill();
}


void SemanticIndexDialog::appendLog(const QString &text)
{
    if(text.isEmpty())
        return;
    m_log->appendPlainText(text.trimmed());
}


void SemanticIndexDialog::setBuilding(bool active)
{
    m_rebuildButton->setEnabled(!active);
    m_checkButton->setEnabled(!active);
    m_cancelButton->setEnabled(active);
    if(!active)
    {
        m_progress->setRange(0, 100);
        m_stages.clear();
        m_stageIdx=-1;
    }
}
