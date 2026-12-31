#ifndef TREENODE_H
#define TREENODE_H

#include <QModelIndex>
#include <QObject>
#include <QMap>
#include <QHash>
#include <QSet>
#include <QList>
#include <QDomElement>
#include <QDateTime>
#include <QRegularExpression>

#include "TreeModel.h"

// KnowTreeModel - класс с удобными методами для управления данными дерева
// Внимание! Данный класс наследуется от класса TreeModel


class ClipboardBranch;
class Record;
class QXmlStreamWriter;
class BacklinkIndex;
class EditorShowTextDispatcher;

// Легкий снимок для выбора заметки: имя, ветка, метки.
// Один проход по дереву, только поля из памяти, без чтения файлов.
// locked = ветка под закрытым шифром (в выбор не попадает).
// Нижние регистры предподсчитаны чтобы фильтр не lower()ил на кейстрок
struct NoteIndexEntry
{
  QString id;
  QString name;
  QString branch;
  QString branchPath;
  QString tags;
  QString nameLower;
  QString branchLower;
  QString tagsLower;
  bool locked=false;
};

// Одна строка детализации статистики: откуда что посчиталось
struct BaseStatRow
{
  QString branchPath; // Имена веток от корня через " / "
  QString noteName;
  QString recordId;
  int files=0;
  int images=0;
  int links=0;
  int tags=0;
};

class KnowTreeModel : public TreeModel
{
    Q_OBJECT

public:
    // P3: индекс и диспетчер внедряются (были BacklinkIndex/EditorShowTextDispatcher::instance())
    KnowTreeModel(BacklinkIndex *backlinks, EditorShowTextDispatcher *dispatcher, QObject *parent = nullptr);

 BacklinkIndex *backlinkIndex(void) const;
 EditorShowTextDispatcher *showTextDispatcher(void) const;
    ~KnowTreeModel();

    //! Загрузка данных из файла формата mytetra.xml
    //! Полное имя файла запоминается
    // false = файл не загрузился и rootItem не создан/не тронут:
    // вызывающий обязан не продолжать работу с моделью (fix/402)
    bool initFromXML(QString fileName);

    // Хорошая копия базы для восстановления (см. 513)
    struct XmlBackupInfo
    {
        QString path;
        QDateTime modified;
        qint64 size=0;
        int branches=0;
        int records=0;
    };

    // Ротация хороших копий рядом с базой (1..3). Пропускается
    // если свежая копия идентична текущей
    static void rotateBackups(const QString &xmlFileName);

    // Кандидаты бэкапов с проверкой чтением: только годные
    static QList<XmlBackupInfo> usableBackups(const QString &xmlFileName);

    // Быстрая проверка файла базы без загрузки в модель:
    // well-formed XML с корнем root. Считает ветки и записи
    static bool scanBackupFile(const QString &path, int *branches, int *records);

    //! Перечитывание данных из файла формата mytetra.xml
    //! Используется имя файла, запомненное в initFromXML()
    void reload(void);

    //! Очистка модели
    void clear(void);

    QDomElement exportFullModelDataToDom(TreeItem *root);
    void exportFullModelDataToStreamWriter(QXmlStreamWriter *xmlWriter, TreeItem *root);

    //! Сохранения данных дерева в XML-файл
    //! Используется имя файла, запомненное в initFromXML()
    void save(void);

    //! Добавление новой подветки к указанной ветке
    void addNewChildBranch(const QModelIndex &index, QMap<QString, QString> branchFields);

    //! Добавление новой ветки после указанной ветки
    void addNewSiblingBranch(const QModelIndex &index, QMap<QString, QString> branchFields);

    //! Добавление новой подветки к Item элементу.
    //! skipAutoEncrypt=true — не превращать в шифрованную под шифрованным
    //! родителем (нужно синку: шифртекст приходит готовым от пира,
    //! шифровать его ключом было бы порчей; см. createSyncedBranch)
    void addNewBranch(TreeItem *parent, QMap<QString, QString> branchFields,
                      bool skipAutoEncrypt=false);

    // --- Wi-Fi sync v2 (порт с develop-v1-sync, feat/614) ---
    // Создание ветки из синка: id и поля сохраняются как есть
    // (включая шифртекст), авто-шифрования нет. Пустой parentId — корень.
    // Возвращает id или пусто при ошибке
    QString createSyncedBranch(const QString &parentId,
                               const QMap<QString, QString> &fields);

    // Переезд ветки из синка: смена родителя с сохранением id.
    // Пустой parentId — корень. false — ветки/родителя нет, тот же
    // родитель, цикл. Виды уведомляются через begin/endMoveRows
    bool moveSyncedBranch(const QString &id, const QString &newParentId);

    // Корень дерева для обхода (напр. построение sync-манифеста).
    // Сам корневой псевдо-элемент (id "0") не синхронизируется
    const TreeItem *getRootItemPublic(void) const;


    //! Перемещение ветки вверх
    QModelIndex moveUpBranch(const QModelIndex &index);

    //! Перемещение ветки вниз
    QModelIndex moveDownBranch(const QModelIndex &index);

    //! Перемещение ветки к другой ветке с сохранением идентификатора.
    //! asChild=true - сделать подветкой targetId, иначе - соседней после нее.
    //! Файлы записей не трогаются, т.к. идентификаторы не меняются.
    //! Возвращает false если ветка не найдена или цель внутри источника
    bool moveBranch(const QString &sourceId, const QString &targetId, bool asChild);


    //! Получение индекса подчиненного элемента с указанным номером
    QModelIndex indexChildren(const QModelIndex &parent, int n) const;
    
    QModelIndex getIndexByItem(TreeItem *item);

    //! Получение ветки с указанным ID. O(1) по ленивому индексу
    //! (один полный обход при первом запросе после правок).
    //! Нет ветки - nullptr, как и раньше
    TreeItem *getItemById(const QString &id);

    //! Возвращает общее количество записей, хранимых в дереве
    int getAllRecordCount(void);

    //! Одна запись для тяжелых сканов: id + dir/file из mytetra.xml
    struct RecordFileRef
    {
      QString id;
      QString dir;
      QString file;
    };

    //! Все записи базы одним нерекурсивным обходом за O(n).
    //! Тяжелым сканам (бэклинки) нельзя ходить getRecord(id):
    //! поиск каждой записи рекурсией по дереву дает O(n^2),
    //! на 100k+ это минуты вместо секунд (см. 494)
    QList<RecordFileRef> getAllRecordFileRefs(void);

    //! Возвращает общее количество веток в дереве (без невидимого корня)
    int getBranchCount(void) const;

    //! Два уровня статистики. Fast считается только по mytetra.xml
    //! (ветки, записи, аттачи из DOM, метки из полей): без чтения
    //! text.html и обхода каталогов: секунды на 100k+ базе вместо десятков секунд.
    //! Full добавляет картинки на диске и distinct-ссылки mytetra://
    //! из текстов (одна ссылка в десяти заметках - одна ссылка; Qt
    //! дробит одну ссылку на несколько <a href>, голый подсчет врет).
    //! Тексты читаются тихо (нет файла = пусто, закрытый шифр = пусто).
    enum class StatsLevel { Fast, Full };

    //! Общая статистика базы запрошенного уровня. Считается один раз,
    //! дальше кеш: точечные обновления строк (refreshRecordStats)
    //! и сброс флага на структурных правках. Уровень обязателен
    //! параметром: тяжелый Full нельзя включать неявно
    void getBaseStats(int &branches, int &records, int &files, int &images, int &links, int &tags,
                      StatsLevel level);

    //! Построчная детализация статистики для диалога по клику:
    //! каждая запись со своим путем, счетчиками и идентификатором
    //! (двойной клик прыгает к заметке). Уровень обязателен параметром:
    //! Fast отдает кеш как есть (колонки картинок и ссылок в нем могут
    //! быть нулевыми), Full гарантирует полный пересчет
    QList<BaseStatRow> getBaseStatRows(StatsLevel level);

    //! Каким уровнем заполнен текущий кеш (false после invalidate
    //! до первого пересчета). Диалог деталей подписывает заголовок
    bool isFullStats(void) const;

    //! Сбросить кеш статистики: следующий запрос посчитает все заново.
    //! Вызывается на структурных правках (ветки, bulk-операции),
    //! построчные правки идут через refresh/remove без сброса.
    //! Заодно сбрасывает ленивый id-индекс (те же события двигают
    //! записи и ветки, висячие указатели недопустимы)
    void invalidateStats(void);

    //! Пересчитать одну запись (текст, метки, аттачи): distinct-наборы
    //! правятся через счетчики ссылок, полного прохода нет.
    //! Нет записи - строка тихо выкидывается. При грязном кеше
    //! сначала полный пересчет текущим уровнем (isFullStats)
    void refreshRecordStats(const QString &recordId);

    //! Выкинуть одну запись из кеша (удаление). При грязном кеше
    //! ничего не делает: пересчет все равно впереди
    void removeRecordStats(const QString &recordId);
    
    //! Возвращает количество записей в ветке и всех подветках
    int getRecordCountForItem(const TreeItem *item);

    QString pasteNewChildBranch(const QModelIndex &index, ClipboardBranch *subbranch);
    QString pasteNewSiblingBranch(const QModelIndex &index, ClipboardBranch *subbranch);

    //! Данные для вида. Переопределен чтобы красить вырезанную ветку серым
    QVariant data(const QModelIndex &index, int role) const;

    //! ID ветки в состоянии "вырезана" (серая, ждет вставки-перемещения).
    //! Пустая строка означает отсутствие вырезания. Состояние только
    //! в памяти, в mytetra.xml не сохраняется и после перезагрузки сброшено
    QString cutBranchId(void) const;
    void setCutBranchId(const QString &id);
    void clearCutBranchId(void);

    void reEncrypt(QString previousPassword, QString currentPassword);

    bool isContainsCryptBranches(void);
    bool isItemContainsCryptBranches(TreeItem *item);

    bool isItemContainsBlockRecords(TreeItem *item);

    QStringList getRecordPath(const QString &recordId);

    // Подверсия базы из последнего checkFormat (0 - не грузили)
    int baseSubVersion(void) const;

    // Поколение дерева: +1 на каждую полную перестройку (init/clear).
    // Отложенные обработчики сверяют с ним захваченные QModelIndex:
    // internalPointer протухшего индекса смотрит в удаленный TreeItem
    // (fix/623)
    quint64 treeGeneration(void) const;

    // Максимум читаемой подверсии: пишем CURRENT_FORMAT_SUBVERSION (1.2),
    // но базы 1.3 (штамп heavy до feat/618) открываем — favor там
    // обычным атрибутом и ничему не мешает
    static const int READ_MAX_SUBVERSION=3;

    //! Указатель на запись по id. O(1) по индексу + линейный поиск
    //! внутри одной ветки. Нет записи - nullptr (раньше уходил
    //! в criticalError через пустой путь, теперь тихо)
    Record *getRecord(const QString &recordId);

    // Абсолютный каталог записи (tetradir/base/dir) по id.
    // Поле dir берется из живой таблицы: после конвертера имен
    // и переименований отдает уже новый путь без перезапуска.
    // Пусто если записи нет
    QString recordDirPath(const QString &recordId);

    //! Проверка наличия идентификатора ветки во всем дереве.
    //! O(1) по индексу вместо рекурсии
    bool isItemIdExists(QString findId) const;

    //! Проверка наличия идентификатора записи во всем дереве.
    //! O(1) по индексу вместо рекурсии
    bool isRecordIdExists(QString findId) const;

    //! Получение списка всех идентификаторов записей в ветке и ее подветках
    QSharedPointer< QSet<QString> > getRecordsIdList(TreeItem *item) const;

    //! Получение списка всех идентификаторов записей в базе
    QSharedPointer< QSet<QString> > getAllRecordsIdList() const;

    // Приведение каталогов всех записей к заданному виду имен
    // (системный id или гибридный id_имя). Проход идет только по
    // метаданным и именам каталогов на диске, содержимое записей
    // не читается. XML меняется (поле dir), вызыватель сохраняет
    // дерево сам. Зашифрованные при закрытой базе пропускаются отдельно
    // (имя недоступно без пароля), отсутствующие на диске - отдельно.
    // Целевое имя строится с префиксом id записи, поэтому конфликты
    // исключены; занятая чужим каталогом цель попадает в ошибки.
    // Возвращает число переименованных каталогов
    int convertRecordDirsToMode(int targetMode,
                                int &notFoundCount,
                                int &lockedCount,
                                QStringList &errors);

    //! Плоский снимок всех записей для быстрого фильтра (выбор
    //! заметки,go to). Один проход, без чтения файлов и повторных
    //! поисков по дереву: тормозной вариант "список id + getRecord
    //! + getRecordPath на каждую запись на каждый кейстрок" вешал
    //! приложение на тысячах заметок
    QList<NoteIndexEntry> getNoteIndex(void);

    //! Полный пересчет рекурсивных итогов записей. Только init/reload:
    //! в работе итоги держатся инкрементальными дельтами
    void recountSubtreeTotals(void);

    //! Перечитать отображаемые имена веток (смена настройки
    //! showSubtreeCount). Данные не трогаются, только перерисовка
    void refreshDisplayNames(void);

    void deleteItemsByModelIndexList(QModelIndexList &selectItems);

    //! Выгрузка ветки и всех подветок в директорию в виде отдельной базы MyTetra (экспорт)
    bool exportBranchToDirectory(TreeItem *startItem, QString exportDir);

    //! Загрузка отдельной базы MyTetra в виде подветки (импорт)
    QString importBranchFromDirectory(TreeItem *startItem, QString importDir);

    QDateTime getLastSaveDateTime();
    QDateTime getLastLoadDateTime();

    QString getXmlFileName() const;


signals:

    void doCloseDetachedWindowByIdSet( QSet<QString> ids );

    // Прогресс долгого прохода ensureStats (чтение 100k+ файлов):
    // done записей из total. Без подписчиков сигнал почти бесплатен,
    // поэтому излучается всегда, а диалог показывает TreeScreen
    // только при первичном открытии базы
    void statsProgress(int done, int total);

    // Прогресс построения дерева из XML (setupModelData) и пересчета
    // итогов (recountSubtreeTotals): done веток из total. Излучается
    // всегда, диалог показывает TreeScreen при открытии базы
    void loadProgress(int done, int total);

private:

    QString m_xmlFileName;
    // Предложить восстановление из бэкапа. true если файл подложен
    // и можно пробовать грузить заново
    static bool tryRestoreFromBackup(const QString &xmlFileName);

    // Счетчики прогресса построения дерева (setupModelData):
    // всего веток в DOM и уже разобрано. Пачки по 25 чтобы
    // processEvents в слоте не съедал заметного времени
    int m_loadDone=0;
    int m_loadTotal=0;

    // P3: внедренные индекс и диспетчер (DI вместо синглтонов)
    BacklinkIndex *m_backlinks=nullptr;
    EditorShowTextDispatcher *m_dispatcher=nullptr;

    // ID вырезанной ветки, см. cutBranchId(). Не поле данных, не сохраняется
    QString cutBranchIdValue;

    QDateTime m_lastSaveDateTime;
    QDateTime m_lastLoadDateTime;

    void init(QDomDocument *domModel);

    //! Функция заполнения дерева из DOM-документа
    void setupModelData(QDomDocument *dommodel, TreeItem *parent);

    //! Преобразование DOM в Item модель. Функция рекурсивного обхода элементов DOM-документа
    void parseNodeElement(QDomElement n, TreeItem *parent);

    //! Преобразование Item в DOM модель
    void parseTreeToDom(QDomDocument *doc, QDomElement *xmlData, TreeItem *currItem);
    void parseTreeToStreamWriter( QXmlStreamWriter *xmlWriter, TreeItem *currItem);

    //! Стандартный DOM-документ для сохранения дерева знаний
    QDomDocument createStandartDocument();

    //! Стандартный root-элемент с информацией о версии формата данных
    QDomElement createStandartRootElement(QDomDocument &doc);

    //! Расшифровка зашифрованных атрибутов документа
    //! Возвращают false, если копирование связанных данных не удалось
    bool exportRelatedDataAndDecryptIfNeed(QDomDocument &doc, QString exportDir);
    bool exportRelatedDataAndDecryptIfNeedRecurse(QDomElement &element, QString exportDir);
    
    //! Перемещение ветки вверх или вниз
    QModelIndex moveUpDownBranch(const QModelIndex &index,int direction);

    void getAllRecordCountRecurse(const TreeItem *item, int &count) const;

    int getBranchCountRecurse(const TreeItem *item) const;

    // Кеш статистики: строки по id в порядке дерева, наборы ссылок
    // и меток построчно (для refcount distinct-итогов), сами итоги
    // как счетчики (сколько записей ссылается/метит)
    bool m_statsDirty=true;
    // Чем заполнен кеш, когда он чист. Full включает чтение всех
    // text.html и обход каталогов; Fast только mytetra.xml
    bool m_statsFull=false;
    QMap<QString, BaseStatRow> m_statsRows;
    QStringList m_statsOrder;
    QMap<QString, QSet<QString>> m_statsRowLinks;
    QMap<QString, QSet<QString>> m_statsRowTags;
    QMap<QString, int> m_linkRefs;
    QMap<QString, int> m_tagRefs;

    void ensureStats(StatsLevel level);

    // Ленивый индекс id для O(1)-поисков вместо рекурсии по дереву
    // на каждый запрос (155 мест: избранное, бэклинки, MCP-пачки,
    // импорт, хуки). Один полный обход при первом запросе после
    // правок; дальше хеш. Указателей на записи нет (контейнер
    // таблицы может перевыделить память): только ветки (куча,
    // стабильные адреса) и строки. Сброс в invalidateStats() и
    // в мутаторах модели: висячие указатели недопустимы
    mutable bool m_idIndexDirty=true;
    // Поколение членства таблиц записей на момент перестройки
    // индекса (fix/334): записи создаются в обход модели, dirty
    // там не ставится — сверка поколения ловит такие вставки
    mutable int m_idIndexGeneration=-1;
    mutable QHash<QString, TreeItem *> m_branchItems;
    mutable QHash<QString, QString> m_recordBranch;

    // Поколение дерева, +1 на каждую полную перестройку (см. init).
    // Отложенные singleShot-обработчики отбрасывают по нему протухшие
    // QModelIndex до разыменования internalPointer (fix/623)
    quint64 m_treeGeneration=0;

    void ensureIdIndex(void) const;

    // Посчитать строку одной записи. Ссылки и метки отдаются наружу
    // наборами для refcount, в строку идут только счетчики.
    // full=false: без чтения text.html и обхода каталога картинок
    // (ссылки пустые, картинки нулевые) - все только по mytetra.xml
    BaseStatRow computeStatsRow(Record *record, const QString &branchPath,
                                QSet<QString> &noteLinks, QSet<QString> &noteTags,
                                const QRegularExpression &hrefPattern,
                                bool full);

    void refStatsSets(const QSet<QString> &links, const QSet<QString> &tags);
    void unrefStatsRow(const QString &recordId);

    QString pasteSubbranchRecurse(TreeItem *item,
                                  QString startBranchId,
                                  ClipboardBranch *subbranch);

    bool isContainsCryptBranchesRecurse(TreeItem *item, bool &found);

    bool isContainsBlockRecordsRecurse(TreeItem *item, bool &found);

    //! Добавление подветки из буфера обмена относительно указанного элемента
    QString pasteSubbranch(TreeItem *item, ClipboardBranch *subbranch);

    void getAllRecordsIdListRecurse(TreeItem *item, QSet<QString> *ids) const;

    //! Удаление одной ветки и её подветок
    void deleteOneBranch(QModelIndex index);

    bool isRecordDirExists(QString findDir) const;
    bool isRecordDirExistsRecurse(TreeItem *item, const QString &findDir, bool &found) const;

    bool checkFormat(QDomElement elementFormat);

    // Подверсия загруженной базы (из тега format). Нужна чтобы отличать
    // gee12-базы 1.3 (там порядок избранного в числах favor) от старых:
    // посев сайдкара сканирует дерево только для 1.3, старые базы
    // незачем гонять целиком при каждом старте
    int m_baseSubVersion=0;

    bool updateSubVersionFrom1To2(void);

    // Формат 1.3 (ветка gee12): записи несут числовой атрибут favor -
    // порядковый номер в избранном. Наша каноническая хранилка -
    // сайдкар, mytetra.xml не трогаем: миграция ничего не делает,
    // только разрешает открывать такие базы и доносит favor до сейва
    bool updateSubVersionFrom2To3(void);


    //! Нахождение совпадающих ID в импортируемых данных и в основной базе для веток
    //! Данный метод используется при импорте
    QMap<QString, QString> getAttributeTranslateTable(QDomDocument &doc, QString elementName, QString attributeName);

    //! Копирование директорий импортируемой ветки в основную базу
    //! Данный метод используется при импорте
    bool copyImportRecordDirectories( QDomDocument &doc,
                                      QString importDir,
                                      QMap<QString, QString> idRecordTranslate,
                                      QMap<QString, QString> dirRecordTranslate );

    //! Преобразование DOM-документа согласно таблицам трансляции
    //! Данный метод используется при импорте
    void translateImportDomData(QDomDocument &doc, QString elementName, QString elementAttribute, QMap<QString, QString> translateTable );
};

#endif // TREENODE_H
