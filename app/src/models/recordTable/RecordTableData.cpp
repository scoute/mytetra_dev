#include <atomic>

#include <QDomElement>
#include <QObject>
#include <QMap>
#include <QString>
#include <QDir>
#include <QSaveFile>
#include <QMessageBox>
#include <QXmlStreamWriter>

#include "Record.h"
#include "RecordTableData.h"

#include "models/appConfig/AppConfig.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FtsTextIndex.h"
#include "models/tree/TreeItem.h"
#include "libraries/WalkHistory.h"


// Поколение членства таблиц записей (fix/334, см. RecordTableData.h)
static std::atomic<int> s_membershipGeneration{0};

int RecordTableData::membershipGeneration(void)
{
    return s_membershipGeneration.load(std::memory_order_relaxed);
}


void RecordTableData::bumpMembershipGeneration(void)
{
    s_membershipGeneration.fetch_add(1, std::memory_order_relaxed);
}
#include "models/tree/KnowTreeModel.h"
#include "views/tree/KnowTreeView.h"
#include "libraries/crypt/CryptService.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/ActionLogger.h"
#include "libraries/sync/SyncSidecar.h"

#include "libraries/wyedit/Editor.h"
#include "libraries/ChangeHistory.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/helpers/UniqueIdHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigSync.h"
#include "models/appConfig/AppConfigStorage.h"

// Это набор данных конечной таблицы, с которыми удобно работать

// Конструктор
RecordTableData::RecordTableData(void)
{
    treeItem=nullptr;

    workPos=-1;

    return;
}

// Деструктор
RecordTableData::~RecordTableData()
{
    this->empty();
    return;
}

// Получение значения указанного поля для указанного имени поля
// Имя поля - все возможные имена полей, кроме text (такого поля теперь вообще нет, текст запрашивается как отдельное свойство)
QString RecordTableData::getField(QString name, int pos) const
{
    // Если индекс недопустимый
    if(pos<0 || pos>=tableData.size())
    {
        QString i;
        i.setNum(pos);
        criticalError("RecordTableData::getField() : get unavailable record index "+i);
    }

    return tableData.at(pos).getField(name);
}

// Установка значения указанного поля для указанного элемента
void RecordTableData::setField(QString name, QString value, int pos)
{
    // Если индекс недопустимый
    if(pos<0 || pos>=tableData.size())
    {
        QString i;
        i.setNum(pos);
        criticalError("In RecordTableData::setField() unavailable record index "+i+" in table while field "+name+" try set to "+value);
    }

    tableData[pos].setField(name, value);
}

// Получение значения текста указанной записи
// Метод возвращает расшифрованные данные
// Если возникнет проблема, что файла с текстом записи нет, будет создан пустой файл
QString RecordTableData::getText(int pos) const
{
    // Если индекс недопустимый, возвращается пустая строка
    if(pos<0 || pos>=(int)size())
        return QString();

    return tableData[pos].getTextDirect();
}

// Функция, которая заменяет стандартную функцию редактора по считыванию
// редактируемого текста
// Ее вызывает редактор, передавая указатель на себя
// и ссылку на переменную loadText, которую надо заполнить
// Внимание! Метод не содержит работы с данными записи. Подумать, где его разместить
void RecordTableData::editorLoadCallback(QObject *editor,
                                         QString &loadText)
{
    // qDebug() << "RecordTableScreen::editor_load_callback() : Dir" << dir << "File" << file;

    // Ссылка на объект редактора
    Editor *currEditor=qobject_cast<Editor *>(editor);

    // Нужно ли дешифровать данные при чтении
    bool workWithCrypt=false;
    if(currEditor->getMiscField("crypt")=="1")
    {
        // Если не установлено ключа шифрации
        if(AppContext::instance().globalParameters()->getCryptKey().length()==0)
        {
            loadText="";
            return;
        }

        workWithCrypt=true;
    }

    // Файл, с которым работает редактор
    QString fileName=currEditor->getWorkDirectory()+"/"+currEditor->getFileName();

    QFile f(fileName);

    // Если нужный файл не существует
    if(!f.exists())
        criticalError("File "+fileName+" not found");

    // Открывается файл
    if(!f.open(QIODevice::ReadOnly))
        criticalError("File "+fileName+" not readable. Check permission.");

    // Если незашифровано
    if(workWithCrypt==false)
        loadText=QString::fromUtf8( f.readAll() );
    else
    {
        const QByteArray cipherBytes=f.readAll();
        loadText=CryptService::decryptStringFromByteArray(AppContext::instance().globalParameters()->getCryptKey(), cipherBytes);

        // Непустой шифротекст при пустом результате — неверный ключ
        // или порча (fix/404): пустая зашифрованная заметка на диске
        // пуста, поэтому молча открывать такую как пустую нельзя —
        // следующее сохранение унесло бы оригинал в корзину
        if(!cipherBytes.isEmpty() && loadText.isEmpty())
            criticalError("Can not decrypt encrypted note text in "+fileName+". Wrong password or corrupted data.");
    }
}

// Функция, которая заменяет стандартную функцию редактора по записыванию
// редактируемого текста
// Ее вызывает редактор, передавая указатель на себя
// и текст который надо записать в переменной saveText
// Внимание! Метод не содержит работы с данными записи. Подумать, где его разместить
void RecordTableData::editorSaveCallback(QObject *editor,
                                         QString saveText)
{
    // qDebug() << "RecordTableScreen::editor_load_callback() : Dir" << dir << "File" << file;

    // Ссылка на объект редактора
    Editor *currEditor=qobject_cast<Editor *>(editor);

    // Нужно ли шифровать записываемый текст
    bool workWithCrypt=false;
    if(currEditor->getMiscField("crypt")=="1")
    {
        // Если не установлено ключа шифрации
        if(AppContext::instance().globalParameters()->getCryptKey().length()==0)
            return;

        workWithCrypt=true;
    }

    QString fileName=currEditor->getWorkDirectory()+"/"+currEditor->getFileName();

    // К этому моменту Editor::saveTextarea уже унес предыдущий файл
    // в корзину, так что пишется всегда свежий файл с правами по umask.
    // Атомарность здесь: читатели видят либо предыдущий файл в корзине,
    // либо полностью записанный новый, но никогда обрезанный
    if(workWithCrypt==false)
    {
        // Текст сохраняется в файл атомарно: сначала во временный,
        // затем переименование. Обрыв посреди записи оставляет
        // временный мусор вместо обрезанного текста
        QSaveFile wfile(fileName);

        if(!wfile.open(QIODevice::WriteOnly | QIODevice::Text))
            criticalError("RecordTableData::editor_save_callback() : Cant open text file "+fileName+" for write.");

        QTextStream out(&wfile);
        out.setCodec("UTF-8");
        out << saveText;
        out.flush();

        if(!wfile.commit())
            criticalError("RecordTableData::editor_save_callback() : Cant commit text file "+fileName);

        // Синк-сайдкар: mtime, хеш и render-фичи сохраненного
        // (UTF-8 как на диске; feat/619: правки текста детектятся синком)
        SyncSidecar::touchNote(currEditor->getMiscField("id"),
                               saveText.toUtf8());
    }
    else
    {
        // Текст шифруется
        QByteArray encryptData=CryptService::encryptStringToByteArray(AppContext::instance().globalParameters()->getCryptKey(), saveText);

        // В файл сохраняются зашифрованные данные, тоже атомарно
        QSaveFile wfile(fileName);

        if(!wfile.open(QIODevice::WriteOnly))
            criticalError("RecordTableData::editor_save_callback() : Cant open binary file "+fileName+" for write.");

        if(wfile.write(encryptData)!=encryptData.size())
        {
            wfile.cancelWriting();
            criticalError("RecordTableData::editor_save_callback() : Cant write binary file "+fileName);
        }

        if(!wfile.commit())
            criticalError("RecordTableData::editor_save_callback() : Cant commit binary file "+fileName);

        // Синк-сайдкар: хеш шифртекста (внутрь не лезем, пароль не нужен;
        // фичи шифрованного контента неизвестны — честно пусто)
        SyncSidecar::touchNote(currEditor->getMiscField("id"), encryptData);
    }

    // Вызывается сохранение картинок
    // В данной реализации картинки сохраняются незашифрованными
    currEditor->saveTextareaImages(Editor::SAVE_IMAGES_REMOVE_UNUSED);

    // Запись в лог о редактировании текста записи
    QMap<QString, QString> data;
    data["recordId"]=currEditor->getMiscField("id");
    if(workWithCrypt==false)
    {
        data["recordName"]=currEditor->getMiscField("title");
        AppContext::instance().actionLogger()->addAction("editRecordText", data);

        // Ротация по лимиту: раз лимит выставлен, сжатие идет
        // всегда, авто после снапшота.
        // Отдельной галочки нет осознанно
        if(ChangeHistory::snapshot(AppContext::instance().appConfig()->storageSection()->get_tetradir(),
                                   currEditor->getMiscField("id"),
                                   currEditor->getMiscField("title"),
                                   saveText))
        {
            // Авточка по лимиту. Тихая: сохранение обязано
            // проходить при любом исходе
            QString squashError;
            ChangeHistory::squashOldVersions(AppContext::instance().appConfig()->storageSection()->get_tetradir(),
                                             currEditor->getMiscField("id"),
                                             qMax(2, AppContext::instance().appConfig()->syncSection()->get_historySquashKeep()),
                                             qBound(0, AppContext::instance().appConfig()->syncSection()->get_historySquashMode(), 2),
                                             &squashError);

            if(!squashError.isEmpty())
                qDebug() << "ChangeHistory autosquash:" << squashError;
        }
    }
    else
    {
        data["recordName"]=CryptService::encryptString(AppContext::instance().globalParameters()->getCryptKey(), currEditor->getMiscField("title"));
        AppContext::instance().actionLogger()->addAction("editCryptRecordText", data);
    }

    // FTS-индекс текста: шифрованные записи не индексируются никогда,
    // их plaintext не должен лежать рядом с бинарником
    if(workWithCrypt)
        AppContext::instance().ftsTextIndex()->remove(currEditor->getMiscField("id"));
    else
        AppContext::instance().ftsTextIndex()->upsert(currEditor->getMiscField("id"), saveText);

}

// Получение копии легкого образа записи
// Эти образы используются для хранения в дереве знаний
Record RecordTableData::getRecordLite(int pos)
{
    // Если индекс недопустимый, возвращается пустая запись
    if(pos<0 || pos>=(int)size())
        return Record();

    // Хранимая в дереве запись не может быть "тяжелой"
    if(!tableData.at(pos).isLite())
        criticalError("In RecordTableData::getRecordLite() try get fat record");

    return tableData.at(pos);
}

// Получение копии полного образа записи
// Возвращается запись с "сырыми" данными. Если запись была зашифрована, метод вернет зашифрованные данные
Record RecordTableData::getRecordFat(int pos)
{
    // Копия записи из дерева
    Record resultRecord=getRecordLite(pos);

    // Переключение копии записи на режим с хранением полного содержимого
    resultRecord.switchToFat();

    // Добавление текста записи
    resultRecord.setText( getText(pos) );

    // Добавление бинарных образов файлов картинок
    QString directory=AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base/"+resultRecord.getField("dir");
    resultRecord.setPictureFiles( DiskHelper::getFilesFromDirectory(directory, QStringList() << QStringLiteral("*.png") << QStringLiteral("*.jpg")) );

    return resultRecord;
}

Record *RecordTableData::getRecord(int pos)
{
    // Если индекс недопустимый, возвращается пустая запись
    if(pos<0 || pos>=(int)size())
        return nullptr;

    return &(tableData[pos]);
}

Record *RecordTableData::getRecordById(const QString &id)
{
    int pos=this->getPosById(id);

    if(pos==-1)
    {
        return nullptr;
    }
    else
    {
        return this->getRecord(pos);
    }
}

QSet<QString> RecordTableData::getRecordsIdList()
{
    QSet<QString> ids;

    for( auto record : tableData)
    {
        ids << record.getField("id");
    }

    return ids;
}

// Инициализация таблицы данных на основе переданного DOM-элемента
void RecordTableData::init(TreeItem *item, QDomElement iDomElement)
{
    // Создание таблицы
    if(!iDomElement.isNull())
    {
        QDomElement *domElement=&iDomElement;
        setupDataFromDom(domElement);
    }

    // Запоминается ссылка на ветку, которой принадлежит данная таблица
    treeItem=item;
}

// Разбор DOM модели и преобразование ее в таблицу
void RecordTableData::setupDataFromDom(QDomElement *domModel)
{
    // QDomElement n = dommodel.documentElement();
    // QDomElement n = dommodel;

    // qDebug() << "In recordtabledata setup_data_from_dom() start";

    // Если принятый элемент не является таблицей
    if(domModel->tagName()!="recordtable")
        return;

    // Определяется указатель на первый элемент с записью
    QDomElement currentRecordDom=domModel->firstChildElement("record");

    while(!currentRecordDom.isNull())
    {
        // Структура, куда будет помещена текущая запись
        Record currentRecord;

        // Текущая запись добавляется в таблицу конечных записей (и располагается по определенному адресу в памяти)
        tableData << currentRecord;

        // Запись инициализируется данными. Она должна инициализироватся после размещения в списке tableData,
        // чтобы в подчиненных объектах прописались правильные указатели на данную запись
        (tableData.last()).setupDataFromDom(currentRecordDom);

        currentRecordDom=currentRecordDom.nextSiblingElement("record");
    } // Закрылся цикл перебора тегов <record ...>

    return;
}

// Преобразование таблицы конечных записей в Dom документ
QDomElement RecordTableData::exportDataToDom(QDomDocument *doc) const
{
    // Если у ветки нет таблицы конечных записей, возвращается пустой документ
    if(tableData.size()==0)
        return QDomElement();

    QDomElement recordTableDomData=doc->createElement("recordtable");

    // Пробегаются все записи в таблице
    for(int i=0; i<tableData.size(); i++)
        recordTableDomData.appendChild( tableData.at(i).exportDataToDom( doc ) ); // К элементу recordtabledata прикрепляются конечные записи

    // qDebug() << "In export_modeldata_to_dom() recordtabledata " << doc.toString();

    return recordTableDomData;
}

void RecordTableData::exportDataToStreamWriter(QXmlStreamWriter *xmlWriter) const
{
    // Если у ветки нет таблицы конечных записей
    if(tableData.size()==0)
        return;

    xmlWriter->writeStartElement("recordtable");

    // Пробегаются все записи в таблице
    for(int i=0; i<tableData.size(); i++)
        tableData.at(i).exportDataToStreamWriter( xmlWriter );

    xmlWriter->writeEndElement(); // Закрылся recordtable
}

// Добавление новой записи
// Метод только добавляет во внутреннее представление новые данные,
// сохраняет текст файла и обновляет данные на экране.
// Сохранения дерева XML-данных на диск в этом методе нет.
// Допустимые режимы:
// ADD_TO_END - в конец списка, pos игнорируется
// ADD_BEFORE - перед указанной позицией, pos - номер позиции
// ADD_AFTER - после указанной позиции, pos - номер позиции
// Метод принимает "тяжелый" объект записи
// Объект для вставки приходит как незашифрованным, так и зашифрованным
int RecordTableData::insertNewRecord(int mode,
                                     int pos,
                                     Record record)
{
    // Дерево, к которому относится таблица, может быть не установлено, поэтому
    // обращение к нему идет только после проверки на пустую ссылку
    if(treeItem!=nullptr)
        qDebug() << "RecordTableData::insert_new_record() : Insert new record to tree item " << treeItem->getAllFields();
    else
        qDebug() << "RecordTableData::insert_new_record() : Insert new record to tree item without tree item";

    // Мотод должен принять полновесный объект записи
    if(record.isLite()==true)
        criticalError("RecordTableData::insertNewRecord() can't insert lite record");

    // Выясняется, есть ли в дереве запись с указанным ID
    // Если есть, то генерируются новые ID для записи и новая директория хранения
    // Если нет, то это значит что запись была вырезана, но хранится в буфере,
    // и ее желательно вставить с прежним ID и прежним именем директории
    // В headless-режиме (MCP-сервер) вида дерева нет и find_object
    // вернет null: модель неизвестна, поэтому всегда генерируются
    // свежие id и каталог, существующее не затирается. В GUI
    // поведение прежнее
    KnowTreeView *treeView=find_object<KnowTreeView>("knowTreeView");
    KnowTreeModel *dataModel=(treeView!=nullptr) ? static_cast<KnowTreeModel*>(treeView->model()) : nullptr;
    if(record.getField("id").length()==0 ||
            dataModel==nullptr ||
            dataModel->isRecordIdExists( record.getField("id") ) )
    {
        // Создается новая запись (ID был пустой) или
        // Запись с таким ID в дереве есть, поэтому выделяются новый ID и новая директория хранения (чтобы не затереть существующие)

        // Директория хранения записи и файл. Имя каталога - по режиму:
        // системное (id, как в обычной MyTetra) или гибридное (id_имя).
        // Режим читается здесь, а не у вызывателя, чтобы все пути
        // создания (диалог, вставка, клиппер) именовали одинаково
        record.setField("file", "text.html");

        // Уникальный идентификатор XML записи
        QString id=getUniqueId();
        record.setField("id", id);

        // Каталог - по режиму имен на id записи (единый префикс для
        // создания и конвертера). Пустое имя дает системный вид
        QString dirName=Record::dirNameForMode(
            AppContext::instance().appConfig()->storageSection()->get_recordDirNameMode(),
            id,
            record.getField("name"));
        record.setField("dir", dirName);

        // Копия чужой записи избранной не становится: иначе дубль
        // унаследовал бы чужой порядковый номер favor (gee12) и в
        // избранном оказалось бы сразу две записи на одном месте.
        // Перемещение (id сохранен) номер не теряет: ветка выше не заходит
        record.setField("favor", QString());
    }

    // В список переданных полей добавляются вычислимые в данном месте поля

    // Время создания данной записи создается, если в принятом слепке записи нет
    // указанного поля (запись совершенно новая).
    // Если же в слепке время есть, оно сохраняется тем, которым было
    if( record.getField("ctime").isEmpty() )
    {
        QDateTime ctime_dt=QDateTime::currentDateTime();
        QString ctime=ctime_dt.toString("yyyyMMddhhmmss");
        record.setField("ctime", ctime);
    }

    // Выясняется в какой ветке вставляется запись - в зашифрованной или нет
    bool isCrypt=false;
    if(treeItem!=nullptr)
        if(treeItem->getField("crypt")=="1")
        {
            if(AppContext::instance().globalParameters()->getCryptKey().length()>0)
                isCrypt=true;
            else
                criticalError("RecordTableData::insertNewRecord() : Can not insert data to crypt tree item. Password not setted.");
        }

    // Запись полновесных данных с учетом шифрации
    if(isCrypt && record.getField("crypt")!="1") // В зашифрованную ветку незашифрованную запись
        record.switchToEncryptAndSaveFat();
    else if (!isCrypt && record.getField("crypt")=="1") // В незашифрованную ветку зашифрованную запись
        record.switchToDecryptAndSaveFat();
    else
        record.pushFatAttributes();

    // Запись переключается в легкий режим чтобы быть добавленной в таблицу конечных записей
    record.switchToLite();

    // Запись добавляется в таблицу конечных записей
    int insertPos=-1;
    if(mode==GlobalParameters::AddNewRecordBehavior::ADD_TO_END) // В конец списка
    {
        tableData << record;
        insertPos=tableData.size()-1;
    }
    // Позиция вставки проверяется на корректность, так как она может оказаться
    // равной -1, если в таблице записей ничего не выделено.
    // В таком случае, а также если запись по указанной позиции не существует,
    // новая запись добавляется в конец списка
    else if(mode==GlobalParameters::AddNewRecordBehavior::ADD_BEFORE && pos>=0 && pos<tableData.count()) // Перед указанной позицией
    {
        tableData.insert(pos, record);
        insertPos=pos;
    }
    else if(mode==GlobalParameters::AddNewRecordBehavior::ADD_AFTER && pos>=0 && pos<tableData.count()) // После указанной позиции
    {
        tableData.insert(pos+1, record);
        insertPos=pos+1;
    }
    else
    {
        tableData << record;
        insertPos=tableData.size()-1;
    }

    if(insertPos>=0)
        bumpMembershipGeneration();

    qDebug() << "RecordTableData::insert_new_record() : New record pos" << QString::number(insertPos);

    // Запись в лог о добавлении записи
    QMap<QString, QString> data;
    data["recordId"]=record.getNaturalFieldSource("id");
    data["recordName"]=record.getNaturalFieldSource("name");
    if(treeItem!=nullptr)
    {
        data["branchId"]=treeItem->getAllFieldsDirect()["id"];
        data["branchName"]=treeItem->getAllFieldsDirect()["name"];
    }
    if(!isCrypt)
        AppContext::instance().actionLogger()->addAction("createRecord", data);
    else
        AppContext::instance().actionLogger()->addAction("createCryptRecord", data);

    // В историю перемещений по записям добавляется только что созданная запись
    AppContext::instance().walkHistory()->add(record.getNaturalFieldSource("id"), 0, 0);

    // Рекурсивный итог ветки: +1 себе и всем родителям.
    // Единственная точка прихода записей (клиппер, MCP, вставка,
    // дроп, импорт веток), insertPos<0 значит отказа
    if(insertPos>=0 && treeItem!=nullptr)
        treeItem->addSubtreeDelta(1);

    // FTS-индекс: новая запись сразу searchable.
    // Шифрованные не индексируются никогда
    if(insertPos>=0)
    {
        QString newId=getField("id", insertPos);

        if(getField("crypt", insertPos)==QStringLiteral("1"))
            AppContext::instance().ftsTextIndex()->remove(newId);
        else
            AppContext::instance().ftsTextIndex()->upsert(newId, getText(insertPos));

        // Синк-сайдкар: новая запись, контента на диске может еще не быть
        SyncSidecar::touchFields(newId);
    }

    // Возвращается номера строки, на которую должна быть установлена засветка после выхода из данного метода
    return insertPos;
}

// Замена в указанной записи переданных полей на новые значения
void RecordTableData::editRecordFields(int pos,
                                       QMap<QString, QString> editFields)
{
    qDebug() << "In recordtabledata method edit_record()";

    QMapIterator<QString, QString> i(editFields);
    while(i.hasNext())
    {
        i.next();
        setField(i.key(), i.value(), pos);
    }

    // Запись в лог о редактировании полей записи
    QMap<QString, QString> data;
    data["recordId"]=getField("id", pos);
    if(getField("crypt", pos)!="1")
    {
        data["recordName"]=getField("name", pos);
        AppContext::instance().actionLogger()->addAction("editRecord", data);
    }
    else
    {
        data["recordName"]=CryptService::encryptString(AppContext::instance().globalParameters()->getCryptKey(), getField("name", pos));
        AppContext::instance().actionLogger()->addAction("editCryptRecord", data);
    }

    // Синк-сайдкар: поля поменялись, текст тот же
    SyncSidecar::touchFields(getField("id", pos));

    // changePersistentIndex(QModelIndex(), QModelIndex());
}


// Переименование каталога записи на диске и в поле dir.
// Поле при неудаче не меняется
bool RecordTableData::renameRecordDir(int pos,
                                      const QString &newDirName,
                                      QString &errorText)
{
    errorText.clear();

    if(pos<0 || pos>=static_cast<int>(tableData.size()))
    {
        errorText=QStringLiteral("Bad record position");
        return false;
    }

    const QString currentDir=getField("dir", pos);

    if(currentDir.isEmpty())
    {
        errorText=QStringLiteral("Record directory field is empty");
        return false;
    }

    if(newDirName.isEmpty() || newDirName==currentDir)
        return true; // Переименовывать нечего: уже целевой вид

    const QString baseDir=AppContext::instance().appConfig()->storageSection()->get_tetradir()+QStringLiteral("/base");
    const QString oldFullName=baseDir+QStringLiteral("/")+currentDir;
    const QString newFullName=baseDir+QStringLiteral("/")+newDirName;

    // Каталога нет на диске (удален снаружи, база несогласована):
    // правится только поле, сам каталог создастся штатным путем
    if(!QDir(oldFullName).exists())
    {
        setField("dir", newDirName, pos);
        SyncSidecar::touchFields(getField("id", pos));
        return true;
    }

    // Цель занята чужим каталогом: не затирается
    if(QFile::exists(newFullName))
    {
        errorText=QStringLiteral("Target directory already exists: ")+newDirName;
        return false;
    }

    if(!QDir().rename(oldFullName, newFullName))
    {
        errorText=QStringLiteral("Unable to rename directory ")+currentDir+
                  QStringLiteral(" to ")+newDirName;
        return false;
    }

    setField("dir", newDirName, pos);
    SyncSidecar::touchFields(getField("id", pos));

    return true;
}

// Удаление записи с указанным индексом
// todo: добавить удаление приаттаченных файлов и очистку таблицы приаттаченных файлов
void RecordTableData::deleteRecord(int i)
{
    qDebug() << "Try delete record num " << i << " table count " << tableData.size();

    // Нельзя удалять с недопустимым индексом
    if(i<0 || i>=tableData.size())
        return;

    // Id запоминается до удаления: FTS-индекс чистится в конце
    const QString removedId=getField("id", i);

    // Имя директории хранения записи проверяется на пустоту.
    // Пустое имя приведет к тому, что под удаление попадет сама директория base
    // со всем содержимым базы знаний, так как будет удаляться по пути "base/"
    QString recordDirName=getField("dir",i);

    if(recordDirName.isEmpty())
    {
        qWarning() << "RecordTableData::deleteRecord() : the record has no dir field, there is nothing to remove";
    }
    else
    {
        // Путь к директории записи должен оставаться внутри директории base,
        // иначе значение поля dir вида ".." уведет удаление за пределы базы
        QString baseDirName=QDir::cleanPath( AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base" );
        QString dirForDelete=QDir::cleanPath( baseDirName+"/"+recordDirName );

        if(dirForDelete==baseDirName || !dirForDelete.startsWith(baseDirName+"/"))
        {
            qWarning() << "RecordTableData::deleteRecord() : the dir field points outside the base directory:" << recordDirName;
        }
        else
        {
            // Удаление директории и файлов внутри, с сохранением в резервной директории
            qDebug() << "Remove dir " << dirForDelete;
            DiskHelper::removeDirectoryToTrash( dirForDelete );
        }
    }

    // Удаление позиции курсора из истории
    QString id=getField("id", i);
    if(id.length()>0)
        AppContext::instance().walkHistory()->removeHistoryData(id);

    bumpMembershipGeneration();

    // Начинается удаление записи
    // beginRemoveRows(QModelIndex(),i,i);

    // Удаляется элемент
    tableData.removeAt(i); // Было takeAt

    // Рекурсивный итог ветки: -1 себе и всем родителям
    if(treeItem!=nullptr)
        treeItem->addSubtreeDelta(-1);

    qDebug() << "Delete record succesfull";

    // FTS-индекс чистится от удаленной записи
    if(!removedId.isEmpty())
    {
        AppContext::instance().ftsTextIndex()->remove(removedId);

        // Синк-сайдкар: tombstone вместо записи
        SyncSidecar::forgetNote(removedId);
    }

    // Удаление записи закончено
    // endRemoveRows();
}

void RecordTableData::deleteRecordById(QString id)
{
    for(unsigned int i=0; i<size(); i++)
        if(getField("id", i)==id)
            deleteRecord(i); // Так как id уникальный, удаляться будет только одна запись
}

bool RecordTableData::moveRecordTo(QString id, RecordTableData *target)
{
    if(target==nullptr || target==this)
        return false;

    int pos=getPosById(id);

    if(pos<0 || pos>=static_cast<int>(tableData.size()))
        return false;

    // Копия переносится как есть (обычно легкая): файлы на диске
    // не трогаются, каталог и id сохраняются. Корзина не используется
    Record moving=tableData.at(pos);
    tableData.removeAt(pos);
    target->tableData.append(moving);
    bumpMembershipGeneration();

    // Рекурсивные итоги обеих веток. Внутри одной таблицы метод
    // не вызывается (guard выше), так что двойного счета нет
    if(treeItem!=nullptr)
        treeItem->addSubtreeDelta(-1);

    if(target->treeItem!=nullptr)
        target->treeItem->addSubtreeDelta(1);

    // Синк-сайдкар: запись переехала в другую ветку (fhash изменился)
    SyncSidecar::touchFields(id);

    return true;
}

// Удаление всех элементов таблицы конечных записей
void RecordTableData::deleteAllRecords(void)
{
    int tableSize=size(); // Запоминается размер таблицы, так как он при удалении меняется

    for(int i=0; i<tableSize; ++i)
        deleteRecord(0); // Удаляется самая первая запись много раз
}

// Метод мягкого удаления данных
// Данные очищаются только у объекта
// а физически данные на диске не затрагиваются
void RecordTableData::empty(void)
{
    tableData.clear();
    treeItem=nullptr;
    bumpMembershipGeneration();
}

bool RecordTableData::isRecordExists(QString id)
{
    for(unsigned int i=0; i<size(); i++)
        if(getField("id", i)==id)
            return true;

    return false;
}

bool RecordTableData::isBlockRecordExists()
{
    for(unsigned int i=0; i<size(); i++)
        if(getField("block", i)=="1")
            return true;

    return false;
}

int RecordTableData::getPosById(QString id)
{
    for(unsigned int i=0; i<size(); i++)
        if(getField("id", i)==id)
            return i;

    return -1;
}

// Количество записей в таблице данных
unsigned int RecordTableData::size(void) const
{
    return tableData.size();
}

// Перемещение записи вверх на одну строку
void RecordTableData::moveUp(int pos)
{
    // Запись должна существовать и это не должна быть самая первая запись,
    // так как перемещать выше первой записи некуда.
    // Значение -1 приходит, когда в таблице ничего не выделено
    if(pos<1 || pos>=tableData.count())
        return;

    // Данные перемещаются
    tableData.move(pos,pos-1);

    // Обновляется экран
    // QModelIndex from=index(pos-1);
    // QModelIndex to=index(pos);
    // emit dataChanged(from,to); // Посылается сигнал что данные были изменены
}

// Перемещение записи вниз на одну строку
void RecordTableData::moveDn(int pos)
{
    // Запись должна существовать и это не должна быть самая последняя запись,
    // так как перемещать ниже последней записи некуда.
    // Значение -1 приходит, когда в таблице ничего не выделено
    if(pos<0 || pos+1>=tableData.count())
        return;

    // Данные перемещаются
    tableData.move(pos,pos+1);

    // Обновляется экран
    // QModelIndex from=index(pos);
    // QModelIndex to=index(pos+1);
    // emit dataChanged(from,to); // Посылается сигнал что данные были изменены
}

// Переключение таблицы в зашифрованное состояние
// todo: Добавить шифрацию имени приаттаченных файлов и содержимого файлов
void RecordTableData::switchToEncrypt(void)
{
    // Перебор записей
    for(unsigned int i=0; i<size(); i++)
    {
        // Если запись уже зашифрована, ее шифровать не нужно
        if(getField("crypt", i)=="1")
            continue;

        // Шифрация записи
        tableData[i].switchToEncryptAndSaveLite(); // В таблице конечных записей хранятся легкие записи
    }
}

// Переключение таблицы в расшифрованное состояние
// todo: добавить расшифрацию имени приаттаченных файлов и содержимого файлов
void RecordTableData::switchToDecrypt(void)
{
    // Перебор записей
    for(unsigned int i=0; i<size(); i++)
    {
        // Если запись не зашифрована, ее не нужно расшифровывать
        if(getField("crypt", i)=="" || getField("crypt", i)=="0")
            continue;

        // Расшифровка записи
        tableData[i].switchToDecryptAndSaveLite(); // В таблице конечных записей хранятся легкие записи
    }
}

// Получение ссылки на объект ветки, которой принадлежит таблица
TreeItem *RecordTableData::getItem(void)
{
    return treeItem;
}

int RecordTableData::getWorkPos(void)
{
    return workPos;
}

void RecordTableData::setWorkPos(int pos)
{
    qDebug() << "RecordTableData save work cursor position as " << pos;
    workPos=pos;
}
