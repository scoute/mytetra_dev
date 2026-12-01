#include "KnowTreeModel.h"
#include "TreeItem.h"


// Создание ветки из синка: id и поля сохраняются как есть
// (включая шифртекст), авто-шифрования нет. Пустой parentId — корень.
// Возвращает id или пусто при ошибке.
// Порт с develop-v1-sync (feat/614): логика 1:1, skipAutoEncrypt
// добавлен в heavy-версию addNewBranch тем же юнитом
QString KnowTreeModel::createSyncedBranch(const QString &parentId,
                                          const QMap<QString, QString> &fields)
{
    const QString id=fields.value(QStringLiteral("id"));

    if(id.isEmpty())
        return QString();

    TreeItem *parent=nullptr;

    if(parentId.isEmpty())
        parent=rootItem;
    else
        parent=getItemById(parentId);

    if(parent==nullptr)
        return QString();

    // Виды узнают о новой ветке сразу (иначе дерево на хабе молчит
    // до конца синка: приём шёл в обход beginInsertRows).
    const QModelIndex parentIndex=getIndexByItem(parent);
    beginInsertRows(parentIndex, parent->childCount(), parent->childCount());
    QMap<QString, QString> branchFields=fields;
    addNewBranch(parent, branchFields, true);
    endInsertRows();

    TreeItem *created=getItemById(id);

    if(created==nullptr)
        return QString();

    // addNewBranch пропускает crypt и неизвестные поля (GUI-путь),
    // а хеш ветки считается по ВСЕМ полям: досылаем поля слепо целиком,
    // иначе создание никогда не сойдется с пиром по хешу.
    // crypt="1" ставим тем же слепым способом: setField пришлось бы
    // шифровать уже готовый шифртекст (см. SyncNoteIo::applyBranch)
    QMap<QString, QString> rawFields=fields;
    rawFields.insert(QStringLiteral("id"), id);
    created->setAllFieldDirect(rawFields);

    return id;
}


// Переезд ветки из синка: смена родителя с сохранением id и поддерева.
// Пустой parentId — корень. false — ветки/родителя нет, тот же
// родитель, цикл. Виды уведомляются через begin/endMoveRows.
// Порт с develop-v1-sync (feat/614): relinkTo заменён heavy-примитивом
// moveChildTo, плюс heavy-учёт поддеревьев и id-индекса как в moveBranch
bool KnowTreeModel::moveSyncedBranch(const QString &id,
                                     const QString &newParentId)
{
    TreeItem *item=getItemById(id);

    if(item==nullptr || item==rootItem)
        return false;

    TreeItem *newParent=newParentId.isEmpty()
        ? rootItem : getItemById(newParentId);

    if(newParent==nullptr)
        return false;

    if(newParent==item->parent())
        return true; // уже там

    // Цикл проверяем ДО beginMoveRows: иначе вид получил бы уведомление
    // о переносе, которого не было (рассинхрон строк).
    // Синк может прислать parent-потомка
    for(TreeItem *p=newParent; p!=nullptr; p=p->parent())
        if(p==item)
        {
            qWarning() << "moveSyncedBranch: cycle detected for" << id
                       << "under" << newParentId;
            return false;
        }

    TreeItem *oldParent=item->parent();

    const QModelIndex srcParentIndex=getIndexByItem(oldParent);
    const QModelIndex dstParentIndex=getIndexByItem(newParent);

    // Невалидный индекс нормален только для корня (верхний уровень);
    // в остальных случаях — битые указатели, двигать нельзя
    if((!srcParentIndex.isValid() && oldParent!=rootItem)
       || (!dstParentIndex.isValid() && newParent!=rootItem))
        return false;

    beginMoveRows(srcParentIndex, item->childNumber(), item->childNumber(),
                  dstParentIndex, newParent->childCount());

    const bool ok=oldParent->moveChildTo(item->childNumber(),
                                         newParent,
                                         newParent->childCount());

    endMoveRows();

    if(ok)
    {
        // Учёт как в moveBranch: итог переехавшей подветки не меняется,
        // цепочки старого и нового родителей пересчитываются
        const int moved=item->subtreeRecordCount();
        oldParent->addSubtreeDelta(-moved);
        newParent->addSubtreeDelta(moved);

        // Пути веток сменились: id-индекс в пересборку
        m_idIndexDirty=true;
    }

    return ok;
}


// Корень дерева для обхода (напр. построение sync-манифеста).
// Сам корневой псевдо-элемент (id "0") не синхронизируется.
// Порт с develop-v1-sync (feat/614)
const TreeItem *KnowTreeModel::getRootItemPublic(void) const
{
    return getRootItem();
}
