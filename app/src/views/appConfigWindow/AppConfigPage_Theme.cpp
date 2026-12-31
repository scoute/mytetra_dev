#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QGroupBox>
#include <QToolButton>
#include <QPushButton>
#include <QSpinBox>
#include <QColorDialog>
#include <QFontDialog>
#include <QFileDialog>
#include <QRadioButton>
#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QColor>
#include <QFont>
#include <QDebug>

#include "AppConfigPage_Theme.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FixedParameters.h"
#include "libraries/helpers/CssHelper.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/MtComboBox.h"
#include "views/record/MetaEditor.h"
#include "libraries/wyedit/EditorShowTextDispatcher.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"

AppConfigPage_Theme::AppConfigPage_Theme(QWidget *parent) : ConfigPage(parent)
{
  setupUi();
  setupSignals();
  assembly();
}

AppConfigPage_Theme::~AppConfigPage_Theme()
{

}

// Квадратик-образец на кнопке выбора цвета
void AppConfigPage_Theme::setColorForButton(QToolButton *button,
                                            QColor *color,
                                            const QColor &value)
{
  QPixmap pix(16, 16);

  if(value.isValid())
    pix.fill(value);
  else
    pix.fill(Qt::transparent);

  button->setIcon(pix);

  *color=value;
}

void AppConfigPage_Theme::setupUi(void)
{
  qDebug() << "Create theme config page";

  setupIconSizeComboBox();

  baseBox=new QGroupBox(this);
  customHint=new QLabel(this);
  customHint->setWordWrap(true);

  // Переход на Custom в один клик: видна только вне Custom.
  // Переключатель тем живёт в меню Вид-Темы
  switchToCustomButton=new QPushButton(this);

  // --- Заметка (переехало из Misc) ---
  noteBox=new QGroupBox(this);

  notePaperColorRadio=new QRadioButton(this);
  notePaperColorButton=new QToolButton(this);
  notePaperColor=new QColor();
  notePaperColorIsTheme=AppContext::instance().appConfig()->uiSection()->get_notePaperColor().isEmpty();
  setColorForButton(notePaperColorButton, notePaperColor,
    QColor(MetaEditor::effectiveNotePaperColor(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(),
                                               AppContext::instance().appConfig()->uiSection()->get_notePaperColor())));
  notePaperColorReset=new QPushButton(this);

  noteFontColorLabel=new QLabel(this);
  noteFontColorButton=new QToolButton(this);
  noteFontColor=new QColor();
  noteFontColorIsTheme=AppContext::instance().appConfig()->uiSection()->get_noteFontColor().isEmpty();
  setColorForButton(noteFontColorButton, noteFontColor,
    QColor(MetaEditor::effectiveNoteFontColor(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(),
                                              AppContext::instance().appConfig()->uiSection()->get_noteFontColor())));
  noteFontColorReset=new QPushButton(this);

  secretColorLabel=new QLabel(this);
  secretColorButton=new QToolButton(this);
  secretColor=new QColor();
  setColorForButton(secretColorButton, secretColor,
                    QColor(AppContext::instance().appConfig()->uiSection()->get_secretColor()));
  secretColorReset=new QPushButton(this);

  notePaperTextureRadio=new QRadioButton(this);
  notePaperTextureRadio->setChecked(AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperMode()!="color");
  notePaperColorRadio->setChecked(AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperMode()=="color");
  notePaperTileCombo=new MtComboBox(this);

  foreach(const QString &tilePath, AppContext::instance().fixedParameters()->defaultNotePaperTiles)
    notePaperTileCombo->addItem(QFileInfo(tilePath).fileName());

  notePaperImageLabel=new QLabel(this);
  notePaperImageLoad=new QPushButton(this);
  notePaperImageClear=new QPushButton(this);
  notePaperImagePath=AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperImage();

  {
    int tileIndex=AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperBuiltin();

    if(tileIndex<0 || tileIndex>=notePaperTileCombo->count())
      tileIndex=0;

    // Без блокировки сигналов: смена индекса при своём файле
    // снесла бы его через onTileComboChanged
    const bool blocked=notePaperTileCombo->blockSignals(true);
    notePaperTileCombo->setCurrentIndex(tileIndex);
    notePaperTileCombo->blockSignals(blocked);
  }

  syncTileCombo();
  refreshNotePaperImageLabel();

  // --- Дерево веток ---
  treeBox=new QGroupBox(this);

  treeBackgroundLabel=new QLabel(this);
  treeBackgroundButton=new QToolButton(this);
  treeBackground=new QColor();
  treeBackgroundIsTheme=AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeBackground().isEmpty();
  setColorForButton(treeBackgroundButton, treeBackground,
                    QColor(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeBackground()));
  treeBackgroundReset=new QPushButton(this);

  treeTextLabel=new QLabel(this);
  treeTextButton=new QToolButton(this);
  treeText=new QColor();
  treeTextIsTheme=AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeText().isEmpty();
  setColorForButton(treeTextButton, treeText,
                    QColor(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeText()));
  treeTextReset=new QPushButton(this);

  treeFontSizeLabel=new QLabel(this);
  treeFontSize=new QSpinBox(this);
  treeFontSize->setRange(-1, 48);
  treeFontSize->setSpecialValueText(tr("Theme"));
  treeFontSize->setValue(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeFontSize());

  treeIndentationLabel=new QLabel(this);
  treeIndentation=new QSpinBox(this);
  treeIndentation->setRange(-1, 80);
  treeIndentation->setSpecialValueText(tr("Theme"));
  treeIndentation->setValue(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeIndentation());

  // --- Список заметок ---
  tableBox=new QGroupBox(this);

  tableBackgroundLabel=new QLabel(this);
  tableBackgroundButton=new QToolButton(this);
  tableBackground=new QColor();
  tableBackgroundIsTheme=AppContext::instance().appConfig()->uiSection()->get_themeCustomTableBackground().isEmpty();
  setColorForButton(tableBackgroundButton, tableBackground,
                    QColor(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableBackground()));
  tableBackgroundReset=new QPushButton(this);

  tableTextLabel=new QLabel(this);
  tableTextButton=new QToolButton(this);
  tableText=new QColor();
  tableTextIsTheme=AppContext::instance().appConfig()->uiSection()->get_themeCustomTableText().isEmpty();
  setColorForButton(tableTextButton, tableText,
                    QColor(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableText()));
  tableTextReset=new QPushButton(this);

  tableAlternateLabel=new QLabel(this);
  tableAlternateButton=new QToolButton(this);
  tableAlternate=new QColor();
  tableAlternateIsTheme=AppContext::instance().appConfig()->uiSection()->get_themeCustomTableAlternate().isEmpty();
  setColorForButton(tableAlternateButton, tableAlternate,
                    QColor(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableAlternate()));
  tableAlternateReset=new QPushButton(this);

  tableFontSizeLabel=new QLabel(this);
  tableFontSize=new QSpinBox(this);
  tableFontSize->setRange(-1, 48);
  tableFontSize->setSpecialValueText(tr("Theme"));
  tableFontSize->setValue(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableFontSize());

  tableRowHeightLabel=new QLabel(this);
  tableRowHeight=new QSpinBox(this);
  tableRowHeight->setRange(-1, 200);
  tableRowHeight->setSpecialValueText(tr("Theme"));
  tableRowHeight->setValue(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableRowHeight());

  // --- Шрифт интерфейса ---
  fontBox=new QGroupBox(this);

  interfaceFontLabel=new QLabel(this);
  interfaceFontButton=new QPushButton(this);
  interfaceFontFamily=AppContext::instance().appConfig()->uiSection()->get_themeCustomInterfaceFontFamily();
  interfaceFontSize=AppContext::instance().appConfig()->uiSection()->get_themeCustomInterfaceFontSize();
  refreshInterfaceFontButton();
  interfaceFontReset=new QPushButton(this);

  resetAllButton=new QPushButton(this);

  refreshNotePaperImageLabel();

  // Основа для Custom: одна из четырёх базовых тем.
  // Порядок фиксирован и повторяется в retranslateUi
  baseThemeLabel=new QLabel(this);
  baseThemeComboBox=new MtComboBox(this);
  baseThemeComboBox->addItem(tr("Default"));
  baseThemeComboBox->addItem(tr("Dark"));
  baseThemeComboBox->addItem(tr("Modern"));
  baseThemeComboBox->addItem(tr("Midnight"));
  baseThemeComboBox->addItem(tr("Breeze Modern"));
  baseThemeComboBox->addItem(tr("Warm Paper"));
  baseThemeComboBox->addItem(tr("Studio Dark"));
  baseThemeComboBox->addItem(tr("Soft Mica"));
  baseThemeComboBox->addItem(tr("Crisp Neutral"));
  baseThemeComboBox->addItem(tr("Juicy Duotone"));
  baseThemeComboBox->addItem(tr("Juicy Duotone Dark"));

  const QStringList baseThemes=QStringList() << "default" << "dark" << "modern" << "midnight"
    << "breeze" << "warm" << "studio" << "mica" << "crisp" << "juicy" << "juicy_dark";
  const int baseIndex=baseThemes.indexOf(AppContext::instance().appConfig()->uiSection()->get_themeCustomBaseTheme());
  baseThemeComboBox->setCurrentIndex(baseIndex>=0 ? baseIndex : 0);

  // Группы кастома по текущей теме (группы уже созданы выше)
  updateCustomEnabled();

  retranslateUi();
}

void AppConfigPage_Theme::refreshInterfaceFontButton(void)
{
  if(interfaceFontFamily.isEmpty() && interfaceFontSize<=0)
    interfaceFontButton->setText(tr("Theme"));
  else if(interfaceFontFamily.isEmpty())
    interfaceFontButton->setText(tr("Size %1").arg(interfaceFontSize));
  else if(interfaceFontSize<=0)
    interfaceFontButton->setText(interfaceFontFamily);
  else
    interfaceFontButton->setText(
      tr("%1, %2").arg(interfaceFontFamily).arg(interfaceFontSize));
}

// Выбор темы интерфейса убран со страницы: переключатель живёт
// в меню Вид-Темы. Здесь только редактор Custom

// Выбор размера иконок (переехало из Appearance)
void AppConfigPage_Theme::setupIconSizeComboBox()
{
  iconSizeLabel=new QLabel(this);
  iconSizeLabel->setText(tr("Icon size"));

  iconSizeComboBox=new MtComboBox(this);
  iconSizeComboBox->addItem( tr("System") );

  int count = 0;
  int currentIndex = -1;

  for ( auto sizeName : AppContext::instance().fixedParameters()->interfaceIconSizeAvailableMap.keys() )
  {
    QString name = AppContext::instance().fixedParameters()->interfaceIconSizeAvailableMap.at( sizeName ).first;
    iconSizeComboBox->addItem( name );

    count++;
    if ( sizeName == AppContext::instance().appConfig()->uiSection()->getInterfaceIconSize() )
      currentIndex = count;
  }

  if ( currentIndex==-1 or AppContext::instance().appConfig()->uiSection()->getInterfaceIconSize()=="" )
    currentIndex = 0;

  iconSizeComboBox->setCurrentIndex( currentIndex );
}

void AppConfigPage_Theme::setupSignals(void)
{
  connect(notePaperColorButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedNotePaperColor);
  connect(notePaperColorReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedNotePaperColorReset);
  connect(noteFontColorButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedNoteFontColor);
  connect(noteFontColorReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedNoteFontColorReset);
  connect(secretColorButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedSecretColor);
  connect(secretColorReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedSecretColorReset);
  connect(notePaperImageLoad, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedNotePaperImageLoad);
  connect(notePaperImageClear, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedNotePaperImageClear);
  connect(notePaperTileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &AppConfigPage_Theme::onTileComboChanged);
  connect(treeBackgroundButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedTreeBackground);
  connect(treeBackgroundReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedTreeBackgroundReset);
  connect(treeTextButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedTreeText);
  connect(treeTextReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedTreeTextReset);
  connect(tableBackgroundButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedTableBackground);
  connect(tableBackgroundReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedTableBackgroundReset);
  connect(tableTextButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedTableText);
  connect(tableTextReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedTableTextReset);
  connect(tableAlternateButton, &QToolButton::clicked, this, &AppConfigPage_Theme::onClickedTableAlternate);
  connect(tableAlternateReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedTableAlternateReset);
  connect(interfaceFontButton, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedInterfaceFont);
  connect(interfaceFontReset, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedInterfaceFontReset);
  connect(resetAllButton, &QPushButton::clicked, this, &AppConfigPage_Theme::onClickedResetAll);
  connect(switchToCustomButton, &QPushButton::clicked, this, &AppConfigPage_Theme::onSwitchToCustom);
}

// Строка выбора цвета: подпись, образец, сброс
static QHBoxLayout *colorRowLayout(QWidget *label, QWidget *button, QWidget *reset)
{
  QHBoxLayout *layout=new QHBoxLayout();
  layout->addWidget(label);
  layout->addWidget(button);
  layout->addWidget(reset);
  layout->addStretch();

  return layout;
}

void AppConfigPage_Theme::assembly(void)
{
  // Базовая тема и иконки
  QHBoxLayout *iconSizeLayout=new QHBoxLayout();
  iconSizeLayout->addWidget(iconSizeLabel);
  iconSizeLayout->addWidget(iconSizeComboBox);
  iconSizeLayout->addStretch();

  QVBoxLayout *baseLayout=new QVBoxLayout();
  baseLayout->addWidget(customHint);
  baseLayout->addWidget(switchToCustomButton);

  QHBoxLayout *baseThemeLayout=new QHBoxLayout();
  baseThemeLayout->addWidget(baseThemeLabel);
  baseThemeLayout->addWidget(baseThemeComboBox);
  baseThemeLayout->addStretch();
  baseLayout->addLayout(baseThemeLayout);

  baseLayout->addLayout(iconSizeLayout);

  baseBox->setLayout(baseLayout);

  // Заметка
  QVBoxLayout *noteLayout=new QVBoxLayout();
  noteLayout->addLayout(colorRowLayout(notePaperColorRadio, notePaperColorButton, notePaperColorReset));
  noteLayout->addLayout(colorRowLayout(noteFontColorLabel, noteFontColorButton, noteFontColorReset));
  noteLayout->addLayout(colorRowLayout(secretColorLabel, secretColorButton, secretColorReset));

  QHBoxLayout *paperImageLayout=new QHBoxLayout();
  paperImageLayout->addWidget(notePaperTextureRadio);
  paperImageLayout->addWidget(notePaperTileCombo);
  paperImageLayout->addWidget(notePaperImageLoad);
  paperImageLayout->addWidget(notePaperImageClear);
  paperImageLayout->addStretch();
  noteLayout->addLayout(paperImageLayout);

  QHBoxLayout *paperStatusLayout=new QHBoxLayout();
  paperStatusLayout->addWidget(notePaperImageLabel);
  paperStatusLayout->addStretch();
  noteLayout->addLayout(paperStatusLayout);

  noteBox->setLayout(noteLayout);

  // Дерево
  QVBoxLayout *treeLayout=new QVBoxLayout();
  treeLayout->addLayout(colorRowLayout(treeBackgroundLabel, treeBackgroundButton, treeBackgroundReset));
  treeLayout->addLayout(colorRowLayout(treeTextLabel, treeTextButton, treeTextReset));

  QHBoxLayout *treeFontLayout=new QHBoxLayout();
  treeFontLayout->addWidget(treeFontSizeLabel);
  treeFontLayout->addWidget(treeFontSize);
  treeFontLayout->addStretch();
  treeLayout->addLayout(treeFontLayout);

  QHBoxLayout *treeIndentLayout=new QHBoxLayout();
  treeIndentLayout->addWidget(treeIndentationLabel);
  treeIndentLayout->addWidget(treeIndentation);
  treeIndentLayout->addStretch();
  treeLayout->addLayout(treeIndentLayout);

  treeBox->setLayout(treeLayout);

  // Список
  QVBoxLayout *tableLayout=new QVBoxLayout();
  tableLayout->addLayout(colorRowLayout(tableBackgroundLabel, tableBackgroundButton, tableBackgroundReset));
  tableLayout->addLayout(colorRowLayout(tableTextLabel, tableTextButton, tableTextReset));
  tableLayout->addLayout(colorRowLayout(tableAlternateLabel, tableAlternateButton, tableAlternateReset));

  QHBoxLayout *tableFontLayout=new QHBoxLayout();
  tableFontLayout->addWidget(tableFontSizeLabel);
  tableFontLayout->addWidget(tableFontSize);
  tableFontLayout->addStretch();
  tableLayout->addLayout(tableFontLayout);

  QHBoxLayout *tableRowLayout=new QHBoxLayout();
  tableRowLayout->addWidget(tableRowHeightLabel);
  tableRowLayout->addWidget(tableRowHeight);
  tableRowLayout->addStretch();
  tableLayout->addLayout(tableRowLayout);

  tableBox->setLayout(tableLayout);

  // Шрифт интерфейса
  QHBoxLayout *fontSelectLayout=new QHBoxLayout();
  fontSelectLayout->addWidget(interfaceFontLabel);
  fontSelectLayout->addWidget(interfaceFontButton);
  fontSelectLayout->addWidget(interfaceFontReset);
  fontSelectLayout->addStretch();

  QVBoxLayout *fontLayout=new QVBoxLayout();
  fontLayout->addLayout(fontSelectLayout);

  fontBox->setLayout(fontLayout);

  // Основной слой
  QVBoxLayout *centralLayout=new QVBoxLayout();
  centralLayout->addWidget(baseBox);
  centralLayout->addWidget(noteBox);
  centralLayout->addWidget(treeBox);
  centralLayout->addWidget(tableBox);
  centralLayout->addWidget(fontBox);
  centralLayout->addWidget(resetAllButton);
  centralLayout->addStretch();

  setLayout(centralLayout);
}

void AppConfigPage_Theme::onClickedNotePaperColor()
{
  QColor selectedColor=QColorDialog::getColor(*notePaperColor, this);

  if(selectedColor.isValid())
  {
    notePaperColorIsTheme=false;
    setColorForButton(notePaperColorButton, notePaperColor, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedNotePaperColorReset()
{
  notePaperColorIsTheme=true;

  setColorForButton(notePaperColorButton, notePaperColor,
    QColor(MetaEditor::effectiveNotePaperColor(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(), "")));
}

void AppConfigPage_Theme::onClickedNoteFontColor()
{
  QColor selectedColor=QColorDialog::getColor(*noteFontColor, this);

  if(selectedColor.isValid())
  {
    noteFontColorIsTheme=false;
    setColorForButton(noteFontColorButton, noteFontColor, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedNoteFontColorReset()
{
  noteFontColorIsTheme=true;

  setColorForButton(noteFontColorButton, noteFontColor,
    QColor(MetaEditor::effectiveNoteFontColor(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(), "")));
}

void AppConfigPage_Theme::onClickedSecretColor()
{
  QColor selectedColor=QColorDialog::getColor(*secretColor, this);

  if(selectedColor.isValid())
    setColorForButton(secretColorButton, secretColor, selectedColor);
}

void AppConfigPage_Theme::onClickedSecretColorReset()
{
  setColorForButton(secretColorButton, secretColor, QColor("#77767b"));
}

void AppConfigPage_Theme::refreshNotePaperImageLabel(void)
{
  // Свой файл выше встроенных. Пусто означает выбранный в выпадашке
  if(!notePaperImagePath.isEmpty())
    notePaperImageLabel->setText(
      tr("Texture: %1 (own file)").arg(QFileInfo(notePaperImagePath).fileName()));
  else
    notePaperImageLabel->setText(
      tr("Texture: %1 (built-in)").arg(notePaperTileCombo->currentText()));
}

// Выпадашка доступна только без своего файла: свой приоритетнее
void AppConfigPage_Theme::syncTileCombo(void)
{
  notePaperTileCombo->setEnabled(notePaperImagePath.isEmpty());
}

void AppConfigPage_Theme::onTileComboChanged(int index)
{
  Q_UNUSED(index);

  // Ручной выбор встроенной сносит свой файл
  if(!notePaperImagePath.isEmpty() && !notePaperImagePath.startsWith(":"))
    QFile::remove(notePaperImagePath);

  notePaperImagePath.clear();
  notePaperTextureRadio->setChecked(true);
  syncTileCombo();
  refreshNotePaperImageLabel();
}

void AppConfigPage_Theme::onClickedNotePaperImageLoad(void)
{
  const QString from=QFileDialog::getOpenFileName(
    this, tr("Select paper image"),
    QDir::homePath(),
    tr("Images (*.png *.jpg *.jpeg *.bmp *.gif *.svg)"));

  if(from.isEmpty())
    return;

  // Тайл копируется в рабочий каталог: исходник могут удалить,
  // а путь в конфиге должен жить всегда
  QDir workDir(AppContext::instance().globalParameters()->getWorkDirectory());

  if(!workDir.mkpath("custom-theme"))
    return;

  const QString target=workDir.absoluteFilePath(
    "custom-theme/paper."+QFileInfo(from).suffix().toLower());

  QFile::remove(target);

  if(!QFile::copy(from, target))
    return;

  notePaperImagePath=target;
  notePaperTextureRadio->setChecked(true);
  syncTileCombo();
  refreshNotePaperImageLabel();
}

void AppConfigPage_Theme::onClickedNotePaperImageClear(void)
{
  // Назад на встроенную из выпадашки. Свой файл из рабочего
  // каталога удаляется, ресурсы не трогаются
  if(!notePaperImagePath.isEmpty() && !notePaperImagePath.startsWith(":"))
    QFile::remove(notePaperImagePath);

  notePaperImagePath.clear();
  syncTileCombo();
  refreshNotePaperImageLabel();
}

void AppConfigPage_Theme::onClickedTreeBackground()
{
  QColor selectedColor=QColorDialog::getColor(*treeBackground, this);

  if(selectedColor.isValid())
  {
    treeBackgroundIsTheme=false;
    setColorForButton(treeBackgroundButton, treeBackground, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedTreeBackgroundReset()
{
  treeBackgroundIsTheme=true;
  setColorForButton(treeBackgroundButton, treeBackground, QColor());
}

void AppConfigPage_Theme::onClickedTreeText()
{
  QColor selectedColor=QColorDialog::getColor(*treeText, this);

  if(selectedColor.isValid())
  {
    treeTextIsTheme=false;
    setColorForButton(treeTextButton, treeText, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedTreeTextReset()
{
  treeTextIsTheme=true;
  setColorForButton(treeTextButton, treeText, QColor());
}

void AppConfigPage_Theme::onClickedTableBackground()
{
  QColor selectedColor=QColorDialog::getColor(*tableBackground, this);

  if(selectedColor.isValid())
  {
    tableBackgroundIsTheme=false;
    setColorForButton(tableBackgroundButton, tableBackground, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedTableBackgroundReset()
{
  tableBackgroundIsTheme=true;
  setColorForButton(tableBackgroundButton, tableBackground, QColor());
}

void AppConfigPage_Theme::onClickedTableText()
{
  QColor selectedColor=QColorDialog::getColor(*tableText, this);

  if(selectedColor.isValid())
  {
    tableTextIsTheme=false;
    setColorForButton(tableTextButton, tableText, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedTableTextReset()
{
  tableTextIsTheme=true;
  setColorForButton(tableTextButton, tableText, QColor());
}

void AppConfigPage_Theme::onClickedTableAlternate()
{
  QColor selectedColor=QColorDialog::getColor(*tableAlternate, this);

  if(selectedColor.isValid())
  {
    tableAlternateIsTheme=false;
    setColorForButton(tableAlternateButton, tableAlternate, selectedColor);
  }
}

void AppConfigPage_Theme::onClickedTableAlternateReset()
{
  tableAlternateIsTheme=true;
  setColorForButton(tableAlternateButton, tableAlternate, QColor());
}

void AppConfigPage_Theme::onClickedInterfaceFont()
{
  bool ok=false;
  QFont current;

  if(!interfaceFontFamily.isEmpty())
    current.setFamily(interfaceFontFamily);

  if(interfaceFontSize>0)
    current.setPointSize(interfaceFontSize);

  QFont selectedFont=QFontDialog::getFont(&ok, current, this);

  if(ok)
  {
    interfaceFontFamily=selectedFont.family();
    interfaceFontSize=selectedFont.pointSize();
    refreshInterfaceFontButton();
  }
}

void AppConfigPage_Theme::onClickedInterfaceFontReset()
{
  interfaceFontFamily.clear();
  interfaceFontSize=-1;
  refreshInterfaceFontButton();
}

// Группы кастома активны только на теме Custom: на базовых
// темах настройки не действуют и контролы гаснут.
// Гарды на null: вызывается и из конструктора до создания групп
void AppConfigPage_Theme::updateCustomEnabled(void)
{
  const bool custom=(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme()=="custom");

  if(switchToCustomButton!=nullptr)
    switchToCustomButton->setVisible(!custom);

  if(noteBox!=nullptr)
    noteBox->setEnabled(custom);

  if(treeBox!=nullptr)
    treeBox->setEnabled(custom);

  if(tableBox!=nullptr)
    tableBox->setEnabled(custom);

  if(fontBox!=nullptr)
    fontBox->setEnabled(custom);
}

void AppConfigPage_Theme::onSwitchToCustom(void)
{
  // Основа новой кастомной сессии: текущая тема. Дальше страница
  // правится уже под Custom без закрытия диалога
  AppContext::instance().appConfig()->uiSection()->set_themeCustomBaseTheme(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme());

  if(AppContext::instance().appConfig()->uiSection()->setInterfaceTheme("custom"))
    CssHelper::loadCurrentTheme();

  MetaEditor *editorScreen=find_object<MetaEditor>("editorScreen");

  if(editorScreen!=nullptr)
    editorScreen->applyNoteColors();
    AppContext::instance().dispatcher()->applyNoteColorsToAll();

  updateCustomEnabled();
}

void AppConfigPage_Theme::onClickedResetAll(void)
{
  // Всё к теме: цвета чистятся, размеры в -1, шрифт в тему
  notePaperColorIsTheme=true;  setColorForButton(notePaperColorButton, notePaperColor,
    QColor(MetaEditor::effectiveNotePaperColor(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(), "")));

  noteFontColorIsTheme=true;
  setColorForButton(noteFontColorButton, noteFontColor,
    QColor(MetaEditor::effectiveNoteFontColor(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme(), "")));

  setColorForButton(secretColorButton, secretColor, QColor("#77767b"));

  if(!notePaperImagePath.isEmpty() && !notePaperImagePath.startsWith(":"))
    QFile::remove(notePaperImagePath);

  notePaperImagePath.clear();
  notePaperTextureRadio->setChecked(true);
  notePaperTileCombo->setCurrentIndex(0);
  syncTileCombo();
  refreshNotePaperImageLabel();

  treeBackgroundIsTheme=true;
  setColorForButton(treeBackgroundButton, treeBackground, QColor());
  treeTextIsTheme=true;
  setColorForButton(treeTextButton, treeText, QColor());
  treeFontSize->setValue(-1);
  treeIndentation->setValue(-1);

  tableBackgroundIsTheme=true;
  setColorForButton(tableBackgroundButton, tableBackground, QColor());
  tableTextIsTheme=true;
  setColorForButton(tableTextButton, tableText, QColor());
  tableAlternateIsTheme=true;
  setColorForButton(tableAlternateButton, tableAlternate, QColor());
  tableFontSize->setValue(-1);
  tableRowHeight->setValue(-1);

  onClickedInterfaceFontReset();
}

void AppConfigPage_Theme::retranslateUi(void)
{
  baseBox->setTitle(tr("Base theme"));
  customHint->setText(tr("Settings below apply to the Custom theme only."));
  switchToCustomButton->setText(tr("Switch to Custom theme"));
  baseThemeLabel->setText(tr("Custom base: "));
  baseThemeComboBox->setItemText(0, tr("Default"));
  baseThemeComboBox->setItemText(1, tr("Dark"));
  baseThemeComboBox->setItemText(2, tr("Modern"));
  baseThemeComboBox->setItemText(3, tr("Midnight"));
  baseThemeComboBox->setItemText(4, tr("Breeze Modern"));
  baseThemeComboBox->setItemText(5, tr("Warm Paper"));
  baseThemeComboBox->setItemText(6, tr("Studio Dark"));
  baseThemeComboBox->setItemText(7, tr("Soft Mica"));
  baseThemeComboBox->setItemText(8, tr("Crisp Neutral"));
  baseThemeComboBox->setItemText(9, tr("Juicy Duotone"));
  baseThemeComboBox->setItemText(10, tr("Juicy Duotone Dark"));

  iconSizeLabel->setText(tr("Icon size"));
  iconSizeComboBox->setItemText(0, tr("System"));

  noteBox->setTitle(tr("Note"));
  notePaperColorRadio->setText(tr("Paper color: "));
  notePaperColorReset->setText(tr("Reset"));
  noteFontColorLabel->setText(tr("Note font color: "));
  noteFontColorReset->setText(tr("Reset"));
  secretColorLabel->setText(tr("Secret color: "));
  secretColorReset->setText(tr("Reset"));
  refreshNotePaperImageLabel();
  notePaperTextureRadio->setText(tr("Paper texture: "));
  notePaperImageLoad->setText(tr("Load..."));
  notePaperImageClear->setText(tr("Clear"));

  treeBox->setTitle(tr("Branches tree"));
  treeBackgroundLabel->setText(tr("Tree background: "));
  treeBackgroundReset->setText(tr("Reset"));
  treeTextLabel->setText(tr("Tree text color: "));
  treeTextReset->setText(tr("Reset"));
  treeFontSizeLabel->setText(tr("Tree font size: "));
  treeFontSize->setSpecialValueText(tr("Theme"));
  treeIndentationLabel->setText(tr("Tree indentation: "));
  treeIndentation->setSpecialValueText(tr("Theme"));

  tableBox->setTitle(tr("Notes list"));
  tableBackgroundLabel->setText(tr("List background: "));
  tableBackgroundReset->setText(tr("Reset"));
  tableTextLabel->setText(tr("List text color: "));
  tableTextReset->setText(tr("Reset"));
  tableAlternateLabel->setText(tr("Alternate row color: "));
  tableAlternateReset->setText(tr("Reset"));
  tableFontSizeLabel->setText(tr("List font size: "));
  tableFontSize->setSpecialValueText(tr("Theme"));
  tableRowHeightLabel->setText(tr("Row height: "));
  tableRowHeight->setSpecialValueText(tr("Theme"));

  fontBox->setTitle(tr("Interface font"));
  interfaceFontLabel->setText(tr("Font: "));
  interfaceFontReset->setText(tr("Reset"));
  refreshInterfaceFontButton();

  resetAllButton->setText(tr("Reset all to theme"));
}

// Метод должен возвращать уровень сложности сделанных изменений
// 0 - изменения не требуют перезапуска программы
// 1 - изменения требуют перезапуска программы
int AppConfigPage_Theme::applyChanges(void)
{
  qDebug() << "Apply changes theme";

  // Основа Custom: одна из четырёх базовых тем
  const QStringList baseThemes=QStringList() << "default" << "dark" << "modern" << "midnight"
    << "breeze" << "warm" << "studio" << "mica" << "crisp" << "juicy" << "juicy_dark";
  const QString baseName=baseThemes.value(baseThemeComboBox->currentIndex(), "default");

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomBaseTheme()!=baseName)
  {
    AppContext::instance().appConfig()->uiSection()->set_themeCustomBaseTheme(baseName);

    // Новая база видна сразу, но только на теме Custom
    if(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme()=="custom")
      CssHelper::loadCurrentTheme();
  }

  // Размер иконок
  QString iconSizeName;

  if ( iconSizeComboBox->currentIndex()>0 )
    iconSizeName = AppContext::instance().fixedParameters()->interfaceIconSizeAvailableMap.keys()[ iconSizeComboBox->currentIndex()-1 ];

  if ( AppContext::instance().appConfig()->uiSection()->getInterfaceIconSize() != iconSizeName )
  {
    AppContext::instance().appConfig()->uiSection()->setInterfaceIconSize( iconSizeName );
    CssHelper::loadCurrentTheme();
  }

  // Цвета заметки: режим темы пишется пустотой
  if(notePaperColorIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_notePaperColor().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_notePaperColor("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_notePaperColor()!=notePaperColor->name())
    AppContext::instance().appConfig()->uiSection()->set_notePaperColor(notePaperColor->name());

  if(noteFontColorIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_noteFontColor().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_noteFontColor("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_noteFontColor()!=noteFontColor->name())
    AppContext::instance().appConfig()->uiSection()->set_noteFontColor(noteFontColor->name());

  if(AppContext::instance().appConfig()->uiSection()->get_secretColor()!=secretColor->name())
    AppContext::instance().appConfig()->uiSection()->set_secretColor(secretColor->name());

  // Мозаичный фон заметок: радио выбирает цвет или текстуру
  const QString paperMode=notePaperTextureRadio->isChecked() ? "texture" : "color";

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperMode()!=paperMode)
    AppContext::instance().appConfig()->uiSection()->set_themeCustomNotePaperMode(paperMode);

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperImage()!=notePaperImagePath)
    AppContext::instance().appConfig()->uiSection()->set_themeCustomNotePaperImage(notePaperImagePath);

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomNotePaperBuiltin()!=notePaperTileCombo->currentIndex())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomNotePaperBuiltin(notePaperTileCombo->currentIndex());

  // Цвета дерева и списка: пусто означает цвет темы
  if(treeBackgroundIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeBackground().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_themeCustomTreeBackground("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeBackground()!=treeBackground->name())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTreeBackground(treeBackground->name());

  if(treeTextIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeText().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_themeCustomTreeText("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeText()!=treeText->name())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTreeText(treeText->name());

  if(tableBackgroundIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_themeCustomTableBackground().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_themeCustomTableBackground("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableBackground()!=tableBackground->name())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTableBackground(tableBackground->name());

  if(tableTextIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_themeCustomTableText().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_themeCustomTableText("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableText()!=tableText->name())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTableText(tableText->name());

  if(tableAlternateIsTheme)
  {
    if(!AppContext::instance().appConfig()->uiSection()->get_themeCustomTableAlternate().isEmpty())
      AppContext::instance().appConfig()->uiSection()->set_themeCustomTableAlternate("");
  }
  else if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableAlternate()!=tableAlternate->name())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTableAlternate(tableAlternate->name());

  // Шрифт интерфейса
  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomInterfaceFontFamily()!=interfaceFontFamily)
    AppContext::instance().appConfig()->uiSection()->set_themeCustomInterfaceFontFamily(interfaceFontFamily);

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomInterfaceFontSize()!=interfaceFontSize)
    AppContext::instance().appConfig()->uiSection()->set_themeCustomInterfaceFontSize(interfaceFontSize);

  // Размеры дерева и списка (-1 означает размер темы)
  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeFontSize()!=treeFontSize->value())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTreeFontSize(treeFontSize->value());

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeIndentation()!=treeIndentation->value())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTreeIndentation(treeIndentation->value());

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableFontSize()!=tableFontSize->value())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTableFontSize(tableFontSize->value());

  if(AppContext::instance().appConfig()->uiSection()->get_themeCustomTableRowHeight()!=tableRowHeight->value())
    AppContext::instance().appConfig()->uiSection()->set_themeCustomTableRowHeight(tableRowHeight->value());

  // Применение без перезапуска: кастом поверх темы и цвета заметки
  CssHelper::applyCustomDesign();

  MetaEditor *editorScreen=find_object<MetaEditor>("editorScreen");

  if(editorScreen!=nullptr)
    editorScreen->applyNoteColors();
    AppContext::instance().dispatcher()->applyNoteColorsToAll();

  return 0;
}
