// Нативный чанкер (feat/282): порт probe (BlockExtractor + Chunker).

#include <QHash>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>

#include "libraries/SemanticChunker.h"
#include "libraries/SemanticSidecarClient.h"


int SemanticTokenizer::count(const QString &text, bool *ok)
{
    bool good=false;
    QVector<int> ids=encode(text, &good);

    if(ok!=nullptr)
        *ok=good;

    return good ? ids.size() : -1;
}


ServerSemanticTokenizer::ServerSemanticTokenizer(SemanticSidecarClient *client,
                                                     QHash<QString, QVector<int>> *sharedCache,
                                                     QMutex *sharedMutex)
    : m_client(client), m_shared(sharedCache), m_sharedMutex(sharedMutex)
{
}


QVector<int> ServerSemanticTokenizer::encode(const QString &text, bool *ok)
{
    // Общий кэш: lookup под мьютексом, HTTP — снаружи, insert —
    // снова под мьютексом. Повторная вставка того же текста
    // гонкой двух потоков безвредна (значение то же)
    if(m_shared!=nullptr && m_sharedMutex!=nullptr)
    {
        m_sharedMutex->lock();
        auto it=m_shared->find(text);
        if(it!=m_shared->end())
        {
            QVector<int> ids=it.value();
            m_sharedMutex->unlock();
            if(ok!=nullptr)
                *ok=true;
            return ids;
        }
        m_sharedMutex->unlock();

        QVector<int> ids;
        QString error;
        bool good=(m_client!=nullptr) && m_client->tokenizeIds(text, ids, &error);

        if(ok!=nullptr)
            *ok=good;

        if(good)
        {
            m_sharedMutex->lock();
            m_shared->insert(text, ids);
            m_sharedMutex->unlock();
        }
        return ids;
    }

    auto it=m_cache.find(text);
    if(it!=m_cache.end())
    {
        if(ok!=nullptr)
            *ok=true;
        return it.value();
    }

    QVector<int> ids;
    QString error;
    bool good=(m_client!=nullptr) && m_client->tokenizeIds(text, ids, &error);

    if(ok!=nullptr)
        *ok=good;

    if(good)
        m_cache.insert(text, ids);

    return ids;
}


QString ServerSemanticTokenizer::decode(const QVector<int> &ids, bool *ok)
{
    // Детокенизация не кэшируется: hard_cut режет по разным границам,
    // повторы редки, а ключ из 1800 чисел дороже самого запроса
    if(m_client==nullptr)
    {
        if(ok!=nullptr)
            *ok=false;
        return QString();
    }

    return m_client->detokenize(ids, ok);
}


bool SemanticChunker::isGarbage(const QString &text)
{
    QString t=text.trimmed();

    if(t.length()<10)
        return true;

    int letters=0;
    for(QChar c : t)
        if(c.isLetter())
            letters++;

    if(letters*4<t.length())
        return true;

    return false;
}


double SemanticChunker::typeTokenRatio(const QString &text)
{
    // Слова — последовательности букв (регистр и ё/е не нормализуем:
    // для детекта word-salad достаточно грубой метрики)
    QStringList words=text.toLower().split(
        QRegularExpression("[^\\p{L}]+"), QString::SkipEmptyParts);

    if(words.size()<20)
        return -1.0;

    QSet<QString> uniq(words.begin(), words.end());
    return static_cast<double>(uniq.size())/words.size();
}


// HTML-сущности, которых нет в строгом XML: предзамена до
// QXmlStreamReader (он знает только lt/gt/amp/quot/apos и numeric).
// Пробеловые схлопываются позже тем же регэкспом, что в probe
static QString unescapeHtmlEntities(const QString &html)
{
    static const char *names[]={
        "nbsp", "mdash", "ndash", "laquo", "raquo", "hellip",
        "copy", "times", "sect", "para", "deg", "plusmn", "middot",
        "bdquo", "ldquo", "rdquo", "lsquo", "rsquo", nullptr
    };
    static const char *values[]={
        " ", "\xE2\x80\x94", "\xE2\x80\x93", "\xC2\xAB", "\xC2\xBB", "\xE2\x80\xA6",
        "\xC2\xA9", "\xC3\x97", "\xC2\xA7", "\xC2\xB6", "\xC2\xB0", "\xC2\xB1", "\xC2\xB7",
        "\xE2\x80\x9E", "\xE2\x80\x9C", "\xE2\x80\x9D", "\xE2\x80\x98", "\xE2\x80\x99"
    };

    QString out=html;
    for(int i=0; names[i]!=nullptr; i++)
        out.replace(QString("&")+QString::fromLatin1(names[i])+QString(";"),
                    QString::fromUtf8(values[i]));
    return out;
}


static bool isBlockTag(const QString &tag)
{
    static const char *tags[]={
        "p", "h1", "h2", "h3", "h4", "h5", "h6", "li",
        "blockquote", "pre", "div", nullptr
    };
    for(int i=0; tags[i]!=nullptr; i++)
        if(tag==QString::fromLatin1(tags[i]))
            return true;
    return false;
}


static bool isAudioHref(const QString &href)
{
    if(href.startsWith(QStringLiteral("voicenote://")))
        return true;

    static QRegularExpression audioRe("\\.(mp3|ogg|oga|wav|m4a|opus|flac|mp4|avi|mkv|mov|webm)(\\?|#|$)",
                                      QRegularExpression::CaseInsensitiveOption);
    return audioRe.match(href).hasMatch();
}


static QString escapeBareAmpersands(const QString &html)
{
    // Голый & в тексте (R&D, "Т&S") роняет строгий XML-парсер,
    // а lenient-парсер пробы его переживает. Экранируем только те &,
    // за которыми НЕ идет сущность (именованная или numeric)
    QString out=html;
    out.replace(QRegularExpression("&(?![a-zA-Z]+;|#[0-9]+;|#x[0-9a-fA-F]+;)"),
                "&amp;");
    return out;
}


// Дубли атрибутов (<p style=".." style="..">) роняют строгий парсер,
// lenient-парсеры берут первый. Ретрай-пас: внутри каждого тега повторные
// имена режутся, первое живет. Best-effort: если итог все равно не парсится,
// экстрактор уйдет в плоский фолбэк как раньше
static QString deduplicateAttributes(const QString &html)
{
    QString out;
    QRegularExpression tagRe("<([a-zA-Z][^<>]*?)>");
    QRegularExpression attrRe("([^\\s=/>]+)(\\s*=\\s*(\"[^\"]*\"|'[^']*'|[^\\s>]*))?");
    out.reserve(html.size());
    int pos = 0;
    auto tagIt = tagRe.globalMatch(html);
    while(tagIt.hasNext())
    {
        QRegularExpressionMatch tm = tagIt.next();
        out += html.mid(pos, tm.capturedStart() - pos);
        QString inner = tm.captured(1);
        // Закрывающие, комменты, doctype, PI — не трогаем
        if(inner.startsWith('/') || inner.startsWith('!') || inner.startsWith('?'))
        {
            out += tm.captured(0);
            pos = tm.capturedEnd();
            continue;
        }
        QRegularExpressionMatch nm = QRegularExpression("^[a-zA-Z][a-zA-Z0-9]*").match(inner);
        if(!nm.hasMatch())
        {
            out += tm.captured(0);
            pos = tm.capturedEnd();
            continue;
        }
        QString rest = inner.mid(nm.capturedLength());
        bool selfClose = rest.trimmed().endsWith('/');
        if(selfClose)
            rest = rest.trimmed().chopped(1);
        QString rebuilt = "<" + nm.captured(0);
        QSet<QString> seen;
        auto attrIt = attrRe.globalMatch(rest);
        while(attrIt.hasNext())
        {
            QRegularExpressionMatch am = attrIt.next();
            if(am.capturedLength() == 0)
                break;
            QString name = am.captured(1);
            if(seen.contains(name.toLower()))
                continue;
            seen.insert(name.toLower());
            rebuilt += " " + name + am.captured(2);
        }
        if(selfClose)
            rebuilt += " /";
        rebuilt += ">";
        out += rebuilt;
        pos = tm.capturedEnd();
    }
    out += html.mid(pos);
    return out;
}


QList<SemanticTextBlock> SemanticChunker::extractBlocks(const QString &html,
                                                       QStringList *warnings)
{
    QList<SemanticTextBlock> blocks;

    QString src=unescapeHtmlEntities(html);
    QXmlStreamReader xml(src);

    QString inBlock;              // Тег текущего кирпичика (пусто — вне блока)
    QString buf;                  // Текст кирпичика
    int skipDepth=0;              // Внутри style/script
    QList<QStringList> table;     // Строки таблицы (сырые ячейки)
    QStringList curRow;           // Текущая строка
    QString curCell;              // Текущая ячейка
    bool inCell=false;
    bool inTable=false;
    bool inTr=false;
    QString linkHref;             // Href текущей ссылки (пусто — вне ссылки)
    QString linkText;
    bool inLink=false;

    // Сброс кирпичика: текст вне блоков выбрасывается (как в probe)
    auto flushBlock=[&]()
    {
        QString text=buf;
        buf.clear();
        QString tag=inBlock;
        inBlock.clear();

        text.replace(QRegularExpression("[ \\t\\x00A0]+"), " ");
        text.replace(QRegularExpression("\\n\\s*\\n+"), "\n");
        text=text.trimmed();

        if(tag.isEmpty())
            return;
        if(text.isEmpty())
            return;
        if(tag==QStringLiteral("a_anchor"))
            return; // Якоря без текста — оформительский мусор

        SemanticTextBlock b;
        b.kind=(tag==QStringLiteral("pre")) ? QStringLiteral("code") : QStringLiteral("text");
        b.text=text;
        blocks << b;
    };

    while(!xml.atEnd())
    {
        xml.readNext();

        if(xml.isStartElement())
        {
            QString tag=xml.name().toString().toLower();

            if(tag==QStringLiteral("style") || tag==QStringLiteral("script"))
            {
                skipDepth++;
                continue;
            }
            if(skipDepth>0)
                continue;

            QXmlStreamAttributes attrs=xml.attributes();

            if(tag==QStringLiteral("br"))
            {
                if(!inBlock.isEmpty())
                    buf+=QStringLiteral("\n");
                continue;
            }
            if(tag==QStringLiteral("img"))
            {
                QString alt=attrs.value("alt").toString().trimmed();
                buf+=(alt.isEmpty() ? QStringLiteral("[изображение]")
                                    : QStringLiteral("[изображение: %1]").arg(alt));
                continue;
            }
            if(tag==QStringLiteral("a"))
            {
                QString href=attrs.value("href").toString();
                if(attrs.hasAttribute("name") && href.isEmpty() && !attrs.hasAttribute("id"))
                {
                    if(inBlock.isEmpty())
                        inBlock=QStringLiteral("a_anchor");
                    continue;
                }
                linkHref=href;
                linkText.clear();
                inLink=true;
                continue;
            }
            if(tag==QStringLiteral("table"))
            {
                flushBlock(); // Текст перед таблицей — отдельным кирпичиком
                table.clear();
                inTable=true;
                continue;
            }
            if(tag==QStringLiteral("tr") && inTable)
            {
                curRow.clear();
                inTr=true;
                continue;
            }
            if((tag==QStringLiteral("td") || tag==QStringLiteral("th")) && inTr)
            {
                curCell.clear();
                inCell=true;
                continue;
            }
            if(isBlockTag(tag) && !inTable && inBlock.isEmpty())
                inBlock=tag;
        }
        else if(xml.isEndElement())
        {
            QString tag=xml.name().toString().toLower();

            if((tag==QStringLiteral("style") || tag==QStringLiteral("script")) && skipDepth>0)
            {
                skipDepth--;
                continue;
            }
            if(skipDepth>0)
                continue;

            if(tag==QStringLiteral("a") && inLink)
            {
                QString href=linkHref;
                QString inner=linkText.trimmed();
                inLink=false;
                linkHref.clear();
                linkText.clear();

                if(!inner.isEmpty())
                {
                    buf+=inner;
                }
                else if(!href.isEmpty() && isAudioHref(href))
                {
                    // Пустой якорь аудио -> имя файла (как в probe).
                    // Обычные пустые ссылки выкидываются: иначе в чанк
                    // едет мусор перцент-энкодинга на килобайты
                    QString base=href.split("?").first().split("/").last().left(60);
                    if(!base.isEmpty())
                        buf+=QStringLiteral("[аудио: %1]").arg(base);
                }
                continue;
            }
            if((tag==QStringLiteral("td") || tag==QStringLiteral("th")) && inCell)
            {
                inCell=false;
                if(inTr)
                    curRow << curCell.trimmed().replace(QRegularExpression("\\s+"), " ");
                continue;
            }
            if(tag==QStringLiteral("tr") && inTr)
            {
                inTr=false;
                bool nonEmpty=false;
                for(const QString &c : curRow)
                    if(!c.isEmpty())
                        nonEmpty=true;
                if(nonEmpty)
                    table << curRow;
                continue;
            }
            if(tag==QStringLiteral("table") && inTable)
            {
                inTable=false;
                QStringList rows;
                for(const QStringList &r : table)
                {
                    bool nonEmpty=false;
                    for(const QString &c : r)
                        if(!c.isEmpty())
                            nonEmpty=true;
                    if(nonEmpty)
                        rows << r.join(" | ").trimmed();
                }
                if(rows.isEmpty())
                    continue;
                if(rows.size()==1)
                {
                    if(!rows.first().isEmpty())
                    {
                        SemanticTextBlock b;
                        b.kind=QStringLiteral("text");
                        b.text=rows.first();
                        blocks << b;
                    }
                }
                else
                {
                    // Повтор шапки в каждой строке: строка без шапки
                    // бессмысленна (как в probe)
                    QString header=rows.first();
                    for(int i=1; i<rows.size(); i++)
                    {
                        if(rows.at(i).isEmpty())
                            continue;
                        SemanticTextBlock b;
                        b.kind=QStringLiteral("text");
                        b.text=header+QStringLiteral(" || ")+rows.at(i);
                        blocks << b;
                    }
                }
                continue;
            }
            if(isBlockTag(tag) && inBlock==tag)
                flushBlock();
        }
        else if(xml.isCharacters() && !xml.isWhitespace())
        {
            if(skipDepth>0)
                continue;

            QString data=xml.text().toString();

            // Ссылка вне блоков/таблиц/ячеек: копится отдельно
            if(inLink && !inCell && inBlock.isEmpty() && !inTable)
            {
                linkText+=data;
                continue;
            }
            if(inCell)
            {
                curCell+=data;
                continue;
            }
            if(!inBlock.isEmpty())
            {
                if(inLink)
                    linkText+=data;
                else
                    buf+=data;
            }
        }
    }

    if(xml.hasError())
    {
        // Вторая попытка: голые & (R&D) — самая частая причина смерти
        // строгого парсера на живом HTML. escapeBareAmpersands
        // идемпотентен, рекурсия срабатывает максимум один раз.
        // В варнинг — текст ошибки парсера как есть
        QString retrySrc = escapeBareAmpersands(src);
        if(retrySrc != src)
            return extractBlocks(retrySrc, warnings);

        // Третья попытка: дубли атрибутов
        QString dedupSrc = deduplicateAttributes(src);
        if(dedupSrc != src)
            return extractBlocks(dedupSrc, warnings);

        // Битый HTML: фолбэк одним кирпичиком без тегов
        if(warnings != nullptr)
            *warnings << QStringLiteral("HTML-разбор упал (%1), взят плоский текст")
                           .arg(xml.errorString());
        QString plain=src;
        plain.replace(QRegularExpression("<[^>]+>"), " ");
        plain.replace(QRegularExpression("&[a-zA-Z0-9#]+;"), " ");
        plain.replace(QRegularExpression("[ \\t\\x00A0]+"), " ");
        plain=plain.trimmed();
        blocks.clear();
        if(!plain.isEmpty())
        {
            SemanticTextBlock b;
            b.kind=QStringLiteral("text");
            b.text=plain;
            blocks << b;
        }
        return blocks;
    }

    flushBlock();
    return blocks;
}


// Жёсткая нарезка по токенам: шаг с перехлёстом SENT_OVERLAP_TOK
static QStringList hardCut(const QString &text, int budget, SemanticTokenizer &tok,
                           bool *ok=nullptr)
{
    QStringList out;
    bool good=false;
    QVector<int> ids=tok.encode(text, &good);

    if(!good)
    {
        if(ok!=nullptr)
            *ok=false;
        return out;
    }

    int step=budget-SemanticChunker::SENT_OVERLAP_TOK;
    if(step<1)
        step=1;

    for(int i=0; i<ids.size(); i+=step)
    {
        int len=qMin(budget, ids.size()-i);
        if(len<=0)
            continue;
        QString piece=tok.decode(ids.mid(i, len), &good);
        if(!good)
        {
            if(ok!=nullptr)
                *ok=false;
            return QStringList();
        }
        piece=piece.trimmed();
        if(!piece.isEmpty())
            out << piece;
    }

    if(ok!=nullptr)
        *ok=true;
    return out;
}


// Кирпичик больше бюджета: сначала по предложениям, потом жёстко.
// Перехлёст — последнее предложение дублируется в следующий кусок
static QStringList splitBigBlock(const QString &kind, const QString &text,
                                 int budget, SemanticTokenizer &tok, bool *ok=nullptr)
{
    if(ok!=nullptr)
        *ok=true;

    // Код целиком; слишком большой — по строкам с повтором первой
    if(kind==QStringLiteral("code"))
    {
        QStringList lines=text.split("\n");
        QString head=lines.isEmpty() ? QString() : lines.first();
        QStringList parts;
        QString cur;
        for(const QString &ln : lines)
        {
            QString cand=cur.isEmpty() ? ln : cur+QStringLiteral("\n")+ln;
            bool good=false;
            if(tok.count(cand, &good)>budget && !cur.isEmpty())
            {
                if(!good)
                {
                    if(ok!=nullptr)
                        *ok=false;
                    return QStringList();
                }
                parts << cur;
                cur=(ln!=head) ? head+QStringLiteral("\n")+ln : ln;
            }
            else
                cur=cand;
        }
        if(!cur.isEmpty())
            parts << cur;

        QStringList result;
        for(const QString &p : parts)
        {
            bool good=false;
            if(tok.count(p, &good)>budget)
            {
                if(!good)
                {
                    if(ok!=nullptr)
                        *ok=false;
                    return QStringList();
                }
                result << hardCut(p, budget, tok, ok);
                if(ok!=nullptr && !*ok)
                    return QStringList();
            }
            else
                result << p;
        }
        return result;
    }

    // Обычные блоки: по предложениям (точку трогаем последней)
    QStringList sents=text.split(QRegularExpression("(?<=[!?…])\\s+|\\n+"),
                                 QString::SkipEmptyParts);
    QStringList tmp;
    for(const QString &s : sents)
    {
        QStringList pieces=s.split(QRegularExpression("(?<=[.])\\s+(?=[А-ЯA-Z«\"(\\d])"),
                                   QString::SkipEmptyParts);
        for(const QString &piece : pieces)
            if(!piece.trimmed().isEmpty())
                tmp << piece.trimmed();
    }

    if(tmp.size()<=1)
        return hardCut(text, budget, tok, ok);

    QStringList parts;
    QString cur;
    for(const QString &s : tmp)
    {
        bool good=false;
        if(tok.count(s, &good)>budget)
        {
            if(!good)
            {
                if(ok!=nullptr)
                    *ok=false;
                return QStringList();
            }
            if(!cur.isEmpty())
            {
                parts << cur;
                cur.clear();
            }
            QStringList hard=hardCut(s, budget, tok, ok);
            if(ok!=nullptr && !*ok)
                return QStringList();
            parts << hard;
            continue;
        }
        QString cand=cur.isEmpty() ? s : cur+QStringLiteral(" ")+s;
        if(!cur.isEmpty() && tok.count(cand, &good)>budget)
        {
            if(!good)
            {
                if(ok!=nullptr)
                    *ok=false;
                return QStringList();
            }
            parts << cur;
            // Перехлёст: последнее предложение дублируется
            int dotPos=parts.last().lastIndexOf(". ");
            QString overlap=(dotPos>=0) ? parts.last().mid(dotPos+2)+QStringLiteral(" ")+s : s;
            if(tok.count(overlap, &good)>budget)
                overlap=s;
            cur=overlap;
        }
        else
            cur=cand;
    }
    if(!cur.isEmpty())
        parts << cur;
    return parts;
}


SemanticChunkResult SemanticChunker::chunkNote(const QString &title,
                                              const QString &branch,
                                              const QList<SemanticTextBlock> &blocks,
                                              SemanticTokenizer &tok)
{
    SemanticChunkResult result;

    QString prefix=title.trimmed();
    if(!branch.trimmed().isEmpty())
        prefix+=QStringLiteral("\n")+branch.trimmed();

    bool good=false;
    int prefixTok=tok.count(prefix, &good)+10;

    if(!good)
    {
        result.warnings << QStringLiteral("токенизатор недоступен");
        return result;
    }

    int budget=HARD_BUDGET-prefixTok;
    if(budget<200)
    {
        result.warnings << QStringLiteral("префикс съел бюджет");
        return result;
    }

    QStringList chunks;
    QStringList cur;
    int curTok=0;
    QSet<QString> seen;
    int dupes=0;

    auto flush=[&]()
    {
        QString body=cur.join("\n").trimmed();
        if(body.isEmpty())
            return;
        QString norm=body.simplified().toLower();
        if(seen.contains(norm))
            return;
        seen.insert(norm);
        chunks << prefix+QStringLiteral("\n\n")+body;
    };

    for(const SemanticTextBlock &block : blocks)
    {
        if(isGarbage(block.text) && block.kind!=QStringLiteral("code"))
            continue;

        QStringList pieces;
        int t=tok.count(block.text, &good);
        if(!good)
        {
            result.warnings << QStringLiteral("токенизатор недоступен");
            result.chunks.clear();
            return result;
        }
        if(t<=budget)
            pieces << block.text;
        else
            pieces=splitBigBlock(block.kind, block.text, budget, tok, &good);

        if(!good)
        {
            result.warnings << QStringLiteral("токенизатор недоступен");
            result.chunks.clear();
            return result;
        }

        for(const QString &p : pieces)
        {
            if(isGarbage(p))
                continue;
            QString norm=p.simplified().toLower();
            if(seen.contains(norm))
            {
                dupes++;
                continue;
            }
            int pt=tok.count(p, &good);
            if(!good)
            {
                result.warnings << QStringLiteral("токенизатор недоступен");
                result.chunks.clear();
                return result;
            }
            if(!cur.isEmpty() && curTok+pt>TARGET_SIZE)
            {
                flush();
                // Перехлёст — последний кирпичик в следующий чанк,
                // но только маленький (иначе вылезет за бюджет)
                if(OVERLAP_BLOCKS>0 && !cur.isEmpty() &&
                   tok.count(cur.last(), &good)<=TARGET_SIZE && good)
                {
                    cur=cur.mid(cur.size()-OVERLAP_BLOCKS);
                    curTok=0;
                    for(const QString &b : cur)
                        curTok+=tok.count(b);
                }
                else
                {
                    cur.clear();
                    curTok=0;
                }
            }
            cur << p;
            curTok+=pt;
        }
    }
    flush();

    if(dupes>0)
        result.warnings << QStringLiteral("дублей отброшено: %1").arg(dupes);
    if(chunks.size()>MAX_CHUNKS_PER_NOTE)
    {
        result.warnings << QStringLiteral("заметка нарезана на %1 чанков, взят лимит %2 — хвост НЕ индексируется")
                           .arg(chunks.size()).arg(MAX_CHUNKS_PER_NOTE);
        chunks=chunks.mid(0, MAX_CHUNKS_PER_NOTE);
    }

    // Страховочный проход: инвариант «чанк <= HARD» держим всегда
    QStringList safe;
    int cut=0;
    for(const QString &c : chunks)
    {
        if(tok.count(c)<=HARD_BUDGET)
        {
            safe << c;
            continue;
        }
        QString head=c.section("\n\n", 0, 0);
        QString body=c.section("\n\n", 1);
        int room=HARD_BUDGET-tok.count(head)-50;
        if(room<200)
            room=200;
        QStringList hard=hardCut(body, room, tok, &good);
        if(!good)
        {
            result.warnings << QStringLiteral("токенизатор недоступен");
            result.chunks.clear();
            return result;
        }
        for(const QString &p : hard)
            safe << head+QStringLiteral("\n\n")+p;
        cut++;
    }
    if(cut>0)
        result.warnings << QStringLiteral("аварийно дорезано чанков сверх бюджета: %1").arg(cut);

    result.chunks=safe;
    return result;
}
