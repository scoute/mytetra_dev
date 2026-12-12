#include <QTextBlock>
#include <QRegularExpression>
#include <QTextCursor>

#include "libraries/SpellHighlighter.h"
#include "libraries/SpellChecker.h"
#include "libraries/VoiceNoteHelper.h"
#include "libraries/wyedit/formatters/TypefaceFormatter.h"


SpellHighlighter::SpellHighlighter(QTextDocument *document,
                                   TypefaceFormatter *formatter,
                                   SpellChecker *checker)
    : QSyntaxHighlighter(document),
      formatter(formatter),
      checker(checker)
{
}


// Выключатель из настроек: смена сразу перерисовывает документ
void SpellHighlighter::setEnabled(bool on)
{
    if(on==enabled)
        return;

    enabled=on;
    rehighlight();
}


void SpellHighlighter::highlightBlock(const QString &text)
{
    if(!enabled || checker==nullptr || !checker->isAvailable())
        return;

    // Код не правим: там другой язык
    if(formatter!=nullptr && formatter->isCodeBlock(currentBlock()))
        return;

    static const QRegularExpression wordRx(QStringLiteral("\\p{L}+"));

    QRegularExpressionMatchIterator it=wordRx.globalMatch(text);

    QTextCharFormat errorFormat;
    errorFormat.setUnderlineColor(Qt::red);
    errorFormat.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);

    while(it.hasNext())
    {
        const QRegularExpressionMatch match=it.next();
        const QString word=match.captured();

        // Однобуквенные не трогаем: предлоги и артикли словари
        // знают не всегда, а шума от них много
        if(word.length()<2)
            continue;

        // Капсом не проверяем: либо аббревиатура, либо письменность
        // без регистра (китайский): словари его все равно не знают
        if(word==word.toUpper())
            continue;

        if(!checker->isCorrect(word))
        {
            // Баблы и аудио-ссылки не подчеркиваем: имя файла — не слово.
            // Формат первого символа слова (charFormat смотрит на символ
            // слева, поэтому +1), как в misspelledWordUnderCursor
            QTextCursor cursor(document());
            cursor.setPosition(currentBlock().position()+
                               match.capturedStart()+1);

            if(VoiceNoteHelper::isSpellSkippedFormat(cursor.charFormat()))
                continue;

            setFormat(match.capturedStart(), match.capturedLength(), errorFormat);
        }
    }
}
