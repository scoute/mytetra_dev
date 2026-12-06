#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include "libraries/audio/PlaylistStorage.h"


const char *PlaylistStorage::fileName(void)
{
    return "playlists.xml";
}


QList<PlaylistStorage::Playlist> PlaylistStorage::load(const QString &baseDir,
                                                       QString *error)
{
    const QString path=QDir(baseDir).absoluteFilePath(QString::fromLatin1(fileName()));

    if(!QFileInfo::exists(path))
        return QList<Playlist>();

    QFile file(path);

    if(!file.open(QIODevice::ReadOnly))
    {
        if(error!=nullptr)
            *error=QStringLiteral("Can not open ")+path;

        return QList<Playlist>();
    }

    return parse(QString::fromUtf8(file.readAll()), error);
}


QList<PlaylistStorage::Library> PlaylistStorage::loadLibraries(const QString &baseDir,
                                                              QString *error)
{
    const QString path=QDir(baseDir).absoluteFilePath(QString::fromLatin1(fileName()));

    if(!QFileInfo::exists(path))
        return QList<Library>();

    QFile file(path);

    if(!file.open(QIODevice::ReadOnly))
    {
        if(error!=nullptr)
            *error=QStringLiteral("Can not open ")+path;

        return QList<Library>();
    }

    return parseLibraries(QString::fromUtf8(file.readAll()), error);
}


bool PlaylistStorage::save(const QString &baseDir,
                           const QList<PlaylistStorage::Playlist> &playlists,
                           const QList<PlaylistStorage::Library> &libraries,
                           QString *error)
{
    const QString path=QDir(baseDir).absoluteFilePath(QString::fromLatin1(fileName()));

    QFile file(path);

    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if(error!=nullptr)
            *error=QStringLiteral("Can not write ")+path;

        return false;
    }

    file.write(serialize(playlists, libraries).toUtf8());

    return true;
}


QString PlaylistStorage::serialize(const QList<PlaylistStorage::Playlist> &playlists,
                                   const QList<PlaylistStorage::Library> &libraries)
{
    QString data;
    QXmlStreamWriter xml(&data);
    xml.setAutoFormatting(true);

    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("mytetra-playlists"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("1"));

    xml.writeStartElement(QStringLiteral("libraries"));

    for(const Library &library : libraries)
    {
        if(library.name.isEmpty())
            continue;

        xml.writeEmptyElement(QStringLiteral("library"));
        xml.writeAttribute(QStringLiteral("name"), library.name);
        xml.writeAttribute(QStringLiteral("path"), library.path);
    }

    xml.writeEndElement();

    for(const Playlist &playlist : playlists)
    {
        xml.writeStartElement(QStringLiteral("playlist"));
        xml.writeAttribute(QStringLiteral("name"), playlist.name);

        for(const Entry &entry : playlist.entries)
        {
            if(!entry.isValid())
                continue;

            xml.writeEmptyElement(QStringLiteral("entry"));

            if(!entry.library.isEmpty())
                xml.writeAttribute(QStringLiteral("library"), entry.library);

            if(!entry.recordId.isEmpty())
                xml.writeAttribute(QStringLiteral("record"), entry.recordId);

            xml.writeAttribute(QStringLiteral("file"), entry.fileName);

            if(entry.hasRange)
            {
                xml.writeAttribute(QStringLiteral("start"), QString::number(entry.startMs));
                xml.writeAttribute(QStringLiteral("end"), QString::number(entry.endMs));
            }
        }

        xml.writeEndElement();
    }

    xml.writeEndElement();
    xml.writeEndDocument();

    return data;
}


QList<PlaylistStorage::Playlist> PlaylistStorage::parse(const QString &data,
                                                        QString *error)
{
    QList<Playlist> playlists;

    QXmlStreamReader xml(data);

    while(!xml.atEnd() && !xml.hasError())
    {
        const QXmlStreamReader::TokenType token=xml.readNext();

        if(token!=QXmlStreamReader::StartElement)
            continue;

        if(xml.name()==QStringLiteral("playlist"))
        {
            Playlist playlist;
            playlist.name=xml.attributes().value(QStringLiteral("name")).toString();

            while(!xml.atEnd() && !xml.hasError())
            {
                const QXmlStreamReader::TokenType inner=xml.readNext();

                if(inner==QXmlStreamReader::StartElement &&
                   xml.name()==QStringLiteral("entry"))
                {
                    Entry entry;
                    const auto attrs=xml.attributes();
                    entry.library=attrs.value(QStringLiteral("library")).toString();
                    entry.recordId=attrs.value(QStringLiteral("record")).toString();
                    entry.fileName=attrs.value(QStringLiteral("file")).toString();

                    const bool hasStartAttr=attrs.hasAttribute(QStringLiteral("start"));
                    const bool hasEndAttr=attrs.hasAttribute(QStringLiteral("end"));

                    if(hasStartAttr || hasEndAttr)
                    {
                        bool okStart=false;
                        bool okEnd=false;
                        const qint64 start=attrs.value(QStringLiteral("start")).toLongLong(&okStart);
                        const qint64 end=attrs.value(QStringLiteral("end")).toLongLong(&okEnd);

                        // Строгий формат: кривой диапазон дропает запись,
                        // а не молча играет весь файл (иначе лекция на час
                        // вместо отрезка — сюрприз хуже потери)
                        if(!(okStart && okEnd && start>=0 && end>start))
                            continue;

                        entry.hasRange=true;
                        entry.startMs=start;
                        entry.endMs=end;
                    }

                    if(entry.isValid())
                        playlist.entries.append(entry);
                }
                else if(inner==QXmlStreamReader::EndElement &&
                        xml.name()==QStringLiteral("playlist"))
                    break;
            }

            // Пустые плейлисты храним (пользователь создал, но не наполнил)
            playlists.append(playlist);
        }
    }

    if(xml.hasError())
    {
        if(error!=nullptr)
            *error=xml.errorString();

        return QList<Playlist>();
    }

    return playlists;
}


QList<PlaylistStorage::Library> PlaylistStorage::parseLibraries(const QString &data,
                                                               QString *error)
{
    QList<Library> libraries;

    QXmlStreamReader xml(data);

    while(!xml.atEnd() && !xml.hasError())
    {
        if(xml.readNext()!=QXmlStreamReader::StartElement)
            continue;

        if(xml.name()==QStringLiteral("library"))
        {
            Library library;
            library.name=xml.attributes().value(QStringLiteral("name")).toString();
            library.path=xml.attributes().value(QStringLiteral("path")).toString();

            if(!library.name.isEmpty())
                libraries.append(library);
        }
    }

    if(xml.hasError())
    {
        if(error!=nullptr)
            *error=xml.errorString();

        return QList<Library>();
    }

    return libraries;
}


QString PlaylistStorage::resolveEntry(const QString &baseDir, const Entry &entry)
{
    // Корень библиотеки — быстрый путь (проверяется существование:
    // ручная копия могла приехать без файлов)
    if(!entry.library.isEmpty())
    {
        QString error;
        const QList<Library> libraries=loadLibraries(baseDir, &error);

        for(const Library &library : libraries)
        {
            if(library.name!=entry.library || library.path.isEmpty())
                continue;

            const QString candidate=QDir(library.path).absoluteFilePath(entry.fileName);

            if(QFileInfo::exists(candidate) && QFileInfo(candidate).isFile())
                return candidate;
        }
    }

    // Иначе — поиск имени файла по base (ленивый; имена голосовых
    // и аттачей уникальны на практике). Дорого на тысячах файлов,
    // но вызывается раз на позицию при старте игры
    QDirIterator it(baseDir, QStringList() << entry.fileName,
                    QDir::Files, QDirIterator::Subdirectories);

    if(it.hasNext())
        return it.next();

    return QString();
}
