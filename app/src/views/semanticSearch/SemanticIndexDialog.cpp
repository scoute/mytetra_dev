// Нативный индекс в диалоге (feat/282): воркер SemanticIndexer
// в своей нити вместо внешнего Python-процесса. Питона больше нет.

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
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QtDebug>

#include "views/semanticSearch/SemanticIndexDialog.h"
#include "libraries/SemanticIndexer.h"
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
    if(m_startPollTimer!=nullptr)
        m_startPollTimer->stop();

    // Прогон останавливается и нить гасится: finished worker-а
    // в полуразобранный диалог прилететь не должен
    if(m_indexer!=nullptr)
        m_indexer->cancel();
    if(m_workerThread!=nullptr)
    {
        m_workerThread->quit();
        m_workerThread->wait(5000);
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
    fields->addRow(tr("Embeddings server:"), m_serverEdit);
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
    m_startServerButton=new QPushButton(tr("&Start server"), this);
    m_rebuildButton=new QPushButton(tr("&Rebuild index"), this);
    m_cancelButton=new QPushButton(tr("&Cancel build"), this);
    m_cancelButton->setEnabled(false);
    m_closeButton=new QPushButton(tr("Close"), this);
    buttons->addWidget(m_checkButton);
    buttons->addWidget(m_startServerButton);
    buttons->addWidget(m_rebuildButton);
    buttons->addWidget(m_cancelButton);
    buttons->addStretch();
    buttons->addWidget(m_closeButton);
    layout->addLayout(buttons);

    m_progress=new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    layout->addWidget(m_progress);

    // Остаток текущей стадии от воркера (feat/304): бар — проценты,
    // текст — "ETA ...". Отдельной строкой, не в лог — лог и так шумный
    m_etaLabel=new QLabel(this);
    layout->addWidget(m_etaLabel);

    m_log=new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(500);
    // Длинные строки аудита (word-salad и пр.) переносятся,
    // а не уезжают за край без скролла (дефолт NoWrap резал)
    m_log->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    layout->addWidget(m_log);
}


void SemanticIndexDialog::setupSignals(void)
{
    connect(m_checkButton, &QPushButton::clicked, this, &SemanticIndexDialog::onCheck);
    connect(m_startServerButton, &QPushButton::clicked, this, &SemanticIndexDialog::onStartServer);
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

    m_sidecarOnline=ok;
    if(ok)
        m_sidecarLabel->setText(tr("Embeddings: online"));
    else
        m_sidecarLabel->setText(tr("Embeddings: unreachable (start llama-server first)"));
}


// Запуск llama-server кнопкой (feat/333): раньше сервер стартовал
// только вручную через start-embed.bat/.sh. После старта опрашиваем
// /health поллером, пока модель грузится (секунды), в лог — итог
void SemanticIndexDialog::onStartServer(void)
{
    if(m_sidecarOnline)
    {
        refreshStatus();
        return;
    }

    QString error;
    if(!SemanticSearchEngine::startEmbedServer(m_serverEdit->text().trimmed(),
                                               &error))
    {
        appendLog(tr("Cannot start embeddings server: %1").arg(error));
        return;
    }

    appendLog(tr("Embeddings server started, waiting for it to come online..."));
    m_startServerButton->setEnabled(false);

    if(m_startPollTimer==nullptr)
    {
        m_startPollTimer=new QTimer(this);
        m_startPollTimer->setInterval(700);
        connect(m_startPollTimer, &QTimer::timeout,
                this, &SemanticIndexDialog::onStartPoll);
    }
    m_startPollTries=0;
    m_startPollTimer->start();
}


void SemanticIndexDialog::onStartPoll(void)
{
    refreshStatus();
    if(m_sidecarOnline)
    {
        m_startPollTimer->stop();
        m_startServerButton->setEnabled(true);
        appendLog(tr("Embeddings server online."));
        return;
    }

    // ~20 с с запасом на медленную загрузку модели
    if(++m_startPollTries>=30)
    {
        m_startPollTimer->stop();
        m_startServerButton->setEnabled(true);
        appendLog(tr("Embeddings server did not come online; "
                     "see its terminal window for errors."));
    }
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

    // Кэш расшифровок — рядом с индексом (пишет transcribe-стадия)
    m_transcriptLabel->setText(QString());
    const QString transcriptsPath=QDir(QFileInfo(indexPath).absolutePath())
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
    if(m_workerThread!=nullptr)
        return;

    // Пересборка всегда идет по живой базе (tetradir), а не по пути
    // индекса: воркер пишет chunks.sqlite рядом с mytetra.xml.
    // Расхождение с SEMSIDE_INDEX — ограничение прототипа, честно в лог
    m_log->clear();

    QString tetradir=AppContext::instance().appConfig()->storageSection()->get_tetradir();
    if(QDir(tetradir).filePath("chunks.sqlite")!=m_indexEdit->text().trimmed())
        appendLog(tr("Note: SEMSIDE_INDEX overrides the index path; rebuild writes next to mytetra.xml"));

    m_workerThread=new QThread(this);
    m_indexer=new SemanticIndexer();
    m_indexer->configure(tetradir,
                         m_indexEdit->text().trimmed(),
                         m_serverEdit->text().trimmed());
    m_indexer->moveToThread(m_workerThread);

    connect(m_workerThread, &QThread::started, m_indexer, &SemanticIndexer::run);
    connect(m_indexer, &SemanticIndexer::progress, this, &SemanticIndexDialog::onIndexerProgress);
    connect(m_indexer, &SemanticIndexer::logLine, this, &SemanticIndexDialog::onIndexerLog);
    connect(m_indexer, &SemanticIndexer::finished, this, &SemanticIndexDialog::onIndexerFinished);

    // Немодальный прогон (feat/304): правки базы во время сборки
    // подхватятся следующим прогоном, молчаливой порчи нет —
    // чанкер читает снэпшот mytetra.xml на старте стадии
    appendLog(tr("Background build: edits made during the run are picked up by the next run"));
    m_etaLabel->clear();

    setBuilding(true);
    m_workerThread->start();
}


// Прогресс стадий вида done/total; total=0 — количество неизвестно,
// бар в busy-режиме. Смена стадии — заголовком в лог.
// eta от воркера — в отдельную строку (feat/304)
void SemanticIndexDialog::onIndexerProgress(const QString &stage, int done, int total,
                                            const QString &eta)
{
    static QString lastStage;

    if(stage!=lastStage)
    {
        lastStage=stage;
        appendLog(tr("=== Stage %1 ===").arg(stage));
        m_etaLabel->clear();
    }

    if(total>0)
    {
        m_progress->setRange(0, 100);
        m_progress->setValue(done*100/total);
        if(!eta.isEmpty())
            m_etaLabel->setText(tr("ETA %1").arg(eta));
        else if(done>=total)
            m_etaLabel->clear();
    }
    else
    {
        m_progress->setRange(0, 0);
    }
}


void SemanticIndexDialog::onIndexerLog(const QString &line)
{
    appendLog(line);
}


void SemanticIndexDialog::onIndexerFinished(bool ok)
{
    if(ok)
    {
        m_progress->setRange(0, 100);
        m_progress->setValue(100);
        appendLog(tr("Done."));
    }
    else
    {
        appendLog(tr("Build failed or cancelled. Fix the log above and retry."));
    }

    // Нить гасится здесь же: воркер больше не нужен. Удаление
    // индексатора заказывается в его потоке ДО quit (fix/378):
    // deleteLater после остановки потока никогда не доставится
    if(m_indexer!=nullptr)
    {
        QMetaObject::invokeMethod(m_indexer, "deleteLater", Qt::QueuedConnection);
        m_indexer=nullptr;
    }

    if(m_workerThread!=nullptr)
    {
        m_workerThread->quit();
        m_workerThread->wait(10000);
        m_workerThread->deleteLater();
        m_workerThread=nullptr;
    }

    setBuilding(false);
    refreshStatus();
}


void SemanticIndexDialog::onCancelBuild(void)
{
    if(m_indexer!=nullptr)
        m_indexer->cancel();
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
    m_startServerButton->setEnabled(!active);
    m_cancelButton->setEnabled(active);
    if(!active)
    {
        m_progress->setRange(0, 100);
    }
}
