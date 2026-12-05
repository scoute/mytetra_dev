#include <QDebug>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWidget>
#include <QGroupBox>
#include <QRadioButton>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QMessageBox>
#include <QApplication>
#include <QFileInfo>
#include <QDir>

#include "AppConfigPage_Search.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/GlobalParameters.h"
#include "libraries/AppContext.h"
#include "libraries/FtsTextIndex.h"
#include "models/appConfig/AppConfigUi.h"
#include "models/appConfig/AppConfigFind.h"
#include "libraries/helpers/ObjectHelper.h"
#include "views/findInBaseScreen/FindScreen.h"

AppConfigPage_Search::AppConfigPage_Search(QWidget *parent) : ConfigPage(parent)
{
    setupUi();
    setupSignals();
    assembly();
}

AppConfigPage_Search::~AppConfigPage_Search()
{

}

void AppConfigPage_Search::setupUi()
{
    qDebug() << "Create search config page";

    // Поиск внутри заметки: строкой-полоской или отдельным окном.
    // По умолчанию полоска, окно выбирается откреплением или здесь
    findBarRadio=new QRadioButton(this);
    findBarRadio->setText(tr("Embedded bar in note"));

    findWindowRadio=new QRadioButton(this);
    findWindowRadio->setText(tr("Separate window"));

    if(AppContext::instance().appConfig()->uiSection()->get_editorFindEmbedded())
      findBarRadio->setChecked(true);
    else
      findWindowRadio->setChecked(true);

    // Галки поиска по базе. Тексты задаются сразу здесь
    // как у FTS выше: иначе до первой смены языка пусто (см. 504)
    autocompleteCheck=new QCheckBox(this);
    autocompleteCheck->setText(tr("Autocomplete search query"));
    autocompleteCheck->setToolTip(tr("Suggest note titles, tags and names while typing in the find field.\nOn by default."));
    autocompleteCheck->setChecked(AppContext::instance().appConfig()->findSection()->get_findscreen_autocomplete());

    layoutTranslitCheck=new QCheckBox(this);
    layoutTranslitCheck->setText(tr("Search with transliteration and wrong keyboard layout"));
    layoutTranslitCheck->setToolTip(tr("Find computer by сщьзгеук and ветка by vetka:\nthe query is also searched in the other keyboard layout and transliteration.\nOn by default."));
    layoutTranslitCheck->setChecked(AppContext::instance().appConfig()->findSection()->get_findscreen_layout_translit());

    ftsTextCheck=new QCheckBox(this);
    ftsTextCheck->setText(tr("Index note texts (FTS5)"));
    ftsTextCheck->setToolTip(tr("Keep a full-text index of notes for fast searching:\nspeed at the cost of disk space (about 40 MB per 1000 notes next to conf.ini).\nThe index rebuilds automatically when the base changes.\nOff gives exact linear search, slower on a big base.\nOn by default."));
    ftsTextCheck->setChecked(AppContext::instance().appConfig()->findSection()->get_findscreen_fts_text());

    // Ручное обслуживание FTS-индекса текстов. Тексты задаются
    // сразу здесь (а не только в retranslateUi): иначе до первой
    // смены языка виджеты пустые (см. 504)
    ftsIndexBox=new QGroupBox(this);
    ftsIndexBox->setTitle(tr("Text index (FTS5)"));

    ftsIndexSizeLabel=new QLabel(this);
    updateFtsSizeLabel();

    ftsVacuumButton=new QPushButton(this);
    ftsVacuumButton->setText(tr("Compact index file"));
    ftsVacuumButton->setToolTip(tr("Reclaim free space in the text index file (about 40 MB per 1000 notes). May take minutes on a large base."));
    ftsVacuumButton->setWhatsThis(tr("The text index is built on the first text search and lives next to conf.ini (mytetra-fts5.db, about 40 MB per 1000 notes). It grows on saves and shrinks logically on deletions, but the file itself only grows. Compacting (VACUUM) rewrites the file and returns free space to the disk."));
}

void AppConfigPage_Search::setupSignals()
{
    connect(ftsVacuumButton, &QPushButton::clicked,
            this,              &AppConfigPage_Search::onFtsVacuumClicked);
}

void AppConfigPage_Search::assembly()
{
    // Группировщик виджетов для поиска внутри заметки
    findInNoteBox=new QGroupBox(this);
    findInNoteBox->setTitle(tr("Find in note"));

    // Виджеты вставляются в группировщик поиска внутри заметки
    QVBoxLayout *findInNoteLayout = new QVBoxLayout;
    findInNoteLayout->addWidget(findBarRadio);
    findInNoteLayout->addWidget(findWindowRadio);
    findInNoteBox->setLayout(findInNoteLayout);

    // Группировщик виджетов для поиска по базе: галки поведения
    findInBaseBox=new QGroupBox(this);
    findInBaseBox->setTitle(tr("Find in base"));

    QVBoxLayout *findInBaseLayout = new QVBoxLayout;
    findInBaseLayout->addWidget(autocompleteCheck);
    findInBaseLayout->addWidget(layoutTranslitCheck);
    findInBaseLayout->addWidget(ftsTextCheck);
    findInBaseBox->setLayout(findInBaseLayout);

    // Группировщик виджетов для FTS-индекса: размер файла и кнопка уплотнения
    QVBoxLayout *ftsIndexLayout = new QVBoxLayout;
    ftsIndexLayout->addWidget(ftsIndexSizeLabel);
    ftsIndexLayout->addWidget(ftsVacuumButton);
    ftsIndexBox->setLayout(ftsIndexLayout);

    // Собирается основной слой
    QVBoxLayout *centralLayout=new QVBoxLayout();
    centralLayout->addWidget(findInNoteBox);
    centralLayout->addWidget(findInBaseBox);
    centralLayout->addWidget(ftsIndexBox);
    centralLayout->addStretch();

    // Основной слой устанавливается
    setLayout(centralLayout);
}

void AppConfigPage_Search::retranslateUi(void)
{
  findBarRadio->setText(tr("Embedded bar in note"));
  findWindowRadio->setText(tr("Separate window"));
  findInNoteBox->setTitle(tr("Find in note"));

  findInBaseBox->setTitle(tr("Find in base"));
  autocompleteCheck->setText(tr("Autocomplete search query"));
  autocompleteCheck->setToolTip(tr("Suggest note titles, tags and names while typing in the find field.\nOn by default."));
  layoutTranslitCheck->setText(tr("Search with transliteration and wrong keyboard layout"));
  layoutTranslitCheck->setToolTip(tr("Find computer by сщьзгеук and ветка by vetka:\nthe query is also searched in the other keyboard layout and transliteration.\nOn by default."));
  ftsTextCheck->setText(tr("Index note texts (FTS5)"));
  ftsTextCheck->setToolTip(tr("Keep a full-text index of notes for fast searching:\nspeed at the cost of disk space (about 40 MB per 1000 notes next to conf.ini).\nThe index rebuilds automatically when the base changes.\nOff gives exact linear search, slower on a big base.\nOn by default."));

  ftsIndexBox->setTitle(tr("Text index (FTS5)"));
  updateFtsSizeLabel();
  ftsVacuumButton->setText(tr("Compact index file"));
  ftsVacuumButton->setToolTip(tr("Reclaim free space in the text index file (about 40 MB per 1000 notes). May take minutes on a large base."));
  ftsVacuumButton->setWhatsThis(tr("The text index is built on the first text search and lives next to conf.ini (mytetra-fts5.db, about 40 MB per 1000 notes). It grows on saves and shrinks logically on deletions, but the file itself only grows. Compacting (VACUUM) rewrites the file and returns free space to the disk."));
}

// Текст размера файла индекса: обновляется при показе и после уплотнения
void AppConfigPage_Search::updateFtsSizeLabel(void)
{
    const qint64 size=QFileInfo(FtsTextIndex::indexFilePath()).size();

    if(size<=0)
        ftsIndexSizeLabel->setText(tr("No index file yet. It is created on the first text search."));
    else
        ftsIndexSizeLabel->setText(tr("Index file: %1 MB").arg(QString::number(size/1048576.0, 'f', 1)));
}

// Ручное уплотнение файла индекса
void AppConfigPage_Search::onFtsVacuumClicked(void)
{
    const QString dbPath=FtsTextIndex::indexFilePath();
    const qint64 before=QFileInfo(dbPath).size();

    if(before<=0)
    {
        QMessageBox::information(this,
                                tr("Text index"),
                                tr("No index file yet. It is created on the first text search."));
        return;
    }

    if(QMessageBox::question(this,
                             tr("Text index"),
                             tr("Compact the text index file now? It may take minutes on a large base."),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No)!=QMessageBox::Yes)
        return;

    QApplication::setOverrideCursor(Qt::WaitCursor);

    QString error;
    const bool ok=AppContext::instance().ftsTextIndex()->vacuum(&error);

    QApplication::restoreOverrideCursor();

    if(!ok)
    {
        QMessageBox::warning(this,
                            tr("Text index"),
                            tr("Cannot compact index: %1").arg(error));
        return;
    }

    const qint64 after=QFileInfo(dbPath).size();

    updateFtsSizeLabel();

    QMessageBox::information(this,
                             tr("Text index"),
                             tr("Index compacted: %1 MB → %2 MB").arg(QString::number(before/1048576.0, 'f', 1),
                                                                      QString::number(after/1048576.0, 'f', 1)));
}

// Метод должен возвращать уровень сложности сделанных изменений
// 0 - изменения не требуют перезапуска программы
// 1 - изменения требуют перезапуска программы
int AppConfigPage_Search::applyChanges()
{
    qDebug() << "Apply changes search";

    int result=0;

    // Сохраняется выбранный вариант поиска в заметке: полоска или окно
    bool embedded=findBarRadio->isChecked();
    if(AppContext::instance().appConfig()->uiSection()->get_editorFindEmbedded()!=embedded)
      AppContext::instance().appConfig()->uiSection()->set_editorFindEmbedded(embedded);

    // Галка автодополнения запроса
    bool autocomplete=autocompleteCheck->isChecked();
    if(AppContext::instance().appConfig()->findSection()->get_findscreen_autocomplete()!=autocomplete)
      AppContext::instance().appConfig()->findSection()->set_findscreen_autocomplete(autocomplete);

    // Галка раскладки и транслита: читается при каждом поиске заново,
    // живой виджет дергать не нужно
    bool layoutTranslit=layoutTranslitCheck->isChecked();
    if(AppContext::instance().appConfig()->findSection()->get_findscreen_layout_translit()!=layoutTranslit)
      AppContext::instance().appConfig()->findSection()->set_findscreen_layout_translit(layoutTranslit);

    // Галка FTS-индекса текстов: тоже читается при каждом поиске.
    // Выключение не чистит файл индекса: включили обратно —
    // несвежий пересоберется сам при следующем поиске с текстом
    bool ftsText=ftsTextCheck->isChecked();
    if(AppContext::instance().appConfig()->findSection()->get_findscreen_fts_text()!=ftsText)
      AppContext::instance().appConfig()->findSection()->set_findscreen_fts_text(ftsText);

    // Живой поиск подхватывает новую галку автокомплита сразу:
    // выключили — подсказки прячутся, включили — пересоберутся лениво
    FindScreen *findScreen=find_object<FindScreen>("findScreenDisp");

    if(findScreen!=nullptr)
      findScreen->applyAutocompleteSetting();

    return result;
}
