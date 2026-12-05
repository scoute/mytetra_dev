#ifndef APPCONFIGPAGE_SPELLCHECK_H
#define APPCONFIGPAGE_SPELLCHECK_H

#include "ConfigPage.h"

class QWidget;
class QGroupBox;
class QCheckBox;
class QLabel;

#include <QMap>

// Раздел "Правописание" глобальных настроек (см. 270):
// какие языки проверять. Словари лежат рядом с бинарем,
// мастер-выключатель живет в настройках редактора

class AppConfigPage_Spellcheck : public ConfigPage
{
    Q_OBJECT

public:
    AppConfigPage_Spellcheck(QWidget *parent = nullptr);
    virtual ~AppConfigPage_Spellcheck();

    int applyChanges(void);
  void retranslateUi(void) override;

  protected slots:

  protected:

    void setupUi(void);
    void setupSignals(void);
    void assembly(void);

    // Объединяющая рамка
    QGroupBox *spellBox;

    // Галка на код языка: ru, en, fr, de, hy
    QMap<QString, QCheckBox *> langChecks;

    QLabel *spellNoteLabel; // Подсказка про словари
};

#endif // APPCONFIGPAGE_SPELLCHECK_H
