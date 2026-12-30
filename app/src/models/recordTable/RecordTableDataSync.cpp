#include <QDir>

#include "Record.h"
#include "RecordTableData.h"
#include "models/tree/TreeItem.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/sync/SyncSidecar.h"
#include "libraries/AppContext.h"
#include "libraries/WalkHistory.h"
#include "libraries/FtsTextIndex.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"


// Удаление записи для синка: как deleteRecord, но с результатом
// и tombstone в сайдкар (нужен мультихабу и опоздавшим).
// Порт с develop-v1-sync (feat/614) + heavy-учёт (поддеревья,
// FTS, AppContext вместо глобалей)
bool RecordTableData::deleteSyncedRecord(int i)
{
    qDebug() << "Try delete synced record num " << i << " table count " << tableData.size();

    // Нельзя удалять с недопустимым индексом
    if(i<0 || i>=tableData.size())
        return false;

    // Id запоминается до удаления: FTS-индекс чистится в конце
    const QString removedId=getField("id", i);

    // Имя директории хранения записи проверяется на пустоту.
    // Пустое имя приведет к тому, что под удаление попадет сама директория base
    // со всем содержимым базы знаний, так как будет удаляться по пути "base/"
    QString recordDirName=getField("dir",i);

    if(recordDirName.isEmpty())
    {
        qWarning() << "RecordTableData::deleteSyncedRecord() : the record has no dir field, there is nothing to remove";
    }
    else
    {
        // Путь к директории записи должен оставаться внутри директории base,
        // иначе значение поля dir вида ".." уведет удаление за пределы базы
        QString baseDirName=QDir::cleanPath( AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base" );
        QString dirForDelete=QDir::cleanPath( baseDirName+"/"+recordDirName );

        if(dirForDelete==baseDirName || !dirForDelete.startsWith(baseDirName+"/"))
        {
            qWarning() << "RecordTableData::deleteSyncedRecord() : the dir field points outside the base directory:" << recordDirName;
            // Не удаляем запись, иначе потеряем файлы, которые не смогли убрать
            return false;
        }
        else
        {
            // Удаление директории и файлов внутри, с сохранением в резервной директории.
            // Heavy-вариант helper'а void: неустранимая ошибка роняет программу
            // (criticalError внутри), как и обычный deleteRecord
            qDebug() << "Remove dir " << dirForDelete;
            DiskHelper::removeDirectoryToTrash(dirForDelete);
        }
    }

    // Удаление позиции курсора из истории
    QString id=getField("id", i);
    if(id.length()>0)
        AppContext::instance().walkHistory()->removeHistoryData(id);

    // Удаляется элемент
    tableData.removeAt(i);
    qDebug() << "Delete synced record succesfull";

    // Рекурсивный итог ветки: -1 себе и всем родителям
    if(treeItem!=nullptr)
        treeItem->addSubtreeDelta(-1);

    // Синк-сайдкар: tombstone вместо записи
    SyncSidecar::forgetNote(id);

    // FTS-индекс чистится от удаленной записи
    if(!removedId.isEmpty())
        AppContext::instance().ftsTextIndex()->remove(removedId);

    bumpMembershipGeneration();
    return true;
}


// Изъятие записи из таблицы без диска/корзины/сайдкара (переезд
// записи между ветками по синку): запись целиком в out, файлы
// на диске не трогаются (dir сохраняется). Представление обновляет
// вызывающий. false — плохой pos.
// Порт с develop-v1-sync (feat/614) + heavy-учёт поддеревьев
bool RecordTableData::takeRecordForMove(int pos, Record &out)
{
    if(pos<0 || pos>=(int)tableData.size())
        return false;

    out=tableData.at(pos);
    tableData.removeAt(pos);

    // История перемещений по записям: изъятой позиции больше нет
    AppContext::instance().walkHistory()->removeHistoryData(out.getNaturalFieldSource(QStringLiteral("id")));

    // Рекурсивный итог ветки: -1 себе и всем родителям
    if(treeItem!=nullptr)
        treeItem->addSubtreeDelta(-1);

    bumpMembershipGeneration();
    return true;
}


// Добавление записи с готовым id (синк): данные уже лежат на диске
// как надо (включая шифртекст), преобразования не нужны.
// Возвращает позицию. Представление обновляет вызывающий.
// Порт с develop-v1-sync (feat/614) + heavy-учёт поддеревьев
int RecordTableData::appendSyncedRecord(const Record &record)
{
    tableData << record;
    bumpMembershipGeneration();

    // Рекурсивный итог ветки: +1 себе и всем родителям
    if(treeItem!=nullptr)
        treeItem->addSubtreeDelta(1);

    return tableData.size()-1;
}
