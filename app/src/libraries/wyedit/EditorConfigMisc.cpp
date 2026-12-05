#include <QString>
#include <QWidget>
#include <QBoxLayout>
#include <QDir>
#include <QLineEdit>
#include <QAbstractSpinBox>
#include <QtDebug>
#include <QLabel>
#include <QGroupBox>
#include <QRadioButton>
#include <QToolButton>
#include <QColorDialog>
#include <QPixmap>

#include "EditorConfigMisc.h"
#include "EditorConfig.h"
#include "libraries/GlobalParameters.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/helpers/ConfigEditorHelper.h"
#include "libraries/AppContext.h"

EditorConfigMisc::EditorConfigMisc(QWidget *parent) : ConfigPage(parent)
{
  // Устанавливается указатель на объект работы с конфигфайлом
  conf=find_object<EditorConfig>("editorconfig");

  setupUi();
  setupSignals();
  assembly();
}

void EditorConfigMisc::setupUi(void)
{
 // Шаг изменения отступа
 indentStepLabel=new QLabel(this);
 indentStepLabel->setText(tr("Indent step"));

 indentStepFlexion=new QLabel(this);
 indentStepFlexion->setText(tr("pixels"));

 indentStep=new QSpinBox(this);
 indentStep->setMinimum(1);
 indentStep->setMaximum(250);
 indentStep->setValue(conf->get_indent_step());

 // Размер табуляции для клавиши Tab
 tabStopDistanceLabel=new QLabel(this);
 tabStopDistanceLabel->setText(tr("Tab size"));

 tabStopDistanceFlexionLabel=new QLabel(this);
 tabStopDistanceFlexionLabel->setText(tr("letters"));

 tabStopDistanceSpinBox=new QSpinBox(this);
 tabStopDistanceSpinBox->setMinimum(1);
 tabStopDistanceSpinBox->setMaximum(50);
 tabStopDistanceSpinBox->setValue(conf->get_tab_size());

 // Формат сохранения новых картинок
 imageFormatLabel=new QLabel(this);
 imageFormatLabel->setText(tr("Image format"));

 imagePngButton=new QRadioButton(tr("PNG (lossless)"), this);
 imageJpgButton=new QRadioButton(tr("JPG (compact)"), this);

 const QString imageFormat=conf->get_imageSaveFormat();

 if(imageFormat==QStringLiteral("jpg"))
   imageJpgButton->setChecked(true);
 else
   imagePngButton->setChecked(true);

 const QString imageFormatHint=tr("Applies to newly inserted images");
 imageFormatLabel->setToolTip(imageFormatHint);
 imagePngButton->setToolTip(imageFormatHint);
 imageJpgButton->setToolTip(imageFormatHint);

 // Лимит длинной стороны новых картинок, 0 — без ограничения
 imageMaxSizeLabel=new QLabel(this);
 imageMaxSizeLabel->setText(tr("Max image size"));

 imageMaxSizeCombo=new MtComboBox(this);
 imageMaxSizeCombo->addItem(QStringLiteral("640"), 640);
 imageMaxSizeCombo->addItem(QStringLiteral("800"), 800);
 imageMaxSizeCombo->addItem(QStringLiteral("1024"), 1024);
 imageMaxSizeCombo->addItem(QStringLiteral("1280"), 1280);
 imageMaxSizeCombo->addItem(QStringLiteral("1600"), 1600);
 imageMaxSizeCombo->addItem(tr("No limit"), 0);

 const int maxSizeIndex=imageMaxSizeCombo->findData(conf->get_imageMaxSize());

 if(maxSizeIndex>=0)
   imageMaxSizeCombo->setCurrentIndex(maxSizeIndex);
 else
   imageMaxSizeCombo->setCurrentIndex(imageMaxSizeCombo->findData(1280));

 imageMaxSizeLabel->setToolTip(imageFormatHint);
 imageMaxSizeCombo->setToolTip(imageFormatHint);

 // Непрозрачность фона плавающего содержания: выпадашка 10-90
 // с шагом 10. MtComboBox вместо голого QComboBox: под темной
 // темой у обычного попапа белые квадраты вместо пунктов
 floatTocOpacityLabel=new QLabel(this);
 floatTocOpacityLabel->setText(tr("Contents background opacity"));

 floatTocOpacityFlexionLabel=new QLabel(this);
 floatTocOpacityFlexionLabel->setText(QStringLiteral("%"));

 floatTocOpacityCombo=new MtComboBox(this);

 for(int percent=10; percent<=90; percent+=10)
   floatTocOpacityCombo->addItem(QString::number(percent), percent);

 const int opacityIndex=floatTocOpacityCombo->findData(conf->get_floatTocOpacity());

 if(opacityIndex>=0)
   floatTocOpacityCombo->setCurrentIndex(opacityIndex);
 else
   floatTocOpacityCombo->setCurrentIndex(floatTocOpacityCombo->findData(60));

 const QString floatTocOpacityHint=tr("Background opacity of the floating contents overlay");
 floatTocOpacityLabel->setToolTip(floatTocOpacityHint);
 floatTocOpacityCombo->setToolTip(floatTocOpacityHint);

 // Цвет фона плавающего содержания: кнопка с квадратиком текущего цвета
 floatTocBgColorLabel=new QLabel(this);
 floatTocBgColorLabel->setText(tr("Contents background color"));

 floatTocBgColorButton=new QToolButton(this);
 floatTocBgColor=new QColor(conf->get_floatTocBgColor());

 QPixmap floatTocBgPix(16, 16);
 floatTocBgPix.fill(floatTocBgColor->rgb());
 floatTocBgColorButton->setIcon(floatTocBgPix);

 const QString floatTocBgColorHint=tr("Background color of the floating contents overlay");
 floatTocBgColorLabel->setToolTip(floatTocBgColorHint);
 floatTocBgColorButton->setToolTip(floatTocBgColorHint);

 // Мастер-тумблер изменения истинного размера файла картинки
 allowTrueImageResizeCheckBox=new QCheckBox(this);
 allowTrueImageResizeCheckBox->setText(tr("Allow changing true image file size"));
 allowTrueImageResizeCheckBox->setToolTip(tr("Shows a button in Image properties that rewrites the image file. The original is moved to trash. Off by default."));
 allowTrueImageResizeCheckBox->setChecked(conf->get_allowTrueImageResize());

 // Закрытие окна спецсимволов после вставки символа
 specialCharCloseOnInsertCheckBox=new QCheckBox(this);
 specialCharCloseOnInsertCheckBox->setText(tr("Close special character window after insert"));
 specialCharCloseOnInsertCheckBox->setToolTip(tr("Inserting a symbol closes the window. Off keeps it open for typing several symbols in a row. On by default."));
 specialCharCloseOnInsertCheckBox->setChecked(conf->get_specialCharCloseOnInsert());

 // Живая проверка орфографии сразу на русском и английском
 spellcheckEnabledCheckBox=new QCheckBox(this);
 spellcheckEnabledCheckBox->setText(tr("Spellcheck (Russian and English)"));
 spellcheckEnabledCheckBox->setToolTip(tr("Misspelled words are underlined in red. Works in Russian and English at once, code blocks are skipped. Dictionaries ship next to the program, without them checking silently does nothing. On by default."));
 spellcheckEnabledCheckBox->setChecked(conf->get_spellcheck_enabled());

 // Кнопка редактирования файла конфигурации WyEdit
 editWyEditConfigFile=new QPushButton(this);
 editWyEditConfigFile->setText(tr("Edit config file"));
 editWyEditConfigFile->setSizePolicy(QSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed, QSizePolicy::ToolButton));
}

void EditorConfigMisc::setupSignals(void)
{
  connect(editWyEditConfigFile, &QPushButton::clicked,
          this,                 &EditorConfigMisc::onClickedEditWyEditConfigFile);

  connect(floatTocBgColorButton, &QToolButton::clicked,
          this,                   &EditorConfigMisc::onClickedFloatTocBgColor);
}

void EditorConfigMisc::assembly(void)
{
  // Сборка всех блоков настройки отступа в окно
  QGridLayout *configLayout=new QGridLayout();
  configLayout->addWidget(indentStepLabel,   0, 0);
  configLayout->addWidget(indentStep,        0, 1);
  configLayout->addWidget(indentStepFlexion, 0, 2);

  // Компановка контролов "Шаг дистанции для клавиши Tab"
  configLayout->addWidget(tabStopDistanceLabel,         1, 0);
  configLayout->addWidget(tabStopDistanceSpinBox,       1, 1);
  configLayout->addWidget(tabStopDistanceFlexionLabel,  1, 2);

 // Формат картинок: подпись и две радиокнопки в своей строке
 configLayout->addWidget(imageFormatLabel, 2, 0);
 configLayout->addWidget(imagePngButton,   2, 1);
 configLayout->addWidget(imageJpgButton,   2, 2);

 // Лимит размера: подпись и комбобокс в своей строке
 configLayout->addWidget(imageMaxSizeLabel, 3, 0);
 configLayout->addWidget(imageMaxSizeCombo, 3, 1);

 // Непрозрачность фона содержания: подпись, выпадашка и знак процента
 configLayout->addWidget(floatTocOpacityLabel,         4, 0);
 configLayout->addWidget(floatTocOpacityCombo,         4, 1);
 configLayout->addWidget(floatTocOpacityFlexionLabel,  4, 2);

 // Цвет фона: подпись и кнопка с квадратиком
 configLayout->addWidget(floatTocBgColorLabel,  5, 0);
 configLayout->addWidget(floatTocBgColorButton, 5, 1);

  // Группировщик виджетов для опасной зоны
  QGroupBox *dangerBox=new QGroupBox(this);
  dangerBox->setTitle(tr("Danger actions (Attention!)"));

  // Виджеты вставляются в группировщик опасной зоны
  QVBoxLayout *dangerLayout = new QVBoxLayout();
  dangerLayout->addWidget(editWyEditConfigFile);
  dangerLayout->addWidget(allowTrueImageResizeCheckBox);
  dangerBox->setLayout(dangerLayout);

  QVBoxLayout *centralLayout=new QVBoxLayout();
  centralLayout->addLayout(configLayout);
  centralLayout->addWidget(specialCharCloseOnInsertCheckBox);
  centralLayout->addWidget(spellcheckEnabledCheckBox);
  centralLayout->addWidget(dangerBox);
  centralLayout->addStretch();

  setLayout(centralLayout);
}

void EditorConfigMisc::onClickedEditWyEditConfigFile(void)
{
  // Сбрасываются в файл конфига все возможные изменения, которые, возможно еще не были записаны
  conf->sync();

  ConfigEditorHelper::editConfigFile( AppContext::instance().globalParameters()->getWorkDirectory()+"/editorconf.ini", 0.8f );
}


void EditorConfigMisc::onClickedFloatTocBgColor(void)
{
 // Исходный цвет
 QColor color(conf->get_floatTocBgColor());

 // Диалог запроса цвета. Без альфа-канала: прозрачностью
 // заведует отдельная настройка непрозрачности
 QColor selectedColor=QColorDialog::getColor(color, this);

 // Если цвет выбран, и он правильный
 if(selectedColor.isValid())
  {
   // Меняется цвет квадратика на кнопке
   QPixmap pix(16, 16);
   pix.fill(selectedColor);
   floatTocBgColorButton->setIcon(pix);

   // Запоминается новый цвет
   floatTocBgColor->setNamedColor(selectedColor.name());
  }
}

int EditorConfigMisc::applyChanges(void)
{
 qDebug() << "Apply changes editor misc";
 
 // Уровень сложности вносимых изменений
 // 0 - изменения можно делать на лету
 // 1 - для принятия изменений нужна перезагрузка
 int difficultChanges=0;

  // Если был изменен размер основного шрифта
 if(conf->get_indent_step()!=indentStep->value()) {
  conf->set_indent_step(indentStep->value());
 }

 // Если был изменен размер табуляции для клавиши Tab
 if(conf->get_tab_size()!=tabStopDistanceSpinBox->value()) {
   conf->set_tab_size(tabStopDistanceSpinBox->value());
 }

 // Если был изменен формат сохранения картинок
 const QString newImageFormat=imageJpgButton->isChecked() ? QStringLiteral("jpg")
                                                          : QStringLiteral("png");

 if(conf->get_imageSaveFormat()!=newImageFormat) {
   conf->set_imageSaveFormat(newImageFormat);
 }

 // Если был изменен лимит размера картинок
 const int newImageMaxSize=imageMaxSizeCombo->currentData().toInt();

 if(conf->get_imageMaxSize()!=newImageMaxSize) {
   conf->set_imageMaxSize(newImageMaxSize);
 }

 // Мастер-тумблер истинного размера
 if(conf->get_allowTrueImageResize()!=allowTrueImageResizeCheckBox->isChecked()) {
   conf->set_allowTrueImageResize(allowTrueImageResizeCheckBox->isChecked());
 }

 // Закрытие окна спецсимволов после вставки
 if(conf->get_specialCharCloseOnInsert()!=specialCharCloseOnInsertCheckBox->isChecked()) {
   conf->set_specialCharCloseOnInsert(specialCharCloseOnInsertCheckBox->isChecked());
 }

 // Непрозрачность фона содержания
 const int newFloatTocOpacity=floatTocOpacityCombo->currentData().toInt();

 if(conf->get_floatTocOpacity()!=newFloatTocOpacity) {
   conf->set_floatTocOpacity(newFloatTocOpacity);
 }

 // Цвет фона содержания
 if(conf->get_floatTocBgColor()!=floatTocBgColor->name()) {
   conf->set_floatTocBgColor(floatTocBgColor->name());
 }

 // Живая проверка орфографии
 if(conf->get_spellcheck_enabled()!=spellcheckEnabledCheckBox->isChecked()) {
   conf->set_spellcheck_enabled(spellcheckEnabledCheckBox->isChecked());
 }
 
 return difficultChanges;
}
