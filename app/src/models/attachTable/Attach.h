#ifndef __ATTACH_H__
#define __ATTACH_H__

#include <QString>
#include <QStringList>
#include <QMap>
#include <QByteArray>
#include <QDomElement>

// Класс, реализующий абстракцию одного прикрепляемого файла

class AttachTableData;
class QXmlStreamWriter;

class Attach
{
  friend class AttachTableData;

public:

  enum EncryptDecryptArea{areaMemory=0x1, areaFile=0x2, areaAll=0xFF};

  Attach(AttachTableData *iParentTable);
  Attach(QString iType, AttachTableData *iParentTable);
  virtual ~Attach();

  void setupDataFromDom(QDomElement iDomElement);
  QDomElement exportDataToDom(QDomDocument *doc) const;
  void exportDataToStreamWriter(QXmlStreamWriter *xmlWriter) const;

  QString getField(QString name) const;
  // Сырое значение поля без расшифровки (синк шифрованных записей
  // без пароля: шифртекст имени/ссылки едет как есть)
  QString getFieldRaw(QString name) const;
  void setField(QString name, QString value);

  // Сырая установка поля без проверок/диалогов/шифрования (синк:
  // значения с провода уже готовы; setField для ссылки показал бы
  // модальный «файл не найден», а для crypt=1 зашифровал бы повторно).
  // Порт Wi-Fi sync v2 (feat/614), аналог TreeItem::setAllFieldDirect
  void setFieldDirect(QString name, QString value);

  // Работа с именем файла
  static QString constructFileName(const QString type, const QString id, const QString fileName);
  static QString constructLegacyFileName(const QString type, const QString id, const QString fileName);
  static QString constructHumanFileName(const QString type, const QString id, const QString fileName);
  static QString constructOriginalFileName(const QString type, const QString id, const QString fileName);
  static QString sanitizeHumanNamePart(const QString fileName);
  static QString sanitizeOriginalName(const QString fileName);
  static QString sanitizeVisibleName(const QString name);
  static QStringList candidateFileNames(const QString type, const QString id, const QString fileName);
  static QString fileNameForMode(int mode, const QString type, const QString id, const QString fileName);

  // Поиск реально лежащего файла по всем схемам имен (порядок:
  // системное, гибридное, оригинальное). Пусто если файла нет
  // ни под одним именем. Чистая файловая логика без контекста:
  // шифрование обязано резолвить файл так же, как чтение,
  // иначе смена режима имен роняет пакетные операции (см. 509)
  static QString findExistingFile(const QString &dirName,
                                  const QString &type,
                                  const QString &id,
                                  const QString &fileName);

  // Полный путь реально лежащего файла аттача. Пусто если файла
  // нет ни под одним именем: пакетные операции такой аттач
  // пропускают с предупреждением вместо падения (см. 509)
  QString getExistingInnerFileFullName(void) const;

  // Ссылка на папку в хранимый вид: в абсолютном режиме как есть,
  // в относительном — от каталога записи. Чистая файловая логика
  // без контекста, режим передается числом (см. AttachLinkMode)
  static QString makeStoredLink(const QString &recordDir,
                                const QString &absolutePath,
                                int linkMode);

  // Хранимая ссылка в абсолютный путь для открытия: абсолютная
  // как есть, относительная — от каталога записи. Пустой recordDir
  // (lite-объект без записи) — как есть
  static QString resolveStoredLink(const QString &recordDir,
                                   const QString &storedLink);

  // Один и тот же объект ФС: сравнение по каноническому пути
  // (съедает .., симлинки, регистр букв диска), фолбэк на чищеный
  // абсолютный если цели нет на диске. Чистая файловая логика
  static bool sameFsTarget(const QString &pathA,
                           const QString &pathB);
  QString getInnerFileName() const;
  QString getExistingInnerFileName() const;
  QString getFullInnerFileName() const;
  QString getFullInnerDirName() const;
  QString getAbsoluteInnerFileName() const;

  bool setLink(QString iLink);

  qint64 getFileSize() const;

  // todo: подумать, может унаследовать Attach и Record от общего класса LiteFatObject
  bool isEmpty() const;
  bool isLite() const;
  void switchToLite();
  void switchToFat();

  void pushFatDataToDisk();
  void pushFatDataToDirectory(QString dirName);
  void popFatDataFromDisk();

  bool copyFileToBase(QString iFileName);
  void removeFile();

  void encrypt(unsigned int area=areaAll);
  void decrypt(unsigned int area=areaAll);

  // Расшифровка переданного DOM-элемента, полученного из тега <file> и его атрибутов
  static void decryptDomElement(QDomElement &iDomElement);
  
  void renameFile(QString newFileName);
protected:

  void init(AttachTableData *iParentTable);
  void setParentTable(AttachTableData *iParentTable); // Защищенный метод, который может вызвать только этот класс и AttachTableData

  void setFieldSource(QString name, QString value);

  static QStringList fieldAvailableList(void);
  static QStringList fieldCryptedList(void);
  static QStringList typeAvailableList(void);

  bool liteFlag;

  AttachTableData *parentTable; // Указатель на таблицу приаттаченных файлов, которой принадлежит данный аттач

  QMap<QString, QString> fields;

  QByteArray fileContent; // Содержимое файла, используется в режиме полных данных
};

#endif // __ATTACH_H__
