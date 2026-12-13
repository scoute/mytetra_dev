// Расшифровки голосовых (feat/281): чистые правила форматирования.
// Контекст tr — "VoiceTranscript" (переводы добавляются в ru.ts руками).

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include "libraries/VoiceTranscript.h"
#include "libraries/VoiceNoteHelper.h"


VoiceTranscript::PlaceDecision VoiceTranscript::decidePlace(qint64 durationMs, int textLength)
{
    // Длинный текст спрашивает даже без известной длительности:
    // молча вставлять простыню в текст заметки нельзя
    if(textLength>INLINE_TEXT_LIMIT)
        return PlaceAsk;

    if(durationMs>=0 && durationMs>=ASK_THRESHOLD_MS)
        return PlaceAsk;

    return PlaceInline;
}


QString VoiceTranscript::fullText(const QList<VoiceTranscriptSegment> &segments)
{
    QStringList parts;

    for(const VoiceTranscriptSegment &seg : segments)
    {
        const QString text=seg.text.trimmed();

        if(!text.isEmpty())
            parts << text;
    }

    return parts.join(QStringLiteral(" "));
}


QString VoiceTranscript::transcriptFileName(const QString &audioFileName)
{
    // Точка только разделитель расширения: song.mp3 -> song.transcript.txt.
    // Без точки — просто суффикс (таких аудио не бывает, но правило общее)
    const int dotPos=audioFileName.lastIndexOf(QLatin1Char('.'));

    if(dotPos<=0)
        return audioFileName+QStringLiteral(".transcript.txt");

    return audioFileName.left(dotPos)+QStringLiteral(".transcript.txt");
}


bool VoiceTranscript::isTranscriptFileName(const QString &fileName)
{
    return fileName.endsWith(QStringLiteral(".transcript.txt"), Qt::CaseInsensitive);
}


QString VoiceTranscript::formatRange(qint64 startMs, qint64 endMs)
{
    // Тот же m:ss, что VoiceNoteHelper::formatDuration: TOC и заголовки
    // читаются одинаково с баблами
    return VoiceNoteHelper::formatDuration(startMs)+
           QStringLiteral("–")+
           VoiceNoteHelper::formatDuration(endMs);
}


QString VoiceTranscript::inlineHtml(const QString &audioFileName,
                                    const QList<VoiceTranscriptSegment> &segments,
                                    bool withLabels)
{
    // Маркер тем же префиксом "[аудио: файл", что в пробе:
    // повторный chunk видит вшитую расшифровку и не дублирует
    // её из transcripts.sqlite
    QString html=QString::fromUtf8("<p>[аудио: ")+audioFileName.toHtmlEscaped()+
                 QCoreApplication::translate("VoiceTranscript", " — transcript]")+
                 QStringLiteral("</p>");

    for(const VoiceTranscriptSegment &seg : segments)
    {
        const QString text=seg.text.trimmed();

        if(text.isEmpty())
            continue;

        QString head=text.toHtmlEscaped();
        head.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));

        // Метки — навигация, без них абзац голым текстом
        if(withLabels && seg.startMs>=0 && seg.endMs>seg.startMs)
            html+=QStringLiteral("<p>[")+formatRange(seg.startMs, seg.endMs)+
                  QStringLiteral("]<br/>")+head+QStringLiteral("</p>");
        else
            html+=QStringLiteral("<p>")+head+QStringLiteral("</p>");
    }

    return html;
}


QString VoiceTranscript::stubHtml(const QString &baseHref,
                                  const QString &audioFileName,
                                  const QString &transcriptFile,
                                  const QList<VoiceTranscriptSegment> &segments,
                                  bool withLabels)
{
    // Заглушка: строка-маркер (тот же префикс "[аудио: файл" для
    // антидубля в пробе), превью и TOC якорями на диапазоны
    QString html=QString::fromUtf8("<p>[аудио: ")+audioFileName.toHtmlEscaped()+
                 QCoreApplication::translate("VoiceTranscript", " — transcript in attachment: ")+
                 transcriptFile.toHtmlEscaped()+QStringLiteral("]</p>");

    const QString full=fullText(segments);

    if(!full.isEmpty())
    {
        QString preview=full.left(STUB_PREVIEW_LEN).trimmed().toHtmlEscaped();
        preview.replace(QLatin1Char('\n'), QStringLiteral(" "));
        html+=QStringLiteral("<p>")+preview;

        if(full.length()>STUB_PREVIEW_LEN)
            html+=QStringLiteral(" …");

        html+=QStringLiteral("</p>");
    }

    // TOC: якорь на диапазон + первые слова сегмента.
    // Ссылка строится тем же makeRangeHref, что отрезки (feat/274),
    // но от исходной ссылки (feat/314): voicenote/file/attach —
    // клик мотает плеер того файла, что расшифровывался. Хэша нет —
    // проверка подлинности тут лишняя.
    // Без меток списка нет: голые лиды без диапазонов — мусор
    if(!withLabels)
        return html;

    // Страховка от диапазона на входе: вызывающий уже режет,
    // двойной фрагмент якорю не нужен
    const QString base=VoiceNoteHelper::stripRange(baseHref);

    for(const VoiceTranscriptSegment &seg : segments)
    {
        // Без времени или без текста якорь бесполезен: время некуда
        // мотать, а пустой лид засоряет TOC
        if(seg.startMs<0 || seg.endMs<=seg.startMs || seg.text.trimmed().isEmpty())
            continue;

        const QString rangeHref=VoiceNoteHelper::makeRangeHref(base,
                                                              seg.startMs,
                                                              seg.endMs,
                                                              QString());
        QString lead=seg.text.trimmed().left(60).toHtmlEscaped();
        lead.replace(QLatin1Char('\n'), QStringLiteral(" "));

        html+=QStringLiteral("<p><a href=\"")+rangeHref.toHtmlEscaped()+
              QStringLiteral("\">")+formatRange(seg.startMs, seg.endMs)+
              QStringLiteral("</a> ")+lead+QStringLiteral("</p>");
    }

    return html;
}


QString VoiceTranscript::attachmentText(const QString &audioFileName,
                                        const QString &engine,
                                        const QList<VoiceTranscriptSegment> &segments,
                                        bool withLabels)
{
    // Шапка машиночитаемая одной строкой: парсинг в пробе не нужен
    // (проба читает файл целиком), но движок и файл видны глазами
    QString text=QStringLiteral("# transcript of ")+audioFileName+
                 QStringLiteral(", engine ")+engine+QStringLiteral("\n\n");

    for(const VoiceTranscriptSegment &seg : segments)
    {
        const QString body=seg.text.trimmed();

        if(body.isEmpty())
            continue;

        if(withLabels && seg.startMs>=0 && seg.endMs>seg.startMs)
            text+=QStringLiteral("[")+formatRange(seg.startMs, seg.endMs)+
                  QStringLiteral("]\n");

        text+=body+QStringLiteral("\n\n");
    }

    return text.trimmed()+QStringLiteral("\n");
}


QString VoiceTranscript::suggestTitle(const QList<VoiceTranscriptSegment> &segments,
                                      int maxWords)
{
    // Первые maxWords слов первого непустого сегмента.
    // Знаки препинания с краёв слов чистятся, иначе заголовок
    // начинается с «ну...» или заканчивается на «ля-ля-ля,»
    const QString full=fullText(segments);
    const QStringList words=full.split(QRegExp(QStringLiteral("\\s+")),
                                       QString::SkipEmptyParts);

    if(words.isEmpty() || maxWords<=0)
        return QString();

    QStringList picked;

    for(int i=0; i<words.size() && i<maxWords; ++i)
    {
        QString word=words.at(i);
        word.remove(QRegularExpression(QStringLiteral("^[\\p{P}]+|[\\p{P}]+$")));

        if(!word.isEmpty())
            picked << word;
    }

    return picked.join(QStringLiteral(" "));
}


VoiceTranscript::ServerReply VoiceTranscript::parseServerReply(const QByteArray &body)
{
    ServerReply reply;

    // Не JSON вообще — битый ответ/прокси/пусто
    const QJsonDocument doc=QJsonDocument::fromJson(body);

    if(!doc.isObject())
    {
        reply.broken=true;
        return reply;
    }

    const QJsonObject root=doc.object();

    // Штатный отказ сервера: {"error":"..."} (текст уже английский,
    // переводится оберткой на вызывающей стороне)
    if(root.contains(QStringLiteral("error")))
    {
        reply.serverError=root.value(QStringLiteral("error")).toString();
        return reply;
    }

    // Успех: {"engine":..., "segments":[{"startMs","endMs","text"}]}
    if(!root.contains(QStringLiteral("segments")) ||
       !root.value(QStringLiteral("segments")).isArray())
    {
        reply.broken=true;
        return reply;
    }

    const QJsonArray arr=root.value(QStringLiteral("segments")).toArray();

    for(const QJsonValue &v : arr)
    {
        if(!v.isObject())
        {
            reply.broken=true;
            return reply;
        }

        const QJsonObject obj=v.toObject();

        if(!obj.contains(QStringLiteral("startMs")) ||
           !obj.contains(QStringLiteral("endMs")) ||
           !obj.contains(QStringLiteral("text")))
        {
            reply.broken=true;
            return reply;
        }

        VoiceTranscriptSegment seg;
        seg.startMs=static_cast<qint64>(obj.value(QStringLiteral("startMs")).toDouble());
        seg.endMs=static_cast<qint64>(obj.value(QStringLiteral("endMs")).toDouble());
        seg.text=obj.value(QStringLiteral("text")).toString();
        reply.segments << seg;
    }

    return reply;
}
