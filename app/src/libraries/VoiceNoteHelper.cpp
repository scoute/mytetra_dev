#include "VoiceNoteHelper.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextBlock>
#include <QRegularExpression>
#include <QUrl>

static const char *voiceSchemePrefix="voicenote://";
static const char *fileSchemePrefix="file://";
static const char *rangeFragmentPrefix="#t=";
static const char *hashFragmentPrefix="#h=";

// Аудио-расширения для file://-ссылок (регистр не важен)
static const char *audioExtensions[]={
    "opus", "mp3", "ogg", "oga", "wav", "m4a", "flac", nullptr
};

// Видео-расширения: движок играет только звуковую дорожку
// (видеовиджет — отдельным заходом), в списках помечается значком.
// Для отрезка/расшифровки видео идет той же дорожкой что аудио:
// оба движка (ffmpeg -> wav) демux'ят контейнер сами (feat/313)
static const char *videoExtensions[]={
    "mp4", "mkv", "avi", "mov", "webm", nullptr
};

// MIME для переноса голосовых между заметками: пары строк
// "ссылка \n абсолютный путь файла". По нему вставка в другую
// заметку копирует файл в ее каталог
static const char *voiceMimeType="application/x-mytetra-voice";


QString VoiceNoteHelper::makeHref(const QString &fileName)
{
    return QString::fromLatin1(voiceSchemePrefix)+fileName;
}


bool VoiceNoteHelper::isVoiceHref(const QString &href)
{
    return href.startsWith(QString::fromLatin1(voiceSchemePrefix));
}


QString VoiceNoteHelper::fileNameFromHref(const QString &href)
{
    if(href.startsWith(QString::fromLatin1(voiceSchemePrefix)))
    {
        const QString rest=href.mid(static_cast<int>(sizeof("voicenote://")-1));

        // Фрагмент диапазона в имя файла не входит
        const int hashPos=rest.indexOf(QLatin1Char('#'));

        if(hashPos>=0)
            return rest.left(hashPos);

        return rest;
    }

    return QString();
}


VoiceNoteHelper::Range VoiceNoteHelper::rangeFromHref(const QString &href)
{
    Range range;

    const int fragPos=href.indexOf(QString::fromLatin1(rangeFragmentPrefix));

    // Диапазона нет — может быть голый хэш целиком (#h=...):
    // старые клиенты его переживают без потерь (играют целиком)
    if(fragPos<0)
    {
        const int hashPos=href.indexOf(QString::fromLatin1(hashFragmentPrefix));

        if(hashPos<0)
            return range;

        range.audioHash=canonAudioHash(href.mid(hashPos+static_cast<int>(sizeof("#h=")-1)));

        return range;
    }

    const QString body=href.mid(fragPos+static_cast<int>(sizeof("#t=")-1));

    // Хвост после end отрезается по '&': там едет &h=hex, и он
    // не должен ронять диапазон (feat/278; раньше мусор в end
    // убивал весь фрагмент — теперь грамматика шире строгости)
    const QString rangePart=body.section(QLatin1Char('&'), 0, 0);
    const int commaPos=rangePart.indexOf(QLatin1Char(','));

    if(commaPos>=0)
    {
        bool okStart=false;
        bool okEnd=false;
        const qint64 startMs=rangePart.left(commaPos).toLongLong(&okStart);
        const qint64 endMs=rangePart.mid(commaPos+1).toLongLong(&okEnd);

        if(okStart && okEnd && startMs>=0 && endMs>startMs)
        {
            range.has=true;
            range.startMs=startMs;
            range.endMs=endMs;
        }
    }

    // Хэш из &h=... после диапазона. Битый h роняет только
    // проверку, не диапазон: хэш — советчик, диапазон — игра
    const QString extra=body.section(QLatin1Char('&'), 1);

    if(extra.startsWith(QStringLiteral("h=")))
        range.audioHash=canonAudioHash(extra.mid(2));

    return range;
}


QString VoiceNoteHelper::canonAudioHash(const QString &raw)
{
    const QString hex=raw.toLower();
    const int len=hex.length();

    if(len<8 || len>64)
        return QString();

    for(int i=0; i<len; ++i)
    {
        const QChar c=hex.at(i);

        if(!((c>=QLatin1Char('0') && c<=QLatin1Char('9')) ||
             (c>=QLatin1Char('a') && c<=QLatin1Char('f'))))
            return QString();
    }

    return hex;
}


QString VoiceNoteHelper::fileHashShort16(const QString &filePath)
{
    QFile file(filePath);

    if(!file.open(QIODevice::ReadOnly))
        return QString();

    QCryptographicHash hasher(QCryptographicHash::Sha256);
    char buf[64*1024];
    qint64 n=0;

    while((n=file.read(buf, sizeof(buf)))>0)
        hasher.addData(buf, static_cast<int>(n));

    return QString::fromLatin1(hasher.result().toHex().left(16));
}


bool VoiceNoteHelper::confirmAudioHash(const QString &filePath,
                                       const QString &expectedHash,
                                       QWidget *parent)
{
    if(expectedHash.isEmpty())
        return true;

    const QString actual=fileHashShort16(filePath);

    // Файл не читается — это забота вызывающего кода (там уже
    // есть "not found"): проверка не она, пропускаем
    if(actual.isEmpty())
        return true;

    if(QString::compare(actual, expectedHash, Qt::CaseInsensitive)==0)
        return true;

    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QCoreApplication::translate("VoiceNoteHelper", "File differs from the original"));
    box.setText(QCoreApplication::translate("VoiceNoteHelper", "The audio file does not match the recording hash from the link. It may have been replaced or re-encoded.")+
                QStringLiteral("\n\n")+filePath+
                QStringLiteral("\n")+QCoreApplication::translate("VoiceNoteHelper", "File hash: %1, expected: %2").arg(actual, expectedHash));
    QPushButton *playButton=box.addButton(QCoreApplication::translate("VoiceNoteHelper", "Play anyway"),
                                          QMessageBox::AcceptRole);
    box.addButton(QCoreApplication::translate("VoiceNoteHelper", "Cancel"),
                  QMessageBox::RejectRole);
    box.setDefaultButton(playButton);
    box.exec();

    return box.clickedButton()==playButton;
}


QString VoiceNoteHelper::stripRange(const QString &href)
{
    // Режется по первому '#': ни #t=, ни #h= в имя не входят.
    // Раньше резался только #t=, и #h= протекал в путь/имя
    const int fragPos=href.indexOf(QLatin1Char('#'));

    if(fragPos<0)
        return href;

    return href.left(fragPos);
}


QString VoiceNoteHelper::makeRangeHref(const QString &baseHref,
                                       qint64 startMs, qint64 endMs,
                                       const QString &audioHash)
{
    const QString base=stripRange(baseHref);

    if(base.isEmpty() || startMs<0 || endMs<=startMs)
        return base;

    QString result=base+QString::fromLatin1(rangeFragmentPrefix)+
                   QString::number(startMs)+QStringLiteral(",")+QString::number(endMs);

    const QString hash=canonAudioHash(audioHash);

    if(!hash.isEmpty())
        result+=QStringLiteral("&h=")+hash;

    return result;
}


QString VoiceNoteHelper::makeHashHref(const QString &baseHref,
                                        const QString &audioHash)
{
    const QString base=stripRange(baseHref);
    const QString hash=canonAudioHash(audioHash);

    if(base.isEmpty() || hash.isEmpty())
        return base;

    return base+QString::fromLatin1(hashFragmentPrefix)+hash;
}


QString VoiceNoteHelper::linkTextRange(qint64 startMs, qint64 endMs)
{
    return QStringLiteral("[voice ")+formatDuration(startMs)+
           QStringLiteral("-")+formatDuration(endMs)+QStringLiteral("]");
}


// Расширение (уже в нижнем регистре) в аудио-списке.
// Общая для file:// и attach:// (feat/310)
static bool extensionIsAudio(const QString &extLower)
{
    for(int i=0; audioExtensions[i]!=nullptr; ++i)
        if(extLower==QString::fromLatin1(audioExtensions[i]))
            return true;

    return false;
}


// Видео со звуковой дорожкой транскрибируется той же дорожкой
// что аудио (ffmpeg внутри обоих движков demux'ит сам, feat/313)
static bool extensionIsTranscribable(const QString &extLower)
{
    if(extensionIsAudio(extLower))
        return true;

    for(int i=0; videoExtensions[i]!=nullptr; ++i)
        if(extLower==QString::fromLatin1(videoExtensions[i]))
            return true;

    return false;
}


bool VoiceNoteHelper::isAudioFileHref(const QString &href)
{
    if(!href.startsWith(QString::fromLatin1(fileSchemePrefix)))
        return false;

    const QString path=stripRange(href).mid(static_cast<int>(sizeof("file://")-1));
    const int dotPos=path.lastIndexOf(QLatin1Char('.'));

    if(dotPos<0)
        return false;

    // Видео тоже: транскрипция идет по звуковой дорожке (feat/313)
    return extensionIsTranscribable(path.mid(dotPos+1).toLower());
}


// attach://-вложение с аудио-расширением (feat/310): внутренний
// формат тот же что у метки аттача (attach:// + имя на диске).
// Видео тоже (feat/313): расшифровка идет по звуковой дорожке
bool VoiceNoteHelper::isAttachAudioHref(const QString &href)
{
    if(!href.startsWith(QStringLiteral("attach://")))
        return false;

    const QString inner=attachFileNameFromHref(href);
    const int dotPos=inner.lastIndexOf(QLatin1Char('.'));

    if(dotPos<0)
        return false;

    return extensionIsTranscribable(inner.mid(dotPos+1).toLower());
}


QString VoiceNoteHelper::attachFileNameFromHref(const QString &href)
{
    if(!href.startsWith(QStringLiteral("attach://")))
        return QString();

    return stripRange(href).mid(static_cast<int>(sizeof("attach://")-1));
}


bool VoiceNoteHelper::isBubbleHref(const QString &href)
{
    if(isVoiceHref(href))
        return true;

    // file://-аудио материализуется в бабл только с диапазоном:
    // без #t= поведение старое (внешний плеер), без изменений
    if(isAudioFileHref(href))
        return rangeFromHref(href).has;

    return false;
}


QString VoiceNoteHelper::localPathFromHref(const QString &href)
{
    if(!href.startsWith(QString::fromLatin1(fileSchemePrefix)))
        return QString();

    const QUrl url(stripRange(href));

    if(!url.isValid() || !url.isLocalFile())
        return QString();

    return url.toLocalFile();
}


QStringList VoiceNoteHelper::audioFileNames(const QString &workDir)
{
    if(workDir.isEmpty())
        return QStringList();

    const QFileInfoList entries=QDir(workDir).entryInfoList(audioFileFilters(), QDir::Files, QDir::Name);

    QStringList names;

    for(const QFileInfo &entry : entries)
        names << entry.fileName();

    return names;
}


QStringList VoiceNoteHelper::audioFileFilters(void)
{
    QStringList filters;

    for(int i=0; audioExtensions[i]!=nullptr; ++i)
        filters << QStringLiteral("*.")+QString::fromLatin1(audioExtensions[i]);

    return filters;
}


bool VoiceNoteHelper::isVideoFileName(const QString &fileName)
{
    const int dotPos=fileName.lastIndexOf(QLatin1Char('.'));

    if(dotPos<0)
        return false;

    const QString ext=fileName.mid(dotPos+1).toLower();

    for(int i=0; videoExtensions[i]!=nullptr; ++i)
        if(ext==QString::fromLatin1(videoExtensions[i]))
            return true;

    return false;
}


QString VoiceNoteHelper::formatDuration(qint64 ms)
{
    if(ms<0)
        ms=0;

    const qint64 totalSeconds=ms/1000;

    return QString::number(totalSeconds/60)+QStringLiteral(":")+
           QString::number(totalSeconds%60).rightJustified(2, QLatin1Char('0'));
}


QString VoiceNoteHelper::linkText(qint64 durationMs)
{
    return QStringLiteral("[voice ")+formatDuration(durationMs)+QStringLiteral("]");
}


qint64 VoiceNoteHelper::parseDuration(const QString &text)
{
    // Обратное к linkText: "[voice 2:05]" или "2:05" в мс
    static const QRegularExpression pattern(QStringLiteral("(\\d+):(\\d\\d)"));
    const QRegularExpressionMatch match=pattern.match(text);

    if(!match.hasMatch())
        return -1;

    return (match.captured(1).toLongLong()*60+match.captured(2).toLongLong())*1000;
}


QString VoiceNoteHelper::resolveFilePath(const QString &workDir, const QString &href)
{
    // file:// резолвится локальным путем (ручной перенос данных),
    // voicenote:// — каталогом записи
    if(href.startsWith(QString::fromLatin1(fileSchemePrefix)))
        return localPathFromHref(href);

    // attach:// — вложение в каталоге записи (feat/310):
    // внутреннее имя лежит рядом с text.html. Имя из href может
    // содержать "../" (чужая/синкнутая заметка): результат обязан
    // остаться внутри каталога записи (fix/398)
    if(href.startsWith(QStringLiteral("attach://")))
    {
        const QString inner=attachFileNameFromHref(href);

        if(inner.isEmpty() || workDir.isEmpty())
            return QString();

        const QString candidate=QDir::cleanPath(QDir(workDir).absoluteFilePath(inner));
        const QString cleanWork=QDir::cleanPath(QDir(workDir).absolutePath());

        if(!candidate.startsWith(cleanWork+QLatin1Char('/')))
            return QString();

        return candidate;
    }

    const QString fileName=fileNameFromHref(href);

    if(fileName.isEmpty() || workDir.isEmpty())
        return QString();

    {
        const QString candidate=QDir::cleanPath(QDir(workDir).absoluteFilePath(fileName));
        const QString cleanWork=QDir::cleanPath(QDir(workDir).absolutePath());

        if(!candidate.startsWith(cleanWork+QLatin1Char('/')))
            return QString();

        return candidate;
    }
}


QTextCharFormat VoiceNoteHelper::bubbleCharFormat(const QString &href,
                                                 qint64 durationMs,
                                                 const QString &fileName)
{
    QTextCharFormat format;
    format.setObjectType(BubbleObjectType);
    format.setProperty(BubblePropHref, href);
    format.setProperty(BubblePropDurationMs, durationMs);
    format.setProperty(BubblePropFileName, fileName);

    return format;
}


bool VoiceNoteHelper::isBubbleFormat(const QTextCharFormat &format)
{
    return format.objectType()==BubbleObjectType;
}


bool VoiceNoteHelper::isSpellSkippedFormat(const QTextCharFormat &format)
{
    if(isBubbleFormat(format))
        return true;

    if(!format.isAnchor())
        return false;

    const QString href=format.anchorHref();

    return isVoiceHref(href) || isAudioFileHref(href);
}


QString VoiceNoteHelper::bubbleHrefAt(QTextDocument *doc, int pos)
{
    if(doc==nullptr)
        return QString();

    // Формат смотрится на символе слева от курсора: принадлежность
    // символа i проверяется с позиции i+1. Смотрятся позиция клика
    // и сосед слева: курсор встает с любой стороны бабла
    const int count=doc->characterCount();

    for(int index=0; index<2; ++index)
    {
        const int checkPos=(index==0) ? pos : pos-1;

        if(checkPos<0 || checkPos>=count-1)
            continue;

        QTextCursor cursor(doc);
        cursor.setPosition(checkPos+1);

        const QTextCharFormat format=cursor.charFormat();

        if(isBubbleFormat(format))
            return format.property(BubblePropHref).toString();
    }

    return QString();
}


const char *VoiceNoteHelper::voiceMimeTypeName(void)
{
    return voiceMimeType;
}


bool VoiceNoteHelper::hasVoiceLinks(QTextDocument *doc)
{
    if(doc==nullptr)
        return false;

    for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
        for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment fragment=it.fragment();

            if(fragment.isValid() && isBubbleHref(fragment.charFormat().anchorHref()))
                return true;
        }

    return false;
}


int VoiceNoteHelper::materializeVoiceLinks(QTextDocument *doc)
{
    if(doc==nullptr)
        return 0;

    struct VoiceLinkRange
    {
        int start;
        int end;
        QString href;
        QString text;
    };

    QList<VoiceLinkRange> ranges;

    // Собираются все голосовые ссылки: идущие подряд фрагменты
    // с одним href склеиваются в один диапазон
    for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
        for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment fragment=it.fragment();

            if(!fragment.isValid())
                continue;

            const QString href=fragment.charFormat().anchorHref();

            if(!isBubbleHref(href))
                continue;

            const int start=fragment.position();
            const int end=start+fragment.length();

            if(!ranges.isEmpty() && ranges.last().href==href && ranges.last().end==start)
            {
                ranges.last().end=end;
                ranges.last().text+=fragment.text();
            }
            else
                ranges.append({start, end, href, fragment.text()});
        }

    if(ranges.isEmpty())
        return 0;

    // Замена с конца чтобы позиции не съезжали
    QTextCursor cursor(doc);

    for(int i=ranges.size()-1; i>=0; --i)
    {
        const VoiceLinkRange range=ranges.at(i);
        const Range playRange=rangeFromHref(range.href);

        // file://: имя из локального пути, иначе из voicenote://-ссылки
        QString fileName=fileNameFromHref(range.href);

        if(fileName.isEmpty())
            fileName=QFileInfo(localPathFromHref(range.href)).fileName();

        // Отрезок: длительность бабла — длина отрезка (по ней едет
        // прогресс и полоса), иначе длительность из текста ссылки
        qint64 durationMs=playRange.has ? (playRange.endMs-playRange.startMs)
                                        : parseDuration(range.text);

        if(durationMs<0)
            durationMs=0;

        cursor.setPosition(range.start);
        cursor.setPosition(range.end, QTextCursor::KeepAnchor);
        cursor.insertText(QString(QChar::ObjectReplacementCharacter),
                          bubbleCharFormat(range.href, durationMs, fileName));
    }

    return ranges.size();
}


int VoiceNoteHelper::dematerializeBubbles(QTextDocument *doc)
{
    if(doc==nullptr)
        return 0;

    struct BubbleRange
    {
        int pos;
        QString href;
        qint64 durationMs;
    };

    QList<BubbleRange> ranges;

    for(QTextBlock block=doc->firstBlock(); block.isValid(); block=block.next())
        for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment fragment=it.fragment();

            if(!fragment.isValid())
                continue;

            const QTextCharFormat format=fragment.charFormat();

            if(!isBubbleFormat(format))
                continue;

            ranges.append({fragment.position(),
                           format.property(BubblePropHref).toString(),
                           format.property(BubblePropDurationMs).toLongLong()});
        }

    if(ranges.isEmpty())
        return 0;

    QTextCursor cursor(doc);

    for(int i=ranges.size()-1; i>=0; --i)
    {
        const BubbleRange range=ranges.at(i);
        const Range playRange=rangeFromHref(range.href);

        // Отрезок хранится текстом "[voice 2:00-5:00]", иначе как раньше
        const QString text=playRange.has ? linkTextRange(playRange.startMs, playRange.endMs)
                                         : linkText(range.durationMs);

        cursor.setPosition(range.pos);
        cursor.setPosition(range.pos+1, QTextCursor::KeepAnchor);
        cursor.insertHtml(QStringLiteral("<a href=\"")+range.href.toHtmlEscaped()+
                          QStringLiteral("\">")+text.toHtmlEscaped()+
                          QStringLiteral("</a>"));
    }

    return ranges.size();
}
