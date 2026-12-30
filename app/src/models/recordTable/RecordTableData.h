#ifndef __RECORDTABLEDATA_H__
#define	__RECORDTABLEDATA_H__

#include <QObject>
#include <QMap>
#include <QString>
#include <QByteArray>
#include <QDomElement>

class TreeItem;
class Record;
class QObject;
class QXmlStreamWriter;

class RecordTableData
{

public:
    RecordTableData(void);
    virtual ~RecordTableData();

    // Получение текста указанной записи
    QString getText(int pos) const;

    // Установка текста и картинок указанной записи
    void setTextAndPictures(int pos,
                            const QString &text,
                            const QMap<QString, QByteArray> &picturesFiles=(QMap<QString, QByteArray>()) );
    
    // Получение значения указанного поля для указанного элемента
    QString getField(QString name, int pos) const;

    // Установка значения указанного поля для указанного элемента
    void setField(QString name, QString value, int pos);

    // Получение образа записи
    Record getRecordLite(int pos);
    Record getRecordFat(int pos);


    // Получение указателя на запись по известному номеру записи в таблице
    Record *getRecord(int pos);

    // Получение указателя на запись по известному id записи
    Record *getRecordById(const QString &id);


    // Получение списка идентификаторов всех записей в таблице
    QSet<QString> getRecordsIdList();

    // Поколение членства всех таблиц записей (fix/334): +1 на каждое
    // добавление/изъятие записи в любой таблице (insertNewRecord,
    // appendSyncedRecord, deleteRecord/deleteSyncedRecord,
    // takeRecordForMove, moveRecordTo, empty). KnowTreeModel сверяет
    // его в ensureIdIndex: записи создаются в обход модели (диалог,
    // клиппер, MCP, синк), и без этого кэш id->ветка замирает
    // навсегда после первого запроса — новые записи «не находятся»
    // (семантические хиты молча отбрасывались как протухшие)
    static int membershipGeneration(void);
    static void bumpMembershipGeneration(void);


    // Первичное заполнение таблицы конечных записей
    void init(TreeItem *item, QDomElement domModel);

    // Удаление всех элементов таблицы конечных записей
    void deleteAllRecords(void);
    
    // Количество записей в таблице данных
    unsigned int size(void) const;

    // Функция создания DOM-документа из данных таблицы конечных записей
    QDomElement exportDataToDom(QDomDocument *doc) const;
    void exportDataToStreamWriter(QXmlStreamWriter *xmlWriter) const;

    // Получение ссылки на объект ветки, которой принадлежит таблица
    TreeItem *getItem(void);

    int insertNewRecord(int mode,
                        int pos,
                        Record record);

    void editRecordFields(int pos,
                          QMap<QString, QString> editFields);

    // Переименование каталога записи на диске и в поле dir.
    // Каталог-источник берется из поля dir, цель передается готовой
    // (обычно Record::dirNameForMode). Поле при неудаче не меняется.
    // Возвращает false с текстом ошибки, если каталога нет на диске,
    // цель занята или переименование не удалось
    bool renameRecordDir(int pos,
                         const QString &newDirName,
                         QString &errorText);

    void deleteRecord(int i);
    void deleteRecordById(QString id);

    // --- Wi-Fi sync v2 (порт с develop-v1-sync, feat/614) ---
    // Удаление записи для синка: как deleteRecord, но с результатом
    // и tombstone в сайдкар (нужен мультихабу и опоздавшим)
    bool deleteSyncedRecord(int i);

    // Изъять запись из таблицы без диска/корзины/сайдкара (переезд
    // записи между ветками по синку): запись целиком в out, файлы
    // на диске не трогаются (dir сохраняется). Представление обновляет
    // вызывающий. false — плохой pos
    bool takeRecordForMove(int pos, Record &out);

    // Добавление записи с готовым id (синк): данные уже лежат на диске
    // как надо (включая шифртекст), преобразования не нужны.
    // Возвращает позицию. Представление обновляет вызывающий
    int appendSyncedRecord(const Record &record);

    // Перемещение записи в другую таблицу без трогания файлов:
    // каталог и id сохраняются (внутренние ссылки целы).
    // Возвращает false если записи нет или цель та же/пустая
    bool moveRecordTo(QString id, RecordTableData *target);

    bool isRecordExists(QString id);
    bool isBlockRecordExists();

    int getPosById(QString id);

    void empty(void);

    void moveUp(int pos);
    void moveDn(int pos);

    void switchToEncrypt(void);
    void switchToDecrypt(void);

    static void editorLoadCallback(QObject *editor,
                                     QString &loadText);

    static void editorSaveCallback(QObject *editor,
                                     QString saveText);

    int  getWorkPos(void);
    void setWorkPos(int pos);

    void checkAndCreateTextFile(int pos, QString fullFileName);


private:

    // Функция заполнения таблицы из DOM-документа
    void setupDataFromDom(QDomElement *domModel);

    // Таблица записей (в нормальном виде содержит только "легкие" объекты записей)
    QList< Record > tableData;

    // Ссылка на ветку, которой принадлежит данная таблица
    TreeItem *treeItem;

    // Номер записи, с которой работал пользователь
    int workPos;
};


#endif /* __RECORDTABLEDATA_H__ */
