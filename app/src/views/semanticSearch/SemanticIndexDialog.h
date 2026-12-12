// Прототип семантического поиска (feat/280): диалог состояния
// и пересборки векторного индекса с прогресс-баром.
// Индексация тяжелая (минуты-часы на большой базе) и идет внешним
// Python-процессом: чанкинг быстрый, транскрипция и эмбеддинг долгие.
// Прогресс парсится из stdout скрипта ("  done/total (sec)").
// Отмена убивает процесс; частично посчитанные вектора сохраняются
// побачно, повторный запуск продолжает с места обрыва
// (WHERE vec IS NULL). Стадии по порядку: chunk, transcribe,
// embed, audit.

#ifndef _SEMANTICINDEXDIALOG_H_
#define _SEMANTICINDEXDIALOG_H_

#include <QDialog>
#include <QProcess>


class QLineEdit;
class QLabel;
class QProgressBar;
class QPlainTextEdit;
class QPushButton;
class QNetworkAccessManager;


class SemanticIndexDialog : public QDialog
{
    Q_OBJECT

public:

    explicit SemanticIndexDialog(QWidget *parent=nullptr);
    virtual ~SemanticIndexDialog(void);

    // Чистый парсер строки прогресса эмбеддинга для QTest.
    // Формат probe-скрипта: "  176/235 (79 s)"
    static bool parseEmbedProgress(const QString &line, int &done, int &total);

private slots:

    void onCheck(void);
    void onRebuild(void);
    void onCancelBuild(void);
    void onProcOutput(void);
    void onProcFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:

    void setupUI(void);
    void setupSignals(void);

    // Сайдкар + индекс + оценки аудита: три строки состояния
    void refreshStatus(void);
    void checkSidecar(void);
    void readIndexStats(void);

    void runNextStage(void);
    void appendLog(const QString &text);
    void setBuilding(bool active);

    QLineEdit *m_indexEdit=nullptr;
    QLineEdit *m_serverEdit=nullptr;
    QLineEdit *m_pythonEdit=nullptr;
    QLineEdit *m_probeEdit=nullptr;

    QLabel *m_sidecarLabel=nullptr;
    QLabel *m_indexLabel=nullptr;
    QLabel *m_auditLabel=nullptr;
    QLabel *m_transcriptLabel=nullptr;

    QProgressBar *m_progress=nullptr;
    QPlainTextEdit *m_log=nullptr;

    QPushButton *m_checkButton=nullptr;
    QPushButton *m_rebuildButton=nullptr;
    QPushButton *m_cancelButton=nullptr;
    QPushButton *m_closeButton=nullptr;

    QNetworkAccessManager *m_net=nullptr;
    QProcess *m_proc=nullptr;

    // Стадии пересборки по порядку: chunk, embed, audit
    QStringList m_stages;
    int m_stageIdx=-1;
    bool m_cancelRequested=false;
};

#endif // _SEMANTICINDEXDIALOG_H_
