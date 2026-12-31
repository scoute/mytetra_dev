#include <QWidget>
#include <QLabel>
#include <QColor>
#include <QFileInfo>
#include <QStatusBar>
#include <QTextCursor>
#include <QTextBlock>
#include <QStringList>
#include <QRegularExpression>
#include <QBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QTimer>
#include <QSplitter>
#include <QDialog>
#include <QMenu>
#include <QAction>
#include <QToolBar>
#include <QToolButton>
#include <QtDebug>

#include "MetaEditor.h"

#include "libraries/wyedit/Editor.h"
#include "libraries/wyedit/EditorTextArea.h"
#include "libraries/wyedit/HtmlSourceEdit.h"
#include "libraries/wyedit/EditorIndentSliderAssistant.h"
#include "libraries/wyedit/EditorToolBarAssistant.h"
#include "libraries/wyedit/indentslider/IndentSlider.h"
#include "libraries/GlobalParameters.h"
#include "views/findInBaseScreen/FindScreen.h"
#include "models/appConfig/AppConfig.h"
#include "views/attachTable/AttachTableScreen.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/helpers/LinkHelper.h"
#include "libraries/FixedParameters.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"

MetaEditor::MetaEditor(QWidget *parent) : Editor(parent)
{
    // Конфигурирование редактора перед инициализацией
    Editor::initEnableAssembly(false); // Стандартная сборка интерфейса редактора отключается
    Editor::initConfigFileName(AppContext::instance().globalParameters()->getWorkDirectory()+"/editorconf.ini");
    Editor::initEnableRandomSeed(false);
    Editor::initDisableToolList( AppContext::instance().appConfig()->uiSection()->getHideEditorTools() );

    // Инициализация редатора
    if(AppContext::instance().appConfig()->uiSection()->getInterfaceMode()=="desktop")
        Editor::init(Editor::WYEDIT_DESKTOP_MODE);
    else if(AppContext::instance().appConfig()->uiSection()->getInterfaceMode()=="mobile")
        Editor::init(Editor::WYEDIT_MOBILE_MODE);
    else
        criticalError("In MetaEditor constructor unknown interface mode: "+AppContext::instance().appConfig()->uiSection()->getInterfaceMode());

    setupLabels();
    setupUI();
    metaAssembly();

    setupSignals();

    // В редакторе устанавливается функция обратного вызова на кнопку Attach
    setAttachCallback( toAttachCallback );

    // Фон поля заметки из настройки поверх цвета темы
    applyNoteColors();

    emit updateIndentSliderGeometry();
}

MetaEditor::~MetaEditor(void)
{

}

void MetaEditor::setupSignals(void)
{
  connect(recordUrl, &QLabel::linkActivated,
          this,      &MetaEditor::onClickToUrl);

  if(textArea!=nullptr)
  {
    connect(textArea, &QTextEdit::cursorPositionChanged,
            this,    &MetaEditor::updateCursorLabel);

    connect(textArea, &QTextEdit::cursorPositionChanged,
            this,    &MetaEditor::mirrorNoteCursorToSource);

    connect(textArea->document(), &QTextDocument::contentsChanged,
            this,                  &MetaEditor::onNoteTextChanged);

    updateCursorLabel();
  }

  // Живой исходник: дебаунс правок в обе стороны, таймеры
  // перезапускаются каждой клавишей
  noteToSourceTimer=new QTimer(this);
  noteToSourceTimer->setSingleShot(true);
  noteToSourceTimer->setInterval(400);
  connect(noteToSourceTimer, &QTimer::timeout,
          this,              &MetaEditor::syncNoteToSource);

  sourceToNoteTimer=new QTimer(this);
  sourceToNoteTimer->setSingleShot(true);
  sourceToNoteTimer->setInterval(400);
  connect(sourceToNoteTimer, &QTimer::timeout,
          this,              &MetaEditor::syncSourceToNote);

  if(htmlSourcePane!=nullptr)
  {
    connect(htmlSourcePane->document(), &QTextDocument::contentsChanged,
            this,                        &MetaEditor::onSourceTextChanged);

    connect(htmlSourcePane, &QPlainTextEdit::cursorPositionChanged,
            this,            &MetaEditor::mirrorSourceCursorToNote);

    // Выпадашка кнопки HTML: места исходника вместо модального окна
    setupHtmlSourceMenu();
  }
}

void MetaEditor::setupLabels(void)
{
  // Путь в дереве до данной записи в виде названий веток (только для мобильного интерфейса)
  treePath=new QLabel(this);
  treePath->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                    Qt::TextSelectableByKeyboard);
  if(AppContext::instance().appConfig()->uiSection()->getInterfaceMode()=="desktop")
    treePath->setVisible(false);
  else
    treePath->setVisible(true);
  treePath->setWordWrap(true);

  // Название записи
  recordName=new QLabel(this);
  recordName->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                      Qt::TextSelectableByKeyboard);
  recordName->setVisible(false);
  recordName->setWordWrap(true);

  // Автор
  recordAuthor=new QLabel(this);
  recordAuthor->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                        Qt::TextSelectableByKeyboard);
  recordAuthor->setVisible(false);
  recordAuthor->setWordWrap(true);

  // Url
  labelUrl=new QLabel(this);
  labelUrl->setText(tr("<B>Url:</B> "));
  labelUrl->setVisible(false);

  recordUrl=new QLabel(this);
  // recordUrl->setOpenExternalLinks(true);
  recordUrl->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                     Qt::TextSelectableByKeyboard |
                                     Qt::LinksAccessibleByMouse |
                                     Qt::LinksAccessibleByKeyboard);
  recordUrl->setVisible(false);
  recordUrl->setWordWrap(true);

  // Текстовые метки
  labelTags=new QLabel(this);
  labelTags->setText(tr("<B>Tags:</B> "));
  labelTags->setVisible(false);
}

void MetaEditor::setupUI(void)
{
 // Область текстовых меток, которые выглядят на экране как [метка1] [метка2] [метка3] ...
 recordTagsLayout=new QHBoxLayout();
 recordTagsLayout->setAlignment(Qt::AlignLeft);
 // Слева 2 пикселя чтобы первый тег не лип к началу строки,
 // остальные стороны в ноль чтобы не ломать высоту зоны
 recordTagsLayout->setContentsMargins(2, 0, 0, 0);

 // Область текстовых меток QHBoxLayout невозможно добавить в QScrollArea, поэтому оборачивается в виджет
 recordTagsContainer = new QWidget();
 recordTagsContainer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
 recordTagsContainer->setLayout(recordTagsLayout);

 // Создается QScrollArea и в нее добавляется виджет с QHBoxLayout
 recordTagsScrollArea=new QScrollArea();
 recordTagsScrollArea->setObjectName("recordTagsScrollArea"); // Имя нужно CSS-теме, чтобы снять с этой зоны общий хром QScrollArea (рамку и отступы), который урезает высоту строки меток
 recordTagsScrollArea->setContentsMargins( 0, 0, 0, 0 ); // Убирается отступ от границ содержимого
 recordTagsScrollArea->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
 recordTagsScrollArea->setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff ); // Убирается горизонтальная полоса прокрутки
 recordTagsScrollArea->setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOff ); // Убирается вертикальная полоса прокрутки
 recordTagsScrollArea->setFrameShape(QFrame::NoFrame); // Убирается тонкая линия вокруг QScrollArea
 recordTagsScrollArea->setWidget(recordTagsContainer);

 m_attachTableScreen=new AttachTableScreen(this);
}

// Сборка интерфейса расширенного редактора
void MetaEditor::metaAssembly(void)
{
  // Сборка виджета редактирования текста, который будет вставляться в слой
  m_extendEditorScreen=new QWidget(this);

  // Включается отображение фона чтобы фон закрашивался через CSS
  // По-умолчанию, у классов, унаследованных от QWidget, фон не отображается
  m_extendEditorScreen->setAttribute(Qt::WA_StyledBackground, true);

  m_extendEditorScreen->setObjectName("extendEditorScreen");

  QGridLayout *gridLayout=new QGridLayout();

  gridLayout->addWidget(editorToolBarAssistant,                   0,0, 1,2);
  gridLayout->addWidget(indentSliderAssistant->getIndentSlider(), 1,0, 1,2);
  gridLayout->addWidget(treePath,                                 2,0, 1,2);
  gridLayout->addWidget(recordName,                               3,0, 1,2);
  gridLayout->addWidget(recordAuthor,                             4,0, 1,2);

  // Полоска поиска в заметке живет над текстом. Скрыта пока не понадобится:
  // скрытый виджет места в сетке не занимает
  if(findBarWidget()!=nullptr)
    gridLayout->addWidget(findBarWidget(),                       5,0, 1,2);

  // Живой исходник под заметкой: верх сплиттера - текст,
  // низ - HtmlSourceEdit в паре. Панель скрыта пока не позовут
  // из меню Вид, скрытый виджет места не занимает
  sourceSplitter=new QSplitter(Qt::Vertical, m_extendEditorScreen);
  sourceSplitter->addWidget(textArea);
  htmlSourcePane=new HtmlSourceEdit(sourceSplitter);
  htmlSourcePane->setVisible(false);
  sourceSplitter->setStretchFactor(0, 2);
  sourceSplitter->setStretchFactor(1, 1);
  sourceSplitter->setCollapsible(0, false);
  sourceSplitter->setCollapsible(1, true);
  gridLayout->addWidget(sourceSplitter,                         6,0, 1,2);

  gridLayout->addWidget(labelUrl,             7,0);
  gridLayout->addWidget(recordUrl,            7,1);
  labelUrl->setProperty("rowNumber", 7); // Запоминается, в какой строке находится Url

  gridLayout->addWidget(labelTags,            8,0);
  gridLayout->addWidget(recordTagsScrollArea, 8,1);
  labelTags->setProperty("rowNumber", 8); // Запоминается, в какой строке находятся текстовые метки

  gridLayout->setColumnStretch(1,1);

  // Лишняя высота окна целиком уходит строке сплиттера с панелями:
  // иначе она размазывается по строкам и рвутся полосы пустоты
  gridLayout->setRowStretch(6, 1);

  // Вертикальные зазоры 2px: 1px теряется на темном фоне,
  // штатные 6px давали полосы пустоты
  gridLayout->setVerticalSpacing(2);

  gridLayout->setContentsMargins(0,0,0,0);

  m_extendEditorScreen->setLayout(gridLayout);

  // Сборка виджетов в переключаемые слои
  m_metaEditorJoinLayer=new QVBoxLayout(this);
  m_metaEditorJoinLayer->addWidget(m_extendEditorScreen);
  m_metaEditorJoinLayer->addWidget(m_attachTableScreen);

  this->setLayout(m_metaEditorJoinLayer);

  // Границы убираются, так как данный объект будет использоваться как виджет
  QLayout *lt;
  lt=layout();
  // Верх в ноль: иначе между таблицей и тулбаром видна темная полоса,
  // остается только серая 1px ручка сплиттера
  lt->setContentsMargins(0,0,0,0);

  // По-умолчанию отображается слой редактирования
  switchToEditorLayout();
}

void MetaEditor::switchToEditorLayout(void)
{
  m_attachTableScreen->hide(); // Чтобы не было мерцания, вначале нужно делать сокрытие текущего виджета
  m_extendEditorScreen->show();
}

void MetaEditor::switchToAttachLayout(void)
{
  m_extendEditorScreen->hide();
  m_attachTableScreen->show();
}

// Статическая функция, обрабатывает клик в редакторе по кнопке переключения на список прикрепляемых файлов
void MetaEditor::toAttachCallback(void)
{
  // Так как функция статическая, у нее нет this-указателя на объект данного класса, его нужно получить поиском
  MetaEditor *edView=find_object<MetaEditor>("editorScreen");
  edView->switchToAttachLayout();
}

// Слот для установки значений инфополей на экране
void MetaEditor::setField(QString n, QString v)
{
  if     (n=="name")  setName(v);
  else if(n=="author")setAuthor(v);
  else if(n=="url")   setUrl(v);
  else if(n=="tags")  setTags(v);
  else
    criticalError("metaeditor.set_field Undestand field "+n+" with value "+v);
}

void MetaEditor::clearAll(void)
{
 qDebug() << "MetaEditor::clearAll()" ;

 // Очистка для слоя редактора
 setName("");
 setAuthor("");
 setUrl("");
 setTags("");

 setTextarea("");
 setWorkDirectory("");
 setFileName("");

 clearAllMiscField();

 // Все элементы управления рекдактором становятся недоступными
 setEnabled(false);

 // Иконка аттачей должна показывать что аттачей нет
 editorToolBarAssistant->switchAttachIconExists(false);

 // Очистка для слоя приаттаченных файлов
 m_attachTableScreen->clear();
}

void MetaEditor::setTreePath(QString path)
{
  treePath->setVisible(true);
  treePath->setText(tr("<b>Path: </b>")+path);
}

void MetaEditor::setName(QString name)
{
  // Наименование записи есть всегда, видимость из настроек
  recordName->setText("<b>"+name.toHtmlEscaped()+"</b>");
  updateRecordHeaderVisibility();
}

void MetaEditor::setAuthor(QString author)
{
  if(author.length()==0)
  {
    recordAuthor->setVisible(false);
    recordAuthor->setText("");
  }
  else
  {
    recordAuthor->setText("<i>"+author.toHtmlEscaped()+"</i>");
    updateRecordHeaderVisibility();
  }
}

// Видимость шапки из настроек. Пустой автор скрыт всегда
void MetaEditor::updateRecordHeaderVisibility(void)
{
  const bool show=AppContext::instance().appConfig()->uiSection()->get_recordHeaderVisible();

  recordName->setVisible(show);
  recordAuthor->setVisible(show && !recordAuthor->text().isEmpty());
}

void MetaEditor::setUrl(QString url)
{
  if(url.length()==0)
  {
    labelUrl->setVisible(false);
    recordUrl->setVisible(false);

    recordUrl->setText("");

    this->setMininizeGridRow(labelUrl);
  }
  else
  {
    labelUrl->setVisible(true);
    recordUrl->setVisible(true);

    if(url.size()>64)
      recordUrl->setText("<a href=\""+url+"\">"+url.left(64)+"...</a>");
    else
      recordUrl->setText("<a href=\""+url+"\">"+url+"</a>");

    this->setNormalGridRow(labelUrl);
  }
}

void MetaEditor::setTags(QString tags)
{
 // Строка с метками запоминается в явном виде
 recordTagsText=tags;

 // Строка с метками разделяется на отдельные меки
 recordTagsTextList = recordTagsText.split(QRegularExpression("[,;]+"), Qt::SkipEmptyParts);

 // В каждой метке убираются лишние пробелы по краям
 for(int i = 0; i < recordTagsTextList.size(); ++i)
  recordTagsTextList[i]=recordTagsTextList.at(i).trimmed();

 // Очищается слой с метками
 QLayoutItem *childItem;
 while((childItem = recordTagsLayout->takeAt(0)) != 0)
  {
   recordTagsLayout->removeItem(childItem);

   if(childItem->widget()!=NULL && childItem->widget()!=0)
    delete (childItem->widget());

   delete childItem;
  }

 // Очищается список меток
 recordTagsLabels.clear();

 // Создаются метки для экрана и запоминаются в список
 for(int i = 0; i < recordTagsTextList.size(); ++i)
  {
   // Объект метки на экране
   QLabel *tempLabel=new QLabel(this);
   tempLabel->setOpenExternalLinks(false);
   tempLabel->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                      Qt::TextSelectableByKeyboard |
                                      Qt::LinksAccessibleByMouse |
                                      Qt::LinksAccessibleByKeyboard);
   tempLabel->setVisible(true);
   tempLabel->setWordWrap(false);

   // Настройка, чтоб не появлялась некрасивая пунктирная рамка
   // tempLabel->setFrameStyle(QFrame::NoFrame);
   tempLabel->setFocusPolicy(Qt::NoFocus);

   // Метке задается текст
   // В Url указывается порядковый номер метки
   QString labelText="<a href=\""+QString::number(i)+"\">"+recordTagsTextList.at(i)+"</a>";
   tempLabel->setText( labelText );

   // Клик по метке будет вызывать сигнал, слот будет принимать Url метки,
   // то есть в данном случае строку с номером метки
   connect(tempLabel, &QLabel::linkActivated,
           this,      &MetaEditor::onClickToTag);

   // Метка запоминается в список меток
   recordTagsLabels << tempLabel;

   // Метка добавляется в область размещения
   recordTagsLayout->addWidget(tempLabel);
  }

 // В правый конец горизонтального слоя виджетов с метками добавляется распорка
 recordTagsLayout->addStretch();

 // Вычисляется значение логического выражения
 bool visible = !(tags.length()==0 || recordTagsTextList.size()==0);

 // Установка формата отображения строки сетки
 if (visible)
 {
    this->setNormalGridRow(labelTags);
 }
 else
 {
    this->setMininizeGridRow(labelTags);
 }

 // Сокрытие или открытие элементов
 labelTags->setVisible(visible);
 recordTagsScrollArea->setVisible(visible);
 for(int i = 0; i < recordTagsLabels.size(); ++i)
 {
  recordTagsLabels.at(i)->setVisible(visible);
 }

 recordTagsContainer->adjustSize();
 // Высота зоны задается жестко по содержимому: sizeHint() у QScrollArea
 // околонулевой, и сетка дает зоне нулевую высоту. height() в момент
 // вызова тоже ненадежен (виджет может быть еще не разложен).
 // Плюс пиксель воздуха сверху и снизу чтобы текст не лип к краям.
 // Хром темы (рамка+отступы) снят селектором recordTagsScrollArea в CSS
 recordTagsScrollArea->setFixedHeight(recordTagsContainer->sizeHint().height()+2);
}

// Список меток открытой записи для обновления извне
QStringList MetaEditor::getTagsList(void) const
{
 return recordTagsTextList;
}

// Метод определяет, в какой строке сетки находится переданный виджет
// и настраивается строку сетки так, чтобы она занимала минимальное пространство
void MetaEditor::setMininizeGridRow(QWidget *widget)
{
    int row = this->getGridRowNumber(widget);

    if (row != -1)
    {
        QGridLayout *layout = static_cast<QGridLayout*>( m_extendEditorScreen->layout() );

        // Настройки чтобы вид был минимальным
        layout->setRowMinimumHeight(row, 0);
        layout->setRowStretch(row, 0); // Убираем растяжение
    }
}

// Метод определяет, в какой строке сетки находится переданный виджет
// и настраивается строку сетки так, чтобы она приняла обычное форматирование
void MetaEditor::setNormalGridRow(QWidget *widget)
{
    int row = this->getGridRowNumber(widget);

    if (row != -1)
    {
        QGridLayout *layout = static_cast<QGridLayout*>( m_extendEditorScreen->layout() );

        // Настройки стандарного вида
        layout->setRowMinimumHeight(row, -1); // Авто-высота
        // layout->setRowStretch(row, 1); // Восстанавливается растяжение
    }
}

// Определяется, в какой строке сетки находится виджет,
// согласно выставленному ранее данному виджету свойству
int MetaEditor::getGridRowNumber(QWidget *widget)
{
    int row;
    QVariant rowVariant = widget->property("rowNumber");

    // Если свойство с номером строки есть
    if ( rowVariant.isValid() )
    {
        row = rowVariant.toInt();
    }
    else
    {
        row = -1;
    }

    return row;
}

// Слот принимает Url метки. Url состоит из порядкового номера метки,
// по нему восстанавливается текст метки
void MetaEditor::onClickToTag(const QString &tagNum)
{
 qDebug() << "Click to tag " << tagNum;

 // Текст метки
 QString tag=recordTagsTextList.at( tagNum.toInt() );
 qDebug() << "Tag text " << tag;

 // -----------------------------
 // Запуск поиска по метке только в поле тегов
 // -----------------------------

 // Определяется ссылка на виджет поиска
 FindScreen *findScreen=find_object<FindScreen>("findScreenDisp");

 // Если виджет не показан, он выводится на экран
 if(findScreen->isVisible()==false)
  findScreen->widgetShow();

 findScreen->setFindTag(tag);
}

void MetaEditor::onClickToUrl(const QString &link)
{
    LinkHelper::gotoReference( link );
}

// Метод используется, когда запись заблокирована
void MetaEditor::setReadOnly(bool state)
{
  // Слой редактирования
  editorToolBarAssistant->setEnableModifyTextButton( !state );
  indentSliderAssistant->getIndentSlider()->setEnabled( !state );

  textArea->setReadOnly(state); // textArea->setEnabled(false);

  // Исходник зеркалит запрет: правки в него при readOnly откатываются
  if(htmlSourcePane!=nullptr)
    htmlSourcePane->setReadOnly(state);

  // Слой прикрепленных файлов
  m_attachTableScreen->setReadOnly(state);
}

void MetaEditor::setFocusToBaseWidget()
{
    textArea->setFocus();
}

// Действующий цвет фона поля заметки. Настройка имеет приоритет,
// пустая настройка отдает цвет темы: midnight серая бумага как
// в авторской темной теме, modern белый, классические темы без
// переопределения (пусто — решает тема/палитра)
QString MetaEditor::effectiveNotePaperColor(const QString &themeName,
                                           const QString &setting)
{
    QColor custom(setting);

    if(!setting.isEmpty() && custom.isValid())
        return custom.name();

    if(themeName=="midnight")
        return "#b0bac7";

    if(themeName=="modern" || themeName=="breeze" || themeName=="mica" ||
       themeName=="crisp" || themeName=="juicy")
        return "#ffffff";

    if(themeName=="warm")
        return "#fbfaf7";

    if(themeName=="studio")
        return "#22252c";

    if(themeName=="juicy_dark")
        return "#232731";

    return "";
}

// Действующий цвет шрифта поля заметки. Настройка имеет приоритет,
// пустая настройка отдает цвет теме: midnight и modern поверх серой
// и белой бумаги пишут черным, классические темы без переопределения
// (пусто — решает тема/палитра)
QString MetaEditor::effectiveNoteFontColor(const QString &themeName,
                                          const QString &setting)
{
    QColor custom(setting);

    if(!setting.isEmpty() && custom.isValid())
        return custom.name();

    if(themeName=="midnight" || themeName=="modern" || themeName=="breeze" ||
       themeName=="warm" || themeName=="mica" || themeName=="crisp" ||
       themeName=="juicy")
        return "#000000";

    if(themeName=="studio")
        return "#e4e7ec";

    if(themeName=="juicy_dark")
        return "#e6e9ef";

    return "";
}

// Общий stylesheet поля заметки из настроек бумаги и шрифта.
// Свой stylesheet виджета бьет тему, поэтому кладется только при явном
// цвете хотя бы в одной настройке. Пустые настройки полностью отдают
// поле теме: так правки цветов в CSS темы не маскируются застывшим
// оверрайдом
QString MetaEditor::noteTextAreaStyleSheet(void)
{
    QStringList declarations=notePaperDeclarations();

    if(declarations.isEmpty())
        return "";

    return QString("QWidget[objectName=\"textArea\"] { %1 }").arg(declarations.join(" "));
}


// Сами CSS-объявления бумаги и шрифта без селектора: общий движок
// для основного редактора (оборачивается селектором выше) и открепляемых
// окон (кладется прямо на их область текста). Пусто - поле целиком за темой
QStringList MetaEditor::notePaperDeclarations(void)
{
    QStringList declarations;

    // Цвета и мозаика заметок живут только на теме Custom:
    // базовые темы всегда выглядят как есть
    if(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme()!="custom")
        return declarations;

    QString paperSetting=AppContext::instance().appConfig()->uiSection()->get_notePaperColor();
    QColor paperColor(paperSetting);

    if(!paperSetting.isEmpty() && paperColor.isValid())
        declarations << QString("background-color: %1;").arg(paperColor.name());

    QString fontSetting=AppContext::instance().appConfig()->uiSection()->get_noteFontColor();
    QColor fontColor(fontSetting);

    if(!fontSetting.isEmpty() && fontColor.isValid())
        declarations << QString("color: %1;").arg(fontColor.name());

    // Фон заметок: или цвет, или мозаика. Свой файл имеет приоритет,
    // иначе встроенный тайл по индексу (0 - tx_fabric.jpg).
    // Битый свой файл откатывается на встроенный
    if(AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperMode()=="texture")
    {
        QString tile=AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperImage();

        if(tile.isEmpty() || !QFileInfo(tile).isReadable())
            tile=AppContext::instance().fixedParameters()->defaultNotePaperTiles.value(
                AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperBuiltin(),
                AppContext::instance().fixedParameters()->defaultNotePaperTiles.value(0));

        declarations << QString("background-image: url(\"%1\"); background-repeat: repeat-xy;").arg(tile);
    }

    return declarations;
}

// Применение цветов поля заметки (бумага и шрифт)
void MetaEditor::applyNoteColors(void)
{
    textArea->setStyleSheet(noteTextAreaStyleSheet());
}

// Позиция курсора заметки в статусбаре. Строка логическая (абзацы
// плюс явные разрывы <br> внутри них), колонка по видимым символам:
// нерисующиеся форматтеры (zero-width из вставленного веб-контента
// и т.п.) пропускаются, иначе слово после сотни невидимок показывает
// колонку 121. Виджет обычный, поэтому важные showMessage-сообщения
// его перекрывают, а после пропадают сами и подпись возвращается
void MetaEditor::updateCursorLabel(void)
{
    if(textArea==nullptr)
        return;

    QStatusBar *statusBar=AppContext::instance().globalParameters()->getStatusBar();

    if(statusBar==nullptr)
        return;

    QLabel *cursorLabel=statusBar->findChild<QLabel *>("cursorLabel");

    if(cursorLabel==nullptr)
        return;

    QTextCursor cursor=textArea->textCursor();
    QTextBlock block=cursor.block();

    // Разрывы строк внутри абзаца (<br> хранится как U+2028 и блока
    // не начинает): визуально строки разные, логически абзац один
    int extraRows=0;
    int lineStart=0;
    int invisible=0;

    if(block.isValid())
    {
        const QString text=block.text();
        const int rel=qBound(0, cursor.position()-block.position(), text.size());

        for(int i=0; i<rel; ++i)
        {
            const QChar ch=text.at(i);

            if(ch=='\n' || ch=='\r' || ch==QChar(0x2028) || ch==QChar(0x2029))
            {
                ++extraRows;
                lineStart=i+1;
                invisible=0;
            }
            else if(ch.category()==QChar::Other_Format)
                ++invisible;
        }

        cursorLabel->setText(tr("Cursor: line %1, position %2")
                             .arg(cursor.blockNumber()+1+extraRows)
                             .arg(rel-lineStart+1-invisible));
    }
    else
        cursorLabel->setText(tr("Cursor: line %1, position %2")
                             .arg(cursor.blockNumber()+1)
                             .arg(cursor.positionInBlock()+1));
}

void MetaEditor::retranslateUi(void)
{
  labelUrl->setText(tr("<B>Url:</B> "));
  labelTags->setText(tr("<B>Tags:</B> "));

  if(htmlHideAction!=nullptr)
  {
    htmlHideAction->setText(tr("Hide"));
    htmlBottomAction->setText(tr("Bottom"));
    htmlLeftAction->setText(tr("Left"));
    htmlRightAction->setText(tr("Right"));
    htmlWindowAction->setText(tr("Window"));
  }

  if(htmlSourceWindow!=nullptr)
    htmlSourceWindow->setWindowTitle(tr("HTML source"));

  updateCursorLabel();

  editorToolBarAssistant->retranslateUi();
}



// Живой исходник HTML: размещение выбирается выпадашкой кнопки
// HTML на тулбаре (внизу, слева, справа, в окне) или хоткеем.
// Состояние на сессию, в конфиг не пишется
void MetaEditor::setHtmlSourcePlacement(HtmlPlacement placement)
{
  if(htmlSourcePane==nullptr || sourceSplitter==nullptr)
    return;

  if(placement!=HtmlPlacement::Hidden && placement!=HtmlPlacement::Window)
    lastInlinePlacement=placement;

  htmlPlacement=placement;

  if(placement==HtmlPlacement::Window)
  {
    takePaneToWindow();
    syncHtmlSourceMenuChecks();
    return;
  }

  // Тихо убрать окно: hide() не шлет finished, восстановления не будет
  if(htmlSourceWindow!=nullptr)
    htmlSourceWindow->hide();

  if(placement==HtmlPlacement::Hidden)
  {
    embedHtmlSourcePane(Qt::Vertical, 1, false);
    syncHtmlSourceMenuChecks();
    return;
  }

  if(placement==HtmlPlacement::Left)
    embedHtmlSourcePane(Qt::Horizontal, 0, true);
  else if(placement==HtmlPlacement::Right)
    embedHtmlSourcePane(Qt::Horizontal, 1, true);
  else
    embedHtmlSourcePane(Qt::Vertical, 1, true);

  syncHtmlSourceMenuChecks();
}


// Встроить панель в сплиттер: ориентация, место, показ.
// Порядок - вставкой: setSizes после replaceWidget игнорируется.
// Размеры отложенно: сразу после перестановки сплиттер их сбрасывает
void MetaEditor::embedHtmlSourcePane(Qt::Orientation orientation, int paneIndex, bool show)
{
  sourceSplitter->setOrientation(orientation);

  if(paneIndex==0)
  {
    sourceSplitter->insertWidget(0, htmlSourcePane);
    sourceSplitter->insertWidget(1, textArea);
  }
  else
  {
    sourceSplitter->insertWidget(0, textArea);
    sourceSplitter->insertWidget(1, htmlSourcePane);
  }

  sourceSplitter->setStretchFactor(0, 2);
  sourceSplitter->setStretchFactor(1, 1);
  sourceSplitter->setCollapsible(0, false);
  sourceSplitter->setCollapsible(1, true);

  if(!show)
  {
    htmlSourcePane->hide();
    return;
  }

  htmlSourcePane->show();
  htmlSourcePane->setReadOnly(textArea->isReadOnly());
  refreshSourcePane();

  // Размеры сразу и отложенно: сразу после перестановки сплиттер
  // их сбрасывает, а отложенный тик может застать нулевую геометрию.
  // Исходник всегда треть: текст остается главным при любом месте
  applyHtmlSourceSizes();
  QTimer::singleShot(0, this, [this]() { applyHtmlSourceSizes(); });
}


// Треть ширины/высоты исходнику, остальное тексту — по месту панели,
// а не по индексу: слева панель первая, справа и внизу — вторая
void MetaEditor::applyHtmlSourceSizes(void)
{
  if(htmlPlacement==HtmlPlacement::Hidden ||
     htmlPlacement==HtmlPlacement::Window)
    return;

  if(htmlSourcePane==nullptr || sourceSplitter==nullptr)
    return;

  const int total=(sourceSplitter->orientation()==Qt::Vertical)
    ? sourceSplitter->height()
    : sourceSplitter->width();

  if(total<=0)
    return;

  const int paneSize=total/3;

  if(sourceSplitter->indexOf(htmlSourcePane)==0)
    sourceSplitter->setSizes(QList<int>() << paneSize << total-paneSize);
  else
    sourceSplitter->setSizes(QList<int>() << total-paneSize << paneSize);
}


// Панель целиком переезжает в отдельное окно: объект тот же,
// сигналы, синхронизация и зеркала живут дальше без изменений
void MetaEditor::takePaneToWindow(void)
{
  if(htmlSourceWindow==nullptr)
  {
    htmlSourceWindow=new QDialog(this);
    htmlSourceWindow->setWindowTitle(tr("HTML source"));
    htmlSourceWindow->resize(640, 480);

    htmlWindowContainer=new QWidget(htmlSourceWindow);

    QVBoxLayout *layout=new QVBoxLayout(htmlSourceWindow);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(htmlWindowContainer);

    QVBoxLayout *innerLayout=new QVBoxLayout(htmlWindowContainer);
    innerLayout->setContentsMargins(0, 0, 0, 0);

    connect(htmlSourceWindow, &QDialog::finished,
            this,              &MetaEditor::onHtmlSourceWindowClosed);
  }

  // Репарент сам убирает панель из сплиттера
  QVBoxLayout *innerLayout=qobject_cast<QVBoxLayout *>(htmlWindowContainer->layout());

  if(innerLayout!=nullptr)
    innerLayout->addWidget(htmlSourcePane);

  htmlSourcePane->show();
  htmlSourcePane->setReadOnly(textArea->isReadOnly());
  refreshSourcePane();

  htmlSourceWindow->show();
  htmlSourceWindow->raise();
  htmlSourceWindow->activateWindow();
}


// Окно закрыли крестом: панель на последнее встроенное место
void MetaEditor::onHtmlSourceWindowClosed(void)
{
  if(htmlPlacement!=HtmlPlacement::Window)
    return;

  setHtmlSourcePlacement(lastInlinePlacement);
}


// Показать/скрыть: показать - на последнем встроенном месте
void MetaEditor::toggleHtmlSource(void)
{
  if(htmlPlacement==HtmlPlacement::Hidden)
    setHtmlSourcePlacement(lastInlinePlacement);
  else
    setHtmlSourcePlacement(HtmlPlacement::Hidden);
}


MetaEditor::HtmlPlacement MetaEditor::htmlSourcePlacement(void) const
{
  return htmlPlacement;
}


void MetaEditor::setHtmlSourceVisible(bool visible)
{
  if(visible)
    setHtmlSourcePlacement(lastInlinePlacement);
  else
    setHtmlSourcePlacement(HtmlPlacement::Hidden);
}


bool MetaEditor::isHtmlSourceVisible(void) const
{
  return htmlPlacement!=HtmlPlacement::Hidden;
}


// Выпадашка кнопки HTML на тулбаре: мгновенный popup как у
// заголовков, клик всегда открывает выбор, хоткей - переключение.
// Пункты чекаются по текущему размещению при открытии меню
void MetaEditor::setupHtmlSourceMenu(void)
{
  if(htmlSourceMenu!=nullptr || editorToolBarAssistant==nullptr)
    return;

  htmlSourceMenu=new QMenu(this);

  htmlHideAction=new QAction(tr("Hide"), htmlSourceMenu);
  htmlBottomAction=new QAction(tr("Bottom"), htmlSourceMenu);
  htmlLeftAction=new QAction(tr("Left"), htmlSourceMenu);
  htmlRightAction=new QAction(tr("Right"), htmlSourceMenu);
  htmlWindowAction=new QAction(tr("Window"), htmlSourceMenu);

  htmlHideAction->setCheckable(true);
  htmlBottomAction->setCheckable(true);
  htmlLeftAction->setCheckable(true);
  htmlRightAction->setCheckable(true);
  htmlWindowAction->setCheckable(true);

  htmlSourceMenu->addAction(htmlHideAction);
  htmlSourceMenu->addAction(htmlBottomAction);
  htmlSourceMenu->addAction(htmlLeftAction);
  htmlSourceMenu->addAction(htmlRightAction);
  htmlSourceMenu->addAction(htmlWindowAction);

  connect(htmlHideAction, &QAction::triggered,
          this, [this]() { setHtmlSourcePlacement(HtmlPlacement::Hidden); });
  connect(htmlBottomAction, &QAction::triggered,
          this, [this]() { setHtmlSourcePlacement(HtmlPlacement::Bottom); });
  connect(htmlLeftAction, &QAction::triggered,
          this, [this]() { setHtmlSourcePlacement(HtmlPlacement::Left); });
  connect(htmlRightAction, &QAction::triggered,
          this, [this]() { setHtmlSourcePlacement(HtmlPlacement::Right); });
  connect(htmlWindowAction, &QAction::triggered,
          this, [this]() { setHtmlSourcePlacement(HtmlPlacement::Window); });
  connect(htmlSourceMenu, &QMenu::aboutToShow,
          this, &MetaEditor::syncHtmlSourceMenuChecks);

  // Кнопка ищется по экшену showHtml на линейках тулбара
  foreach(QToolBar *bar, editorToolBarAssistant->findChildren<QToolBar *>())
  {
    QToolButton *button=qobject_cast<QToolButton *>(
      bar->widgetForAction(editorToolBarAssistant->showHtml));

    if(button!=nullptr)
    {
      button->setMenu(htmlSourceMenu);
      button->setPopupMode(QToolButton::InstantPopup);
      break;
    }
  }

  syncHtmlSourceMenuChecks();
}


void MetaEditor::syncHtmlSourceMenuChecks(void)
{
  if(htmlHideAction==nullptr)
    return;

  htmlHideAction->setChecked(htmlPlacement==HtmlPlacement::Hidden);
  htmlBottomAction->setChecked(htmlPlacement==HtmlPlacement::Bottom);
  htmlLeftAction->setChecked(htmlPlacement==HtmlPlacement::Left);
  htmlRightAction->setChecked(htmlPlacement==HtmlPlacement::Right);
  htmlWindowAction->setChecked(htmlPlacement==HtmlPlacement::Window);
}


void MetaEditor::onNoteTextChanged(void)
{
  if(sourceSyncing || htmlSourcePane==nullptr || !htmlSourcePane->isVisible())
    return;

  noteToSourceTimer->start(400);
}


void MetaEditor::onSourceTextChanged(void)
{
  if(sourceSyncing)
    return;

  sourceToNoteTimer->start(400);
}


// Поиск сниппета только в полезном тексте: совпадения внутри
// тегов <...> пропускаются (иначе "H6" находит <h6>, "margin" -
// margin-top из атрибутов). Регистр важен: текст в исходнике хранится
// как есть, а теги toHtml всегда строчные. Многострочные теги редки:
// скобка ищется только в пределах своей строки. regionStart отсекает
// шапку (doctype, head, style): ее текст (margin из правил CSS) не
// якорь - иначе слово margin из p.mtempty путает зеркало
static QTextCursor findOutsideTags(QTextDocument *doc, const QString &snippet,
                                   int from=0, int regionStart=0)
{
  if(snippet.isEmpty())
    return QTextCursor();

  while(true)
  {
    QTextCursor found=doc->find(snippet, from, QTextDocument::FindCaseSensitively);

    if(found.isNull())
      return QTextCursor();

    // Шапка (до тела): правило CSS - не якорь, дальше
    if(found.selectionStart()<regionStart)
    {
      from=found.selectionEnd();
      continue;
    }

    // Ближайшая скобка слева на той же строке: '<' - внутри тега, мимо
    QTextBlock block=doc->findBlock(found.selectionStart());
    const QString line=block.text();
    const int off=found.selectionStart()-block.position();
    const int lt=line.lastIndexOf(QLatin1Char('<'), off-1);

    if(lt>=0 && lt>line.lastIndexOf(QLatin1Char('>'), off-1))
    {
      from=found.selectionEnd();
      continue;
    }

    return found;
  }
}


// Начало тела HTML-документа (позиция за <body ...>): до него шапка -
// ее текст не якоря для зеркала. 0 для чистого текста (заметка без тегов)
static int bodyContentStart(QTextDocument *doc)
{
  QTextCursor body=doc->find(QStringLiteral("<body"));

  if(body.isNull())
    return 0;

  QTextCursor gt=doc->find(QStringLiteral(">"), body.selectionEnd());

  return gt.isNull() ? body.selectionEnd() : gt.selectionEnd();
}


// Число вхождений сниппета (больше одного - якорь неоднозначен,
// диапазон по нему не строится, только курсорный фолбэк).
// Считается тем же текстовым поиском, что и якоря: совпадения
// внутри тегов не в счет, иначе "H6" находило бы <h6>, H6, </h6>
static int snippetOccurrences(QTextDocument *doc, const QString &snippet, int regionStart=0)
{
  if(snippet.isEmpty())
    return 0;

  int count=0;
  int from=0;

  while(count<2)
  {
    QTextCursor found=findOutsideTags(doc, snippet, from, regionStart);

    if(found.isNull())
      break;

    ++count;
    from=found.selectionEnd();
  }

  return count;
}


void MetaEditor::refreshSourcePane(void)
{
  if(htmlSourcePane==nullptr)
    return;

  const QString stable=normalizeEmptyParagraphs(getTextareaStable());

  if(stable==htmlSourcePane->toPlainText())
    return;

  sourceSyncing=true;

  const int pos=htmlSourcePane->textCursor().position();
  htmlSourcePane->setPlainText(stable);

  // Пустые абзацы сворачиваются: вид чище, файл и документ целы
  htmlSourcePane->updateEmptyFolds();

  QTextCursor cursor(htmlSourcePane->document());
  cursor.setPosition(qBound(0, pos, qMax(0, htmlSourcePane->document()->characterCount()-1)));
  htmlSourcePane->setTextCursor(cursor);

  sourceSyncing=false;
}


void MetaEditor::syncNoteToSource(void)
{
  if(sourceSyncing || htmlSourcePane==nullptr || !htmlSourcePane->isVisible())
    return;

  // Зеркалить запрет правок: мало ли переключали мимо setReadOnly
  htmlSourcePane->setReadOnly(textArea->isReadOnly());

  refreshSourcePane();
}


void MetaEditor::syncSourceToNote(void)
{
  if(sourceSyncing || htmlSourcePane==nullptr || textArea==nullptr)
    return;

  // Режим только чтения: правки исходника откатываются к заметке
  if(textArea->isReadOnly())
  {
    refreshSourcePane();
    return;
  }

  const QString html=htmlSourcePane->toPlainText();

  if(html==getTextareaStable())
    return;

  const int savedNotePos=textArea->textCursor().position();

  sourceSyncing=true;

  // Как загрузка заметки: setHtml плюс оживление секретов и баблов.
  // Откат - обычное undo заметки, коммитов панель не создает
  setTextarea(html);

  if(audioFormatter!=nullptr)
    audioFormatter->materializeBubbles();

  // setHtml сбрасывает курсор заметки: вернуть best-effort, пока
  // молчат зеркала (sourceSyncing еще держится)
  {
    QTextCursor noteCursor(textArea->document());
    noteCursor.setPosition(qBound(0, savedNotePos,
                                 qMax(0, textArea->document()->characterCount()-1)));
    textArea->setTextCursor(noteCursor);
  }

  setTextareaModified(true);

  sourceSyncing=false;
}


// Зеркало курсора и выделения: позиция/диапазон заметки <-> исходника.
// Прямое блок<->строка не работает: toHtml добавляет шапку
// (DOCTYPE, CSS), поэтому связь идет через текст: сниппет начала
// и конца выделения ищутся в чужом документе, между ними - диапазон.
// Совпадения не единственны - берется первое, пустые куски -
// пропорциональным фолбэком. Фокус не трогается: двигается только
// позиция чужой панели
void MetaEditor::mirrorNoteCursorToSource(void)
{
  if(cursorSyncing || sourceSyncing || htmlSourcePane==nullptr || textArea==nullptr)
    return;

  if(!htmlSourcePane->isVisible())
    return;

  QTextCursor noteCursor=textArea->textCursor();

  // Без выделения - только позиция курсора
  if(!noteCursor.hasSelection())
  {
    mirrorNotePosToSource(noteCursor.position());
    return;
  }

  const int selStart=noteCursor.selectionStart();
  const int selEnd=noteCursor.selectionEnd();
  QTextDocument *sourceDoc=htmlSourcePane->document();
  // Шапка исходника (doctype, head, style) не якоря: margin из
  // правила p.mtempty не должен делать слово margin неоднозначным
  const int bodyStart=bodyContentStart(sourceDoc);

  // Первый кусок: от начала выделения, в пределах своего блока.
  // Краевые пробелы небрежного выделения отбрасываются: в исходнике
  // отступы хранятся как &nbsp; и точного совпадения не будет
  const QTextBlock startBlock=textArea->document()->findBlock(selStart);
  const QString first=startBlock.text().mid(selStart-startBlock.position(), 40).trimmed();

  // Последний кусок: до конца выделения, в пределах своего блока
  const QTextBlock endBlock=textArea->document()->findBlock(selEnd);
  const int endOff=selEnd-endBlock.position();
  const QString last=endBlock.text().mid(qMax(0, endOff-40), qMin(40, endOff)).trimmed();

  QTextCursor foundFirst=first.isEmpty() ? QTextCursor()
                                        : findOutsideTags(sourceDoc, first, 0, bodyStart);

  // Короткий кусок встречается не раз - якорь неоднозначен,
  // диапазоном не зеркалим (ниже будет курсорный фолбэк)
  if(!foundFirst.isNull() && snippetOccurrences(sourceDoc, first, bodyStart)>1)
    foundFirst=QTextCursor();

  QTextCursor foundLast;
  if(!last.isEmpty())
  {
    // Поиск от старта первого минус длина: для короткого выделения
    // оба якоря указывают на то же вхождение, и его начало лежит
    // раньше старта первого — поиск строго от старта его пропускает.
    // Именно поэтому зеркало работало с начала строки и гасло
    // из середины и с конца
    const int from=foundFirst.isNull() ? 0 : qMax(0, foundFirst.selectionStart()-last.length());
    foundLast=findOutsideTags(sourceDoc, last, from, bodyStart);

    if(!foundLast.isNull() && snippetOccurrences(sourceDoc, last, bodyStart)>1)
      foundLast=QTextCursor();

    // Откат с запасом мог зацепить более ранний дубль: конец
    // раньше начала — диапазон вырождается, лучше курсорный фолбэк.
    // Норма (один кусок внутри другого) — last.end >= first.start
    if(!foundFirst.isNull() && !foundLast.isNull() &&
       foundLast.selectionEnd()<=foundFirst.selectionStart())
      foundLast=QTextCursor();
  }

  cursorSyncing=true;

  if(!foundFirst.isNull() && !foundLast.isNull())
  {
    QTextCursor cursor(sourceDoc);
    cursor.setPosition(foundFirst.selectionStart());
    cursor.setPosition(foundLast.selectionEnd(), QTextCursor::KeepAnchor);
    htmlSourcePane->setTextCursor(cursor);
  }
  else
  {
    // Якоря не нашлись - хоть курсор в примерное место
    mirrorNotePosToSource(noteCursor.position());
  }

  htmlSourcePane->ensureCursorVisible();
  cursorSyncing=false;
}


// Позиция заметки -> позиция исходника (сниппет блока, фолбэк пропорцией)
void MetaEditor::mirrorNotePosToSource(int notePos)
{
  const QString snippet=textArea->document()->findBlock(notePos).text().simplified().left(40);
  int sourcePos=-1;

  if(!snippet.isEmpty())
  {
    QTextCursor found=findOutsideTags(htmlSourcePane->document(), snippet, 0,
                                     bodyContentStart(htmlSourcePane->document()));

    if(!found.isNull())
      sourcePos=found.selectionStart();
  }

  if(sourcePos<0)
  {
    // Фолбэк для пустых блоков: пропорционально
    const int noteBlocks=qMax(1, textArea->document()->blockCount());
    const int sourceLines=qMax(1, htmlSourcePane->document()->blockCount());
    const int line=textArea->document()->findBlock(notePos).blockNumber()*(sourceLines-1)/noteBlocks;
    sourcePos=htmlSourcePane->document()->findBlockByNumber(qBound(0, line, sourceLines-1)).position();
  }

  if(sourcePos==htmlSourcePane->textCursor().position())
    return;

  cursorSyncing=true;
  QTextCursor cursor(htmlSourcePane->document());
  cursor.setPosition(sourcePos);
  htmlSourcePane->setTextCursor(cursor);
  htmlSourcePane->ensureCursorVisible();
  cursorSyncing=false;
}


void MetaEditor::mirrorSourceCursorToNote(void)
{
  if(cursorSyncing || sourceSyncing || htmlSourcePane==nullptr || textArea==nullptr)
    return;

  if(!htmlSourcePane->isVisible())
    return;

  QTextCursor sourceCursor=htmlSourcePane->textCursor();

  // Без выделения - только позиция курсора
  if(!sourceCursor.hasSelection())
  {
    mirrorSourcePosToNote(sourceCursor.position());
    return;
  }

  static QRegularExpression tagRx(QStringLiteral("<[^>]*>"));

  const int selStart=sourceCursor.selectionStart();
  const int selEnd=sourceCursor.selectionEnd();
  QTextDocument *noteDoc=textArea->document();

  // Первый кусок: от начала выделения; хвост оборванного тега
  // (ef="x"> в середине <a href...) отбрасывается до первого '>'
  QString first=htmlSourcePane->document()->findBlock(selStart).text()
      .mid(selStart-htmlSourcePane->document()->findBlock(selStart).position());
  const int firstTagEnd=first.indexOf(QLatin1Char('>'));

  if(firstTagEnd>=0 && !first.left(firstTagEnd).contains(QLatin1Char('<')))
    first=first.mid(firstTagEnd+1);

  first.remove(tagRx);
  first=first.trimmed().left(40);

  // Последний кусок: до конца выделения; начало оборванного тега
  // отбрасывается от последнего '<'
  QTextBlock endBlock=htmlSourcePane->document()->findBlock(selEnd);
  QString last=endBlock.text().left(selEnd-endBlock.position());
  const int lastTagStart=last.lastIndexOf(QLatin1Char('<'));

  if(lastTagStart>=0 && !last.mid(lastTagStart).contains(QLatin1Char('>')))
    last=last.left(lastTagStart);

  last.remove(tagRx);
  last=last.trimmed();

  // Выбор целиком внутри тега (слово из атрибутов вроде margin):
  // текста слева нет - взять тот, что тег оборачивает (как first
  // берет текст после '>'). Иначе якорь пуст и зеркало вырождается
  // в курсор, а мета-слово "ничего не находит"
  if(last.isEmpty())
  {
    const QString tail=endBlock.text().mid(selEnd-endBlock.position());
    const int tailEnd=tail.indexOf(QLatin1Char('>'));

    if(tailEnd>=0 && !tail.left(tailEnd).contains(QLatin1Char('<')))
    {
      last=tail.mid(tailEnd+1);
      last.remove(tagRx);
      last=last.trimmed();
    }
  }

  if(last.length()>40)
    last=last.right(40);

  QTextCursor foundFirst=first.isEmpty() ? QTextCursor()
                                        : findOutsideTags(noteDoc, first);

  // Короткий кусок встречается не раз - якорь неоднозначен
  if(!foundFirst.isNull() && snippetOccurrences(noteDoc, first)>1)
    foundFirst=QTextCursor();

  QTextCursor foundLast;
  if(!last.isEmpty())
  {
    // Тот же запас назад что в прямом направлении: начало вхождения
    // последнего куска может лежать раньше старта первого
    const int from=foundFirst.isNull() ? 0 : qMax(0, foundFirst.selectionStart()-last.length());
    foundLast=findOutsideTags(noteDoc, last, from);

    if(!foundLast.isNull() && snippetOccurrences(noteDoc, last)>1)
      foundLast=QTextCursor();

    if(!foundFirst.isNull() && !foundLast.isNull() &&
       foundLast.selectionEnd()<=foundFirst.selectionStart())
      foundLast=QTextCursor();
  }

  cursorSyncing=true;

  if(!foundFirst.isNull() && !foundLast.isNull())
  {
    QTextCursor cursor(noteDoc);
    cursor.setPosition(foundFirst.selectionStart());
    cursor.setPosition(foundLast.selectionEnd(), QTextCursor::KeepAnchor);
    textArea->setTextCursor(cursor);
  }
  else
  {
    // Якоря не нашлись - хоть курсор в примерное место
    mirrorSourcePosToNote(sourceCursor.position());
  }

  textArea->ensureCursorVisible();
  cursorSyncing=false;
}


// Позиция исходника -> позиция заметки (текст строки без тегов, фолбэк пропорцией)
void MetaEditor::mirrorSourcePosToNote(int sourcePos)
{
  static QRegularExpression tagRx(QStringLiteral("<[^>]*>"));
  QString snippet=htmlSourcePane->document()->findBlock(sourcePos).text();
  snippet.remove(tagRx);
  snippet=snippet.simplified().left(40);

  int notePos=-1;

  if(!snippet.isEmpty())
  {
    QTextCursor found=findOutsideTags(textArea->document(), snippet);

    if(!found.isNull())
      notePos=found.selectionStart();
  }

  if(notePos<0)
  {
    // Фолбэк для строк без текста (чистая разметка): пропорционально
    const int sourceLines=qMax(1, htmlSourcePane->document()->blockCount());
    const int noteBlocks=qMax(1, textArea->document()->blockCount());
    const int block=htmlSourcePane->document()->findBlock(sourcePos).blockNumber()*(noteBlocks-1)/sourceLines;
    notePos=textArea->document()->findBlockByNumber(qBound(0, block, noteBlocks-1)).position();
  }

  if(notePos==textArea->textCursor().position())
    return;

  cursorSyncing=true;
  QTextCursor cursor(textArea->document());
  cursor.setPosition(notePos);
  textArea->setTextCursor(cursor);
  textArea->ensureCursorVisible();
  cursorSyncing=false;
}
