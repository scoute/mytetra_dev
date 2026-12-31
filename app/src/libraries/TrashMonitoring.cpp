#include <QWidget>
#include <QDirIterator>
#include <QDateTime>
#include <algorithm>
#include <QFileInfo>
#include <QMessageBox>

#include "TrashMonitoring.h"
#include "views/mainWindow/MainWindow.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/helpers/DebugHelper.h"

#include "libraries/AppContext.h"
#include "models/appConfig/AppConfigStorage.h"

// m_dirSize инициализируется здесь: init() зовется только из
// MainWindow, а update() через addFile доступен и в headless-старте
TrashMonitoring::TrashMonitoring(void) : m_dirSize(0)
{

}

TrashMonitoring::~TrashMonitoring(void)
{

}

void TrashMonitoring::init(const QString trashPath)
{
    // Инит объекта директории с указанным путем
    m_dir.setPath(trashPath);
    if(!m_dir.exists())
        criticalError("Can not open trash directory "+trashPath);

    m_path=trashPath; // Имя директории запоминается

    // Размер директории
    m_dirSize=0;

    // Получение списка информации о файлах. Рекурсивно (fix/436):
    // removeDirectoryToTrash с fix/384 кладет содержимое каталога
    // в подкаталог <uid>_<имя>/...; верхнеуровневый лист их не видел,
    // и лимит корзины (update/removeOldesFile) обходился полностью
    QFileInfoList fileInfoList;

    QDirIterator dirIt(m_path, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                       QDirIterator::Subdirectories);

    while(dirIt.hasNext())
    {
        dirIt.next();
        fileInfoList.append(dirIt.fileInfo());
    }

    std::sort(fileInfoList.begin(), fileInfoList.end(),
              [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified()>b.lastModified();
    });

    // Перебор всех файлов в полученном списке
    for(int i=0;i<fileInfoList.size();i++)
    {
        QString      fileName=m_dir.relativeFilePath(fileInfoList.at(i).absoluteFilePath());

        #if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
        unsigned int fileTime=fileInfoList.at(i).birthTime().toTime_t();
        #else
        unsigned int fileTime=fileInfoList.at(i).created().toTime_t();
        #endif

        qint64 fileSize=fileInfoList.at(i).size();

        // Директории с именами "." и ".." обрабатывать не нужно
        if(fileName=="." || fileName=="..")
            continue;

        // Информация о файле добавляется в таблицу
        this->appendFileToList(fileName, fileTime, fileSize, AppendFileMode::Tail);
    }

    // qDebug() << "In init trash " << filesTable.size() << "files";
}

// Функция должна вызываться после фактического добавления файла в корзину
// принимает имя файла без пути к директории
void TrashMonitoring::addFile(const QString fileName)
{
 // Выясняется время создания файла берется текущее, особой точности не нужно
 unsigned int fileTime=(QDateTime::currentDateTime()).toTime_t();

 // Выясняется размер файла
 QFile currentFile(m_path+"/"+fileName);
 qint64 fileSize=currentFile.size();

 // Информация о файле добавляется в таблицу
 this->appendFileToList(fileName, fileTime, fileSize, AppendFileMode::Head);
 
 update();
}

void TrashMonitoring::update(void)
{
    // Исключается наиболее старый файл пока выполняется
    // условие что количество файлов слишком велико или
    // суммарный размер файлов превышает предельно допустимый размер корзины
    while(m_filesList.size() > AppContext::instance().appConfig()->storageSection()->get_trashmaxfilecount() ||
          m_dirSize > static_cast<qint64>(AppContext::instance().appConfig()->storageSection()->get_trashsize())*1000000LL)
    {
        if(m_filesList.size()==1)
        {
            break; // Оставляется последний файл, какого бы размера он не был
        }
        else
        {
            removeOldesFile();
        }
    }
}

void TrashMonitoring::appendFileToList(const QString fileName,
                                       const unsigned int fileTime,
                                       const qint64 fileSize,
                                       const AppendFileMode appendFileMode)
{
    // Если по каким-то причинам добавляется файл, который уже есть в списке,
    // то список не изменяется, чтобы не было попытки повторного удаления
    // файла, который уже был удален
    if ( m_availableFilesName.contains(fileName))
    {
        qDebug() << "Double append file to trash monitoring: " << fileName;
        return;
    }

    FileData currentFileData;
    currentFileData.fileName=fileName;
    currentFileData.fileTime=fileTime;
    currentFileData.fileSize=fileSize;

    // Увеличивается подсчитываемый размер директории
    m_dirSize=m_dirSize+fileSize;

    // Список имен обслуживаемых файлов пополняется
    m_availableFilesName << fileName;

    // Пополняется списк файлов
    switch (appendFileMode)
    {
        case AppendFileMode::Head:
            m_filesList.insert(0, currentFileData);
            break;

        case AppendFileMode::Tail:
            m_filesList << currentFileData;
            break;

        default:
            qDebug() << "Incorrect append file mode to tresh monitoring: " << appendFileMode;
            break;
    }
}

void TrashMonitoring::removeOldesFile(void)
{
  QString fileName=m_path+"/"+m_filesList.last().fileName;
  
  qDebug() << "Remove file " << fileName << " from trash";
  
  if(QFile::remove(fileName)) // Файл физически удаляется
  {
    // Расчетный размер директории уменьшается на размер файла
    m_dirSize=m_dirSize-m_filesList.last().fileSize;

    // Имя файла удаляется из контролирующего списка. Раньше удалялся полный
    // путь, которого в списке коротких имен нет, поэтому запись оставалась
    // висеть и мешала повторному учету файла с тем же именем
    m_availableFilesName.remove(m_filesList.last().fileName);

    // Пустые подкаталоги корзины после удаления файла сносим (fix/436):
    // иначе <uid>_<имя>/ от removeDirectoryToTrash оставался навсегда
    QString dirPath=QFileInfo(fileName).absolutePath();
    const QString rootPath=QDir(m_path).absolutePath();

    while(dirPath!=rootPath && dirPath.startsWith(rootPath+QStringLiteral("/")))
    {
        if(!QDir().rmdir(dirPath))
            break;

        dirPath=QFileInfo(dirPath).absolutePath();
    }

    // Файл удаляется из списка
    m_filesList.removeLast();
  }
  else
  {
    // Не удаление файла в корзине - это не повод останавливать работу программы,
    // Просто выводится сообщение что нужно о проблеме оповестить разработчиков
    QMessageBox::information(AppContext::instance().mainWindow(),
        QObject::tr("Important information"),
        QObject::tr("In trash monitoring can not delete file:\n\n"
                    "%1\n\n"
                    "Please report about this problem to the developers.").arg(fileName),
        QMessageBox::Ok);
  }
}

