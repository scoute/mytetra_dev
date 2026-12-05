#include "libraries/SearchVariants.h"

#include <QHash>


// Добавить вариант в группу если его там еще нет (без учета регистра)
void SearchVariants::addVariant(QStringList &group, const QString &variant)
{
    if(variant.isEmpty())
        return;

    foreach(const QString &have, group)
        if(have.compare(variant, Qt::CaseInsensitive)==0)
            return;

    group << variant;
}


// Группа вариантов одного слова: первым всегда оригинал как был
QStringList SearchVariants::expandWord(const QString &word)
{
    QStringList group;
    group << word;

    const QString low=word.toLower();

    int alnum=0;

    for(int i=0; i<low.size(); ++i)
        if(low.at(i).isLetterOrNumber())
            ++alnum;

    // Короткие слова не расширяем: варианты из 1-2 символов дали бы
    // кашу в подстроке, а FTS их все равно не берет (см. шапку)
    if(alnum<3)
        return group;

    // Строчная форма оригинала для полноты (сам оригинал как был
    // уже первый в группе, дубль отсеется)
    addVariant(group, low);

    // Чужая раскладка в обе стороны: точка покрыта дважды
    // (EN->RU дает ю, RU->EN дает /), обе интерпретации в группе
    addVariant(group, layoutEnToRu(low));
    addVariant(group, layoutRuToEn(low));

    // Транслит в обе стороны
    addVariant(group, translitRuToEn(low));
    addVariant(group, translitEnToRu(low));

    // Второе написание c: computer встречается и как компутер,
    // и как сомпутер, группа объединяет оба
    if(low.contains(QChar(u'c')))
        addVariant(group, translitEnToRu(low, true));

    // Зеркало в обратную сторону: русское к в заимствованиях это
    // английское c или k, клиппер обязан находить clipper
    if(low.contains(QChar(u'к')))
        addVariant(group, translitRuToEn(low, true));

    return group;
}


// Пословные группы всего запроса
QList<QStringList> SearchVariants::expandWords(const QStringList &words)
{
    QList<QStringList> groups;

    foreach(const QString &word, words)
        groups << expandWord(word);

    return groups;
}


// Те же слова поодиночке без вариантов: вырожденный union
QList<QStringList> SearchVariants::singleGroups(const QStringList &words)
{
    QList<QStringList> groups;

    foreach(const QString &word, words)
        groups << QStringList(word);

    return groups;
}


// Плоская развертка групп для прыжка в редакторе
QStringList SearchVariants::flatten(const QList<QStringList> &groups)
{
    QStringList flat;

    foreach(const QStringList &group, groups)
        flat << group;

    return flat;
}


// Префиксы для автодополнения: варианты набранного куска плюс
// их схлопнутые формы
QStringList SearchVariants::completionPrefixes(const QString &prefix)
{
    QStringList out=expandWord(prefix);

    const int baseSize=out.size();

    for(int i=0; i<baseSize; ++i)
        addVariant(out, foldSearch(out.at(i)));

    return out;
}


// Схлопывание для поиска: ё->е и выброс мягкого/твердого знака
QString SearchVariants::foldSearch(const QString &s)
{
    QString out;
    out.reserve(s.size());

    for(int i=0; i<s.size(); ++i)
    {
        const QChar c=s.at(i);

        if(c==QChar(u'ё'))
            out+=QChar(u'е');
        else if(c==QChar(u'Ё'))
            out+=QChar(u'Е');
        else if(c==QChar(u'ь') || c==QChar(u'Ь') ||
                c==QChar(u'ъ') || c==QChar(u'Ъ'))
            continue;
        else
            out+=c;
    }

    return out;
}


// Таблица EN->RU: физическая клавиша слева, русская буква справа.
// Цифровой ряд тоже: # живет на той же клавише что №
static QHash<QChar, QChar> buildEnToRu(void)
{
    QHash<QChar, QChar> m;

    m[QChar(u'q')]=QChar(u'й');
    m[QChar(u'w')]=QChar(u'ц');
    m[QChar(u'e')]=QChar(u'у');
    m[QChar(u'r')]=QChar(u'к');
    m[QChar(u't')]=QChar(u'е');
    m[QChar(u'y')]=QChar(u'н');
    m[QChar(u'u')]=QChar(u'г');
    m[QChar(u'i')]=QChar(u'ш');
    m[QChar(u'o')]=QChar(u'щ');
    m[QChar(u'p')]=QChar(u'з');
    m[QChar(u'[')]=QChar(u'х');
    m[QChar(u']')]=QChar(u'ъ');
    m[QChar(u'a')]=QChar(u'ф');
    m[QChar(u's')]=QChar(u'ы');
    m[QChar(u'd')]=QChar(u'в');
    m[QChar(u'f')]=QChar(u'а');
    m[QChar(u'g')]=QChar(u'п');
    m[QChar(u'h')]=QChar(u'р');
    m[QChar(u'j')]=QChar(u'о');
    m[QChar(u'k')]=QChar(u'л');
    m[QChar(u'l')]=QChar(u'д');
    m[QChar(u';')]=QChar(u'ж');
    m[QChar(u'\'')]=QChar(u'э');
    m[QChar(u'z')]=QChar(u'я');
    m[QChar(u'x')]=QChar(u'ч');
    m[QChar(u'c')]=QChar(u'с');
    m[QChar(u'v')]=QChar(u'м');
    m[QChar(u'b')]=QChar(u'и');
    m[QChar(u'n')]=QChar(u'т');
    m[QChar(u'm')]=QChar(u'ь');
    m[QChar(u',')]=QChar(u'б');
    m[QChar(u'.')]=QChar(u'ю');
    m[QChar(u'/')]=QChar(u'.');
    m[QChar(u'`')]=QChar(u'ё');
    m[QChar(u'@')]=QChar(u'"');
    m[QChar(u'#')]=QChar(u'№');
    m[QChar(u'$')]=QChar(u';');
    m[QChar(u'^')]=QChar(u':');
    m[QChar(u'&')]=QChar(u'?');

    return m;
}


// Таблица RU->EN: русская буква слева, физическая клавиша справа.
// Русская точка и запятая живут на клавише /: дают / и ?
static QHash<QChar, QChar> buildRuToEn(void)
{
    QHash<QChar, QChar> m;

    m[QChar(u'й')]=QChar(u'q');
    m[QChar(u'ц')]=QChar(u'w');
    m[QChar(u'у')]=QChar(u'e');
    m[QChar(u'к')]=QChar(u'r');
    m[QChar(u'е')]=QChar(u't');
    m[QChar(u'н')]=QChar(u'y');
    m[QChar(u'г')]=QChar(u'u');
    m[QChar(u'ш')]=QChar(u'i');
    m[QChar(u'щ')]=QChar(u'o');
    m[QChar(u'з')]=QChar(u'p');
    m[QChar(u'х')]=QChar(u'[');
    m[QChar(u'ъ')]=QChar(u']');
    m[QChar(u'ф')]=QChar(u'a');
    m[QChar(u'ы')]=QChar(u's');
    m[QChar(u'в')]=QChar(u'd');
    m[QChar(u'а')]=QChar(u'f');
    m[QChar(u'п')]=QChar(u'g');
    m[QChar(u'р')]=QChar(u'h');
    m[QChar(u'о')]=QChar(u'j');
    m[QChar(u'л')]=QChar(u'k');
    m[QChar(u'д')]=QChar(u'l');
    m[QChar(u'ж')]=QChar(u';');
    m[QChar(u'э')]=QChar(u'\'');
    m[QChar(u'я')]=QChar(u'z');
    m[QChar(u'ч')]=QChar(u'x');
    m[QChar(u'с')]=QChar(u'c');
    m[QChar(u'м')]=QChar(u'v');
    m[QChar(u'и')]=QChar(u'b');
    m[QChar(u'т')]=QChar(u'n');
    m[QChar(u'ь')]=QChar(u'm');
    m[QChar(u'б')]=QChar(u',');
    m[QChar(u'ю')]=QChar(u'.');
    m[QChar(u'ё')]=QChar(u'`');
    m[QChar(u'.')]=QChar(u'/');
    m[QChar(u',')]=QChar(u'?');
    m[QChar(u'"')]=QChar(u'@');
    m[QChar(u'№')]=QChar(u'#');
    m[QChar(u';')]=QChar(u'$');
    m[QChar(u':')]=QChar(u'^');
    m[QChar(u'?')]=QChar(u'&');

    return m;
}


// Раскладка EN->RU
QString SearchVariants::layoutEnToRu(const QString &s)
{
    static const QHash<QChar, QChar> table=buildEnToRu();

    const QString low=s.toLower();
    QString out;
    out.reserve(low.size());

    for(int i=0; i<low.size(); ++i)
    {
        const QChar c=low.at(i);

        out+=table.value(c, c);
    }

    return out;
}


// Раскладка RU->EN
QString SearchVariants::layoutRuToEn(const QString &s)
{
    static const QHash<QChar, QChar> table=buildRuToEn();

    const QString low=s.toLower();
    QString out;
    out.reserve(low.size());

    for(int i=0; i<low.size(); ++i)
    {
        const QChar c=low.at(i);

        out+=table.value(c, c);
    }

    return out;
}


// Таблица RU->EN: буква в несколько латинских
static QHash<QChar, QString> buildTranslitRuEn(void)
{
    QHash<QChar, QString> m;

    m[QChar(u'а')]=QStringLiteral("a");
    m[QChar(u'б')]=QStringLiteral("b");
    m[QChar(u'в')]=QStringLiteral("v");
    m[QChar(u'г')]=QStringLiteral("g");
    m[QChar(u'д')]=QStringLiteral("d");
    m[QChar(u'е')]=QStringLiteral("e");
    m[QChar(u'ё')]=QStringLiteral("yo");
    m[QChar(u'ж')]=QStringLiteral("zh");
    m[QChar(u'з')]=QStringLiteral("z");
    m[QChar(u'и')]=QStringLiteral("i");
    m[QChar(u'й')]=QStringLiteral("y");
    m[QChar(u'к')]=QStringLiteral("k");
    m[QChar(u'л')]=QStringLiteral("l");
    m[QChar(u'м')]=QStringLiteral("m");
    m[QChar(u'н')]=QStringLiteral("n");
    m[QChar(u'о')]=QStringLiteral("o");
    m[QChar(u'п')]=QStringLiteral("p");
    m[QChar(u'р')]=QStringLiteral("r");
    m[QChar(u'с')]=QStringLiteral("s");
    m[QChar(u'т')]=QStringLiteral("t");
    m[QChar(u'у')]=QStringLiteral("u");
    m[QChar(u'ф')]=QStringLiteral("f");
    m[QChar(u'х')]=QStringLiteral("kh");
    m[QChar(u'ц')]=QStringLiteral("ts");
    m[QChar(u'ч')]=QStringLiteral("ch");
    m[QChar(u'ш')]=QStringLiteral("sh");
    m[QChar(u'щ')]=QStringLiteral("shch");
    m[QChar(u'ъ')]=QStringLiteral("");
    m[QChar(u'ы')]=QStringLiteral("y");
    m[QChar(u'ь')]=QStringLiteral("");
    m[QChar(u'э')]=QStringLiteral("e");
    m[QChar(u'ю')]=QStringLiteral("yu");
    m[QChar(u'я')]=QStringLiteral("ya");

    return m;
}


// Канонический транслит RU->EN
QString SearchVariants::translitRuToEn(const QString &s, bool kAsC)
{
    static const QHash<QChar, QString> table=buildTranslitRuEn();

    const QString low=s.toLower();
    QString out;

    for(int i=0; i<low.size(); ++i)
    {
        const QChar c=low.at(i);

        // Русское к в заимствованиях двояко: код->kod, но
        // клиппер->clipper. Второй вариант отдельным проходом
        if(kAsC && c==QChar(u'к'))
            out+=QChar(u'c');
        else if(table.contains(c))
            out+=table.value(c);
        else
            out+=c;
    }

    return out;
}


// Диграфы EN->RU: самый длинный кусок первым
struct Digraph
{
    const char *latin;
    const QChar cyrillic;
};

static const Digraph enRuDigraphs[]={
    {"shch", QChar(u'щ')},
    {"yo",   QChar(u'ё')},
    {"zh",   QChar(u'ж')},
    {"kh",   QChar(u'х')},
    {"ts",   QChar(u'ц')},
    {"ch",   QChar(u'ч')},
    {"sh",   QChar(u'ш')},
    {"yu",   QChar(u'ю')},
    {"ya",   QChar(u'я')},
    {"ye",   QChar(u'е')}
};


// Одиночная латинская буква в кириллицу
static QChar translitSingleEnRu(QChar c, bool cAsS)
{
    switch(c.toLatin1())
    {
    case 'a': return QChar(u'а');
    case 'b': return QChar(u'б');
    case 'c': return cAsS ? QChar(u'с') : QChar(u'к');
    case 'd': return QChar(u'д');
    case 'e': return QChar(u'е');
    case 'f': return QChar(u'ф');
    case 'g': return QChar(u'г');
    case 'h': return QChar(u'х');
    case 'i': return QChar(u'и');
    case 'k': return QChar(u'к');
    case 'l': return QChar(u'л');
    case 'm': return QChar(u'м');
    case 'n': return QChar(u'н');
    case 'o': return QChar(u'о');
    case 'p': return QChar(u'п');
    case 'q': return QChar(u'к');
    case 'r': return QChar(u'р');
    case 's': return QChar(u'с');
    case 't': return QChar(u'т');
    case 'u': return QChar(u'у');
    case 'v': return QChar(u'в');
    case 'w': return QChar(u'в');
    case 'y': return QChar(u'й');
    case 'z': return QChar(u'з');
    default:  return QChar(0);
    }
}


// Канонический транслит EN->RU жадными диграфами
QString SearchVariants::translitEnToRu(const QString &s, bool cAsS)
{
    const QString low=s.toLower();
    QString out;

    int i=0;

    while(i<low.size())
    {
        // Самый длинный кусок shch проверяется первым,
        // иначе sh съест его начало
        if(low.mid(i, 4)==QStringLiteral("shch"))
        {
            out+=QChar(u'щ');
            i+=4;
            continue;
        }

        bool matched=false;

        // Двухбуквенные диграфы: совпадение по первым двум символам
        for(unsigned d=1; d<sizeof(enRuDigraphs)/sizeof(enRuDigraphs[0]); ++d)
        {
            const Digraph &dg=enRuDigraphs[d];

            if(low.mid(i, 2)==QString::fromLatin1(dg.latin))
            {
                out+=dg.cyrillic;
                i+=2;
                matched=true;
                break;
            }
        }

        if(matched)
            continue;

        // Буква x дает две кириллические: кс
        if(low.at(i)==QChar(u'x'))
        {
            out+=QStringLiteral("кс");
            ++i;
            continue;
        }

        // j дает две буквы: дж (как в journal->джорнал)
        if(low.at(i)==QChar(u'j'))
        {
            out+=QStringLiteral("дж");
            ++i;
            continue;
        }

        const QChar single=translitSingleEnRu(low.at(i), cAsS);

        if(!single.isNull())
            out+=single;
        else
            out+=low.at(i);

        ++i;
    }

    return out;
}
