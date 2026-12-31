#include <QIcon>
#include "libraries/helpers/IconHelper.h"
#include <QBrush>
#include <QDateTime>

#include "Record.h"
#include "RecordTableModel.h"
#include "RecordTableData.h"

#include "models/appConfig/AppConfig.h"
#include "libraries/FixedParameters.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"
#include "models/appConfig/AppConfigRecordTable.h"

// Конструктор модели
RecordTableModel::RecordTableModel(QObject *pobj) : QAbstractTableModel(pobj), table(nullptr)
{

}

// Деструктор модели
RecordTableModel::~RecordTableModel()
{

}

// Предоставление данных табличной модели
QVariant RecordTableModel::data(const QModelIndex &index, int role) const
{
    // Если таблица данных не создана
    if(table==nullptr)
        return QVariant();

    // Если таблица пустая
    if(table->size()==0)
        return QVariant();

    // Если индекс недопустимый, возвращается пустой объект
    if(!index.isValid())
        return QVariant();

    // Строка вне таблицы (протухший индекс после пересборки дерева
    // или рассинхрон proxy без нотификации): пусто вместо падения
    // в getField (fix/623: краш в paint через QMap::contains)
    if(index.row()<0 || index.row()>=static_cast<int>(table->size()))
        return QVariant();

    // qDebug() << "RecordTableModel::data(), row:" << index.row() << " column " << index.column();

    // Если запрашивается текст строки для отрисовки или для редактирования
    if(role==Qt::DisplayRole || role==Qt::EditRole || role==SORT_ROLE)
    {
        QStringList showFields=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields();

        // Если длина списка показываемых столбцов меньше или равна номеру запрашиваемого столбца
        if( index.column() < showFields.size() )
        {
            QString fieldName=showFields.value( index.column() );
            QString field=table->getField(fieldName, index.row());

            // Некоторые данные при отрисовке в таблице преобразуются в "экранные" представления
            // Преобразование возможно только для отображаемой в таблице информации

            if( role==Qt::DisplayRole && fieldName=="ctime")
            {
                // Преобразование временного штампа в дату и время
                QDateTime fieldDateTime=QDateTime::fromString(field, "yyyyMMddhhmmss");
                if(AppContext::instance().appConfig()->uiSection()->getEnableCustomDateTimeFormat()==false)
                    return fieldDateTime.toString(Qt::SystemLocaleDate);
                else
                    return fieldDateTime.toString( AppContext::instance().appConfig()->uiSection()->getCustomDateTimeFormat() );
            }

            else if( role==Qt::DisplayRole && fieldName=="hasAttach") // Наличие аттачей
            {
                if(field=="0")
                    return ""; // Если аттачей нет, выводится пустая строка. Это повышает читабельность
                else
                    return tr("...");
            }

            else if( role==Qt::DisplayRole && fieldName=="attachCount") // Количество аттачей
            {
                if(field=="0")
                    return ""; // Если количество аттачей нуливое, выводится пустая строка. Это повышает читабельность
                else
                    return field;
            }

            else if( role==Qt::DisplayRole && fieldName=="block") // Наличие блокировки записи
            {
                if(field!="1")
                    return "";
                else
                    return tr("...");
            }
            else
                return field;
        }
    }

    if(role==RECORD_ID_ROLE)
        return table->getField("id", index.row());

    if(role==RECORD_BLOCK_ROLE)
        return table->getField("block", index.row());

    // Подсветка заднего фона
    if(role==Qt::BackgroundRole)
    {
        if( AppContext::instance().appConfig()->uiSection()->getEnableRecordWithAttachHighlight() )
            if( table->getField("hasAttach", index.row())=="1" )
            {
                QColor color( AppContext::instance().appConfig()->uiSection()->getRecordWithAttachHighlightColor() );
                return QBrush(color);
            }
    }

    // Оформление иконками
    if(role == Qt::DecorationRole)
    {
        QStringList showFields=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields();
        QString fieldName=showFields.value( index.column() );
        QString field=table->getField(fieldName, index.row());

        // Иконка блокировки в названии записи
        if(fieldName=="name")
            if( !showFields.contains("block") ) // Среди отображаемых столбцов нет столбца "block" (чтобы не отрисовывалось два замочка в строке)
                if( table->getField("block", index.row())=="1" ) // Если есть блокировка
                    return IconHelper::icon(":/resource/pic/note_block.svg");

        // Иконка наличия аттачей в специально предназначенном для этого столбце
        if(fieldName=="hasAttach" && field=="1")
            return IconHelper::icon(":/resource/pic/attach.svg");

        // Иконка блокировки в специально предназначенном для этого столбце
        if(fieldName=="block" && field=="1")
            return IconHelper::icon(":/resource/pic/note_block.svg");
    }

    // Если происходит запрос ссылки на таблицу данных
    /*
  if(role==TABLE_DATA_ROLE)
  {
    QVariant var;
    var.setValue<RecordTableDataPointer>( this->getTableData() );
    return var;
  }
  */

    // Во всех остальных случаях
    return QVariant();
}

// Сохранение вводимых данных по указанному индексу
bool RecordTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    // Если таблица данных не создана
    if(table==nullptr)
        return false;

    // Если таблица пустая
    if(table->size()==0)
        return false;

    // Если индекс недопустимый
    if(!index.isValid())
        return false;

    // Строка вне таблицы (протухший индекс): писать некуда (fix/623)
    if(index.row()<0 || index.row()>=static_cast<int>(table->size()))
        return false;

    // Если происходит редактирование
    if(role==Qt::EditRole)
    {
        // QStringList showFields=FixedParameters::recordFieldAvailableList(); // TODO: Заменить на показываемые поля
        QStringList showFields=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields();

        // Если длина списка показываемых столбцов меньше или равна номеру запрашиваемого столбца
        if( index.column() < showFields.size() )
        {
            QString fieldName=showFields.value( index.column() );

            // Новое значение ячейки записывается в строковую переменную
            QString cellValue;
            cellValue=value.value<QString>();

            // Изменяется поле в таблице конечных записей
            table->setField(fieldName, cellValue, index.row());

            emit dataChanged(index,index); // Посылается сигнал что данные были изменены

            return true;
        }
    }

    /*
  // Если происходит запись во всю таблицу данных
  if(role==TABLE_DATA_ROLE)
  {
   this->setTableData( qVariantFromValue(value) );
   return true;
  }

  // Если происходит запись одной строки
  if(role==ONE_RECORD_ROLE)
  {
    this->setTableData( qVariantFromValue(value) );
    return true;
  }
  */

    // Во всех остальных случаях
    return false;
}

// Получение заголовков столбцов и строк
QVariant RecordTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    // QStringList showFields=FixedParameters::recordFieldAvailableList(); // TODO: Заменить на показываемые поля
    QStringList showFields=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields();

    QMap<QString, QString> descriptionFields=FixedParameters::recordFieldDescription( showFields );

    // Если ни один столбец не показывается (чего, впринципе не может быть)
    if(showFields.size()==0)
        return QVariant();

    // Если запрашивается заголовок столбца
    if(orientation==Qt::Horizontal && role==Qt::DisplayRole)
    {
        // Если запрашиваемый номер столбца больше количества показываемых
        if(section>showFields.size())
            return QVariant();

        QString fieldName=showFields.value(section);

        return descriptionFields.value(fieldName);
    }

    // Если запрашивается заголовок строки
    if(orientation==Qt::Vertical && role==Qt::DisplayRole)
        return section+1;

    return QAbstractTableModel::headerData(section, orientation, role);
}

// Сколько записей в таблице
int RecordTableModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)

    if(table==nullptr)
        return 0;

    // Защита от висячего указателя (fix/624): таблица живет внутри
    // TreeItem и сносится вместе с деревом. Если отцепление пропустили,
    // table читает освобожденную память и отдает мусорный размер —
    // дальше QSortFilterProxyModel::create_mapping пытается
    // resize(QVector) под миллиард строк и падает в realloc.
    // Реалистичный предел записей в одной ветке — тысячи, кап 100k
    // превращает SIGSEGV в пустой вид + предупреждение в лог
    unsigned int n=table->size();
    if(n>100000)
    {
        qWarning() << "RecordTableModel::rowCount(): insane size" << n
                   << "table=" << static_cast<const void*>(table)
                   << " — probable dangling RecordTableData, return 0";
        return 0;
    }

    return static_cast<int>( n );
}

// Сколько столбцов в таблице
int RecordTableModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)

    static int previousColumnCount=0;

    int currentColumnCount=AppContext::instance().appConfig()->recordTableSection()->getRecordTableShowFields().size();

    if( currentColumnCount!=previousColumnCount)
    {
        qDebug() << "Column count change. New column count: " << currentColumnCount;
        previousColumnCount=currentColumnCount;
    }

    return currentColumnCount;
}

// Удаление строк в таблице
// note: Переопределение метода removeRows() влияет и на метод removeRow(),
// так как он просто вызывает removeRows() для удаления одной строки
bool RecordTableModel::removeRows(int row, int count, const QModelIndex &parent)
{
    Q_UNUSED(parent)

    if(table==nullptr)
    {
        return true;
    }

    if(row<0 || row>=rowCount() || (row+count-1)<0 || (row+count-1)>=rowCount())
    {
        criticalError("Bad arguments in RecordTableModel::removeRows(). row: "+QString::number(row)+" count: "+QString::number(count));
    }

    beginRemoveRows(QModelIndex(), row, row+count-1);

    // Удаляются строки непосредственно в таблице.
    // Удаляется всегда строка с номером row, так как после каждого удаления
    // индексы сдвигаются: удаление нарастающего i удалило бы чужие записи
    // и ушло бы за границу в последней итерации
    for(int n=0; n<count; ++n)
        table->deleteRecord(row);

    endRemoveRows();

    return true;
}

// Установка данных в таблицу данных
void RecordTableModel::setTableData(RecordTableData *rtData)
{
    beginResetModel();

    table=rtData;

    endResetModel();
}

// Получение ссылки на таблицу данных
RecordTableData *RecordTableModel::getTableData(void)
{
    // Возвращается ссылка на данные, с которыми в данный момент работает модель
    return table;
}

// Добавление данных
// Функция возвращает позицию нового добавленного элемента
int RecordTableModel::addTableData(int mode,
                                   QModelIndex posIndex,
                                   Record record)
{
    if(table==nullptr)
    {
        return -1;
    }

    beginResetModel(); // Подумать, возможно нужно заменить на beginInsertRows

    // Вставка новых данных в таблицу конечных записей
    int selPos=table->insertNewRecord(mode,
                                      posIndex.row(),
                                      record);

    endResetModel(); // Подумать, возможно нужно заменить на endInsertRows

    return selPos;
}

void RecordTableModel::onRecordTableConfigChange(void)
{
    // Диагностика краша по ОК в настройках (fix/624): до сброса
    // фиксируем указатель и размер — в момент падения видно,
    // висячая таблица или живая
    if(table==nullptr)
        qDebug() << "RecordTableModel::onRecordTableConfigChange: table=null";
    else
        qDebug() << "RecordTableModel::onRecordTableConfigChange: table="
                 << static_cast<const void*>(table)
                 << "size=" << table->size()
                 << "item=" << static_cast<const void*>(table->getItem());

    beginResetModel();
    endResetModel();
}

