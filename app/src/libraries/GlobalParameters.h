#ifndef GLOBALPARAMETERS_H
#define	GLOBALPARAMETERS_H

#include <QObject>
#include <QStatusBar>

#include "libraries/crypt/CryptKeyHolder.h"

class TreeScreen;
class MetaEditor;
class RecordTableScreen;
class FindScreen;
class WindowSwitcher;
class CommandRunner;

class GlobalParameters : public QObject
{
    Q_OBJECT

public:

    // Указание на обрабатываемую панель инструментов редактора текста
    enum EditorToolbar {
        First = 0,
        Second
    };

    // Возможные режимы добавления записей в таблицу конечных записей
    enum AddNewRecordBehavior
    {
        ADD_TO_END=0,
        ADD_BEFORE,
        ADD_AFTER
    };


    GlobalParameters(QObject *pobj=nullptr);
    virtual ~GlobalParameters();

    void setMainProgramFile(QString file);
    QString getMainProgramFile(void);

    // Headless sync-режим (--sync-server/--sync-to/--sync-status/--sync-forget).
    // Ставится один раз в main() из argv; читают все места где нельзя
    // показывать модальные диалоги (пароль!) — там вис без дисплея.
    // Порт с develop-v1-sync (feat/614), CLI-хуки main() — следующим юнитом
    void setSyncHeadlessMode(bool mode);
    bool getSyncHeadlessMode(void) const;

    void init(void);

    // Бездиалоговая инициализация для headless-режимов (MCP-сервер):
    // кодеки и поиск рабочей директории. В отличие от init() при
    // отсутствии conf.ini НЕ открывает InstallDialog, а возвращает false
    bool initHeadless(void);

    QString getSystemCodepage(void);
    QString getConsoleCodepage(void);

    // Получение рабочей директории. Рабочая директория - это та, где лежит файл conf.ini
    QString getWorkDirectory(void);

    QString getActionLogFileName();
    QString getActionLogPrevFileName();

    static QString getTargetOs(void);
    static QString getApplicationName(void);

    void setTreeScreen(TreeScreen *point);
    TreeScreen *getTreeScreen();

    void setRecordTableScreen(RecordTableScreen *point);
    RecordTableScreen *getRecordTableScreen();

    void setFindScreen(FindScreen *point);
    FindScreen *getFindScreen();

    void setMetaEditor(MetaEditor *point);
    MetaEditor *getMetaEditor();

    void setStatusBar(QStatusBar *point);
    QStatusBar *getStatusBar();

    void setWindowSwitcher(WindowSwitcher *point);
    WindowSwitcher *getWindowSwitcher();

    void setSyncroCommandRunner(CommandRunner *point);
    CommandRunner *getSyncroCommandRunnner();

    void setCryptKey(QByteArray hash);
    QByteArray getCryptKey(void);

    // Каноническое хранилище ключа. Методы выше делегируют сюда.
    // Новый код ходит через cryptHolder(), а не через get/set
    CryptKeyHolder &cryptHolder(void);
    const CryptKeyHolder &cryptHolder(void) const;

    QString getInstallAutodetectLang();

    // Был ли в этом запуске показан InstallDialog (первый запуск без conf.ini).
    // По нему после старта показывается выбор темы оформления
    bool isInstallFirstRun(void) const;

private:

    void initCodepage(void);
    QString getInitSystemCodepage();
    QString getInitConsoleCodepage();

    void initWorkDirectory(void);
    bool findWorkDirectory(void);
    bool isMytetraIniConfig(QString fileName);

    TreeScreen *m_pointTreeScreen=nullptr;
    RecordTableScreen *m_pointRecordTableScreen=nullptr;
    FindScreen *m_pointFindScreen=nullptr;
    MetaEditor *m_pointMetaEditor=nullptr;
    QStatusBar *m_pointStatusBar=nullptr;
    WindowSwitcher *m_windowSwitcher=nullptr;
    CommandRunner *m_syncroCommandRunner=nullptr; //! Объект выполнения команд синхронизации базы MyTetra

    QString m_mainProgramFile;
    QString m_workDirectory;

    QString m_systemCodepage;
    QString m_consoleCodepage;

    CryptKeyHolder m_cryptHolder;

    //! Язык, который был автоопределен если запускалась инсталляция базы знаний.
    //! Если автоинсталляция не запускалась, это значение будет пустой строкой
    QString m_installAutodetectLang;

    bool m_syncHeadlessMode=false;
    bool m_installFirstRun=false;
};

#endif	/* GLOBALPARAMETERS_H */

