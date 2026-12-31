#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDebug>
#include <QSet>
#include <algorithm>

#include "SyncManifest.h"
#include "SyncSidecar.h"
#include "SyncTombstones.h"
#include "SyncDebug.h"
#include "models/tree/KnowTreeModel.h"
#include "models/tree/TreeItem.h"
#include "models/recordTable/Record.h"
#include "models/attachTable/AttachTableData.h"
#include "models/attachTable/Attach.h"


QString SyncManifestBuilder::sha256File(const QString &path)
{    SYNC_TRACE();

    QFile file(path);

    if(!file.open(QIODevice::ReadOnly))
        return QString();

    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return QString::fromLatin1(hash.result().toHex());
}


QString SyncManifestBuilder::sha256Bytes(const QByteArray &data)
{    SYNC_TRACE();

    return QString::fromLatin1(
        QCryptographicHash::hash(data,
                                 QCryptographicHash::Sha256).toHex());
}


// Детерминированная склейка строк: NUL-разделитель, чтобы границы
// полей не склеивались в одинаковый поток
static QString hashJoined(const QString &prefix, const QStringList &parts)
{
    QByteArray data=prefix.toUtf8();

    for(const QString &part : parts)
    {
        data.append('\0');
        data.append(part.toUtf8());
    }

    return SyncManifestBuilder::sha256Bytes(data);
}


// Полный хеш заметки: текст, поля+ветка, флаг шифрования, вложения.
// Имя файла вложения — только basename: абсолютный путь у устройств разный
static QString noteNodeHash(const SyncNoteInfo &note)
{
    QStringList parts;
    parts << note.hash << note.fhash << (note.crypt ? QStringLiteral("1")
                                                    : QStringLiteral("0"));

    QList<SyncAttachInfo> attaches=note.attaches;

    std::sort(attaches.begin(), attaches.end(),
              [](const SyncAttachInfo &a, const SyncAttachInfo &b) {
        return a.id<b.id;
    });

    for(const SyncAttachInfo &att : attaches)
        parts << att.id << att.type
              << QFileInfo(att.fileName).fileName() << att.link
              << QString::number(att.size) << att.hash;

    return hashJoined(QStringLiteral("mytetra-note-node-v1"), parts);
}


// Хеш «самой ветки»: поля + прямые заметки, без подветок.
static QString branchDirectHashOf(const QString &branchHash,
                                  const QStringList &directNoteHashes)
{
    QStringList parts;
    parts << branchHash;

    QStringList notes=directNoteHashes;
    std::sort(notes.begin(), notes.end());
    parts << notes;

    return hashJoined(QStringLiteral("mytetra-branch-direct-v1"), parts);
}


// Хеш поддерева: directHash ветки + дочерние поддеревья.
// Считается снизу вверх; child subtreeHash уже лежит в out.
static QString noteSubtreeOf(const QString &id, SyncManifest &out,
                             const QMap<QString, QStringList> &children,
                             const QMap<QString, QStringList> &notesByBranch,
                             QSet<QString> &visiting)
{
    if(visiting.contains(id))
        return QString();

    const QString cached=out.branches.value(id).subtreeHash;

    if(!cached.isEmpty())
        return cached;

    visiting.insert(id);

    QStringList directNotes=notesByBranch.value(id);
    std::sort(directNotes.begin(), directNotes.end());

    QStringList noteHashes;

    for(const QString &noteId : directNotes)
        noteHashes << out.notes.value(noteId).nodeHash;

    const QString directHash=branchDirectHashOf(
        out.branches.value(id).hash, noteHashes);
    out.branches[id].directHash=directHash;

    QStringList childBranches=children.value(id);
    std::sort(childBranches.begin(), childBranches.end());

    QStringList parts;
    parts << directHash;

    for(const QString &child : childBranches)
        parts << noteSubtreeOf(child, out, children, notesByBranch, visiting);

    visiting.remove(id);

    return hashJoined(QStringLiteral("mytetra-branch-subtree-v1"), parts);
}

// Хеш полей заметки + ее ветки: переименования и переносы меняют хеш
// и потому синхронизируются (хеш контента их не видит).
// Канонизация как у веток: crypt/block "0" == "" (старые базы),
// пустые значения не хешируются (round-trip их роняет/возвращает)
static QString hashNoteFields(const QMap<QString, QString> &fields,
                              const QString &branchId)
{
    QByteArray canonical;

    for(auto it=fields.constBegin(); it!=fields.constEnd(); ++it)
    {
        QString value=it.value();

        if((it.key()==QStringLiteral("crypt")
            || it.key()==QStringLiteral("block"))
           && value==QStringLiteral("0"))
            value.clear();

        if(value.isEmpty())
            continue;

        canonical+=it.key().toUtf8();
        canonical+='=';
        canonical+=value.toUtf8();
        canonical+='\n';
    }

    canonical+="branch=";
    canonical+=branchId.toUtf8();
    canonical+='\n';

    return QString::fromLatin1(
        QCryptographicHash::hash(canonical,
                                 QCryptographicHash::Sha256).toHex());
}


// Покрыт ли id tombstone'ом: сам или любой предок по цепочке parents.
// parents: id -> parentId того же манифеста, чья цепочка проверяется
static bool coveredByTombs(const QString &id,
                            const QMap<QString, QString> &parents,
                            const QMap<QString, qint64> &tombs)
{
    return SyncTombstones::coveredByAncestor(id, parents, tombs);
}


// Глубина ветки по цепочке parentId (корень — 0)
static int branchDepth(const QMap<QString, SyncBranchInfo> &branches,
                       const QString &id)
{
    int depth=0;
    QString cur=id;
    QSet<QString> seen;

    while(true)
    {
        auto it=branches.constFind(cur);

        if(it==branches.constEnd())
            break;

        const QString parent=it.value().parentId;

        if(parent.isEmpty() || seen.contains(parent))
            break;

        seen.insert(parent);
        cur=parent;
        depth++;

        if(depth>10000)
            break; // паранойя от циклов
    }

    return depth;
}


// Сортировка ид веток: сначала родители, потом дети (stable —
// детерминированность плана при равной глубине сохраняется)
static void orderBranchesParentsFirst(
    const QMap<QString, SyncBranchInfo> &branches, QStringList &ids)
{
    std::stable_sort(ids.begin(), ids.end(),
                     [&](const QString &a, const QString &b) {
        return branchDepth(branches, a) < branchDepth(branches, b);
    });
}


static SyncBranchInfo makeBranchInfo(TreeItem *item,
                                     SyncSidecar &sidecar)
{
    SyncBranchInfo info;
    info.id=item->getId();
    info.parentId=item->parent()!=nullptr ? item->parent()->getId() : QString();

    if(info.parentId==QStringLiteral("0"))
        info.parentId.clear();

    info.fields=item->getAllFieldsDirect();
    info.hash=SyncSidecar::hashBranchFields(info.fields, info.parentId);
    info.mtime=sidecar.hasEntry(info.id) ? sidecar.entry(info.id).mtime : 0;
    return info;
}


static void collectBranches(TreeItem *item, const QString &parentId,
                            SyncManifest &out, SyncSidecar &sidecar)
{
    if(item==nullptr)
        return;

    const QString id=item->getField(QStringLiteral("id"));

    // Корневой псевдо-элемент не синхронизируется, только его дети
    if(!id.isEmpty() && id!=QStringLiteral("0"))
    {
        SyncBranchInfo info;
        info.id=id;
        info.parentId=parentId;
        info.fields=item->getAllFieldsDirect();

        // Хеш ветки — всегда живьем по полям+родителю: поля все в памяти,
        // это дешево, зато переезды веток детектятся даже по протухшему
        // сайдкару (а он при перемещениях и протухает).
        // mtime — из сайдкара (там метки правок), без записи — 0
        info.hash=SyncSidecar::hashBranchFields(info.fields, info.parentId);

        if(sidecar.hasEntry(id))
            info.mtime=sidecar.entry(id).mtime;
        else
            info.mtime=0;

        out.branches.insert(id, info);
    }

    // parentId в формате провода: корень "0" наружу не отдаем,
    // иначе разъедется с serializeBranch (там "0" -> "")
    const QString childParent=(id==QStringLiteral("0")) ? QString() : id;

    for(int i=0; i<item->childCount(); ++i)
        collectBranches(item->child(i), childParent, out, sidecar);
}


// Заметки — одним обходом дерева. Раньше на каждую запись
// вызывались getRecord()/getRecordPath(), а те делают полный DFS
// на запись: O(n^2), минуты и 100% CPU на десятках тысяч записей.
// Клиент отваливался по таймауту, а сервер продолжал молотить
// уже мёртвому сокету
static void collectNotesForBranch(TreeItem *branchItem,
                                 const QString &branchId,
                                 SyncManifest &out,
                                 SyncSidecar &sidecar,
                                 const QString &tetradir,
                                 int &skippedEmpty)
{
    RecordTableData *table=branchItem->recordtableGetTableData();

    if(table!=nullptr)
    {
        const int n=static_cast<int>(table->size());

        for(int i=0; i<n; ++i)
        {
            Record *record=table->getRecord(i);

            if(record==nullptr)
                continue;

            const QString id=record->getField(QStringLiteral("id"));

            // Запись без id (битая/импортная, поля нет в XML): она невидима
            // поиску модели и уронила бы сессию через "bad id" в serialize.
            // Пропускаем честно с одной строкой в лог, а не молча
            if(id.isEmpty())
            {
                skippedEmpty++;
                continue;
            }

            SyncNoteInfo info;
            info.id=id;
            info.branchId=branchId;

            info.crypt=(record->getNaturalFieldSource(QStringLiteral("crypt"))==QStringLiteral("1"));

            // Синхронизируются только натуральные поля. hasAttach/attachCount —
            // вычислимые (Record::getCalculableField), через getNaturalFieldSource
            // роняют программу в criticalError-модалку и вешают сервер.
            // dir/file нужны приему для пути текста (base/dir/file),
            // crypt — чтобы новая запись создавалась с тем же флагом
            static const char *fieldNames[] = {
                "name", "author", "url", "tags", "ctime",
                "block", "dir", "file", "crypt"
            };

            for(const char *field : fieldNames)
            {
                const QString name=QString::fromLatin1(field);
                info.fields.insert(name, record->getNaturalFieldSource(name));
            }

            const QString dir=record->getNaturalFieldSource(QStringLiteral("dir"));
            const QString file=record->getNaturalFieldSource(QStringLiteral("file"));
            const QString textPath=tetradir+QStringLiteral("/base/")
                                   +dir+QStringLiteral("/")+file;

            // Хеш полей+ветки — всегда живьем (поля в памяти, дешево):
            // переименования и переносы детектятся без сайдкара
            info.fhash=hashNoteFields(info.fields, info.branchId);

            // Аттачи записи: id, имя, размер, хеш
            AttachTableData attachTable=record->getAttachTable();

            for(int i=0; i<attachTable.size(); ++i)
            {
                SyncAttachInfo att;
                att.id=attachTable.getIdByRow(i);

                const Attach rowAttach=attachTable.getAttach(att.id);
                att.type=rowAttach.getFieldRaw(QStringLiteral("type"));

                // Ссылка: контента нет, хеш — по строке цели.
                // Иначе sha256File по отсутствующей цели давал бы пустоту
                // с обеих сторон (ложное равенство) или рвало бы сессию.
                // Хешируем сырое поле: у шифрованной записи без пароля
                // getField("link") пуст, а ехать должен шифртекст как есть
                if(att.type==QStringLiteral("link"))
                {
                    att.link=rowAttach.getFieldRaw(QStringLiteral("link"));
                    att.fileName=rowAttach.getFieldRaw(QStringLiteral("fileName"));
                    att.size=attachTable.getFileSize(i);
                    att.hash=SyncManifestBuilder::sha256Bytes(att.link.toUtf8());
                }
                else
                {
                    // Реальный файл ищем по всем схемам/id: у шифрованного
                    // аттача без пароля имя поля недоступно, а путь обязан
                    // находиться (иначе пустой хеш и отказ serializeNote)
                    att.fileName=rowAttach.getExistingInnerFileFullName();
                    att.size=attachTable.getFileSize(i);

                    // Хеш вложения — из кеша сайдкара при совпадении
                    // size+mtime (feat/325): раньше каждый обход читал
                    // и хешировал все файлы базы — на тяжелой базе
                    // это были секунды фриза GUI на каждый тик.
                    // Свежесть проверяем по реальному файлу, а не по
                    // полю размера: расхождение = перезапись, пересчет
                    const QFileInfo attachInfo(att.fileName);
                    const qint64 attachMtime=
                        attachInfo.lastModified().toMSecsSinceEpoch();
                    att.hash=sidecar.cachedAttachHash(att.fileName,
                                                      attachInfo.size(),
                                                      attachMtime);

                    if(att.hash.isEmpty())
                    {
                        att.hash=SyncManifestBuilder::sha256File(att.fileName);

                        // Пустой хеш (файла нет) не запоминаем: иначе
                        // кеш мог бы отвечать пустотой на запрос
                        if(!att.hash.isEmpty())
                            sidecar.setAttachHash(att.fileName, att.hash,
                                                  attachInfo.size(),
                                                  attachMtime);
                    }

                    att.link=QString();
                }

                info.attaches << att;
            }

            if(sidecar.hasEntry(id))
            {
                const SyncSidecar::Entry e=sidecar.entry(id);
                info.mtime=e.mtime;

                // Render-фичи — из сайдкара (посчитаны в touchNote при сейве
                // или приняты adopt'ом; feat/619)
                info.features=e.features;

                // Хеш из сайдкара, но если его нет (старая запись) — живьем
                // и сразу запоминаем: следующий манифест уже без чтения.
                // Фичи считаем из тех же байтов (второй раз файл не читаем):
                // сайдкар могли удалить, а контент с маркерами остался —
                // иначе предупреждение потерялось бы навсегда.
                // Протухший entry (файл новее записи — прямые дописки мимо
                // сейва, fix/628) — тоже живьем: иначе в манифест уедет
                // чужой хеш, а в pull свежие байты, и пир упадет с
                // hash mismatch навсегда
                if(e.hash.isEmpty() ||
                   !SyncSidecar::isEntryFresh(id, textPath))
                {
                    // Протухший entry: правда о времени — у файла
                    // (контент не старше его записи на диск)
                    const qint64 fileMtime=
                        QFileInfo(textPath).lastModified()
                            .toMSecsSinceEpoch();

                    if(fileMtime>info.mtime)
                        info.mtime=fileMtime;

                    QFile textFile(textPath);

                    if(textFile.open(QIODevice::ReadOnly))
                    {
                        const QByteArray textBytes=textFile.readAll();
                        textFile.close();

                        info.hash=SyncManifestBuilder::sha256Bytes(textBytes);
                        info.features=
                            SyncSidecar::noteContentFeatures(
                                QString::fromUtf8(textBytes));
                    }
                    else
                        info.hash=SyncManifestBuilder::sha256File(textPath);

                    if(!info.hash.isEmpty())
                        sidecar.setEntryPreserveTombstone(id, info.mtime, info.hash,
                                         QStringLiteral("note"), QString(),
                                         info.features);
                }
                else
                    info.hash=e.hash;
            }
            else
            {
                // Новая запись без entry: хеш и фичи — из одного чтения
                QFile textFile(textPath);

                if(textFile.open(QIODevice::ReadOnly))
                {
                    const QByteArray textBytes=textFile.readAll();
                    textFile.close();

                    info.hash=SyncManifestBuilder::sha256Bytes(textBytes);
                    info.features=
                        SyncSidecar::noteContentFeatures(
                            QString::fromUtf8(textBytes));
                }
                else
                    info.hash=SyncManifestBuilder::sha256File(textPath);

                info.mtime=QFileInfo(textPath).lastModified()
                             .toMSecsSinceEpoch();

                if(!info.hash.isEmpty())
                    sidecar.setEntryPreserveTombstone(id, info.mtime, info.hash,
                                     QStringLiteral("note"), QString(),
                                     info.features);
            }

            out.notes.insert(id, info);
        }
    }

}


static void collectNotes(TreeItem *branchItem,
                         const QString &branchId,
                         SyncManifest &out,
                         SyncSidecar &sidecar,
                         const QString &tetradir,
                         int &skippedEmpty)
{
    collectNotesForBranch(branchItem, branchId, out, sidecar, tetradir,
                          skippedEmpty);

    for(int c=0; c<branchItem->childCount(); ++c)
    {
        TreeItem *child=branchItem->child(c);
        collectNotes(child, child->getId(), out, sidecar, tetradir,
                     skippedEmpty);
    }
}


static void collectScopeBranch(TreeItem *item, SyncManifest &out,
                               SyncSidecar &sidecar,
                               const QString &tetradir,
                               int &skippedEmpty)
{
    const QString id=item->getId();

    if(!id.isEmpty() && id!=QStringLiteral("0"))
        out.branches.insert(id, makeBranchInfo(item, sidecar));

    collectNotesForBranch(item, id, out, sidecar, tetradir, skippedEmpty);

    for(int c=0; c<item->childCount(); ++c)
        collectScopeBranch(item->child(c), out, sidecar, tetradir,
                           skippedEmpty);
}


SyncManifest SyncManifestBuilder::build(KnowTreeModel *model,
                                        SyncSidecar &sidecar,
                                        const QString &tetradir,
                                        const QString &scopeRootId)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    // Новые/старые записи без entry: посчитанные хеши складываем в
    // журнал одним save в конце. Иначе первый манифест хеширует всё,
    // а каждый следующий — снова, потому что entry так и не появился
    const SyncSidecar::BulkGuard sidecarBulk;
    Q_UNUSED(sidecarBulk);

    SyncManifest out;

    if(model==nullptr)
        return out;

    QElapsedTimer timer;
    timer.start();

    QString scope=scopeRootId;

    if(scope==QStringLiteral("0"))
        scope.clear();

    if(scope.isEmpty())
    {
        // Ветки обходом от корня
        collectBranches(const_cast<TreeItem *>(model->getRootItemPublic()),
                        QString(), out, sidecar);

        // Заметки — одним обходом дерева (см. collectNotes выше):
        // ветка записи известна из обхода, отдельных поисков нет
        int skippedEmpty=0;
        // Обход только читает модель (как раньше), смена константности —
        // чтобы не плодить const-версии доступа к таблицам
        TreeItem *rootItem=const_cast<TreeItem *>(model->getRootItemPublic());
        collectNotes(rootItem, rootItem->getId(), out, sidecar, tetradir,
                     skippedEmpty);

        if(skippedEmpty>0)
            qDebug() << "SyncManifest: skipped records without id:"
                     << skippedEmpty << "(such notes stay local-only, "
                     "recreate them to sync)";

        out.tombstones=sidecar.tombstones();
    }
    else
    {
        // Scoped manifest: выбранная ветка + потомки + заметки в них,
        // плюс предки только для размещения. Полный обход не нужен:
        // на больших базах это и есть основное время манифеста.
        TreeItem *scopeItem=model->getItemById(scope);
        const QMap<QString, qint64> allTombs=sidecar.tombstones();

        if(scopeItem==nullptr)
        {
            // Ветки у этой стороны нет: отдаем только tombstone (если
            // она удалена), чтобы клиент понял удаление/создание
            if(allTombs.contains(scope))
                out.tombstones.insert(scope, allTombs.value(scope));
        }
        else
        {
            // Предки — только цепочкой вверх, заметки предков не берем
            for(TreeItem *ancestor=scopeItem->parent(); ancestor!=nullptr;
                ancestor=ancestor->parent())
            {
                const QString id=ancestor->getId();

                if(id.isEmpty() || id==QStringLiteral("0"))
                    break;

                out.branches.insert(id, makeBranchInfo(ancestor, sidecar));
            }

            int skippedEmpty=0;
            collectScopeBranch(scopeItem, out, sidecar, tetradir,
                               skippedEmpty);

            if(skippedEmpty>0)
                qDebug() << "SyncManifest: skipped records without id:"
                         << skippedEmpty << "(scoped build)";

            // Tombstones — только для id внутри scope/предков
            for(auto it=allTombs.constBegin(); it!=allTombs.constEnd(); ++it)
                if(out.branches.contains(it.key())
                   || out.notes.contains(it.key()))
                    out.tombstones.insert(it.key(), it.value());
        }
    }

    // Полные хеши заметок — для будущего инкрементального плана и
    // контроля целостности. Считаются из уже готовых text/fhash/attaches.
    for(auto it=out.notes.begin(); it!=out.notes.end(); ++it)
    {
        const QString nodeHash=noteNodeHash(it.value());
        it.value().nodeHash=nodeHash;

        const SyncSidecar::Entry e=sidecar.entry(it.key());

        if(!sidecar.hasEntry(it.key()) || e.treeHash!=nodeHash)
            sidecar.setEntryPreserveTombstone(it.key(), it.value().mtime, it.value().hash,
                             QStringLiteral("note"), nodeHash);
    }

    // Subtree-хеши — только для полного манифеста: в scoped не хватает
    // вырезанных дочерних веток, и кэшировать такой хеш нельзя.
    if(scope.isEmpty())
    {
        QMap<QString, QStringList> children;
        QMap<QString, QStringList> notesByBranch;

        for(auto it=out.branches.constBegin(); it!=out.branches.constEnd(); ++it)
            children[it.value().parentId] << it.key();

        for(auto it=out.notes.constBegin(); it!=out.notes.constEnd(); ++it)
            notesByBranch[it.value().branchId] << it.key();

        QSet<QString> visiting;
        QStringList topLevel;

        for(auto it=out.branches.begin(); it!=out.branches.end(); ++it)
        {
            const QString subtree=noteSubtreeOf(it.key(), out, children,
                                                notesByBranch, visiting);
            it.value().subtreeHash=subtree;

            const SyncSidecar::Entry e=sidecar.entry(it.key());

            if(!sidecar.hasEntry(it.key()) || e.treeHash!=subtree)
                sidecar.setEntryPreserveTombstone(it.key(), it.value().mtime, it.value().hash,
                                 QStringLiteral("branch"), subtree);

            if(it.value().parentId.isEmpty())
                topLevel << subtree;
        }

        // Надгробия — в корневой хеш: без них удаление внутри «равной»
        // ветки потеряется. Для веток оставляем отдельное сравнение.
        QStringList tombParts;

        for(auto it=out.tombstones.constBegin();
            it!=out.tombstones.constEnd(); ++it)
            tombParts << it.key() << QString::number(it.value());

        std::sort(topLevel.begin(), topLevel.end());
        out.rootHash=hashJoined(QStringLiteral("mytetra-root-v1"),
                                topLevel + QStringList{hashJoined(
                                    QStringLiteral("mytetra-tombstones-v1"),
                                    tombParts)});
    }

    // Обход мог выучить новые хеши вложений (первый запуск, замена
    // файла): без сброса здесь они доехали бы на диск только со
    // следующей правкой заметки — и после каждого старта приложения
    // кеш строился бы заново. Сейв только по факту нового: чистый
    // обход не перезаписывает файл (feat/325)
    if(sidecar.takeAttachHashesDirty())
        sidecar.save();

    // Сколько чего собрали и за сколько: вис манифеста раньше ловили
    // только гаданием (был criticalError на вычислимых полях)
    if(syncDebugEnabled())
        qDebug() << "SyncManifest: built branches=" << out.branches.size()
                 << "notes=" << out.notes.size()
                 << "tombs=" << out.tombstones.size()
                 << "scope=" << scope
                 << "in" << timer.elapsed() << "ms";

    return out;
}


QJsonObject SyncManifest::toJson(void) const
{    SYNC_TRACE();

    QJsonObject root;
    QJsonObject branchesObj;

    for(auto it=branches.constBegin(); it!=branches.constEnd(); ++it)
    {
        QJsonObject b;
        b[QStringLiteral("parent")]=it.value().parentId;
        b[QStringLiteral("mtime")]=it.value().mtime;
        b[QStringLiteral("hash")]=it.value().hash;

        if(!it.value().directHash.isEmpty())
            b[QStringLiteral("directHash")]=it.value().directHash;

        if(!it.value().subtreeHash.isEmpty())
            b[QStringLiteral("subtreeHash")]=it.value().subtreeHash;

        QJsonObject fields;

        for(auto fit=it.value().fields.constBegin();
            fit!=it.value().fields.constEnd(); ++fit)
            fields.insert(fit.key(), fit.value());

        b[QStringLiteral("fields")]=fields;
        branchesObj.insert(it.key(), b);
    }

    QJsonObject notesObj;

    for(auto it=notes.constBegin(); it!=notes.constEnd(); ++it)
    {
        QJsonObject n;
        n[QStringLiteral("branch")]=it.value().branchId;
        n[QStringLiteral("mtime")]=it.value().mtime;
        n[QStringLiteral("hash")]=it.value().hash;
        n[QStringLiteral("fhash")]=it.value().fhash;

        if(!it.value().nodeHash.isEmpty())
            n[QStringLiteral("nodeHash")]=it.value().nodeHash;

        n[QStringLiteral("crypt")]=it.value().crypt;

        // Render-фичи контента (feat/619): только когда непусто.
        // Старые пиры ключ игнорируют
        if(!it.value().features.isEmpty())
            n[QStringLiteral("features")]=QJsonArray::fromStringList(it.value().features);

        QJsonObject fields;

        for(auto fit=it.value().fields.constBegin();
            fit!=it.value().fields.constEnd(); ++fit)
            fields.insert(fit.key(), fit.value());

        n[QStringLiteral("fields")]=fields;

        QJsonArray attaches;

        for(const SyncAttachInfo &att : it.value().attaches)
        {
            QJsonObject a;
            a[QStringLiteral("id")]=att.id;
            a[QStringLiteral("file")]=QFileInfo(att.fileName).fileName();
            a[QStringLiteral("type")]=att.type;
            a[QStringLiteral("link")]=att.link;
            a[QStringLiteral("size")]=att.size;
            a[QStringLiteral("hash")]=att.hash;
            attaches.append(a);
        }

        n[QStringLiteral("attaches")]=attaches;
        notesObj.insert(it.key(), n);
    }

    QJsonObject tombs;

    for(auto it=tombstones.constBegin(); it!=tombstones.constEnd(); ++it)
        tombs.insert(it.key(), it.value());

    root[QStringLiteral("branches")]=branchesObj;
    root[QStringLiteral("notes")]=notesObj;
    root[QStringLiteral("tombstones")]=tombs;

    if(!rootHash.isEmpty())
        root[QStringLiteral("rootHash")]=rootHash;

    return root;
}


SyncManifest SyncManifest::fromJson(const QJsonObject &obj)
{    SYNC_TRACE();

    SyncManifest out;

    const QJsonObject branches=obj.value(QStringLiteral("branches")).toObject();

    for(auto it=branches.constBegin(); it!=branches.constEnd(); ++it)
    {
        const QJsonObject b=it.value().toObject();
        SyncBranchInfo info;
        info.id=it.key();
        info.parentId=b.value(QStringLiteral("parent")).toString();
        info.mtime=b.value(QStringLiteral("mtime")).toVariant().toLongLong();
        info.hash=b.value(QStringLiteral("hash")).toString();
        info.directHash=b.value(QStringLiteral("directHash")).toString();
        info.subtreeHash=b.value(QStringLiteral("subtreeHash")).toString();

        const QJsonObject fields=b.value(QStringLiteral("fields")).toObject();

        for(auto fit=fields.constBegin(); fit!=fields.constEnd(); ++fit)
            info.fields.insert(fit.key(), fit.value().toString());

        out.branches.insert(it.key(), info);
    }

    const QJsonObject notes=obj.value(QStringLiteral("notes")).toObject();

    for(auto it=notes.constBegin(); it!=notes.constEnd(); ++it)
    {
        const QJsonObject n=it.value().toObject();
        SyncNoteInfo info;
        info.id=it.key();
        info.branchId=n.value(QStringLiteral("branch")).toString();
        info.mtime=n.value(QStringLiteral("mtime")).toVariant().toLongLong();
        info.hash=n.value(QStringLiteral("hash")).toString();
        info.fhash=n.value(QStringLiteral("fhash")).toString();
        info.nodeHash=n.value(QStringLiteral("nodeHash")).toString();
        info.crypt=n.value(QStringLiteral("crypt")).toBool();

        for(const QJsonValue &v : n.value(QStringLiteral("features")).toArray())
            if(v.isString() && !v.toString().isEmpty())
                info.features << v.toString();

        const QJsonObject fields=n.value(QStringLiteral("fields")).toObject();

        for(auto fit=fields.constBegin(); fit!=fields.constEnd(); ++fit)
            info.fields.insert(fit.key(), fit.value().toString());

        const QJsonArray attaches=n.value(QStringLiteral("attaches")).toArray();

        for(const QJsonValue &value : attaches)
        {
            const QJsonObject a=value.toObject();
            SyncAttachInfo att;
            att.id=a.value(QStringLiteral("id")).toString();
            att.fileName=a.value(QStringLiteral("file")).toString();
            att.type=a.value(QStringLiteral("type")).toString();
            att.link=a.value(QStringLiteral("link")).toString();
            att.size=a.value(QStringLiteral("size")).toVariant().toLongLong();
            att.hash=a.value(QStringLiteral("hash")).toString();
            info.attaches << att;
        }

        out.notes.insert(it.key(), info);
    }

    const QJsonObject tombs=obj.value(QStringLiteral("tombstones")).toObject();

    for(auto it=tombs.constBegin(); it!=tombs.constEnd(); ++it)
        out.tombstones.insert(it.key(), it.value().toVariant().toLongLong());

    out.rootHash=obj.value(QStringLiteral("rootHash")).toString();
    return out;
}


bool SyncPlan::empty(void) const
{    SYNC_TRACE();

    return uploadNotes.isEmpty() && downloadNotes.isEmpty() &&
           uploadBranches.isEmpty() && downloadBranches.isEmpty() &&
           deleteLocal.isEmpty() && pushTombs.isEmpty() &&
           conflicts.isEmpty();
}


// Наборы аттачей равны: совпадают id с хешами. Имена файлов и размеры
// не сравниваем: хеш контента решает, остальное косметика.
// У шифрованной записи link-аттач без пароля: старый пир отдаёт в
// манифесте пустую ссылку (getField без ключа), новый — сырой шифртекст.
// Это не смена аттача: иначе вечный «Rename» и перезапись ссылки пустой
// строкой. Считать такое равным безопаснее, чем терять цель ссылки.
static bool attachSetsEqual(const QList<SyncAttachInfo> &a,
                            const QList<SyncAttachInfo> &b,
                            bool encryptedNote)
{
    if(a.size()!=b.size())
        return false;

    QMap<QString, SyncAttachInfo> aById;

    for(const SyncAttachInfo &att : a)
        aById.insert(att.id, att);

    for(const SyncAttachInfo &att : b)
    {
        if(!aById.contains(att.id))
            return false;

        const SyncAttachInfo &ours=aById.value(att.id);

        if(ours.hash==att.hash)
            continue;

        if(encryptedNote
           && ours.type==QStringLiteral("link")
           && att.type==QStringLiteral("link")
           && !ours.link.isEmpty() && att.link.isEmpty())
            continue;

        return false;
    }

    return true;
}


SyncPlan SyncManifestBuilder::compare(const SyncManifest &local,
                                      const SyncManifest &remote,
                                      bool isHub)
{    SYNC_TRACE();

    SyncPlan plan;

    // Родительские цепочки для проверки покрытия tombstone'ами:
    // ветка/заметка под удаленной веткой — часть удаленного поддерева
    QMap<QString, QString> localParents;
    for(auto it=local.branches.constBegin();
        it!=local.branches.constEnd(); ++it)
        localParents.insert(it.key(), it.value().parentId);

    QMap<QString, QString> localNoteParents;
    for(auto it=local.notes.constBegin();
        it!=local.notes.constEnd(); ++it)
        localNoteParents.insert(it.key(), it.value().branchId);

    QMap<QString, QString> remoteParents;
    for(auto it=remote.branches.constBegin();
        it!=remote.branches.constEnd(); ++it)
        remoteParents.insert(it.key(), it.value().parentId);

    QMap<QString, QString> remoteNoteParents;
    for(auto it=remote.notes.constBegin();
        it!=remote.notes.constEnd(); ++it)
        remoteNoteParents.insert(it.key(), it.value().branchId);

    // Чужие tombstone'ы с правилом edit-wins: наша правка новее чужого
    // удаления — побеждает правка (зальем к ним, воскресят).
    // Равный mtime — удаление (осознанное действие бьет ничью).
    // Иначе удалить локально
    for(auto it=remote.tombstones.constBegin();
        it!=remote.tombstones.constEnd(); ++it)
    {
        const QString id=it.key();
        const qint64 tombTime=it.value();

        if(local.notes.contains(id))
        {
            if(local.notes.value(id).mtime>tombTime)
                plan.uploadNotes << id;
            else
                plan.deleteLocal << id;
        }
        else if(local.branches.contains(id))
        {
            if(local.branches.value(id).mtime>tombTime)
                plan.uploadBranches << id;
            else
                plan.deleteLocal << id;
        }
    }

    // Наши tombstone'ы против их живых с тем же edit-wins: их правка новее
    // нашего удаления — качаем к себе (воскрешаем), tomb им не пушим
    // (pushOwnTombstones ту же проверку делает сам перед отправкой).
    // Tombstone ветки покрывает поддерево: их заметки/дети под нашей
    // удаленной веткой не качаются (наше удаление поддерева в силе).
    // Tomb, которого нет у хаба, — в pushTombs: иначе удаление как
    // единственное изменение никогда не уедет (ранний выход по пустому плану)
    for(auto it=local.tombstones.constBegin();
        it!=local.tombstones.constEnd(); ++it)
    {
        const QString id=it.key();
        const qint64 tombTime=it.value();
        bool beaten=false;

        if(remote.notes.contains(id)
           && remote.notes.value(id).mtime>tombTime)
        {
            plan.downloadNotes << id;
            beaten=true;
        }
        else if(remote.branches.contains(id)
                && remote.branches.value(id).mtime>tombTime)
        {
            plan.downloadBranches << id;
            beaten=true;
        }

        if(!beaten && !remote.tombstones.contains(id))
            plan.pushTombs << id;
    }

    // Ветки: нет там — загрузить туда; нет здесь — скачать оттуда;
    // хеши разные — побеждает больший mtime, равные — хаб (источник правды):
    // мы спок (isHub=false) — качаем его версию. Детерминировано с обеих
    // сторон, вечных конфликтов нет (поле conflicts зарезервировано)
    for(auto it=remote.branches.constBegin();
        it!=remote.branches.constEnd(); ++it)
    {
        if(local.tombstones.contains(it.key()))
            continue; // наше удаление в силе (edit-wins решен выше)

        if(coveredByTombs(it.value().parentId, remoteParents,
                           local.tombstones))
            continue; // чужое под нашим удаленным поддеревом — не качаем

        if(!local.branches.contains(it.key()))
        {
            plan.downloadBranches << it.key();
            continue;
        }

        const SyncBranchInfo &ours=local.branches.value(it.key());
        const SyncBranchInfo &theirs=it.value();

        if(ours.hash==theirs.hash)
            continue;

        if(ours.mtime>theirs.mtime)
            plan.uploadBranches << it.key();
        else if(theirs.mtime>ours.mtime)
            plan.downloadBranches << it.key();
        else if(isHub)
            plan.uploadBranches << it.key();
        else
            plan.downloadBranches << it.key();
    }

    for(auto it=local.branches.constBegin();
        it!=local.branches.constEnd(); ++it)
    {
        if(remote.tombstones.contains(it.key()))
            continue; // решено в tomb-цикле выше (edit-wins/deleteLocal)

        if(coveredByTombs(it.value().parentId, localParents,
                           remote.tombstones))
            continue; // наше под их удаленным поддеревом — не заливаем

        if(!remote.branches.contains(it.key()))
            plan.uploadBranches << it.key();
    }

    // Заметки — та же логика; равенство — по контенту, полям+ветке и аттачам
    for(auto it=remote.notes.constBegin();
        it!=remote.notes.constEnd(); ++it)
    {
        if(local.tombstones.contains(it.key()))
            continue; // наше удаление в силе (edit-wins решен выше)

        // Не только прямой branchId: tombstone родителя покрывает
        // поддерево (старые/битые пиры могли не надгробить детей).
        if(coveredByTombs(it.value().branchId, localParents, local.tombstones))
            continue; // чужое под нашим удаленным поддеревом — не качаем

        if(!local.notes.contains(it.key()))
        {
            plan.downloadNotes << it.key();
            continue;
        }

        const SyncNoteInfo &ours=local.notes.value(it.key());
        const SyncNoteInfo &theirs=it.value();

        if(ours.hash==theirs.hash && ours.fhash==theirs.fhash
           && attachSetsEqual(ours.attaches, theirs.attaches,
                              ours.crypt || theirs.crypt))
            continue;

        if(ours.mtime>theirs.mtime)
            plan.uploadNotes << it.key();
        else if(theirs.mtime>ours.mtime)
            plan.downloadNotes << it.key();
        else if(isHub)
            plan.uploadNotes << it.key();
        else
            plan.downloadNotes << it.key();
    }

    for(auto it=local.notes.constBegin();
        it!=local.notes.constEnd(); ++it)
    {
        if(remote.tombstones.contains(it.key())
           || coveredByTombs(it.value().branchId, remoteParents,
                             remote.tombstones))
            continue; // решено в tomb-цикле / под их удаленным поддеревом

        if(!remote.notes.contains(it.key()))
            plan.uploadNotes << it.key();
    }

    plan.deleteLocal.removeDuplicates();
    plan.conflicts.removeDuplicates();

    // Порядок веток: родители раньше детей. Иначе принимающая сторона
    // не найдет родителя в createSyncedBranch и пропустит ветку —
    // внешне это "синк только вглубь на 1". Глубина считается по цепочке
    // parentId в том же манифесте; битые родители/циклы дают 0
    orderBranchesParentsFirst(local.branches, plan.uploadBranches);
    orderBranchesParentsFirst(remote.branches, plan.downloadBranches);

    return plan;
}
