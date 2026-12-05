#include <QApplication>
#include <QTranslator>
#include <QLibraryInfo>
#include <QLocale>
#include <QDebug>

#include "LanguageHelper.h"


QString LanguageHelper::m_currentLanguage="";


// Стандартный Qt-переводчик (тексты OK/Cancel и других
// стандартных кнопок). Живет статически рядом с основным,
// переключается вместе с ним в switchLanguage
static QTranslator *qtTranslator=nullptr;


// Установить (или снять) Qt-переводчик под код языка интерфейса.
// Сначала пробуется точный код ("qt_es"), затем полное имя локали
// ("qt_zh_CN" для кода "zh"). При неудаче переводчик снимается:
// стандартные кнопки остаются английскими
static void switchQtTranslator(const QString &langCode)
{
    if(qtTranslator!=nullptr)
    {
        qApp->removeTranslator(qtTranslator);
        delete qtTranslator;
        qtTranslator=nullptr;
    }

    if(langCode.isEmpty() || langCode=="en")
        return;

    qtTranslator=new QTranslator(qApp);

    QString translationsPath=QLibraryInfo::location(QLibraryInfo::TranslationsPath);

    if(qtTranslator->load(QStringLiteral("qt_")+langCode, translationsPath))
    {
        qApp->installTranslator(qtTranslator);
        return;
    }

    // Полное имя локали: zh -> zh_CN (файл qt_zh_CN.qm)
    QString localeName=QLocale(langCode).name();

    if(!localeName.isEmpty() &&
       qtTranslator->load(QStringLiteral("qt_")+localeName, translationsPath))
    {
        qApp->installTranslator(qtTranslator);
        return;
    }

    qDebug() << "LanguageHelper: no Qt translations for" << langCode
             << "- standard buttons stay English";

    delete qtTranslator;
    qtTranslator=nullptr;
}


bool LanguageHelper::switchLanguage(const QString &langCode)
{
    static QTranslator *translator=nullptr;

    // Старый переводчик снимается всегда: иначе строки смешиваются
    if(translator!=nullptr)
    {
        qApp->removeTranslator(translator);
        delete translator;
        translator=nullptr;
    }

    m_currentLanguage="en";

    // Английский исходный: переводчик не нужен.
    // Qt-переводчик тоже снимается: кнопки следуют за языком интерфейса
    if(langCode.isEmpty() || langCode=="en")
    {
        switchQtTranslator(langCode);
        return true;
    }

    translator=new QTranslator(qApp);

    QString langFileName=":/resource/translations/mytetra_"+langCode+".qm";

    if(!translator->load(langFileName))
    {
        qWarning() << "LanguageHelper: cant load" << langFileName;
        delete translator;
        translator=nullptr;
        switchQtTranslator(QString());
        return false;
    }

    qApp->installTranslator(translator);
    m_currentLanguage=langCode;

    switchQtTranslator(langCode);

    return true;
}


QString LanguageHelper::currentLanguage(void)
{
    return m_currentLanguage;
}
