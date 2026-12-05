#ifndef _SPELLCHECKER_H_
#define _SPELLCHECKER_H_

#include <QObject>
#include <QString>
#include <QStringList>
#include <QSet>
#include <QMap>

// Проверка орфографии сразу на нескольких языках (см. 268, 271).
// Движок Hunspell 1.7.2 вендором в thirdParty/hunspell, словари
// ru_RU+en_US+fr_FR+de_DE+hy_AM+es_ES+it_IT+pt_PT+nl_NL лежат
// в подкаталоге dicts рядом с бинарем (копируются из app.pro,
// в поставку через INSTALLS).
// Слово считается верным если оно есть ХОТЯ БЫ В ОДНОМ активном
// словаре: в заметках языки вперемешку, раскладка не важна.
// Сюда же свой список слов пользователя (файл рядом с conf.ini).
// Активные языки читаются живьем из настроек редактора, поэтому
// переключение галок применяется без перезапуска и без обновления
// подсветки вручную: следующий проход хайлайтера все пересчитает.
// Работает только в GUI-потоке: хайлайтер зовет синхронно,
// поиск Hunspell хешовый и быстрый

class Hunspell;

class SpellChecker : public QObject
{
    Q_OBJECT

public:

    explicit SpellChecker(QObject *parent=nullptr,
                          const QString &dictDirOverride=QString(),
                          const QString &customPathOverride=QString());

    virtual ~SpellChecker(void);

    // Коды поддерживаемых языков в каноническом порядке.
    // Словари лежат как <stem>.aff/.dic (см. dictStem)
    static QStringList supportedLanguages(void);

    // Стем файлов словаря для кода языка: ru->ru_RU и т.д.
    static QString dictStem(const QString &code);

    // Активные языки: переопределение из тестов или живьем
    // из настроек редактора. Пусто значит все выключены
    QStringList activeLanguages(void) const;
    void setActiveLanguages(const QStringList &langs);

    // Хотя бы один активный словарь загружен. Иначе проверка молча
    // выключена: все слова считаются верными, подсказок нет
    bool isAvailable(void) const;

    // Слово верно если есть в любом активном словаре или в своем списке.
    // Пустое слово верно всегда, вызовы только для буквенных кусков
    bool isCorrect(const QString &word);

    // Варианты исправления из активных словарей, без дублей.
    // Первым словарь по письменности слова (кириллица->ru,
    // армянский->hy, остальное->en), дальше остальные по порядку
    QStringList suggest(const QString &word, int maxCount=5);

    // Добавить слово в свой список (сразу и в файл, и в память)
    void addCustomWord(const QString &word);

    // Свой список слов целиком (для тестов и диагностики)
    QStringList customWords(void) const;

    // Каталог словарей: подкаталог dicts рядом с бинарем.
    // Установленное приложение кладет их туда же через INSTALLS
    static QString dictDir(void);

private:

    // Ленивая загрузка движка и словарей при первом обращении:
    // конструктор QObject'а не должен тормозить старт редактора
    // на чтение мегабайтных словарей. Догружает языки, включенные
    // позже: выгружения назад нет, только память
    void ensureInit(void);

    // Путь файла своего списка: рядом с conf.ini
    static QString customWordsPath(void);

    void loadCustomWords(void);
    void saveCustomWords(void) const;

    // Переопределения путей для тестов: иначе тест уперся бы
    // в AppContext и в боевые словари на 18 МБ
    QString dictDirOverride;
    QString customPathOverride;

    // Переопределение активных языков для тестов: пустой флаг
    // hasActiveOverride значит читать живьем из настроек
    QStringList activeOverride;
    bool hasActiveOverride=false;

    // Загруженные движки по коду языка и языки с кончившимися
    // файлами (чтобы не предупреждать на каждое слово)
    QMap<QString, Hunspell *> checkers;
    QSet<QString> attempted;

    // Свой список в нижнем регистре: сравнение без учета регистра
    QSet<QString> customLower;
    bool customLoaded=false;
};

#endif /* _SPELLCHECKER_H_ */
