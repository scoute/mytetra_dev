#ifndef _SPELLCHECKER_H_
#define _SPELLCHECKER_H_

#include <QObject>
#include <QString>
#include <QStringList>
#include <QSet>

// Проверка орфографии сразу по двум словарям (см. 265).
// Движок Hunspell 1.7.2 вендором в thirdParty/hunspell, словари
// ru_RU + en_US лежат в подкаталоге dicts рядом с бинарем
// (копируются из app.pro, в поставку через INSTALLS).
// Слово считается верным если оно есть ХОТЯ БЫ В ОДНОМ словаре:
// в заметках языки вперемешку, раскладка не важна. Сюда же свой
// список слов пользователя (файл рядом с conf.ini).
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

    // Оба словаря загружены и движок готов. Иначе проверка молча
    // выключена: все слова считаются верными, подсказок нет
    bool isAvailable(void) const;

    // Слово верно если есть в любом словаре или в своем списке.
    // Пустое слово верно всегда, вызовы только для буквенных кусков
    bool isCorrect(const QString &word);

    // Варианты исправления из обоих словарей, без дублей.
    // Первым словарь по письменности слова (кириллица->ru),
    // иначе русские подсказки шумели бы в английских опечатках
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
    // на чтение мегабайтных словарей
    void ensureInit(void);

    // Путь файла своего списка: рядом с conf.ini
    static QString customWordsPath(void);

    void loadCustomWords(void);
    void saveCustomWords(void) const;

    // Переопределения путей для тестов: иначе тест уперся бы
    // в AppContext и в боевые словари на 4 МБ
    QString dictDirOverride;
    QString customPathOverride;

    bool initialized=false;
    Hunspell *ruChecker=nullptr;
    Hunspell *enChecker=nullptr;

    // Свой список в нижнем регистре: сравнение без учета регистра
    QSet<QString> customLower;
};

#endif /* _SPELLCHECKER_H_ */
