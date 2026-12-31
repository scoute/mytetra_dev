#ifndef SYNCSIDECAR_H
#define SYNCSIDECAR_H

#include <QMap>
#include <QStringList>

// Сайдкар синхронизации (mytetra.sync рядом с mytetra.xml, JSON).
// Свое состояние движка, стоковый xintrea файл не знает и игнорирует.
// entries: id -> {mtime, hash, kind}. mtime — мс последнего локального
// сейва (для шифрованных — время изменения blob-файла, внутрь не лезем).
// hash — SHA256 контента (текст как лежит / канонические поля ветки).
// tombstones: id -> время удаления. Чистятся только после подтверждения
// всех спаренных устройств (watermark'и хранит хаб, см. SyncHub позже).
class SyncSidecar
{
public:

    struct Entry
    {
        qint64 mtime=0;
        QString hash;
        QString kind; // "note" или "branch"
        QString treeHash; // note nodeHash / branch subtreeHash; пусто — пересчитать
        QStringList features; // render-фичи контента заметки (secret/headings/
                              // voice/audio); пусто = базовый набор или неизвестно
    };

    // Путь сайдкара для данного mytetra.xml (тот же каталог, имя mytetra.sync)
    static QString sidecarPathForXml(const QString &xmlFileName);

    // Загрузить с диска (нет файла — пустое состояние, не ошибка).
    // false — файл битый: состояние сбрасывается в пустое, вызывающий
    // решает (карантин/клонирование), молча не продолжаем
    bool load(const QString &xmlFileName);
    bool save(void) const;
    bool saveUnlocked(void) const; // тело save() под уже взятым локом (fix/385)

    // Состояние
    bool isLoaded(void) const;
    QString xmlFileName(void) const;

    // Записи
    void setEntry(const QString &id, qint64 mtime, const QString &hash,
                  const QString &kind, const QString &treeHash=QString(),
                  const QStringList &features=QStringList());
    // Как setEntry, но tombstone не снимается (fix/413): неявное
    // создание entry из диска при построении манифеста не должно
    // «воскрешать» запись, удаленную чужим tombstone-ом посреди
    // прерванной сессии (модель еще не сохранена, tombstone уже есть)
    void setEntryPreserveTombstone(const QString &id, qint64 mtime,
                                   const QString &hash, const QString &kind,
                                   const QString &treeHash=QString(),
                                   const QStringList &features=QStringList());
    bool hasEntry(const QString &id) const;
    Entry entry(const QString &id) const;
    QMap<QString, Entry> allEntries(void) const;

    // Удаление: запись уходит, появляется tombstone. Безвозвратного
    // стирания из журнала здесь нет — только через подтверждение спариваний
    void forget(const QString &id, qint64 deletedAt);
    QMap<QString, qint64> tombstones(void) const;
    void clearTombstone(const QString &id);

    // Единственный экземпляр на процесс (база одна активна).
    // init вызывается при открытии базы, дальше touch* пишут сами
    static SyncSidecar &instance(void);
    static void init(const QString &xmlFileName);
    static void shutdown(void);

    // Отметить сейв заметки: mtime=сейчас, hash контента, kind="note".
    // Пишет сайдкар на диск сразу (файл крошечный). Нет init — no-op
    static void touchNote(const QString &id, const QByteArray &contentBytes);

    // Отметить изменение без нового контента (поля, перемещение):
    // mtime=сейчас, hash прежний. Пишет на диск сразу
    static void touchFields(const QString &id);

    // Отметить удаление: запись уходит, появляется tombstone.
    // Пишет на диск сразу
    static void forgetNote(const QString &id);

    // Массовые операции (удаление 50k записей, приём 50k tombstone'ов):
    // save() на каждый id = перезапись всего файла на каждый id.
    // BulkGuard откладывает save до конца пачки (вложенность — счётчиком).
    // touch* на одиночных правках по-прежнему пишут сразу.
    static void beginBulk(void);
    static void endBulk(void);
    class BulkGuard
    {
    public:
        BulkGuard(void) { SyncSidecar::beginBulk(); }
        ~BulkGuard(void) { SyncSidecar::endBulk(); }
    };

    // Принять чужое состояние как свое (при apply пуша): mtime/hash
    // ставятся присланные, а не "сейчас". features — из чужого манифеста
    // (иначе принятая заметка с секретами молчала бы о них). Пишет сразу
    static void adopt(const QString &id, qint64 mtime,
                      const QString &hash, const QString &kind,
                      const QStringList &features=QStringList());

    // Детект render-фич контента заметки (порт и для мобилки, см. 619):
    // secret — якорь href="secret", headings — теги <h1>-<h6>,
    // voice+audio — схема voicenote://. Шифртекст маркеров не содержит.
    // Пусто = базовый набор (plain/table/math/ref/image)
    static QStringList noteContentFeatures(const QString &html);

    // Свежесть entry против файла: файл новее записи — сайдкар протух
    // (прямые дописки мимо сейва, старые версии, ручные правки).
    // Проверять перед отправкой хеша в манифест/pull (fix/628): иначе
    // пир получит чужой хеш + наши байты и упадет с hash mismatch.
    // Нет entry/файла — true (пересчетом займется вызывающий код)
    static bool isEntryFresh(const QString &id, const QString &filePath);

    // Принять чужой tombstone: запись стирается, время — удаленное.
    // Пишет сразу
    static void adoptTombstone(const QString &id, qint64 deletedAt);

    // Полный сброс журнала: entries и tombstones стираются целиком.
    // Нужен стратегиям "начать заново" (локальное состояние уходит
    // в корзину и пересоздается синком с чистого листа)
    static void reset(void);

    // Сброс только tombstone'ов: новая пара — новая эпоха, старые
    // удаления не должны поехать новому пиру и уничтожить его данные
    static void clearTombstones(void);

    // Молча выкинуть entry без tombstone (мусор удаленного поддерева:
    // его покрывает tombstone ветки). Пишет сразу
    static void dropEntry(const QString &id);

    // Хеш канонической сериализации полей ветки (QMap уже отсортирован)
    // плюс parentId: переезд ветки меняет хеш и потому синхронизируется.
    // parentId в формате провода ("" для корневого уровня, не "0")
    static QString hashBranchFields(const QMap<QString, QString> &fields,
                                    const QString &parentId=QString());

    // Отметить изменение ветки: mtime=сейчас, hash полей+родителя. Пишет сразу
    static void touchBranch(const QString &id,
                            const QMap<QString, QString> &fields,
                            const QString &parentId=QString());

    // Забыть ветку целиком (tombstone). Пишет сразу
    static void forgetBranch(const QString &id);

    // Кеш хешей файлов вложений: путь -> {hash, size, mtime}. Локальная
    // оптимизация манифеста (feat/325): без него каждый обход перечитывал
    // и sha256-ил все вложения базы (гигабайты на тяжелой базе, фриз GUI
    // на секунды). Протухание — по size+mtime файла: не совпали —
    // пересчет вызывающим. По сети кеш не едет, старые версии его
    // в файле игнорируют (неизвестный ключ JSON)
    struct AttachHash
    {
        QString hash;
        qint64 size=0;
        qint64 mtime=0;
    };

    // Пусто = промах (файла нет / менялся / кеш пуст). Вызывающий
    // считает сам и запоминает через setAttachHash
    QString cachedAttachHash(const QString &path,
                             qint64 size, qint64 mtime) const;

    // Запомнить хеш. Грязный флаг поднимается только на новое/измененное
    // значение: идемпотентные обходы не перезаписывают файл
    void setAttachHash(const QString &path, const QString &hash,
                       qint64 size, qint64 mtime);

    // true, если с прошлого сброса кеш учил что-то новое (для сейва
    // по факту, а не на каждый обход). Сбрасывает флаг
    bool takeAttachHashesDirty(void);

    // Путь append-журнала для данного mytetra.xml (feat/326):
    // touch* раньше переписывали весь mytetra.sync (O(размер базы)
    // на каждую правку заметки, на 100k+ это секунды фриза).
    // Теперь одно дописывание строки сюда, полная перезапись —
    // только при массовых операциях/конце сессии/компакции
    static QString journalPathForXml(const QString &xmlFileName);

private:

    // Дописать запись в append-журнал (O(1)). Порог превышен —
    // компакция: полная перезапись с очисткой журнала
    void appendJournal(const QString &id);

    // Надгробие/выкидывание entry — тоже журнальной строкой: массовое
    // удаление ветки раньше переписывало весь сайдкар на каждый id
    // поддерева (десятки гигабайт записи на SSD, fix/330)
    void appendTombJournal(const QString &id, qint64 deletedAt);
    void appendDropJournal(const QString &id);

    // Общий писатель строк + порог компакции
    void appendJournalObject(const QJsonObject &line);

    // Проиграть журнал поверх базового состояния (при load).
    // Оборванный хвост после краша отбрасывается молча
    void replayJournal(void);

    QString m_xmlFileName;
    QString m_sidecarPath;
    QString m_journalPath;
    bool m_loaded=false;
    QMap<QString, Entry> m_entries;
    QMap<QString, qint64> m_tombstones;
    QMap<QString, AttachHash> m_attachHashes;
    bool m_attachHashesDirty=false;

    // Бухгалтерия компакции (меняется из const save)
    mutable qint64 m_journalBytes=0; // оценка: журнал с последней полной записи
    mutable qint64 m_baseBytes=0;    // размер базового файла после неё
};

#endif // SYNCSIDECAR_H
