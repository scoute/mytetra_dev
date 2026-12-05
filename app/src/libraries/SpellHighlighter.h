#ifndef _SPELLHIGHLIGHTER_H_
#define _SPELLHIGHLIGHTER_H_

#include <QSyntaxHighlighter>

// Живая подсветка орфографии в редакторе (см. 265).
// Проверяется каждый видимый абзац: слова без цифр и не капсом
// гонятся через SpellChecker (ru или en, без разницы).
// Блоки кода пропускаются через TypefaceFormatter::isCodeBlock.
// Форматы сливаются: жирность, ссылки и цвета заметки не страдают

class QTextDocument;
class TypefaceFormatter;
class SpellChecker;

class SpellHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

public:

    SpellHighlighter(QTextDocument *document,
                     TypefaceFormatter *formatter,
                     SpellChecker *checker);

    // Выключатель из настроек: смена сразу перерисовывает документ
    void setEnabled(bool on);

protected:

    void highlightBlock(const QString &text) override;

private:

    TypefaceFormatter *formatter;
    SpellChecker *checker;
    bool enabled=true;
};

#endif /* _SPELLHIGHLIGHTER_H_ */
