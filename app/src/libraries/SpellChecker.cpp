#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QDebug>

#include "hunspell.hxx"

#include "libraries/SpellChecker.h"
#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"
#include "libraries/helpers/ObjectHelper.h"
#include "libraries/wyedit/EditorConfig.h"


SpellChecker::SpellChecker(QObject *parent,
                           const QString &dictDirOverride,
                           const QString &customPathOverride)
    : QObject(parent),
      dictDirOverride(dictDirOverride),
      customPathOverride(customPathOverride)
{
}


SpellChecker::~SpellChecker(void)
{
    qDeleteAll(checkers);
}


// Коды поддерживаемых языков в каноническом порядке
QStringList SpellChecker::supportedLanguages(void)
{
    return QStringList() << QStringLiteral("ru")
                         << QStringLiteral("en")
                         << QStringLiteral("fr")
                         << QStringLiteral("de")
                         << QStringLiteral("hy")
                         << QStringLiteral("es")
                         << QStringLiteral("it")
                         << QStringLiteral("pt")
                         << QStringLiteral("nl");
}


// Стем файлов словаря для кода языка: ru->ru_RU и т.д.
QString SpellChecker::dictStem(const QString &code)
{
    if(code==QStringLiteral("ru"))
        return QStringLiteral("ru_RU");

    if(code==QStringLiteral("en"))
        return QStringLiteral("en_US");

    if(code==QStringLiteral("fr"))
        return QStringLiteral("fr_FR");

    if(code==QStringLiteral("de"))
        return QStringLiteral("de_DE");

    if(code==QStringLiteral("hy"))
        return QStringLiteral("hy_AM");

    if(code==QStringLiteral("es"))
        return QStringLiteral("es_ES");

    if(code==QStringLiteral("it"))
        return QStringLiteral("it_IT");

    if(code==QStringLiteral("pt"))
        return QStringLiteral("pt_PT");

    if(code==QStringLiteral("nl"))
        return QStringLiteral("nl_NL");

    return QString();
}


// Активные языки: переопределение из тестов или живьем
// из настроек редактора. Пусто значит все выключены
QStringList SpellChecker::activeLanguages(void) const
{
    if(hasActiveOverride)
        return activeOverride;

    EditorConfig *editorConfig=find_object<EditorConfig>("editorconfig");

    // Вне приложения (тесты без редактора): поведение как раньше,
    // только русский и английский
    if(editorConfig==nullptr)
        return QStringList() << QStringLiteral("ru") << QStringLiteral("en");

    return editorConfig->get_spellcheck_langs();
}


// Переопределение активных языков (для тестов)
void SpellChecker::setActiveLanguages(const QStringList &langs)
{
    activeOverride=langs;
    hasActiveOverride=true;
}


// Хотя бы один активный словарь загружен
bool SpellChecker::isAvailable(void) const
{
    const_cast<SpellChecker *>(this)->ensureInit();

    return !checkers.isEmpty();
}


// Каталог словарей: подкаталог dicts рядом с бинарем
QString SpellChecker::dictDir(void)
{
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("dicts"));
}


// Путь файла своего списка: рядом с conf.ini
QString SpellChecker::customWordsPath(void)
{
    QString workdir=AppContext::instance().globalParameters()->getWorkDirectory();

    return QDir(workdir).absoluteFilePath(QStringLiteral("spellcheck_custom.txt"));
}


// Загрузка движка для языка, файлы должны существовать.
// Нет файлов: молча пропускается, повторных попыток и спама нет
static Hunspell *loadChecker(const QString &dir, const QString &stem, bool *loaded)
{
    const QString affPath=QDir(dir).absoluteFilePath(stem + QStringLiteral(".aff"));
    const QString dicPath=QDir(dir).absoluteFilePath(stem + QStringLiteral(".dic"));

    if(!QFile::exists(affPath) || !QFile::exists(dicPath))
    {
        qWarning() << "SpellChecker: no dictionary" << stem << "in" << dir;
        *loaded=false;
        return nullptr;
    }

    *loaded=true;

    return new Hunspell(affPath.toUtf8().constData(), dicPath.toUtf8().constData());
}


// Ленивая загрузка движка и словарей при первом обращении.
// Догружает языки, включенные позже: выгружения назад нет
void SpellChecker::ensureInit(void)
{
    const QString dir=dictDirOverride.isEmpty() ? dictDir() : dictDirOverride;

    foreach(const QString &code, activeLanguages())
    {
        if(checkers.contains(code) || attempted.contains(code))
            continue;

        attempted.insert(code);

        const QString stem=dictStem(code);

        if(stem.isEmpty())
            continue;

        bool loaded=false;
        Hunspell *checker=loadChecker(dir, stem, &loaded);

        if(loaded)
            checkers.insert(code, checker);
    }

    if(!customLoaded)
    {
        customLoaded=true;
        loadCustomWords();
    }
}


// Слово верно если есть в любом активном словаре или в своем списке
bool SpellChecker::isCorrect(const QString &word)
{
    if(word.isEmpty())
        return true;

    ensureInit();

    if(checkers.isEmpty())
        return true;

    if(customLower.contains(word.toLower()))
        return true;

    const std::string utfWord=word.toUtf8().toStdString();

    foreach(Hunspell *checker, checkers)
        if(checker->spell(utfWord))
            return true;

    return false;
}


// Письменность слова: кириллица, армянский или остальное (латиница)
static QString scriptPrimary(const QString &s)
{
    for(int i=0; i<s.size(); ++i)
    {
        const ushort u=s.at(i).unicode();

        if((u>=0x0400 && u<=0x04FF) || u==0x0451 || u==0x0401)
            return QStringLiteral("ru");

        if((u>=0x0530 && u<=0x058F) || (u>=0xFB13 && u<=0xFB17))
            return QStringLiteral("hy");
    }

    return QStringLiteral("en");
}


// Варианты исправления из активных словарей, без дублей.
// Первым словарь по письменности, дальше остальные по порядку
QStringList SpellChecker::suggest(const QString &word, int maxCount)
{
    QStringList out;

    if(word.isEmpty() || maxCount<=0)
        return out;

    ensureInit();

    if(checkers.isEmpty())
        return out;

    const std::string utfWord=word.toUtf8().toStdString();

    QStringList ordered;
    const QString primary=scriptPrimary(word);

    if(checkers.contains(primary))
        ordered << primary;

    foreach(const QString &code, supportedLanguages())
        if(code!=primary && checkers.contains(code))
            ordered << code;

    QSet<QString> seen;

    foreach(const QString &code, ordered)
    {
        const std::vector<std::string> fixes=checkers.value(code)->suggest(utfWord);

        for(size_t i=0; i<fixes.size() && out.size()<maxCount; ++i)
        {
            const QString candidate=QString::fromUtf8(fixes[i].c_str());
            const QString key=candidate.toLower();

            if(!seen.contains(key))
            {
                seen.insert(key);
                out << candidate;
            }
        }

        if(out.size()>=maxCount)
            break;
    }

    return out;
}


// Добавить слово в свой список (сразу и в файл, и в память)
void SpellChecker::addCustomWord(const QString &word)
{
    const QString trimmed=word.trimmed();

    if(trimmed.isEmpty())
        return;

    ensureInit();

    const QString key=trimmed.toLower();

    if(customLower.contains(key))
        return;

    customLower.insert(key);
    saveCustomWords();
}


// Свой список слов целиком
QStringList SpellChecker::customWords(void) const
{
    return customLower.values();
}


// Загрузка своего списка из файла рядом с conf.ini.
// Файла нет в первый запуск: это нормально, не ошибка
void SpellChecker::loadCustomWords(void)
{
    const QString path=customPathOverride.isEmpty() ? customWordsPath() : customPathOverride;

    QFile file(path);

    if(!file.exists())
        return;

    if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qWarning() << "SpellChecker: cannot read" << file.fileName();
        return;
    }

    QTextStream in(&file);
    in.setCodec("UTF-8");

    while(!in.atEnd())
    {
        const QString line=in.readLine().trimmed();

        if(!line.isEmpty())
            customLower.insert(line.toLower());
    }
}


// Сохранение своего списка целиком: слов мало, перезапись дешевле
// дописывания с дедупом
void SpellChecker::saveCustomWords(void) const
{
    const QString path=customPathOverride.isEmpty() ? customWordsPath() : customPathOverride;

    QFile file(path);

    if(!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
    {
        qWarning() << "SpellChecker: cannot write" << file.fileName();
        return;
    }

    QTextStream out(&file);
    out.setCodec("UTF-8");

    QStringList words=customLower.values();
    words.sort(Qt::CaseInsensitive);

    foreach(const QString &word, words)
        out << word << "\n";
}
