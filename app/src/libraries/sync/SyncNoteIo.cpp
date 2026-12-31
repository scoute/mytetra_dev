#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QDateTime>
#include <QJsonArray>
#include <QModelIndex>
#include <QModelIndexList>
#include <QSet>

#include <cstdio>

#include "SyncNoteIo.h"
#include "SyncDebug.h"
#include "SyncSidecar.h"
#include "SyncManifest.h"
#include "SyncValidation.h"
#include "libraries/AppContext.h"
#include "libraries/FixedParameters.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/helpers/UniqueIdHelper.h"
#include "models/appConfig/AppConfigStorage.h"
#include "models/tree/KnowTreeModel.h"
#include "models/tree/TreeItem.h"
#include "models/recordTable/Record.h"
#include "models/recordTable/RecordTableData.h"
#include "models/attachTable/AttachTableData.h"
#include "models/attachTable/Attach.h"
#include "libraries/TrashMonitoring.h"


namespace SyncNoteIo
{

// Канонический crypt: приложение пишет "" (или вовсе без атрибута),
// старые базы — "0". Семантика одна (не "1" = не шифровано), и хеш
// обязан считать их равными, иначе вечные фантомные расхождения:
// хеш с "0" никогда не сойдется с хешем с "". Нормализация — в одной
// точке, внутри hashBranchFields ниже; здесь только для сравнений
static QString normCrypt(const QString &crypt)
{    SYNC_TRACE();

    return (crypt==QStringLiteral("0")) ? QString() : crypt;
}


namespace
{

// Собрать id поддерева: сама ветка, все подветки и все их записи.
// Нужно ДО удаления (после элементы недоступны). Записи — через модель,
// ветки — рекурсией по детям
void collectSubtreeIds(KnowTreeModel *model, TreeItem *item,
                       QStringList &branches, QStringList &records)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    if(model==nullptr || item==nullptr)
        return;

    branches << item->getField(QStringLiteral("id"));

    const QSharedPointer< QSet<QString> > ownRecords=
        model->getRecordsIdList(item);

    if(!ownRecords.isNull())
        for(const QString &recordId : ownRecords->values())
            records << recordId;

    for(int i=0; i<item->childCount(); ++i)
        collectSubtreeIds(model, item->child(i), branches, records);
}

QByteArray readBytes(const QString &path, bool &ok)
{    SYNC_TRACE();

    QFile file(path);
    ok=file.open(QIODevice::ReadOnly);

    if(!ok)
        return QByteArray();

    return file.readAll();
}


bool writeBytesAtomic(const QString &path, const QByteArray &data)
{    SYNC_TRACE();

    QDir().mkpath(QFileInfo(path).absolutePath());

#ifdef Q_OS_UNIX
    // QSaveFile делает fdatasync на каждый файл. На синке это тысячи
    // маленьких заметок: диск упирается в fsync, а не в объём данных.
    // Пишем во временный файл и атомарно переименовываем (rename):
    // целостность при падении процесса сохраняется, а синк ускоряется
    // на порядок. Данные после потери питания при необходимости
    // доберутся с хаба.
    const QString tmp=path+QStringLiteral(".sync-tmp");
    QFile file(tmp);

    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    if(file.write(data)!=data.size())
    {
        file.close();
        QFile::remove(tmp);
        return false;
    }

    if(!file.flush())
    {
        file.close();
        QFile::remove(tmp);
        return false;
    }

    file.close();

    if(::rename(QFile::encodeName(tmp).constData(),
                QFile::encodeName(path).constData())!=0)
    {
        QFile::remove(tmp);
        return false;
    }

    // Файлы базы — только владелец (fix/406)
    QFile::setPermissions(path, QFile::ReadUser | QFile::WriteUser);

    return true;
#else
    QSaveFile file(path);

    if(!file.open(QIODevice::WriteOnly))
        return false;

    if(file.write(data)!=data.size())
        return false;

    if(!file.commit())
        return false;

    QFile::setPermissions(path, QFile::ReadUser | QFile::WriteUser);

    return true;
#endif
}

// Запись с контрольным чтением: диск/ФС могут принять байты, но
// вернуть не то (сбой, обрыв, ошибка провайдера). Одна повторная
// попытка, затем ошибка элемента — синк не должен считать файл
// записанным, если содержимое не совпало.
bool writeBytesVerified(const QString &path, const QByteArray &data)
{
    for(int attempt=0; attempt<2; ++attempt)
    {
        if(!writeBytesAtomic(path, data))
            continue;

        // Сверяем хеши, а не читаем файл целиком в память: вложения
        // могут быть большими
        const QString expected=SyncManifestBuilder::sha256Bytes(data);
        const QString actual=SyncManifestBuilder::sha256File(path);

        if(!expected.isEmpty() && actual==expected)
            return true;

        syncDbg(QStringLiteral("verify failed after write: ")+path
                +QStringLiteral(" attempt ")+QString::number(attempt+1));
    }

    return false;
}

} // namespace


QJsonObject serializeNote(KnowTreeModel *model, const QString &tetradir,
                          const QString &id, const QString &branchId)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1 model=%2").arg(id, syncPtr(model)));

    QJsonObject answer;

    if(model==nullptr || id.isEmpty())
    {
        answer[QStringLiteral("error")]=QStringLiteral("bad id");
        return answer;
    }

    Record *record=nullptr;

    // Подсказка branch из манифеста: ищем в конкретной таблице, без
    // обхода всего дерева (на 7k записей это было O(n) на каждую заметку)
    if(!branchId.isEmpty())
    {
        TreeItem *branchItem=model->getItemById(branchId);

        if(branchItem!=nullptr)
        {
            RecordTableData *hintTable=branchItem->recordtableGetTableData();

            if(hintTable!=nullptr)
            {
                const int hintPos=hintTable->getPosById(id);

                if(hintPos>=0)
                    record=hintTable->getRecord(hintPos);
            }
        }
    }

    if(record==nullptr)
        record=model->getRecord(id);

    if(record==nullptr)
    {
        answer[QStringLiteral("error")]=QStringLiteral("not found");
        return answer;
    }

    answer[QStringLiteral("id")]=id;
    answer[QStringLiteral("crypt")]=
        (record->getNaturalFieldSource(QStringLiteral("crypt"))==QStringLiteral("1"));

    // Синхронизируются только натуральные поля (см. SyncManifestBuilder:
    // вычислимые hasAttach/attachCount роняют criticalError).
    // dir/file нужны приему для пути текста (base/dir/file),
    // crypt — чтобы новая запись создавалась с тем же флагом,
    // id — чтобы втянутая запись не осталась без ид (иначе следующая
    // сессия видит фантом "" и падает в serialize через "bad id")
    static const char *fieldNames[] = {
        "id", "name", "author", "url", "tags", "ctime",
        "block", "dir", "file", "crypt"
    };

    QJsonObject fields;

    for(const char *field : fieldNames)
    {
        const QString name=QString::fromLatin1(field);
        const QString value=record->getNaturalFieldSource(name);

        // Канонические пустые crypt/block не передаем: само приложение
        // такие атрибуты не пишет, а прием вставил бы их в XML пустыми —
        // побайтовое расхождение баз без разницы в данных
        if((name==QStringLiteral("crypt") || name==QStringLiteral("block"))
           && value.isEmpty())
            continue;

        fields.insert(name, value);
    }

    answer[QStringLiteral("fields")]=fields;

    const QString dir=record->getNaturalFieldSource(QStringLiteral("dir"));
    const QString file=record->getNaturalFieldSource(QStringLiteral("file"));
    const QString textPath=tetradir+QStringLiteral("/base/")
                           +dir+QStringLiteral("/")+file;

    bool ok=false;
    const QByteArray textBytes=readBytes(textPath, ok);

    if(!ok)
    {
        answer[QStringLiteral("error")]=QStringLiteral("no text");
        return answer;
    }

    // mtime/hash для adopt на принимающей стороне.
    // Хеш — по отправляемым байтам (fix/628): протухший entry (файл
    // новее записи — прямые дописки мимо сейва) иначе дал бы чужой
    // хеш + наши байты, и пир упал бы с hash mismatch навсегда.
    // Время — правда файла, если он новее записи
    {
        QString entryHash;
        qint64 entryMtime=0;

        if(SyncSidecar::instance().isLoaded() &&
           SyncSidecar::instance().hasEntry(id))
        {
            const SyncSidecar::Entry e=SyncSidecar::instance().entry(id);
            entryHash=e.hash;
            entryMtime=e.mtime;
        }

        const qint64 fileMtime=QFileInfo(textPath).lastModified()
                                   .toMSecsSinceEpoch();

        if(entryHash.isEmpty() || fileMtime>entryMtime)
        {
            entryHash=SyncManifestBuilder::sha256Bytes(textBytes);

            if(fileMtime>entryMtime)
                entryMtime=fileMtime;

            SyncSidecar::instance().setEntry(
                id, entryMtime, entryHash, QStringLiteral("note"),
                QString(),
                SyncSidecar::noteContentFeatures(
                    QString::fromUtf8(textBytes)));
        }

        answer[QStringLiteral("mtime")]=entryMtime;
        answer[QStringLiteral("hash")]=entryHash;
    }

    answer[QStringLiteral("text")]=QString::fromLatin1(textBytes.toBase64());

    QJsonArray attaches;
    QStringList attachFileNames;
    AttachTableData attachTable=record->getAttachTable();

    for(int i=0; i<attachTable.size(); ++i)
    {
        const Attach rowAttach=attachTable.getAttach(attachTable.getIdByRow(i));
        const QString attachType=rowAttach.getFieldRaw(QStringLiteral("type"));
        const QString rawCrypt=rowAttach.getFieldRaw(QStringLiteral("crypt"));
        const QString rawName=rowAttach.getFieldRaw(QStringLiteral("fileName"));

        QJsonObject a;
        a[QStringLiteral("id")]=attachTable.getIdByRow(i);
        a[QStringLiteral("type")]=attachType;

        // Сырые поля для нового пира: шифрованный аттач без введённого
        // пароля едет как есть, с crypt=1 и шифртекстом имени/ссылки.
        // Старые ключи file/link остаются для совместимости
        if(!rawName.isEmpty())
            a[QStringLiteral("displayName")]=rawName;

        if(rawCrypt==QStringLiteral("1"))
            a[QStringLiteral("crypt")]=rawCrypt;

        // Ссылка — не файл: контента нет, цель может вообще не существовать
        // (внешний путь, URL). Хеш — по строке цели, иначе любая ссылка
        // роняла бы всю сессию через "no attach file"
        if(attachType==QStringLiteral("link"))
        {
            const QString link=rowAttach.getField(QStringLiteral("link"));
            a[QStringLiteral("file")]=rowAttach.getField(QStringLiteral("fileName"));
            a[QStringLiteral("link")]=link;
            a[QStringLiteral("linkRaw")]=rowAttach.getFieldRaw(QStringLiteral("link"));
            a[QStringLiteral("size")]=attachTable.getFileSize(i);
            a[QStringLiteral("data")]=QString();
            attaches.append(a);
            continue;
        }

        // Тип обязан быть известным: getAbsoluteInnerFileName на мусоре
        // делает criticalError (в headless — смерть всей сессии), а синк
        // обязан пропускать битую запись, а не падать (см. skipItem)
        if(attachType!=QStringLiteral("file"))
        {
            answer[QStringLiteral("error")]=QStringLiteral("bad attach type");
            return answer;
        }

        // Файл ищем по id/всем схемам: у шифрованной записи без пароля
        // getField("fileName") пуст, а getAbsoluteInnerFileName дал бы
        // несуществующий путь без расширения
        const QString absPath=rowAttach.getExistingInnerFileFullName();
        const QByteArray data=readBytes(absPath, ok);

        if(absPath.isEmpty() || !ok)
        {
            answer[QStringLiteral("error")]=QStringLiteral("no attach file");
            return answer;
        }

        a[QStringLiteral("file")]=QFileInfo(absPath).fileName();
        a[QStringLiteral("link")]=QString();
        a[QStringLiteral("size")]=data.size();
        a[QStringLiteral("hash")]=SyncManifestBuilder::sha256Bytes(data);
        a[QStringLiteral("data")]=QString::fromLatin1(data.toBase64());
        attaches.append(a);
        attachFileNames << a.value(QStringLiteral("file")).toString();
    }

    answer[QStringLiteral("attaches")]=attaches;

    // Прочие файлы каталога заметки (инлайн-картинки и т.п.): про них
    // нет данных в mytetra.xml (они не в <files> записи), и без явной
    // передачи они не доезжают вовсе — белые квадраты в заметке после
    // синка. Шлем все файлы каталога, кроме текста и файлов аттачей.
    // Хеш заметки остается текстовым: HTML включает ссылки на картинки,
    // любое изменение картинок меняет текст -> пересинк; сами файлы
    // картинок неизменяемы (редактор пишет их только при отсутствии)
    {
        const QDir noteDir=QDir(QFileInfo(textPath).absolutePath());
        const QStringList entries=noteDir.entryList(QDir::Files | QDir::Hidden,
                                                    QDir::Name);
        QJsonArray dirFiles;

        for(const QString &name : entries)
        {
            if(name==file || attachFileNames.contains(name))
                continue;

            bool have=false;
            const QByteArray data=readBytes(noteDir.absoluteFilePath(name), have);

            if(!have)
                continue;

            QJsonObject dirFile;
            dirFile[QStringLiteral("file")]=name;
            dirFile[QStringLiteral("size")]=data.size();
            dirFile[QStringLiteral("hash")]=SyncManifestBuilder::sha256Bytes(data);
            dirFile[QStringLiteral("data")]=
                QString::fromLatin1(data.toBase64());
            dirFiles.append(dirFile);
        }

        answer[QStringLiteral("dirFiles")]=dirFiles;
    }

    return answer;
}


QJsonObject serializeBranch(KnowTreeModel *model, const QString &id)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1 model=%2").arg(id, syncPtr(model)));

    QJsonObject answer;

    if(model==nullptr || id.isEmpty())
    {
        answer[QStringLiteral("error")]=QStringLiteral("bad id");
        return answer;
    }

    TreeItem *item=model->getItemById(id);

    if(item==nullptr)
    {
        answer[QStringLiteral("error")]=QStringLiteral("not found");
        return answer;
    }

    QString parentId;
    TreeItem *parentItem=item->parent();

    if(parentItem!=nullptr)
    {
        const QString parentFieldId=
            parentItem->getField(QStringLiteral("id"));

        if(parentFieldId!=QStringLiteral("0"))
            parentId=parentFieldId;
    }

    answer[QStringLiteral("id")]=id;
    answer[QStringLiteral("parent")]=parentId;

    QJsonObject fields;
    const QMap<QString, QString> allFields=item->getAllFieldsDirect();

    for(auto it=allFields.constBegin(); it!=allFields.constEnd(); ++it)
        fields.insert(it.key(), it.value());

    answer[QStringLiteral("fields")]=fields;

    if(SyncSidecar::instance().isLoaded() &&
       SyncSidecar::instance().hasEntry(id))
    {
        const SyncSidecar::Entry e=SyncSidecar::instance().entry(id);
        answer[QStringLiteral("mtime")]=e.mtime;
        answer[QStringLiteral("hash")]=e.hash;
    }
    else
    {
        // Живьем: mtime неоткуда взять, хеш по полям+родителю.
        // Досчитается при сейве
        answer[QStringLiteral("mtime")]=0;
        answer[QStringLiteral("hash")]=
            SyncSidecar::hashBranchFields(allFields, parentId);
    }

    return answer;
}


QString applyNote(KnowTreeModel *model, const QString &tetradir,
                  const QJsonObject &request,
                  const QHash<QString, QString> *localBranches)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    const QString id=request.value(QStringLiteral("id")).toString();
    const QString branchId=request.value(QStringLiteral("branch")).toString();
    SYNC_CHECKPOINT(QStringLiteral("id=%1 branch=%2").arg(id, branchId));

    if(model==nullptr || id.isEmpty() || branchId.isEmpty())
        return QStringLiteral("bad request");

    TreeItem *branchItem=model->getItemById(branchId);

    if(branchItem==nullptr)
        return QStringLiteral("no branch");

    RecordTableData *table=branchItem->recordtableGetTableData();

    if(table==nullptr)
        return QStringLiteral("no table");

    QJsonObject fields=request.value(QStringLiteral("fields")).toObject();
    QString dir=fields.value(QStringLiteral("dir")).toString();
    QString file=fields.value(QStringLiteral("file")).toString();

    if(dir.isEmpty() || file.isEmpty())
        return QStringLiteral("bad record dir");

    // Пути от пира недоверенные: без проверки dir="../../.." + file
    // перезаписывает произвольные файлы, а «зеркальная уборка» ниже
    // уносит в корзину содержимое произвольного каталога.
    if(!SyncValidation::isSafeRecordDir(dir)
       || !SyncValidation::isSafeFileName(file))
        return QStringLiteral("unsafe record path");

    // Аттачи проверяем ДО любой записи на диск: тип обязан быть
    // file/link (на неизвестном Attach::setField делает criticalError),
    // имя файла — безопасным.
    const QJsonArray attaches=request.value(QStringLiteral("attaches")).toArray();

    for(const QJsonValue &value : attaches)
    {
        const QJsonObject a=value.toObject();
        const QString type=a.value(QStringLiteral("type")).toString();

        if(type!=QStringLiteral("file") && type!=QStringLiteral("link"))
            return QStringLiteral("bad attach type");

        // id вложения подставляется в имя файла на диске (Attach):
        // traversal-id читал бы/перезаписывал файлы вне каталога
        // записи (fix/390)
        if(!SyncValidation::isSafeFileName(a.value(QStringLiteral("id")).toString()))
            return QStringLiteral("bad attach id");

        if(type==QStringLiteral("file")
           && !SyncValidation::isSafeFileName(a.value(QStringLiteral("file")).toString()))
            return QStringLiteral("bad attach file");
    }

    if(request.contains(QStringLiteral("dirFiles")))
        for(const QJsonValue &value : request.value(QStringLiteral("dirFiles")).toArray())
            if(!SyncValidation::isSafeFileName(value.toObject().value(QStringLiteral("file")).toString()))
                return QStringLiteral("bad note file");

    // Если есть индекс локального манифеста, не сканируем всё дерево:
    // записи нет в индексе — она новая; есть — сразу знаем старую ветку
    const bool haveIndex=(localBranches!=nullptr);
    const bool knownLocal=haveIndex && localBranches->contains(id);
    const QString knownBranch=knownLocal ? localBranches->value(id)
                                         : QString();

    int pos=-1;

    if(!haveIndex || !knownLocal || knownBranch==branchId)
        pos=table->getPosById(id);

    QStringList curPath;
    QString moveFromBranch;
    bool needMove=false;

    if(knownLocal)
    {
        // Запись есть в индексе, но не в целевой таблице — она
        // переехала в другую ветку
        if(pos<0 && knownBranch!=branchId)
        {
            needMove=true;
            moveFromBranch=knownBranch;
        }
    }
    else if(!haveIndex && pos<0)
    {
        // Старый путь, когда индекса локального манифеста нет:
        // полный поиск по дереву (серверный приём пушей и т.п.)
        curPath=model->getRecordPath(id);
        needMove=(!curPath.isEmpty() && curPath.last()!=branchId);

        if(needMove)
            moveFromBranch=curPath.last();
    }

    // Проверки ДО записи на диск: иначе при отказе (смена шифрования)
    // файлы уже перезаписаны, а модель/сайдкар старые — молчаливое
    // расхождение навсегда (сайдкар приоритетнее живого хеша)
    if(pos>=0 && !needMove)
    {
        // Смена флага шифрования через синк запрещена (как у веток):
        // расшифровать без пароля нечем, молча портить нельзя
        Record *existing=table->getRecord(pos);

        if(existing==nullptr)
            return QStringLiteral("record lost");

        const QString oldCrypt=
            existing->getNaturalFieldSource(QStringLiteral("crypt"));
        const QString newCrypt=fields.value(QStringLiteral("crypt")).toString();

        // "" и "0" — одно и то же (не шифровано), см. normCrypt
        if(normCrypt(oldCrypt)!=normCrypt(newCrypt))
            return QStringLiteral("crypt change unsupported");
    }

    if(needMove)
    {
        // Переезд записи между ветками: изъять из старой таблицы
        // (без диска/корзины/сайдкара — это не удаление) и добавить
        // в новую. Файлы лежат в dir записи и не трогаются
        TreeItem *oldBranch=model->getItemById(moveFromBranch);

        if(oldBranch==nullptr)
            return QStringLiteral("no old branch");

        RecordTableData *oldTable=oldBranch->recordtableGetTableData();

        if(oldTable==nullptr)
            return QStringLiteral("no old table");

        const int oldPos=oldTable->getPosById(id);

        if(oldPos<0)
            return QStringLiteral("record lost");

        Record moving;

        if(!oldTable->takeRecordForMove(oldPos, moving))
            return QStringLiteral("record lost");

        // Смена шифрования при переезде — тот же запрет. Запись уже
        // изъята (старой позиции нет): кладем в новую как есть, диск
        // не тронут, данные целы; сессия повторит и сойдется
        const QString oldCrypt=
            moving.getNaturalFieldSource(QStringLiteral("crypt"));
        const QString newCrypt=fields.value(QStringLiteral("crypt")).toString();

        if(normCrypt(oldCrypt)!=normCrypt(newCrypt))
        {
            syncDbg(QStringLiteral("applyNote %1: re-append moved record to branch table=%2")
                .arg(id, syncPtr(table)));
        table->appendSyncedRecord(moving);
            return QStringLiteral("crypt change unsupported");
        }

        table->appendSyncedRecord(moving);
    }

    const QByteArray textBytes=
        QByteArray::fromBase64(request.value(QStringLiteral("text"))
                               .toString().toLatin1());

    // Привязка каталога к записи (fix/360): существующей записи пир
    // не диктует dir/file — файлы лежат по локальным полям, а чужим
    // "зеркалом" каталога можно было снести чужую заметку. Новой
    // записи каталог обязан начинаться с её id (legacy=id, hybrid=id_*)
    {
        const int existingPos=table->getPosById(id);

        if(existingPos>=0)
        {
            Record *existing=table->getRecord(existingPos);

            if(existing!=nullptr)
            {
                dir=existing->getNaturalFieldSource(QStringLiteral("dir"));
                file=existing->getNaturalFieldSource(QStringLiteral("file"));
                fields.insert(QStringLiteral("dir"), dir);
                fields.insert(QStringLiteral("file"), file);
            }
        }
        else if(dir!=id && !dir.startsWith(id+QStringLiteral("_")))
        {
            return QStringLiteral("dir not bound to record id");
        }
    }

    const QString baseDir=QDir::cleanPath(tetradir+QStringLiteral("/base"));
    const QString basePath=QDir::cleanPath(
        baseDir+QStringLiteral("/")+dir+QStringLiteral("/")+file);

    if(!basePath.startsWith(baseDir+QStringLiteral("/")))
        return QStringLiteral("unsafe record path");

    // Хеш из манифеста — контроль того, что текст доехал не только
    // целым по TLS, но и совпадает с тем, что обещала запись
    const QString expectedHash=request.value(QStringLiteral("hash")).toString();

    if(!expectedHash.isEmpty()
       && SyncManifestBuilder::sha256Bytes(textBytes)
              .compare(expectedHash, Qt::CaseInsensitive)!=0)
        return QStringLiteral("text hash mismatch");

    // Превалидация ВСЕХ файлов до записи текста (fix/403): раньше
    // текст и первые вложения уже лежали на диске, когда второе
    // вложение не сходилось по хешу, — диск и модель расходились.
    // Декодируем и сверяем hash/size вложений и dirFiles здесь;
    // циклы записи ниже сверяют повторно (дешевле, чем откат)
    for(const QJsonValue &value : attaches)
    {
        const QJsonObject a=value.toObject();

        if(a.value(QStringLiteral("type")).toString()==QStringLiteral("link"))
            continue;

        const QByteArray data=QByteArray::fromBase64(
            a.value(QStringLiteral("data")).toString().toLatin1());
        const QString attachHash=a.value(QStringLiteral("hash")).toString();

        if(!attachHash.isEmpty()
           && SyncManifestBuilder::sha256Bytes(data)
                  .compare(attachHash, Qt::CaseInsensitive)!=0)
            return QStringLiteral("attach hash mismatch");

        if(a.contains(QStringLiteral("size"))
           && data.size()!=a.value(QStringLiteral("size")).toVariant().toLongLong())
            return QStringLiteral("attach size mismatch");
    }

    if(request.contains(QStringLiteral("dirFiles")))
        for(const QJsonValue &value : request.value(QStringLiteral("dirFiles")).toArray())
        {
            const QJsonObject dirFile=value.toObject();

            if(dirFile.value(QStringLiteral("file")).toString().isEmpty())
                continue;

            const QByteArray data=QByteArray::fromBase64(
                dirFile.value(QStringLiteral("data")).toString().toLatin1());
            const QString dirHash=dirFile.value(QStringLiteral("hash")).toString();

            if(!dirHash.isEmpty()
               && SyncManifestBuilder::sha256Bytes(data)
                      .compare(dirHash, Qt::CaseInsensitive)!=0)
                return QStringLiteral("dir file hash mismatch");

            if(dirFile.contains(QStringLiteral("size"))
               && data.size()!=dirFile.value(QStringLiteral("size")).toVariant().toLongLong())
                return QStringLiteral("dir file size mismatch");
        }

    // Прежний текст уходит в корзину до перезаписи (fix/424): иначе
    // молча проигравшая версия (LWW) исчезала без следа. Копия, а не
    // перенос: старая заметка остается на месте до успешной записи новой
    if(QFile::exists(basePath))
    {
        const QString trashDir=AppContext::instance().appConfig()
                                   ->storageSection()->get_trashdir();

        if(!trashDir.isEmpty() && QDir().mkpath(trashDir))
        {
            const QString backupName=getUniqueId()+QStringLiteral("_")
                                      +QFileInfo(basePath).fileName();
            const QString backupPath=trashDir+QStringLiteral("/")+backupName;

            if(QFile::copy(basePath, backupPath))
            {
                QFile::setPermissions(backupPath,
                                      QFile::ReadUser | QFile::WriteUser);

                if(AppContext::instance().trashMonitoring()!=nullptr)
                    AppContext::instance().trashMonitoring()->addFile(backupName);
            }
            else
                qWarning() << "apply note" << id
                           << ": cannot back up previous text to trash";
        }
    }

    SYNC_CHECKPOINT(QStringLiteral("before write text ")+basePath);
    if(!writeBytesVerified(basePath, textBytes))
        return QStringLiteral("cannot write text (verify)");
    SYNC_CHECKPOINT(QStringLiteral("after write text"));

    for(const QJsonValue &value : attaches)
    {
        const QJsonObject a=value.toObject();

        // Ссылка — файла нет, писать нечего: только строка таблицы.
        // Писать пустой data в файл цели было бы порчей чужого пути
        if(a.value(QStringLiteral("type")).toString()==QStringLiteral("link"))
            continue;

        const QByteArray data=
            QByteArray::fromBase64(a.value(QStringLiteral("data"))
                                   .toString().toLatin1());

        // Целостность вложения сверяется с обещанными отправителем
        // hash/size до записи (fix/361); у старых пиров полей нет
        {
            const QString expectedHash=a.value(QStringLiteral("hash")).toString();

            if(!expectedHash.isEmpty()
               && SyncManifestBuilder::sha256Bytes(data)
                      .compare(expectedHash, Qt::CaseInsensitive)!=0)
                return QStringLiteral("attach hash mismatch");

            if(a.contains(QStringLiteral("size"))
               && data.size()!=a.value(QStringLiteral("size")).toVariant().toLongLong())
                return QStringLiteral("attach size mismatch");
        }

        if(!writeBytesVerified(basePath.section(QLatin1Char('/'), 0, -2)
                               +QStringLiteral("/")
                               +a.value(QStringLiteral("file")).toString(), data))
            return QStringLiteral("cannot write attach (verify)");
    }

    // Прочие файлы каталога заметки (инлайн-картинки и т.п.): пишем
    // как есть, слепо. Зеркальное удаление лишних — ТОЛЬКО если поле
    // прислано: у старых пиров его нет, их локальные файлы трогать нельзя
    const QString noteDirPath=QFileInfo(basePath).absolutePath();

    if(request.contains(QStringLiteral("dirFiles")))
    {
        const QJsonArray dirFiles=
            request.value(QStringLiteral("dirFiles")).toArray();
        QSet<QString> keepNames;
        keepNames << file;

        for(const QJsonValue &value : attaches)
        {
            const QJsonObject a=value.toObject();

            if(a.value(QStringLiteral("type")).toString()!=QStringLiteral("link"))
                keepNames << a.value(QStringLiteral("file")).toString();
        }

        for(const QJsonValue &value : dirFiles)
        {
            const QJsonObject dirFile=value.toObject();
            const QString name=dirFile.value(QStringLiteral("file")).toString();

            if(name.isEmpty())
                continue;

            const QByteArray data=QByteArray::fromBase64(
                dirFile.value(QStringLiteral("data")).toString().toLatin1());

            {
                const QString expectedHash=dirFile.value(QStringLiteral("hash")).toString();

                if(!expectedHash.isEmpty()
                   && SyncManifestBuilder::sha256Bytes(data)
                          .compare(expectedHash, Qt::CaseInsensitive)!=0)
                    return QStringLiteral("dir file hash mismatch");

                if(dirFile.contains(QStringLiteral("size"))
                   && data.size()!=dirFile.value(QStringLiteral("size")).toVariant().toLongLong())
                    return QStringLiteral("dir file size mismatch");
            }

            if(!writeBytesVerified(noteDirPath+QStringLiteral("/")+name, data))
                return QStringLiteral("cannot write file (verify)");

            keepNames << name;
        }

        // зеркало: лишние файлы в каталоге убираем в корзину (например,
        // картинку, которую на той стороне удалили)
        const QDir noteDir(noteDirPath);
        const QStringList entries=noteDir.entryList(QDir::Files | QDir::Hidden,
                                                    QDir::Name);

        int removedCount=0;
        int failedCount=0;

        for(const QString &name : entries)
            if(!keepNames.contains(name))
            {
                if(DiskHelper::removeFileToTrash(noteDir.absoluteFilePath(name), false))
                    removedCount++;
                else
                    failedCount++;
            }

        if(removedCount>0)
            syncDbg("apply note "+id+": "+QString::number(removedCount)
                    +" stale file(s) in note dir -> trash");

        if(failedCount>0)
            qWarning() << "apply note" << id << ": cannot move to trash"
                       << failedCount << "stale file(s), kept in place";
    }

    const qint64 remoteMtime=request.value(QStringLiteral("mtime")).toVariant().toLongLong();
    const QString remoteHash=request.value(QStringLiteral("hash")).toString();

    // Render-фичи приславшей стороны (feat/619): журнал хранит их,
    // чтобы следующие манифесты предупреждали пиры без этих фич.
    // У веток фич нет — только у заметок
    QStringList remoteFeatures;

    for(const QJsonValue &v : request.value(QStringLiteral("features")).toArray())
        if(v.isString() && !v.toString().isEmpty())
            remoteFeatures << v.toString();

    // После переезда запись уже в новой таблице: позиция пересчитывается
    const int finalPos=needMove ? table->getPosById(id) : pos;

    if(finalPos>=0)
    {
        // Слепая запись сырого источника (шифротекст как есть, без пароля).
        // table->setField здесь нельзя: для crypt=1 он требует ключ
        // и роняет criticalError-модалку, вешая сервер.
        // Смена шифрования проверена до записи на диск (см. выше)
        {
            Record *record=table->getRecord(finalPos);

            if(record==nullptr)
                return QStringLiteral("record lost");

            // Чужие/старые пиры могли прислать вычислимые поля (hasAttach и т.п.):
            // setField на них роняет criticalError, пропускаем молча.
            // Пустые crypt/block тоже не ставим (канонический XML без них)
            for(auto it=fields.constBegin(); it!=fields.constEnd(); ++it)
            {
                if(!FixedParameters::isRecordFieldNatural(it.key()))
                    continue;

                if((it.key()==QStringLiteral("crypt")
                    || it.key()==QStringLiteral("block"))
                   && it.value().toString().isEmpty())
                    continue;

                record->setNaturalFieldSource(it.key(), it.value().toString());
            }
        }

        {
            Record *record=table->getRecord(finalPos);

            if(record==nullptr)
                return QStringLiteral("record lost");

            // Сырые поля шифрованных ссылок до clear(): старый пир
            // присылает пустой link/displayName (getField без пароля).
            // Затерев локальный шифртекст, потеряли бы цель ссылки
            // навсегда; сохраняем её, если с провода не пришло сырое.
            struct SavedLinkRaw
            {
                QString fileName;
                QString link;
                QString crypt;
            };
            QMap<QString, SavedLinkRaw> savedRaw;

            syncDbg(QStringLiteral("applyNote %1: clear attach table=%2")
                    .arg(id, syncPtr(record->getAttachTablePointer())));
            AttachTableData *attachTable=record->getAttachTablePointer();

            for(int i=0; i<attachTable->size(); ++i)
            {
                const QString savedId=attachTable->getIdByRow(i);
                const Attach old=attachTable->getAttach(savedId);
                SavedLinkRaw raw;
                raw.fileName=old.getFieldRaw(QStringLiteral("fileName"));
                raw.link=old.getFieldRaw(QStringLiteral("link"));
                raw.crypt=old.getFieldRaw(QStringLiteral("crypt"));
                savedRaw.insert(savedId, raw);
            }

            attachTable->clear();
            // clear() обнуляет обратный указатель на запись; без него
            // isRecordCrypt() падает на null, а add/delete вложений
            // перестают отмечать правку в журнале.
            attachTable->setRecord(record);

            for(const QJsonValue &value : attaches)
            {
                const QJsonObject a=value.toObject();
                Attach attach(attachTable);
                const QString attachType=a.value(QStringLiteral("type")).toString();
                const QString attachId=a.value(QStringLiteral("id")).toString();
                // setFieldDirect: сырые значения с провода. setField для
                // ссылки показывает модальный «файл не найден» и теряет
                // поле, а для crypt=1 — шифрует повторно/роняет процесс.
                attach.setFieldDirect(QStringLiteral("id"), attachId);
                attach.setFieldDirect(QStringLiteral("type"), attachType);

                // Новые пиры шлют сырое имя/ссылку и crypt=1 (шифрованный
                // аттач без пароля едет шифртекстом); старые — только
                // file/link, для них прежнее поведение
                QString fileName=a.value(QStringLiteral("displayName")).toString();

                if(fileName.isEmpty())
                    fileName=a.value(QStringLiteral("file")).toString();

                bool keepRawCrypt=false;

                if(attachType==QStringLiteral("link"))
                {
                    QString link=a.value(QStringLiteral("link")).toString();

                    if(a.value(QStringLiteral("crypt")).toString()==QStringLiteral("1")
                       && a.contains(QStringLiteral("linkRaw")))
                        link=a.value(QStringLiteral("linkRaw")).toString();

                    const bool hasSaved=savedRaw.contains(attachId);

                    if(hasSaved)
                    {
                        const SavedLinkRaw old=savedRaw.value(attachId);

                        if(old.crypt==QStringLiteral("1"))
                        {
                            if(fileName.isEmpty() && !old.fileName.isEmpty())
                            {
                                fileName=old.fileName;
                                keepRawCrypt=true;
                            }

                            if(link.isEmpty() && !old.link.isEmpty())
                            {
                                link=old.link;
                                keepRawCrypt=true;
                            }
                        }
                    }

                    if(!link.isEmpty())
                        attach.setFieldDirect(QStringLiteral("link"), link);
                }
                else if(!a.value(QStringLiteral("link")).toString().isEmpty())
                    attach.setFieldDirect(QStringLiteral("link"), a.value(QStringLiteral("link")).toString());

                attach.setFieldDirect(QStringLiteral("fileName"), fileName);

                if(a.value(QStringLiteral("crypt")).toString()==QStringLiteral("1")
                   || keepRawCrypt)
                    attach.setFieldDirect(QStringLiteral("crypt"), QStringLiteral("1"));

                attachTable->addAttach(attach);
            }

            SyncSidecar::adopt(id, remoteMtime, remoteHash,
                               QStringLiteral("note"), remoteFeatures);
        }
    }
    else
    {
        Record record;

        for(auto it=fields.constBegin(); it!=fields.constEnd(); ++it)
        {
            if(!FixedParameters::isRecordFieldNatural(it.key()))
                continue;

            if((it.key()==QStringLiteral("crypt")
                || it.key()==QStringLiteral("block"))
               && it.value().toString().isEmpty())
                continue;

            record.setNaturalFieldSource(it.key(), it.value().toString());
        }

        // id дублируем явно из верха запроса: старые пиры его в fields
        // не клали, а без ид запись-невидимка (фантом "" в манифесте).
        // appendSyncedRecord ждет запись "с готовым id" — даем его
        record.setNaturalFieldSource(QStringLiteral("id"), id);

        AttachTableData *attachTable=record.getAttachTablePointer();

        for(const QJsonValue &value : attaches)
        {
            const QJsonObject a=value.toObject();
            Attach attach(attachTable);
            const QString attachType=a.value(QStringLiteral("type")).toString();
            attach.setFieldDirect(QStringLiteral("id"), a.value(QStringLiteral("id")).toString());
            attach.setFieldDirect(QStringLiteral("type"), attachType);

            QString fileName=a.value(QStringLiteral("displayName")).toString();

            if(fileName.isEmpty())
                fileName=a.value(QStringLiteral("file")).toString();

            attach.setFieldDirect(QStringLiteral("fileName"), fileName);

            if(attachType==QStringLiteral("link"))
            {
                QString link=a.value(QStringLiteral("link")).toString();

                if(a.value(QStringLiteral("crypt")).toString()==QStringLiteral("1")
                   && a.contains(QStringLiteral("linkRaw")))
                    link=a.value(QStringLiteral("linkRaw")).toString();

                if(!link.isEmpty())
                    attach.setFieldDirect(QStringLiteral("link"), link);
            }
            else if(!a.value(QStringLiteral("link")).toString().isEmpty())
                attach.setFieldDirect(QStringLiteral("link"), a.value(QStringLiteral("link")).toString());

            if(a.value(QStringLiteral("crypt")).toString()==QStringLiteral("1"))
                attach.setFieldDirect(QStringLiteral("crypt"), QStringLiteral("1"));

            attachTable->addAttach(attach);
        }

        syncDbg(QStringLiteral("applyNote %1: append new record to branch=%2 table=%3")
                .arg(id, branchId, syncPtr(table)));
        table->appendSyncedRecord(record);

        SyncSidecar::adopt(id, remoteMtime, remoteHash,
                           QStringLiteral("note"), remoteFeatures);
    }

    syncDbg("apply note "+id+" branch="+branchId
            +" text="+QString::number(textBytes.size())
            +" bytes, dirFiles applied");

    return QString();
}


QString applyBranch(KnowTreeModel *model, const QJsonObject &request)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    const QString id=request.value(QStringLiteral("id")).toString();

    if(model==nullptr || id.isEmpty())
        return QStringLiteral("bad request");

    QMap<QString, QString> fields;
    const QJsonObject fieldsObj=request.value(QStringLiteral("fields")).toObject();

    for(auto it=fieldsObj.constBegin(); it!=fieldsObj.constEnd(); ++it)
        fields.insert(it.key(), it.value().toString());

    // id всегда из верха запроса: старые/чужие пиры могли не класть его
    // в fields, а без id создание ветки невозможно
    fields.insert(QStringLiteral("id"), id);

    // icon от пира не должен быть путем (fix/380): значение позже
    // подставляется в icons/<icon>, оставляем только безопасное имя
    if(fields.contains(QStringLiteral("icon")))
    {
        QString icon=fields.value(QStringLiteral("icon"));
        icon.replace(QLatin1Char('\\'), QLatin1Char('/'));
        icon=QFileInfo(icon).fileName();

        if(!SyncValidation::isSafeFileName(icon))
            icon.clear();

        fields.insert(QStringLiteral("icon"), icon);
    }

    const QString parentId=request.value(QStringLiteral("parent")).toString();
    const qint64 remoteMtime=request.value(QStringLiteral("mtime")).toVariant().toLongLong();
    const QString remoteHash=request.value(QStringLiteral("hash")).toString();

    TreeItem *existing=model->getItemById(id);

    if(existing!=nullptr)
    {
        const QString oldCrypt=existing->getField(QStringLiteral("crypt"));
        const QString newCrypt=fields.value(QStringLiteral("crypt"));

        // "" и "0" — одно и то же (не шифровано), см. normCrypt
        if(normCrypt(oldCrypt)!=normCrypt(newCrypt))
            return QStringLiteral("crypt change unsupported");

        // Слепая запись полей целиком (как у записей через setNaturalFieldSource):
        // setField для crypt=1 шифрует значение ПОВТОРНО (двойной шифртекст,
        // нечитаемо даже с верным паролем) или роняет criticalError без пароля
        // (headless: весь процесс хаба падает от одного пуша).
        // Принимаем все чужие поля (кроме id/crypt — сверены выше): хеш ветки
        // считается по всем полям, иначе расхождение не сойдется никогда
        QMap<QString, QString> rawFields=fields;
        rawFields.insert(QStringLiteral("id"), id);
        rawFields.insert(QStringLiteral("crypt"), oldCrypt);
        syncDbg(QStringLiteral("applyBranch %1: setAllFieldDirect item=%2")
                .arg(id, syncPtr(existing)));
        existing->setAllFieldDirect(rawFields);
        // Вид переименования/правок сразу: иначе дерево молчит
        // до конца синка (приём шёл мимо dataChanged).
        model->emitSignalDataChanged(model->getIndexByItem(existing));

        // Переезд: родитель в запросе отличается — перелинковываем
        // с сохранением id и поддерева. Без этого переезды веток
        // детектятся (хеш с parentId), но молча не применяются
        const QString newParent=request.value(QStringLiteral("parent")).toString();
        const QString curParent=existing->getParentId();
        const QString curParentWire=(curParent==QStringLiteral("0"))
            ? QString() : curParent;

        bool moved=false;

        if(newParent!=curParentWire)
        {
            SYNC_CHECKPOINT(QStringLiteral("before moveSyncedBranch ")+id);
            if(!model->moveSyncedBranch(id, newParent))
                return QStringLiteral("cannot move branch");
            SYNC_CHECKPOINT(QStringLiteral("after moveSyncedBranch ")+id);

            moved=true;
        }

        SyncSidecar::adopt(id, remoteMtime, remoteHash, QStringLiteral("branch"));
        syncDbg("apply branch "+id+" updated"+(moved ? " (moved)" : ""));
        return QString();
    }

    SYNC_CHECKPOINT(QStringLiteral("before createSyncedBranch parent=")+parentId);
    const QString created=model->createSyncedBranch(parentId, fields);
    SYNC_CHECKPOINT(QStringLiteral("after createSyncedBranch created=")+created);

    if(created.isEmpty())
        return QStringLiteral("cannot create branch");

    SyncSidecar::adopt(id, remoteMtime, remoteHash, QStringLiteral("branch"));
    syncDbg("apply branch "+id+" created under "
            +(parentId.isEmpty() ? QStringLiteral("root") : parentId));
    return QString();
}


QString applyDelete(KnowTreeModel *model, const QString &id, qint64 deletedAt)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1 model=%2").arg(id, syncPtr(model)));

    if(model==nullptr || id.isEmpty())
        return QStringLiteral("bad request");

    // Время удаления приходит с провода. Далёкое будущее (сбитые часы
    // пира) навсегда перебивало бы локальные правки: клампим к now+1мин,
    // как и окно hello-скоса.
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    deletedAt=qBound<qint64>(0, deletedAt, now+60*1000);

    TreeItem *branchItem=model->getItemById(id);

    if(branchItem!=nullptr)
    {
        if(id==QStringLiteral("0"))
            return QStringLiteral("cannot delete root");

        QModelIndex index=model->getIndexByItem(branchItem);

        if(!index.isValid())
            return QStringLiteral("no index");

        // Id поддерева — заранее: после удаления элементы недоступны.
        // Ветки — каскадом в tombstones (иначе дети воскресают у пира,
        // а их записи дают вечный "no branch" при каждом синке).
        // Записи — молча из entry (покрыты tombstone'ами веток, как в GUI).
        // Путь модели сам проставит свежие метки — ниже перезапишем
        // удаленным временем, иначе пинг-понг tombstone'ов
        QStringList subBranches;
        QStringList subRecords;
        collectSubtreeIds(model, branchItem, subBranches, subRecords);

        syncDbg(QStringLiteral("applyDelete %1: deleteItemsByModelIndexList row=%2 model=%3")
                .arg(id).arg(index.row()).arg(syncPtr(model)));
        QModelIndexList list;
        list << index;
        model->deleteItemsByModelIndexList(list);
        SYNC_CHECKPOINT(QStringLiteral("after deleteItems ")+id);

        for(const QString &branchId : subBranches)
            SyncSidecar::adoptTombstone(branchId, deletedAt);

        for(const QString &recordId : subRecords)
            SyncSidecar::dropEntry(recordId);

        syncDbg("apply delete "+id+": branch + subtree ("
                +QString::number(subBranches.size())+" branches, "
                +QString::number(subRecords.size())+" records) -> trash");
        return QString();
    }

    const QStringList path=model->getRecordPath(id);

    if(path.isEmpty())
    {
        // Уже нет (удалено раньше или никогда не было): tombstone все равно
        // запоминаем — иначе удаление неидемпотентно и при смене ролей
        // данные воскреснут
        SyncSidecar::adoptTombstone(id, deletedAt);
        return QString();
    }

    TreeItem *branch=model->getItemById(path.last());

    if(branch==nullptr)
        return QStringLiteral("no branch");

    RecordTableData *table=branch->recordtableGetTableData();

    if(table==nullptr)
        return QStringLiteral("no table");

    const int pos=table->getPosById(id);

    syncDbg(QStringLiteral("applyDelete %1: deleteRecord pos=%2 table=%3")
            .arg(id).arg(pos).arg(syncPtr(table)));
    if(pos>=0)
        if(!table->deleteSyncedRecord(pos))
            return QStringLiteral("cannot move record files to trash");

    SyncSidecar::adoptTombstone(id, deletedAt);
    syncDbg("apply delete "+id+": record deleted");
    return QString();
}


namespace
{

// Среди детей parent найти одноименную ветку, чей id НЕ из clientIds
// ("ихняя" ветка: ее id и побеждает при слиянии)
TreeItem *findForeignChildByName(TreeItem *parent, const QString &name,
                                 const QSet<QString> &clientIds)
{    SYNC_TRACE();

    for(int i=0; i<parent->childCount(); ++i)
    {
        TreeItem *child=parent->child(i);

        if(clientIds.contains(child->getField(QStringLiteral("id"))))
            continue;

        if(child->getField(QStringLiteral("name"))==name)
            return child;
    }

    return nullptr;
}


// Влить содержимое from в to (id to побеждает): наши подветки —
// рекурсивно по именам или переносом целиком, чужие/общие — переносом
// как есть. Записи переносятся все, одноименные остаются дублями.
// Оболочка from удаляется с tombstone'ом
void mergeBranchInto(KnowTreeModel *model, TreeItem *from, TreeItem *to,
                     const QSet<QString> &clientIds)
{    SYNC_TRACE();

    syncDbg("merge branch "+from->getField(QStringLiteral("id"))
            +" -> "+to->getField(QStringLiteral("id"))
            +" ("+from->getField(QStringLiteral("name"))+")");
    // подветки — с конца: переносы и удаления меняют список детей
    for(int i=from->childCount()-1; i>=0; --i)
    {
        TreeItem *child=from->child(i);
        const QString childId=child->getField(QStringLiteral("id"));
        const QString childName=child->getField(QStringLiteral("name"));

        // сливаем только НАШИ ветки; общие по истории просто переезжают
        TreeItem *target=nullptr;

        if(clientIds.contains(childId))
            target=findForeignChildByName(to, childName, clientIds);

        if(target!=nullptr)
            mergeBranchInto(model, child, target, clientIds);
        else
            model->moveSyncedBranch(childId, to->getField(QStringLiteral("id")));
    }

    // записи from — все в to (заметки не сливаем: одноименные — дубли)
    RecordTableData *fromTable=from->recordtableGetTableData();
    RecordTableData *toTable=to->recordtableGetTableData();

    while(fromTable->size()>0)
    {
        Record record;

        if(!fromTable->takeRecordForMove(0, record))
            break;

        toTable->appendSyncedRecord(record);
    }

    // оболочка from пуста и не нужна (tombstone: ветка удалена)
    applyDelete(model, from->getField(QStringLiteral("id")),
                QDateTime::currentMSecsSinceEpoch());
}

} // namespace


QString mergeByName(KnowTreeModel *model, const QStringList &clientBranchIds)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    if(model==nullptr)
        return QStringLiteral("bad request");

    TreeItem *root=const_cast<TreeItem *>(model->getRootItemPublic());

    if(root==nullptr)
        return QStringLiteral("bad request");

    const QSet<QString> clientIds=
        QSet<QString>(clientBranchIds.begin(), clientBranchIds.end());
    syncDbg("merge-by-name start, own branches="
            +QString::number(clientBranchIds.size()));

    // Верхний уровень: наши ветки вливаются в одноименные ихние;
    // без пары остаются как есть (просто новые ветки на хабе)
    for(int i=root->childCount()-1; i>=0; --i)
    {
        TreeItem *child=root->child(i);
        const QString childId=child->getField(QStringLiteral("id"));

        if(!clientIds.contains(childId))
            continue;

        TreeItem *target=findForeignChildByName(
            root, child->getField(QStringLiteral("name")), clientIds);

        if(target!=nullptr)
            mergeBranchInto(model, child, target, clientIds);
    }

    return QString();
}


QString wipeAll(KnowTreeModel *model)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    if(model==nullptr)
        return QStringLiteral("bad request");

    const TreeItem *root=model->getRootItemPublic();

    if(root==nullptr)
        return QStringLiteral("bad request");

    // Все ветки верхнего уровня уходят в корзину штатным удалением
    // (записи и поддеревья — с ними). Индексы держат указатели на
    // элементы, порядок не важен
    QModelIndexList list;

    for(int i=0; i<root->childCount(); ++i)
    {
        QModelIndex index=model->getIndexByItem(
            const_cast<TreeItem *>(root->child(i)));

        if(index.isValid())
            list << index;
    }

    syncDbg(QStringLiteral("wipeAll: deleteItemsByModelIndexList n=%1 model=%2")
            .arg(list.size()).arg(syncPtr(model)));
    if(!list.isEmpty())
        model->deleteItemsByModelIndexList(list);
    SYNC_CHECKPOINT(QStringLiteral("after wipe deleteItems"));

    // Журнал — целиком: стертые локальные id не должны поехать пиру
    // tombstone'ами (это была бы порча чужих данных), а его содержимое
    // должно приехать свежим без edit-wins от нашей истории
    SyncSidecar::reset();

    syncDbg("wipe all: "+QString::number(list.size())
            +" top-level branches -> trash, journal reset");

    return QString();
}

} // namespace SyncNoteIo
