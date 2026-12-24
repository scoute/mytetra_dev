#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <QObject>

#include "SyncPreview.h"
#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"
#include "libraries/crypt/CryptService.h"

namespace SyncPreview
{

namespace
{

// Имя для предпросмотра: у зашифрованной ветки/заметки в полях лежит
// шифртекст (укороченный base64 вида "UkM1..."). Без пароля его
// показывать нельзя — это не имя, а мусор; с введённым паролем
// расшифровываем. Манифест/синк по-прежнему используют сырые поля.
QString displayName(const QMap<QString, QString> &fields)
{
    const QString raw=fields.value(QStringLiteral("name"));

    if(fields.value(QStringLiteral("crypt"))!=QStringLiteral("1"))
        return raw;

    if(!raw.isEmpty())
    {
        AppContext &ctx=AppContext::instance();

        if(ctx.isInitialized())
        {
            GlobalParameters *gp=ctx.globalParameters();

            if(gp!=nullptr)
            {
                const QByteArray key=gp->getCryptKey();

                if(!key.isEmpty())
                {
                    const QString dec=CryptService::decryptString(key, raw);

                    if(!dec.isEmpty() && dec!=raw
                       && !dec.contains(QChar(0xFFFD))
                       && CryptService::isValidUtf8(dec.toUtf8()))
                        return dec;
                }
            }
        }
    }

    return QObject::tr("(зашифровано)");
}


QString noteName(const SyncManifest &manifest, const QString &id)
{
    return displayName(manifest.notes.value(id).fields);
}


// Имя ищем на ОБЕИХ сторонах: у удаленной записи своя сторона уже
// ничего не знает (иначе в окне "(без имени)" вместо реального имени).
// Удаление едет наружу — имя берет с той стороны, где элемент еще жив
QString anyNoteName(const SyncManifest &local, const SyncManifest &remote,
                    const QString &id)
{
    QString name=noteName(local, id);

    if(name.isEmpty())
        name=noteName(remote, id);

    return name;
}


// Имя/родитель ищутся на ОБЕИХ сторонах: у удаленного элемента
// его сторона уже ничего не знает
QString parentOf(const SyncManifest &local, const SyncManifest &remote,
                 const QString &id)
{
    if(local.notes.contains(id) && !local.notes.value(id).branchId.isEmpty())
        return local.notes.value(id).branchId;

    if(local.branches.contains(id) && !local.branches.value(id).parentId.isEmpty())
        return local.branches.value(id).parentId;

    if(remote.notes.contains(id) && !remote.notes.value(id).branchId.isEmpty())
        return remote.notes.value(id).branchId;

    if(remote.branches.contains(id) && !remote.branches.value(id).parentId.isEmpty())
        return remote.branches.value(id).parentId;

    return QString();
}

QString anyBranchName(const SyncManifest &local, const SyncManifest &remote,
                      const QString &id)
{
    if(id.isEmpty())
        return QString();

    QString name=displayName(local.branches.value(id).fields);

    if(name.isEmpty())
        name=displayName(remote.branches.value(id).fields);

    return name;
}

/** Цепочка предков: ids и имена от корня до родителя. */
void pathOf(const SyncManifest &local, const SyncManifest &remote,
            const QString &id, QStringList &outIds, QStringList &outNames)
{
    outIds.clear();
    outNames.clear();
    QSet<QString> seen;
    QString cur=parentOf(local, remote, id);

    while(!cur.isEmpty() && !seen.contains(cur) && outIds.size()<10000)
    {
        seen.insert(cur);
        outIds.prepend(cur);
        outNames.prepend(anyBranchName(local, remote, cur));
        cur=parentOf(local, remote, cur);
    }
}

Item makeItem(const SyncManifest &local, const SyncManifest &remote,
              const QString &id, Category category, bool isBranch,
              bool fromLocal, const QString &name)
{
    Item item;
    item.id=id;
    item.category=category;
    item.isBranch=isBranch;
    item.fromLocal=fromLocal;
    item.name=name;

    if(isBranch)
    {
        item.ownName=displayName(local.branches.value(id).fields);
        item.otherName=displayName(remote.branches.value(id).fields);
    }
    else
    {
        item.ownName=noteName(local, id);
        item.otherName=noteName(remote, id);
    }

    pathOf(local, remote, id, item.pathIds, item.path);
    item.parentId=item.pathIds.isEmpty() ? QString() : item.pathIds.last();
    item.parentName=item.path.isEmpty() ? QString() : item.path.last();

    if(!isBranch)
        item.branchId=item.parentId; // у записей родитель и есть ветка

    item.ownAttaches=local.notes.contains(id)
        ? local.notes.value(id).attaches.size() : 0;
    item.otherAttaches=remote.notes.contains(id)
        ? remote.notes.value(id).attaches.size() : 0;

    return item;
}



// Глубина ветки в манифесте (для порядка родители-вперед)
int branchDepth(const SyncManifest &manifest, const QString &id)
{
    int depth=0;
    QString cur=id;
    QSet<QString> seen;

    while(true)
    {
        const QString parent=manifest.branches.value(cur).parentId;

        if(parent.isEmpty() || seen.contains(parent))
            break;

        seen.insert(parent);
        cur=parent;
        depth++;

        if(depth>10000)
            break;
    }

    return depth;
}


void orderBranchesParentsFirst(const SyncManifest &manifest,
                               QStringList &ids)
{
    std::stable_sort(ids.begin(), ids.end(),
                     [&](const QString &a, const QString &b) {
        return branchDepth(manifest, a) < branchDepth(manifest, b);
    });
}

} // namespace


int Preview::count(Category category) const
{
    int count=0;

    for(const Item &item : items)
        if(item.category==category)
            count++;

    return count;
}


bool Preview::isEmpty(void) const
{
    return items.isEmpty();
}


bool Preview::hasDestructive(void) const
{
    return count(Category::MyDelete)>0 || count(Category::TheirDelete)>0;
}


bool Preview::needsAttention(void) const
{
    if(count(Category::Rename)>0 || count(Category::Edit)>0
        || hasDestructive())
        return true;

    // Новая ветка с сервера — формально безопасное добавление, но это
    // может быть целое чужое дерево. Показываем, что именно приезжает:
    // «затирать нечего» здесь не значит «решать нечего».
    for(const Item &item : items)
    {
        if(item.category==Category::Create && item.isBranch && !item.fromLocal)
            return true;

        // Render-фичи, которых нет у принимающей стороны: молча
        // применять нельзя — принимающая сторона покажет degraded
        // и может повредить контент правкой. Показываем диалог (feat/619)
        if(!item.missingRender.isEmpty())
            return true;
    }

    return false;
}


bool needsPreview(const Preview &preview)
{
    return preview.needsAttention()
        || preview.items.size()>BULK_PREVIEW_THRESHOLD;
}


/** Фичи заметки, которых нет у принимающей стороны.
 *  Пустой receiverRender = базовый набор (старый пир без маркера):
 *  любая фича — уже предупреждение. Дубли давятся. */
QStringList missingRenderFor(const QStringList &noteFeatures,
                             const QStringList &receiverRender)
{
    QStringList out;

    for(const QString &f : noteFeatures)
    {
        if(f.isEmpty() || receiverRender.contains(f) || out.contains(f))
            continue;

        out << f;
    }

    return out;
}


Preview classify(const SyncPlan &plan,
                 const SyncManifest &local,
                 const SyncManifest &remote,
                 const QStringList &peerRender,
                 const QStringList &ownRender)
{
    Preview preview;

    // Наши изменения, едущие наружу: принимающая сторона — пир
    for(const QString &id : plan.uploadNotes)
    {
        Category category;

        if(!remote.notes.contains(id))
            category=Category::Create;       // воскрешение тоже Create:
                                             // для пира это новая запись
        else if(local.notes.value(id).hash!=remote.notes.value(id).hash)
            category=Category::Edit;
        else
            category=Category::Rename;       // контент тот же, поля/ветка другие

        preview.items.append(
            makeItem(local, remote, id, category, false, true,
                     anyNoteName(local, remote, id)));

        preview.items.last().missingRender=
            missingRenderFor(local.notes.value(id).features, peerRender);
    }

    for(const QString &id : plan.uploadBranches)
    {
        // Ветка не имеет контента: любые расхождения — метаданные
        const Category category=remote.branches.contains(id)
            ? Category::Rename : Category::Create;

        preview.items.append(
            makeItem(local, remote, id, category, true, true,
                     anyBranchName(local, remote, id)));
    }

    // Ихние изменения, приходящие к нам
    for(const QString &id : plan.downloadNotes)
    {
        Category category;

        if(!local.notes.contains(id))
            category=Category::Create;
        else if(local.notes.value(id).hash!=remote.notes.value(id).hash)
            category=Category::Edit;
        else
            category=Category::Rename;

        preview.items.append(
            makeItem(local, remote, id, category, false, false,
                     anyNoteName(local, remote, id)));

        preview.items.last().missingRender=
            missingRenderFor(remote.notes.value(id).features, ownRender);
    }

    for(const QString &id : plan.downloadBranches)
    {
        const Category category=local.branches.contains(id)
            ? Category::Rename : Category::Create;

        preview.items.append(
            makeItem(local, remote, id, category, true, false,
                     anyBranchName(local, remote, id)));
    }

    // Удаления по направлениям
    for(const QString &id : plan.pushTombs)
    {
        // Двойная смерть без имени (fix/626, порт fix/627): у пира нет
        // ни живой записи, ни tombstone — дети, дропнутые чужим удалением
        // ветки (пир tombstone'ит только ветку), и фантомы никогда
        // не виденных записей. Точные двойные tombstone'ы сюда не доходят
        // вообще (план их исключает), а здесь имя не резолвится ни с одной
        // стороны ("..." vs "...") — решать нечего: судьба решена
        // (удалено везде или удалять нечего). Из превью прячем, из плана
        // НЕ убираем: молча едет дефолтный Confirm — отправка чужому
        // пиру идемпотентна (adoptTombstone запоминает и неизвестные id),
        // а опоздавший с живой копией все равно получит выбор через
        // edit-wins. Журнал не трогаем — нужен мультихабу и опоздавшим
        if(!remote.notes.contains(id) && !remote.branches.contains(id))
            continue;

        // Тип — по ОБОИМ манифестам: своего уже нет (удалён),
        // живой лежит у пира. Только локальный давал вечный false
        // для веток — и имя искалось среди заметок ("без имени")
        const bool isBranch=local.branches.contains(id)
            || remote.branches.contains(id);

        preview.items.append(
            makeItem(local, remote, id, Category::MyDelete, isBranch, true,
                     isBranch ? anyBranchName(local, remote, id)
                              : anyNoteName(local, remote, id)));
    }

    for(const QString &id : plan.deleteLocal)
    {
        const bool isBranch=local.branches.contains(id)
            || remote.branches.contains(id);
        preview.items.append(
            makeItem(local, remote, id, Category::TheirDelete, isBranch, false,
                     isBranch ? anyBranchName(local, remote, id)
                              : anyNoteName(local, remote, id)));
    }

    return preview;
}


Action Decisions::forItem(const Item &item) const
{
    if(byId.contains(item.id))
        return byId.value(item.id);

    return category.value(item.category, Action::Confirm);
}


Decisions Decisions::defaults(void)
{
    Decisions decisions;
    decisions.category[Category::Create]=Action::Apply;
    decisions.category[Category::Rename]=Action::Confirm;
    decisions.category[Category::Edit]=Action::Confirm;
    decisions.category[Category::MyDelete]=Action::Confirm;
    decisions.category[Category::TheirDelete]=Action::Confirm;
    return decisions;
}


SyncPlan applyDecisions(const SyncPlan &plan,
                        const Preview &preview,
                        const Decisions &decisions,
                        const SyncManifest &local,
                        const SyncManifest &remote)
{
    QStringList uploadNotes=plan.uploadNotes;
    QStringList downloadNotes=plan.downloadNotes;
    QStringList uploadBranches=plan.uploadBranches;
    QStringList downloadBranches=plan.downloadBranches;
    QStringList deleteLocal=plan.deleteLocal;
    QStringList pushTombs=plan.pushTombs;

    auto removeId=[&](QStringList &list, const QString &id) {
        list.removeAll(id);
    };

    for(const Item &item : preview.items)
    {
        const Action action=decisions.forItem(item);

        if(action==Action::Apply || action==Action::Confirm)
            continue; // уже в плане

        if(action==Action::Skip)
        {
            // Расхождение остается: сайдкар не трогаем, следующий синк
            // снова покажет этот элемент
            if(item.category==Category::MyDelete)
                removeId(pushTombs, item.id);
            else if(item.category==Category::TheirDelete)
                removeId(deleteLocal, item.id);
            else if(item.fromLocal)
            {
                removeId(uploadNotes, item.id);
                removeId(uploadBranches, item.id);
            }
            else
            {
                removeId(downloadNotes, item.id);
                removeId(downloadBranches, item.id);
            }

            continue;
        }

        if(action==Action::TakeServer)
        {
            if(!item.fromLocal)
                continue; // это и есть серверное: применяем как есть

            // Наше не едет, вместо этого приезжает ихнее (воскрешение
            // для удалений). Для новой записи ихнего нет — просто не едет
            removeId(uploadNotes, item.id);
            removeId(uploadBranches, item.id);
            removeId(pushTombs, item.id);

            if(remote.notes.contains(item.id))
                downloadNotes.append(item.id);
            else if(remote.branches.contains(item.id))
                downloadBranches.append(item.id);

            continue;
        }

        if(action==Action::ForceMine)
        {
            if(item.fromLocal)
                continue; // наше и так едет

            // Ихнее не приезжает, наше побеждает (для ихнего удаления —
            // воскрешение на сервере нашей копией)
            removeId(downloadNotes, item.id);
            removeId(downloadBranches, item.id);
            removeId(deleteLocal, item.id);

            if(local.notes.contains(item.id))
                uploadNotes.append(item.id);
            else if(local.branches.contains(item.id))
                uploadBranches.append(item.id);

            continue;
        }
    }

    // Воскрешение ветки тянет всё поддерево. Заметки под удалённой
    // веткой своих tombstone'ов не имеют (их покрывает tombstone ветки),
    // поэтому в plan они не попадают и после восстановления одной строки
    // ветки остаются невидимыми. Симметрично — для "настоять на моём".
    QMap<QString, QStringList> remoteChildren;

    for(auto it=remote.branches.constBegin();
        it!=remote.branches.constEnd(); ++it)
        remoteChildren[it.value().parentId] << it.key();

    QMap<QString, QStringList> localChildren;

    for(auto it=local.branches.constBegin();
        it!=local.branches.constEnd(); ++it)
        localChildren[it.value().parentId] << it.key();

    const auto actionFor=[&](const QString &id, Category fallback) {
        if(decisions.byId.contains(id))
            return decisions.byId.value(id);

        return decisions.category.value(fallback, Action::Confirm);
    };

    const auto collectSubtree=[&](const QString &root,
                                  const QMap<QString, QStringList> &children,
                                  Category fallback) {
        QSet<QString> subtree;
        QStringList stack;
        stack << root;

        while(!stack.isEmpty())
        {
            const QString id=stack.takeLast();

            if(subtree.contains(id))
                continue;

            subtree.insert(id);

            for(const QString &child : children.value(id))
                if(actionFor(child, fallback)!=Action::Skip)
                    stack << child;
        }

        return subtree;
    };

    // Скачиваем ветку, которую локально удаляли: с сервера едет и она,
    // и все её потомки, и заметки в них (иначе — только ствол дерева)
    QSet<QString> remoteRoots;

    for(const QString &id : downloadBranches)
        if(local.tombstones.contains(id) && remote.branches.contains(id))
            remoteRoots.insert(id);

    for(const QString &root : remoteRoots)
    {
        const QSet<QString> subtree=
            collectSubtree(root, remoteChildren, Category::MyDelete);

        for(const QString &id : subtree)
        {
            downloadBranches << id;
            // Восстановление отменяет наше удаление и для потомков:
            // иначе их tombstone'ы уедут на хаб и снесут воскрешённое
            pushTombs.removeAll(id);
        }

        for(auto it=remote.notes.constBegin();
            it!=remote.notes.constEnd(); ++it)
            if(subtree.contains(it.value().branchId)
               && actionFor(it.key(), Category::MyDelete)!=Action::Skip)
            {
                downloadNotes << it.key();
                pushTombs.removeAll(it.key());
            }
    }

    // Обратная сторона: сервер удалил ветку, мы "настаиваем на моём" —
    // заливаем наверх всё локальное поддерево, а не одну строку ветки
    QSet<QString> localRoots;

    for(const QString &id : uploadBranches)
        if(remote.tombstones.contains(id) && local.branches.contains(id))
            localRoots.insert(id);

    for(const QString &root : localRoots)
    {
        const QSet<QString> subtree=
            collectSubtree(root, localChildren, Category::TheirDelete);

        for(const QString &id : subtree)
        {
            uploadBranches << id;
            // Наше «настоять на моём» отменяет удаление и для потомков:
            // иначе локальная фаза удалений снесла бы только что залитое
            deleteLocal.removeAll(id);
        }

        for(auto it=local.notes.constBegin();
            it!=local.notes.constEnd(); ++it)
            if(subtree.contains(it.value().branchId)
               && actionFor(it.key(), Category::TheirDelete)!=Action::Skip)
            {
                uploadNotes << it.key();
                deleteLocal.removeAll(it.key());
            }
    }

    uploadNotes.removeDuplicates();
    downloadNotes.removeDuplicates();
    uploadBranches.removeDuplicates();
    downloadBranches.removeDuplicates();
    deleteLocal.removeDuplicates();
    pushTombs.removeDuplicates();

    // Порядок веток: родители раньше детей (переписывание могло добавить
    // ветки в конец списка)
    orderBranchesParentsFirst(local, uploadBranches);
    orderBranchesParentsFirst(remote, downloadBranches);

    SyncPlan result;
    result.uploadNotes=uploadNotes;
    result.downloadNotes=downloadNotes;
    result.uploadBranches=uploadBranches;
    result.downloadBranches=downloadBranches;
    result.deleteLocal=deleteLocal;
    result.pushTombs=pushTombs;
    return result;
}


QString serializeDefaults(const Decisions &decisions)
{
    QStringList parts;

    for(int i=0; i<5; ++i)
        parts << QString::number(static_cast<int>(
            decisions.category.value(static_cast<Category>(i),
                                     Action::Confirm)));

    return parts.join(QLatin1Char(','));
}


Decisions defaultsFromString(const QString &data)
{
    Decisions decisions=Decisions::defaults();
    const QStringList parts=data.split(QLatin1Char(','));

    if(parts.size()==5)
        for(int i=0; i<5; ++i)
        {
            bool ok=false;
            const int value=parts.at(i).toInt(&ok);

            if(ok && value>=0 && value<=4)
                decisions.category[static_cast<Category>(i)]=
                    static_cast<Action>(value);
        }

    return decisions;
}


int visibleTextLength(const QString &text)
{
    QString noTags=text;
    noTags.replace(QRegularExpression(QStringLiteral("<[^>]*>")),
                   QStringLiteral(" "));
    QString noEntities=noTags;
    noEntities.replace(
        QRegularExpression(QStringLiteral("&[a-zA-Z#0-9]{1,8};")),
        QStringLiteral(" "));
    return noEntities.trimmed().length();
}


bool isNearEmpty(const QString &text, int attaches)
{
    return visibleTextLength(text)<NEAR_EMPTY_CHARS && attaches==0;
}


Danger dangerFor(const Item &item, bool ownEmpty, bool otherEmpty)
{
    if(item.category!=Category::Edit)
        return Danger::None;

    if(ownEmpty && !otherEmpty)
        return Danger::MyEmpty;

    if(otherEmpty && !ownEmpty)
        return Danger::TheirEmpty;

    return Danger::None;
}


QString actionName(Action action)
{
    switch(action)
    {
    case Action::Apply:      return QObject::tr("Применить молча");
    case Action::Confirm:    return QObject::tr("Предоставить решать мне");
    case Action::TakeServer: return QObject::tr("Восстановить с сервера");
    case Action::ForceMine:  return QObject::tr("Настоять на моём");
    case Action::Skip:       return QObject::tr("Пропустить в этот раз");
    }

    return QString();
}


QString categoryName(Category category)
{
    switch(category)
    {
    case Category::Create:      return QObject::tr("Добавлено");
    case Category::Rename:      return QObject::tr("Переименовано");
    case Category::Edit:        return QObject::tr("Изменено");
    case Category::MyDelete:    return QObject::tr("Мои удаления");
    case Category::TheirDelete: return QObject::tr("Ихние удаления");
    }

    return QString();
}

} // namespace SyncPreview
