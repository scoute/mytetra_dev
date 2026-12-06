#ifndef _PLAYLISTSTORAGE_H_
#define _PLAYLISTSTORAGE_H_

#include <QString>
#include <QList>

// Плейлисты аудио-отрезков (feat/275): отдельное хранилище,
// НЕ заметка. Формат — base/playlists.xml, рядом с mytetra.xml:
// путешествует с ручной копией базы, протоколом синка не возится
// (v1: только локально + ручной перенос; синк — позже при нужде).
// Запись ссылается парой (recordId, file) — на любом стенде
// с той же базой отрезок резолвится, абсолютных путей нет
class PlaylistStorage
{
public:

    // Одна позиция: файл целиком (hasRange=false) или отрезок.
    // Файл резолвится так: library (именованный корень медиатеки) ->
    // recordId (каталог записи) -> поиск по base. Абсолютных путей
    // в записях нет: ручная копия базы едет целиком, корни
    // привязываются на каждом устройстве отдельно
    struct Entry
    {
        QString library;
        QString recordId;
        QString fileName;
        bool hasRange=false;
        qint64 startMs=0;
        qint64 endMs=0;

        bool isValid(void) const
        {
            if(fileName.isEmpty())
                return false;

            return !hasRange || (startMs>=0 && endMs>startMs);
        }
    };

    // Именованный корень медиатеки: имя едет в записях, путь —
    // per-device (привязка кнопкой, несуществующий подсвечивается).
    // Папка с 1000+ файлов НЕ импортируется в заметки: синк её
    // не видит, длительности — только лениво для видимых строк
    struct Library
    {
        QString name;
        QString path;
    };

    struct Playlist
    {
        QString name;
        QList<Entry> entries;
    };

    static const char *fileName(void);

    // Весь файл: чтение/запись. Нет файла — пусто, не ошибка.
    // Битый файл — пусто + текст причины в error.
    // Корни библиотек — отдельным списком (см. libraries())
    static QList<Playlist> load(const QString &baseDir, QString *error=nullptr);
    static bool save(const QString &baseDir, const QList<Playlist> &playlists,
                     const QList<Library> &libraries,
                     QString *error=nullptr);
    static QList<Library> loadLibraries(const QString &baseDir, QString *error=nullptr);

    // Чистая сериализация (тесты + будущий синк): строка <-> данные
    static QString serialize(const QList<Playlist> &playlists,
                             const QList<Library> &libraries=QList<Library>());
    static QList<Playlist> parse(const QString &data, QString *error=nullptr);
    static QList<Library> parseLibraries(const QString &data, QString *error=nullptr);

    // Резолв записи в абсолютный путь. Порядок: корень библиотеки
    // (library+file, только существующий путь), иначе поиск fileName
    // по base (ленивый, с кэшем процесса). Пусто если файл не найден
    static QString resolveEntry(const QString &baseDir, const Entry &entry);
};

#endif /* _PLAYLISTSTORAGE_H_ */
