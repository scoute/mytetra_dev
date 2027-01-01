// Баг в Qt, Q_OS_ANDROID not defined for MOC. Его исправили, но он снова есть
// Поэтому приходится работать через TARGET_OS
#if TARGET_OS!=ANDROID_OS
#include <sys/timeb.h>
#endif

#include <QApplication>
#include <QTranslator>
#include "libraries/sync/SyncDebug.h"
#include "libraries/sync/SyncDiscovery.h"
#include "libraries/sync/SyncSidecar.h"
#include "libraries/sync/SyncIdentity.h"
#include "libraries/helpers/LanguageHelper.h"
#include <QToolButton>
#include <QSplashScreen>
#include <QTextOption>
#include <QMessageBox>
#include <QStringList>

#include <QScroller>
#include <QScrollerProperties>
#include <QScrollBar>

#include "main.h"
#include "libraries/mcp/McpServer.h"
#include "views/mainWindow/MainWindow.h"
#include "views/themeChooseDialog/ThemeChooseDialog.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppFiles.h"
#include "libraries/TrashMonitoring.h"
#include "libraries/FixedParameters.h"
#include "libraries/GlobalParameters.h"
#include "libraries/ActionLogger.h"

#include "libraries/qtSingleApplication5/qtsingleapplication.h"

#include "models/dataBaseConfig/DataBaseConfig.h"
#include "libraries/WalkHistory.h"
#include "libraries/VisitHistory.h"
#include "libraries/WindowSwitcher.h"
#include "libraries/crypt/Password.h"
#include "libraries/ShortcutManager.h"
#include "libraries/PeriodicCheckBase.h"
#include "libraries/PeriodicSyncro.h"
#include "libraries/IconSelectDialog.h"
#include "libraries/InternalClipboard.h"
#include "libraries/AppContext.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/helpers/CssHelper.h"
#include "models/appConfig/AppConfigUi.h"
#include "models/appConfig/AppConfigCrypto.h"
#include "models/appConfig/AppConfigGeneral.h"
#include "models/appConfig/AppConfigSync.h"
#include "models/appConfig/AppConfigStorage.h"



using namespace std;

// Ядро доступно через AppContext::instance() (P1).
// Файловые глобалы ниже остаются как шимы совместимости,
// новый код ходит через AppContext


// Фиксированные параметры программы (жестко заданные в текущей версии MyTetra)
FixedParameters fixedParameters;

// Глобальные параметры программы (вычислимые на этапе инициализации, иногда меняющиеся в процессе выполнения программы)
GlobalParameters globalParameters;

// Конфигурация программы (считанная из файла конфигурации)
AppConfig mytetraConfig;

// Объект управления рабочими файлами MyTetra (конфигами, начальными файлами, содержимым директорий)
AppFiles mytetraFiles;

// Конфигурация хранилища данных
DataBaseConfig dataBaseConfig;

// Объект слежения за состоянием корзины
TrashMonitoring trashMonitoring;

// Объект с историей посещаемых записей
WalkHistory walkHistory;

// Объект с журналом посещений для панели истории
VisitHistory visitHistory;

// Логгер действий с данными
ActionLogger actionLogger;

// Менеджер горячих клавиш
ShortcutManager shortcutManager;

// Различные периодические проверки
PeriodicCheckBase periodicCheckBase;
PeriodicSyncro periodicSyncro;

// Указатель на внутренний буфер обмена. Владелец - QApplication
// (родитель задается при создании, P0: раньше был голый new без delete)
InternalClipboard *internalClipboard=nullptr;



void printHelp()
{
    printf("\n");
    printf("MyTetra v.%d.%d.%d\n", APPLICATION_RELEASE_VERSION, APPLICATION_RELEASE_SUBVERSION, APPLICATION_RELEASE_MICROVERSION);
    printf("For use control mode, run by standard way MyTetra for show GUI interface, and next use command:\n");
    printf("./mytetra --control --show - Show and activate MyTetra window\n");
    printf("./mytetra --control --hide - Hide MyTetra window\n");
    printf("./mytetra --control --quit - Quit from MyTetra\n");
    printf("./mytetra --control --reload - Reload database\n");
    printf("./mytetra --control --openNote <noteId> - Jump to note with <noteId>\n");
    printf("./mytetra --control --addNoteDialog - Show dialod for create new note in current tree item\n");
    printf("./mytetra --control --openTreeItem <treeItemId> - Jump to tree item with <treeItemId>\n");
    printf("./mytetra --control --clipboard [--url <url>] - Create note in unsorted_notes branch from clipboard content\n");
    printf("./mytetra --mcp - Run read-only MCP server (as --mcp-ro)\n");
    printf("./mytetra --mcp-ro - Run read-only MCP server over stdio for AI clients\n");
    printf("./mytetra --mcp-rw - Run read-write MCP server (create and update, no delete)\n");
    printf("./mytetra --mcp-rw-with-delete - Run MCP server with delete tools, files go to trash\n");
    printf("MCP server requires Allow MCP enabled on the MCP settings page\n");
    printf("./mytetra --sync-server [--sync-port N] [--sync-pair PIN] - Start sync hub without GUI interaction\n");
    printf("        GUI pairing uses a one-time code shown on the server; headless prints it as\n");
    printf("        'SYNC PAIR CODE <id> <code>' when a client sends pairRequest. --sync-pair PIN\n");
    printf("        remains the legacy headless PIN; a 16-char code is also accepted.\n");
    printf("        --sync-block-pairing / --sync-allow-pairing - refuse/allow new devices;\n");
    printf("        --sync-pair-bind-ip / --sync-no-pair-bind-ip - bind code to client IP.\n");
    printf("        --sync-tls-cert PATH --sync-tls-key PATH - serve HTTPS (PEM; Let's Encrypt\n");
    printf("        fullchain.pem/privkey.pem or self-signed); --sync-no-tls disables TLS;\n");
    printf("        --sync-advertise-host HOST.\n");
    printf("./mytetra --sync-to HOST ... --sync-client-tls off|prefer|require [--sync-tls-pin HEX]\n");
    printf("        - client transport; pin is SHA256(cert DER) for self-signed servers.\n");
    printf("./mytetra --sync-to HOST [--sync-port N] [--sync-pair PIN|CODE] - Run one sync session and exit\n");
    printf("./mytetra --sync-status - Show sync identity (device, fingerprint, paired, group) and exit\n");
    printf("./mytetra --sync-scan [--sync-port N] - Find sync hubs in the local network and exit\n");
    printf("./mytetra --sync-allow-delete - Confirm deletions for headless --sync-to\n");
    printf("./mytetra --sync-strategy merge|merge-by-name|pull|push - First-sync strategy for --sync-to\n");
    printf("        (merge=keep both trees, merge-by-name=merge same-named branches on hub,\n");
    printf("         pull=take from hub, push=replace hub content)\n");
    printf("./mytetra --sync-forget - Clear sync pairing (secret, group, peer and device list) and exit\n");
    printf("./mytetra --sync-unpair ID - Break pairing with device ID and exit\n");
    printf("./mytetra --sync-remove ID - Forget device ID (auto-reset when list becomes empty) and exit\n");
    printf("\n");
}


// Печать sync-identity для живых проверок и переспаривания.
// Только чтение конфига, сервер не нужен, подходит обеим сторонам.
// Порт с develop-v1-sync (feat/617)
void printSyncStatus(void)
{
    const QString deviceId=mytetraConfig.get_syncDeviceId();
    const QString groupId=mytetraConfig.get_syncGroupId();
    const QMap<QString, QString> ring=mytetraConfig.get_syncSecretsRing();
    const bool paired=!ring.isEmpty();

    printf("Sync status:\n");
    printf("  device: %s\n", mytetraConfig.get_syncDeviceName().toLocal8Bit().data());
    printf("  deviceId: %s\n", deviceId.toLocal8Bit().data());
    printf("  fingerprint:\n%s\n",
           SyncIdentity::fingerprint(deviceId).toLocal8Bit().data());
    printf("  paired: %s\n", paired ? "yes" : "no");

    if(paired)
        printf("  pairedWith (%d): %s\n", ring.size(),
               QStringList(ring.keys()).join(QStringLiteral(", "))
               .toLocal8Bit().data());

    printf("  group: %s\n",
           groupId.isEmpty() ? "(none)" : groupId.toLocal8Bit().data());

    const QList<AppConfig::SyncDeviceInfo> devices=mytetraConfig.get_syncDevices();
    printf("  known devices: %d\n", devices.size());

    for(const AppConfig::SyncDeviceInfo &info : devices)
    {
        printf("    - %s id=%s ip=%s lastSeen=%lld\n",
               info.name.isEmpty() ? "(unnamed)" : info.name.toLocal8Bit().data(),
               info.id.toLocal8Bit().data(),
               info.lastIp.isEmpty() ? "(unknown)" : info.lastIp.toLocal8Bit().data(),
               info.lastSeen);
    }

    // Ловушка рассинхрона: пара есть, а пиров нет (или наоборот).
    // Сразу видно, а не гаданием по foreign-network
    if(paired && devices.isEmpty())
        printf("  NOTE: paired but device list is empty — "
               "re-pair or --sync-forget to clean.\n");
}


// Отправка команды управления работающему экземпляру MyTetra и выход из процесса.
// Результат отправки обязательно проверяется, так как sendMessage() возвращает
// false, если работающий экземпляр не принял сообщение. Без проверки программа
// выходила бы с кодом 0 даже при недоставленной команде, и скрипты считали бы,
// что запись открыта или база перезагружена
void sendControlCommandAndExit(QtSingleApplication &app, const QString &command)
{
    if(app.sendMessage(command))
        exit(0);

    QString message="Can not send command \""+command+"\" to the running MyTetra.\n";
    printf("%s", message.toLocal8Bit().data());
    exit(5);
}


void parseConsoleOption(QtSingleApplication &app)
{
    // Если запрашивается помощь по опциям
    if ( app.arguments().contains("-h") || app.arguments().contains("--help"))
    {
        printHelp();
        exit(0);
    }

    // Если MyTetra запущена с какой-то опцией, но нет опции --control
    // и это не sync-режим (sync-флаги живут своим процессом)
    if ( app.arguments().count()>1 && !app.arguments().contains("--control")
         && !app.arguments().contains("--sync-server")
         && !app.arguments().contains("--sync-to")
         && !app.arguments().contains("--sync-status")
         && !app.arguments().contains("--sync-scan")
         && !app.arguments().contains("--sync-strategy")
         && !app.arguments().contains("--sync-allow-delete")
         && !app.arguments().contains("--sync-forget")
         && !app.arguments().contains("--sync-unpair")
         && !app.arguments().contains("--sync-remove") )
    {
        QString message="Bad options. Maybe you lost \"--help\" or \"--control\"?\n";
        printf("%s", message.toLocal8Bit().data());
        exit(1);
    }

    // Если MyTetra запущена в режиме управления, а другого экземпляра (которым надо управлять) нет
    if (app.arguments().contains("--control") && !app.isRunning())
    {
        QString message="MyTetra exemplar for control is not running.\nPlease, run MyTetra before running your command.\n";
        printf("%s", message.toLocal8Bit().data());
        exit(2);
    }

    // Если MyTetra запущена в обычном режиме, но уже запущен другой экземпляр
    if ( !app.arguments().contains("--control") && app.isRunning())
    {
        QString message="Another MyTetra exemplar is running.\n";

        printf("%s", message.toLocal8Bit().data());

        QMessageBox msgBox;
        msgBox.setIcon(QMessageBox::Warning); // Сообщение со значком предупреждения
        msgBox.setText(message);
        msgBox.exec();

        exit(3);
    }

    // Если MyTetra запущена в режиме управления, и есть другой экземпляр, которым нужно управлять
    if (app.arguments().contains("--control") && app.isRunning())
    {
        // Опции, требующие дополнительного параметра, проверяются на наличие этого
        // параметра, иначе обращение за его значением выходит за границу списка
        // аргументов и приводит к аварийному завершению программы
        QStringList optionsWithParameter;
        optionsWithParameter << "--openNote" << "--openBranch" << "--openTreeItem" << "--url";

        for (const QString &optionName : optionsWithParameter)
        {
            int optionIndex=app.arguments().indexOf(optionName);

            if (optionIndex!=-1 && optionIndex+1>=app.arguments().count())
            {
                QString message="Missing parameter for option \""+optionName+"\".\n";
                printf("%s", message.toLocal8Bit().data());
                exit(4);
            }
        }

        if (app.arguments().contains("--show"))
        {
            sendControlCommandAndExit(app, "show");
        }
        else if (app.arguments().contains("--hide"))
        {
            sendControlCommandAndExit(app, "hide");
        }
        else if (app.arguments().contains("--quit"))
        {
            sendControlCommandAndExit(app, "quit");
        }
        else if (app.arguments().contains("--reload"))
        {
            sendControlCommandAndExit(app, "reload");
        }
        else if (app.arguments().contains("--openNote"))
        {
            int openNoteIndex=app.arguments().indexOf("--openNote");
            sendControlCommandAndExit(app, "openNote "+app.arguments().at(openNoteIndex+1));
        }
        else if (app.arguments().contains("--addNoteDialog"))
        {
            sendControlCommandAndExit(app, "addNoteDialog");
        }
        else if (app.arguments().contains("--openBranch")) // Устаревшая опция
        {
            int openBranchIndex=app.arguments().indexOf("--openBranch");
            sendControlCommandAndExit(app, "openTreeItem "+app.arguments().at(openBranchIndex+1)); // Аналог сигнала openTreeItem
        }
        else if (app.arguments().contains("--openTreeItem"))
        {
            int openTreeItemIndex=app.arguments().indexOf("--openTreeItem");
            sendControlCommandAndExit(app, "openTreeItem "+app.arguments().at(openTreeItemIndex+1));
        }
        else if (app.arguments().contains("--clipboard"))
        {
            // Клиппер: работающий экземпляр сам читает буфер обмена,
            // через командную строку передается только ссылка на источник
            QString message="clipboard";
            int urlIndex=app.arguments().indexOf("--url");
            if(urlIndex!=-1)
                message+=" "+app.arguments().at(urlIndex+1);

            sendControlCommandAndExit(app, message);
        }
        else
        {
            QString message="Unknown control option.\n";
            printf("%s", message.toLocal8Bit().data());
            exit(4);
        }
    }

}


int main(int argc, char ** argv)
{
    // MCP-режимы раньше GUI и single-instance, но ПОСЛЕ AppContext::init:
    // серверный тракт ходит в конфиг через контекст (P3), а файловая
    // инициализация ядра лишь запоминает указатели - ни GUI, ни вывод
    // в stdout (он отдан протоколу) здесь не затрагиваются.
    // --mcp оставлен для совместимости и означает read-only
    // (сам ранний возврат ниже, сразу за AppContext::init, но ДО баннера
    // версии в stdout - протокол NDJSON не терпит лишнего вывода)

    // Разрешение масштабирования в высоком DPI, вызывается перед подгрузкой ресурсов с графикой
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);

    Q_INIT_RESOURCE(mytetra);

    // Начальные инициализации основных объектов

    // Запоминается имя файла запущенного бинарника
    // Файл запущенной программы (нулевой аргумент функции main)
    // Метод fromLocal8Bit корректно работает для 8-ми битных кодировок локали (Win) и для UTF-8 (Lin)
    // даже если в имени файла встречаются национальные символы
    // а кодек еще не установлен
    QString mainProgramFile=QString::fromLocal8Bit( argv[0] ); // Данные запоминаются в сыром виде и никак не интерпретируются до использования
    globalParameters.setMainProgramFile(mainProgramFile);

    // Sync-режим (--sync-server / --sync-to / ...) работает отдельным процессом
    // рядом с уже запущенным экземпляром и не участвует в single-instance
    // механизме: QtSingleApplication виснет в конструкторе при живом сервере,
    // поэтому там обычный QApplication.
    // Флаг виден всему приложению: в headless нельзя модальные диалоги.
    // Порт с develop-v1-sync (feat/617)
    bool syncMode=false;

    for(int ai=1; ai<argc; ++ai)
    {
        const QString arg=QString::fromLocal8Bit(argv[ai]);

        if(arg==QStringLiteral("--sync-server") || arg==QStringLiteral("--sync-to")
           || arg==QStringLiteral("--sync-status")
           || arg==QStringLiteral("--sync-scan")
           || arg==QStringLiteral("--sync-strategy")
           || arg==QStringLiteral("--sync-allow-delete")
           || arg==QStringLiteral("--sync-forget")
           || arg==QStringLiteral("--sync-unpair")
           || arg==QStringLiteral("--sync-remove"))
        {
            syncMode=true;
            break;
        }
    }

    globalParameters.setSyncHeadlessMode(syncMode);

    // P3: ядро доступно с первой строки main, до setDebugMessageHandler:
    // ранние qDebug (миграция конфига, кодеки) идут через AppContext,
    // указатели валидны потому что глобалы уже сконструированы.
    // Буфер и окно привяжутся позже (setInternalClipboard/setMainWindow)
    AppContext::instance().init(&fixedParameters,
                                &globalParameters,
                                &mytetraConfig,
                                &mytetraFiles,
                                &dataBaseConfig,
                                &trashMonitoring,
                                &walkHistory,
                                &visitHistory,
                                &actionLogger,
                                &shortcutManager,
                                &periodicCheckBase,
                                &periodicSyncro,
                                nullptr,
                                nullptr,
                                &globalParameters.cryptHolder());

    // MCP-режимы раньше GUI и single-instance (см. коммент выше):
    // ядро уже инициализировано, runMcpServer сразу работает
    for(int i=1; i<argc; ++i)
    {
        QString arg=QString::fromLocal8Bit(argv[i]);

        if(arg=="--mcp" || arg=="--mcp-ro" ||
           arg=="--mcp-rw" || arg=="--mcp-rw-with-delete")
            return runMcpServer(argc, argv);
    }

    printf("\n\rStart MyTetra v.%d.%d.%d\n\r", APPLICATION_RELEASE_VERSION, APPLICATION_RELEASE_SUBVERSION, APPLICATION_RELEASE_MICROVERSION);

    // Перехват отладочных сообщений
    setDebugMessageHandler();

    // Ловушка сегфолта для синка: стек падает в консоль и syncdebug.log
    // всегда (даже без MYTETRA_SYNC_DEBUG). Порт v1-sync (feat/617)
    installSyncCrashHandler();

    // В sync-режиме single-instance не участвует (см. выше):
    // обычный QApplication, иначе вис при живом сервере
    QtSingleApplication *singleApp=syncMode ? nullptr : new QtSingleApplication(argc, argv);
    QApplication *plainApp=syncMode ? new QApplication(argc, argv) : nullptr;
    QCoreApplication &app=syncMode ? static_cast<QCoreApplication &>(*plainApp)
                                   : static_cast<QCoreApplication &>(*singleApp);

    // Обработка консольных опций (в sync-режиме пропускается:
    // флаги разбираются ниже, single-instance не нужен)
    if(!syncMode)
        parseConsoleOption(*singleApp);

    // В sync-режиме --help тоже работает (parseConsoleOption пропущен)
    if(syncMode && (app.arguments().contains(QStringLiteral("-h"))
                    || app.arguments().contains(QStringLiteral("--help"))))
    {
        printHelp();
        return 0;
    }


    // Установка увеличенного разрешения для дисплеев с большим DPI (Retina)
    if ( qApp->devicePixelRatio() > 1.0 )
        qApp->setAttribute(Qt::AA_UseHighDpiPixmaps);


    // Инициализация глобальных параметров,
    // внутри происходит установка рабочей директории, настройка кодеков для локали и консоли
    globalParameters.init();

    // Инициализация основных конфигурирующих программу переменных
    mytetraConfig.init();
    if ( !globalParameters.getInstallAutodetectLang().isEmpty() )
    {
        // Если была процедура инсталляции, в конфиг записывается автоопределенный язык
        AppContext::instance().appConfig()->generalSection()->set_interfacelanguage( globalParameters.getInstallAutodetectLang() );
    }


    // Инициализация переменных, отвечающих за хранилище данных
    dataBaseConfig.init();

    // Проверяется наличие коллекции прикрепляемых к веткам иконок (и иконки создаются если они отсутствуют)
    IconSelectDialog::iconsCollectionCheck();

    // Установка CSS-оформления
    CssHelper::extractCssStyles();
    CssHelper::loadCurrentTheme();


    // Инициализация логирования действий над данными
    actionLogger.init();
    actionLogger.setEnableLogging( AppContext::instance().appConfig()->storageSection()->getEnableLogging() ); // Установка или запрещение логирования согласно конфигурации
    actionLogger.addAction("startProgram"); // Запись в лог старта программы


    // Экран загрузки, показывается только в Андроид версии (так как загрузка идет ~10 сек, и без сплешскрина непонятно что происходит)
    QSplashScreen splash(QPixmap(":/resource/pic/mytetra_splash.png"));
    if (AppContext::instance().appConfig()->uiSection()->getShowSplashScreen())
    {
        splash.show();
    }


    // Подключение перевода интерфейса (и Qt-переводчика
    // стандартных кнопок под тот же язык) - см. LanguageHelper
    LanguageHelper::switchLanguage(AppContext::instance().appConfig()->generalSection()->get_interfacelanguage());

    // Инициализация менеджера горячих клавиш должна происходить после инициализации переводов,
    // чтобы были переведены все действия по горячим клавишам
    shortcutManager.init();

    // P0: буфер с Qt-родителем, удалится вместе с QApplication.
    // Раньше был голый new без delete
    internalClipboard=new InternalClipboard(&app);

    // P1: разрыв WalkHistory -> extern visitHistory, внедрение зависимости
    walkHistory.setVisitHistory(&visitHistory);

    // Создание объекта главного окна
    MainWindow win;

    // P1+P3: центральная точка доступа. Тройка бывших синглтонов уже
    // создана в конструкторе AppContext; setParent переподчиняет их
    // приложению вместе с самим ядром. Окно привязано из конструктора
    // (setMainWindow), буфер - здесь после создания
    AppContext::instance().setParent(&app);
    AppContext::instance().setInternalClipboard(internalClipboard);

    // Сразу восстанавливается вид окна в предыдущий запуск
    // Эти действия нельзя делать в конструкторе главного окна, т.к. окно еще не создано
    // Эти действия надо делать до установки заголовка. В некоторых оконных средах,
    // если сделать после setWindowTitle(), геометрия восстановится некорректно, окно съедет вверх на толщину заголовка.
    // В headless sync-режиме дерево/записи/курсор не восстанавливаем:
    // восстановление кликает сохраненную ветку, а это может быть шифроветка —
    // дальше модальный запрос пароля и вечный вис без дисплея.
    // Геометрию восстанавливаем всегда (модалок нет).
    // Порт с develop-v1-sync (feat/617)
    if(!syncMode)
        win.restoreAllWindowState();
    else
        win.restoreWindowGeometry();

    // Настройка объекта главного окна
    win.setWindowTitle("MyTetra");

    // В headless sync-режиме окно не показываем вообще
    if(!syncMode)
    {
        if (globalParameters.getTargetOs()=="android")
            win.show(); // В Андроиде нет десктопа, на нем нельзя сворачивать окно
        else
        {
            if (AppContext::instance().appConfig()->uiSection()->get_runinminimizedwindow()==false)
                win.show();
            else
                win.hide();
        }
    }

    // Восстанавливаются открепляемые окна.
    // В headless sync-режиме пропускаем: detached-редакторы могли остаться
    // открытыми на шифрозаписях, а пароль спрашивать некому
    if(!syncMode)
        win.restoreDockableWindowsState();

    // Кастомный дизайн поверх темы: окна уже созданы,
    // при старте внутри загрузки темы их ещё не было
    CssHelper::applyCustomDesign();

    // Окно показано: стартовый прогресс больше не нужен.
    // Дальше только свои диалоги (статистика, индекс)
    win.hideStartupProgress();

    // Первый запуск (создавали рабочую директорию): предложить тему.
    // Модально поверх главного окна, клик применяет тему сразу,
    // ОК закрывает окно. В headless sync-режиме не показываем
    if(!syncMode && globalParameters.isInstallFirstRun())
    {
        ThemeChooseDialog themeDialog(
            AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(),
            &win);
        QObject::connect(&themeDialog, &ThemeChooseDialog::themeSelected,
                         &win, &MainWindow::applyInterfaceTheme);
        themeDialog.exec();
    }

    // Восстановление видимости виджета, который был активный, для мобильного интерфейса
    if (AppContext::instance().appConfig()->uiSection()->getInterfaceMode()=="mobile")
        globalParameters.getWindowSwitcher()->restoreFocusWidget();

    qDebug() << "Restore session succesfull";

    // В момент восстановления главного окна восстановилась и последняя редактируемая запись
    // История перехода очищается, так как в нее может попасть
    // первая запись в востаналиваемой ветке и сама восстанавливаемая запись
    walkHistory.clear();

    // Полная статистика после показа окна: быстрый уровень уже виден
    // в статусбаре, дальше по числу записей и политике - молча,
    // диалогом или никак (подробности в MainWindow::checkFullStatsOffer)
    win.checkFullStatsOffer();

    // Обратный индекс после показа окна: в старте была лишь быстрая
    // загрузка сайдкара, тяжелый скан - только здесь с подтверждением
    // (подробности в MainWindow::checkBacklinksOffer)
    win.checkBacklinksOffer();

    // Автостарт llama-server векторизации (feat/333): отдельный
    // процесс/терминал, только если сервер еще не поднят и пак
    // ai/embed на месте; в headless sync-режиме не нужен
    if(!syncMode)
        win.maybeStartEmbedServer();


    // Если в конфиге настроено, что нужно синхронизироваться при старте.
    // В native-режиме команда не нужна: раньше из-за проверки команды галка
    // «Synchronize at startup» в native-режиме ничего не делала.
    // Только если есть готовая взаимная пара с адресом: иначе старт открывал
    // бы окно устройств/инфо-бокс на каждом запуске.
    // Порт с develop-v1-sync (feat/617)
    if(mytetraConfig.syncSection()->get_synchroonstartup())
    {
        if(mytetraConfig.get_syncToolbarNative())
        {
            bool ready=false;

            for(const AppConfig::SyncDeviceInfo &dev : mytetraConfig.get_syncDevices())
                if(dev.lastMutual>0 && !dev.lastIp.isEmpty())
                {
                    ready=true;
                    break;
                }

            if(ready)
                win.synchronization();
        }
        else if(AppContext::instance().appConfig()->syncSection()->get_synchrocommand().trimmed().length()>0)
            win.synchronization();
    }


    // Если настроено в конфиге, сразу запрашивается пароль доступа
    // к зашифрованным данным
    // И если есть хоть какие-то зашифрованные данные.
    // В headless sync-режиме пропускаем целиком: некому вводить
    if(!syncMode && AppContext::instance().appConfig()->cryptoSection()->get_howpassrequest()=="atStartProgram")
        if (globalParameters.getCryptKey().length()==0)
            if (dataBaseConfig.get_crypt_mode()>0)
            {
                // Запрашивается пароль только в том случае, если ветка,
                // на которую установливается курсор при старте, незашифрована
                // Если ветка зашифрована, пароль и так будет запрошен автоматически
                if (win.isTreePositionCrypt()==false)
                {
                    Password password(AppContext::instance().dispatcher());
                    password.retrievePassword();
                }
            }


    // Если в общем конфиге стоит опция хранения пароля
    // И хранимый пароль (точнее его хеш) заполнен.
    // В headless sync-режиме пропускаем: некому вводить, а висеть нельзя
    if(!syncMode && globalParameters.getCryptKey().length()==0)
        if (dataBaseConfig.get_crypt_mode()>0)
            if (AppContext::instance().appConfig()->cryptoSection()->getPasswordSaveFlag())
                if (AppContext::instance().appConfig()->cryptoSection()->getPasswordMiddleHash().length()>0)
                {
                    // При запросе пароля ключ шифрования будет восстановлен автоматически,
                    // если он правильный и подходит для текущих данных
                    Password password(AppContext::instance().dispatcher());
                    password.retrievePassword();
                }

    // Распечатывается дерево сгенерированных объектов
    // print_object_tree();


    // Проверяется наличие системного трея
    /*
    if(!QSystemTrayIcon::isSystemTrayAvailable()) {
        QMessageBox::critical(0, QObject::tr("Systray"),
                              QObject::tr("I couldn't detect any system tray on this system."));
        exit(1);
    }
    */

    // Инициалиация периодической проверки изменения базы сторонними программами
    periodicCheckBase.setShowTextDispatcher(AppContext::instance().dispatcher());
    periodicCheckBase.init();
    periodicCheckBase.setDelay( AppContext::instance().appConfig()->syncSection()->getCheckBasePeriod() );
    periodicCheckBase.start();

    // Инициалиация периодической синхронизации
    periodicSyncro.init();
    periodicSyncro.setDelay( AppContext::instance().appConfig()->syncSection()->getPeriodicSyncroPeriod() );
    periodicSyncro.start();

    // При закрытии окна не выходить из программы.
    // Окно программы может быть снова открыто из трея.
    // Только в GUI-режиме: sync-процессы завершаются кодами выше,
    // сервер живёт в app.exec() ниже
    if(!syncMode)
    {
        QApplication::setQuitOnLastWindowClosed(false);

        singleApp->connect(singleApp, &QtSingleApplication::lastWindowClosed,
                           singleApp, &QtSingleApplication::quit);

        // Прием сообщений, испускаемых другим экземпляром MyTetra с помощью консольных команд "--control"
        singleApp->connect(singleApp, &QtSingleApplication::messageReceived,
                           &win, &MainWindow::messageHandler);

        // Синхронный протокол запрос-ответ для mcp-команд: GUI применяет
        // команду и возвращает итог сразу в сокет, сервер не гадает по mtime.
        // Не-MCP сообщения идут старым путём (ack + messageReceived выше)
        singleApp->setMcpResponder([&win](const QString &message) -> QByteArray
        {
          return win.handleMcpMessage(message);
        });
    }

    // Окно сплеш-скрина скрывается
    if (AppContext::instance().appConfig()->uiSection()->getShowSplashScreen())
        splash.finish(&win);

    // Headless-режим синхронизации: --sync-server [--sync-port N] [--sync-pair PIN]
    // поднимает хаб, --sync-to HOST — выполняет одну сессию и выходит с кодом.
    // --sync-status — показать identity/пару и выйти, --sync-forget —
    // сбросить пару и выйти. Нужно для скриптовых прогонов и тестов без GUI,
    // а также для удобного переспаривания вживую.
    // Порт с develop-v1-sync (feat/617)
    {
        const QStringList args=app.arguments();

        auto argValue=[&args](const QString &name, const QString &def) -> QString {
            const int i=args.indexOf(name);
            if(i>=0 && i+1<args.size() && !args.at(i+1).startsWith(QStringLiteral("-")))
                return args.at(i+1);
            return def;
        };

        // Локальные команды: сервер не нужен, выполняем и выходим сразу
        if(args.contains(QStringLiteral("--sync-status")))
        {
            printSyncStatus();
            return 0;
        }

        // Скан сети: найти хабы в LAN (CLI-паритет кнопки Scan в окне
        // устройств). Отвечают хабы с запущенным sync-сервером
        if(args.contains(QStringLiteral("--sync-scan")))
        {
            const quint16 scanPort=static_cast<quint16>(
                argValue(QStringLiteral("--sync-port"),
                         QStringLiteral("47777")).toUShort());

            printf("Scanning local network on UDP port %u ...\n", scanPort);
            fflush(stdout);

            const QList<SyncDiscoveredDevice> found=
                SyncDiscovery::scan(mytetraConfig.get_syncDeviceId(), scanPort);

            if(found.isEmpty())
                printf("No devices found. Check that the sync server is "
                       "running in the same network on this port.\n");

            for(const SyncDiscoveredDevice &device : found)
                printf("  - %s id=%s at %s:%u\n",
                       device.deviceName.isEmpty() ? "(unnamed)"
                          : device.deviceName.toLocal8Bit().data(),
                       device.deviceId.toLocal8Bit().data(),
                       device.address.toLocal8Bit().data(),
                       device.port);

            return 0;
        }

        if(args.contains(QStringLiteral("--sync-forget")))
        {
            // Кольцо целиком: все пары, иначе второй пир останется
            mytetraConfig.clear_syncSecretsRing();
            mytetraConfig.set_syncGroupId(QString());

            for(const AppConfig::SyncDeviceInfo &info
                : mytetraConfig.get_syncDevices())
                mytetraConfig.remove_syncDevice(info.id);

            // Журнал синка — тоже в новую эпоху: старые tombstone'ы
            // после переспаривания убивали бы данные пира
            SyncSidecar::reset();

            printf("Sync pairing cleared (secret, group, peer, device list "
                   "and sync journal). "
                   "Re-pair both sides with the same --sync-pair PIN.\n");
            return 0;
        }

        // Точечные операции окна Sync devices, те же гейты:
        // --sync-unpair ID рвет пару (секрет+привязка+группа),
        // --sync-remove ID забывает устройство (с автосбросом при пустом списке)
        const QString unpairId=argValue(QStringLiteral("--sync-unpair"), QString());
        const QString removeId=argValue(QStringLiteral("--sync-remove"), QString());

        if(!unpairId.isEmpty() || !removeId.isEmpty())
        {
            const QString id=!unpairId.isEmpty() ? unpairId : removeId;
            const bool wasPaired=mytetraConfig.get_syncSecretsRing()
                .contains(id);
            const bool wasPrimary=(mytetraConfig.get_syncPairedDeviceId()==id);

            if(wasPaired)
            {
                mytetraConfig.clear_syncDeviceSecret(id);

                if(wasPrimary
                   || mytetraConfig.get_syncSecretsRing().isEmpty())
                {
                    mytetraConfig.set_syncPairingSecret(QString());
                    mytetraConfig.set_syncPairedDeviceId(QString());
                    mytetraConfig.set_syncGroupId(QString());
                    SyncSidecar::reset();
                }
            }

            if(!removeId.isEmpty())
            {
                mytetraConfig.remove_syncDevice(id);

                // Кольцо пусто — вне сетей: группу и привязку чистим
                // независимо от оставшихся строк-«визиток»
                if(mytetraConfig.get_syncSecretsRing().isEmpty())
                {
                    mytetraConfig.set_syncPairingSecret(QString());
                    mytetraConfig.set_syncGroupId(QString());
                    mytetraConfig.set_syncPairedDeviceId(QString());

                    if(wasPaired)
                        SyncSidecar::reset();
                }
            }

            printf("Sync: device %s %s.\n",
                   id.toLocal8Bit().data(),
                   wasPaired ? "unpaired" : "not paired, list updated");
            return 0;
        }

        quint16 syncPort=static_cast<quint16>(argValue(QStringLiteral("--sync-port"),
                                                      QStringLiteral("47777")).toUShort());
        const QString syncPin=argValue(QStringLiteral("--sync-pair"), QString());
        const bool doServe=args.contains(QStringLiteral("--sync-server"));
        const bool doSyncTo=args.contains(QStringLiteral("--sync-to"));
        const QString syncHost=argValue(QStringLiteral("--sync-to"), QString());

        // Серверные политики спаривания: флаги перекрывают conf.ini
        if(args.contains(QStringLiteral("--sync-block-pairing")))
            mytetraConfig.set_syncPairingBlocked(true);

        if(args.contains(QStringLiteral("--sync-allow-pairing")))
            mytetraConfig.set_syncPairingBlocked(false);

        if(args.contains(QStringLiteral("--sync-pair-bind-ip")))
            mytetraConfig.set_syncPairBindIp(true);

        if(args.contains(QStringLiteral("--sync-no-pair-bind-ip")))
            mytetraConfig.set_syncPairBindIp(false);

        // Серверный TLS: cert/key включают HTTPS на том же порту
        const QString tlsCert=argValue(QStringLiteral("--sync-tls-cert"),
                                       QString());
        const QString tlsKey=argValue(QStringLiteral("--sync-tls-key"),
                                      QString());

        if(!tlsCert.isEmpty() || !tlsKey.isEmpty())
        {
            mytetraConfig.set_syncTlsCertPath(tlsCert);
            mytetraConfig.set_syncTlsKeyPath(tlsKey);
            mytetraConfig.set_syncTlsEnabled(true);
        }

        const QString advertiseHost=
            argValue(QStringLiteral("--sync-advertise-host"), QString());

        if(!advertiseHost.isEmpty())
            mytetraConfig.set_syncAdvertiseHost(advertiseHost);

        if(args.contains(QStringLiteral("--sync-no-tls")))
            mytetraConfig.set_syncTlsEnabled(false);

        // Клиентский TLS: режим и пин self-signed сертификата
        const QString clientTls=argValue(QStringLiteral("--sync-client-tls"),
                                         QString());

        if(clientTls==QStringLiteral("off"))
            mytetraConfig.set_syncTlsClientMode(0);
        else if(clientTls==QStringLiteral("prefer"))
            mytetraConfig.set_syncTlsClientMode(1);
        else if(clientTls==QStringLiteral("require"))
            mytetraConfig.set_syncTlsClientMode(2);

        if(doSyncTo)
        {
            const QString tlsPin=argValue(QStringLiteral("--sync-tls-pin"),
                                          QString());

            if(!tlsPin.isEmpty() && !syncHost.isEmpty())
                mytetraConfig.set_syncTlsPin(syncHost, syncPort, tlsPin);
        }

        if(doServe)
        {
            if(!win.startSyncServer(syncPort, syncPin))
            {
                printf("Sync server: cannot listen on port %u\n", syncPort);
                return 3;
            }

            printf("Sync server started on port %u\n", syncPort);
        }

        if(doSyncTo)
        {
            if(syncHost.isEmpty())
            {
                printf("Sync: --sync-to requires a host.\n");
                fflush(stdout);
                return 4;
            }

            bool syncOk=false;
            const QString report=win.runSyncToHeadless(syncHost, syncPin,
                                                       syncPort, syncOk);
            printf("%s\n", report.toLocal8Bit().data());
            fflush(stdout);

            // Разовый прогон без сервера — выходим с кодом результата
            if(!doServe)
                return syncOk ? 0 : 4;
        }
    }

    return app.exec();
}
