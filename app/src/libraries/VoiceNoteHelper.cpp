#include "VoiceNoteHelper.h"

#include <QDir>
#include <QFileInfo>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextBlock>
#include <QRegularExpression>
#include <QUrl>

static const char *voiceSchemePrefix="voicenote://";
static const char *fileSchemePrefix="file://";
static const char *rangeFragmentPrefix="#t=";

// Аудио-расширения для file://-ссылок (регистр не важен)
static const char *audioExtensions[]={
    "opus", "mp3", "ogg", "oga", "wav", "m4a", "flac", nullptr
};

// Видео-расширения: движок играет только звуковую дорожку
// (видеовиджет — отдельным заходом), в списках помечается значком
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

    if(fragPos<0)
        return range;

    const QString body=href.mid(fragPos+static_cast<int>(sizeof("#t=")-1));
    const int commaPos=body.indexOf(QLatin1Char(','));

    if(commaPos<0)
        return range;

    bool okStart=false;
    bool okEnd=false;
    const qint64 startMs=body.left(commaPos).toLongLong(&okStart);
    const qint64 endMs=body.mid(commaPos+1).toLongLong(&okEnd);

    // Хвост после end игнорируется? Нет: строго, иначе тихие ошибки.
    // toLongLong и так не ест мусор (ok=false), этого достаточно
    if(!okStart || !okEnd || startMs<0 || endMs<=startMs)
        return range;

    range.has=true;
    range.startMs=startMs;
    range.endMs=endMs;

    return range;
}


QString VoiceNoteHelper::stripRange(const QString &href)
{
    const int fragPos=href.indexOf(QString::fromLatin1(rangeFragmentPrefix));

    if(fragPos<0)
        return href;

    return href.left(fragPos);
}


QString VoiceNoteHelper::makeRangeHref(const QString &baseHref,
                                       qint64 startMs, qint64 endMs)
{
    const QString base=stripRange(baseHref);

    if(base.isEmpty() || startMs<0 || endMs<=startMs)
        return base;

    return base+QString::fromLatin1(rangeFragmentPrefix)+
           QString::number(startMs)+QStringLiteral(",")+QString::number(endMs);
}


QString VoiceNoteHelper::linkTextRange(qint64 startMs, qint64 endMs)
{
    return QStringLiteral("[voice ")+formatDuration(startMs)+
           QStringLiteral("-")+formatDuration(endMs)+QStringLiteral("]");
}


bool VoiceNoteHelper::isAudioFileHref(const QString &href)
{
    if(!href.startsWith(QString::fromLatin1(fileSchemePrefix)))
        return false;

    const QString path=stripRange(href).mid(static_cast<int>(sizeof("file://")-1));
    const int dotPos=path.lastIndexOf(QLatin1Char('.'));

    if(dotPos<0)
        return false;

    const QString ext=path.mid(dotPos+1).toLower();

    for(int i=0; audioExtensions[i]!=nullptr; ++i)
        if(ext==QString::fromLatin1(audioExtensions[i]))
            return true;

    return false;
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

    const QString fileName=fileNameFromHref(href);

    if(fileName.isEmpty() || workDir.isEmpty())
        return QString();

    return QDir(workDir).absoluteFilePath(fileName);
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
