#include <QDir>

#include "DiskHelper.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/TrashMonitoring.h"
#include "libraries/FixedParameters.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/helpers/UniqueIdHelper.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigStorage.h"

DiskHelper::DiskHelper()
{

}

// Удаление директории с копированием содержимого в корзину
void DiskHelper::removeDirectoryToTrash(QString nameDirFrom)
{
  QDir dirFrom(nameDirFrom);
  QStringList fileList=dirFrom.entryList();

  QString nameDirTo=AppContext::instance().appConfig()->storageSection()->get_trashdir();

  // Перебор всех файлов в удаляемой директории
  for(int i=0;i<fileList.size();i++)
  {
    // Директории с именами "." и ".." обрабатывать не нужно
    if(fileList.at(i)=="." || fileList.at(i)=="..")continue;

    // Исходный файл, который будет перенесен в корзину
    QString fileNameFrom=nameDirFrom+"/"+fileList.at(i);

    // Конечный файл, который должен лежать в корзине
    QString fileNameToShort;
    QString fileNameTo;
    bool targetFileFree=false;

    // Корзины может не быть (свежий portable): без нее rename
    // и copy молча возвращают false, а ниже программа роняется.
    // Создается на месте, неустранимое - сразу в ошибку с причиной
    QString trashError;

    if(!DiskHelper::ensureTrashDir(trashError))
      criticalError("Can not remove directory content to trash directory\n"+trashError);

    do {
      fileNameToShort=getUniqueId()+"_"+fileList.at(i);
      fileNameTo     =nameDirTo+"/"+fileNameToShort;

      if(QFile::exists(fileNameTo)) targetFileFree=false;
      else targetFileFree=true;
    } while(!targetFileFree);

    qDebug() << "Move file from " << fileNameFrom << " to " << fileNameTo;

    // Перенос файла в корзину. Между томами rename не работает,
    // используется копия с удалением (см. moveFileCrossVolume)
    QString moveError;

    if( DiskHelper::moveFileCrossVolume(fileNameFrom, fileNameTo, &moveError)==true )
      AppContext::instance().trashMonitoring()->addFile(fileNameToShort); // Оповещение что в корзину добавлен файл
    else
      criticalError("Can not remove file\n"+fileNameFrom+"\nto directory\n"+nameDirTo+"\nwith new name\n"+fileNameTo+"\n"+moveError);
  }

  // Проверка наличия файлов внутри очищенной директории через новый временный объект директории
  // QDir tempDirFrom(nameDirFrom);
  // foreach(QString fileInDir, tempDirFrom.entryList())
  //   qDebug() << "File in empty dir with temp dir object: " << fileInDir;

  // Удаление директории
  // Если в rmdir() передать относительный путь, то будет удалена директория относительно директории бинарника.
  // Если в rmdir() передать асолютный путь, то будет удалена директория по абсолютному пути
  qDebug() << "Try delete directory " << nameDirFrom;
  if(!QDir().rmdir(nameDirFrom))
    qDebug() << "Directory " << nameDirFrom << " NOT deleted";
  else
    qDebug() << "Directory " << nameDirFrom << " delete succesfull";
}

// Гарантировать каталог корзины: его может не быть (свежий portable
// без полного первого запуска, ручное удаление). Без него rename
// и copy молча возвращают false, а вызыватель роняет программу
bool DiskHelper::ensureTrashDir(QString &errorDetail)
{
  errorDetail.clear();

  const QString trashDir=AppContext::instance().appConfig()->storageSection()->get_trashdir();

  if(trashDir.isEmpty())
  {
    errorDetail=QStringLiteral("Trash directory is not configured (empty trashdir).");
    return false;
  }

  if(QDir(trashDir).exists())
    return true;

  if(QDir().mkpath(trashDir))
    return true;

  errorDetail=QStringLiteral("Trash directory is missing and can not be created: ")+trashDir;
  return false;
}


// Перемещение файла с поддержкой разных томов: QFile::rename
// между томами не работает (Temp на C:, база на Z: под Wine;
// portable на другом диске чем %TEMP% в Windows). Тогда файл
// копируется и исходник удаляется. Неудача - false, дубликатов
// не остается (неудавшаяся копия забирается назад).
// Экземплярные QFile вместо статических: только так доступна
// системная причина неудачи (errorString) для диагностики
bool DiskHelper::moveFileCrossVolume(const QString &fileNameFrom,
                                     const QString &fileNameTo,
                                     QString *errorDetail)
{
  if(errorDetail!=nullptr)
    errorDetail->clear();

  QFile renameProbe(fileNameFrom);
  if(renameProbe.rename(fileNameTo))
    return true;

  const QString renameError=renameProbe.errorString();

  // rename молча не умеет между томами: копия + удаление исходника.
  // Копия падает если цель занята - вызыватель дает уникальные имена
  QFile copyProbe(fileNameFrom);
  if(!copyProbe.copy(fileNameTo))
  {
    if(errorDetail!=nullptr)
      *errorDetail=QStringLiteral("rename error: ")+renameError+
                   QStringLiteral("; copy error: ")+copyProbe.errorString();
    return false;
  }

  QFile removeProbe(fileNameFrom);
  if(!removeProbe.remove())
  {
    // Копия уже в корзине, а исходник не удалился: забираем копию
    // назад чтобы не плодить дубликаты
    QFile::remove(fileNameTo);

    if(errorDetail!=nullptr)
      *errorDetail=QStringLiteral("rename error: ")+renameError+
                   QStringLiteral("; copy ok, remove source error: ")+removeProbe.errorString();
    return false;
  }

  return true;
}


// Удаление файла с копированием его копии в корзину
// Функция возвращает полное имя файла копии, если копирование прошло успешно
bool DiskHelper::removeFileToTrash(QString fileNameFrom, bool stopIfError)
{
  // Получение короткого имени исходного файла
  QFileInfo fileInfo(fileNameFrom);
  QString fileNameFromShort=fileInfo.fileName();

  // Получение имени файла для сохранения в корзине
  QString fileNameToShort=getUniqueId()+"_"+fileNameFromShort;
  QString fileNameTo     =AppContext::instance().appConfig()->storageSection()->get_trashdir()+"/"+fileNameToShort;

  // Корзины может не быть (свежий portable): без нее и rename,
  // и копия молча возвращают false. Создается на месте
  QString trashError;

  if(!DiskHelper::ensureTrashDir(trashError))
  {
      if (stopIfError)
      {
          criticalError("Can not remove file to trash directory"
                        "\nOld file name: "+fileNameFrom+
                        "\nNew file name: "+fileNameTo+
                        "\n"+trashError);
      }

      return false;
  }

  qDebug() << "Move file from " << fileNameFrom << " to " << fileNameTo;

  // Файл перемещается в корзину. Между томами rename не работает,
  // используется копия с удалением (см. moveFileCrossVolume)
  QString moveError;

  if( DiskHelper::moveFileCrossVolume(fileNameFrom, fileNameTo, &moveError)==true )
  {
    AppContext::instance().trashMonitoring()->addFile(fileNameToShort); // Оповещение что в корзину добавлен файл
  }
  else
  {
      if (stopIfError)
      {
          criticalError("Can not remove file to trash directory"
                        "\nOld file name: "+fileNameFrom+
                        " (exists: "+QString(QFile::exists(fileNameFrom) ? "yes" : "no")+")"+
                        "\nNew file name: "+fileNameTo+
                        "\n"+moveError);
      }
      else
      {
          return false;
      }
  }

  return true;
}

// Копирование файла в корзину
// Функция возвращает полное имя файла копии, если копирование прошло успешно
// Или пустое имя файла если при копировании были ошибки
QString DiskHelper::copyFileToTrash(QString fileNameFrom, bool stopIfError)
{
  // Получение короткого имени исходного файла
  QFileInfo fileInfo(fileNameFrom);
  QString fileNameFromShort=fileInfo.fileName();

  // Получение имени файла для сохранения в корзине
  QString fileNameToShort=getUniqueId()+"_"+fileNameFromShort;
  QString fileNameTo     =AppContext::instance().appConfig()->storageSection()->get_trashdir()+"/"+fileNameToShort;

  // Корзины может не быть (свежий portable): без нее копия
  // молча возвращает пусто. Создается на месте
  QString trashError;

  if(!DiskHelper::ensureTrashDir(trashError))
  {
      if (stopIfError)
      {
          criticalError("Can not copy file to trash directory"
                        "\nSource file: "+fileNameFrom+
                        " (exists: "+QString(QFile::exists(fileNameFrom) ? "yes" : "no")+")"+
                        "\nCopy file: "+fileNameTo+
                        "\n"+trashError);
      }

      return QString();
  }


  // Файл копируется в корзину
  if( QFile::copy(fileNameFrom, fileNameTo)==true )
  {
    AppContext::instance().trashMonitoring()->addFile(fileNameToShort); // Оповещение что в корзину добавлен файл
  }
  else
  {
      if (stopIfError)
      {
          criticalError("Can not copy file to trash directory"
                        "\nSource file: "+fileNameFrom+
                        "\nCopy file: "+fileNameTo);
      }
      else
      {
          return QString();
      }
  }

  QFileInfo fileInfoTo(fileNameTo);
  return fileInfoTo.absoluteFilePath();
}

// Проверка существования директории корзины
bool DiskHelper::isTrashDirectoryExists()
{
    QString dirName = AppContext::instance().appConfig()->storageSection()->get_trashdir();

    QDir dir(dirName);

    return dir.exists();
}

// Создание временной директории
// Результат создания проверяется: раньше игнорировался, и при коллизии имени
// картинки писались бы в чужую или несуществующую директорию
QString DiskHelper::createTempDirectory(void)
{
  QDir dir;
  QString systemTempDirName=dir.tempPath();

  // Создается директория
  dir.setPath(systemTempDirName);

  for(int attempt=0; attempt<10; ++attempt)
  {
    QString temp_dir_name=FixedParameters::appTextId+getUniqueId();

    if(dir.mkdir(temp_dir_name))
    {
      QString createTempDirName=systemTempDirName+"/"+temp_dir_name;

      qDebug() << "Create temporary directory "+createTempDirName;

      return createTempDirName;
    }
  }

  criticalError("Cant create temporary directory in "+systemTempDirName);

  return QString();
}

// Удаление директории вместе со всеми поддиректориями и файлами.
// Симлинки удаляются сами по себе, без рекурсии в цель: иначе линк
// внутри удаляемой базы снёс бы файлы вне неё (fix/348)
bool DiskHelper::removeDirectory(const QString &dirName)
{
  bool result = true;
  QDir dir(dirName);

  if(QFileInfo(dirName).isSymLink())
    return QFile::remove(dirName);

  if (dir.exists(dirName))
  {
    Q_FOREACH(QFileInfo info, dir.entryInfoList(QDir::NoDotAndDotDot | QDir::System | QDir::Hidden  | QDir::AllDirs | QDir::Files, QDir::DirsFirst))
    {
      if (info.isSymLink())
        result = QFile::remove(info.absoluteFilePath());
      else if (info.isDir())
        result = removeDirectory(info.absoluteFilePath());
      else
        result = QFile::remove(info.absoluteFilePath());

      if(!result)
        return result;
    }

    result = dir.rmdir(dirName);
  }

  return result;
}

// Копирование содержимого директории
// Копируются только файлы
// Возвращает false, если хотя бы один файл скопировать не удалось.
// Раньше результат QFile::copy() игнорировался, и метод возвращал true
// при частично скопированных данных
// Копирование файлов из одной директории в другую (без подкаталогов).
// Каталоги импорта/экспорта недоверенные: симлинки не копируются,
// иначе файл вида base/<dir>/passwd -> /etc/passwd утащил бы чужие
// данные в базу или из базы наружу. Канонический путь источника
// дополнительно проверяется: родительская директория тоже может быть
// симлинком. Копии получают приватные права 0600.
bool DiskHelper::copyDirectory(const QString &fromName, const QString &toName)
{
    const QFileInfo fromInfo(fromName);
    const QFileInfo toInfo(toName);

    if(!fromInfo.exists() || !toInfo.exists())
    {
        return false;
    }

    if(fromInfo.isSymLink() || toInfo.isSymLink())
    {
        qWarning() << "DiskHelper::copyDirectory: symlink refused" << fromName << toName;
        return false;
    }

    const QString fromRoot=fromInfo.canonicalFilePath();
    const QString toRoot=toInfo.canonicalFilePath();

    if(fromRoot.isEmpty() || toRoot.isEmpty())
    {
        return false;
    }

    QDir fromDir(fromInfo.absoluteFilePath());
    QDir toDir(toInfo.absoluteFilePath());

    Q_FOREACH(QFileInfo info, fromDir.entryInfoList(QDir::Files | QDir::NoSymLinks))
    {
        const QString srcCanonical=info.canonicalFilePath();

        // Файл внутри каталога-симлинка или сам симлинк: не копируется
        if(srcCanonical.isEmpty() ||
           !srcCanonical.startsWith(fromRoot+QLatin1Char('/')))
        {
            qWarning() << "DiskHelper::copyDirectory: source escaped" << info.absoluteFilePath();
            return false;
        }

        const QString dstPath=toDir.filePath(info.fileName());
        const QString dstCanonical=QDir::cleanPath(dstPath);

        if(!dstCanonical.startsWith(toRoot+QLatin1Char('/')) &&
           dstCanonical!=toRoot)
        {
            qWarning() << "DiskHelper::copyDirectory: destination escaped" << dstPath;
            return false;
        }

        if(QFile::exists(dstPath))
        {
            qWarning() << "DiskHelper::copyDirectory: destination exists" << dstPath;
            return false;
        }

        if(!QFile::copy(srcCanonical, dstPath))
        {
            qWarning() << "Cant copy file " << srcCanonical << " to " << dstPath;
            return false;
        }

        QFile::setPermissions(dstPath, QFile::ReadUser | QFile::WriteUser);
    }

    return true;
}

// Копирование содержимого директории
// Рекурсивно вместе с подкаталогами
bool DiskHelper::copyDirectoryRecursively(const QString &fromName,
                                          const QString &toName,
                                          QFile::Permissions permissionSpec)
{
    QDir fromDir(fromName);
    if (!fromDir.exists())
    {
        return false;
    }

    QDir toDir(toName);
    if (!toDir.exists())
    {
        toDir.mkpath(".");
    }

    // Копирование директорий
    foreach (QString dirName, fromDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
    {
        QString destPath = toName + QDir::separator() + dirName;
        fromDir.mkpath(destPath);
        copyDirectoryRecursively(fromName+ QDir::separator() + dirName,
                                 destPath,
                                 permissionSpec);
    }

    // Копирование файлов
    foreach (QString fileName, fromDir.entryList(QDir::Files))
    {
        QString destPath = toName + QDir::separator() + fileName;
        QFile::copy(fromName + QDir::separator() + fileName, destPath);
        QFile::setPermissions(destPath, permissionSpec);
    }

    return true;
}

// Получение списка файлов с их содержимым в указанной директории
QMap<QString, QByteArray> DiskHelper::getFilesFromDirectory(QString dirName, QString fileMask)
{
  return getFilesFromDirectory(dirName, QStringList() << fileMask);
}

// Получение списка файлов с их содержимым в указанной директории.
// Нужно списком, потому что внутренние картинки бывают и png, и jpg,
// а одиночная маска часть файлов молча роняла (белые квадраты
// вместо картинок в свежесозданных заметках при формате JPG)
QMap<QString, QByteArray> DiskHelper::getFilesFromDirectory(QString dirName, const QStringList &fileMasks)
{
  QMap<QString, QByteArray> result;
  QDir directory(dirName);

  if(directory.exists())
  {
    foreach(QFileInfo info, directory.entryInfoList(fileMasks, QDir::Files))
    {
      QFile f(info.absoluteFilePath());
      if(!f.open(QIODevice::ReadOnly))
        criticalError("DiskHelper::getFilesFromDirectory() : File '"+info.absoluteFilePath()+"' open error");

      // Содержимое файла
      QByteArray b = f.readAll();

      // Содержимое файла сохраняется с ключем в виде имени файла
      result.insert(info.fileName(), b);
    }
  }
  else
    qDebug() << "DiskHelper::getFilesFromDirectory() : Can not find directory" << dirName;

  return result;
}

// Запись в директорию файлов, переданных в виде ассоциативного массива fileList
bool DiskHelper::saveFilesToDirectory(QString dirName, QMap<QString, QByteArray> fileList)
{
  qDebug() << "DiskHelper::saveFilesToDirectory() : Directory name " << dirName;

  QDir directory(dirName);

  // Если директория существует
  if(directory.exists())
  {
    foreach (QString filename, fileList.keys())
    {
      qDebug() << "DiskHelper::saveFilesToDirectory() : Save file " << filename;

      QFile file(dirName+"/"+filename);

      // Файл открывается для записи
      if(!file.open(QIODevice::WriteOnly))
      {
        qDebug() << "DiskHelper::saveFilesToDirectory() : Can not save file '" << filename << "' to directory '" << dirName << "'";
        return false;
      }

      // Данные сохраняются в файл
      file.write(fileList.value(filename));
    }

    return true;
  }
  else
  {
    qDebug() << "DiskHelper::saveFilesToDirectory() : Can not find directory" << dirName;
    return false;
  }
}

// Проверка директории, является ли она пустой
bool DiskHelper::isDirectoryEmpty(QString dirName)
{
  if (QDir(dirName).entryInfoList(QDir::NoDotAndDotDot|QDir::AllEntries).count() == 0)
      return true;
  else
      return false;
}

// Человекочитаемый размер файла: байты, KB, MB
QString DiskHelper::formatFileSize(qint64 bytes)
{
  if(bytes<1024)
    return QString::number(bytes);

  if(bytes<1024*1024)
    return QString::number(bytes/1024)+QStringLiteral(" KB");

  return QString::number(bytes/(1024*1024))+QStringLiteral(" MB");
}

// Похож ли файл на текст: читается начало, бинарный маркер — NUL-байт.
// Пустой и отсутствующий файлы — не текст
bool DiskHelper::fileLooksLikeText(const QString &fileName, int probeBytes)
{
  QFile file(fileName);

  if(!file.open(QIODevice::ReadOnly))
    return false;

  const QByteArray head=file.read(qMax(probeBytes, 1));
  file.close();

  if(head.isEmpty())
    return false;

  return !head.contains('\0');
}

// Первые строки текстового файла для предпросмотра (экранированные).
// Пусто если файл не читается
QString DiskHelper::readTextSnippet(const QString &fileName, int maxLines, int maxBytes)
{
  QFile file(fileName);

  if(!file.open(QIODevice::ReadOnly))
    return QString();

  const QStringList lines=QString::fromUtf8(file.read(qMax(maxBytes, 1))).split('\n');
  file.close();

  QStringList snippet;
  for(int i=0; i<lines.size() && i<qMax(maxLines, 1); ++i)
    snippet << lines.at(i).toHtmlEscaped();

  return snippet.join(QStringLiteral("\n"));
}

// Копирование содержимого каталога ресурсов QRC в каталог на диске
// Копирование происходит рекурсивно со всеми файлами и подкаталогами
bool DiskHelper::copyQrcToDirectory(const QString &resourcePath, const QString &targetDirPath)
{
    return copyQrcToDirectoryRecurse(resourcePath, targetDirPath, false);
}

bool DiskHelper::copyQrcToDirectoryRecurse(const QString &resourcePath,
                                           const QString &targetDirPath,
                                           bool includeRootDir)
{
    QDir sourceDir(resourcePath);
    if (!sourceDir.exists())
    {
        qWarning() << "Ресурс не найден:" << resourcePath;
        return false;
    }

    // Определяем корневой путь для копирования
    QString baseTargetPath = targetDirPath;
    if (includeRootDir)
    {
        // Добавляем последний сегмент пути ресурса
        QString rootName = QFileInfo(resourcePath).fileName();
        if (!rootName.isEmpty())
            baseTargetPath += "/" + rootName;
    }

    QDir targetDir(baseTargetPath);
    if (!targetDir.exists())
    {
        if (!targetDir.mkpath("."))
        {
            qWarning() << "Не удалось создать каталог назначения:" << baseTargetPath;
            return false;
        }
    }

    // Перебор всех элементов внутри ресурса
    QFileInfoList entries = sourceDir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);

    for (const QFileInfo &entry : entries)
    {
        QString srcPath = entry.filePath();
        QString dstPath = baseTargetPath + "/" + entry.fileName();

        // Если перебираемый элемент - это директория
        if (entry.isDir())
        {
            // Рекурсивное копирование подкаталогов
            if (!copyQrcToDirectoryRecurse(srcPath, dstPath, false))
                return false;
        }
        else if (entry.isFile()) // Иначе, перебираемый элемент - это файл
        {
            QFile srcFile(srcPath);
            if (!srcFile.exists())
            {
                qWarning() << "Файл ресурса не найден:" << srcPath;
                continue;
            }

            // Создается каталог для файла на диске, если такового каталога нет
            QDir().mkpath( QFileInfo(dstPath).absolutePath() );

            // Предварительно удаляеется файл на диске, если таковой уже существует
            if (QFile::exists(dstPath))
            {
                QFile::remove(dstPath);
            }

            // Файл копируется из ресурсов на диск
            if (srcFile.copy(dstPath))
            {
                // Если копирование было удачным, файлу выставляются права на чтение и запись
                // для всех, так как файлы ресурсов не содержат никакой приватной информации
                // (В Qt по-умолчанию ставятся права только на чтение, что неудобно)
                QFile::setPermissions(dstPath, QFile::ReadUser | QFile::WriteUser |
                                               QFile::ReadGroup | QFile::WriteGroup |
                                               QFile::ReadOther | QFile::WriteOther);
            }
            else
            {
                qWarning() << "Ошибка копирования ресурса:" << srcPath << " в " << dstPath;
                return false;
            }
        }
    }

    return true;
}
