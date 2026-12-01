#include <QWidget>
#include <QVBoxLayout>
#include <QStringList>
#include <QMessageBox>
#include <QCheckBox>
#include <QRadioButton>
#include <QGroupBox>
#include <QPushButton>

#include "AppConfigPage_RecordTable.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/FixedParameters.h"
#include "controllers/recordTable/RecordTableController.h"
#include "libraries/helpers/ObjectHelper.h"
#include "views/record/MetaEditor.h"
#include "views/mainWindow/MainWindow.h"
#include "views/toolbarSettings/MainToolbarSettingsScreen.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"
#include "models/appConfig/AppConfigRecordTable.h"

AppConfigPage_RecordTable::AppConfigPage_RecordTable(QWidget *parent) : ConfigPage(parent)
{
  qDebug() << "Create record table config page";

  QStringList allFieldNames=FixedParameters::recordFieldAvailableList;
  QMap<QString, QString> descriptionFields=FixedParameters::recordFieldDescription( allFieldNames );
  QStringList showFields=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields();

  // Создаются чекбоксы для каждого поля, хранимого в записи.
  // Без подписи (служебные вроде favorite) не создаются:
  // пустой чекбокс-невидимка хуже отсутствия
  for(int i=0; i<allFieldNames.size(); i++)
  {
    QString name=allFieldNames[i];

    if(!FixedParameters::isRecordFieldColumn(name))
      continue;

    fields[ name ]=new QCheckBox(this);

    fields[ name ]->setText( descriptionFields.value(name) ); // Ранее было tr(descriptionFields.value(name).toLocal8Bit().data()), разобраться зачем

    if( showFields.contains(name) )
      fields[ name ]->setCheckState( Qt::Checked );
  }

  // Область настройки видимости заголовков
  showHorizontalHeader=new QCheckBox(this);
  showHorizontalHeader->setText( tr("Show horisontal header") );
  if(AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowHorizontalHeaders())
    showHorizontalHeader->setCheckState( Qt::Checked );

  showVerticalHeader=new QCheckBox(this);
  showVerticalHeader->setText( tr("Show row number") );
  if(AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowVerticalHeaders())
    showVerticalHeader->setCheckState( Qt::Checked );

  QVBoxLayout *vboxVisibleHeaders = new QVBoxLayout;
  vboxVisibleHeaders->addWidget(showHorizontalHeader);
  vboxVisibleHeaders->addWidget(showVerticalHeader);

  groupBoxVisibleHeaders = new QGroupBox(tr("Headers and numbers visible"));
  groupBoxVisibleHeaders->setLayout(vboxVisibleHeaders);

  // Шапка заметки над редактором: название и автор отъедают место,
  // отключаются здесь
  showRecordHeader=new QCheckBox(this);
  showRecordHeader->setText( tr("Show note header (name and author)") );
  if(AppContext::instance().appConfig()->uiSection()->get_recordHeaderVisible())
    showRecordHeader->setCheckState( Qt::Checked );

  QVBoxLayout *vboxNoteHeader = new QVBoxLayout;
  vboxNoteHeader->addWidget(showRecordHeader);

  QGroupBox *groupBoxNoteHeader = new QGroupBox(tr("Note header"));
  groupBoxNoteHeader->setLayout(vboxNoteHeader);

  // Положение списка записей: справа от дерева либо под деревом
  // в левой колонке. Радио стоит первым на странице по просьбе пользователей
  positionRight=new QRadioButton(this);
  positionRight->setText(tr("To the right of the tree (default)"));

  positionUnder=new QRadioButton(this);
  positionUnder->setText(tr("Under the tree"));

  if(AppContext::instance().appConfig()->uiSection()->get_recordTableUnderTree())
    positionUnder->setChecked(true);
  else
    positionRight->setChecked(true);

  QVBoxLayout *vboxPosition = new QVBoxLayout;
  vboxPosition->addWidget(positionRight);
  vboxPosition->addWidget(positionUnder);

  groupBoxPosition = new QGroupBox(tr("Notes list position"));
  groupBoxPosition->setLayout(vboxPosition);

  // Область настройки видимости столбцов
  QVBoxLayout *vboxVisibleColumns = new QVBoxLayout;
  foreach(QCheckBox *currentCheckBox, fields)
    vboxVisibleColumns->addWidget(currentCheckBox);

  groupBoxVisibleColumns = new QGroupBox(tr("Columns visible"));
  groupBoxVisibleColumns->setLayout(vboxVisibleColumns);

  // Собирается основной слой
  QVBoxLayout *central_layout=new QVBoxLayout();

  central_layout->addWidget(groupBoxPosition);
  central_layout->addWidget(groupBoxNoteHeader);
  central_layout->addWidget(groupBoxVisibleHeaders);
  central_layout->addWidget(groupBoxVisibleColumns);

  // Кнопка открытия диалога настройки кнопок основных тулбаров
  editToolbarButtons=new QPushButton(this);
  editToolbarButtons->setText(tr("Edit toolbar buttons"));
  editToolbarButtons->setSizePolicy(QSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed, QSizePolicy::ToolButton));
  central_layout->addWidget(editToolbarButtons);

  central_layout->addStretch();

  // Устанавливается основной слой
  setLayout(central_layout);

  setupSignals();
}

void AppConfigPage_RecordTable::setupSignals(void)
{
  QMapIterator<QString, QCheckBox *> i(fields);
  while (i.hasNext())
  {
    i.next();
    connect(i.value(), &QCheckBox::toggled,
            this,      &AppConfigPage_RecordTable::onFieldToggle);
  }

  // Указатель на контроллер таблицы конечных записей
  RecordTableController *recordTableController=find_object<RecordTableController>("recordTableController");

  // При изменении настроек отображения таблицы конечных записей должен вызываться соответствующий слот контроллера (чтобы перечиталась ширина столбцов)
  connect(this,                  &AppConfigPage_RecordTable::recordTableConfigChange,
          recordTableController, &RecordTableController::onRecordTableConfigChange);

  connect(editToolbarButtons, &QPushButton::clicked,
          this,              &AppConfigPage_RecordTable::onClickedEditToolbarButtons);
}

void AppConfigPage_RecordTable::onClickedEditToolbarButtons(void)
{
  MainToolbarSettingsScreen toolbuttonsScreen(this);
  toolbuttonsScreen.exec();
}

// Слот, срабатывающий каждый раз когда изменяется чекбокс любого поля
void AppConfigPage_RecordTable::onFieldToggle(bool flag)
{
 Q_UNUSED(flag);

 int count=0;

  QMapIterator<QString, QCheckBox *> i(fields);
  while (i.hasNext())
  {
    i.next();

    if(i.value()->isChecked())
      count++;
  }

  // Если пользователь снял флажки со всех полей
  if(count==0)
  {
    QMessageBox msgBox;
    msgBox.setText("Can't check off all fields.");
    msgBox.exec();

    fields["name"]->setCheckState( Qt::Checked );
  }

}

void AppConfigPage_RecordTable::retranslateUi(void)
{
  QStringList allFieldNames=FixedParameters::recordFieldAvailableList;
  QMap<QString, QString> descriptionFields=FixedParameters::recordFieldDescription(allFieldNames);

  QMapIterator<QString, QCheckBox *> i(fields);

  while(i.hasNext())
  {
    i.next();
    i.value()->setText(descriptionFields.value(i.key()));
  }

  showHorizontalHeader->setText(tr("Show horisontal header"));
  showVerticalHeader->setText(tr("Show row number"));

  positionRight->setText(tr("To the right of the tree (default)"));
  positionUnder->setText(tr("Under the tree"));

  groupBoxPosition->setTitle(tr("Notes list position"));
  groupBoxVisibleHeaders->setTitle(tr("Headers and numbers visible"));
  groupBoxVisibleColumns->setTitle(tr("Columns visible"));

  editToolbarButtons->setText(tr("Edit toolbar buttons"));
}

// Метод должен возвращать уровень сложности сделанных изменений
// 0 - изменения не требуют перезапуска программы
// 1 - изменения требуют перезапуска программы
int AppConfigPage_RecordTable::applyChanges(void)
{
 qDebug() << "Apply changes record table";

 // Запоминается ширина полей
 // Это надо сделать в первую очередь, потому что в дальнейшем после перечитывания модели и
 // установки заголовков таблицы конечных записей слетают ширины полей (устанавливаюся в 100 px самим Qt)
 QStringList showFields=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields();
 QStringList fieldsWidth=AppContext::instance().appConfig()->recordTableSection()->getRecordTableFieldsWidth();
 qDebug() << "showFields" << showFields;
 qDebug() << "fieldsWidth" << fieldsWidth;

 // Запоминание в конфигурацию отображения горизонтальных заголовков
 // fix/624: флаг нужен чтобы не дергать reset таблицы при ОК,
 // когда пользователь менял только соседние страницы (например,
 // галку отладки): лишний begin/endReset на висячей таблице
 // ронял proxy в create_mapping (SIGSEGV по ОК в настройках)
 bool tableChanged=false;
 if(AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowHorizontalHeaders()!=showHorizontalHeader->isChecked())
 {
   AppContext::instance().appConfig()->recordTableSection()->setRecordTableShowHorizontalHeaders(showHorizontalHeader->isChecked());
   tableChanged=true;
 }

 // Запоминание в конфигурацию отображения нумерации строк
 if(AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowVerticalHeaders()!=showVerticalHeader->isChecked())
 {
   AppContext::instance().appConfig()->recordTableSection()->setRecordTableShowVerticalHeaders(showVerticalHeader->isChecked());
   tableChanged=true;
 }

 // Шапка заметки: пишется в конфиг и применяется живьем
 // к открытой записи без перезапуска
 if(AppContext::instance().appConfig()->uiSection()->get_recordHeaderVisible()!=showRecordHeader->isChecked())
 {
   AppContext::instance().appConfig()->uiSection()->set_recordHeaderVisible(showRecordHeader->isChecked());

   MetaEditor *metaEditor=find_object<MetaEditor>("editorScreen");
   if(metaEditor!=nullptr)
     metaEditor->updateRecordHeaderVisibility();
 }

 // Положение списка записей: пишется в конфиг и применяется живьем
 // перестановкой виджетов без перезапуска
 if(AppContext::instance().appConfig()->uiSection()->get_recordTableUnderTree()!=positionUnder->isChecked())
 {
   AppContext::instance().appConfig()->uiSection()->set_recordTableUnderTree(positionUnder->isChecked());

   MainWindow *mainWindow=find_object<MainWindow>("mainwindow");

   if(mainWindow!=nullptr)
     mainWindow->applyRecordTablePosition();
 }

 QStringList addFieldsList; // Список полей, которые добавились в результате настройки
 QStringList removeFieldsList; // Список полей, которые должны удалиться в результате настройки

 // Определение, какие поля нужно добавить, какие удалить
 QMapIterator<QString, QCheckBox *> i(fields);
 while (i.hasNext())
 {
   i.next();

   // Если поле добавилось
   if( !showFields.contains(i.key()) && i.value()->isChecked())
     addFieldsList << i.key();

   // Если поле удалилось
   if( showFields.contains(i.key()) && !i.value()->isChecked() )
     removeFieldsList << i.key();
 }

 qDebug() << "addFieldsList" << addFieldsList;
 qDebug() << "removeFieldsList" << removeFieldsList;

 // Результирующий список полей
 QStringList newShowFields;

 // Добавление полей в результирующий список
 newShowFields=showFields+addFieldsList;

 // Удаление полей в результирующем списке
 foreach(QString removeFieldName, removeFieldsList)
   newShowFields.removeAll(removeFieldName);

 qDebug() << "newShowFields" << newShowFields;

 // Набор столбцов реально поменялся — нужен reset модели.
 // Без изменений reset не дергаем (fix/624): раньше emit шел
 // при каждом ОК, даже когда меняли соседнюю страницу
 if(newShowFields!=showFields)
   tableChanged=true;

 // Установка имен полей в конфигурацию
 if(tableChanged)
   AppContext::instance().appConfig()->recordTableSection()->setRecordTableShowFields(newShowFields);

 // Если полей становится больше чем было
 if( newShowFields.size() > showFields.size() )
 {
   qDebug() << "Add fields width process...";

   // Ширина всех полей
   float fullWidth=0.0;
   foreach(QString currentWidth, fieldsWidth)
     fullWidth+=currentWidth.toFloat();

   qDebug() << "fullWidth" << fullWidth;

   // Уменьшается ширина существующих полей
   QStringList newFieldsWidth;
   float insertFieldWidth=100.0;
   float insertFullWidth=insertFieldWidth * ( newShowFields.size() - showFields.size() );
   float coefficient=(fullWidth-insertFullWidth)/fullWidth;
   foreach(QString currentWidth, fieldsWidth)
     newFieldsWidth << QString::number( (int)(currentWidth.toFloat()*coefficient) );

   qDebug() << "insertFullWidth" << insertFullWidth;
   qDebug() << "coefficient" << coefficient;
   qDebug() << "newFieldsWidth" << newFieldsWidth;

   // Добавляются ширины добавленных полей
   for(int n=0; n<(newShowFields.size() - showFields.size()); n++)
     newFieldsWidth << QString::number( (int)insertFieldWidth );

   qDebug() << "newFieldsWidth" << newFieldsWidth;

   // Новые ширины полей запомниаются в конфигурацию
   AppContext::instance().appConfig()->recordTableSection()->setRecordTableFieldsWidth(newFieldsWidth);
 }

 // Если полей становится меньше чем было
 if( newShowFields.size() < showFields.size() )
 {
   qDebug() << "Remove fields width process...";

   QStringList newFieldsWidth=fieldsWidth;

   qDebug() << "newFieldsWidth" << newFieldsWidth;

   for(int n=0; n<(newShowFields.size() - showFields.size()); n++)
     newFieldsWidth.removeLast();

   qDebug() << "newFieldsWidth in result" << newFieldsWidth;

   // Установка новых ширин полей в конфигурацию
   AppContext::instance().appConfig()->recordTableSection()->setRecordTableFieldsWidth(newFieldsWidth);
 }

 // Если полей столько же сколько и было
 if( newShowFields.size() == showFields.size() )
 {
   qDebug() << "Count of field not changed. Set previous fields width" << fieldsWidth;

   // Установка запомненных ширин полей в конфигурацию
   // Так как это значение в конфигурации было искажено в момент переподключения модели
   if(tableChanged)
     AppContext::instance().appConfig()->recordTableSection()->setRecordTableFieldsWidth(fieldsWidth);
 }

 if(tableChanged)
   emit recordTableConfigChange();
 else
   qDebug() << "Record table config unchanged, skip reset (fix/624)";

 return 0;
}
