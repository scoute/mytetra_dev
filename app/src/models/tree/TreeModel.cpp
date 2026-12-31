#include <QApplication>
#include "libraries/helpers/IconHelper.h"
#include <QColor>
#include <QXmlStreamWriter>

#include "TreeItem.h"
#include "TreeModel.h"
#include "libraries/GlobalParameters.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"

// TreeModel - Это модель данных, которая работает с видом TreeScreen
// От него наследуется класс KnowTreeModel

TreeModel::TreeModel(QObject *parent) : QAbstractItemModel(parent)
{
 return;
}

TreeModel::~TreeModel(void)
{
 return;
}

int TreeModel::columnCount(const QModelIndex &itemIndex) const
{
 Q_UNUSED(itemIndex)
 
 // Ранее число столбцов вычислялось исходя из 
 // количества полей в корневом элементе
 // return rootItem->fieldCount();
 
 return 1;
}

QVariant TreeModel::data(const QModelIndex &index, int role) const
{
    // Если индекс невалиден, возвращается несуществующий элемент
    if(!index.isValid()) {
        return QVariant();
    }

    // Если запрашивается окраска текста элемента
    if(role==Qt::ForegroundRole)
    {
     TreeItem *item = getItem(index);

     // Кастомный цвет дерева: модельный Foreground перебивает
     // stylesheet, поэтому без этого возврата custom красил бы
     // только треугольники, а текст оставался бы палитровым
     if(AppContext::instance().appConfig()->uiSection()->getInterfaceTheme()=="custom")
     {
       const QColor custom(AppContext::instance().appConfig()->uiSection()->get_themeCustomTreeText());

       if(custom.isValid())
       {
         // Ветка с записями: чистый кастомный цвет
         if(item->recordtableGetRowCount()>0)
           return custom;

         // Пустая ветка: тот же оттенок, но приглушен к серому
         // темы (отдельной настройки нет осознанно). Смесь 50/50
         // сохраняет hue на любом светлом/темном базисе
         const QColor gray=QApplication::palette().color(QPalette::PlaceholderText);
         return QColor((custom.red()+gray.red())/2,
                       (custom.green()+gray.green())/2,
                       (custom.blue()+gray.blue())/2);
       }
     }

     // Если узел содержит таблицу конечных записей
     if(item->recordtableGetRowCount()>0)
     {
        // Стандартный яркий цвет текста
        return QApplication::palette().color(QPalette::Text); // QColor(Qt::black)
     }
     else // Ветка без таблицы конечных записей
     {
        // Неактивный цвет
        return QApplication::palette().color(QPalette::PlaceholderText); // QColor(Qt::darkGray)
     }
    }

    // Если запрашивается окраска фона элемента
    if(role==Qt::BackgroundRole)
    {
     if(index==cursorOverIndex)
      return QColor(Qt::gray);
    }

    // Если запрашивается содержимое текста элемента
    if(role==Qt::DisplayRole || role== Qt::EditRole)
    {
     TreeItem *item = getItem(index);

     return QVariant( item->getField("dynamicname") ); // Запрашивается строка имени с количеством элементов
    }

    // Если запрашиваются элементы оформления
    if(role == Qt::DecorationRole)
    {
      TreeItem *item = getItem(index);

      QIcon resultIcon=item->getIcon();

      // Если иконка существует, она выводится
      if( !resultIcon.isNull() )
        return resultIcon;

      // Если ветка зашифрована
      if(item->getField("crypt")=="1")
      {
        // Если пароль не введен, доступа к ветке нет
        if(AppContext::instance().globalParameters()->getCryptKey().length()==0)
         return IconHelper::icon(":/resource/pic/branch_closed.svg");
        else
         return IconHelper::icon(":/resource/pic/branch_opened.svg");
      }
    }

    return QVariant();
}

Qt::ItemFlags TreeModel::flags(const QModelIndex &index) const
{
  if (!index.isValid())
    return Qt::ItemIsEnabled;

  return Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

// Получение указателя на Item-злемент связанный с заданным QModelIndex
TreeItem *TreeModel::getItem(const QModelIndex &index) const
{
  if (index.isValid())
  {
    TreeItem *item = static_cast<TreeItem*>(index.internalPointer());

    if (item)
    {
      // qDebug() << "Get tree item " << item->data("name").toString();
      return item;
    }
    else
    {
      qDebug() << "Detect bad castind to TreeItem in getItem() method ";
      return nullptr;
    }

  }

  // qDebug() << "Detect bad QModelIndex in getItem() method ";
  return rootItem;
}

QModelIndex TreeModel::getIndexByItem(TreeItem *item)
{
    QModelIndex result;

    getIndexRecurse(QModelIndex(), item, result);

    return result;
}

// Аккумулятор параметром (fix/416): статические find_index/is_find
// держали internalPointer на TreeItem и ломали реентерабельные вызовы
bool TreeModel::getIndexRecurse(QModelIndex modelIndex, TreeItem *item, QModelIndex &result)
{
    for(int i=0; i<rowCount(modelIndex); i++)
    {
        const QModelIndex childIndex=index(i, 0, modelIndex);

        if(item==static_cast<TreeItem*>(childIndex.internalPointer()))
        {
            result=childIndex;
            return true;
        }

        if(getIndexRecurse(childIndex, item, result))
            return true;
    }

    return false;
}

// Получение указателя на Item-злемент с указанным путем
TreeItem *TreeModel::getItem(QStringList path) const
{
 TreeItem *curritem=rootItem;

 // Перебор идентификаторов пути
 for(int i=1;i<path.size();i++)
 {
  int found=0;

  // Поиск нужного идентификатора в подчиненных узлах текущего узла
  for(int j=0; j<static_cast<int>(curritem->childCount()); j++)
   if( (curritem->child(j))->getField("id") == path.at(i) )
    {
     // Узел найден, он становится текущим
     curritem=curritem->child(j);
     found=1;
     break;
    }

  // Если очередной идентификатор пути не был найден
  if(found==0)
   criticalError("Detect bad path in getItem() method "+path.join(","));
 }

 return curritem;
}

bool TreeModel::isItemValid(QStringList path) const
{
  if(path.count()==0)
    return false;

  if(path.count()==1 && path[0]=="0")
    return false;

  TreeItem *curritem=rootItem;

  // Перебор идентификаторов пути
  for(int i=1;i<path.size();i++)
  {
    int found=0;

    // Поиск нужного идентификатора в подчиненных узлах текущего узла
    for(int j=0; j<static_cast<int>(curritem->childCount()); j++)
      if( (curritem->child(j))->getField("id") == path.at(i) )
      {
        // Узел найден, он становится текущим
        curritem=curritem->child(j);
        found=1;
        break;
      }

    // Если очередной идентификатор пути не был найден
    if(found==0)
      return false;
  }

  return true;
}

void TreeModel::emitSignalDataChanged(const QModelIndex &index)
{
    emit dataChanged(index, index);
}

// Получение заголовка столбца
// Заголовки хранятся в корневом Item элементе просто в виде значений 
// для каждого столбца
// section - для какого столбца возвращается заголовок
QVariant TreeModel::headerData(int section, Qt::Orientation orientation,
                               int role) const
{
  Q_UNUSED(section)
  Q_UNUSED(orientation)
  Q_UNUSED(role)
  
  // Для всех столбцов возвращается одинаковое значение
  // фактически используется только один столбец
  return "";

  /*
   if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
        return rootItem->data(section);

    return QVariant();
 */
}

// Получение индекса элемента, который задан через parent и 
// номер строки и столбца относительно parent (нумерация с нуля)
// Загадочный метод, надо еще подумать что он делает на самом деле
QModelIndex TreeModel::index(int row, int column, const QModelIndex &parent) const
{
  if (parent.isValid() && parent.column() != 0)
    return QModelIndex();

  TreeItem *parentItem = getItem(parent);

  TreeItem *childItem = parentItem->child(row);
  if (childItem)
    return createIndex(row, column, childItem);
  else
    return QModelIndex();
}

// Вставка пустых строк с позиции position в количестве rows
bool TreeModel::insertRows(int position, int rows, const QModelIndex &parent)
{
  TreeItem *parentItem = getItem(parent);
  bool success;

  beginInsertRows(parent, position, position + rows - 1);

  // Добавляются строки начиная с указанной позиции, в количестве rows
  // с числом столбцов равным единице
  success = parentItem->insertChildren(position, rows, 1);

  endInsertRows();

  return success;
}

QModelIndex TreeModel::parent(const QModelIndex &index) const
{
  if(!index.isValid())
    return QModelIndex();

  TreeItem *childItem = getItem(index);
  TreeItem *parentItem = childItem->parent();

  if(parentItem == rootItem)
    return QModelIndex();

  return createIndex(static_cast<int>( parentItem->childNumber() ), 0, parentItem);
}

bool TreeModel::removeRows(int position, int rows, const QModelIndex &parent)
{
  TreeItem *parentItem = getItem(parent);
  bool success = true;

  beginRemoveRows(parent, position, position + rows - 1);
  success = parentItem->removeChildren(position, rows);
  endRemoveRows();

  return success;
}

int TreeModel::rowCount(const QModelIndex &itemIndex) const
{
 TreeItem *item = getItem(itemIndex);
  return static_cast<int>( item->childCount() );
}

// Установка значений в Item элементе, связанного с указанным QModelIndex 
bool TreeModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
  // Роль UserRole в настоящий момент используется для задания флага, сообщающего
  // что курсор неаходится над элементом при Drag and Drop
  if(role==Qt::UserRole)
  {
    QPersistentModelIndex previousIndex=cursorOverIndex;

    if(value.toBool())
      cursorOverIndex=index;
    else
      cursorOverIndex=QPersistentModelIndex();

    if(previousIndex.isValid())
      emitSignalDataChanged(previousIndex);

    if(cursorOverIndex.isValid())
      emitSignalDataChanged(cursorOverIndex);

    return true;
  }

  if(role==Qt::EditRole)
  {

    // Вычисляется указатель на Item элемент по QModelIndex
    // в визуальной модели дерева
    TreeItem *item = getItem(index);

    // Устанавливаются данные в Item элемент
    item->setField("name", value.toString());

    return true;
  }

  return false;
}

bool TreeModel::setHeaderData(int section, Qt::Orientation orientation,
                              const QVariant &value, int role)
{
  if (role != Qt::EditRole || orientation != Qt::Horizontal)
    return false;

  Q_UNUSED(section)

  rootItem->setField("name", value.toString());
  return true;
}

const TreeItem* TreeModel::getRootItem() const
{
    return rootItem;
}
