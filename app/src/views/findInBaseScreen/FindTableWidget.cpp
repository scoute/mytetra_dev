#include <QWidget>
#include <QRegion>
#include <QLayout>
#include <QString>
#include <QWidget>
#include <QVariant>
#include <QTableWidget>
#include <QtDebug>
#include <QHeaderView>
#include <QPaintEvent>
#include <QTableView>
#include <QStandardItemModel>
#include <QStandardItem>
#include <QStyledItemDelegate>
#include <QApplication>

#include "FindTableWidget.h"
#include "views/findInBaseScreen/FindScreen.h"
#include "views/mainWindow/MainWindow.h"
#include "views/record/MetaEditor.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/helpers/GestureHelper.h"
#include "libraries/helpers/CssHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigUi.h"

#define USER_ROLE_PATH      Qt::UserRole
#define USER_ROLE_RECORD_ID Qt::UserRole+1
#define USER_ROLE_IS_BRANCH Qt::UserRole+2
// Семантическая строка: совпадение по смыслу, слов запроса в тексте
// может не быть. Прыжок по словам дал бы мусор ("то" из "что-то" —
// 114 подсветок): открывается с начала без прыжка
#define USER_ROLE_SEMANTIC  Qt::UserRole+3

FindTableWidget::FindTableWidget(QWidget *parent) : QWidget(parent)
{
    // По факту объект этого класса имеется в единичном экземпляре. Такой объект сам задает себе имя
    this->setObjectName("findTableWidget");

    setupUI();
    setupModels();
    setupSignals();
    assembly();

    clearAll();
}

FindTableWidget::~FindTableWidget(void)
{

}

void FindTableWidget::setupUI(void)
{
    findTableView=new QTableView(this);
    findTableView->setObjectName("findTableView");
    findTableView->setMinimumSize(1,1);
    findTableView->horizontalHeader()->hide();

    // Установка высоты строки с принудительной стилизацией (если это необходимо),
    // так как стилизация через QSS для элементов QTableView полноценно не работает
    // У таблицы есть вертикальные заголовки, для каждой строки, в которых отображается номер строки.
    // При задании высоты вертикального заголовка, высота применяется и для всех ячеек в строке.
    findTableView->verticalHeader()->setDefaultSectionSize ( findTableView->verticalHeader()->minimumSectionSize () );
    int height=AppContext::instance().appConfig()->uiSection()->getUglyQssReplaceHeightForTableView();
    if(height!=0)
        findTableView->verticalHeader()->setDefaultSectionSize( height );
    if(AppContext::instance().appConfig()->uiSection()->getInterfaceMode()=="mobile")
        findTableView->verticalHeader()->setDefaultSectionSize( CssHelper::getCalculateIconSizePx() );

    // Устанавливается режим что могут выделяться только строки
    // а не отдельный item таблицы
    findTableView->setSelectionBehavior(QAbstractItemView::SelectRows);

    // Устанавливается режим что редактирование невозможно
    findTableView->setEditTriggers(QAbstractItemView::NoEditTriggers);

    // Настройка области виджета для кинетической прокрутки
    GestureHelper::setKineticScrollArea( qobject_cast<QAbstractItemView*>(findTableView) );
}

void FindTableWidget::setupModels(void)
{
    // Создается модель табличных данных
    findTableModel=new QStandardItemModel(this);

    // Модель привязывается к виду
    findTableView->setModel(findTableModel);
}

void FindTableWidget::setupSignals(void)
{
    connect(findTableView, &QTableView::activated, this, &FindTableWidget::selectCell);
}

void FindTableWidget::assembly(void)
{
    QHBoxLayout *central_layout=new QHBoxLayout();

    central_layout->addWidget(findTableView);
    central_layout->setContentsMargins(0,0,0,0); // Границы убираются

    this->setLayout(central_layout);
}

void FindTableWidget::updateColumnsWidth(void)
{
    findTableView->horizontalHeader()->resizeSections(QHeaderView::ResizeToContents);
    findTableView->hide();
    findTableView->show();
}

void FindTableWidget::clearAll(void)
{
    // Модель таблицы очищается
    findTableModel->setRowCount(0);
    findTableModel->setColumnCount(0);

    // В модели таблицы устанавливаются две колонки Path и Title
    findTableModel->setColumnCount(2);

    // В модели устанавливаются заголовки колонок
    QStringList list;
    list << tr("Title") << tr("Details");
    findTableModel->setHorizontalHeaderLabels(list);

    findTableView->horizontalHeader()->resizeSections(QHeaderView::ResizeToContents);
    findTableView->horizontalHeader()->setStretchLastSection(true);
}

// Заголовки колонок новым языком. Строки результатов не трогаются
void FindTableWidget::retranslateUi(void)
{
    QStringList list;
    list << tr("Title") << tr("Details");
    findTableModel->setHorizontalHeaderLabels(list);
}

void FindTableWidget::addRow(QString title, QString branchName, QString tags, QStringList path, QString recordId, bool isBranch, bool semantic)
{
    int i=findTableModel->rowCount();

    findTableModel->insertRow(i);

    // Принудительная стилизация, так как стилизация через QSS для элементов QTableView полноценно не работает
    // int height=mytetraconfig.getUglyQssReplaceHeightForTableView();
    // if(height!=0)
    //  findTableView->setRowHeight(i, height);

    // Заголовок (название) записи
    QStandardItem *item_title=new QStandardItem();
    item_title->setText(title);

    // В ячейке заголовка также хранится информация о пути к ветке
    // и номере записи в таблице конечных записей
    item_title->setData(QVariant(path), USER_ROLE_PATH);
    item_title->setData(QVariant(recordId), USER_ROLE_RECORD_ID);
    item_title->setData(QVariant(isBranch), USER_ROLE_IS_BRANCH);
    item_title->setData(QVariant(semantic), USER_ROLE_SEMANTIC);

    // Информация о записи
    QStandardItem *item_info=new QStandardItem();
    QString info;
    tags=tags.trimmed();
    if(tags.length()>0)
        item_info->setText(branchName+" ("+tags+")");
    else
        item_info->setText(branchName);

    findTableModel->setItem(i, 0, item_title);
    findTableModel->setItem(i, 1, item_info);
}

int FindTableWidget::getRowCount()
{
    return findTableModel->rowCount();
}

void FindTableWidget::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);

    if(overdrawMessage.length()>0)
    {
        QPainter painter(this);
        painter.setPen( QApplication::palette().color(QPalette::ToolTipText) );
        painter.drawText(rect(), Qt::AlignCenter, overdrawMessage);
    }
}

void FindTableWidget::setOverdrawMessage(const QString iOverdrawMessage)
{
    overdrawMessage=iOverdrawMessage;

    if(overdrawMessage.length()>0)
        findTableView->hide(); // Скрывается виджет таблицы, потому что он перекрывает выводимую надпись
    else
        findTableView->show();

    // Обновляется внешний вид виджета
    update();
}

// void FindTableWidget::selectCell(int row, int column)
void FindTableWidget::selectCell(const QModelIndex & index)
{
    QStandardItem *clickItem=findTableModel->itemFromIndex(index);
    QStandardItem *item=findTableModel->item(clickItem->row(), 0); // Данные находятся в самом левом столбце с индексом 0

    // Выясняется путь к ветке и номер в таблице конечных записей
    QStringList path=item->data(USER_ROLE_PATH).toStringList();
    QString recordId=item->data(USER_ROLE_RECORD_ID).toString();

    qDebug() << "Get path to record:" << path;

    // Редактор переводится в режим отображения текста записи (а не приаттаченных файлов)
    MetaEditor *edView=find_object<MetaEditor>("editorScreen");
    edView->switchToEditorLayout();

    find_object<MainWindow>("mainwindow")->setTreeAndRecordtablePositions(path, recordId);

    // Прыжок включен и строка это запись (а не ветка) и не семантика:
    // открыть поиск внутри заметки и прыгнуть к первому совпадению.
    // Галка поиска по тексту не проверяется: слова запроса ищутся
    // в тексте в любом случае. Совпадений нет - заметка просто
    // открывается с начала.
    // Повторный клик шагает дальше: прыжок всегда идет от курсора.
    // Семантика сюда не заходит: совпадение там по смыслу, а прыжок
    // по словам дал бы мусор ("то" из "что-то" — 114 подсветок)
    if(item->data(USER_ROLE_IS_BRANCH).toBool()==false &&
       item->data(USER_ROLE_SEMANTIC).toBool()==false)
    {
        FindScreen *findScreen=find_object<FindScreen>("findScreenDisp");

        if(findScreen!=nullptr && findScreen->isJumpToNoteEnabled())
        {
            QStringList words=findScreen->getSearchWordList();

            if(!words.isEmpty() &&
               !edView->jumpToFirstMatch(words, findScreen->isJumpFirstWordOnly()))
                edView->setCursorPosition(0);
        }
    }
    else if(item->data(USER_ROLE_SEMANTIC).toBool())
    {
        // Семантика: слов запроса в тексте может не быть, прыгать некуда.
        // Подсветка прошлого поиска сбрасывается, иначе движок
        // переподсветил бы ее в новой заметке. Открывается с начала
        edView->clearFindState();
        edView->setCursorPosition(0);
    }
}

