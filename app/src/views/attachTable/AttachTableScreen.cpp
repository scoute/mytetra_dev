#include <QDebug>
#include "libraries/helpers/IconHelper.h"
#include <QToolBar>
#include <QVBoxLayout>
#include <QAction>
#include <QRadioButton>

#include "AttachTableScreen.h"
#include "AttachTableView.h"
#include "AttachTableTileView.h"
#include "controllers/attachTable/AttachTableController.h"
#include "libraries/ShortcutManager.h"
#include "libraries/helpers/ActionHelper.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"

AttachTableScreen::AttachTableScreen(QWidget *parent) : QWidget(parent)
{
  // По факту объект этого класса имеется в единичном экземпляре. Такой объект сам задает себе имя
  this->setObjectName("attachTableScreen");

  // Создаются действия. Они используются как в данном классе (на кнопках), так и в контекстном меню в AttachTableView
  setupActions();
  setupShortcuts();

  // Инициализируется контроллер списка файлов
  attachTableController=new AttachTableController(this, parent);
  attachTableController->setObjectName("attachTableController");

  setupUI();
  setupSignals();
  assembly();
}

AttachTableScreen::~AttachTableScreen()
{

}

// Настройка возможных действий
void AttachTableScreen::setupActions(void)
{
  // Добавление локального файла
  actionAddAttach = new QAction(this);
  actionAddAttach->setIcon(IconHelper::icon(":/resource/pic/attach_add.svg"));

  // Добавление локального файла
  actionAddAttachFromUrl = new QAction(this);
  actionAddAttachFromUrl->setIcon(IconHelper::icon(":/resource/pic/attach_add_from_url.svg"));

  // Добавление линка на локальный файл
  actionAddLink = new QAction(this);
  actionAddLink->setIcon(IconHelper::icon(":/resource/pic/attach_add_link.svg"));

  // Редактирование информации о файле (имени файла)
  actionEditFileName = new QAction(this);
  actionEditFileName->setIcon(IconHelper::icon(":/resource/pic/attach_edit.svg"));

  // Удаление файла
  actionDeleteAttach = new QAction(this);
  actionDeleteAttach->setIcon(IconHelper::icon(":/resource/pic/attach_delete.svg"));

  // Просмотр файла
  actionOpenAttach = new QAction(this);
  actionOpenAttach->setIcon(IconHelper::icon(":/resource/pic/attach_preview.svg"));

  // Сохранить как... файл
  actionSaveAsAttach = new QAction(this);
  actionSaveAsAttach->setIcon(IconHelper::icon(":/resource/pic/attach_save_as.svg"));

  // Информация об аттаче
  actionShowAttachInfo = new QAction(this);
  actionShowAttachInfo->setIcon(IconHelper::icon(":/resource/pic/attach_info.svg"));

  // Переключение на редактор
  actionSwitchToEditor = new QAction(this);
  actionSwitchToEditor->setIcon(IconHelper::icon(":/resource/pic/attach_switch_to_editor.svg"));

  // Переключатель вида создается здесь, а не в setupUI: тексты ему
  // выставляет setupShortcuts, который идет раньше setupUI
  viewModeListRadio=new QRadioButton(this);
  viewModeTilesRadio=new QRadioButton(this);
}

void AttachTableScreen::setupShortcuts(void)
{
    qDebug() << "Setup shortcut for" << staticMetaObject.className();

    AppContext::instance().shortcutManager()->initAction("attach-addAttach",        actionAddAttach );
    AppContext::instance().shortcutManager()->initAction("attach-addAttachFromUrl", actionAddAttachFromUrl );
    AppContext::instance().shortcutManager()->initAction("attach-addLink",          actionAddLink );
    AppContext::instance().shortcutManager()->initAction("attach-editFileName",     actionEditFileName );
    AppContext::instance().shortcutManager()->initAction("attach-deleteAttach",     actionDeleteAttach );
    AppContext::instance().shortcutManager()->initAction("attach-openAttach",       actionOpenAttach );
    AppContext::instance().shortcutManager()->initAction("attach-saveAsAttach",     actionSaveAsAttach );
    AppContext::instance().shortcutManager()->initAction("attach-showAttachInfo",   actionShowAttachInfo );
    AppContext::instance().shortcutManager()->initAction("attach-switchToEditor",   actionSwitchToEditor );

    viewModeListRadio->setText(tr("List"));
    viewModeTilesRadio->setText(tr("Tiles"));
}

void AttachTableScreen::setupUI(void)
{
  // Создание тулбара
  toolsLine=new QToolBar(this);

  // Создание кнопок на тулбаре
  insertActionAsButton(toolsLine, actionAddAttach);
  insertActionAsButton(toolsLine, actionAddAttachFromUrl);
  insertActionAsButton(toolsLine, actionAddLink);
  insertActionAsButton(toolsLine, actionEditFileName);
  insertActionAsButton(toolsLine, actionDeleteAttach);
  insertActionAsButton(toolsLine, actionSaveAsAttach);
  insertActionAsButton(toolsLine, actionOpenAttach);
  insertActionAsButton(toolsLine, actionShowAttachInfo);

  toolsLine->addSeparator();

  insertActionAsButton(toolsLine, actionSwitchToEditor);

  // Переключатель вида: список или плитка. Радиокнопки созданы
  // в setupActions, с общим родителем взаимоисключающие штатно,
  // тексты обновляются в setupShortcuts вместе с остальными подписями
  toolsLine->addSeparator();

  toolsLine->addWidget(viewModeListRadio);
  toolsLine->addWidget(viewModeTilesRadio);
}

void AttachTableScreen::setupSignals(void)
{
  // Связывание действий
  connect(actionAddAttach,        &QAction::triggered, attachTableController, &AttachTableController::onAddAttach);
  connect(actionAddAttachFromUrl, &QAction::triggered, attachTableController, &AttachTableController::onAddAttachFromUrl);
  connect(actionAddLink,          &QAction::triggered, attachTableController, &AttachTableController::onAddLink);
  connect(actionEditFileName,     &QAction::triggered, attachTableController, &AttachTableController::onEditFileName);
  connect(actionDeleteAttach,     &QAction::triggered, attachTableController, &AttachTableController::onDeleteAttach);
  connect(actionOpenAttach,       &QAction::triggered, attachTableController, &AttachTableController::onOpenAttach);
  connect(actionSaveAsAttach,     &QAction::triggered, attachTableController, &AttachTableController::onSaveAsAttach);

  connect(actionShowAttachInfo,   &QAction::triggered, attachTableController, &AttachTableController::onShowAttachInfo);

  connect(actionSwitchToEditor,   &QAction::triggered, attachTableController, &AttachTableController::onSwitchToEditor);

  // Переключение вида списка/плитки
  connect(viewModeListRadio,  &QRadioButton::toggled,
          this,               &AttachTableScreen::onAttachViewModeChanged);
  connect(viewModeTilesRadio, &QRadioButton::toggled,
          this,               &AttachTableScreen::onAttachViewModeChanged);

  // Обновление горячих клавиш, если они были изменены
  connect(AppContext::instance().shortcutManager(), &ShortcutManager::updateWidgetShortcut, this, &AttachTableScreen::setupShortcuts);
}

void AttachTableScreen::onAttachViewModeChanged(void)
{
  // Слот зовется от обеих радиокнопок — реакция только на включение
  if(viewModeTilesRadio->isChecked())
    AppContext::instance().appConfig()->uiSection()->set_attachViewMode("tiles");
  else if(viewModeListRadio->isChecked())
    AppContext::instance().appConfig()->uiSection()->set_attachViewMode("list");
  else
    return;

  AppContext::instance().appConfig()->sync();
  updateAttachViewVisibility();
}

void AttachTableScreen::updateAttachViewVisibility(void)
{
  const bool tilesMode=(AppContext::instance().appConfig()->uiSection()->get_attachViewMode()=="tiles");

  // Блокировка сигналов: checked выставляется программно
  viewModeListRadio->blockSignals(true);
  viewModeTilesRadio->blockSignals(true);
  viewModeListRadio->setChecked(!tilesMode);
  viewModeTilesRadio->setChecked(tilesMode);
  viewModeListRadio->blockSignals(false);
  viewModeTilesRadio->blockSignals(false);

  attachTableController->getView()->setVisible(!tilesMode);
  attachTableController->getTileView()->setVisible(tilesMode);
}

void AttachTableScreen::assembly(void)
{

  screenLayout=new QVBoxLayout(); // todo: Добавить this?

  screenLayout->addWidget(toolsLine);
  screenLayout->addWidget(attachTableController->getView());
  screenLayout->addWidget(attachTableController->getTileView());

  // Начальный вид из конфига (список по умолчанию)
  updateAttachViewVisibility();

  setLayout(screenLayout);

  // Границы убираются, так как данный объект будет использоваться как виджет
  QLayout *lt;
  lt=layout();
  lt->setContentsMargins(0,0,0,0);
}

// Очистка таблицы приаттаченных файлов
// Список на экране должен быть пустой
// Вызывается в моменты, когда ни одна запись не выбрана или содержимое записи недоступно
void AttachTableScreen::clear()
{
  attachTableController->setAttachTableData(NULL);
}

void AttachTableScreen::setReadOnly(bool state)
{
  // Обрабатываются разрешаемые/запрещаемые действия
  actionAddAttach->setEnabled( !state );
  actionAddAttachFromUrl->setEnabled( !state );
  actionAddLink->setEnabled( !state );
  actionEditFileName->setEnabled( !state );
  actionDeleteAttach->setEnabled( !state );
}
