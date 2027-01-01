#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QMap>
#include <QJsonObject>
#include <QByteArray>
#include <QtXml>
#include <QtGui>
#include <QDebug>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSystemTrayIcon>

#include "libraries/Clipper.h"
#include "views/mcpHistory/McpHistoryDialog.h"
#include "libraries/sync/SyncSession.h"
#include "libraries/sync/SyncPreview.h"


class QAction;
class QWidget;
class QMenu;
class QCloseEvent;
class QSplitter;
class QStatusBar;
class QLabel;
class QProgressDialog;
class QTimer;
class QTableWidget;
class QDockWidget;

class TreeScreen;
class MetaEditor;
class RecordTableScreen;
class FindScreen;
class HistoryPanel;
class BacklinksPanel;
class TagsPanel;
class PlaylistPanel;
class WindowSwitcher;
class CommandRunner;
class SyncHub;
class TrayManager;
class MenuBuilder;
class McpGuiBridge;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow();
    virtual ~MainWindow();

    TreeScreen *treeScreen=nullptr;
    RecordTableScreen *recordTableScreen=nullptr;
    MetaEditor *editorScreen=nullptr;
    FindScreen *findScreenDisp=nullptr;
    QStatusBar *statusBar=nullptr;

    // Статистика базы справа в статусбаре (постоянный виджет)
    QLabel *statsLabel=nullptr;

    // Стартовый прогресс на все фазы до show(): создается первым делом
    // в конструкторе, прячется из main после win.show(). Без кнопки
    // отмены: старт прервать нельзя. minimumDuration прячет вспышку
    // на маленьких базах
    QProgressDialog *startupProgress=nullptr;

    // Позиция курсора заметки. Обычный (не постоянный) виджет статусбара:
    // важные showMessage-сообщения его перекрывают
    QLabel *cursorLabel=nullptr;

    // Полоса MCP-сессии сверху: крупно, немодально, без кнопки.
    // Висит всё время пока жив хоть один MCP-пир (Hello/Bye + TTL),
    // скрыть или подтвердить нельзя. Инлайн-стиль (не тема):
    // одинаково заметна в светлой и тёмной теме
    QWidget *mcpBannerBar=nullptr;
    QLabel *mcpBanner=nullptr;
    QTimer *mcpBannerTimer=nullptr;


    // Умное автосохранение: single-shot цепочка, интервал перечитывается
    // из конфига при каждом срабатывании. Только при реальных правках:
    // без изменений ни файла ни коммита. Модальный диалог (превью
    // отката и прочие) сохранение на этот круг пропускает
    QTimer *autosaveTimer=nullptr;


    McpHistoryDialog *mcpHistoryDialog=nullptr;
    WindowSwitcher *windowSwitcher=nullptr;

    void restoreWindowGeometry(void);
    void restoreTreePosition(void);
    void restoreRecordTablePosition(void);
    void restoreEditorCursorPosition(void);
    void restoreEditorScrollBarPosition(void);
    void restoreFindOnBaseVisible(void);
    void restoreAllWindowState(void);

    void restoreDockableWindowsState(void);

    void setTreePosition(QStringList path);
    bool isTreePositionCrypt();

    void setRecordtablePositionById(QString id);

    //! Вспомогательный метод, который комплексно устанавливает
    //! путь в дереве и запись в таблице записей
    //! (в слотах чтобы клиппер мог прыгать к дублям через invokeMethod
    //! без линка MainWindow)
    void setTreeAndRecordtablePositions(QStringList treePath, QString recordId);

    void synchronization(bool visible=true);

    // --- Wi-Fi sync v2 (порт с develop-v1-sync, feat/615) ---
    // Занятость нативного синка для фонового таймера (окно устройств
    // не проходит через runToolbarNativeSync и раньше не выставляло флаг)
    void setNativeSyncBusy(bool busy);

    // После нативного синка: обновить/закрыть откреплённые окна,
    // которые держали старые Record (сессия уже сделала reload модели)
    void finishNativeSyncUi(void);

    // Headless sync-режим определяется флагами запуска, а не состоянием:
    // в нем нет дисплея, поэтому рестор и сейв UI-позиции пропускаются
    // (иначе клик по шифроветке = модальный пароль = вечный вис)
    static bool isSyncHeadlessMode(void);

    // Headless-синк: без диалогов. pin — для первого спаривания.
    // Возвращает текст отчета, ok=false при ошибке.
    // Сервер/меню/CLI — следующим юнитом (feat/616)
    QString runSyncToHeadless(const QString &host,
                              const QString &pin,
                              quint16 port,
                              bool &ok,
                              QString *errorCode=nullptr,
                              const QString &scopeRootId=QString(),
                              const SyncPreview::Decisions *silentDecisions=nullptr,
                              bool silentPush=true,
                              bool silentPull=true);

    // Диалог стратегии первого синка (данные есть с обеих сторон):
    // слить как есть / взять с сервера / заменить серверные / отмена
    static SyncStrategy askSyncStrategy(QWidget *parent,
                                        int localItems, int remoteItems);

    // Длинный отчёт синка в окно диалога не влезает: шаги режем
    // до головы+хвоста, ошибки — первые 50
    static QString trimSyncReportForDialog(const QString &text);

    // Короткая сводка успешного синка: без шагов протокола и без
    // внутренних счётчиков манифеста — только что реально произошло
    static QString syncSuccessSummary(const SyncReport &report,
                                      const QString &peerName=QString());

    // Окно отчёта с выделяемым текстом и кнопкой «Копировать»
    static void showSyncReport(QWidget *parent, const QString &title,
                               const QString &text, bool isError);

    // Окно предпросмотра синка: заполняет decisions, false — отмена.
    // partial — частичное «Применить» из окна (сессия режет план по id
    // тем же выполнением, окно при этом не закрывается)
    bool askSyncPreview(const SyncPreview::Preview &preview,
                        SyncPreview::Decisions &decisions,
                        const QString &host, quint16 port,
                        const SyncSession::PartialSyncer &partial);

    // --- Wi-Fi sync v2: сервер и точка входа (feat/616) ---
    static const quint16 syncDefaultPort;

    // Кнопка синхронизации в нативном режиме: одна взаимная пара —
    // синк сразу, несколько — меню выбора устройства, ноль — окно
    // устройств (там спаривание). interactive=false (таймер) меню
    // и окна не показывает: неоднозначный выбор молча пропускается
    void runToolbarNativeSync(bool interactive);

    // Фоновый тик таймера в нативе: молча, только безопасное, по одной
    // паре за тик (round-robin), не чаще раза в 15 минут
    void backgroundSyncTick(void);

    // Строка «последний синк» в меню Sync + подсказка в трее
    void refreshSyncStatusUi(void);

    // Headless-управление сервером. Порт по умолчанию syncDefaultPort
    bool startSyncServer(quint16 port=syncDefaultPort,
                         const QString &pairingPin=QString());
    void stopSyncServer(void);
    bool isSyncServerRunning(void) const;

    void goWalkHistoryPrevious(void);
    void goWalkHistoryNext(void);

    void saveTextarea(void);

    void saveAllState(void);

    void reload(void);

signals:

    void globalPressKey(int key);
    void globalReleaseKey(int key);

    void doUpdateDetachedWindows();

public slots:
    void applicationExit(void);
    void applicationFastExit(void);
    void commitData(QSessionManager& manager);
    void messageHandler(QString message);

    // Синхронизация пометок меню Вид: слот чтобы дергать
    // из проб и внешних мест (aboutToShow зовет сам)
    void syncViewMenu(void);

    // Применить тему оформления сейчас: записать имя в конфиг,
    // перечитать CSS/иконки и обновить цвета полей заметок
    void applyInterfaceTheme(const QString &themeName);

    // Синхронный ответ на mcp-команду: фасад над McpGuiBridge
    // (дергает сокетный респондер из main). P3: тело уехало в мост
    QByteArray handleMcpMessage(const QString &message);

    // P3: слот старта сессии от моста: обновить диалог и показать

    void toolsFindInBase(void);

    // Прототип семантического поиска (feat/280): модальный диалог
    // поверх FindTableWidget, сайдкар на локалхосте
    void toolsSemanticSearch(void);

    void filePrintPreview(void);

    // Перестановка списка записей: справа от дерева либо под деревом
    // в левой колонке. Вызывается при старте и вживую из настроек
    void applyRecordTablePosition(void);

    void toolsFindInBaseWithText(const QString &text);

    void toolsImagesGallery(void);
    void toolsFilesGallery(void);

    // Показ всплывающего сообщения в системном трее.
    // Молча ничего не делает, если трей недоступен или скрыт
    void showTrayMessage(const QString &title, const QString &text);

    // Веб-клиппер: вставка из буфера в unsorted_notes сейчас
    void runClipperNow(void);

    // Доступ к клипперу для настроек (статус хоткея)
    Clipper *getClipper(void);

    void setupShortcuts(void);

    // Пересчитать и показать статистику базы в статусбаре.
    // Вызывается по сигналам модели
    void updateStats(void);

    // Пересчитать баннер и блокировку по пирам:
    // пиры есть — баннер виден и UI заблокирован, нет — всё снято
    void updateMcpBanner(void);

    // Срабатывание умного автосохранения
    void onAutosaveTimeout(void);

    // Перезапустить цепочку автосохранения с текущим конфигом.
    // Выключено или интервал <1: таймер стоит
    void restartAutosaveTimer(void);

    // Блокировка UI на время MCP-сессии: фан-аут read-only поверх,
    // своё досохраняется до блокировки. MCP-записи не трогает.
    // Идемпотентна: повторный вызов с тем же состоянием ничего не делает
    void setMcpUiLock(bool locked);

    // Передать окну текущий список (с его фильтром)
    void updateMcpHistoryDialog(void);

    // P3: первая Hello-сессия от моста: обновить диалог и показать.
    // Раньше было инлайн в mcpHello-ветке handleMcpCommand
    void onMcpSessionStarted(void);

    // Таблица разбивки статистики для проверки без модального окна
    QTableWidget *buildStatsTableWidget(QWidget *parent);

    // Диалог разбивки статистики по заметкам по клику на строку
    void showStatsDetails(void);

    // Предложение полной статистики после показа окна: быстрый уровень
    // уже виден, дальше по числу записей и запомненной политике -
    // молча, диалогом или никак. Вызывается из main после win.show()
    void checkFullStatsOffer(void);

    // То же окно предложения, что на старте для большой базы.
    // Вызывается кнопкой "Посчитать сейчас" из настроек (см. fix/549)
    void showFullStatsOfferDialog(void);

    // Долгий полный пересчет с прогрессом без кнопки отмены
    void computeFullStatsWithProgress(void);

    // Предложение построить обратный индекс после показа окна: в старте
    // была лишь быстрая загрузка сайдкара. Нет сайдкара или он от другой
    // базы - молча на мелочи, вопросом на большой. Вызывается из main
    // после win.show(), рядом с checkFullStatsOffer()
    void checkBacklinksOffer(void);

    // Долгое построение индекса с прогрессом и кнопкой отмены
    void buildBacklinksWithProgress(void);

    // Автостарт llama-server векторизации (feat/333): если сервер
    // не отвечает на /health, а упакованный ai/embed на месте —
    // поднимаем отдельным процессом (на Windows — свое окно
    // терминала). Отключается env SEMSIDE_AUTOSTART=0.
    // Вызывается из main после win.show(), рядом с
    // checkFullStatsOffer()
    void maybeStartEmbedServer(void);

    // Стартовый диалог на время фаз до show(). Мелочь прячется сама
    // по minimumDuration, большая база видит движение
    QProgressDialog *startupProgressDialog(void);

    // Спрятать стартовый диалог. Вызывается из main после win.show()
    void hideStartupProgress(void);

    // Перевести статичные тексты новым языком без перезапуска.
    // Тексты на шорткатах обновляются отдельно сигналом
    // updateWidgetShortcut, порядок вызывает applyLanguage
    void retranslateUi(void);

private slots:

    void showWindow();

    bool fileSave(void);
    bool fileSaveAs(void);

    void fileDatabasesManagement(void);
    void fileExportBranch(void);
    void fileImportBranch(void);
    void fileImportTelegram(void);

    void filePrint(void);
    void filePrintPdf(void);

    void toolsPreferences(void);
    void onActionLogClicked(void);

    // --- Wi-Fi sync v2: слоты сервера и меню (feat/616) ---
    void onSyncServerToggle(bool checked);
    void onSyncPairing(void);
    void onSyncDevices(void);
    void onSyncHubDataCommitted(void);

    // Попап входящего запроса на пару: Принять / Отказать / Окно устройств
    void onSyncPairRequest(const QString &deviceId, const QString &deviceName);
    void onSyncBlockPairingToggled(bool checked);

    // Клик по пункту меню Темы: переключить интерфейс на выбранную тему
    void onThemeMenuTriggered(QAction *action);

    // Пункт «Настроить тему»: то же окно, что страница Themes в настройках
    void onThemeConfigure(void);

    // Меню Вид: дубли быстрых переключателей отображения
    void onViewHeaderToggled(bool checked);
    void onViewFavoritesToggled(bool checked);
    void onViewTreeFilterToggled(bool checked);
    void onViewToolsToggled(bool checked);
    void onViewSecretColor(void);
    void onViewPaperColor(void);

    // Меню Вид: глобальный режим только чтения
    void onViewReadOnlyToggled(bool checked);
    void applyReadOnly(void);

    void onExpandEditArea(bool flag);

    void onClickHelpAboutMyTetra(void);
    void onClickHelpAboutQt(void);
    void onClickHelpTechnicalInfo(void);

    void onClickFocusTree(void);
    void onClickFocusNoteTable(void);
    void onClickFocusEditor(void);

    void runDirectPreferences(QAction *action);

    void onSyncroCommandFinishWork(void);

    // P3: клик по иконке обрабатывает TrayManager::onIconActivated

    void onFocusChanged(QWidget *, QWidget *);

private:

    void setupUI(void);
    void setupSignals(void);
    void assembly(void);

    void initHiddenActions(void);

    // Меню быстрого переключения темы и пометка в нем текущей темы.
    // Пометка обновляется при каждом открытии меню, так как тему можно
    // сменить и из диалога настроек

    // Меню Вид между Tools и Themes и пометка в нем текущих состояний.
    // Пометка обновляется при каждом открытии, так как все меняется
    // и из других мест (диалог настроек, контекстное меню).
    // Слот чтобы дергать из проб и внешних мест

    void initRecordTableActions(void);

    // P3: трей живет в TrayManager (DI через QWidget-хост).
    // Здесь только владение и два фасада ниже

    // Отложенное применение размеров левой колонки после её показа
    void applyRecordTableSizes(void);

    void saveWindowGeometry(void);
    void saveTreePosition(void);
    void saveRecordTablePosition(void);
    void saveEditorCursorPosition(void);
    void saveEditorScrollBarPosition(void);

    void reloadSaveStage(void);
    void reloadLoadStage(bool isLongTimeReload);

    // Занятость нативного синка (флаг для фонового таймера, feat/615)
    bool m_nativeSyncBusy=false;



    // P3: действия трея переехали в TrayManager

    QAction *actionFocusTree;
    QAction *actionFocusNoteTable;
    QAction *actionFocusEditor;

    // P3: меню и их пункты переехали в MenuBuilder
    // Панель истории посещений. Переключается из меню Tools и горячей
    // клавишей, в закрытом виде место не занимает
    HistoryPanel *historyPanel=nullptr;
    QDockWidget *historyPanelDock=nullptr;

    // Панель входящих ссылок. Переключается из меню Tools,
    // в закрытом виде место не занимает
    BacklinksPanel *backlinksPanel=nullptr;
    QDockWidget *backlinksPanelDock=nullptr;

    // Панель меток. Переключается из меню Tools и горячей
    // клавишей, в закрытом виде место не занимает
    TagsPanel *tagsPanel=nullptr;
    QDockWidget *tagsPanelDock=nullptr;

    // Панель плейлистов аудио. Переключается из меню Tools и горячей
    // клавишей, в закрытом виде место не занимает
    PlaylistPanel *playlistPanel=nullptr;
    QDockWidget *playlistPanelDock=nullptr;

    TrayManager *trayManager=nullptr;
    MenuBuilder *menuBuilder=nullptr;

    // --- Wi-Fi sync v2: сервер и пункты меню Sync (feat/616) ---
    // Сами пункты строит MenuBuilder (меню Sync), сюда — указатели
    // для refreshSyncStatusUi и слотов (берутся из билдера при сборке)
    QAction *actionSyncMenuSyncServer=nullptr;
    QAction *actionSyncMenuBlockPairing=nullptr;
    QAction *actionSyncMenuSyncNow=nullptr;
    QAction *actionSyncMenuLastRun=nullptr;
    QAction *actionSyncMenuSyncPairing=nullptr;
    QAction *actionSyncMenuSyncDevices=nullptr;

    SyncHub *syncHub=nullptr;
    QString m_syncServerError;
    QString m_syncHubPin;
    QString m_syncHubTlsCert;

    // Окно с кодом спаривания уже открыто (защита от дубля попапа)
    bool syncPairPopupActive=false;

    qint64 m_bgLastTickMs=0;
    int m_bgNextPeer=0;

    // P3: мост MCP-сервер -> живой GUI (модель, пиры, история, баннер).
    // MainWindow держит виджеты/диалог/таймер и рендерит по сигналам
    McpGuiBridge *mcpBridge=nullptr;

    // Веб-клиппер (глобальный хоткей -> unsorted_notes)
    Clipper clipper;

    QSplitter *vSplitter;
    QSplitter *hSplitter;
    QSplitter *findSplitter;

    // Левая колонка (дерево над списком записей), существует только
    // в режиме recordTableUnderTree; иначе список в правой колонке
    QSplitter *leftColumnSplitter=nullptr;

    // Счётчик повторов отложенного выставления размеров левой колонки
    int recordTableSizesRetry=0;

    CommandRunner *syncroCommandRun=nullptr;


protected:

    void closeEvent(QCloseEvent *event);

    bool eventFilter( QObject * o, QEvent * e ); // Отслеживание прочих событий

    void keyPressEvent(QKeyEvent *event);
    void keyReleaseEvent(QKeyEvent *event);

    void goWalkHistory(void);

    bool enableRealClose;
    int exitCounter=0;

};
#endif
