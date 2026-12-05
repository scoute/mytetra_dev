#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QDebug>

#include "hunspell.hxx"

#include "libraries/SpellChecker.h"
#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"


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
    delete ruChecker;
    delete enChecker;
}


// Оба словаря загружены и движок готов
bool SpellChecker::isAvailable(void) const
{
    const_cast<SpellChecker *>(this)->ensureInit();

    return ruChecker!=nullptr && enChecker!=nullptr;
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


// Ленивая загрузка движка и словарей при первом обращении
void SpellChecker::ensureInit(void)
{
    if(initialized)
        return;

    initialized=true;

    const QString dir=dictDirOverride.isEmpty() ? dictDir() : dictDirOverride;
    const QString ruAff=QDir(dir).absoluteFilePath(QStringLiteral("ru_RU.aff"));
    const QString ruDic=QDir(dir).absoluteFilePath(QStringLiteral("ru_RU.dic"));
    const QString enAff=QDir(dir).absoluteFilePath(QStringLiteral("en_US.aff"));
    const QString enDic=QDir(dir).absoluteFilePath(QStringLiteral("en_US.dic"));

    if(QFile::exists(ruAff) && QFile::exists(ruDic))
        ruChecker=new Hunspell(ruAff.toUtf8().constData(), ruDic.toUtf8().constData());
    else
        qWarning() << "SpellChecker: no Russian dictionary in" << dir;

    if(QFile::exists(enAff) && QFile::exists(enDic))
        enChecker=new Hunspell(enAff.toUtf8().constData(), enDic.toUtf8().constData());
    else
        qWarning() << "SpellChecker: no English dictionary in" << dir;

    loadCustomWords();
}


// Слово верно если есть в любом словаре или в своем списке
bool SpellChecker::isCorrect(const QString &word)
{
    if(word.isEmpty())
        return true;

    ensureInit();

    if(ruChecker==nullptr || enChecker==nullptr)
        return true;

    if(customLower.contains(word.toLower()))
        return true;

    const std::string utfWord=word.toUtf8().toStdString();

    if(ruChecker->spell(utfWord))
        return true;

    return enChecker->spell(utfWord);
}


// Кириллица в слове есть или слово чисто латинское:
// порядок словарей в подсказках
static bool hasCyrillic(const QString &s)
{
    for(int i=0; i<s.size(); ++i)
    {
        const ushort u=s.at(i).unicode();

        if((u>=0x0400 && u<=0x04FF) || u==0x0451 || u==0x0401)
            return true;
    }

    return false;
}


// Варианты исправления из обоих словарей, без дублей
QStringList SpellChecker::suggest(const QString &word, int maxCount)
{
    QStringList out;

    if(word.isEmpty() || maxCount<=0)
        return out;

    ensureInit();

    if(ruChecker==nullptr || enChecker==nullptr)
        return out;

    const std::string utfWord=word.toUtf8().toStdString();

    const Hunspell *first=hasCyrillic(word) ? ruChecker : enChecker;
    const Hunspell *second=hasCyrillic(word) ? enChecker : ruChecker;

    const std::vector<std::string> firstList=const_cast<Hunspell *>(first)->suggest(utfWord);
    const std::vector<std::string> secondList=const_cast<Hunspell *>(second)->suggest(utfWord);

    QSet<QString> seen;

    for(size_t i=0; i<firstList.size() && out.size()<maxCount; ++i)
    {
        const QString candidate=QString::fromUtf8(firstList[i].c_str());
        const QString key=candidate.toLower();

        if(!seen.contains(key))
        {
            seen.insert(key);
            out << candidate;
        }
    }

    for(size_t i=0; i<secondList.size() && out.size()<maxCount; ++i)
    {
        const QString candidate=QString::fromUtf8(secondList[i].c_str());
        const QString key=candidate.toLower();

        if(!seen.contains(key))
        {
            seen.insert(key);
            out << candidate;
        }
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
