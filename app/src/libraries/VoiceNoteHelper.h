#ifndef _VOICENOTEHELPER_H_
#define _VOICENOTEHELPER_H_

#include <QString>
#include <QTextFormat>
#include <QTextCharFormat>

class QTextDocument;
class QWidget;

// Общее для голосовых заметок: формат ссылки в тексте,
// запись живет файлом в каталоге записи (как картинки),
// клик по ссылке открывает плеер. Новые записи вставляются
// инлайн-баблом, в файле хранится та же ссылка voicenote://

class VoiceNoteHelper
{
public:

    // Ссылка вида "voicenote://voice-20261015-003000.opus"
    static QString makeHref(const QString &fileName);

    // Это голосовая ссылка (а не обычная)
    static bool isVoiceHref(const QString &href);

    // --- Отрезки (feat/274): ссылка вида
    // "voicenote://lecture.opus#t=120000,300000" играет только отрезок
    // [startMs, endMs) в миллисекундах. Старые клиенты игнорируют
    // фрагмент и играют весь файл: формат обратно совместим.
    // file://-ссылки на аудио с #t= тоже играют инлайн, если файл
    // есть локально (ручной перенос данных без синка): синкать
    // абсолютные пути смысла нет, но и бросать их нельзя.
    // --- Хэш (feat/278): "#t=start,end&h=hex" или голый "#h=hex".
    // h — префикс SHA-256 байтов файла (пишем 16 hex). Несовпадение
    // при открытии — предупреждение с выбором, не блок. Хэш без
    // диапазона старые клиенты переживают без потерь (играют целиком)
    struct Range
    {
        bool has=false;
        qint64 startMs=0;
        qint64 endMs=0;
        QString audioHash;
    };

    // Диапазон и хэш из ссылки. has=false если #t= нет или он битый
    // (start<0, end<=start); audioHash пуст если #h=/&h= нет или бит.
    // Битый h роняет только проверку, не диапазон. Миллисекунды,
    // точность — как у плееров
    static Range rangeFromHref(const QString &href);

    // Ссылка без фрагмента (#t=... и #h=...): для резолва файла
    // и сравнений. Режется по первому '#': фрагмент в имя не входит
    static QString stripRange(const QString &href);

    // Базовая ссылка + диапазон + опционально хэш. Невалидный
    // диапазон — без фрагмента; битый хэш — без хэша
    static QString makeRangeHref(const QString &baseHref,
                                 qint64 startMs, qint64 endMs,
                                 const QString &audioHash=QString());

    // Канон h: 8..64 hex в нижнем регистре, иначе пусто
    static QString canonAudioHash(const QString &raw);

    // SHA-256 файла, первые 16 hex в нижнем регистре (для h=...).
    // Пусто если файл не читается
    static QString fileHashShort16(const QString &filePath);

    // Проверка h из ссылки против файла: пустой expected или
    // нечитаемый файл — true без вопросов (отсутствие файла —
    // забота вызывающего кода, там уже есть "not found").
    // Несовпадение — QMessageBox с выбором (Играть/Отмена),
    // true — играть. Тихих решений нет
    static bool confirmAudioHash(const QString &filePath,
                                 const QString &expectedHash,
                                 QWidget *parent);

    // Базовая ссылка + голый хэш оригинала (#h=...). Невалидный
    // хэш — без фрагмента. Целые файлы тоже несут h: проверка
    // работает и без диапазона, старые клиенты играют целиком
    static QString makeHashHref(const QString &baseHref,
                                const QString &audioHash);

    // Текст ссылки для отрезка: "[voice 2:00-5:00]"
    static QString linkTextRange(qint64 startMs, qint64 endMs);

    // file://-ссылка на аудио или видео (расширение из списков,
    // видео — по звуковой дорожке, feat/313)
    static bool isAudioFileHref(const QString &href);

    // attach://-ссылка на аудио или видео (вложение записи, feat/310):
    // то же подменю что у file://-аудио (отрезок + расшифровка)
    static bool isAttachAudioHref(const QString &href);

    // Внутреннее имя аттача из метки (без фрагмента),
    // пусто если ссылка не attach://
    static QString attachFileNameFromHref(const QString &href);

    // Играется инлайн-баблом: голосовая любая или file://-аудио/видео
    // с валидным диапазоном. Голосовая без диапазона — как раньше,
    // file:// без диапазона — внешне, без изменений
    static bool isBubbleHref(const QString &href);

    // Локальный путь file://-ссылки (без фрагмента), пусто если не file://
    static QString localPathFromHref(const QString &href);

    // Имена аудиофайлов в каталоге (voicenote + аттачи): для выбора
    // файла отрезка. Пусто если каталога нет
    static QStringList audioFileNames(const QString &workDir);

    // Маски аудиофайлов для диалогов и библиотеки ("*.opus", ...)
    static QStringList audioFileFilters(void);

    // Видео по расширению: движок играет звуковую дорожку
    // (видеовиджет — отдельным заходом), в списках помечается значком
    static bool isVideoFileName(const QString &fileName);

    // Имя файла из ссылки, пусто если ссылка не голосовая.
    // Фрагмент #t=... отрезается: иначе файл не найдется
    static QString fileNameFromHref(const QString &href);

    // Абсолютный путь файла: каталог записи + имя из ссылки
    // (voicenote:// и attach://) или локальный путь (file://).
    // Пусто если ссылка не играется инлайн. Абсолютный чтобы смена
    // рабочего каталога процесса ничего не ломала
    static QString resolveFilePath(const QString &workDir, const QString &href);

    // Длительность мс в "m:ss"
    static QString formatDuration(qint64 ms);

    // Длительность "m:ss" в мс, -1 если не разобрать
    static qint64 parseDuration(const QString &text);

    // Текст ссылки для вставки: "[voice 0:07]"
    static QString linkText(qint64 durationMs);

    // --- Инлайн-бабл ---

    // Тип текстового объекта бабла, свойства его формата
    enum
    {
        BubbleObjectType=QTextFormat::UserObject+1,
        BubblePropHref=QTextFormat::UserProperty+1,
        BubblePropDurationMs=QTextFormat::UserProperty+2,
        BubblePropFileName=QTextFormat::UserProperty+3
    };

    // Формат символа бабла: тип плюс свойства
    static QTextCharFormat bubbleCharFormat(const QString &href,
                                            qint64 durationMs,
                                            const QString &fileName);

    // Это формат бабла (а не обычный текст или картинка)
    static bool isBubbleFormat(const QTextCharFormat &format);

    // Формат словарю не отдаем: бабл целиком и текст голосовой
    // или внешней аудио-ссылки (имя файла — не слово). Иначе правый
    // клик по "subsea.mp3" дает однобуквенные подсказки и "В словарь",
    // а замена подсказки убила бы аудио-объект
    static bool isSpellSkippedFormat(const QTextCharFormat &format);

    // Ссылка бабла в позиции документа, пусто если там не бабл.
    // Проверяются символ под позицией и слева от нее
    static QString bubbleHrefAt(QTextDocument *doc, int pos);

    // Заменить голосовые ссылки документа баблами, вернет их число.
    // Без edit-блоков: вызыватель решает про undo сам
    static int materializeVoiceLinks(QTextDocument *doc);

    // Заменить баблы документа ссылками [voice], вернет их число.
    // Без edit-блоков: вызыватель решает про undo сам
    static int dematerializeBubbles(QTextDocument *doc);

    // Имя MIME для переноса голосовых между заметками
    static const char *voiceMimeTypeName(void);

    // Есть ли голосовые ссылки в документе
    static bool hasVoiceLinks(QTextDocument *doc);
};

#endif /* _VOICENOTEHELPER_H_ */
