#include <QDebug>
#include <QVBoxLayout>
#include <QWidget>
#include <QGroupBox>
#include <QCheckBox>
#include <QLabel>

#include "AppConfigPage_Spellcheck.h"
#include "libraries/AppContext.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/SpellChecker.h"
#include "libraries/wyedit/EditorConfig.h"

AppConfigPage_Spellcheck::AppConfigPage_Spellcheck(QWidget *parent) : ConfigPage(parent)
{
    setupUi();
    setupSignals();
    assembly();
}

AppConfigPage_Spellcheck::~AppConfigPage_Spellcheck()
{

}

void AppConfigPage_Spellcheck::setupUi()
{
    qDebug() << "Create spellcheck config page";

    // Рамка и галки создаются пустыми: тексты задает retranslateUi
    // и начальное состояние ниже, иначе до первой смены языка пусто
    spellBox=new QGroupBox(this);
    spellBox->setTitle(tr("Spelling"));

    EditorConfig *editorConfig=find_object<EditorConfig>("editorconfig");
    const QStringList enabledLangs=(editorConfig!=nullptr)
        ? editorConfig->get_spellcheck_langs()
        : QStringList();

    // Подписи на английском: это названия языков, переводятся как все
    const QMap<QString, QString> langNames {
        { QStringLiteral("ru"), tr("Russian") },
        { QStringLiteral("en"), tr("English") },
        { QStringLiteral("fr"), tr("French") },
        { QStringLiteral("de"), tr("German") },
        { QStringLiteral("hy"), tr("Armenian") },
        { QStringLiteral("es"), tr("Spanish") },
        { QStringLiteral("it"), tr("Italian") },
        { QStringLiteral("pt"), tr("Portuguese") },
        { QStringLiteral("nl"), tr("Dutch") }
    };

    foreach(const QString &code, SpellChecker::supportedLanguages())
    {
        QCheckBox *check=new QCheckBox(this);
        check->setText(langNames.value(code, code));
        check->setChecked(enabledLangs.contains(code));

        langChecks.insert(code, check);
    }

    spellNoteLabel=new QLabel(this);
    spellNoteLabel->setWordWrap(true);
    spellNoteLabel->setText(tr("Dictionaries ship with the program next to its binary. Checking updates without restart."));
}

void AppConfigPage_Spellcheck::setupSignals()
{
}

void AppConfigPage_Spellcheck::assembly()
{
    QVBoxLayout *spellLayout = new QVBoxLayout;

    foreach(const QString &code, SpellChecker::supportedLanguages())
        spellLayout->addWidget(langChecks.value(code));

    spellLayout->addWidget(spellNoteLabel);
    spellBox->setLayout(spellLayout);

    QVBoxLayout *centralLayout=new QVBoxLayout();
    centralLayout->addWidget(spellBox);
    centralLayout->addStretch();

    setLayout(centralLayout);
}

void AppConfigPage_Spellcheck::retranslateUi(void)
{
  spellBox->setTitle(tr("Spelling"));

  const QMap<QString, QString> langNames {
      { QStringLiteral("ru"), tr("Russian") },
      { QStringLiteral("en"), tr("English") },
      { QStringLiteral("fr"), tr("French") },
      { QStringLiteral("de"), tr("German") },
      { QStringLiteral("hy"), tr("Armenian") },
      { QStringLiteral("es"), tr("Spanish") },
      { QStringLiteral("it"), tr("Italian") },
      { QStringLiteral("pt"), tr("Portuguese") },
      { QStringLiteral("nl"), tr("Dutch") }
  };

  foreach(const QString &code, SpellChecker::supportedLanguages())
      if(langChecks.contains(code))
          langChecks.value(code)->setText(langNames.value(code, code));

  spellNoteLabel->setText(tr("Dictionaries ship with the program next to its binary. Checking updates without restart."));
}

// Метод должен возвращать уровень сложности сделанных изменений
// 0 - изменения не требуют перезапуска программы
// 1 - изменения требуют перезапуска программы
int AppConfigPage_Spellcheck::applyChanges()
{
    qDebug() << "Apply changes spellcheck";

    int result=0;

    EditorConfig *editorConfig=find_object<EditorConfig>("editorconfig");

    if(editorConfig==nullptr)
        return result;

    QStringList enabledLangs;

    foreach(const QString &code, SpellChecker::supportedLanguages())
        if(langChecks.contains(code) && langChecks.value(code)->isChecked())
            enabledLangs << code;

    if(editorConfig->get_spellcheck_langs()!=enabledLangs)
      editorConfig->set_spellcheck_langs(enabledLangs);

    // Проверка читает языки живьем при каждом слове:
    // живой редактор подхватит без перезапуска и без допинга
    return result;
}
