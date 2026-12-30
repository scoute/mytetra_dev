// Нативный индексатор в диалоге (feat/282): воркер SemanticIndexer
// вместо внешнего Python-процесса. Стадии по порядку: transcribe,
// chunk, embed, audit. Питона больше нет: токенизация — через
// /tokenize сайдкара, Dense — в Qt, SQLite — в Qt.

#ifndef _SEMANTICINDEXDIALOG_H_
#define _SEMANTICINDEXDIALOG_H_

#include <QDialog>


class QLineEdit;
class QLabel;
class QProgressBar;
class QPlainTextEdit;
class QPushButton;
class QNetworkAccessManager;
class QThread;

class SemanticIndexer;


class SemanticIndexDialog : public QDialog
{
    Q_OBJECT

public:

    explicit SemanticIndexDialog(QWidget *parent=nullptr);
    virtual ~SemanticIndexDialog(void);

    // Чистый парсер строки прогресса для QTest.
    // Формат стадий: "  176/235 (79 s)"
    static bool parseEmbedProgress(const QString &line, int &done, int &total);

private slots:

    void onCheck(void);
    void onStartServer(void);
    void onStartPoll(void);
    void onRebuild(void);
    void onCancelBuild(void);

    // Прогресс/лог/финал worker-нити (сыплются из другой нити —
    // только обновление виджетов, без тяжелой работы).
    // eta — остаток стадии от воркера, пусто если рано считать
    void onIndexerProgress(const QString &stage, int done, int total,
                           const QString &eta=QString());
    void onIndexerLog(const QString &line);
    void onIndexerFinished(bool ok);

private:

    void setupUI(void);
    void setupSignals(void);

    // Сайдкар + индекс + аудит + транскрипты: строки состояния
    void refreshStatus(void);
    void checkSidecar(void);
    void readIndexStats(void);

    void appendLog(const QString &text);
    void setBuilding(bool active);

    QLineEdit *m_indexEdit=nullptr;
    QLineEdit *m_serverEdit=nullptr;

    QLabel *m_sidecarLabel=nullptr;
    QLabel *m_indexLabel=nullptr;
    QLabel *m_auditLabel=nullptr;
    QLabel *m_transcriptLabel=nullptr;

    QProgressBar *m_progress=nullptr;
    QLabel *m_etaLabel=nullptr;
    QPlainTextEdit *m_log=nullptr;

    QPushButton *m_checkButton=nullptr;
    QPushButton *m_startServerButton=nullptr;
    QPushButton *m_rebuildButton=nullptr;
    QPushButton *m_cancelButton=nullptr;
    QPushButton *m_closeButton=nullptr;

    QTimer *m_startPollTimer=nullptr;
    int m_startPollTries=0;
    bool m_sidecarOnline=false;

    QNetworkAccessManager *m_net=nullptr;

    // Worker пересборки: живет в своей нити весь прогон
    QThread *m_workerThread=nullptr;
    SemanticIndexer *m_indexer=nullptr;
};

#endif // _SEMANTICINDEXDIALOG_H_
