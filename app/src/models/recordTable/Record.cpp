#include <QObject>
#include <QMessageBox>
#include <QSet>
#include <QSaveFile>
#include <QFileInfo>
#include <QXmlStreamWriter>
#include <QRegularExpression>

#include "Record.h"

#include "models/appConfig/AppConfig.h"
#include "libraries/FixedParameters.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FtsTextIndex.h"
#include "models/attachTable/AttachTableData.h"
#include "models/attachTable/Attach.h"
#include "libraries/crypt/CryptService.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigStorage.h"
#include "libraries/sync/SyncValidation.h"

// Атомарная запись файла с текстом записи: данные пишутся во временный
// файл в том же каталоге, затем temp атомарно переименовывается поверх
// цели (QSaveFile). Параллельный читатель (второй процесс, MCP-сервер)
// видит либо старый, либо новый файл целиком, рваного состояния между
// truncate и записью не бывает. Права существующего файла сохраняются
// (temp создается с ограниченными), новый файл получает 0644 как раньше
// через QFile. Байтовое поведение прежнее: текстовый режим с UTF-8
// (на Windows сохраняется трансляция \n), бинарный - как есть.
// При любой ошибке вызывается criticalError (завершает процесс),
// недописанный temp отменяется деструктором QSaveFile, цель не тронута
static void atomicWriteRecordFile(const QString &fileName, const QByteArray &data, bool textMode)
{
  // Новый файл заметки — только владелец (fix/406): текст базы
  // не должен читаться другими пользователями системы, как уже
  // сделано для conf.ini/mytetra.xml. Существующим файлам права
  // сохраняются ниже его собственными
  QFile::Permissions permissions=QFile::ReadOwner | QFile::WriteOwner;

  QFileInfo fileInfo(fileName);

  if(fileInfo.exists())
    permissions=fileInfo.permissions();

  QSaveFile writeFile(fileName);

  QIODevice::OpenMode openMode=QIODevice::WriteOnly;

  if(textMode)
    openMode|=QIODevice::Text;

  if(!writeFile.open(openMode))
    criticalError("Cant open text file "+fileName+" for atomic write.");

  if(writeFile.write(data)!=data.size())
    criticalError("Cant write text file "+fileName+".");

  if(!writeFile.commit())
    criticalError("Cant commit text file "+fileName+".");

  QFile::setPermissions(fileName, permissions);
}

Record::Record() : attachTableData(this)
{
  liteFlag=true; // По-умолчанию объект легкий
}

// Конструктор копирования
Record::Record(const Record &obj)
{
  // Скопировать нужно каждый кусочек класса, сами они не копируются
  liteFlag=obj.liteFlag;
  fieldList=obj.fieldList;
  text=obj.text;
  pictureFiles=obj.pictureFiles;
  attachTableData=obj.attachTableData;

  // Обратный указатель во включенном объекте должен указывать на новый экземпляр
  attachTableData.setRecord(this);
  attachTableData.updateAttachTableBackLink();
}

// Оператор присваивания повторяет конструктор копирования:
// копируется каждый кусочек класса, обратный указатель таблицы
// аттачей переводится на новый экземпляр
Record &Record::operator=(const Record &obj)
{
  if(this==&obj)
    return *this;

  liteFlag=obj.liteFlag;
  fieldList=obj.fieldList;
  text=obj.text;
  pictureFiles=obj.pictureFiles;
  attachTableData=obj.attachTableData;

  attachTableData.setRecord(this);
  attachTableData.updateAttachTableBackLink();

  return *this;
}

Record::~Record()
{

}

// На вход этой функции подается элемент <record>
void Record::setupDataFromDom(QDomElement iDomElement)
{
  // Получение списка всех атрибутов текущего элемента
  QDomNamedNodeMap attList;
  attList=iDomElement.attributes();

  // Перебор атрибутов в списке и добавление их в запись
  int i;
  for(i=0; i<attList.count(); i++)
  {
    QDomAttr attcurr=attList.item(i).toAttr();

    QString name=attcurr.name();
    QString value=attcurr.value();

    this->setNaturalFieldSource(name, value);

    // Распечатка считанных данных в консоль
    // qDebug() << "Read record attr " << name << value;
  }

  // dir/file из mytetra.xml — недоверенные данные (базы обмениваются
  // файлами): выход за base/ через ".." или абсолютный путь означал бы
  // чтение/запись произвольных файлов при обычном открытии записи.
  // Небезопасные значения тихо заменяются на штатные по id записи
  const QString recordId=fieldList.value(QStringLiteral("id"));

  if(fieldList.contains(QStringLiteral("dir"))
     && !SyncValidation::isSafeRecordDir(fieldList.value(QStringLiteral("dir"))))
  {
    qWarning() << "Record: unsafe dir in mytetra.xml sanitized for record" << recordId;
    setNaturalFieldSource(QStringLiteral("dir"),
                          recordId.isEmpty() ? QStringLiteral("records")
                                             : constructLegacyDirName(recordId));
  }

  if(fieldList.contains(QStringLiteral("file"))
     && !SyncValidation::isSafeFileName(fieldList.value(QStringLiteral("file"))))
  {
    qWarning() << "Record: unsafe file in mytetra.xml sanitized for record" << recordId;
    setNaturalFieldSource(QStringLiteral("file"), QStringLiteral("text.html"));
  }

  // Инициализируется таблица прикрепляемых файлов
  attachTableData.clear(); // Подумать, возможно эта команда не нужна
  attachTableData.setRecord(this);

  // Проверка, есть ли у переданного DOM-элемента таблица файлов для заполнения
  if(!iDomElement.firstChildElement("files").isNull())
    attachTableData.setupDataFromDom( iDomElement.firstChildElement("files") ); // Заполнение таблицы приаттаченных файлов
}

QDomElement Record::exportDataToDom(QDomDocument *doc) const
{
  QDomElement elem=doc->createElement("record");

  // Перебираются допустимые имена полей, доступных для сохранения
  QStringList availableFieldList=FixedParameters::recordNaturalFieldAvailableList;
  int availableFieldListSize=availableFieldList.size();
  for(int j=0; j<availableFieldListSize; ++j)
  {
    QString currentFieldName=availableFieldList.at(j);

    // Устанавливается значение поля как атрибут DOM-узла
    if(isNaturalFieldExists(currentFieldName))
      elem.setAttribute(currentFieldName, getNaturalFieldSource(currentFieldName));
  }

  // Неизвестные поля новых версий возвращаются как были:
  // иначе первый сейв молча срезал бы чужие данные
  for(auto it=fieldList.constBegin(); it!=fieldList.constEnd(); ++it)
    if(!availableFieldList.contains(it.key()))
      elem.setAttribute(it.key(), it.value());

  // К элементу записи прикрепляется элемент таблицы приаттаченных файлов, если таковые есть
  if(attachTableData.size()>0)
    elem.appendChild( attachTableData.exportDataToDom(doc) );

  return elem;
}

void Record::exportDataToStreamWriter(QXmlStreamWriter *xmlWriter) const
{
  xmlWriter->writeStartElement("record");

  // Перебираются допустимые имена полей, доступных для сохранения
  QStringList availableFieldList=FixedParameters::recordNaturalFieldAvailableList;
  int availableFieldListSize=availableFieldList.size();
  for(int j=0; j<availableFieldListSize; ++j)
  {
    QString currentFieldName=availableFieldList.at(j);

    // Устанавливается значение поля как атрибут записи
    if(isNaturalFieldExists(currentFieldName))
      xmlWriter->writeAttribute(currentFieldName, getNaturalFieldSource(currentFieldName));
  }

  // Неизвестные поля новых версий возвращаются как были (см. exportDataToDom)
  for(auto it=fieldList.constBegin(); it!=fieldList.constEnd(); ++it)
    if(!availableFieldList.contains(it.key()))
      xmlWriter->writeAttribute(it.key(), it.value());

  // К элементу записи прикрепляется элемент таблицы приаттаченных файлов, если таковые есть
  if(attachTableData.size()>0)
    attachTableData.exportDataToStreamWriter( xmlWriter );

  xmlWriter->writeEndElement(); // Закрылся record
}

bool Record::isEmpty() const
{
  // Заполненная запись не может содержать пустые свойства
  if(fieldList.count()==0)
    return true;
  else
    return false;
}

bool Record::isLite() const
{
  return liteFlag;
}

void Record::switchToLite()
{
  // Переключение возможно только из полновесного состояния
  if(liteFlag==true)
    criticalError("Record::switchToLite() : Record "+getIdAndNameAsString()+" already lite");

  text.clear();
  pictureFiles.clear();

  attachTableData.switchToLite();

  liteFlag=true;
}

// Метод используется только при следующих действиях:
// - добавление новой записи
// - помещение записи в буфер обмена
void Record::switchToFat()
{
  // Переключение возможно только из легкого состояния
  if(liteFlag!=true || text.length()>0 || pictureFiles.count()>0)
    criticalError("Unavailable switching record object to fat state. "+getIdAndNameAsString());

  attachTableData.switchToFat();

  liteFlag=false;
}

// Метод используется только при выводе сообщений об ошибке
QString Record::getIdAndNameAsString() const
{
  QString id, name;

  if(fieldList.contains("id"))
    id=fieldList["id"];

  if(fieldList.contains("name"))
    name=fieldList["name"];

  return "Record ID: "+id+" Name: "+name;
}

// Получение значения поля
// Метод возвращает расшифрованные данные, если запись была зашифрована
QString Record::getField(const QString &name) const
{
  // Если имя поля недопустимо
  if(FixedParameters::isRecordFieldAvailable(name)==false)
    criticalError("RecordTableData::getField() : get unavailable field "+name);

  // Для настоящего поля
  if(FixedParameters::isRecordFieldNatural(name))
    return getNaturalField(name);

  // Для вычислимого поля
  if(FixedParameters::isRecordFieldCalculable(name))
    return getCalculableField(name);

  return "";
}

// Защищенная функция
// Проверка допустимости имени происходит в вызывающем коде
QString Record::getNaturalField(QString name) const
{
  QString result="";

  // Если запись зашифрована, но ключ не установлен (т.е. человек не вводил пароль)
  // то расшифровка невозможна
  if(FixedParameters::recordFieldCryptedList.contains(name))
    if(fieldList.contains("crypt"))
      if(fieldList["crypt"]=="1")
        if(AppContext::instance().globalParameters()->getCryptKey().length()==0)
          return QString();

  // Если поле с таким названием есть
  if(fieldList.contains(name))
  {
    // Нужно определить, зашифровано поле или нет

    bool isCrypt=false;

    // Если имя поля принадлежит списку полей, которые могут шифроваться
    // и в наборе полей есть поле crypt
    // и поле crypt установлено в 1
    // и запрашиваемое поле не пустое (пустые данные невозможно расшифровать)
    if(FixedParameters::recordFieldCryptedList.contains(name))
      if(fieldList.contains("crypt"))
        if(fieldList["crypt"]=="1")
          if(fieldList[name].length()>0)
            isCrypt=true;

    // Если поле не подлежит шифрованию
    if(isCrypt==false)
      result=fieldList[name]; // Возвращается значение поля
    else
    {
      // Поле расшифровывается
      result=CryptService::decryptString(AppContext::instance().globalParameters()->getCryptKey(), fieldList[name]);
    }
  }

  // qDebug() << "RecordTableData::get_field : pos" << pos <<"name"<<name<<"value"<<result;

  return result;
}

// Защищенная функция
// Проверка допустимости имени происходит в вызывающем коде (необходимо для оптимизации)
QString Record::getCalculableField(QString name) const
{
  // Наличие аттачей
  if(name=="hasAttach")
  {
    if(this->attachTableData.size()>0)
      return "1";
    else
      return "0";
  }

  // Количество аттачей
  if(name=="attachCount")
    return QString::number( this->attachTableData.size() );

  return "";
}

void Record::setField(const QString &name, const QString &value)
{
  // Если имя поля недопустимо (установить значение можно только для натурального поля)
  if(FixedParameters::isRecordFieldNatural(name)==false)
    criticalError("In RecordTableData::setField() unavailable field name "+name+" try set to "+value);

  // Нулевые байты вычищаются: QString::fromUtf8() при чтении останавливается
  // на первом 0x00, а QXmlStreamWriter молча режет хвост (баг #134: такой байт
  // попадает из буфера обмена браузера, в т.ч. в поле Url)
  QString cleanValue=value;
  cleanValue.remove(QChar('\0'));

  bool isCrypt=false;

  // Если имя поля принадлежит списку полей, которые могут шифроваться
  // и в наборе полей есть поле crypt
  // и поле crypt установлено в 1
  // и поле не пустое (пустые данные не нужно шифровать)
  if(FixedParameters::recordFieldCryptedList.contains(name))
    if(fieldList.contains("crypt"))
      if(fieldList["crypt"]=="1")
        if(cleanValue.length()>0)
        {
          if(AppContext::instance().globalParameters()->getCryptKey().length()>0)
            isCrypt=true;
          else
            criticalError("In RecordTableData::setField() can not set data to crypt field "+name+". Password not setted");
        }

  // Устанавливается значение поля
  if(!isCrypt)
  {
      fieldList.insert(name, cleanValue);
  }
  else
  {
      // Если нужно шифровать, поле шифруется
      fieldList.insert(name, CryptService::encryptString(AppContext::instance().globalParameters()->getCryptKey(), cleanValue) );
  }
}

bool Record::isNaturalFieldExists(const QString &name) const
{
  return fieldList.contains(name);
}

QString Record::getNaturalFieldSource(QString name) const
{
  // Если имя поля недопустимо
  if(FixedParameters::isRecordFieldNatural(name)==false)
    criticalError("RecordTableData::getNaturalFieldSource() : get unavailable field "+name);

  // Если поле с таким названием есть
  if(fieldList.contains(name))
    return fieldList[name]; // Возвращается значение поля
  else
    return QString();
}

void Record::setNaturalFieldSource(QString name, QString value)
{
  // Неизвестные поля новых версий не роняют программу: читаются как есть
  // и возвращаются на место при сохранении. Использовать их нельзя,
  // только донести до сейва, иначе первый сейв молча срезал бы чужие данные
  if(FixedParameters::isRecordFieldNatural(name)==false)
  {
    static QSet<QString> warnedFields;

    if(!warnedFields.contains(name))
    {
      warnedFields.insert(name);
      qWarning() << "Record::setNaturalFieldSource() : unknown field" << name << "kept as-is";
    }

    // Гигиена как в setField: нулевой байт резал бы хвост в XML
    value.remove(QChar('\0'));
    fieldList.insert(name, value);
    return;
  }

  // Устанавливается значение поля
  fieldList.insert(name, value);
}

// Получение значений всех натуральных (невычислимых) полей
// Поля, которые могут быть у записи, но не заданы, не передаются
// Поля, которые зашифрованы, расшифровываются
QMap<QString, QString> Record::getNaturalFieldList() const
{
  // Список имен инфополей
  QStringList fieldNames=FixedParameters::recordNaturalFieldAvailableList;

  QMap<QString, QString> resultFieldList;

  // Проверяется, используется ли шифрование
  bool isCrypt=false;

  if(fieldList.contains("crypt"))
    if(fieldList["crypt"]=="1")
      isCrypt=true;

  // Перебираются названия полей
  for(int i=0;i<fieldNames.size();++i)
  {
    QString currName=fieldNames.at(i);

    // Если поле с таким именем существует
    if(fieldList.contains( currName ))
    {
      QString result="";

      if(isCrypt==false)
        result=fieldList[currName]; // Напрямую значение поля
      else
      {
        // Присутствует шифрование

        // Если поле не подлежит шифрованию (не все поля в зашифрованной ветке шифруются. Например, не шифруется ID записи)
        if(FixedParameters::recordFieldCryptedList.contains(currName)==false)
          result=fieldList[currName]; // Напрямую значение поля
        else
          if(AppContext::instance().globalParameters()->getCryptKey().length()>0 &&
             FixedParameters::recordFieldCryptedList.contains(currName))
            result=CryptService::decryptString(AppContext::instance().globalParameters()->getCryptKey(), fieldList[currName]); // Расшифровывается значение поля
      }

      resultFieldList[currName]=result;
    }
  }

  qDebug() << "Record::getFieldList() : " << resultFieldList;

  return resultFieldList;
}

AttachTableData Record::getAttachTable() const
{
  if(this->isLite()!=attachTableData.isLite())
    criticalError("getAttachTable(): Unsyncro lite state for record: "+getIdAndNameAsString());

  return attachTableData;
}

AttachTableData *Record::getAttachTablePointer()
{
  if(this->isLite()!=attachTableData.isLite())
    criticalError("getAttachTable(): Unsyncro lite state for record: "+getIdAndNameAsString());

  return &attachTableData;
}

void Record::setAttachTable(AttachTableData iAttachTable)
{
  if(this->isLite()!=attachTableData.isLite())
    criticalError("setAttachTable(): Unsyncro lite state for record: "+getIdAndNameAsString());

  attachTableData=iAttachTable;

  // Как в копировании/присваивании: обратные ссылки на новый экземпляр,
  // иначе Attach::getFullInnerDirName ходит по висячему parentTable (fix/543)
  attachTableData.setRecord(this);
  attachTableData.updateAttachTableBackLink();
}

// Получение текста записи из памяти
// Если запись зашифрована, возвращаемый текст будет расшифрован
QString Record::getText() const
{
  // У легкого объекта невозможно запросить текст из памяти, если так происходит - это ошибка вызывающей логики
  if(liteFlag==true)
    criticalError("Cant get text from lite record object"+getIdAndNameAsString());

  // Если запись зашифрована, но ключ не установлен (т.е. человек не вводил пароль)
  // то расшифровка невозможна
  if(fieldList.value("crypt")=="1" &&
     AppContext::instance().globalParameters()->getCryptKey().length()==0)
    return "";

  // Если шифровать не нужно
  if(fieldList.value("crypt").length()==0 || fieldList.value("crypt")=="0")
  {
    // Байты 0x00 вычищаются: QString::fromUtf8() останавливается на первом
    // нулевом байте и обрезает остаток текста (баг #134: такой байт попадает
    // в текст при вставке из браузера, и после переоткрытия заметки видна
    // только первая половина). Нулевых символов в HTML-тексте быть не должно
    QString result=QString::fromUtf8(text.constData(), text.size());
    result.remove(QChar('\0'));
    return result; // Текст просто преобразуется из QByteArray
  }
  else if(fieldList.value("crypt")=="1") // Если нужно шифровать
    return CryptService::decryptStringFromByteArray(AppContext::instance().globalParameters()->getCryptKey(), text);
  else
    criticalError("Record::getText() : Unavailable crypt field value \""+fieldList.value("crypt")+"\"");

  return "";
}

// Получение текста для подсчета статистики: без диалогов о битой базе
// и без создания недостающих файлов. Нет пути, нет файла или закрытый
// шифр - возвращается пусто
QString Record::getTextForStats() const
{
  // Если запись зашифрована, но ключ не установлен - расшифровка невозможна
  if(fieldList.value("crypt")=="1" &&
     AppContext::instance().globalParameters()->getCryptKey().length()==0)
    return "";

  // Без пути к файлу - пусто, без criticalError:
  // статистика не должна падать на битой базе
  if(!fieldList.contains("dir") || !fieldList.contains("file"))
    return "";

  QFile f(getFullTextFileName());

  if(!f.exists() || !f.open(QIODevice::ReadOnly))
    return "";

  const QByteArray rawData=f.readAll();

  // Зашифрованный текст при установленном ключе
  if(fieldList.value("crypt")=="1")
    return CryptService::decryptStringFromByteArray(AppContext::instance().globalParameters()->getCryptKey(), rawData);

  QString result=QString::fromUtf8(rawData.constData(), rawData.size());
  result.remove(QChar('\0'));

  return result;
}

// Получение значения текста напрямую из файла, без заполнения свойства text
QString Record::getTextDirect() const
{
  // У тяжелого объекта невозможно получить текст записи из файла (у тяжелого объекта текст записи хранится в памяти)
  if(liteFlag==false)
    criticalError("Cant run Record::getTextDirect() for non lite record "+getIdAndNameAsString());

  // Если запись зашифрована, но ключ не установлен (т.е. человек не вводил пароль)
  // то расшифровка невозможна
  if(fieldList.value("crypt")=="1" &&
     AppContext::instance().globalParameters()->getCryptKey().length()==0)
    return "";

  // Выясняется полное имя файла с текстом записи
  QString fileName=getFullTextFileName();

  checkAndCreateTextFile();

  QFile f(fileName);

  // Открывается файл
  if(!f.open(QIODevice::ReadOnly))
    criticalError("File "+fileName+" not readable. Check permission.");

  // Если незашифровано
  if(fieldList.value("crypt").length()==0 || fieldList.value("crypt")=="0")
  {
    qDebug() << "Record::getTextDirect() : return direct data";
    // Чтение с явным размером и вычищением 0x00, иначе fromUtf8() обрежет
    // текст по первому нулевому байту (баг #134)
    const QByteArray rawData=f.readAll();
    QString result=QString::fromUtf8(rawData.constData(), rawData.size());
    result.remove(QChar('\0'));
    return result;
  }
  else
  {
    qDebug() << "Record::getTextDirect() : return direct data after decrypt";
    return CryptService::decryptStringFromByteArray(AppContext::instance().globalParameters()->getCryptKey(), f.readAll()); // Если зашифровано
  }

  return "";
}

// Тип QTextDocument является унаследованным от QObject, а QObject
// нельзя передавать по значению, т.к. у него нет конструктора копирования,
// поэтому возвращаться должен указатель на QTextDocument
// std::unique_ptr<QTextDocument> Record::getTextDocument() const
QSharedPointer<QTextDocument> Record::getTextDocument() const
// QTextDocument* Record::getTextDocument() const
{
    const QString recordDirName=this->getFullDirName(); // Директория, где находится файл записи и картинки

    QString content=this->getTextDirect(); // Содержимое файла

    // Текстовый документ создается в куче, и функция вернет умный указатель на него
    QSharedPointer<QTextDocument> textDocument(new QTextDocument());
    // QTextDocument* textDocument(new QTextDocument());

    // Устанавливается URL директории документа, с помощью него будут высчитываться
    // относительные ссылки при загрузке картинок
    textDocument->setMetaInformation(QTextDocument::DocumentUrl, "file:"+recordDirName+"/");
    textDocument->setHtml( content );

    return textDocument; // Возвращается умный указатель на текстовый документ в куче
}

// Установка текста записи как свойства объекта
// Принимает незашифрованные данные, сохраняет их в памяти, при записи шифрует если запись шифрованная
void Record::setText(const QString &iText)
{
  // Легкому объекту невозможно установить текст, если так происходит - это ошибка вызывающей логики
  if(liteFlag==true)
    criticalError("Cant set text for lite record object"+getIdAndNameAsString());

  // Если шифровать не нужно
  if(fieldList.value("crypt").length()==0 || fieldList.value("crypt")=="0")
    text=iText.toUtf8(); // Текст просто запоминается в виде QByteArray
  else if(fieldList.value("crypt")=="1") // Если нужно шифровать
    text=CryptService::encryptStringToByteArray(AppContext::instance().globalParameters()->getCryptKey(), iText);
  else
    criticalError("Record::setText() : Unavailable crypt field value \""+fieldList.value("crypt")+"\"");
}

// Сохранение текста записи на диск без установки текста записи как свойства
// Принимает незашифрованные данные, сохраняет в файл, при записи шифрует если запись зашифрована
void Record::saveTextDirect(QString iText) const
{
  QString fileName=getFullTextFileName();

  // Если шифровать не нужно
  if(fieldList.value("crypt").length()==0 || fieldList.value("crypt")=="0")
  {
    // Текст сохраняется в файл атомарно через временный файл
    // (QTextStream с UTF-8 эквивалентен прямой записи UTF-8 байтов)
    atomicWriteRecordFile(fileName, iText.toUtf8(), true);
  }
  else if(fieldList.value("crypt")=="1")
  {
    // Текст шифруется
    QByteArray encryptData=CryptService::encryptStringToByteArray(AppContext::instance().globalParameters()->getCryptKey(), iText);

    // В файл сохраняются зашифрованные данные, атомарно
    atomicWriteRecordFile(fileName, encryptData, false);
  }
  else
    criticalError("Record::saveTextDirect() : Unavailable crypt field value \""+fieldList.value("crypt")+"\"");
}

// Прямая перезапись text.html для внешних применений (MCP): без
// подъема аттачей, только файл + FTS. Работает и на lite-записи
void Record::updateTextFile(const QString &html)
{
  saveTextDirect(html);
  AppContext::instance().ftsTextIndex()->upsert(fieldList.value("id"), html);
}

// Запись текста записи, хранимого в памяти, на диск.
// Атомарно через временный файл: параллельный читатель никогда
// не увидит частично записанный файл
void Record::saveText()
{
  QString fileName=getFullTextFileName();

  // Сохраняется QByteArray с текстом записи (в QByteArray могут быть как зашифрованные, так и не зашифрованные данные)
  atomicWriteRecordFile(fileName, text, false);

  // FTS-индекс текста: шифрованные записи не индексируются никогда,
  // их plaintext не должен лежать рядом с бинарником
  if(fieldList.value("crypt")=="1")
    AppContext::instance().ftsTextIndex()->remove(fieldList.value("id"));
  else
    AppContext::instance().ftsTextIndex()->upsert(fieldList.value("id"), QString::fromUtf8(text));
}

QMap<QString, QByteArray> Record::getPictureFiles() const
{
  // У легкого объекта невозможно запросить картинки, если так происходит - это ошибка вызывающей логики
  if(liteFlag==true)
    criticalError("Cant get picture files from lite record object"+getIdAndNameAsString());

  return pictureFiles;
}

// todo: Переделать на копирование по ссылке
void Record::setPictureFiles(QMap<QString, QByteArray> iPictureFiles)
{
  // Легкому объекту невозможно установить картики, если так происходит - это ошибка вызывающей логики
  if(liteFlag==true)
    criticalError("Cant set picture files for lite record object"+getIdAndNameAsString());

  pictureFiles=iPictureFiles;
}

// Приватная функция, шифрует только поля
void Record::switchToEncryptFields(void)
{
  if(fieldList.value("crypt")=="1")
    return;

  // Устанавливается поле (флаг) что запись зашифрована
  fieldList["crypt"]="1";

  // Для шифрации просто переустанавливаются поля.
  // В момент, когда поле переустанавливается, оно получит зашифрованное значение так как у записи установлен флаг шифрования

  // Выбираются поля, разрешенные для шифрования
  foreach(QString fieldName, FixedParameters::recordFieldCryptedList)
  {
    // Если в полях записей присутствует очередное разрешенное имя поля
    // И это поле непустое
    // Поле шифруется
    if(fieldList.contains(fieldName))
      if(fieldList[fieldName].length()>0)
        setField(fieldName, fieldList.value(fieldName) ); // Устанавливаются значения, при установке произойдет шифрация
  }
}

// Приватная функция, расшифровывает только поля
void Record::switchToDecryptFields(void)
{
  // Нельзя расшифровать незашифрованную запись
  if(fieldList.value("crypt")!="1")
    return;

  if(AppContext::instance().globalParameters()->getCryptKey().isEmpty())
    criticalError("Record::switchToDecryptFields() : Password not setted.");

  // Выбираются поля, разрешенные для шифрования
  foreach(QString fieldName, FixedParameters::recordFieldCryptedList)
  {
    // Если в полях записей присутствует очередное разрешенное имя поля
    // И это поле непустое
    // Поле расшифровывается
    if(fieldList.contains(fieldName))
      if(fieldList[fieldName].length()>0)
      {
        const QString cipherText=fieldList.value(fieldName);
        const QString plainText=getField(fieldName);

        // Непустой аутентифицированный блоб без открытого текста -
        // неверный ключ/порча. Записывать пустоту поверх нельзя
        if(plainText.isEmpty() &&
           QByteArray::fromBase64(cipherText.toLatin1()).startsWith(MTENC1_MAGIC))
          criticalError("Record::switchToDecryptFields() : Can not decrypt field "+fieldName+". Wrong password or corrupted data.");

        setNaturalFieldSource(fieldName, plainText);
      }
  }

  // Устанавливается поле (флаг) что запись не зашифрована
  fieldList["crypt"]="0";
}

// Шифрование записи с легкими данными
void Record::switchToEncryptAndSaveLite(void)
{
  // Метод обрабатывает только легкий объект
  if(liteFlag==false)
    criticalError("Cant call switchToEncryptAndSaveLite() for non lite record object "+getIdAndNameAsString());

  // Нельзя шифровать уже зашифрованную запись
  if(fieldList.value("crypt")=="1")
    criticalError("Cant call switchToEncryptAndSaveLite() for crypt record object "+getIdAndNameAsString());

  // В легком объекте данные не из полей находятся в файлах

  // Шифрация файла с текстом записи на диске
  QString dirName;
  QString fileName;
  checkAndFillFileDir(dirName, fileName);
  CryptService::encryptFile(AppContext::instance().globalParameters()->getCryptKey(), fileName);

  // Шифрование приаттаченных файлов на диске
  attachTableData.encrypt(Attach::areaFile);

  // Зашифровываются поля записи (здесь же устанавливается флаг crypt)
  switchToEncryptFields();

  // Открытый текст не должен оставаться в FTS-индексе рядом с бинарником
  // (см. fix/538): saveText() чистит индекс только при сохранении
  AppContext::instance().ftsTextIndex()->remove(fieldList.value("id"));
}

// Шифрование записи с полновесными данными
void Record::switchToEncryptAndSaveFat(void)
{
  // Метод обрабатывает только тяжелый объект
  if(liteFlag==true)
    criticalError("Cant call switchToEncryptFat() for non fat record object "+getIdAndNameAsString());

  // Нельзя шифровать уже зашифрованную запись
  if(fieldList.value("crypt")=="1")
    criticalError("Cant call switchToEncryptAndSaveFat() for crypt record object "+getIdAndNameAsString());

  // Зашифровывается текст записи в памяти
  text=CryptService::encryptByteArray(AppContext::instance().globalParameters()->getCryptKey(), text);

  // Зашифровываются аттачи в памяти
  attachTableData.encrypt(Attach::areaMemory);

  // Зашифровываются поля записи (здесь же устанавливается флаг crypt)
  switchToEncryptFields();

  // Тяжелые данные записываются в хранилище
  pushFatAttributes();

  // Чистка FTS как в Lite-версии (см. fix/538)
  AppContext::instance().ftsTextIndex()->remove(fieldList.value("id"));
}

// Расшифровка записи с легкими данными
void Record::switchToDecryptAndSaveLite(void)
{
  // Метод обрабатывает только легкий объект
  if(liteFlag==false)
    criticalError("Cant call switchToDecryptAndSaveLite() for non lite record object "+getIdAndNameAsString());

  // Нельзя расшифровать не зашифрованную запись
  if(fieldList.value("crypt")!="1")
    criticalError("Cant call switchToDecryptAndSaveLite() for non crypt record object "+getIdAndNameAsString());

  // Расшифровка файла с текстом записи на диске.
  // Текстовый трипвайр: двойная расшифровка уже открытого файла
  // дала бы RC5-шум поверх единственной копии, проверка UTF-8
  // роняет операцию до записи (см. 511)
  QString dirName;
  QString fileName;
  checkAndFillFileDir(dirName, fileName);
  CryptService::decryptTextFile(AppContext::instance().globalParameters()->getCryptKey(), fileName);

  // Расшифровка приаттаченных файлов на диске
  attachTableData.decrypt(Attach::areaFile);

  // Расшифровка полей (здесь же происходит установка флага crypt в конечное значение)
  switchToDecryptFields(); // Ранее было fieldList=getNaturalFieldList(); (имеено так, так как getNaturalFieldList() возвращает расшифрованные данные)

  // Устанавливается флаг что шифрации нет
  // fieldList["crypt"]="0"; // Похоже, что команда не нужна, так как в switchToDecryptFields() флаг уже установлен
}

void Record::switchToDecryptAndSaveFat(void)
{
  // Метод обрабатывает только тяжелый объект
  if(liteFlag==true)
    criticalError("Cant call switchToDecryptAndSaveFat() for non fat record object "+getIdAndNameAsString());

  // Нельзя расшифровать не зашифрованную запись
  if(fieldList.value("crypt")!="1")
    criticalError("Cant call switchToDecryptAndSaveFat() for non crypt record object "+getIdAndNameAsString());

  // Расшифровывается текст записи в памяти
  if(!text.isEmpty())
  {
    const QByteArray cipherText=text;
    const QByteArray plainText=CryptService::decryptByteArray(AppContext::instance().globalParameters()->getCryptKey(), cipherText);

    if(plainText.isEmpty() && cipherText.startsWith(MTENC1_MAGIC))
      criticalError("Record::switchToDecryptAndSaveFat() : Can not decrypt text. Wrong password or corrupted data.");

    text=plainText;
  }

  // Расшифровываются аттачи в памяти
  attachTableData.decrypt(Attach::areaMemory);

  // Расшифровываются поля записи (здесь же происходит установка флага crypt в конечное значение)
  switchToDecryptFields();

  // Тяжелые данные записываются в хранилище
  pushFatAttributes();
}

// Запись "тяжелых" атрибутов (текста, картинок и приаттаченных файлов) на диск
// Запись происходит в явном виде, то, что хранится в Fat-атрибутах, без шифрации-дешифрации
void Record::pushFatAttributes()
{
  // Легкий объект невозможно сбросить на диск, потому что он не содержит данных, сбрасываемых в файлы
  if(liteFlag==true)
    criticalError("Cant push lite record object"+getIdAndNameAsString());

  // Если запись зашифрована, но ключ не установлен (т.е. человек не вводил пароль)
  // то зашифровать текст невозможно
  if(fieldList.value("crypt")=="1" &&
     AppContext::instance().globalParameters()->getCryptKey().length()==0)
    criticalError("Record::pushFatAttributes() : Try save text for crypt record while password not setted.");

  // Заполняются имена директории и полей
  // Директория при проверке создается если ее не было
  QString dirName;
  QString fileName;
  checkAndFillFileDir(dirName, fileName);

  // Запись файла с текстом записи
  saveText();

  // Если есть файлы картинок, они вставляются в конечную директорию
  if(pictureFiles.size()>0)
    DiskHelper::saveFilesToDirectory(dirName, pictureFiles);

  // Если есть приаттаченные файлы, они вставляются в конечную директорию
  if(attachTableData.size()>0)
    attachTableData.saveAttachFilesToDirectory(dirName);
}

// Статический метод, заменяет в переданном файле записи внутренние ссылки вида "mytetra:" согласно таблице перекодировки
// Используется при импорте, когда идентификаторы записей могут поменяться, следовательно должны поменяться и ссылки
void Record::replaceInternalReferenceByTranslateTable(QString recordFileName, QMap<QString, QString> idRecordTranslate)
{
  //Считывание из файла целиком с UTF-8 (fix/542): readLine() резал
  // \n и склеивал весь HTML (включая <pre>) в одну строку
  QString lines;
  QFile file(recordFileName);

  if (!file.open(QIODevice::ReadOnly))
    return;

  lines=QString::fromUtf8(file.readAll());

  file.close();

  // Подготавливается регулярное выражение (ленивый захват до закрывающей кавычки)
  static const QRegularExpression rx(QStringLiteral("href=\"")
      + QRegExp::escape(FixedParameters::appTextId)
      + QStringLiteral("://note/(.*?)\""));

  // Заполняется список идентификаторов, встречающихся во внутренних ссылках
  QStringList internalIdList;
  QRegularExpressionMatchIterator it=rx.globalMatch(lines);

  while(it.hasNext())
    internalIdList << it.next().captured(1);

  // Перебираются найденные внутри mytetra-ссылок идентификаторы
  bool isIdReplace=false;
  foreach(QString currentId, internalIdList)
    if(idRecordTranslate.contains(currentId)) // Если идентификатор надо заменить
    {
      lines.replace("href=\""+FixedParameters::appTextId+"://note/"+currentId+"\"",
                    "href=\""+FixedParameters::appTextId+"://note/"+idRecordTranslate[currentId]+"\"");
      isIdReplace=true;
    }

  // Запись в файл, если были заменены идентификаторы во внутренних ссылках.
  // Атомарно через тот же хелпер, что и основной сейв (fix/381):
  // truncate посреди записи от краша портил text.html импортируемой записи
  if(isIdReplace)
    atomicWriteRecordFile(recordFileName, lines.toUtf8(), true);
}

// Полное имя директории записи
QString Record::getFullDirName() const
{
 if(fieldList.contains("dir")==false)
   criticalError("Record::getFullDirName() : Not present dir field");

 return AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base/"+fieldList.value("dir");
}

// Короткое имя директории записи
QString Record::getShortDirName() const
{
 if(fieldList.contains("dir")==false)
   criticalError("Record::getShortDirName() : Not present dir field");

 return fieldList.value("dir");
}


// Исходная схема каталога записи: голый id, как в обычной MyTetra
QString Record::constructLegacyDirName(const QString &id)
{
 return id;
}


// Человеко-читаемая схема: id_имя. Префикс id сохраняет уникальность
// (коллизии имен и регистронезависимость FS не страшны), видимая
// часть позволяет узнать запись по каталогу, не открывая ее.
// Плоский вид без пути веток: только id и имя самой записи.
// Пробелы чистятся общим санитайзером вложений: подчеркивания вместо
// квотирования в консоли Linux, Windows-запрещенные символы тоже
// подчеркивания, повторы схлопываются, края чистятся
QString Record::constructHumanDirName(const QString &id, const QString &name)
{
 QString stem=Attach::sanitizeVisibleName(name);

 // Ведущие точки снимаются: каталог не должен становиться скрытым,
 // а ".." вообще недопустим как часть пути
 while(stem.startsWith("."))
   stem=stem.mid(1).trimmed();

 // Хвостовые точки Windows не любит, снимаются тоже
 while(stem.endsWith("."))
   stem.chop(1);

 // Длинные названия режутся: 50 символов хватает для узнаваемости,
 // а в байтах UTF-8 (до 4 на символ) плюс id укладывается в лимит
 // имени файла 255 даже на строго настроенных FS
 const int maxStemLength=50;
 if(stem.length()>maxStemLength)
   stem=stem.left(maxStemLength).trimmed();

 // От видимого имени ничего пригодного не осталось: исходная схема
 if(stem.isEmpty() || stem=="." || stem=="..")
   return constructLegacyDirName(id);

 return id+"_"+stem;
}


// Имя каталога по заданному режиму (для создания и конвертации)
QString Record::dirNameForMode(int mode, const QString &id, const QString &name)
{
 if(mode==AppConfig::RecordDirHybrid)
   return constructHumanDirName(id, name);

 return constructLegacyDirName(id);
}

// Полное имя файла с текстом записи
QString Record::getFullTextFileName() const
{
  if(fieldList.contains("file")==false)
    criticalError("Record::getFullDirName() : Not present file field");

  return getFullDirName()+"/"+fieldList.value("file");
}

// Полное имя произвольного файла в каталоге записи
QString Record::getFullFileName(QString fileName) const
{
  return getFullDirName()+"/"+fileName;
}

// Функция проверяет наличие полей dir и file (они используются для текста записи)
// проверяет их правильность и заполняет в переданных параметрах полные имена директории и файла
void Record::checkAndFillFileDir(QString &iDirName, QString &iFileName)
{
 // Полные имена директории и файла
 iDirName=getFullDirName();
 iFileName=getFullTextFileName();

 QDir recordDir(iDirName);

 // ПРоверки на чтение и запись в этом месте бессмысленны, так как директории просто может не существовать
 // if(!recordDir.isReadable())
 //   critical_error("Record::checkAndFillFileDir() : Directory "+iDirName+" is not readable");

 // Оказывается, что у QDir нет возможности проверить доступность на запись в директорию
 // if(!recordDir.isWritable())
 //  critical_error("Record::checkAndFillFileDir() : Directory "+iDirName+" is not writable");

 // Проверяется наличие директории, куда будет вставляться файл с текстом записи
 if(!recordDir.exists())
  {
   // Создается новая директория в директории base
   QDir directory(AppContext::instance().appConfig()->storageSection()->get_tetradir()+"/base");
   bool result=directory.mkdir( getShortDirName() );

   if(!result)
     criticalError("Record::checkAndFillFileDir() : Can't create directory '"+getShortDirName()+"'");
  }
}

// В функцию должно передаваться полное имя файла
void Record::checkAndCreateTextFile() const
{
  QString fileName=getFullTextFileName();

  QFile f(fileName);
  QFileInfo fileInfo(f);

  // Если директория с файлом не существует
  if(!fileInfo.absoluteDir().exists())
  {
    QString messageText=QObject::tr("The database is not consistent.\nThe directory %1 is not found.\nMyTetra will try to create a blank entry to fix it.").arg(fileInfo.absoluteDir().absolutePath());

    qWarning() << messageText;

    // Выводится уведомление что будет создана пустая директория записи
    QMessageBox msgBox;
    msgBox.setWindowTitle(QObject::tr("Warning!"));
    msgBox.setText( messageText );
    msgBox.setIcon(QMessageBox::Information);
    msgBox.exec();

    // Создается пустая директория записи
    QDir tempDir("/");
    tempDir.mkpath( fileInfo.absoluteDir().absolutePath() );
  }

  // Если файл записи не существует
  if(!f.exists())
  {
    QString messageText=QObject::tr("The database is not consistent.\nThe file %1 is not found.\nMyTetra will try to create a blank entry to fix it.").arg(fileName);

    qWarning() << messageText;

    // Выводится уведомление что будет создан пустой текст записи
    QMessageBox msgBox;
    msgBox.setWindowTitle(QObject::tr("Warning!"));
    msgBox.setText( messageText );
    msgBox.setIcon(QMessageBox::Information);
    msgBox.exec();

    // Создается пустой текст записи
    saveTextDirect( QString() );
  }
}
