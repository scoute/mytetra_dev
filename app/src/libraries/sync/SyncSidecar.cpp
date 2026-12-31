#include <QFile>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QLockFile>
#include <QDebug>

#include "SyncSidecar.h"
#include "SyncDebug.h"


namespace
{

// Межпроцессный лок сайдкара (fix/385): GUI, MCP и sync-CLI могут
// держать одну базу; append в журнал и полная запись сериализуются
// локом <sidecar>.lock. Не взялся за 10 с — предупреждение и ход без
// него (доступность важнее строгой сериализации)
class SidecarFileLock
{
public:
    explicit SidecarFileLock(const QString &sidecarPath)
        : m_lock(sidecarPath+QStringLiteral(".lock"))
    {
        if(sidecarPath.isEmpty())
            return;

        m_acquired=m_lock.tryLock(10000);

        if(!m_acquired)
            qWarning() << "SyncSidecar: cross-process lock not acquired for"
                       << sidecarPath << "- proceeding without it";
    }

    ~SidecarFileLock()
    {
        if(m_acquired)
            m_lock.unlock();
    }

    SidecarFileLock(const SidecarFileLock &)=delete;
    SidecarFileLock &operator=(const SidecarFileLock &)=delete;

private:
    QLockFile m_lock;
    bool m_acquired=false;
};

} // namespace

namespace
{
SyncSidecar *g_instance=nullptr;

// Глубина bulk-пачки (массовые удаления/приём tombstone'ов).
// Пока >0, save() — no-op, реальная запись — в endBulk на нуле
int s_bulkDepth=0;
}


SyncSidecar &SyncSidecar::instance(void)
{    SYNC_TRACE();

    if(g_instance==nullptr)
        g_instance=new SyncSidecar();

    return *g_instance;
}


void SyncSidecar::init(const QString &xmlFileName)
{    SYNC_TRACE();

    SyncSidecar &self=instance();

    if(self.load(xmlFileName))
        return;

    // Не смогли прочитать файл — это НЕ порча: права/занятость/сбой ФС.
    // Переименовывать нельзя, иначе живой журнал теряется из-за
    // временной ошибки. Оставляем m_loaded=false (touch* станут no-op),
    // файл не трогаем — следующая попытка/скин прочитает его снова.
    const QString path=sidecarPathForXml(xmlFileName);
    const QString backup=path+QStringLiteral(".bak");

    // Битый основной: сначала пробуем резервную копию, потом карантин
    if(QFileInfo(path).isReadable() && QFile::exists(backup))
    {
        const QString quarantine=path+QStringLiteral(".corrupt-")
            +QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmmss"));

        if(QFile::rename(path, quarantine)
           && QFile::copy(backup, path)
           && self.load(xmlFileName))
        {
            // Восстановленный файл — снова только владелец (fix/446):
            // QFile::copy создает его по umask, минуя права 0600 из save()
            QFile::setPermissions(path, QFile::ReadUser | QFile::WriteUser);

            qWarning() << "SyncSidecar: journal was corrupt, restored from"
                       << backup << "(corrupt copy:" << quarantine << ")";
            return;
        }
    }

    if(!QFileInfo(path).isReadable())
    {
        qWarning() << "SyncSidecar: cannot read" << path
                   << "- journal left untouched, sync disabled until readable";
        return;
    }

    // Файл читается, но содержимое не наше (битый JSON/неизвестная
    // версия): убираем в карантин (не удаляем — данные могут быть нужны
    // более новой версии), начинаем с пустого состояния.
    const QString quarantine=path+QStringLiteral(".corrupt-")
        +QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmmss"));

    if(QFile::rename(path, quarantine))
    {
        qWarning() << "SyncSidecar: sidecar was corrupted/unsupported, moved to"
                   << quarantine;
    }
    else
    {
        qWarning() << "SyncSidecar: sidecar is corrupted and cannot be moved to"
                   << quarantine << "- journal left in place";
        return;
    }

    qWarning() << "SyncSidecar: sync journal (incl. tombstones) is lost, "
                  "deleted items may come back from peers until re-deleted";

    self.load(xmlFileName); // файла больше нет — пустое состояние, не ошибка
}


void SyncSidecar::shutdown(void)
{    SYNC_TRACE();

    delete g_instance;
    g_instance=nullptr;
}


void SyncSidecar::beginBulk(void)
{
    s_bulkDepth++;
}


void SyncSidecar::endBulk(void)
{
    if(s_bulkDepth>0 && --s_bulkDepth==0 && g_instance!=nullptr)
        g_instance->save();
}


void SyncSidecar::touchNote(const QString &id, const QByteArray &contentBytes)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded())
        return;

    const QString hash=QString::fromLatin1(
        QCryptographicHash::hash(contentBytes,
                                 QCryptographicHash::Sha256).toHex());

    // Фичи считаются из того же контента (шифртекст маркеров не имеет —
    // там честно выйдет пусто). Отдельного чтения файла не нужно:
    // байты уже в руках у вызывающего сейва
    g_instance->setEntry(id, QDateTime::currentMSecsSinceEpoch(),
                         hash, QStringLiteral("note"), QString(),
                         noteContentFeatures(QString::fromUtf8(contentBytes)));
    // Правка одной заметки не должна стоить O(размер базы): раньше
    // здесь был полный save() всего mytetra.sync (feat/326)
    g_instance->appendJournal(id);
}


QStringList SyncSidecar::noteContentFeatures(const QString &html)
{
    // Маркеры — те же, что понимает редактор (см. feat/618):
    // якорь секретов, заголовки h1-h6, пузыри voicenote://
    // (голос и аудио делят рендер). Шифртекст их не содержит.
    // Проверка по lower-кейсу низа — toHtml пишет теги строчными
    QStringList out;

    if(html.contains(QStringLiteral("href=\"secret\""))
       || html.contains(QStringLiteral("href='secret'")))
        out << QStringLiteral("secret");

    for(int level=1; level<=6; ++level)
        if(html.contains(QStringLiteral("<h%1").arg(level))
           || html.contains(QStringLiteral("<H%1").arg(level)))
        {
            out << QStringLiteral("headings");
            break;
        }

    if(html.contains(QStringLiteral("voicenote://")))
        out << QStringLiteral("voice") << QStringLiteral("audio");

    return out;
}


bool SyncSidecar::isEntryFresh(const QString &id, const QString &filePath)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return true;

    if(!g_instance->hasEntry(id))
        return true;

    // Один QFileInfo на оба вопроса (perf-аудит: две конструкции делали
    // два stat-сисйкола на каждую заметку манифеста, ~15k за обход)
    const QFileInfo info(filePath);

    // Файла нет — пересчитать не из чего, пусть решает вызывающий
    if(!info.isFile())
        return true;

    const qint64 fileMtime=info.lastModified().toMSecsSinceEpoch();

    return fileMtime<=g_instance->entry(id).mtime;
}


void SyncSidecar::touchFields(const QString &id)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    Entry old=g_instance->entry(id);

    g_instance->setEntry(id, QDateTime::currentMSecsSinceEpoch(),
                         old.hash, QStringLiteral("note"));
    // Одна правка полей — одна строка в журнал, не полная перезапись
    g_instance->appendJournal(id);
}void SyncSidecar::forgetNote(const QString &id)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    const qint64 deletedAt=QDateTime::currentMSecsSinceEpoch();
    g_instance->forget(id, deletedAt);
    // Надгробие — строкой в журнал: GUI-удаление большой ветки зовет
    // это на каждый id поддерева, полный сейв каждый раз жал SSD
    // гигабайтами (fix/330)
    g_instance->appendTombJournal(id, deletedAt);
}


void SyncSidecar::adopt(const QString &id, qint64 mtime,
                        const QString &hash, const QString &kind,
                        const QStringList &features)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    // mtime с провода не должен уходить в будущее (fix/424): пир с
    // «2046 годом» навсегда выигрывал LWW у всех локальных правок,
    // и они молча затирались. Клампим к now+1мин, как deletedAt
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    mtime=qBound<qint64>(0, mtime, now+60*1000);

    g_instance->setEntry(id, mtime, hash, kind, QString(), features);

    // Приём пуша с хаба: в bulk-пачке журнал дешевле полного сейва на
    // каждый id, конец пачки все равно компактирует. Вне гварда
    // (хабовый /push-note) — O(1) вместо перезаписи всего файла
    g_instance->appendJournal(id);
}


void SyncSidecar::adoptTombstone(const QString &id, qint64 deletedAt)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1").arg(id));

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    deletedAt=qBound<qint64>(0, deletedAt, now+60*1000);

    g_instance->forget(id, deletedAt);
    // Массовый прием удалений: строка в журнал, не полный сейв
    g_instance->appendTombJournal(id, deletedAt);
}


void SyncSidecar::reset(void)
{    SYNC_TRACE();

    if(g_instance==nullptr)
        return;

    g_instance->m_entries.clear();
    g_instance->m_tombstones.clear();

    if(g_instance->isLoaded())
        g_instance->save();

    syncDbg("sidecar: journal reset");
}


void SyncSidecar::clearTombstones(void)
{
    if(g_instance==nullptr)
        return;

    const int count=g_instance->m_tombstones.size();
    g_instance->m_tombstones.clear();

    if(g_instance->isLoaded())
        g_instance->save();

    if(count>0)
        syncDbg("sidecar: "+QString::number(count)
                +" tombstone(s) cleared (new pairing epoch)");
}


void SyncSidecar::dropEntry(const QString &id)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    // Запись уходит без своего tombstone'а: она покрыта tombstone'ом
    // удалённой ветки. Если оставить её надгробие (его успел создать
    // deleteRecord), оно уедет пиру как отдельное удаление — на 50k
    // записей это десятки тысяч мусорных tombstone'ов и O(n^2) в
    // подсчёте ущерба. Чистим заодно. Строка в журнал: каскад удаления
    // ветки зовет это на каждую запись поддерева (fix/330)
    g_instance->m_entries.remove(id);
    g_instance->m_tombstones.remove(id);
    g_instance->appendDropJournal(id);
}


QString SyncSidecar::hashBranchFields(const QMap<QString, QString> &fields,
                                        const QString &parentId)
{    SYNC_TRACE();

    QByteArray canonical;

    for(auto it=fields.constBegin(); it!=fields.constEnd(); ++it)
    {
        QString value=it.value();

        // Канонический crypt: "" вместо "0" старых баз (семантика одна).
        // Нормализация в одной точке — хеш, поэтому старые базы
        // сходятся без переписывания данных
        if(it.key()==QStringLiteral("crypt")
           && value==QStringLiteral("0"))
            value.clear();

        // Пустые значения не хешируем вообще: реальное приложение часть
        // атрибутов не пишет (нет ctime/icon = пустой ctime/icon),
        // а round-trip через JSON/apply их то роняет, то возвращает.
        // Без этого хеш вечно расходится на пустом месте, и каждая
        // такая ветка висит в конфликтах. Непустое <-> пустое —
        // по-прежнему разница (иконку сняли — видно)
        if(value.isEmpty())
            continue;

        canonical+=it.key().toUtf8();
        canonical+='=';
        canonical+=value.toUtf8();
        canonical+='\n';
    }

    canonical+="parent=";
    canonical+=parentId.toUtf8();
    canonical+='\n';

    return QString::fromLatin1(
        QCryptographicHash::hash(canonical,
                                 QCryptographicHash::Sha256).toHex());
}


void SyncSidecar::touchBranch(const QString &id,
                              const QMap<QString, QString> &fields,
                              const QString &parentId)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    g_instance->setEntry(id, QDateTime::currentMSecsSinceEpoch(),
                         hashBranchFields(fields, parentId),
                         QStringLiteral("branch"));
    // Переименование/иконка ветки — строка в журнал, без полной записи
    g_instance->appendJournal(id);
}


void SyncSidecar::forgetBranch(const QString &id)
{    SYNC_TRACE();

    if(g_instance==nullptr || !g_instance->isLoaded() || id.isEmpty())
        return;

    const qint64 deletedAt=QDateTime::currentMSecsSinceEpoch();
    g_instance->forget(id, deletedAt);
    g_instance->appendTombJournal(id, deletedAt);
}


QString SyncSidecar::sidecarPathForXml(const QString &xmlFileName)
{
    // Тот же каталог, фиксированное имя. Подкаталоги баз не поддерживаются:
    // mytetra.xml всегда один на базу
    return QFileInfo(xmlFileName).absolutePath()+
           QStringLiteral("/mytetra.sync");
}


QString SyncSidecar::journalPathForXml(const QString &xmlFileName)
{
    // Рядом с сайдкаром: отдельное имя, старые версии его не знают
    // и не трогают (как и сайдкар — это локальное состояние движка)
    return sidecarPathForXml(xmlFileName)+QStringLiteral(".journal");
}


bool SyncSidecar::load(const QString &xmlFileName)
{    SYNC_TRACE();

    m_xmlFileName=xmlFileName;
    m_sidecarPath=sidecarPathForXml(xmlFileName);
    m_journalPath=journalPathForXml(xmlFileName);
    m_entries.clear();
    m_tombstones.clear();
    m_attachHashes.clear();
    m_attachHashesDirty=false;
    m_journalBytes=0;
    m_baseBytes=0;
    m_loaded=false;

    QFile file(m_sidecarPath);

    if(!file.exists())
    {
        // Пропавший основной файл, но есть резервная копия (например,
        // оборвалось сохранение) — поднимаем её
        const QString backup=m_sidecarPath+QStringLiteral(".bak");

        if(QFile::exists(backup))
        {
            if(QFile::copy(backup, m_sidecarPath))
            {
                QFile::setPermissions(m_sidecarPath,
                                      QFile::ReadUser | QFile::WriteUser);
                qWarning() << "SyncSidecar: restored missing journal from"
                           << backup;
            }
            file.setFileName(m_sidecarPath);
        }

        if(!file.exists())
        {
            // Сайдкара нет — первое знакомство движка с базой.
            // Не ошибка: состояние строится с нуля при сейвах.
            // Журнал при этом мог остаться (базу потеряли, тачи
            // успели уехать): проигрываем его и на пустое состояние
            m_loaded=true;
            replayJournal();
            return true;
        }
    }

    if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    QJsonParseError parseError;
    const QJsonDocument doc=QJsonDocument::fromJson(file.readAll(),
                                                    &parseError);
    file.close();

    if(parseError.error!=QJsonParseError::NoError || !doc.isObject())
    {
        // Журнал НЕ удаляем (fix/412): init восстановит базу из .bak
        // и проиграет журнал поверх — строки журнала относительно
        // последнего полного сейва и поверх бэкапа сходятся
        return false;
    }

    const QJsonObject root=doc.object();

    if(root.value(QStringLiteral("version")).toInt(0)!=1)
    {
        // Журнал не трогаем по той же причине (fix/412)
        return false;
    }

    const QJsonObject entries=root.value(QStringLiteral("entries")).toObject();

    for(auto it=entries.constBegin(); it!=entries.constEnd(); ++it)
    {
        const QJsonObject e=it.value().toObject();
        Entry entry;
        entry.mtime=e.value(QStringLiteral("mtime")).toVariant().toLongLong();
        entry.hash=e.value(QStringLiteral("hash")).toString();
        entry.kind=e.value(QStringLiteral("kind")).toString();
        entry.treeHash=e.value(QStringLiteral("treeHash")).toString();

        // features может не быть (старый журнал): пусто = базовый набор
        for(const QJsonValue &v : e.value(QStringLiteral("features")).toArray())
            if(v.isString() && !v.toString().isEmpty())
                entry.features << v.toString();

        m_entries.insert(it.key(), entry);
    }

    const QJsonObject tombs=root.value(QStringLiteral("tombstones")).toObject();

    for(auto it=tombs.constBegin(); it!=tombs.constEnd(); ++it)
        m_tombstones.insert(it.key(), it.value().toVariant().toLongLong());

    // Кеш хешей вложений (feat/325): в старых журналах секции нет —
    // пустой кеш, первый обход манифеста его наполнит и запишет
    const QJsonObject attachHashes=
        root.value(QStringLiteral("attachHashes")).toObject();

    for(auto it=attachHashes.constBegin();
        it!=attachHashes.constEnd(); ++it)
    {
        const QJsonObject a=it.value().toObject();
        AttachHash cached;
        cached.hash=a.value(QStringLiteral("hash")).toString();
        cached.size=a.value(QStringLiteral("size")).toVariant().toLongLong();
        cached.mtime=a.value(QStringLiteral("mtime")).toVariant()
                        .toLongLong();

        if(!cached.hash.isEmpty())
            m_attachHashes.insert(it.key(), cached);
    }

    // Компакция меряет журнал против размера базового файла
    m_baseBytes=QFileInfo(m_sidecarPath).size();

    m_loaded=true;
    replayJournal();

    syncDbg("sidecar loaded: "+QString::number(m_entries.size())
            +" entries, "+QString::number(m_tombstones.size())
            +" tombstones, "+QString::number(m_attachHashes.size())
            +" attach hashes, journal "
            +QString::number(m_journalBytes)+" bytes");
    return true;
}


bool SyncSidecar::save(void) const
{
    SidecarFileLock lock(m_sidecarPath);

    return saveUnlocked();
}


bool SyncSidecar::saveUnlocked(void) const
{    SYNC_TRACE();

    if(s_bulkDepth>0)
        return true; // сейв отложен до endBulk (массовая операция)

    if(!m_loaded || m_sidecarPath.isEmpty())
        return false;

    // Резервная копия прошлого валидного журнала: QSaveFile спасает от
    // обрезанной записи, но не от логической порчи/случайного удаления
    {
        const QString backup=m_sidecarPath+QStringLiteral(".bak");

        if(QFile::exists(m_sidecarPath))
        {
            QFile::remove(backup);

            if(!QFile::copy(m_sidecarPath, backup))
                qWarning() << "SyncSidecar: cannot backup" << m_sidecarPath;
            else
                QFile::setPermissions(backup, QFile::ReadUser | QFile::WriteUser);
        }
    }

    // Слияние с диском перед полной записью (fix/418): другой
    // процесс (GUI/MCP/CLI) мог уже дописать свои строки в журнал,
    // а наша память старше. Загружаем актуальное состояние диска
    // (база + replay журнала) и мёрджим по mtime/времени tombstone:
    // свежее побеждает, иначе удаление журнала ниже теряло чужие
    // правки и tombstone'ы безвозвратно
    QMap<QString, Entry> mergedEntries=m_entries;
    QMap<QString, qint64> mergedTombs=m_tombstones;
    QMap<QString, AttachHash> mergedAttachHashes=m_attachHashes;

    {
        SyncSidecar diskState;

        if(!m_xmlFileName.isEmpty() && diskState.load(m_xmlFileName))
        {
            for(auto it=diskState.m_tombstones.constBegin();
                it!=diskState.m_tombstones.constEnd(); ++it)
            {
                const QString id=it.key();
                const qint64 at=it.value();
                const auto entryIt=mergedEntries.find(id);

                if(entryIt!=mergedEntries.constEnd() && entryIt->mtime>at)
                    continue; // наша запись новее чужого надгробия

                if(!mergedTombs.contains(id) || mergedTombs.value(id)<at)
                    mergedTombs[id]=at;

                mergedEntries.remove(id);
            }

            for(auto it=diskState.m_entries.constBegin();
                it!=diskState.m_entries.constEnd(); ++it)
            {
                const QString id=it.key();
                const Entry &diskEntry=it.value();

                if(mergedTombs.contains(id)
                   && mergedTombs.value(id)>=diskEntry.mtime)
                    continue; // надгробие не старше записи

                const auto entryIt=mergedEntries.find(id);

                if(entryIt==mergedEntries.constEnd()
                   || diskEntry.mtime>entryIt->mtime)
                {
                    mergedEntries[id]=diskEntry;
                    mergedTombs.remove(id);
                }
            }

            for(auto it=diskState.m_attachHashes.constBegin();
                it!=diskState.m_attachHashes.constEnd(); ++it)
            {
                const auto hashIt=mergedAttachHashes.find(it.key());

                if(hashIt==mergedAttachHashes.constEnd()
                   || it.value().mtime>hashIt->mtime)
                    mergedAttachHashes[it.key()]=it.value();
            }
        }
    }

    QJsonObject entries;

    for(auto it=mergedEntries.constBegin(); it!=mergedEntries.constEnd(); ++it)
    {
        QJsonObject e;
        e[QStringLiteral("mtime")]=it.value().mtime;
        e[QStringLiteral("hash")]=it.value().hash;
        e[QStringLiteral("kind")]=it.value().kind;

        if(!it.value().treeHash.isEmpty())
            e[QStringLiteral("treeHash")]=it.value().treeHash;

        if(!it.value().features.isEmpty())
            e[QStringLiteral("features")]=QJsonArray::fromStringList(it.value().features);

        entries.insert(it.key(), e);
    }

    QJsonObject tombs;

    for(auto it=mergedTombs.constBegin(); it!=mergedTombs.constEnd(); ++it)
        tombs.insert(it.key(), it.value());

    QJsonObject root;
    root[QStringLiteral("version")]=1;
    root[QStringLiteral("entries")]=entries;
    root[QStringLiteral("tombstones")]=tombs;

    // Кеш хешей вложений: пишем только непустой — файлы без вложений
    // остаются в прежнем формате байт в байт
    if(!mergedAttachHashes.isEmpty())
    {
        QJsonObject attachHashes;

        for(auto it=mergedAttachHashes.constBegin();
            it!=mergedAttachHashes.constEnd(); ++it)
        {
            QJsonObject a;
            a[QStringLiteral("hash")]=it.value().hash;
            a[QStringLiteral("size")]=it.value().size;
            a[QStringLiteral("mtime")]=it.value().mtime;
            attachHashes.insert(it.key(), a);
        }

        root[QStringLiteral("attachHashes")]=attachHashes;
    }

    // Атомарно (QSaveFile): обрыв посреди записи раньше оставлял
    // обрезанный JSON, load() его не брал и журнал терялся целиком
    QSaveFile file(m_sidecarPath);

    if(!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        qWarning() << "SyncSidecar: cannot write" << m_sidecarPath;
        return false;
    }

    const QByteArray payload=QJsonDocument(root).toJson(QJsonDocument::Compact);
    const qint64 written=file.write(payload);

    if(written!=payload.size())
    {
        qWarning() << "SyncSidecar: short write" << written << "of"
                   << payload.size() << "bytes for" << m_sidecarPath;
        file.cancelWriting();
        syncDbg("sidecar: SAVE FAILED (short write) "+m_sidecarPath);
        return false;
    }

    if(!file.commit())
    {
        qWarning() << "SyncSidecar: commit failed for" << m_sidecarPath;
        syncDbg("sidecar: SAVE FAILED "+m_sidecarPath);
        return false;
    }

    // Сайдкар базы — только владелец (fix/406)
    QFile::setPermissions(m_sidecarPath, QFile::ReadUser | QFile::WriteUser);

    // Полная запись поглотила журнал: все его строки уже в базе.
    // Хвост журнала после нее — только мусор (idempotent, но незачем)
    QFile::remove(m_journalPath);
    m_journalBytes=0;
    m_baseBytes=static_cast<qint64>(QFileInfo(m_sidecarPath).size());

    return true;
}


// Дописать одну запись в append-журнал (feat/326): правка заметки
// стоит O(1) вместо полной перезаписи mytetra.sync. Компакция —
// по порогу от размера базы, чтобы журнал не рос бесконечно

void SyncSidecar::appendJournal(const QString &id)
{    SYNC_TRACE();

    if(id.isEmpty())
        return;

    const Entry entry=m_entries.value(id);

    // Одна строка = один JSON: реплей читает построчно, оборванный
    // хвост после краша отбрасывается как неполная строка
    QJsonObject line;
    line[QStringLiteral("id")]=id;
    line[QStringLiteral("mtime")]=entry.mtime;
    line[QStringLiteral("hash")]=entry.hash;
    line[QStringLiteral("kind")]=entry.kind;

    if(!entry.treeHash.isEmpty())
        line[QStringLiteral("treeHash")]=entry.treeHash;

    if(!entry.features.isEmpty())
        line[QStringLiteral("features")]=
            QJsonArray::fromStringList(entry.features);

    appendJournalObject(line);
}


// Надгробие журнальной строкой (fix/330): массовое удаление ветки
// раньше переписывало весь сайдкар на каждый id поддерева —
// десятки гигабайт записи на SSD

void SyncSidecar::appendTombJournal(const QString &id, qint64 deletedAt)
{    SYNC_TRACE();

    if(id.isEmpty())
        return;

    QJsonObject line;
    line[QStringLiteral("tomb")]=id;
    line[QStringLiteral("at")]=deletedAt;
    appendJournalObject(line);
}


// Выкидывание entry без надгробия — журнальной строкой (fix/330)

void SyncSidecar::appendDropJournal(const QString &id)
{    SYNC_TRACE();

    if(id.isEmpty())
        return;

    QJsonObject line;
    line[QStringLiteral("drop")]=id;
    appendJournalObject(line);
}


void SyncSidecar::appendJournalObject(const QJsonObject &line)
{    SYNC_TRACE();

    // Append + fsync + возможная компакция — под межпроцессным локом
    // (fix/385), вложенный сейв идет через saveUnlocked
    SidecarFileLock lock(m_sidecarPath);

    QFile journal(m_journalPath);

    if(!journal.open(QIODevice::WriteOnly | QIODevice::Append
                     | QIODevice::Text))
    {
        // Журнал недоступен — честный откат к старой семантике:
        // состояние обязано попасть на диск, пусть и полной записью
        saveUnlocked();
        return;
    }

    const QByteArray payload=
        QJsonDocument(line).toJson(QJsonDocument::Compact)+QByteArray(1, '\n');

    if(journal.write(payload)!=payload.size())
    {
        qWarning() << "SyncSidecar: journal short write" << m_journalPath;
        journal.close();
        saveUnlocked();
        return;
    }

    // fsync перед close (fix/375): без него потеря питания оставляла
    // append в буферах ОС, и tombstone удаленной записи воскресал
    journal.flush();

#ifdef Q_OS_UNIX
    if(::fsync(static_cast<int>(journal.handle()))!=0)
        qWarning() << "SyncSidecar: journal fsync failed" << m_journalPath;
#endif

    journal.close();
    m_journalBytes+=payload.size();

    // Компакция: журнал не должен расти бесконечно. Порог — четверть
    // базового файла (но не меньше мегабайта): частые правки на большой
    // базе копятся и раз в N тысяч правок сходятся в полную запись
    const qint64 threshold=qMax<qint64>(1024*1024, m_baseBytes/4);

    if(m_journalBytes>threshold)
    {
        syncDbg("sidecar: journal compact at "
                +QString::number(m_journalBytes)+" bytes");
        saveUnlocked();
    }
}


// Проиграть append-журнал поверх базового состояния (вызывается из
// load). Строка = setEntry: entry обновляется, tombstone снимается.
// Оборванный хвост (краш посреди записи) отбрасывается молча,
// битая строка в середине останавливает реплей: остальное честно
// потеряно и пересчитается через isEntryFresh при первом манифесте

void SyncSidecar::replayJournal(void)
{    SYNC_TRACE();

    QFile journal(m_journalPath);

    if(!journal.exists())
        return;

    if(!journal.open(QIODevice::ReadOnly))
    {
        qWarning() << "SyncSidecar: cannot open journal" << m_journalPath;
        return;
    }

    const QByteArray data=journal.readAll();
    journal.close();

    m_journalBytes=data.size();

    int pos=0;
    int applied=0;
    int validBytes=0;

    while(pos<data.size())
    {
        const int lineEnd=data.indexOf('\n', pos);

        // Хвост без перевода строки — оборванная запись после краха
        if(lineEnd<0)
        {
            syncDbg("sidecar: journal torn tail "
                    +QString::number(data.size()-pos)+" bytes, dropped");
            break;
        }

        const QByteArray raw=data.mid(pos, lineEnd-pos);
        pos=lineEnd+1;

        QJsonParseError parseError;
        const QJsonDocument doc=QJsonDocument::fromJson(raw, &parseError);

        if(parseError.error!=QJsonParseError::NoError || !doc.isObject())
        {
            qWarning() << "SyncSidecar: journal corrupt line at offset"
                       << pos << "in" << m_journalPath
                       << ", replay stopped";
            break;
        }

        const QJsonObject line=doc.object();
        validBytes=lineEnd+1;

        // Надгробие (fix/330): entry стирается, время — удаленное.
        // Семантика forget()
        const QString tombId=line.value(QStringLiteral("tomb")).toString();

        if(!tombId.isEmpty())
        {
            m_entries.remove(tombId);
            m_tombstones.insert(
                tombId,
                line.value(QStringLiteral("at")).toVariant().toLongLong());
            ++applied;
            continue;
        }

        // Выкидывание entry без надгробия (покрыто tombstone'ом ветки):
        // семантика dropEntry()
        const QString dropId=line.value(QStringLiteral("drop")).toString();

        if(!dropId.isEmpty())
        {
            m_entries.remove(dropId);
            m_tombstones.remove(dropId);
            ++applied;
            continue;
        }

        const QString id=line.value(QStringLiteral("id")).toString();

        if(id.isEmpty())
            continue;

        Entry entry;
        entry.mtime=line.value(QStringLiteral("mtime")).toVariant()
                      .toLongLong();
        entry.hash=line.value(QStringLiteral("hash")).toString();
        entry.kind=line.value(QStringLiteral("kind")).toString();
        entry.treeHash=line.value(QStringLiteral("treeHash")).toString();

        for(const QJsonValue &v : line.value(QStringLiteral("features")).toArray())
            if(v.isString() && !v.toString().isEmpty())
                entry.features << v.toString();

        // Семантика setEntry: живая запись снимает свое надгробие
        m_entries.insert(id, entry);
        m_tombstones.remove(id);
        ++applied;
    }

    // Битый хвост усекаем (fix/412): иначе следующий append
    // дописывал валидную строку вплотную к оборванной, и она
    // терялась вместе со всеми последующими при следующем replay
    if(validBytes<data.size())
    {
        QFile tail(m_journalPath);

        if(tail.open(QIODevice::ReadWrite))
        {
            tail.resize(validBytes);
            tail.close();
            m_journalBytes=validBytes;
            qWarning() << "SyncSidecar: journal truncated to"
                       << validBytes << "valid bytes";
        }
    }

    if(applied>0)
        syncDbg("sidecar: journal replayed "+QString::number(applied)
                +" line(s), "+QString::number(m_journalBytes)+" bytes");
}


bool SyncSidecar::isLoaded(void) const
{
    return m_loaded;
}


QString SyncSidecar::xmlFileName(void) const
{
    return m_xmlFileName;
}


void SyncSidecar::setEntry(const QString &id, qint64 mtime,
                           const QString &hash, const QString &kind,
                           const QString &treeHash,
                           const QStringList &features)
{
    if(id.isEmpty())
        return;

    Entry e;
    e.mtime=mtime;
    e.hash=hash;
    e.kind=kind;
    e.treeHash=treeHash;
    e.features=features;
    m_entries.insert(id, e);
    m_tombstones.remove(id);
}


void SyncSidecar::setEntryPreserveTombstone(const QString &id, qint64 mtime,
                                            const QString &hash,
                                            const QString &kind,
                                            const QString &treeHash,
                                            const QStringList &features)
{
    if(id.isEmpty())
        return;

    Entry e;
    e.mtime=mtime;
    e.hash=hash;
    e.kind=kind;
    e.treeHash=treeHash;
    e.features=features;
    m_entries.insert(id, e);
    // m_tombstones не трогаем (fix/413)
}


bool SyncSidecar::hasEntry(const QString &id) const
{
    return m_entries.contains(id);
}


SyncSidecar::Entry SyncSidecar::entry(const QString &id) const
{
    return m_entries.value(id);
}


QMap<QString, SyncSidecar::Entry> SyncSidecar::allEntries(void) const
{
    return m_entries;
}


void SyncSidecar::forget(const QString &id, qint64 deletedAt)
{    SYNC_TRACE();

    m_entries.remove(id);

    if(!id.isEmpty())
        m_tombstones.insert(id, deletedAt);
}


QMap<QString, qint64> SyncSidecar::tombstones(void) const
{
    return m_tombstones;
}


// Кеш хешей вложений (feat/325): манифест раньше перечитывал все
// файлы вложений при каждом обходе. Свежесть — точное совпадение
// size+mtime: расхождение означает перезапись файла и пересчет

QString SyncSidecar::cachedAttachHash(const QString &path,
                                      qint64 size, qint64 mtime) const
{    SYNC_TRACE();

    const AttachHash cached=m_attachHashes.value(path);

    if(cached.hash.isEmpty())
        return QString();

    if(cached.size!=size || cached.mtime!=mtime)
        return QString();

    return cached.hash;
}


void SyncSidecar::setAttachHash(const QString &path, const QString &hash,
                                qint64 size, qint64 mtime)
{    SYNC_TRACE();

    if(path.isEmpty() || hash.isEmpty())
        return;

    const AttachHash old=m_attachHashes.value(path);

    if(old.hash==hash && old.size==size && old.mtime==mtime)
        return; // Идемпотентный обход: файл не менялся, перезаписи нет

    AttachHash cached;
    cached.hash=hash;
    cached.size=size;
    cached.mtime=mtime;
    m_attachHashes.insert(path, cached);
    m_attachHashesDirty=true;
}


bool SyncSidecar::takeAttachHashesDirty(void)
{    SYNC_TRACE();

    const bool dirty=m_attachHashesDirty;
    m_attachHashesDirty=false;
    return dirty;
}


void SyncSidecar::clearTombstone(const QString &id)
{
    m_tombstones.remove(id);
}
