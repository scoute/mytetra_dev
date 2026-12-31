#include <QMap>
#include <QSet>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QDomNamedNodeMap>
#include <QXmlStreamWriter>
#include <QSaveFile>
#include <QElapsedTimer>
#include <QApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QXmlStreamReader>

#include "main.h"
#include "KnowTreeModel.h"
#include "TreeItem.h"
#include "XmlTree.h"

#include "libraries/ClipboardBranch.h"
#include "models/appConfig/AppConfig.h"
#include "models/attachTable/Attach.h"
#include "models/recordTable/Record.h"
#include "views/tree/TreeScreen.h"
#include "libraries/crypt/Password.h"
#include "libraries/crypt/CryptService.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FixedParameters.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/helpers/MessageHelper.h"
#include "libraries/helpers/UniqueIdHelper.h"
#include "libraries/helpers/SortHelper.h"
#include "libraries/BacklinkIndex.h"
#include "libraries/sync/SyncSidecar.h"
#include "libraries/wyedit/EditorShowTextDispatcher.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigStorage.h"
#include "models/recordTable/RecordTableModel.h"
#include "controllers/attachTable/AttachTableController.h"

// Рекурсивный сбор id ветки и всех подветок для tombstone.
// Только чтение полей, дерево не меняется
static void collectSubtreeBranchIds(TreeItem *item, QStringList &ids)
{
    if(item==nullptr)
        return;

    const QString id=item->getField(QStringLiteral("id"));

    if(!id.isEmpty() && !ids.contains(id))
        ids << id;

    for(int i=0; i<item->childCount(); ++i)
        collectSubtreeBranchIds(item->child(i), ids);
}


// Проверка имени файла или директории, взятого из импортируемых данных.
// Импортируемый XML считается недоверенным, поэтому имя обязано быть
// одиночным именем без разделителей пути, ссылок на родительскую
// директорию и указания диска. Иначе crafted-экспорт с dir вида "../../evil"
// увел бы копирование файлов за пределы каталога импорта и базы знаний
static bool isSafeImportFileName(const QString &name)
{
    if(name.isEmpty())
        return false;

    if(name=="." || name=="..")
        return false;

    if(name.contains('/') || name.contains('\\') || name.contains(':'))
        return false;

    // NUL режет путь на уровне ОС, а очень длинное имя не влезает
    // в типичный лимит файловой системы
    if(name.contains(QChar('\0')) || name.size()>255)
        return false;

    return true;
}

// Конструктор модели дерева, состоящего из Item элементов
KnowTreeModel::KnowTreeModel(BacklinkIndex *backlinks, EditorShowTextDispatcher *dispatcher, QObject *parent) : TreeModel(parent),
  m_backlinks(backlinks),
  m_dispatcher(dispatcher)
{
  m_xmlFileName="";
  rootItem=nullptr;

  connect(this, &KnowTreeModel::doCloseDetachedWindowByIdSet,
          m_dispatcher, &EditorShowTextDispatcher::closeWindowByIdSet,
          Qt::QueuedConnection);
}


BacklinkIndex *KnowTreeModel::backlinkIndex(void) const
{
  return m_backlinks;
}


EditorShowTextDispatcher *KnowTreeModel::showTextDispatcher(void) const
{
  return m_dispatcher;
}

// Деструктор Item модели.
// По-хорошему деструктор перед удалением корневого элемента должен пробежать по
// дереву элементов и удалить их
KnowTreeModel::~KnowTreeModel()
{
  delete rootItem;
}

bool KnowTreeModel::initFromXML(QString fileName)
{
  m_xmlFileName=fileName;

  // Загрузка файла и преобразование его в DOM модель
  XmlTree xmlt;
  if(!xmlt.load( m_xmlFileName ))
  {
    // Файл пропал или бит: предложить восстановление из бэкапа (см. 513)
    if(tryRestoreFromBackup(fileName) && xmlt.load( m_xmlFileName ))
    {
      // Восстановлено, загрузка продолжается штатно
    }
    else
      return false;
  }

  init(xmlt.getDomModel());

  m_lastLoadDateTime=QDateTime::currentDateTime();

  // Хорошая копия: ротация бэкапов только после успешной загрузки
  rotateBackups(fileName);

  // Синк-сайдкар привязывается к открытой базе. Нет файла —
  // состояние пустое, построится по мере сейвов
  SyncSidecar::init(m_xmlFileName);

  return true;
}


// Ротация хороших копий рядом с базой (1..3). Пропускается
// если свежая копия идентична текущей
void KnowTreeModel::rotateBackups(const QString &xmlFileName)
{
    QFileInfo current(xmlFileName);

    if(!current.exists() || !current.isFile())
        return;

    const QString bak1=xmlFileName+QStringLiteral(".bak.1");

    QFileInfo bak1info(bak1);

    if(bak1info.exists() &&
       bak1info.size()==current.size() &&
       bak1info.lastModified()==current.lastModified())
        return;

    QFile::remove(xmlFileName+QStringLiteral(".bak.3"));
    QFile::rename(xmlFileName+QStringLiteral(".bak.2"), xmlFileName+QStringLiteral(".bak.3"));
    QFile::rename(bak1, xmlFileName+QStringLiteral(".bak.2"));

    if(QFile::copy(xmlFileName, bak1))
        QFile::setPermissions(bak1, QFile::ReadUser | QFile::WriteUser);
}


// Быстрая проверка файла базы без загрузки в модель:
// well-formed XML с корнем root. Считает ветки и записи
bool KnowTreeModel::scanBackupFile(const QString &path, int *branches, int *records)
{
    QFile file(path);

    if(!file.open(QIODevice::ReadOnly))
        return false;

    QXmlStreamReader xml(&file);

    bool seenRoot=false;
    int branchCount=0;
    int recordCount=0;

    while(!xml.atEnd())
    {
        xml.readNext();

        if(xml.hasError())
            return false;

        if(!xml.isStartElement())
            continue;

        if(!seenRoot)
        {
            if(xml.name()!=QStringLiteral("root"))
                return false;

            seenRoot=true;
        }
        else if(xml.name()==QStringLiteral("node"))
            ++branchCount;
        else if(xml.name()==QStringLiteral("record"))
            ++recordCount;
    }

    if(xml.hasError() || !seenRoot)
        return false;

    if(branches!=nullptr)
        *branches=branchCount;

    if(records!=nullptr)
        *records=recordCount;

    return true;
}


// Кандидаты бэкапов с проверкой чтением: только годные
QList<KnowTreeModel::XmlBackupInfo> KnowTreeModel::usableBackups(const QString &xmlFileName)
{
    QList<KnowTreeModel::XmlBackupInfo> result;

    for(int i=1; i<=3; ++i)
    {
        const QString path=xmlFileName+QStringLiteral(".bak.")+QString::number(i);

        QFileInfo info(path);

        if(!info.exists() || !info.isFile())
            continue;

        int branches=0;
        int records=0;

        if(!scanBackupFile(path, &branches, &records))
            continue;

        KnowTreeModel::XmlBackupInfo backup;
        backup.path=path;
        backup.modified=info.lastModified();
        backup.size=info.size();
        backup.branches=branches;
        backup.records=records;
        result.append(backup);
    }

    return result;
}


// Предложить восстановление из бэкапа. true если файл подложен
// и можно пробовать грузить заново
bool KnowTreeModel::tryRestoreFromBackup(const QString &xmlFileName)
{
    QList<KnowTreeModel::XmlBackupInfo> backups=usableBackups(xmlFileName);

    if(backups.isEmpty())
        return false;

    QString text;

    if(!QFile::exists(xmlFileName))
        text=tr("Knowledge base file is missing:\n%1").arg(xmlFileName);
    else
        text=tr("Knowledge base file is corrupted and cannot be loaded:\n%1").arg(xmlFileName);

    text+=tr("\nUsable backups (date, branches, records, size):\n");

    foreach(const KnowTreeModel::XmlBackupInfo &backup, backups)
    {
        text+=QStringLiteral("\n")+tr("%1 — %2 branches, %3 records, %4 MB").arg(
            backup.modified.toString(QStringLiteral("yyyy-MM-dd hh:mm")),
            QString::number(backup.branches),
            QString::number(backup.records),
            QString::number(backup.size/1048576.0, 'f', 1));
    }

    QMessageBox box(QMessageBox::Warning,
                    tr("Restore knowledge base?"),
                    text,
                    QMessageBox::NoButton,
                    nullptr);

    QMap<QAbstractButton *, QString> buttonPaths;

    foreach(const KnowTreeModel::XmlBackupInfo &backup, backups)
    {
        QPushButton *button=box.addButton(
            tr("Restore backup from %1").arg(
                backup.modified.toString(QStringLiteral("yyyy-MM-dd hh:mm"))),
            QMessageBox::AcceptRole);
        buttonPaths[static_cast<QAbstractButton *>(button)]=backup.path;
    }

    box.addButton(tr("Continue without restore"), QMessageBox::RejectRole);
    box.exec();

    QAbstractButton *clicked=box.clickedButton();

    if(clicked==nullptr || !buttonPaths.contains(clicked))
        return false;

    QFile::remove(xmlFileName);

    if(!QFile::copy(buttonPaths.value(clicked), xmlFileName))
        return false;

    QFile::setPermissions(xmlFileName, QFile::ReadUser | QFile::WriteUser);

    return true;
}

void KnowTreeModel::init(QDomDocument *domModel)
{
  // Проверка формата XML-файла
  if ( !checkFormat(domModel->documentElement().firstChildElement("format")) )
  {
    criticalError(tr("Unsupported version of the database format.\nYou need to update MyTetra."));
  }

  QMap<QString, QString> rootData;

  // Определяется одно поле в корневом объекте
  // то есть на экране будет один столбец
  rootData["id"] = "0";
  rootData["name"] = "";

  // Полная перестройка: все ранее розданные QModelIndex протухают
  // (internalPointer смотрит в удаляемые TreeItem). Счетчик позволяет
  // отложенным обработчикам (singleShot-клики) отбросить чужие индексы
  // до разыменования (fix/623: краш в paint/data по висячей таблице)
  ++m_treeGeneration;

  // RecordTableModel хранит сырой указатель внутрь TreeItem
  // (RecordTableData живет в TreeItem). Сносим до delete rootItem,
  // иначе rowCount/data читают освобожденную память и proxy
  // падает в create_mapping на мусорном rowCount (fix/624: краш
  // по ОК в настройках после свежего запуска).
  // Поиск безопасный, без find_object: на раннем старте модели
  // записей еще нет, а find_object делает exit(1) (fix/625:
  // старт 1.243.4 падал с "Can't find object recordSourceModel")
  {
    QObject *root=reinterpret_cast<QObject *>(AppContext::instance().mainWindow());
    if(root!=nullptr)
    {
      RecordTableModel *rtm=root->findChild<RecordTableModel *>("recordSourceModel");
      if(rtm!=nullptr)
        rtm->setTableData(nullptr);
    }
  }

  beginResetModel();

  // Полная перестройка дерева: кеш статистики сбрасывается.
  // Без этого reload() после правок на диске (MCP mtime-refresh)
  // отдавал бы старые цифры из getBaseStats
  invalidateStats();

  // Создание корневого Item объекта
  if (rootItem!=nullptr)
    delete rootItem;
  rootItem = new TreeItem(rootData);

  // Динамическое создание дерева из Item объектов на основе DOM модели
  setupModelData(domModel, rootItem);

  // Рекурсивные итоги с нуля: единственный полный проход,
  // дальше только инкрементальные дельты
  recountSubtreeTotals();

  endResetModel();
}

bool KnowTreeModel::checkFormat(QDomElement elementFormat)
{
  int baseVersion=0;
  int baseSubVersion=0;

  // Если DOM-элемент с версией и подверсией существует
  if( !elementFormat.isNull() )
  {
    baseVersion=elementFormat.attribute("version", "0").toInt(); // Считывается номер версии
    baseSubVersion=elementFormat.attribute("subversion", "0").toInt(); // Считывается номер подверсии
  }

  // Запоминается для внешних потребителей (диагностика).
  // Пишется до проверок: невалидный формат
  // дальше уронит загрузку через criticalError в init()
  m_baseSubVersion=baseSubVersion;

  // Читаем 1.2 и 1.3 (см. READ_MAX_SUBVERSION): favor из 1.3 едет
  // обычным атрибутом и ничему не мешает. Пишем всегда 1.2
  // (CURRENT_FORMAT_SUBVERSION), чтобы базы открывались и в classic
  // (feat/618: откат штампа 1.3, данные не трогаем)
  if(baseVersion > CURRENT_FORMAT_VERSION ||
     baseSubVersion > KnowTreeModel::READ_MAX_SUBVERSION)
    return false;

  // В настоящий момент поддерживается формат 1.2 (чтение — до 1.3)
  // В настоящий момент предполагается, что номер версии всегда 1, поэтому вся работа идет по номеру подверсии
  if(baseSubVersion<=1)
    if(updateSubVersionFrom1To2()==false) // Смена формата с 1.1 на 1.2
      return false;

  // Формат 1.3 (gee12): у записей числовой атрибут favor - порядковый
  // номер в избранном. Наша миграция - no-op: favor уже доносится
  // до сейва, а порядок живет в сайдкаре, mytetra.xml не трогаем.
  // Штамп 1.3 больше не пишем (см. выше), но читать продолжаем
  if(baseSubVersion<=2)
    if(updateSubVersionFrom2To3()==false) // Смена формата с 1.2 на 1.3
      return false;

   return true;
}

bool KnowTreeModel::updateSubVersionFrom1To2(void)
{
  // Формат 1.2 только расширяет формат 1.1 (т. е. только добавляет данные, но не исключает никакие устаревшие)
  // Поэтому ни в каких преобразующих действиях нет необходимости
  return true;
}

bool KnowTreeModel::updateSubVersionFrom2To3(void)
{
  // Формат 1.3 только добавляет необязательный атрибут favor у record
  // (порядковый номер в избранном gee12). Преобразований не требуется
  return true;
}

int KnowTreeModel::baseSubVersion(void) const
{
  return m_baseSubVersion;
}

// Поколение дерева для отбрасывания протухших индексов (fix/623)
quint64 KnowTreeModel::treeGeneration(void) const
{
  return m_treeGeneration;
}


// Приведение каталогов всех записей к заданному виду имен.
// Проход только по метаданным и диску, содержимое записей не читается
int KnowTreeModel::convertRecordDirsToMode(int targetMode,
                                           int &notFoundCount,
                                           int &lockedCount,
                                           QStringList &errors)
{
  notFoundCount=0;
  lockedCount=0;
  errors.clear();

  const QString baseDir=AppContext::instance().appConfig()->storageSection()->get_tetradir()+QStringLiteral("/base");
  const bool cryptKeyEmpty=(AppContext::instance().globalParameters()->getCryptKey().length()==0);

  QSharedPointer< QSet<QString> > allIds=getAllRecordsIdList();

  if(allIds.isNull())
  {
    errors << tr("Record tree is unavailable.");
    return 0;
  }

  int renamedCount=0;

  for(const QString &recordId : *allIds.data())
  {
    const QStringList path=getRecordPath(recordId);

    if(path.isEmpty())
      continue;

    TreeItem *branchItem=getItemById(path.last());

    if(branchItem==nullptr)
      continue;

    RecordTableData *table=branchItem->recordtableGetTableData();

    if(table==nullptr)
      continue;

    const int pos=table->getPosById(recordId);

    if(pos<0)
      continue;

    // Зашифрованная при закрытой базе: содержимое не проверить,
    // каталог без ключа лучше не трогать вообще
    if(table->getField("crypt", pos)==QStringLiteral("1") && cryptKeyEmpty)
    {
      ++lockedCount;
      continue;
    }

    const QString currentDir=table->getField("dir", pos);

    if(currentDir.isEmpty())
    {
      ++notFoundCount;
      continue;
    }

    const QString targetDir=Record::dirNameForMode(targetMode,
                                                   table->getField("id", pos),
                                                   table->getField("name", pos));

    // Уже в заданном виде: конвертировать нечего
    if(targetDir==currentDir)
      continue;

    // Каталога нет на диске: запись-сирота. Поле при этом правится
    // на целевой вид: self-heal создаст каталог с правильным именем
    // при первом обращении, сирота не висит вечно в старом виде
    if(!QDir(baseDir+QStringLiteral("/")+currentDir).exists())
    {
      ++notFoundCount;
      table->setField("dir", targetDir, pos);
      continue;
    }

    // Цель занята чужим каталогом: не затирается, ошибка
    if(QFile::exists(baseDir+QStringLiteral("/")+targetDir))
    {
      errors << tr("Name %1 is already taken, note \"%2\" skipped.").arg(targetDir).arg(table->getField("name", pos));
      continue;
    }

    if(!QDir().rename(baseDir+QStringLiteral("/")+currentDir,
                       baseDir+QStringLiteral("/")+targetDir))
    {
      errors << tr("Unable to rename directory %1 to %2.").arg(currentDir).arg(targetDir);
      continue;
    }

    table->setField("dir", targetDir, pos);

    ++renamedCount;
  }

  return renamedCount;
}

void KnowTreeModel::reload(void)
{
    this->initFromXML(m_xmlFileName);
}

void KnowTreeModel::clear()
{
    beginResetModel(); // Уведомление представления о начале полной перезагрузки модели

    // Корень сносится: ранее розданные индексы протухают (см. init)
    ++m_treeGeneration;

    // Таблица записей живет внутри TreeItem: отцепить до delete.
    // Поиск безопасный, без find_object (см. init, fix/625)
    {
      QObject *root=reinterpret_cast<QObject *>(AppContext::instance().mainWindow());
      if(root!=nullptr)
      {
        RecordTableModel *rtm=root->findChild<RecordTableModel *>("recordSourceModel");
        if(rtm!=nullptr)
          rtm->setTableData(nullptr);
      }
    }

    // Удаляется корневой элемент и все остальные зависимые
    delete rootItem;
    rootItem = nullptr;

    endResetModel(); // Уведомление представления о завершении перезагрузки модели
}

// Разбор DOM модели и преобразование ее в Item модель
void KnowTreeModel::setupModelData(QDomDocument *dommodel, TreeItem *parent)
{
  QDomElement contentRootNode=dommodel->documentElement().firstChildElement("content").firstChildElement("node");

  if(contentRootNode.isNull())
   {
    qDebug() << "Unable load xml tree, first content node not found.";
    return;
   }

  // Всего веток для прогресса: один обход DOM по памяти, дешево
  // даже на 100k+ базе. Сам разбор ниже - второй обход с построением
  m_loadTotal=dommodel->elementsByTagName(QStringLiteral("node")).count();
  m_loadDone=0;

  parseNodeElement(contentRootNode, parent);

  emit loadProgress(m_loadDone, m_loadTotal);

  return;
}

// Рекурсивный обход DOM дерева и извлечение из него узлов
void KnowTreeModel::parseNodeElement(QDomElement domElement, TreeItem *iParent)
{
  TreeItem *parent = iParent;

  // У данного Dom-элемента ищется таблица конечных записей
  // и данные заполняются в Item-таблицу конечных записей
  parent->recordtableInit(domElement);

  // Пробегаются все DOM элементы текущего уровня
  // и рекурсивно вызывается обработка подуровней
  while(!domElement.isNull())
  {
    if(domElement.tagName()=="node")
    {
      // Обнаруженый подузел прикрепляется к текущему элементу
      parent->insertChildren(parent->childCount(), 1, 1);

      /*
    QString line1,line_name,line_id;
    line1=n.tagName();
    line_name=n.attribute("name");
    line_id=n.attribute("id");
    qDebug() << "Read node " << line1 << " " << line_id<< " " << line_name;
    */

      // Определяются атрибуты узла дерева разделов
      QDomNamedNodeMap attributeMap = domElement.attributes();

      // Перебираются атрибуты узла дерева разделов
      QMap<QString, QString> nameAndValue;
      for(int i = 0; i<attributeMap.count(); ++i)
      {
        QDomNode attribute = attributeMap.item(i);

        nameAndValue[ attribute.nodeName() ]=attribute.nodeValue();
      }

      // В дерево разделов устанавливаются считанные атрибуты (сразу все значения)
      parent->child(parent->childCount()-1)->setAllFieldDirect(nameAndValue);

      // Прогресс разбора пачками: одна ветка готова
      if((++m_loadDone % 25)==0)
        emit loadProgress(m_loadDone, m_loadTotal);

      // Вызов перебора оставшегося DOM дерева с прикреплением обнаруженных объектов
      // к только что созданному элементу
      parseNodeElement(domElement.firstChildElement(), parent->child(parent->childCount()-1) );

    }
    domElement = domElement.nextSiblingElement();
  }

}

// Генерирование полного DOM дерева хранимых данных
QDomElement KnowTreeModel::exportFullModelDataToDom(TreeItem *root)
{
  QDomDocument doc;
  QDomElement elm=doc.createElement("content");

  QElapsedTimer eTimer;
  eTimer.start();

  parseTreeToDom(&doc, &elm, root);

  qDebug() << "Parse tree to DOM elapsed time: " << eTimer.elapsed() << " ms";

  // qDebug() << "In export_fullmodeldata_to_dom stop element " << xmlNodeToString(elm);

  return elm;
}

// Генерирование полного дерева хранимых данных в поток XML
void KnowTreeModel::exportFullModelDataToStreamWriter(QXmlStreamWriter *xmlWriter, TreeItem *root)
{
  xmlWriter->writeStartElement("content");

  parseTreeToStreamWriter( xmlWriter, root);

  xmlWriter->writeEndElement(); // Закрылся content
}

// Выгрузка ветки и ее подветок в отдельную директорию
// todo: Подумать, и сделать выгрузку через режим StreamWriter. Похоже, что пока что мешает расшифровка выгружаемых данных
bool KnowTreeModel::exportBranchToDirectory(TreeItem *startItem, QString exportDir)
{
  // Полный путь до создаваемого файла с деревом
  QString mytetraXmlFile=exportDir+"/mytetra.xml";

  // -----------------------------
  // Подготовка корневого элемента
  // -----------------------------

  // Создается временный корневой Item, содержащий startItem (такова особенность методов KnowTreeModel)
  QMap<QString, QString> rootData;
  rootData["id"]="0";
  rootData["name"]="";
  TreeItem *tempRootItem = new TreeItem(rootData);

  // Стартовый подузел размещается во временном корневом элементе
  tempRootItem->addChildrenItem(startItem);

  // -------------------------------------
  // Подготовка выгружаемого DOM-документа
  // -------------------------------------

  // Коструирование DOM документа для записи в файл
  QDomDocument doc=createStandartDocument();

  // Создание корневого элемента
  QDomElement rootElement=createStandartRootElement(doc);

  // Получение полного DOM дерева хранимых данных
  QDomElement elmDomTree=exportFullModelDataToDom(tempRootItem);

  // Добавление полного дерева DOM хранимых данных к корневому элементу
  rootElement.appendChild(elmDomTree);

  // Добавление корневого элемента в DOM документ
  doc.appendChild(rootElement);

  // Выгрузка всех связанных данных с расшифровкой (если это необходимо)
  // и одновременная расшифровка всех атрибутов (если это необходимо)
  if(!exportRelatedDataAndDecryptIfNeed(doc, exportDir))
  {
    tempRootItem->setDetached(true);
    delete tempRootItem;
    return false;
  }

  // Запись DOM данных в файл
  QFile wfile(mytetraXmlFile);
  if (!wfile.open(QIODevice::WriteOnly | QIODevice::Text))
  {
    showMessageBox(tr("The exporting file %1 is not writable.").arg(mytetraXmlFile));
    tempRootItem->setDetached(true);
    delete tempRootItem;
    return false;
  }
  QTextStream out(&wfile);
  out.setCodec("UTF-8");
  out << doc.toString();

  // Удаление временного корневого элемента
  tempRootItem->setDetached(true); // Временный корневой элемент помечается как оторванный, чтобы не удалялись подчиненные элементы, используемые в основной программе
  delete tempRootItem; // Удаляется корневой элемент

  return true;
}

bool KnowTreeModel::exportRelatedDataAndDecryptIfNeed(QDomDocument &doc, QString exportDir)
{
  QDomElement contentRootNode=doc.documentElement().firstChildElement("content").firstChildElement("node");

  return exportRelatedDataAndDecryptIfNeedRecurse(contentRootNode, exportDir);
}

// Выгрузка в директорию выгрузки связанных с записью данных + расшифровка переданного элемента
// Связанные с записью данные это:
// - файл с текстом самой записи
// - файлы картинок
// - прикрепленные к записи файлы
// все эти данные выгружаются в поддиректорию, записанную в атрибуте dir
// Возвращает false, если копирование данных не удалось
bool KnowTreeModel::exportRelatedDataAndDecryptIfNeedRecurse(QDomElement &element, QString exportDir)
{
  QStringList cryptFieldNames;

  // Если это ветка
  if(element.nodeName()=="node")
    cryptFieldNames=FixedParameters::itemFieldCryptedList;

  // Если это запись
  if(element.nodeName()=="record")
    cryptFieldNames=FixedParameters::recordFieldCryptedList;

  // Расшифровка атрибутов
  foreach(QString cryptFieldName, cryptFieldNames)
    if(element.attribute("crypt")=="1")
      if(element.hasAttribute(cryptFieldName))
      {
        const QString cipherText=element.attribute(cryptFieldName);
        const QString plainText=CryptService::decryptString(AppContext::instance().globalParameters()->getCryptKey(), cipherText);

        // Аутентифицированный блоб без открытого текста: неверный
        // ключ или порча. В обменник нельзя писать пустоту
        if(plainText.isEmpty() &&
           QByteArray::fromBase64(cipherText.toLatin1()).startsWith(MTENC1_MAGIC))
        {
          showMessageBox(tr("Export error: unable to decrypt field %1.").arg(cryptFieldName));
          return false;
        }

        element.setAttribute(cryptFieldName, plainText);
      }

   // Если это запись, надо скопировать связанные данные (с расшифровкой, если это необходимо)
   if(element.nodeName()=="record")
   {
     const QString recordDirName=element.attribute("dir");
     const QString recordFileName=element.attribute("file");

     // dir/file приходят из XML базы. Даже если база когда-то была
     // импортирована старым кодом, путь не должен выводить за base:
     // иначе выгрузка скопирует в обменник произвольные файлы
     if(!isSafeImportFileName(recordDirName))
     {
       showMessageBox(tr("Export error: incorrect record directory name \"%1\".").arg(recordDirName));
       return false;
     }

     if(!isSafeImportFileName(recordFileName))
     {
       showMessageBox(tr("Export error: incorrect record file name \"%1\".").arg(recordFileName));
       return false;
     }

     QString fromDir=AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base/"+recordDirName;
     QString toDir=exportDir+"/base/"+recordDirName;

     // Создание директории
     if( !QDir().mkpath(toDir) )
     {
       showMessageBox(tr("Export error: unable to create directory %1.").arg(toDir));
       return false;
     }

     // Копирование всех файлов из директории записи в директорию экспортируемой записи.
      // Результат проверяется: молчаливый пропуск копирования приводил к экспорту
      // со ссылками на несуществующие файлы
      if(!DiskHelper::copyDirectory(fromDir, toDir))
      {
        showMessageBox(tr("Export error: unable to copy record data from %1 to %2.").arg(fromDir).arg(toDir));
        return false;
      }

     // Расшифровка файлов
     if(element.attribute("crypt")=="1")
     {
       // Расшифровка текста записи
       CryptService::decryptFile(AppContext::instance().globalParameters()->getCryptKey(), toDir+"/"+recordFileName);

       // Расшифровка приаттаченных файлов
       QDomNodeList list=element.elementsByTagName("file");
       for(int i=0; i<list.count(); i++) // Цикл foreach в Qt до сих пор не работает с QDomNodeList
       {
         QDomElement fileElement=list.at(i).toElement();

         if(fileElement.hasAttribute("crypt") && fileElement.attribute("crypt")=="1")
         {
           // Данные внутри DOM-объекта расшифровываются
           Attach::decryptDomElement(fileElement);

           // На диске расшифровываются только аттачи с типом file
           if(fileElement.attribute("type")=="file")
           {
             // Выясняются кандидаты внутрисистемного имени прикрепленного файла.
             // Пробуются все схемы имен: база могла быть сконвертирована
             // наполовину или открыта с другой настройкой режима имен
             QStringList candidateNames=Attach::candidateFileNames( fileElement.attribute("type"),
                                                                    fileElement.attribute("id"),
                                                                    fileElement.attribute("fileName") );

             // Файл на диске расшифровывается
             foreach(QString candidateFileName, candidateNames)
               if(isSafeImportFileName(candidateFileName) &&
                  QFile::exists(toDir+"/"+candidateFileName))
               {
                 CryptService::decryptFile(AppContext::instance().globalParameters()->getCryptKey(), toDir+"/"+candidateFileName);
                 break;
               }
           }
         }
       }
     }
   }

  // Здесь считается, что все данные расшифрованы
  if(element.hasAttribute("crypt"))
    element.setAttribute("crypt", "0");

  // Рекурсивный вызов дочерних элементов
  QDomNodeList childList=element.childNodes();
  for(int i=0; i<childList.count(); i++)
    if(childList.at(i).isElement())
    {
      QDomElement childElement=childList.at(i).toElement();
      if(!exportRelatedDataAndDecryptIfNeedRecurse( childElement, exportDir))
        return false;
    }

  return true;
}

// Импорт ветки из указанной дирекотрии
// Метод возвращает ID новой созданной при импорте ветки или пустую строку, если импорт не произошел
QString KnowTreeModel::importBranchFromDirectory(TreeItem *startItem, QString importDir)
{
  QString importXmlFileName=importDir+"/mytetra.xml";

  // Проверяется наличие mytetra.xml и возможность его чтения
  QFileInfo importXmlFileInfo( importXmlFileName );
  if(!importXmlFileInfo.isReadable())
  {
    showMessageBox(tr("Import error: unable to read the XML file %1.").arg(importXmlFileName));
    return "";
  }

  // Загрузка XML файла и преобразование его в DOM модель
  XmlTree xmlt;
  if(!xmlt.load( importXmlFileName ))
    return "";

  // Создаются таблицы перекодировки идентификаторов веток, записей, имен директорий
  // Если в импортируемых данных есть ID ветки или записи, который уже есть в основной базе,
  // он должен быть заменен при экспорте на новый уникальный ID
  QMap<QString, QString> idNodeTranslate   =getAttributeTranslateTable( *(xmlt.getDomModel()), "node", "id");
  QMap<QString, QString> idRecordTranslate =getAttributeTranslateTable( *(xmlt.getDomModel()), "record", "id");
  QMap<QString, QString> dirRecordTranslate=getAttributeTranslateTable( *(xmlt.getDomModel()), "record", "dir");

  qDebug() << "Map of dirRecordTranslate: " << dirRecordTranslate;

  // Копирование каталогов с записями. При необходимости каталоги получают новые имена согласно переданной таблице трансляции
  if( !copyImportRecordDirectories( *(xmlt.getDomModel()), importDir, idRecordTranslate, dirRecordTranslate ) )
    return "";

  // Преобразование DOM-документа путем замены всех необходимых идентификаторов и названий каталогов
  translateImportDomData( *(xmlt.getDomModel()), "node", "id", idNodeTranslate);
  translateImportDomData( *(xmlt.getDomModel()), "record", "id", idRecordTranslate);
  translateImportDomData( *(xmlt.getDomModel()), "record", "dir", dirRecordTranslate);

  // Ввозимые записи избранными не становятся: чужой favor (gee12) -
  // это чужой порядок в чужой базе, у нас каноном сайдкар. Иначе
  // ввоз продублировал бы занятые номера и подсветил чужие записи
  QDomNodeList importRecords=xmlt.getDomModel()->elementsByTagName("record");
  for(int i=0; i<importRecords.count(); ++i)
    importRecords.at(i).toElement().removeAttribute("favor");

  // Динамическое создание ветки основной базы дерева на основе DOM-данных
  beginResetModel();
  setupModelData( xmlt.getDomModel(), startItem);
  endResetModel();

  // setupModelData добавил узлы мимо кешей: индекс, статистика и итоги
  // подветок протухли. Без сброса getItemById ниже ищет в устаревшем
  // m_branchItems и возвращает nullptr -> SIGSEGV (см. fix/538)
  m_idIndexDirty=true;
  invalidateStats();
  recountSubtreeTotals();

  // Выясняется идентификатор только что импортированной ветки
  QString importItemId="";
  QDomNodeList nodeList=xmlt.getDomModel()->elementsByTagName("node");
  if(nodeList.count()>0)
    importItemId=nodeList.at(0).toElement().attribute("id");

  // Если импорт шел в зашифрованную ветку, данные зашифровываются
  if(startItem->getField("crypt")=="1")
  {
    TreeItem *importItem=getItemById( importItemId );

    if(importItem==nullptr)
    {
      showMessageBox(tr("Import error: imported branch was not found after reload."));
      return "";
    }

    importItem->switchToEncrypt(); // Шифрация импортируемой ветки и всех подветок
  }

  // После завершения экспорта дерево знаний записывается
  save();

  // Возвращается идентификатор только что импортированной ветки
  return importItemId;
}

// Копирование директорий импортируемой ветки в основную базу
bool KnowTreeModel::copyImportRecordDirectories( QDomDocument &doc,
                                                 QString importDir,
                                                 QMap<QString, QString> idRecordTranslate,
                                                 QMap<QString, QString> dirRecordTranslate )
{
  QMap<QString, QString> translateTable;
  QDomNodeList nodeList=doc.elementsByTagName("record");
  for(int i=0; i<nodeList.count(); ++i)
  {
    QString shortFromDir=nodeList.at(i).toElement().attribute("dir");
    QString shortToDir=shortFromDir;

    // Имена директорий из чужого файла импорта недоверенные и проверяются
    // до построения путей, иначе возможна запись за пределами базы знаний
    if(!isSafeImportFileName(shortFromDir))
    {
      showMessageBox(tr("Import error: incorrect record directory name \"%1\".").arg(shortFromDir));
      return false;
    }

    // Имя файла записи тоже недоверенное и проверяется до построения пути
    QString shortFileName=nodeList.at(i).toElement().attribute("file");
    if(!isSafeImportFileName(shortFileName))
    {
      showMessageBox(tr("Import error: incorrect record file name \"%1\".").arg(shortFileName));
      return false;
    }

    // Если запись содержит нормальный атрибут dir
    if(shortFromDir.length()>0)
    {
      // Если в основной базе есть такая же директория записи
      if(dirRecordTranslate.contains(shortFromDir))
        shortToDir=dirRecordTranslate[shortFromDir]; // Директория назначения изменяется согласно таблице кодировки

      QString fullFromDir=importDir+"/base/"+shortFromDir;
      QString fullToDir=AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base/"+shortToDir;

      // Каталог-источник может быть симлинком на /etc или на домашний
      // каталог: копирование утащило бы чужие файлы в базу. Проверяется
      // канонический путь, а не только имя из XML
      const QString importBase=QFileInfo(importDir).canonicalFilePath();
      const QString fromCanonical=QFileInfo(fullFromDir).canonicalFilePath();

      if(importBase.isEmpty() || fromCanonical.isEmpty() ||
         !fromCanonical.startsWith(importBase+QLatin1Char('/')))
      {
        showMessageBox(tr("Import error: record directory \"%1\" escapes the exchange directory.").arg(shortFromDir));
        return false;
      }

      // Приемник тоже обязан остаться внутри base текущей базы
      const QString targetBase=QDir::cleanPath(AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base");
      const QString targetDir=QDir::cleanPath(fullToDir);

      if(!targetDir.startsWith(targetBase+QLatin1Char('/')))
      {
        showMessageBox(tr("Import error: destination directory escapes the database."));
        return false;
      }

      // Создание директории в основной базе
      if( !QDir().mkpath(targetDir) )
      {
        showMessageBox(tr("Import error: unable to create directory %1.").arg(targetDir));
        return false;
      }

      // Копирование всех файлов из директории импортируемой записи в директорию записи основной базы.
      // Результат проверяется, иначе импорт фиксировался бы в базе со ссылками
      // на нескопированные тексты, картинки и аттачи
      if(!DiskHelper::copyDirectory(fullFromDir, targetDir))
      {
        showMessageBox(tr("Import error: unable to copy record data from %1 to %2.").arg(fullFromDir).arg(targetDir));
        return false;
      }

      // В файле записи меняются внутренние ссылки формата "mytetra:" в случае, если импортируемые записи получили новые идентификаторы
      QString recordFileName=targetDir+"/"+shortFileName;
      Record::replaceInternalReferenceByTranslateTable(recordFileName, idRecordTranslate);
    }
    else
    {
      showMessageBox(tr("Find record id=\"%1\" without dir attribute").arg( nodeList.at(i).toElement().attribute("id") ) );
      return false;
    }
  }

  return true;
}

void KnowTreeModel::translateImportDomData( QDomDocument &doc ,
                                            QString elementName,
                                            QString elementAttribute,
                                            QMap<QString, QString> translateTable )
{
  QDomNodeList nodeList=doc.elementsByTagName( elementName );
  for(int i=0; i<nodeList.count(); ++i)
  {
    QDomElement element=nodeList.at(i).toElement();

    QString attributeValue=element.attribute(elementAttribute);
    if(attributeValue.length()>0)
      if(translateTable.contains(attributeValue))
        element.setAttribute(elementAttribute, translateTable[attributeValue]);
  }
}

// Находятся совпадающие ID в импортируемых данных и в основной базе для веток
QMap<QString, QString> KnowTreeModel::getAttributeTranslateTable(QDomDocument &doc,
                                                                 QString elementName,
                                                                 QString attributeName)
{
  QMap<QString, QString> translateTable;

  QDomNodeList nodeList=doc.elementsByTagName( elementName );
  for(int i=0; i<nodeList.count(); ++i)
  {
    QString attribute=nodeList.at(i).toElement().attribute( attributeName );
    if(attribute.length()>0)
    {
      bool isAppend=false;

      // Если проверяется ID ветки
      if(elementName=="node" && attributeName=="id")
        if(isItemIdExists(attribute)) // Если в основной базе есть ветка с таким же ID
          isAppend=true;

      // Если проверяется ID записи
      if(elementName=="record" && attributeName=="id")
        if(isRecordIdExists(attribute)) // Если в основной базе есть запись с таким же ID
          isAppend=true;

      // Если проверяется директория записи
      if(elementName=="record" && attributeName=="dir")
        if(isRecordDirExists(attribute)) // Если в основной базе есть запись с такой же директорией
          isAppend=true;

      if(isAppend)
      {
        translateTable[attribute]=getUniqueId();
        continue;
      }
    }
  }

  return translateTable;
}

// Рекурсивное преобразование Item-элементов в Dom дерево
void KnowTreeModel::parseTreeToDom(QDomDocument *doc, QDomElement *xmlData, TreeItem *currItem)
{

 // Если в ветке присутсвует таблица конечных записей
 // В первую очередь добавляется она
 if(currItem->recordtableGetRowCount() > 0)
  {
   // Обработка таблицы конечных записей

   // Получение Dom дерева таблицы конечных записей
   // В метод передается QDomDocument, на основе кторого будут создаваться элементы
   QDomElement recordTableDom=currItem->recordtableExportDataToDom( doc );

   // Dom дерево таблицы конечных записей добавляется
   // как подчиненный элемент к текущему элементу
   if(!recordTableDom.isNull())
    xmlData->appendChild(recordTableDom.cloneNode());
  }

 // Обработка каждой подчиненной ветки
 for(int i=0; i<currItem->childCount(); i++)
  {
   // Временный элемент, куда будет внесена текущая перебираемая ветка
   QDomElement  tempElement = doc->createElement("node");

   // Получение всех полей для данной ветки
   QMap<QString, QString> fields=currItem->child(i)->getAllFieldsDirect();

   // Перебираются поля элемента ветки
   QMapIterator<QString, QString> fields_iterator(fields);
   while (fields_iterator.hasNext())
    {
     fields_iterator.next();

     // Установка для временного элемента значения перебираемого поля как атрибута
     tempElement.setAttribute(fields_iterator.key(), fields_iterator.value());
    }

   // Добавление временного элемента к основному документу
   xmlData->appendChild(tempElement);

   // qDebug() << "In parsetreetodom() current construct doc " << xmlNodeToString(*xmldata);

   // Рекурсивная обработка
   QDomElement workElement=xmlData->lastChildElement();
   parseTreeToDom(doc, &workElement, currItem->child(i) );
  }

}

// Рекурсивное преобразование Item-элементов в поток XML-элементов
void KnowTreeModel::parseTreeToStreamWriter( QXmlStreamWriter *xmlWriter, TreeItem *currItem)
{
  // Если в ветке присутсвует таблица конечных записей
  // В первую очередь добавляется она
  if(currItem->recordtableGetRowCount() > 0)
   currItem->recordtableExportDataToStreamWriter( xmlWriter );

  // Обработка каждой подчиненной ветки
  for(int i=0; i<currItem->childCount(); i++)
   {
    xmlWriter->writeStartElement("node");

    // Получение всех полей для данной ветки
    QMap<QString, QString> fields=currItem->child(i)->getAllFieldsDirect();

    // Перебираются поля элемента ветки
    QMapIterator<QString, QString> fields_iterator(fields);
    while (fields_iterator.hasNext())
     {
      fields_iterator.next();

      // Поля сохраняются как атрибуты элемента
      xmlWriter->writeAttribute(fields_iterator.key(), fields_iterator.value());
     }

    // Рекурсивная обработка вложенных узлов (веток)
    parseTreeToStreamWriter(xmlWriter, currItem->child(i) );

    xmlWriter->writeEndElement(); // Закрылся node
   }
}

// Запись всех данных в XML файл
void KnowTreeModel::save()
{
  // Если имя файла не было проинициализировано
  if(m_xmlFileName=="")
    criticalError("In KnowTreeModel can't set file name for XML file");

  // Запись ведется через QSaveFile: данные сначала пишутся во временный файл,
  // и только после успешной записи он атомарно переименовывается в рабочий.
  // Старый mytetra.xml остается на месте до успешного коммита, поэтому сбой,
  // падение или нехватка диска больше не оставляют базу знаний без файла дерева.
  // Копия предыдущего файла в корзину при каждом сохранении больше не создается
  QSaveFile writeFile(m_xmlFileName);
  if(!writeFile.open(QIODevice::WriteOnly)) // | QIODevice::Text
    criticalError("Cant open file "+m_xmlFileName+" for write.");

  // Новому файлу сразу выставляются приватные права, чтобы данные базы
  // не оказались читаемыми посторонними между созданием и переименованием
  writeFile.setPermissions(QFile::ReadUser | QFile::WriteUser);

  // Создание объекта потоковой генерации XML-данных в файл
  QXmlStreamWriter xmlWriter(&writeFile);
  xmlWriter.setCodec("UTF-8");
  xmlWriter.setAutoFormatting(true);
  xmlWriter.setAutoFormattingIndent(1);

  // Начало документа
  xmlWriter.writeStartDocument();

  // Doctype заголовок
  xmlWriter.writeDTD("<!DOCTYPE mytetradoc>"); // Пишется в явном виде

  // Начало корневого элемента
  xmlWriter.writeStartElement("root");

  // Элемент версии данных
  xmlWriter.writeStartElement("format");
  xmlWriter.writeAttribute("version", QString::number( CURRENT_FORMAT_VERSION ));
  xmlWriter.writeAttribute("subversion", QString::number(CURRENT_FORMAT_SUBVERSION));
  xmlWriter.writeEndElement();

  exportFullModelDataToStreamWriter( &xmlWriter, rootItem );

  // Завершение корневого элемента
  xmlWriter.writeEndElement();

  // Завершение документа
  xmlWriter.writeEndDocument();

  // Проверка ошибок записи до коммита: поврежденный временный файл
  // просто отбрасывается, рабочий файл не затрагивается
  if(xmlWriter.hasError())
  {
    writeFile.cancelWriting();
    criticalError("Cant write data to file "+m_xmlFileName);
  }

  // Атомарная замена рабочего файла записанным
  if(!writeFile.commit())
    criticalError("Cant commit file "+m_xmlFileName);

  m_lastSaveDateTime=QDateTime::currentDateTime();
}

QDateTime KnowTreeModel::getLastSaveDateTime()
{
  return m_lastSaveDateTime;
}

QDateTime KnowTreeModel::getLastLoadDateTime()
{
  return m_lastLoadDateTime;
}

QDomDocument KnowTreeModel::createStandartDocument()
{
  QDomDocument doc("mytetradoc");

  // Установка заголовка
  doc.appendChild(doc.createProcessingInstruction("xml", "version=\"1.0\" encoding=\"UTF-8\""));

  return doc;
}

QDomElement KnowTreeModel::createStandartRootElement(QDomDocument &doc)
{
  // Создание корневого элемента
  QDomElement rootElement=doc.createElement("root");

  // Добавление формата версии к корневому элементу
  QDomElement format=doc.createElement("format");
  format.setAttribute("version",CURRENT_FORMAT_VERSION);
  format.setAttribute("subversion",CURRENT_FORMAT_SUBVERSION);
  rootElement.appendChild(format);

  return rootElement;
}

// Добавление новой подветки к указанной ветке
void KnowTreeModel::addNewChildBranch(const QModelIndex &index, QMap<QString, QString> branchFields)
{
  // Получение ссылки на Item элемент по QModelIndex
  TreeItem *parent=getItem(index);

  beginInsertRows(index, parent->childCount(), parent->childCount());
  addNewBranch(parent, branchFields);
  endInsertRows();
}

// Добавление новой ветки после указанной ветки
void KnowTreeModel::addNewSiblingBranch(const QModelIndex &index, QMap<QString, QString> branchFields)
{
  // Получение ссылки на родительский Item элемент по QModelIndex
  TreeItem *current=getItem(index);
  TreeItem *parent=current->parent();

  beginInsertRows(index.parent(), parent->childCount(), parent->childCount());
  addNewBranch(parent, branchFields);
  endInsertRows();
}

// Добавление новой подветки к Item элементу
void KnowTreeModel::addNewBranch(TreeItem *parent, QMap<QString, QString> branchFields,
                                bool skipAutoEncrypt)
{
  // Прикрепляется пустой подузел в конец списка подчиненных элементов
  parent->addChildrenEmpty();

  // Определяется ссылка на только что созданную ветку
  TreeItem *newBranch=parent->child(parent->childCount()-1);

  // Обязательно должны быть установлены поля id и name
  if(!branchFields.contains("id"))
    criticalError("In KnowTreeModel::addNewBranch() cant setted ID field");
  if(!branchFields.contains("name"))
    criticalError("In KnowTreeModel::addNewBranch() cant setted name field");

  // Перебираются поля новой ветки и их значения
  foreach(QString fieldName, branchFields.keys())
  {
    // Ветка будет обычной или шифрованной в зависимости от типа ветки, куда она вставляется, это определяется дальше по коду
    if(fieldName=="crypt")
      continue;

    // Добавляются только поля, разрешенные для ветки. Вспомогательные поля отбрасываются
    if(!FixedParameters::itemFieldAvailableList.contains(fieldName))
      continue;

    QString value=branchFields.value(fieldName);
    newBranch->setField(fieldName, value); // Новой ветке устанавливается поле и значение поля
  }

  // Инициализируется таблица конечных записей
  newBranch->recordtableGetTableData()->init(newBranch, QDomElement());

  // Определяется, является ли родительская ветка зашифрованной
  // skipAutoEncrypt: синк кладёт готовый шифртекст как есть (см. выше)
  if(!skipAutoEncrypt && parent->getField("crypt")=="1")
  {
    // Новая ветка превращается в зашифрованную
    newBranch->switchToEncrypt();
  }

  // Синк-сайдкар: новая ветка (после всех преобразований, хеш финальный).
  // parentId в формате провода: "" для корневого уровня
  const QString newParentId=parent->getField(QStringLiteral("id"));
  SyncSidecar::touchBranch(newBranch->getField(QStringLiteral("id")),
                           newBranch->getAllFieldsDirect(),
                           (newParentId==QStringLiteral("0"))
                           ? QString() : newParentId);

  // Новая ветка: id-индекс в пересборку
  m_idIndexDirty=true;
}

// Добавление новой подветки к указанной ветке из буфера обмена
QString KnowTreeModel::pasteNewChildBranch(const QModelIndex &index, ClipboardBranch *subbranch)
{
  QString pasted_branch_id;

  // Получение ссылки на Item элемент по QModelIndex
  TreeItem *parent=getItem(index);

  beginInsertRows(index, parent->childCount(), parent->childCount());
  pasted_branch_id=pasteSubbranch(parent, (ClipboardBranch *)subbranch);
  endInsertRows();

  return pasted_branch_id;
}

QString KnowTreeModel::pasteNewSiblingBranch(const QModelIndex &index, ClipboardBranch *subbranch)
{
  QString pasted_branch_id;

  // Получение ссылки на родительский Item элемент по QModelIndex
  TreeItem *current=getItem(index);
  TreeItem *parent=current->parent();

  beginInsertRows(index.parent(), parent->childCount(), parent->childCount());
  pasted_branch_id=pasteSubbranch(parent, (ClipboardBranch *)subbranch);
  endInsertRows();

  return pasted_branch_id;
}

// Перемещение ветки вверх
QModelIndex KnowTreeModel::moveUpBranch(const QModelIndex &index)
{
  return moveUpDownBranch(index,1);
}

// Перемещение ветки вниз
QModelIndex KnowTreeModel::moveDownBranch(const QModelIndex &index)
{
  return moveUpDownBranch(index,-1);
}

// Перемещение ветки вверх или вниз
QModelIndex KnowTreeModel::moveUpDownBranch(const QModelIndex &index,int direction)
{
  // Получение QModelIndex расположенного над или под элементом index
  QModelIndex swap_index=index.sibling(index.row()-direction,0);

  // Проверяется допустимость индекса элемента, куда будет сделано перемещение
  if(!swap_index.isValid())
    return QModelIndex(); // Возвращается пустой указатель

  // Запоминаются параметры для абсолютного позиционирования засветки
  // после перемещения ветки
  int         swpidx_row=swap_index.row();
  int         swpidx_column=swap_index.column();
  QModelIndex swpidx_parent=swap_index.parent();

  // Получение ссылки на Item элемент по QModelIndex
  TreeItem *current=getItem(index);

  // Перемещается ветка
  emit layoutAboutToBeChanged();

  bool moveok;
  if(direction==1) moveok=current->moveUp();  // Перемещение в Item представлении
  else             moveok=current->moveDn();

  if(moveok)
  {
    changePersistentIndex(swap_index,index);
    changePersistentIndex(index,swap_index);
  }

  emit layoutChanged();

  // Возвращается указатель на перемещенную ветку
  if(moveok) return this->index(swpidx_row, swpidx_column, swpidx_parent);
  else return QModelIndex(); // Возвращается пустой указатель
}

// Перемещение ветки к другой ветке с сохранением идентификатора.
// В отличие от копирования со вставкой здесь не генерируются новые ID
// и не копируются файлы записей, перемещается сам элемент дерева
bool KnowTreeModel::moveBranch(const QString &sourceId, const QString &targetId, bool asChild)
{
    TreeItem *source=getItemById(sourceId);
    TreeItem *target=getItemById(targetId);

    if(source==nullptr || target==nullptr || source==target || source==rootItem)
      return false;

    // Цель внутри источника: перемещение создало бы зацикливание дерева
    QStringList sourcePath=source->getPath();
    QStringList targetPath=target->getPath();
    if(targetPath.size()>=sourcePath.size() &&
       targetPath.mid(0, sourcePath.size())==sourcePath)
      return false;

    TreeItem *oldParent=source->parent();
    if(oldParent==nullptr)
      return false;

    // Новый родитель и позиция: подветка - в конец детей цели,
    // соседняя - сразу после цели
    TreeItem *newParent;
    int newRow;
    if(asChild)
    {
      newParent=target;
      newRow=target->childCount();
    }
    else
    {
      newParent=target->parent();
      if(newParent==nullptr)
        newParent=rootItem;
      newRow=target->childNumber()+1;
    }

    // Инвариант шифрования (fix/538): открытая ветка внутри шифрованной
    // и наоборот молча ломали reEncrypt и светили открытый текст.
    // Эффективный шифр - флаг по цепочке вверх (у промежуточных узлов
    // флаг мог остаться "0" после старых переносов)
    auto effectiveCrypt=[](TreeItem *item) {
      for(TreeItem *cur=item; cur!=nullptr; cur=cur->parent())
        if(cur->getField("crypt")=="1")
          return true;
      return false;
    };

    const bool sourceCrypt=effectiveCrypt(source);
    const bool destCrypt=effectiveCrypt(newParent);

    // Смешанный перенос запрещен: требуется явное шифрование/расшифровка
    if(sourceCrypt!=destCrypt)
      return false;

    // Перенос внутри шифра без ключа запрещен: switchToEncrypt/Decrypt
    // и последующие saveText упали бы в criticalError
    if((sourceCrypt || destCrypt) &&
       AppContext::instance().globalParameters()->getCryptKey().length()==0)
      return false;

    int oldRow=source->childNumber();

    // Поправка при перемещении внутри одного родителя вниз:
    // удаление элемента сдвигает последующие позиции
    int insertRow=newRow;
    if(oldParent==newParent && oldRow<newRow)
      insertRow--;

    // Оповещение вида как при перемещении вверх/вниз: вид сам обновит
    // отображение и постоянные индексы
    emit layoutAboutToBeChanged();
    bool moveok=oldParent->moveChildTo(oldRow, newParent, insertRow);
    emit layoutChanged();

    if(moveok)
    {
        // Итог переехавшей подветки не меняется, а цепочки
        // старого и нового родителей пересчитываются. Внутри
        // одного родителя -k и +k схлопываются в ноль
        const int moved=source->subtreeRecordCount();
        oldParent->addSubtreeDelta(-moved);
        newParent->addSubtreeDelta(moved);

        // Пути веток сменились: id-индекс в пересборку
        m_idIndexDirty=true;

        // Синк-сайдкар: parentId входит в хеш ветки — переезд должен
        // ехать с актуальным mtime, иначе старый пир перебьёт перенос
        const QString newParentId=(newParent==rootItem || newParent==nullptr)
            ? QString()
            : newParent->getField(QStringLiteral("id"));
        SyncSidecar::touchBranch(sourceId, source->getAllFieldsDirect(),
                                 (newParentId==QStringLiteral("0"))
                                 ? QString() : newParentId);
    }

    return moveok;
}

// Данные для вида. Вырезанная ветка красится приглушенным цветом,
// остальное отдается базовой реализации
QVariant KnowTreeModel::data(const QModelIndex &index, int role) const
{
    if(role==Qt::ForegroundRole && !cutBranchIdValue.isEmpty())
    {
      TreeItem *item=getItem(index);

      if(item!=nullptr && item->getField("id")==cutBranchIdValue)
      {
        // Цвет отключенного текста текущей темы: семантика "вырезано",
        // видно и в светлой и в темной теме
        return QApplication::palette().color(QPalette::Disabled, QPalette::Text);
      }
    }

    return TreeModel::data(index, role);
}

QString KnowTreeModel::cutBranchId(void) const
{
    return cutBranchIdValue;
}

void KnowTreeModel::setCutBranchId(const QString &id)
{
    if(cutBranchIdValue==id)
      return;

    QModelIndex oldIndex=getIndexByItem(getItemById(cutBranchIdValue));

    cutBranchIdValue=id;

    // Вид перерисовывает бывшую и новую вырезанные ветки
    if(oldIndex.isValid())
      emit dataChanged(oldIndex, oldIndex);

    QModelIndex newIndex=getIndexByItem(getItemById(cutBranchIdValue));

    if(newIndex.isValid())
      emit dataChanged(newIndex, newIndex);
}

void KnowTreeModel::clearCutBranchId(void)
{
    if(cutBranchIdValue.isEmpty())
      return;

    QModelIndex oldIndex=getIndexByItem(getItemById(cutBranchIdValue));

    cutBranchIdValue.clear();

    if(oldIndex.isValid())
      emit dataChanged(oldIndex, oldIndex);
}

// Получение индекса подчиненного элемента с указанным номером
// Нумерация элементов считается что идет с нуля
QModelIndex KnowTreeModel::indexChildren(const QModelIndex &parent, int n) const
{
  // Проверяется, передан ли правильный QModelIndex
  // Если он неправильный, возвращается пустой индекс
  if(!parent.isValid())
  {
    qDebug() << "In indexChildren() unavailable model index";
    return QModelIndex();
  }

  // Выясняется указатель на основной Item элемент
  TreeItem *item = getItem(parent);

  // Если у основного Item элемента запрашивается индекс
  // несуществующего подэлемента, возвращается пустой индекс
  if( n<0 || n>( (int)(item->childCount())-1) )
  {
    qDebug() << "In indexChildren() unavailable children number";
    return QModelIndex();
  }
  
  // Выясняется указатель на подчиненный Item элемент
  TreeItem *childitem = item->child(n);

  // Если указатель на подчиненный Item элемент непустой
  if(childitem)
  {
    // return createIndex(0, 0, childitem); // Индекс подчиненного элемента
    // return createIndex(n, 0, parent.internalPointer());

    return index(n,0,parent);
  }
  else
  {
    qDebug() << "In indexChildren() empty child element";
    return QModelIndex(); // Возвращается пустой индекс
  }
}

// Получение QModelIndex по известному TreeItem
QModelIndex KnowTreeModel::getIndexByItem(TreeItem *item)
{
  // Данный метод используется только функциями видов, поэтому скорость от него не требуется, можно вводить любые проверки
  if(item)
  {
    if(item!=rootItem)
    {
      int itemrow=item->childNumber();
      return this->createIndex(itemrow, 0, item);
    }
    else
      return QModelIndex(); // Индекс для корня
  }
  else
  {
    return QModelIndex(); // Возвращается некорректный индекс модели
  }
}

// Возвращает общее количество записей, хранимых в дереве
int KnowTreeModel::getAllRecordCount(void)
{
  int count=0;

  getAllRecordCountRecurse(rootItem, count);

  return count;
}

// Все записи одним нерекурсивным обходом: тот же порядок что
// в ensureStats (родитель, затем дети по порядку)
QList<KnowTreeModel::RecordFileRef> KnowTreeModel::getAllRecordFileRefs(void)
{
  QList<RecordFileRef> refs;

  QList<TreeItem *> stack;
  stack << rootItem;

  while(!stack.isEmpty())
  {
    TreeItem *item=stack.takeLast();

    if(item==nullptr)
      continue;

    RecordTableData *recordTable=item->recordtableGetTableData();

    if(recordTable!=nullptr)
    {
      for(unsigned i=0; i<recordTable->size(); ++i)
      {
        Record *record=recordTable->getRecord(i);

        if(record==nullptr)
          continue;

        RecordFileRef ref;
        ref.id=record->getField(QStringLiteral("id"));
        ref.dir=record->getField(QStringLiteral("dir"));
        ref.file=record->getField(QStringLiteral("file"));
        refs.append(ref);
      }
    }

    for(int i=item->childCount()-1; i>=0; --i)
      stack << item->child(i);
  }

  return refs;
}

// Возвращает общее количество веток в дереве (невидимый корень не считается)
int KnowTreeModel::getBranchCount(void) const
{
  return getBranchCountRecurse(rootItem);
}

int KnowTreeModel::getBranchCountRecurse(const TreeItem *item) const
{
  if(item==nullptr)
    return 0;

  int n=item->childCount();

  for(int i=0; i<item->childCount(); ++i)
    n+=getBranchCountRecurse(item->child(i));

  return n;
}

// Общая статистика базы: считается один раз, дальше кеш
void KnowTreeModel::getBaseStats(int &branches, int &records, int &files, int &images, int &links, int &tags,
                           StatsLevel level)
{
  ensureStats(level);

  branches=getBranchCount();

  records=0;
  files=0;
  images=0;

  for(auto it=m_statsRows.constBegin(); it!=m_statsRows.constEnd(); ++it)
  {
    records++;
    files+=it->files;
    images+=it->images;
  }

  links=m_linkRefs.size();
  tags=m_tagRefs.size();
}

// Построчная детализация статистики: из кеша в порядке дерева.
bool KnowTreeModel::isFullStats(void) const
{
  return !m_statsDirty && m_statsFull;
}


QList<BaseStatRow> KnowTreeModel::getBaseStatRows(StatsLevel level)
{
  ensureStats(level);

  QList<BaseStatRow> rows;

  for(const QString &id : m_statsOrder)
  {
    auto it=m_statsRows.constFind(id);

    if(it!=m_statsRows.constEnd())
      rows.append(it.value());
  }

  return rows;
}

void KnowTreeModel::invalidateStats(void)
{
  m_statsDirty=true;

  // Тот же сброс для id-индекса: записи и ветки сдвинулись,
  // старые указатели отдавать нельзя
  m_idIndexDirty=true;
}

// Одна запись из кеша вон: distinct-наборы через счетчики
void KnowTreeModel::removeRecordStats(const QString &recordId)
{
  if(m_statsDirty)
    return;

  if(!m_statsRows.contains(recordId))
    return;

  unrefStatsRow(recordId);
  m_statsRows.remove(recordId);
  m_statsOrder.removeAll(recordId);
}

// Одна запись пересчитывается: текст, метки, аттачи. Нет записи -
// выкидывается как при удалении. Полного прохода нет, distinct
// держится счетчиками
void KnowTreeModel::refreshRecordStats(const QString &recordId)
{
  if(recordId.isEmpty())
    return;

  // Пересчет грязного кеша тем же уровнем что был: тихий Fast
  // не превращается в чтение всех файлов посреди правки
  ensureStats(m_statsFull ? StatsLevel::Full : StatsLevel::Fast);

  const QStringList path=getRecordPath(recordId);

  if(path.isEmpty())
  {
    removeRecordStats(recordId);

    return;
  }

  TreeItem *branchItem=getItemById(path.last());

  if(branchItem==nullptr)
  {
    removeRecordStats(recordId);

    return;
  }

  Record *record=getRecord(recordId);

  if(record==nullptr)
  {
    removeRecordStats(recordId);

    return;
  }

  static QRegularExpression hrefPattern("<a\\s+[^>]*href\\s*=\\s*\"([^\"]*)\"",
                                        QRegularExpression::CaseInsensitiveOption);

  QSet<QString> noteLinks;
  QSet<QString> noteTags;

  QStringList refreshPathNames=branchItem->getPathAsField("name");
  refreshPathNames.removeAll(QString(""));
  BaseStatRow row=computeStatsRow(record, refreshPathNames.join(" / "), noteLinks, noteTags, hrefPattern, m_statsFull);

  unrefStatsRow(recordId);

  m_statsRows[recordId]=row;
  m_statsRowLinks[recordId]=noteLinks;
  m_statsRowTags[recordId]=noteTags;

  if(!m_statsOrder.contains(recordId))
    m_statsOrder.append(recordId);

  refStatsSets(noteLinks, noteTags);
}

void KnowTreeModel::ensureStats(StatsLevel level)
{
  // Чистый кеш нужного уровня уже есть: Full покрывает и Fast-запросы
  if(!m_statsDirty && (m_statsFull || level==StatsLevel::Fast))
    return;

  const bool full=(level==StatsLevel::Full);

  m_statsRows.clear();
  m_statsOrder.clear();
  m_statsRowLinks.clear();
  m_statsRowTags.clear();
  m_linkRefs.clear();
  m_tagRefs.clear();

  static QRegularExpression hrefPattern("<a\\s+[^>]*href\\s*=\\s*\"([^\"]*)\"",
                                        QRegularExpression::CaseInsensitiveOption);

  // Тот же обход что раньше: порядок строк - порядок дерева.
  // Нерекурсивно: глубина дерева непредсказуема, а строк тысячи.
  // Порядок тот же что у рекурсии: родитель, затем дети по порядку
  QList<TreeItem *> stack;
  stack << rootItem;

  QList<TreeItem *> order;

  while(!stack.isEmpty())
  {
    TreeItem *item=stack.takeLast();
    order << item;

    for(int i=item->childCount()-1; i>=0; --i)
      stack << item->child(i);
  }

  // Всего записей для прогресса: чистый проход по памяти без
  // чтения файлов, поэтому дешевый даже на 100k+ базе
  int totalRecords=0;

  for(TreeItem *item : order)
  {
    if(item==nullptr)
      continue;

    RecordTableData *recordTable=item->recordtableGetTableData();

    if(recordTable==nullptr)
      continue;

    totalRecords+=static_cast<int>(recordTable->size());
  }

  // Путь ветки считается один раз на ветку, а не на каждую запись:
  // на 100k+ базе это тысячи вместо сотен тысяч подъемов по родителям
  QMap<TreeItem *, QString> branchPaths;

  for(TreeItem *item : order)
  {
    if(item==nullptr)
      continue;

    QStringList pathNames=item->getPathAsField("name");
    pathNames.removeAll(QString(""));
    branchPaths[item]=pathNames.join(" / ");
  }

  int doneRecords=0;

  for(TreeItem *item : order)
  {
    if(item==nullptr)
      continue;

    RecordTableData *recordTable=item->recordtableGetTableData();

    if(recordTable==nullptr)
      continue;

    for(unsigned i=0; i<recordTable->size(); ++i)
    {
      Record *record=recordTable->getRecord(i);

      if(record==nullptr)
        continue;

      QSet<QString> noteLinks;
      QSet<QString> noteTags;

      BaseStatRow row=computeStatsRow(record, branchPaths.value(item), noteLinks, noteTags, hrefPattern, full);

      const QString id=row.recordId;

      m_statsRows[id]=row;
      m_statsOrder.append(id);
      m_statsRowLinks[id]=noteLinks;
      m_statsRowTags[id]=noteTags;

      refStatsSets(noteLinks, noteTags);

      // Прогресс пачками и в быстром проходе тоже: на 100k+ базе
      // это секунды, стартовый диалог показывает движение.
      // Сигнал без подписчиков почти бесплатен
      if((++doneRecords % 100)==0)
        emit statsProgress(doneRecords, totalRecords);
    }
  }

  emit statsProgress(totalRecords, totalRecords);

  m_statsFull=full;
  m_statsDirty=false;
}

void KnowTreeModel::refStatsSets(const QSet<QString> &links, const QSet<QString> &tags)
{
  for(const QString &url : links)
    m_linkRefs[url]++;

  for(const QString &tag : tags)
    m_tagRefs[tag]++;
}

void KnowTreeModel::unrefStatsRow(const QString &recordId)
{
  for(const QString &url : m_statsRowLinks.value(recordId))
  {
    auto it=m_linkRefs.find(url);

    if(it!=m_linkRefs.end())
    {
      if(--(it.value())<=0)
        m_linkRefs.erase(it);
    }
  }

  for(const QString &tag : m_statsRowTags.value(recordId))
  {
    auto it=m_tagRefs.find(tag);

    if(it!=m_tagRefs.end())
    {
      if(--(it.value())<=0)
        m_tagRefs.erase(it);
    }
  }

  m_statsRowLinks.remove(recordId);
  m_statsRowTags.remove(recordId);
}

// Строка одной записи: тихий подсчет (имена, файлы, картинки с диска,
// ссылки, метки)
BaseStatRow KnowTreeModel::computeStatsRow(Record *record, const QString &branchPath,
                                           QSet<QString> &noteLinks, QSet<QString> &noteTags,
                                           const QRegularExpression &hrefPattern,
                                           bool full)
{
  BaseStatRow row;
  row.recordId=record->getField("id");
  row.noteName=record->getField("name");
  row.branchPath=branchPath;

  // Разделители меток статикой: конструкция QRegularExpression
  // на каждую из 100k+ записей даром жжет CPU
  static const QRegularExpression tagSplitter(QStringLiteral("[,;]+"));

  AttachTableData *attachTable=record->getAttachTablePointer();

  if(attachTable!=nullptr)
    row.files=attachTable->size();

  // Быстрый уровень: только mytetra.xml (аттачи уже в DOM выше).
  // Тексты и каталоги на диске не трогаются: картинки нулевые,
  // ссылки пустые. Полный уровень ниже доберет их чтением файлов
  if(!full)
  {
    QStringList fastTags=record->getField("tags").split(tagSplitter, Qt::SkipEmptyParts);

    foreach(QString tag, fastTags)
    {
      tag=tag.trimmed();

      if(!tag.isEmpty())
        noteTags.insert(tag.toLower());
    }

    row.tags=noteTags.size();

    return row;
  }

  QString html=record->getTextForStats();

  // Картинки: файлы на диске в каталоге записи, а не упоминания
  // <img> в HTML (один файл вставляется несколько раз, удаленные
  // файлы оставляют висячие ссылки - отсюда расхождение)
  if(record->getField("dir").length()>0)
  {
    QDir recordDir(AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base/"+record->getField("dir"));

    if(recordDir.exists())
    {
      QStringList imageFilters;
      imageFilters << "*.png" << "*.jpg" << "*.jpeg" << "*.gif" << "*.bmp";

      // Нужен только подсчет: сортировка имени (QDir::Name)
      // на 100k+ каталогах даром жжет CPU
      row.images=recordDir.entryList(imageFilters, QDir::Files | QDir::Readable, QDir::NoSort).size();
    }
  }

  // Ссылки: только внутренние mytetra://note/ между заметками
  // (http-ссылки из веб-клипов не считаются). Distinct-адреса
  // на всю базу (как метки): одна и та же ссылка в десяти заметках -
  // это одна ссылка, а не десять. Qt при сохранении дробит одну
  // видимую ссылку с неоднородным форматированием на несколько
  // элементов <a href> с тем же адресом, поэтому голый подсчет
  // тегов дает кратно больше, чем видит человек.
  // Служебные якоря секретов (<a href="secret">) не ссылки.
  // &amp; приводится к &, иначе один адрес считается дважды.
  // В строку идет distinct на заметку, наружу - набор для refcount
  QRegularExpressionMatchIterator hrefIt=hrefPattern.globalMatch(html);

  while(hrefIt.hasNext())
  {
    QString url=hrefIt.next().captured(1);
    url.replace("&amp;", "&");

    if(url.isEmpty() || url=="secret")
      continue;

    // Только внутренние ссылки между заметками
    if(!url.startsWith("mytetra://", Qt::CaseInsensitive))
      continue;

    noteLinks.insert(url);
  }

  row.links=noteLinks.size();

  // Метки: разбор по запятой/точке с запятой, пробелы по краям.
  // Регистр не важен, дубли не считаются
  QStringList recordTags=record->getField("tags").split(tagSplitter, Qt::SkipEmptyParts);

  foreach(QString tag, recordTags)
  {
    tag=tag.trimmed();

    if(!tag.isEmpty())
      noteTags.insert(tag.toLower());
  }

  row.tags=noteTags.size();

  return row;
}

// Возвращает количество записей в ветке и всех подветках
int KnowTreeModel::getRecordCountForItem(TreeItem const *item)
{
  int count=0;

  getAllRecordCountRecurse(item, count);

  return count;
}

void KnowTreeModel::getAllRecordCountRecurse(TreeItem const *item, int &count) const
{
  count+=item->recordtableGetRowCount();

  for(int i=0; i < item->childCount(); i++)
    getAllRecordCountRecurse(item->child(i), count);
}

// Проверка наличия идентификатора ветки во всем дереве
bool KnowTreeModel::isItemIdExists(QString findId) const
{
  ensureIdIndex();

  return m_branchItems.contains(findId);
}

// Проверка наличия идентификатора записи во всем дереве
bool KnowTreeModel::isRecordIdExists(QString findId) const
{
  ensureIdIndex();

  return m_recordBranch.contains(findId);
}

// Получение списка всех идентификаторов записей в ветке и ее подветках
QSharedPointer< QSet<QString> > KnowTreeModel::getRecordsIdList(TreeItem *item) const
{
    QSharedPointer< QSet<QString> > idListPointer( new QSet<QString> );

    this->getAllRecordsIdListRecurse(item, idListPointer.data() );

    return idListPointer;
}

// Получение списка всех идентификаторов записей в базе
QSharedPointer< QSet<QString> > KnowTreeModel::getAllRecordsIdList() const
{
    QSharedPointer< QSet<QString> > idListPointer( new QSet<QString> );

    this->getAllRecordsIdListRecurse(rootItem, idListPointer.data() );

    return idListPointer;
}

void KnowTreeModel::refreshDisplayNames(void)
{
  emit layoutAboutToBeChanged();
  emit layoutChanged();
}

void KnowTreeModel::recountSubtreeTotals(void)
{
  if(rootItem==nullptr)
    return;

  // Нерекурсивный прямой порядок, затем с конца: дети раньше
  // родителей. Глубина дерева непредсказуема, рекурсия исключена
  QList<TreeItem *> order;
  QList<TreeItem *> stack;
  stack << rootItem;

  while(!stack.isEmpty())
  {
    TreeItem *item=stack.takeLast();
    order << item;

    for(int i=item->childCount()-1; i>=0; --i)
      stack << item->child(i);
  }

  for(int i=order.size()-1; i>=0; --i)
  {
    TreeItem *item=order.at(i);
    int total=0;

    RecordTableData *table=item->recordtableGetTableData();

    if(table!=nullptr)
      total=static_cast<int>(table->size());

    for(int c=0; c<item->childCount(); ++c)
      total+=item->child(c)->subtreeRecordCount();

    item->setSubtreeTotal(total);

    // Прогресс пачками: проход чисто по памяти, миллисекунды,
    // но на всякий случай видно движение и здесь
    const int done=order.size()-i;

    if((done % 1000)==0)
      emit loadProgress(done, order.size());
  }

  emit loadProgress(order.size(), order.size());
}

QList<NoteIndexEntry> KnowTreeModel::getNoteIndex(void)
{
  QList<NoteIndexEntry> index;

  const bool noKey=AppContext::instance().globalParameters()->getCryptKey().length()==0;

  struct Frame
  {
    TreeItem *item;
    QString branch;
    QString path;
    bool locked;
  };

  // Нерекурсивно как в ensureStats: глубина непредсказуема,
  // порядок как у рекурсии (родитель, затем дети по порядку)
  QList<Frame> stack;
  stack << Frame{rootItem, QString(), QString(), false};

  while(!stack.isEmpty())
  {
    const Frame frame=stack.takeLast();
    TreeItem *item=frame.item;

    if(item==nullptr)
      continue;

    // Шифрованная ветка без пароля лочит себя и все подветки
    const bool locked=frame.locked ||
        (item!=rootItem && noKey &&
         item->getField(QStringLiteral("crypt"))==QStringLiteral("1"));

    QString branch=frame.branch;
    QString path=frame.path;

    if(item!=rootItem)
    {
      const QString itemName=item->getField(QStringLiteral("name"));

      if(!itemName.isEmpty())
      {
        branch=itemName;
        path=path.isEmpty() ? itemName : path+QStringLiteral(" / ")+itemName;
      }
    }

    RecordTableData *table=item->recordtableGetTableData();

    if(table!=nullptr)
    {
      for(unsigned i=0; i<table->size(); ++i)
      {
        Record *record=table->getRecord(i);

        if(record==nullptr)
          continue;

        NoteIndexEntry entry;
        entry.id=record->getField(QStringLiteral("id"));
        entry.name=record->getField(QStringLiteral("name"));
        entry.branch=branch;
        entry.branchPath=path;
        entry.tags=record->getField(QStringLiteral("tags"));
        entry.nameLower=entry.name.toLower();
        entry.branchLower=branch.toLower();
        entry.tagsLower=entry.tags.toLower();
        entry.locked=locked;
        index << entry;
      }
    }

    for(int i=item->childCount()-1; i>=0; --i)
      stack << Frame{item->child(i), branch, path, locked};
  }

  return index;
}

void KnowTreeModel::getAllRecordsIdListRecurse(TreeItem *item, QSet<QString> *ids) const
{
    // Множество идентификаторов записей текущей ветки добавляется в итоговое множество
    ids->unite( item->recordtableGetTableData()->getRecordsIdList() );

    // Перебираются подветки
    for(int i=0; i < item->childCount(); i++)
      getAllRecordsIdListRecurse(item->child(i), ids);
}

void KnowTreeModel::deleteItemsByModelIndexList(QModelIndexList &selectItems)
{
    // Сайдкар пишет файл на каждый forget/drop: на 50k удалений пачка
    // сейвится один раз в конце (вложенность — счётчиком, синглы не тронуты)
    const SyncSidecar::BulkGuard bulkGuard;
    Q_UNUSED(bulkGuard);

    // Синк-сайдкар: собрать id веток под удаление заранее (после
    // удаления элементы недоступны). Рекурсивно: сама ветка и все подветки
    QStringList deleteBranchIds;
    for(int i = 0; i < selectItems.size(); ++i)
    {
        TreeItem *topItem=this->getItem(selectItems.at(i));

        if(topItem!=nullptr)
            collectSubtreeBranchIds(topItem, deleteBranchIds);
    }

    // Сортировка списка индексов по вложенности методом пузырька
    // Индексы с длинным путем перемещаются в начало списка.
    // При равной глубине сиблинги идут по убыванию row (fix/542):
    // иначе удаление строки 0 сдвигало строку 1, и второй проход
    // сносил уже третью ветку
    for(int i = 0; i < selectItems.size(); i++)
     for(int j=selectItems.size()-1; j>i; j--)
      {
       TreeItem *itemA=this->getItem(selectItems.at(j-1));
       TreeItem *itemB=this->getItem(selectItems.at(j));
       QStringList path_1=(itemA!=nullptr) ? itemA->getPath() : QStringList();
       QStringList path_2=(itemB!=nullptr) ? itemB->getPath() : QStringList();
       if(path_1.size() < path_2.size() ||
          (path_1.size()==path_2.size() &&
           selectItems.at(j-1).row() < selectItems.at(j).row()))
           #if (QT_VERSION >= QT_VERSION_CHECK(5, 13, 0))
           selectItems.swapItemsAt(j-1, j);
           #else
           selectItems.swap(j-1, j);
           #endif
      }

    qDebug() << "Path for delete";
    for(int i = 0; i < selectItems.size(); ++i)
     qDebug() << (this->getItem(selectItems.at(i)))->getPath();

    QSet< QString > deleteResordsId;

    // Список удаляемых записей собирается ДО любых удалений (иначе
    // указатели элементов протухнут), чтобы закрыть открепляемые окна
    for(int i = 0; i < selectItems.size(); ++i)
        deleteResordsId.unite(
            *(this->getRecordsIdList(this->getItem(selectItems.at(i))).data()) );

    // Отцепление живых представлений от удаляемых таблиц (fix/401):
    // RecordTableModel держит сырой RecordTableData* внутрь TreeItem,
    // а AttachTableController — таблицу вложений открытой записи;
    // после deleteOneBranch оба указателя висячие, и следующая
    // перерисовка/клик читает освобожденную память. Отцепляем только
    // если текущая таблица принадлежит удаляемому поддереву
    {
      QObject *root=reinterpret_cast<QObject *>(AppContext::instance().mainWindow());

      if(root!=nullptr)
      {
        RecordTableModel *rtm=root->findChild<RecordTableModel *>("recordSourceModel");

        if(rtm!=nullptr && rtm->getTableData()!=nullptr
           && rtm->getTableData()->getItem()!=nullptr
           && deleteBranchIds.contains(rtm->getTableData()->getItem()->getId()))
        {
          rtm->setTableData(nullptr);

          AttachTableController *atc=
              root->findChild<AttachTableController *>("attachTableController");

          if(atc!=nullptr)
            atc->setAttachTableData(nullptr);
        }
      }
    }

    // Вызов удаления веток
    for(int i = 0; i < selectItems.size(); ++i)
        this->deleteOneBranch(selectItems.at(i));

    // Синк-сайдкар: tombstone на каждую удаленную ветку.
    // Записи поддерева покрыты tombstone'ами веток: их локальные entry
    // выкидываем молча, иначе повиснут мусором (deleteResordsId собран выше)
    for(const QString &branchId : deleteBranchIds)
        SyncSidecar::forgetBranch(branchId);

    for(const QString &recordId : deleteResordsId.values())
        SyncSidecar::dropEntry(recordId);

    // Закрываются открепляемые окна для удаленных записей
    emit doCloseDetachedWindowByIdSet( deleteResordsId );

    // Чистка обратного индекса: записи веток ушли в корзину
    m_backlinks->removeSources(deleteResordsId.values());

    // Ветки удалены: id-индекс и кеш статистики в пересборку (fix/542)
    m_idIndexDirty=true;
    invalidateStats();
}

// Удаление одной ветки и её подветок
void KnowTreeModel::deleteOneBranch(QModelIndex index)
{

 if(!index.isValid())
   return;

 // Получение узла, который соответствует обрабатываемому индексу
 TreeItem *item=this->getItem(index);

 // qDebug() << "Delete tree item id:" << item->getField("id") << "name:" << item->getField("name");

 // Получение пути к элементу
 QStringList path=item->getPath();

 // Получение путей ко всем подветкам
 QList<QStringList> subbranchespath=item->getAllChildrenPath();

 // Сортировка массива веток по длине пути
 std::sort(subbranchespath.begin(), subbranchespath.end(), compareQStringListLen);

 // Удаление всех таблиц конечных записей для нужных подветок
 // Удаление всех подчиненных элементов для нужных подветок
 // Вначале пробегаются самые длинные ветки а потом более короткие
 for(int i=subbranchespath.size()-1;i>=0;i--)
 {
  qDebug() << "Delete subbranch, id:" << this->getItem(subbranchespath.at(i))->getField("id") << "name:" << this->getItem(subbranchespath.at(i))->getField("name");
  ( this->getItem(subbranchespath.at(i)) )->recordtableDeleteAllRecords();
  // ( knowTreeModel->getItem(subbranchespath.at(i)) )->removeAllChildren(); // Команда действительно не нужна. Далее в removeRows() вызывается removeChildren()
 }

 // Удаление таблицы конечных записей для самой удаляемой ветки
 // Удаление подчиненных элементов для самой удаляемой ветки
 qDebug() << "Delete rootbranch, id:" << this->getItem(path)->getField("id") << "name:" << this->getItem(path)->getField("name");
 ( this->getItem(path) )->recordtableDeleteAllRecords();
 // ( knowTreeModel->getItem(path) )->removeAllChildren(); // Команда действительно не нужна. Далее в removeRows() вызывается removeChildren()

 // Удаление ветки на экране, при этом удалятся все подветки
 qDebug() << "This branch have row() as" << index.row();
 if(index.isValid()) qDebug() << "Index valid";
 else qDebug() << "Index non valid";
 this->removeRows(index.row(), 1, index.parent());

 /*
 // Удаление всех нужных подветок
 // Пробегаются самые длинные ветки а потом более короткие
 for (int i=subbranchespath.size()-1;i>=0;i--)
  if(knowTreeModel->isItemValid(subbranchespath.at(i)))
   {
    TreeItem *current_item=knowTreeModel->getItem(subbranchespath.at(i));
    delete current_item;
   }
 */
}

// Проверка наличия имени директории записи во всем дереве
bool KnowTreeModel::isRecordDirExists(QString findDir) const
{
  bool found=false;

  return isRecordDirExistsRecurse(rootItem, findDir, found);
}

bool KnowTreeModel::isRecordDirExistsRecurse(TreeItem *item, const QString &findDir, bool &found) const
{
  if(found)
    return true;

  for(unsigned int i=0; i<item->recordtableGetTableData()->size(); ++i)
    if( item->recordtableGetTableData()->getRecord( static_cast<int>(i) )->getField("dir")==findDir )
    {
      found=true;
      return true;
    }

  for(int i=0; i < item->childCount(); i++)
  {
    isRecordDirExistsRecurse(item->child(i), findDir, found);

    if(found)
      return true;
  }

  return found;
}

// Добавление подветки из буфера обмена относительно указанного элемента
// Функция возвращает новый идентификатор стартовой добавленной подветки
QString KnowTreeModel::pasteSubbranch(TreeItem *item, ClipboardBranch *subbranch)
{
  qDebug() << "In paste_subbranch()";

  // Выясняется линейная структура добавляемого дерева
  QList<CLIPB_TREE_ONE_LINE> tree=subbranch->getIdTree();

  // Идентификатор стартовой ветки лежит в первом элементе списка
  QString start_branch_id=tree[0].branch_id;

  const QString pastedId=pasteSubbranchRecurse(item, start_branch_id, subbranch);

  // Дерево приросло: id-индекс в пересборку
  m_idIndexDirty=true;

  return pastedId;
}

// Рекурсивное добавление дерева
// item - элемент главного дерева, к которому добавляется ветка
// start_branch_id - идентификатор ветки в переданном линейном представлении
//                   добавляемого дерева
// subbranch - добавляемое дерево
QString KnowTreeModel::pasteSubbranchRecurse(TreeItem *item,
                                             QString startBranchId,
                                             ClipboardBranch *subbranch)
{
  qDebug() << "In paste_subbranch_recurse()";

  // ---------------------------
  // Добавляется стартовая ветка
  // ---------------------------

  // Получение уникального идентификатора, под которым будет добавляться ветка
  QString id=getUniqueId();

  // Выясняются поля стартовой ветки
  QMap<QString, QString> subbranchFields=subbranch->getBranchFieldsById(startBranchId);

  // В полях заменяется идентификатор ветки на новый уникальный
  subbranchFields["id"]=id;

  // Стартовая ветка добавляется
  addNewBranch(item, subbranchFields);

  // Выясняется указатель на эту добавленную ветку
  TreeItem *newitem=getItemById(id);

  // Вставка не состоялась (getItemById честно возвращает nullptr):
  // рекурсия дальше бессмысленна, а разыменование роняет процесс
  if(newitem==nullptr)
  {
    qWarning() << "KnowTreeModel::pasteSubbranchRecurse: cannot find pasted branch" << id;
    return QString();
  }

  qDebug() << "KnowTreeModel::paste_subbranch_recurse() : create tree item with field" << newitem->getAllFields();

  // -----------------------------------------------
  // Для стартовой ветки добавляются конечные записи
  // -----------------------------------------------

  // Выясняются данные конечных записей
  QList< Record > records=subbranch->getBranchRecords(startBranchId);

  foreach(Record record, records)
  {
    qDebug() << "Add table record "+record.getField("name");
    newitem->recordtableGetTableData()->insertNewRecord(GlobalParameters::AddNewRecordBehavior::ADD_TO_END,
                                                        0,
                                                        record);
  }

  // --------------------
  // Добавляются подветки
  // --------------------

  // Выясняется линейная структура добавляемого дерева
  QList<CLIPB_TREE_ONE_LINE> tree=subbranch->getIdTree();

  // Выясняется список подветок для стартовой ветки
  QStringList subbranch_list;
  foreach(CLIPB_TREE_ONE_LINE one_line, tree)
    if(one_line.branch_id==startBranchId)
      subbranch_list=one_line.subbranches_id;

  foreach(QString current_subbranch, subbranch_list)
    pasteSubbranchRecurse(newitem, current_subbranch, subbranch);

  return id;
}

// Перешифрование базы с новым паролем
void KnowTreeModel::reEncrypt(QString previousPassword, QString currentPassword)
{
  // Получение путей ко всем подветкам дерева
  QList<QStringList> subbranchespath=rootItem->getAllChildrenPath();

  // Перебираются подветки
  foreach(QStringList currPath, subbranchespath)
  {
    // Перешифровываются только те подветки, которые имеют
    // флаг шифрования, и у которых родительская ветка нешифрована
    TreeItem *currBranch=getItem(currPath);
    TreeItem *currBranchParent=currBranch->parent();
    
    if(currBranch->getField("crypt")=="1" &&
       currBranchParent->getField("crypt")!="1")
    {
      Password pwd(m_dispatcher);

      pwd.setCryptKeyToMemory(previousPassword);
      currBranch->switchToDecrypt();

      pwd.setCryptKeyToMemory(currentPassword);
      currBranch->switchToEncrypt();
    }
    
  } // Закончился перебор подветок

  // Сохранение дерева веток: в headless вида нет, модель
  // сохраняется напрямую (fix/356)
  if(TreeScreen *treeScreen=find_object<TreeScreen>("treeScreen"))
    treeScreen->saveKnowTree();
  else
    save();
}

// Ленивый индекс id: один нерекурсивный обход строит обе таблицы.
// Дальше все поиски O(1) (ветка) + O(ветка) вместо O(база)
void KnowTreeModel::ensureIdIndex(void) const
{
  const int generation=RecordTableData::membershipGeneration();
  if(!m_idIndexDirty && generation==m_idIndexGeneration)
    return;

  m_branchItems.clear();
  m_recordBranch.clear();

  QList<TreeItem *> stack;
  stack << rootItem;

  while(!stack.isEmpty())
  {
    TreeItem *item=stack.takeLast();

    if(item==nullptr)
      continue;

    const QString branchId=item->getField(QStringLiteral("id"));
    m_branchItems.insert(branchId, item);

    RecordTableData *recordTable=item->recordtableGetTableData();

    if(recordTable!=nullptr)
    {
      for(unsigned i=0; i<recordTable->size(); ++i)
      {
        Record *record=recordTable->getRecord(i);

        if(record==nullptr)
          continue;

        m_recordBranch.insert(record->getField(QStringLiteral("id")), branchId);
      }
    }

    for(int i=item->childCount()-1; i>=0; --i)
      stack << item->child(i);
  }

  m_idIndexDirty=false;
  m_idIndexGeneration=generation;
}

// Функция ищет ветку с указанным ID и возвращает ссылку не неё в виде TreeItem *
// Если ветка с указанным ID не будет найдена, возвращается NULL
TreeItem *KnowTreeModel::getItemById(const QString &id)
{
  ensureIdIndex();

  return m_branchItems.value(id, nullptr);
}

// Получение указателя на запись по известному идентификатору записи.
// Ветка находится O(1) по индексу, внутри ветки линейный поиск
// (ветка маленькая). Нет записи - nullptr
Record *KnowTreeModel::getRecord(const QString &recordId)
{
  ensureIdIndex();

  TreeItem *branchItem=m_branchItems.value(m_recordBranch.value(recordId, QString()), nullptr);

  if(branchItem==nullptr)
    return nullptr;

  RecordTableData *recordTable=branchItem->recordtableGetTableData();

  if(recordTable==nullptr)
    return nullptr;

  return recordTable->getRecordById(recordId);
}

// Абсолютный каталог записи по id из живой таблицы.
// После конвертера имен отдает новый путь без перезапуска
QString KnowTreeModel::recordDirPath(const QString &recordId)
{
  Record *record=getRecord(recordId);

  if(record==nullptr)
    return QString();

  return record->getFullDirName();
}


// Получение пути к ветке, где находится запись.
// Путь собирается подъемом по родителям O(глубина), формат тот же:
// корневой "0" первым, владеющая ветка последней
QStringList KnowTreeModel::getRecordPath(const QString &recordId)
{
  ensureIdIndex();

  TreeItem *branchItem=m_branchItems.value(m_recordBranch.value(recordId, QString()), nullptr);

  if(branchItem==nullptr)
    return QStringList();

  return branchItem->getPathAsField(QStringLiteral("id"));
}

// Метод определяющий есть ли в дереве зашифрованные ветки
bool KnowTreeModel::isContainsCryptBranches(void)
{
  bool found=false;

  return isContainsCryptBranchesRecurse(rootItem, found);
}

// Метод определяющий есть ли в элементе зашифрованные ветки или подветки
bool KnowTreeModel::isItemContainsCryptBranches(TreeItem *item)
{
  bool found=false;

  return isContainsCryptBranchesRecurse(item, found);
}

bool KnowTreeModel::isContainsCryptBranchesRecurse(TreeItem *item, bool &found)
{
  if(found)
    return true;

  if(item->getField("crypt")=="1")
  {
    found=true;
    return true;
  }

  for(int i=0; i < item->childCount(); i++)
  {
    isContainsCryptBranchesRecurse(item->child(i), found);

    if(found)
      return true;
  }

  return found;
}

// Метод определяющий есть ли в элементе и подэлементах заблокированные записи
bool KnowTreeModel::isItemContainsBlockRecords(TreeItem *item)
{
  bool found=false;

  return isContainsBlockRecordsRecurse(item, found);
}

bool KnowTreeModel::isContainsBlockRecordsRecurse(TreeItem *item, bool &found)
{
  if(found)
    return true;

  if(item->recordtableGetTableData()->isBlockRecordExists())
  {
    found=true;
    return true;
  }

  for(int i=0; i < item->childCount(); i++)
  {
    isContainsBlockRecordsRecurse(item->child(i), found);

    if(found)
      return true;
  }

  return found;
}

QString KnowTreeModel::getXmlFileName() const
{
  return m_xmlFileName;
}

// Старый вариант поиска QModelIndex по известному TreeItem закомментирован,
// но алгоритм может пригодиться для поиска других данных
/*
// Получение QModelIndex по известному TreeItem
QModelIndex knowtreemodel::get_item_index(TreeItem *item)
{
 // Выясняется начальный QModelIndex дерева
 QModelIndex rootindex=index( 0, 0 );
 
 // Очищается флаг поиска внутри элементов
 get_item_index_recurse(rootindex, item, 0);
 
 // Перебираются элементы на одном уровне вложения с начальным элементом дерева
 for(int i=0;rootindex.sibling(i,0).isValid();i++)
  {
   // qDebug() << "Sibling current " << (find_object<KnowTreeView>("knowTreeView")->model()->data(rootindex.sibling(i,0),Qt::EditRole)).toString();

   // Перебираемый элемент проверяется на соответствие с искомым TreeItem
   if(item==static_cast<TreeItem*>(rootindex.sibling(i,0).internalPointer()))
    return rootindex.sibling(i,0);
   else
    {
     // Производится поиск внутри элемента
     QModelIndex idx=get_item_index_recurse(rootindex.sibling(i,0), item, 1);
    
     // Если был найден элемент
     if(idx.isValid())return idx;
    }
  }
 
 // Если ничего не было найдено, возвращается пустой индекс
 return QModelIndex();
}

QModelIndex knowtreemodel::get_item_index_recurse(QModelIndex currindex, TreeItem *finditem, int mode)
{
 static QModelIndex findindex;
 static int findflag=0;

 // Из QModelIndex можно всегда получить указатель TreeItem,
 // поэтому поиск можно вести по QModelIndex
 
 // Инициализация поиска
 if(mode==0)
  {
   findflag=0;
   return QModelIndex();
  } 

 // qDebug() << "Recurse current " << (find_object<KnowTreeView>("knowTreeView")->model()->data(currindex,Qt::EditRole)).toString();
 // qDebug() << "Current index have " << currindex.row() << "row";
 // qDebug() << "Find flag " << findflag;
 
 // Если был найден QModelIndex  
 if(findflag==1)return findindex;
  
 for(int i=0;currindex.child(i,0).isValid();i++)
  {
   // Проверяется текущий элемент, не соответствует ли 
   // его QModelIndex искомому TreeItem
   if(findflag==0 && 
      finditem==static_cast<TreeItem*>(currindex.child(i,0).internalPointer()))
    {
     findflag=1;
     findindex=currindex.child(i,0);
     return findindex;
    }
   
   // Рекурсивный вызов поиска в глубину дерева
   get_item_index_recurse(currindex.child(i,0), finditem, 1);
   
   // Если был найден QModelIndex  
   if(findflag==1)return findindex;
  }

 // Сюда код доходит если на текущем уровне поиска элемент еще не найден
 return QModelIndex();
}
*/
