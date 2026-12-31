#include <QFile>
#include <QDebug>
#include <QDir>
#include <QRandomGenerator>

#include "AppFiles.h"
#include "libraries/GlobalParameters.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/helpers/DiskHelper.h"
#include "libraries/AppContext.h"

AppFiles::AppFiles()
{

}

void AppFiles::createStandartProgramFiles(void)
{
    qDebug() << "Create standard program files";

    QDir userDir=QDir::home();
    QString dataDirName=".config/"+AppContext::instance().globalParameters()->getApplicationName();

    // Если директория либо успешно создалась, либо уже существовала (проверяется одним вызовом mkpath)
    if( userDir.mkpath(dataDirName) )
    {
        qDebug() << QString("Successfull create subdirectory %1 in directory %2 or directory already exists")
                    .arg(dataDirName)
                    .arg(userDir.absolutePath());

        QString path=userDir.absolutePath()+"/"+dataDirName; // Ранее использовался QDir::homePath()

        this->createFirstAppFiles(path);
    }
    else
    {
        criticalError("It is not possible to create a directory \""+dataDirName+"\" in user directory \""+QDir::homePath()+"\"");
    }
}

void AppFiles::createPortableProgramFiles(void)
{
    qDebug() << "Create portable program files";

    // Путь к директории, где лежит бинарник
    QFileInfo mainProgramFileInfo( AppContext::instance().globalParameters()->getMainProgramFile() );
    QString path=mainProgramFileInfo.absolutePath();

    this->createFirstAppFiles(path);
}

// Создание первоначального набора файлов в указанной директории
// Значение flags по умолчанию - создание всех возможных файлов
void AppFiles::createFirstAppFiles(QString dirName,
                                   unsigned int flags)
{
    qDebug() << "Create first program files in directory " << dirName;

    // Создание рабочей директории если ее еще нет
    QDir dir(dirName);
    if (!dir.exists())
    {
        QDir createDir;
        bool result = createDir.mkpath(dirName);
        if ( !result )
        {
            qDebug() << "Failed to create directory " << dirName;
        }
    }

    // Идентификаторы стартовых ветки/заметки/каталога раньше были
    // забиты в шаблоне фиксированными (1300000000aaaaaaaaa1/a2/a3):
    // они совпадали на всех установках, а после переименования,
    // переноса и правки на разных устройствах один id оказывался у
    // двух разных объектов — синк не мог отличить их от одной ветки
    // с расхождением (перезапись/слияние чужих данных).
    // Гибрид: цифры (таймштамп 1300000000 и хвостовые 1/2/3) остаются
    // как в шаблоне, буквенный блок aaaaaaaaa заменяется случайными
    // буквами на этой установке. Три стартовых id остаются разными,
    // но не совпадают между устройствами (телефон и так генерирует
    // стартовую ветку уникальным id — CreateNodeUseCase)
    QString firstBlock;
    if ( flags & CreateFirstAppFilesFlags::DB )
    {
        const QString letters=QStringLiteral("abcdefghijklmnopqrstuvwxyz");
        for(int i=0; i<9; ++i)
            firstBlock+=letters.mid(
                QRandomGenerator::global()->bounded(letters.length()), 1);
    }
    const QString templateBranchId=QStringLiteral("1300000000aaaaaaaaa1");
    const QString templateDirId=QStringLiteral("1300000000aaaaaaaaa2");
    const QString templateRecordId=QStringLiteral("1300000000aaaaaaaaa3");
    const QString firstBranchId=firstBlock.isEmpty()
        ? QString() : QStringLiteral("1300000000")+firstBlock+QStringLiteral("1");
    const QString firstDirId=firstBlock.isEmpty()
        ? QString() : QStringLiteral("1300000000")+firstBlock+QStringLiteral("2");
    const QString firstRecordId=firstBlock.isEmpty()
        ? QString() : QStringLiteral("1300000000")+firstBlock+QStringLiteral("3");

    // Создаются основные файлы конфигурации
    if ( flags & CreateFirstAppFilesFlags::APP_CONFIG )
    {
        QString targetOs=AppContext::instance().globalParameters()->getTargetOs(); // "any" или "meego" или "android"

        // conf.ini стандартной сборки открывает стартовую ветку по ее
        // template-id; при создании вместе с новой БД подменяем на
        // сгенерированный id (иначе после старта дерево открывается
        // на корне вместо первой ветки; само отсутствие id безопасно).
        // Шаблон читаем из ресурса и пишем сразу с заменой: копия+
        // перезапись на месте не всегда проходит на ресурсном файле
        {
            QFile src(":/resource/standartconfig/"+targetOs+"/conf.ini");
            if (src.open(QIODevice::ReadOnly))
            {
                QByteArray data=src.readAll();
                src.close();

                if(!firstBranchId.isEmpty())
                    data.replace(templateBranchId.toUtf8(),
                                 firstBranchId.toUtf8());

                QFile dst(dirName+"/conf.ini");
                if (dst.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    dst.write(data);
                    dst.close();
                }
                else
                    qWarning() << "Failed to write" << dirName+"/conf.ini";
            }
            else
                qWarning() << "Failed to open template conf.ini";
        }
        QFile::setPermissions(dirName+"/conf.ini", QFile::ReadUser | QFile::WriteUser);

        QFile::copy(":/resource/standartconfig/"+targetOs+"/editorconf.ini", dirName+"/editorconf.ini");
        QFile::setPermissions(dirName+"/editorconf.ini", QFile::ReadUser | QFile::WriteUser);

        this->createThemesFiles(dirName+"/themes");
    }

    // Создаются файлы БД
    if ( flags & CreateFirstAppFilesFlags::DB )
    {
        // Создается дерево директорий в указанной директории
        dir.mkpath("data/base/"+firstDirId);

        // Создается файл базы данных: шаблон из ресурсов с заменой
        // фиксированных стартовых id на уникальные этой установки
        {
            QFile src(":/resource/standartdata/mytetra.xml");
            if (src.open(QIODevice::ReadOnly))
            {
                QByteArray data=src.readAll();
                src.close();
                data.replace(templateBranchId.toUtf8(), firstBranchId.toUtf8());
                data.replace(templateDirId.toUtf8(), firstDirId.toUtf8());
                data.replace(templateRecordId.toUtf8(), firstRecordId.toUtf8());

                QFile dst(dirName+"/data/mytetra.xml");
                if (dst.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    dst.write(data);
                    dst.close();
                }
                else
                    qWarning() << "Failed to write" << dirName+"/data/mytetra.xml";
            }
            else
                qWarning() << "Failed to open template mytetra.xml";
        }
        QFile::setPermissions(dirName+"/data/mytetra.xml", QFile::ReadUser | QFile::WriteUser);

        // Создается файл первой записи в сгенерированном каталоге
        QFile::copy(":/resource/standartdata/base/"+templateDirId+"/text.html",
                    dirName+"/data/base/"+firstDirId+"/text.html");
        QFile::setPermissions(dirName+"/data/base/"+firstDirId+"/text.html",
                              QFile::ReadUser | QFile::WriteUser);

        // Настройки базы данных должны создаваться вместе с начальными данными
        QFile::copy(":/resource/standartdata/database.ini", dirName+"/data/database.ini");
        QFile::setPermissions(dirName+"/data/database.ini", QFile::ReadUser | QFile::WriteUser);
    }

    // Создается каталог корзины
    if ( flags & CreateFirstAppFilesFlags::TRASH )
    {
        dir.mkdir("trash");
    }

    // Синхронизация файловой системы, почему-то после создания файлы
    // не всегда доступны на Linux. Под windows такой утилиты нет в стандартной поставке
#ifdef Q_OS_LINUX
    std::system("sync");
#endif
}

void AppFiles::createThemesFiles(const QString &dirName, const QString &themeName)
{
    QString targetOs = AppContext::instance().globalParameters()->getTargetOs();

    // Если имя темы не указано
    if ( themeName.isEmpty() )
    {
        // Распаковываются все темы
        QString qrcFromPath = QString(":/resource/standartconfig/")+targetOs+QString("/themes");
        if(!DiskHelper::copyQrcToDirectory(qrcFromPath, dirName))
            qWarning() << "AppFiles: cannot unpack themes to" << dirName;
    }
    else
    {
        // Распаковывается только каталог с указанной темой
        QString qrcFromPath = QString(":/resource/standartconfig/")+targetOs+QString("/themes/")+themeName;
        if(!DiskHelper::copyQrcToDirectory(qrcFromPath, dirName+"/"+themeName))
            qWarning() << "AppFiles: cannot unpack theme" << themeName << "to" << dirName;
    }
}

