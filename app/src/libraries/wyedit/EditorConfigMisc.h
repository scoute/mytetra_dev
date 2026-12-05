#ifndef _EDITORCONFIGMISC_H_
#define	_EDITORCONFIGMISC_H_

#include <QWidget>
#include <QLineEdit>
#include <QFontComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QRadioButton>
#include <QCheckBox>
#include <QColor>

#include "libraries/MtComboBox.h"

#include "views/appConfigWindow/ConfigPage.h"

class EditorConfig;


class EditorConfigMisc : public ConfigPage
{
 Q_OBJECT

public:
  EditorConfigMisc(QWidget *parent = nullptr);
  
  int applyChanges(void);
    
private slots:
  void onClickedEditWyEditConfigFile(void);
  void onClickedFloatTocBgColor(void);
 
private:

  QLabel *indentStepLabel;
  QLabel *indentStepFlexion;
  QSpinBox *indentStep;

  // Размер табуляции для клавиши Tab
  QLabel *tabStopDistanceLabel;
  QLabel *tabStopDistanceFlexionLabel;
  QSpinBox *tabStopDistanceSpinBox;

  // Формат сохранения новых картинок: PNG без потерь или компактный JPG.
  // Действует только на вновь вставляемые картинки
  QLabel *imageFormatLabel;
  QRadioButton *imagePngButton;
  QRadioButton *imageJpgButton;

  // Лимит длинной стороны новых картинок: большие ужимаются при вставке
  QLabel *imageMaxSizeLabel;
  MtComboBox *imageMaxSizeCombo;

  // Непрозрачность фона плавающего содержания, выпадашка 10-90 с шагом 10
  QLabel *floatTocOpacityLabel;
  QLabel *floatTocOpacityFlexionLabel;
  MtComboBox *floatTocOpacityCombo;

  // Цвет фона плавающего содержания: кнопка с квадратиком + пикер
  QLabel *floatTocBgColorLabel;
  QToolButton *floatTocBgColorButton;
  QColor *floatTocBgColor;

  // Мастер-тумблер изменения истинного размера файла картинки
  // (опасная зона: действие необратимо, оригинал уходит в корзину)
  QCheckBox *allowTrueImageResizeCheckBox;

  // Закрывать окно спецсимволов после вставки.
  // Выключено — окно остается открытым, символы набираются подряд
  QCheckBox *specialCharCloseOnInsertCheckBox;

  // Живая проверка орфографии ru+en с подчеркиванием ошибок.
  // Словари рядом с бинарем, без них проверка молча не работает
  QCheckBox *spellcheckEnabledCheckBox;

  QPushButton *editWyEditConfigFile;
  
  EditorConfig *conf;

  void setupUi(void);
  void setupSignals(void);
  void assembly(void);
  
};


#endif	// _EDITORCONFIGMISC_H_

