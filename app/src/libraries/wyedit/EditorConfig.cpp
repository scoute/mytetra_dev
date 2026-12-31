#include <QFileInfo>
#include <QtGlobal>
#include <QtDebug>
#include <QTextCodec>
#include <algorithm>

#include "EditorConfig.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/helpers/LinkHelper.h"
#include "libraries/AppContext.h"
#include "libraries/ActionLogger.h"


// Конструктор объекта хранения настроек редактора
EditorConfig::EditorConfig(QString config_file_name, QWidget *parent) : QWidget(parent)
{
    Q_UNUSED(parent)

    // Информация о файле настроек редактора
    QFileInfo fileinfo(config_file_name);

    // Проверяется, есть ли файл конфигурации
    if(fileinfo.exists()==false)
        criticalError("Editor config file "+config_file_name+" not found.");

    // Проверяется, доступен ли файл конфигурации на чтение или запись
    if(fileinfo.isWritable()==false || fileinfo.isReadable()==false)
        criticalError("Editor config file "+config_file_name+" not writable or readable. Please check file permission.");

    // Полное имя файла конфигурации разбивается на путь и имя файла
    QString file_name=fileinfo.fileName();
    QString file_dir =fileinfo.path();

    // Создается объект работы с конфигурацией редактора
    conf=new QSettings(config_file_name, QSettings::IniFormat, this);
    conf->setIniCodec( QTextCodec::codecForName("UTF-8") );
    // conf->setPath(QSettings::IniFormat,QSettings::UserScope,file_dir);
    // conf->setPath(QSettings::IniFormat,QSettings::SystemScope,file_dir);

    // Вызываются действия для обновления конфига
    update_version_process();
}


// Деструктор объекта настройки редактора
EditorConfig::~EditorConfig()
{
    qDebug() << "Save editor config file";
    conf->sync();
}


void EditorConfig::sync(void)
{
    conf->sync();
}


// Живой QSettings конфига редактора для пакетных операций
QSettings *EditorConfig::settingsHandle(void)
{
    return conf;
}


// Получение параметра по имени в виде строки с проверкой его существования.
// Отсутствующий или пустой известный параметр подменяется дефолтом
// из актуальной таблицы (ключ мог потеряться из чужого editorconf.ini
// или усечься значением): падение на старте заменено предупреждением
// и счетчиком гниения, как в AppConfig::get_parameter (см. 512).
// Неизвестное имя по-прежнему роняет программу - это ошибка программиста
QString EditorConfig::get_parameter(QString name)
{
    QString t=conf->value(name).toString();

    if(t.length()!=0)
        return t;

    QStringList actualTable=get_actual_parameter_table(true);

    if(!getParameterTypeFromTable(name, actualTable).isEmpty())
    {
        QString defValue=getParameterDefaultValueFromTable(name, actualTable);
        qWarning() << "In editor config not found parameter" << name << ", using default value:" << defValue;

        // Счетчик гниения конфига: первое срабатывание по имени уходит
        // в actionLog (дальше только счетчик, чтобы не спамить).
        // addAction безопасен до init() логгера: молча ничего не пишет
        ++m_fallbackTotal;
        const bool firstHit=!m_fallbackHits.contains(name);
        m_fallbackHits[name]=m_fallbackHits.value(name, 0)+1;
        if(firstHit)
            AppContext::instance().actionLogger()->addAction(
                QStringLiteral("configFallback"),
                {{"name", name}, {"defaultValue", defValue}});

        return defValue;
    }

    criticalError("In editor config not found parameter " + name);

    return QString();
}


int EditorConfig::get_configFallbackCount(void) const
{
    return m_fallbackTotal;
}


QMap<QString, int> EditorConfig::get_configFallbackHits(void) const
{
    return m_fallbackHits;
}


QStringList EditorConfig::get_actual_parameter_table(bool withEndSignature)
{
    // Актуальная таблица = последняя по номеру версии.
    // При добавлении get_parameter_table_N поменять здесь один вызов
    return get_parameter_table_53(withEndSignature);
}


QString EditorConfig::getParameterTypeFromTable(QString parameterName, QStringList table)
{
    for(int i=0; i<(table.length()/3); i++)
    {
        QString name=table.at(i*3+0);

        if(name==parameterName)
            return table.at(i*3+1);
    }

    return QString();
}


QString EditorConfig::getParameterDefaultValueFromTable(QString parameterName, QStringList table)
{
    for(int i=0; i<(table.length()/3); i++)
    {
        QString name=table.at(i*3+0);

        if(name==parameterName)
            return table.at(i*3+2);
    }

    return QString();
}


QString EditorConfig::get_default_font(void)
{
    return get_parameter("default_font");
}


void EditorConfig::set_default_font(QString fontName)
{
    conf->setValue("default_font",fontName);
}


int EditorConfig::get_default_font_size(void)
{
    int n=get_parameter("default_font_size").toInt();

    if(n==0)return 10;
    else    return n;
}


void EditorConfig::set_default_font_size(int size)
{
    conf->setValue("default_font_size",size);
}


// ------------------------------
// Настройки моноширинного шрифта
// ------------------------------

QString EditorConfig::get_monospace_font(void)
{
    return get_parameter("monospace_font");
}


void EditorConfig::set_monospace_font(QString fontName)
{
    conf->setValue("monospace_font",fontName);
}


int EditorConfig::get_monospace_font_size(void)
{
    int n=get_parameter("monospace_font_size").toInt();

    if(n==0)
        return 10;
    else
        return n;
}


void EditorConfig::set_monospace_font_size(int size)
{
    conf->setValue("monospace_font_size",size);
}


bool EditorConfig::get_monospace_font_size_apply(void)
{
    if(get_parameter("monospace_font_size_apply").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_monospace_font_size_apply(bool i)
{
    if(i==true)
        conf->setValue("monospace_font_size_apply", 1);
    else
        conf->setValue("monospace_font_size_apply", 0);
}


// -----------------------------
// Настройки форматирования кода
// -----------------------------

QString EditorConfig::get_code_font(void)
{
    return get_parameter("code_font");
}


void EditorConfig::set_code_font(QString fontName)
{
    conf->setValue("code_font",fontName);
}


int EditorConfig::get_code_font_size(void)
{
    int n=get_parameter("code_font_size").toInt();

    if(n==0)
        return 10;
    else
        return n;
}


void EditorConfig::set_code_font_size(int size)
{
    conf->setValue("code_font_size",size);
}


bool EditorConfig::get_code_font_size_apply(void)
{
    if(get_parameter("code_font_size_apply").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_code_font_size_apply(bool i)
{
    if(i==true)
        conf->setValue("code_font_size_apply", 1);
    else
        conf->setValue("code_font_size_apply", 0);
}


QString EditorConfig::get_code_font_color(void)
{
    return get_parameter("code_font_color");
}


void EditorConfig::set_code_font_color(QString color)
{
    QColor saveColor(color);

    // Если сохраняема строка действительно содержит закодированный цвет
    if(saveColor.isValid())
        conf->setValue("code_font_color", color);
}


// Цвет внешних ссылок (http, файлы, относительные).
// Невалидное/пустое значение читается как дефолт палитры
QString EditorConfig::get_linkColorExternal(void)
{
    const QString color=get_parameter("linkColorExternal");

    if(QColor(color).isValid())
        return color;

    return QStringLiteral("#0066CC");
}


void EditorConfig::set_linkColorExternal(QString color)
{
    QColor saveColor(color);

    if(saveColor.isValid())
        conf->setValue("linkColorExternal", color);
}


// Цвет ссылок на другие заметки (mytetra://note/...)
QString EditorConfig::get_linkColorInternal(void)
{
    const QString color=get_parameter("linkColorInternal");

    if(QColor(color).isValid())
        return color;

    return QStringLiteral("#009900");
}


void EditorConfig::set_linkColorInternal(QString color)
{
    QColor saveColor(color);

    if(saveColor.isValid())
        conf->setValue("linkColorInternal", color);
}


// Цвет ссылок на разделы оглавления (mytetra://toc-go/...)
QString EditorConfig::get_linkColorTocGo(void)
{
    const QString color=get_parameter("linkColorTocGo");

    if(QColor(color).isValid())
        return color;

    return QStringLiteral("#800080");
}


void EditorConfig::set_linkColorTocGo(QString color)
{
    QColor saveColor(color);

    if(saveColor.isValid())
        conf->setValue("linkColorTocGo", color);
}


// Цвет ссылки по адресу. Служебные href сюда не передаются:
// isHrefInternal/isHrefTocGo их не опознают, и они честно
// упадут в ветку внешних. Вызывающий код их отфильтровывает сам
QColor EditorConfig::linkColorForHref(const QString &href)
{
    if(LinkHelper::isHrefInternal(href) || LinkHelper::isHrefBranch(href))
        return QColor(get_linkColorInternal());

    if(LinkHelper::isHrefTocGo(href))
        return QColor(get_linkColorTocGo());

    return QColor(get_linkColorExternal());
}


int EditorConfig::get_code_indent_size(void)
{
    int n=get_parameter("code_indent_size").toInt();

    if(n==0)
        return 10;
    else
        return n;
}


void EditorConfig::set_code_indent_size(int size)
{
    conf->setValue("code_indent_size",size);
}


bool EditorConfig::get_code_indent_size_apply(void)
{
    if(get_parameter("code_indent_size_apply").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_code_indent_size_apply(bool i)
{
    if(i==true)
        conf->setValue("code_indent_size_apply", 1);
    else
        conf->setValue("code_indent_size_apply", 0);
}


// ----------------------
// Настройки шага отступа
// ----------------------

int EditorConfig::get_indent_step(void)
{
    int n=get_parameter("indent_step").toInt();

    if(n==0)
        return 10;
    else
        return n;
}


void EditorConfig::set_indent_step(int i)
{
    conf->setValue("indent_step",i);
}


// -------------------------------------------
// Настройки размера табуляции для клавиши Tab
// -------------------------------------------

int EditorConfig::get_tab_size(void)
{
    int n=get_parameter("tab_size").toInt();

    if(n==0)
        return 4;
    else
        return n;
}


void EditorConfig::set_tab_size(int i)
{
    conf->setValue("tab_size",i);
}


// ---------------------------------------------------
// Непрозрачность фона плавающего содержания, проценты
// ---------------------------------------------------

int EditorConfig::get_floatTocOpacity(void)
{
    int n=get_parameter("float_toc_opacity").toInt();

    // Диапазон из настроек 10-90: меньше 10 фон нечитаем,
    // больше 90 перекрывает текст. Мусор из конфига режется
    if(n<10)
        return 10;

    if(n>90)
        return 90;

    return n;
}


void EditorConfig::set_floatTocOpacity(int i)
{
    conf->setValue("float_toc_opacity",i);
}


// -----------------------------------
// Цвет фона плавающего содержания
// -----------------------------------

QString EditorConfig::get_floatTocBgColor(void)
{
    QString color=get_parameter("float_toc_bgcolor");

    // Мусор из ручной правки конфига - назад дефолт
    if(!QColor(color).isValid())
        return QStringLiteral("#20242C");

    return QColor(color).name();
}


void EditorConfig::set_floatTocBgColor(QString color)
{
    conf->setValue("float_toc_bgcolor",color);
}


// -------------------------------------------
// Живая проверка орфографии в редакторе (см. 265)
// -------------------------------------------

bool EditorConfig::get_spellcheck_enabled(void)
{
    if(get_parameter("spellcheck_enabled").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_spellcheck_enabled(bool i)
{
    if(i==true)
        conf->setValue("spellcheck_enabled", 1);
    else
        conf->setValue("spellcheck_enabled", 0);
}


QStringList EditorConfig::get_spellcheck_langs(void)
{
    // Чтение напрямую из conf: пустое значение легально и значит
    // "все языки выключены". get_parameter() на пустом упал бы
    return conf->value("spellcheck_langs", QStringLiteral("ru,en")).toString().split(QStringLiteral(","),
                                                                                      Qt::SkipEmptyParts);
}


void EditorConfig::set_spellcheck_langs(const QStringList &langs)
{
    conf->setValue("spellcheck_langs", langs.join(QStringLiteral(",")));
}


// -------------------------------------------
// Счетчик для таймера обновления картинки формулы в редакторе формулы
// -------------------------------------------

int EditorConfig::getMathExpressionUpdateTime(void)
{
    int n = get_parameter("mathExpressionUpdateTime").toInt();

    return n==0 ? 1 : n;
}


void EditorConfig::setMathExpressionUpdateTime(int i)
{
    conf->setValue("mathExpressionUpdateTime",i);
}


// -----------------------------
// Координаты поискового диалога
// -----------------------------

QString EditorConfig::get_finddialog_geometry(void)
{
    return get_parameter("finddialog_geometry");
}


void EditorConfig::set_finddialog_geometry(QString geometry)
{
    conf->setValue("finddialog_geometry",geometry);
}



// ----------------------------------
// Расположение кнопок форматирования
// ----------------------------------

QString EditorConfig::get_tools_line_1(void)
{
    return get_parameter("tools_line_1");
}


void EditorConfig::set_tools_line_1(QString line)
{
    conf->setValue("tools_line_1",line);
}


QString EditorConfig::get_tools_line_2(void)
{
    return get_parameter("tools_line_2");
}


void EditorConfig::set_tools_line_2(QString line)
{
    conf->setValue("tools_line_2",line);
}


bool EditorConfig::get_expand_tools_lines(void)
{
    if(get_parameter("expand_tools_lines").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_expand_tools_lines(bool i)
{
    if(i==true)
        conf->setValue("expand_tools_lines", 1);
    else
        conf->setValue("expand_tools_lines", 0);
}


bool EditorConfig::get_hide_tools_lines(void)
{
    if(get_parameter("hide_tools_lines").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_hide_tools_lines(bool i)
{
    if(i==true)
        conf->setValue("hide_tools_lines", 1);
    else
        conf->setValue("hide_tools_lines", 0);
}


QString EditorConfig::get_imageSaveFormat(void)
{
    QString format=get_parameter("imageSaveFormat").toLower();

    if(format!="jpg" && format!="jpeg" && format!="png")
        format="png";

    return format;
}


void EditorConfig::set_imageSaveFormat(const QString &format)
{
    QString normalized=format.toLower();

    if(normalized!="jpg" && normalized!="jpeg" && normalized!="png")
        normalized="png";

    conf->setValue("imageSaveFormat", normalized);
}


QString EditorConfig::imageExtensionFor(const QImage &image)
{
    // У JPG нет альфа-канала: прозрачная картинка в JPG получила бы
    // черный фон, поэтому такие всегда идут в PNG
    if(!image.isNull() && image.hasAlphaChannel())
        return QStringLiteral("png");

    QString format=get_parameter("imageSaveFormat").toLower();

    if(format=="jpg" || format=="jpeg")
        return QStringLiteral("jpg");

    return QStringLiteral("png");
}


int EditorConfig::get_imageMaxSize(void)
{
    int size=get_parameter("imageMaxSize").toInt();

    if(size<0)
        size=0;

    return size;
}


void EditorConfig::set_imageMaxSize(int size)
{
    if(size<0)
        size=0;

    conf->setValue("imageMaxSize", size);
}


QImage EditorConfig::limitImageSize(const QImage &image)
{
    if(image.isNull())
        return image;

    const int limit=get_imageMaxSize();

    if(limit<=0)
        return image;

    if(qMax(image.width(), image.height())<=limit)
        return image;

    return image.scaled(limit, limit,
                        Qt::KeepAspectRatio,
                        Qt::SmoothTransformation);
}


// --------------------
// Номер версии конфига
// --------------------

int EditorConfig::get_config_version(void)
{
    if(conf->contains("version"))
        return conf->value("version").toInt();
    else
        return 0;
}


void EditorConfig::set_config_version(int i)
{
    conf->setValue("version",i);
}


// ------------------------------------
// Методы для обновления версии конфига
// ------------------------------------

void EditorConfig::update_version_process(void)
{
    int fromVersion=get_config_version();

    QList<QStringList (*)(bool)> parameterFunctions;

    parameterFunctions << nullptr; // Исторически счет версий идет с 1, поэтому, чтобы не запутаться, создается пустой нуливой элемент
    parameterFunctions << get_parameter_table_1;
    parameterFunctions << get_parameter_table_2;
    parameterFunctions << get_parameter_table_3;
    parameterFunctions << get_parameter_table_4;
    parameterFunctions << get_parameter_table_5;
    parameterFunctions << get_parameter_table_6;
    parameterFunctions << get_parameter_table_7;
    parameterFunctions << get_parameter_table_8;
    parameterFunctions << get_parameter_table_9;
    parameterFunctions << get_parameter_table_10;
    parameterFunctions << get_parameter_table_11;
    parameterFunctions << get_parameter_table_12;
    parameterFunctions << get_parameter_table_13;
    parameterFunctions << get_parameter_table_14;
    parameterFunctions << get_parameter_table_15;
    parameterFunctions << get_parameter_table_16;
    parameterFunctions << get_parameter_table_17;
    parameterFunctions << get_parameter_table_18;
    parameterFunctions << get_parameter_table_19;
    parameterFunctions << get_parameter_table_20;
    parameterFunctions << get_parameter_table_21;
    parameterFunctions << get_parameter_table_22;
    parameterFunctions << get_parameter_table_23;
    parameterFunctions << get_parameter_table_24;
    parameterFunctions << get_parameter_table_25;
    parameterFunctions << get_parameter_table_26;
    parameterFunctions << get_parameter_table_27;
    parameterFunctions << get_parameter_table_28;
    parameterFunctions << get_parameter_table_29;
    parameterFunctions << get_parameter_table_30;
    parameterFunctions << get_parameter_table_31;
    parameterFunctions << get_parameter_table_32;
    parameterFunctions << get_parameter_table_33;
    parameterFunctions << get_parameter_table_34;
    parameterFunctions << get_parameter_table_35;
    parameterFunctions << get_parameter_table_36;
    parameterFunctions << get_parameter_table_37;
    parameterFunctions << get_parameter_table_38;
    parameterFunctions << get_parameter_table_39;
    parameterFunctions << get_parameter_table_40;
    parameterFunctions << get_parameter_table_41;
    parameterFunctions << get_parameter_table_42;
    parameterFunctions << get_parameter_table_43;
    parameterFunctions << get_parameter_table_44;
    parameterFunctions << get_parameter_table_45;
    parameterFunctions << get_parameter_table_46;
    parameterFunctions << get_parameter_table_47;
    parameterFunctions << get_parameter_table_48;
    parameterFunctions << get_parameter_table_49;
    parameterFunctions << get_parameter_table_50;
    parameterFunctions << get_parameter_table_51;
    parameterFunctions << get_parameter_table_52;
    parameterFunctions << get_parameter_table_53;

    for(int i=1; i<parameterFunctions.count()-1; ++i)
        if(fromVersion<=i)
            update_version(i, i+1, (parameterFunctions.at(i))(true), (parameterFunctions.at(i+1))(true) );
}


QStringList EditorConfig::get_parameter_table_1(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    table << "default_font"                << "QString"    << "DejaVu Sans";
    table << "default_font_size"           << "int"        << "10";
    table << "monospace_font"              << "QString"    << "DejaVu Sans Mono";
    table << "monospace_font_size"         << "int"        << "10";
    table << "monospace_font_size_apply"   << "bool"       << "1";
    table << "monospace_indent_size"       << "int"        << "10";
    table << "monospace_indent_size_apply" << "bool"       << "1";
    table << "indent_step"                 << "int"        << "10";
    table << "finddialog_geometry"         << "QString"    << "";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_2(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 1
    table << get_parameter_table_1(false);

    // Удаляются неиспользуемые параметры
    table=remove_option(table, "monospace_indent_size");
    table=remove_option(table, "monospace_indent_size_apply");

    // Добавляются новые параметры
    table << "code_font"                   << "QString"    << "DejaVu Sans Mono";
    table << "code_font_size"              << "int"        << "10";
    table << "code_font_size_apply"        << "bool"       << "1";
    table << "code_indent_size"            << "int"        << "20";
    table << "code_indent_size_apply"      << "bool"       << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_3(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 2
    table << get_parameter_table_2(false);

    // Добавляются новые параметры
    table << "tools_line_1" << "QString" << "clear,separator,bold,italic,underline,separator,monospace,code,heading1,heading2,alignleft,aligncenter,alignright,alignwidth,fontselect,fontsize";
    table << "tools_line_2" << "QString" << " ";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_4(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 3
    table << get_parameter_table_3(false);

    // В параметр tools_line_2 добавляется "insert_image_from_file"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_5(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 4
    table << get_parameter_table_4(false);

    // Новые параметры
    table << "code_font_color" << "QString"    << "#6E120A";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_6(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 5
    table << get_parameter_table_5(false);

    // Новые параметры
    table << "expand_tools_lines" << "bool" << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_7(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 6
    table << get_parameter_table_6(false);

    // В параметр tools_line_2 добавляется "show_text"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_8(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 6
    table << get_parameter_table_7(false);

    // В параметр tools_line_1 добавляется "attach"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_9(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 8
    table << get_parameter_table_8(false);

    // В параметре tools_line_1 заменяется showhtml на reference, или просто добавляется reference если нет showhtml
    // В параметре tools_line_2 добавляется showhtml
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_10(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 9
    table << get_parameter_table_9(false);

    // В параметре tools_line_2 добавляется table_properties после createtable
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_11(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 10
    table << get_parameter_table_10(false);

    // В параметре tools_line_2 добавляется в конец кнопка fix_break_symbol
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_12(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 11
    table << get_parameter_table_11(false);

    // В параметре tools_line_1 добавляется кнопка text_only
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_13(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 12
    table << get_parameter_table_12(false);

    // В параметр tools_line_1 добавляется "math_expression"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_14(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 13
    table << get_parameter_table_13(false);

    // В параметр tools_line_1 добавляется "insert_horizontal_line"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_15(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 14
    table << get_parameter_table_14(false);

    // Добавляются новые параметры
    // размер табуляции (клавиша Tab)
    table << "tab_size" << "int" << "4";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_16(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 15
    table << get_parameter_table_15(false);

    // В параметр tools_line_1 добавляется "strikeout"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_17(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 16
    table << get_parameter_table_16(false);

    // В параметр tools_line_1 добавляется "sup"
    // В параметр tools_line_1 добавляется "sub"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_18(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 17
    table << get_parameter_table_17(false);

    // В параметр tools_line_1 добавляется "separator,undo,redo,separator"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_19(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 18
    table << get_parameter_table_18(false);

    // В параметр tools_line_2 добавляется "separator,fontcolor,backgroundcolor,separator"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_20(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 14
    table << get_parameter_table_19(false);

    // Добавляются новые параметры
    // время обновления картинки формулы (в секундах)
    table << "mathExpressionUpdateTime" << "int" << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_21(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 20
    table << get_parameter_table_20(false);

    // В параметрах tools_line_1 и tools_line_1 сменяются "fontselect" на "fontSelect"
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_22(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 21
    table << get_parameter_table_21(false);

    // В параметрах tools_line_1 и tools_line_1 изменяются все имена инструментов
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_23(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 22
    table << get_parameter_table_22(false);

    // В tools_line_1 добавляется кнопка секрета после reference
    // см. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_24(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 23.
    // Новых параметров нет, только докатка кнопки микрофона
    // в update_version_change_value()

    table << get_parameter_table_23(false);

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_25(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 24
    table << get_parameter_table_24(false);

    // Новый параметр: панель инструментов редактора скрыта целиком.
    // Кнопка toggleTools докатывается в update_version_change_value()

    table << "hide_tools_lines" << "bool" << "0";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_26(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 25.
    // Новых параметров нет, только докатка кнопки табов в пробелы
    // в update_version_change_value()

    table << get_parameter_table_25(false);

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_27(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 26
    table << get_parameter_table_26(false);

    // Формат сохранения новых картинок. Дефолт png: существующие базы
    // без ключа продолжают как раньше; новые профили получают jpg
    // из шаблонного editorconf.ini

    table << "imageSaveFormat" << "QString" << "png";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_28(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 27
    table << get_parameter_table_27(false);

    // Лимит длинной стороны новых картинок в пикселях, 0 — без ограничения.
    // Большие фото ужимаются при вставке (как в телегра-импорте)

    table << "imageMaxSize" << "int" << "1280";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_29(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 28
    table << get_parameter_table_28(false);

    // Мастер-тумблер изменения истинного размера файла картинки.
    // Выключено: кнопка в диалоге свойств не показывается вообще

    table << "allowTrueImageResize" << "bool" << "0";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_30(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 29
    table << get_parameter_table_29(false);

    // Последние цвета текста и фона + применение их по клику.
    // Пусто — цвет еще ни разу не выбирали

    table << "lastFontColor" << "QString" << "";
    table << "lastBackgroundColor" << "QString" << "";
    table << "applyLastColorOnClick" << "bool" << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_31(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 30
    table << get_parameter_table_30(false);

    // Недавние шрифты одной строкой через ";".
    // Пусто — шрифты из списка еще не применяли

    table << "recentFonts" << "QString" << "";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_32(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 31
    table << get_parameter_table_31(false);

    // Недавние спецсимволы одной строкой через перевод строки.
    // Пусто — символы еще не вставляли

    table << "recentSymbols" << "QString" << "";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_33(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 32
    table << get_parameter_table_32(false);

    // Новых ключей нет. Версия нужна чтобы переставить кнопки тулбара:
    // secret между code и textOnly, micRecord после textOnly,
    // specialChar после mathExpression. toggleTools и tabsToSpaces
    // на этом шаге только убираются со своих мест, расставляются
    // они на версии 34. См. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_34(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 33
    table << get_parameter_table_33(false);

    // Новых ключей нет. Версия расставляет убранные на версии 33
    // кнопки по новым местам: tabsToSpaces перед bold (линейка 1),
    // toggleTools после fixBreakSymbol (линейка 2).
    // См. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_35(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 34
    table << get_parameter_table_34(false);

    // Новых ключей нет. Версия доделывает расстановку: secret за
    // backgroundColor, а settings, expandEditArea и toAttach —
    // между fixBreakSymbol и toggleTools (все на линейке 2).
    // См. метод update_version_change_value()

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_36(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 35
    table << get_parameter_table_35(false);

    // Ссылка-кнопка [copy] в строке маркера блока кода.
    // Чистое добавление ключа: update_version_change_value() не трогается

    table << "code_copy_link_enable" << "bool" << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_37(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 36
    table << get_parameter_table_36(false);

    // Ключ code_copy_link_enable убран: тумблер выпилен,
    // ссылка-кнопка [copy] ставится всегда. Удаление идет
    // штатным remove_option, конфиги чистятся при миграции

    table=remove_option(table, "code_copy_link_enable");

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_38(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 37
    table << get_parameter_table_37(false);

    // Новых ключей нет: версия нужна, чтобы правилом 37->38
    // (см. update_version_change_value) дотянуть кнопки
    // heading1,heading2 в tools_line_1 существующих конфигов

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_39(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 38
    table << get_parameter_table_38(false);

    // Новых ключей нет: версия нужна, чтобы правилом 38->39
    // (см. update_version_change_value) схлопнуть кнопки
    // heading1,heading2 в одну выпадашку heading

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_40(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 39
    table << get_parameter_table_39(false);

    // Видимость панели структуры. Дефолт скрыта: место в редакторе
    // не у всех широкое, показывается кнопкой за ссылкой

    table << "structure_panel_visible" << "bool" << "0";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_41(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 40
    table << get_parameter_table_40(false);

    // Новых ключей нет: версия нужна, чтобы правилом 40->41
    // (см. update_version_change_value) дотянуть кнопку
    // оглавления toc за кнопкой структуры

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_42(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 41
    table << get_parameter_table_41(false);

    // Новых ключей нет: версия нужна, чтобы правилом 41->42
    // (см. update_version_change_value) убрать кнопку скрытия панели
    // toggleTools с тулбара (остается хоткей и пункт меню Вид) и
    // переставить heading,toc,structure на вторую линейку

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_43(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 42
    table << get_parameter_table_42(false);

    // История использования шрифтов "Family=count;..." для топ-10
    // недавних по частоте. Чистое добавление ключа:
    // update_version_change_value() не трогается

    table << "recentFontsUsage" << "QString" << "";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_44(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 43
    table << get_parameter_table_43(false);

    // Цвета внешних и внутренних ссылок. Синий/зеленый по умолчанию:
    // читаются и на светлой, и на темной теме. Чистое добавление ключей:
    // update_version_change_value() не трогается

    table << "linkColorExternal" << "QString" << "#0066CC";
    table << "linkColorInternal" << "QString" << "#009900";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_45(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 44
    table << get_parameter_table_44(false);

    // Цвет ссылок на разделы оглавления (mytetra://toc-go/...).
    // Чистое добавление ключа: update_version_change_value() не трогается

    table << "linkColorTocGo" << "QString" << "#800080";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_46(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 45
    table << get_parameter_table_45(false);

    // Закрывать окно спецсимволов после вставки символа.
    // Чистое добавление ключа: update_version_change_value() не трогается

    table << "specialCharCloseOnInsert" << "bool" << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_47(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 46
    table << get_parameter_table_46(false);

    // Ключ structure_panel_visible убран: боковая панель структуры
    // заменена плавающим содержанием, настройке нечего хранить.
    // Удаление идет штатным remove_option, конфиги чистятся при миграции

    table=remove_option(table, "structure_panel_visible");

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_48(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 47
    table << get_parameter_table_47(false);

    // Новых ключей нет: только кнопка разрыва страницы в tools_line_1.
    // Миграция - в update_version_change_value(), версия бампится
    // чтобы миграция доехала до существующих конфигов

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_49(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 48
    table << get_parameter_table_48(false);

    // Новые параметры
    table << "float_toc_opacity" << "int" << "50";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_50(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 49
    table << get_parameter_table_49(false);

    // Новых ключей нет: дефолт float_toc_opacity 50 -> 60 правится
    // миграцией в update_version_change_value(), версия бампится
    // чтобы миграция доехала до существующих конфигов

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_51(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 50
    table << get_parameter_table_50(false);

    // Новые параметры
    table << "float_toc_bgcolor" << "QString" << "#20242C";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_52(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 51
    table << get_parameter_table_51(false);

    // Новые параметры.
    // Проверка орфографии в редакторе (см. 265).
    // Чистое добавление ключа: update_version_change_value() не трогается
    table << "spellcheck_enabled" << "bool" << "1";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_parameter_table_53(bool withEndSignature)
{
    // Таблица параметров
    // Имя, Тип, Значение на случай когда в конфиге параметра прочему-то нет
    QStringList table;

    // Старые параметры, аналогичные версии 52
    table << get_parameter_table_52(false);

    // Новые параметры.
    // Языки проверки орфографии через запятую (см. 270).
    // Чистое добавление ключа: update_version_change_value() не трогается
    table << "spellcheck_langs" << "QString" << "ru,en";

    if(withEndSignature)
        table << "0" << "0" << "0";

    return table;
}


QStringList EditorConfig::get_recentSymbols(void)
{
    // Пустая строка — легальное "пусто", чтения напрямую:
    // get_parameter() считает пустоту ошибкой
    return conf->value("recentSymbols").toString().split("\n", Qt::SkipEmptyParts);
}


void EditorConfig::add_recentSymbol(const QString &symbol)
{
    if(symbol.isEmpty())
        return;

    QStringList list=get_recentSymbols();
    list.removeAll(symbol);
    list.prepend(symbol);

    set_recentSymbols(list);
}


void EditorConfig::set_recentSymbols(const QStringList &symbols)
{
    QStringList list=symbols;

    list.removeAll(QString());

    while(list.size()>20)
        list.removeLast();

    conf->setValue("recentSymbols", list.join("\n"));
}


QStringList EditorConfig::get_recentFonts(void)
{
    // Топ-10 по частоте из истории использования. Пустая история —
    // легальное "пусто", плюс ленивая миграция старого списка
    // recentFonts (порядок списка = давность, счетчик 1 каждому)
    const QString usage=get_recentFontsUsage();

    if(usage.isEmpty())
    {
        const QStringList legacy=conf->value("recentFonts").toString().split(";", Qt::SkipEmptyParts);

        if(!legacy.isEmpty())
        {
            QStringList seeded;
            foreach(const QString &family, legacy)
                if(!family.isEmpty())
                    seeded << family+QStringLiteral("=1");

            set_recentFontsUsage(seeded.join(";"));
        }

        return legacy.mid(0, 10);
    }

    QStringList result;
    foreach(const QString &entry, usage.split(";", Qt::SkipEmptyParts))
    {
        const QString family=entry.section("=", 0, 0);

        if(!family.isEmpty())
            result << family;

        if(result.size()>=10)
            break;
    }

    return result;
}


// Использование шрифта (выбор из списка или шрифт под курсором):
// счетчик растет, список переупорядочивается по частоте,
// равные — свежие выше. Хранится с запасом (30), показывается топ-10
void EditorConfig::noteFontUsed(const QString &family)
{
    if(family.isEmpty())
        return;

    QList<QPair<QString, int>> stats;
    foreach(const QString &entry, get_recentFontsUsage().split(";", Qt::SkipEmptyParts))
    {
        const QString name=entry.section("=", 0, 0);
        const int count=entry.section("=", 1, 1).toInt();

        if(!name.isEmpty())
            stats << qMakePair(name, qMax(count, 1));
    }

    bool found=false;
    for(int i=0; i<stats.size(); ++i)
        if(stats.at(i).first==family)
        {
            stats[i].second++;
            stats.move(i, 0);
            found=true;
            break;
        }

    if(!found)
        stats.prepend(qMakePair(family, 1));

    std::stable_sort(stats.begin(), stats.end(),
                     [](const QPair<QString, int> &a, const QPair<QString, int> &b)
                     { return a.second>b.second; });

    while(stats.size()>30)
        stats.removeLast();

    QStringList packed;
    foreach(const auto &item, stats)
        packed << item.first+QStringLiteral("=")+QString::number(item.second);

    set_recentFontsUsage(packed.join(";"));

    QStringList top;
    for(int i=0; i<stats.size() && i<10; ++i)
        top << stats.at(i).first;

    set_recentFonts(top);
}


void EditorConfig::add_recentFont(const QString &family)
{
    // Явный выбор шрифта — тоже использование
    noteFontUsed(family);
}


void EditorConfig::set_recentFonts(const QStringList &families)
{
    QStringList list=families;

    list.removeAll(QString());

    while(list.size()>10)
        list.removeLast();

    conf->setValue("recentFonts", list.join(";"));
}


QString EditorConfig::get_recentFontsUsage(void)
{
    // Пустая строка — легальное "пусто", чтения напрямую:
    // get_parameter() считает пустоту ошибкой
    return conf->value("recentFontsUsage").toString();
}


void EditorConfig::set_recentFontsUsage(const QString &usage)
{
    conf->setValue("recentFontsUsage", usage);
}


bool EditorConfig::get_allowTrueImageResize(void)
{
    if(get_parameter("allowTrueImageResize").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_allowTrueImageResize(bool allow)
{
    if(allow==true)
        conf->setValue("allowTrueImageResize", 1);
    else
        conf->setValue("allowTrueImageResize", 0);
}


bool EditorConfig::get_specialCharCloseOnInsert(void)
{
    if(get_parameter("specialCharCloseOnInsert").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_specialCharCloseOnInsert(bool close)
{
    if(close==true)
        conf->setValue("specialCharCloseOnInsert", 1);
    else
        conf->setValue("specialCharCloseOnInsert", 0);
}


QString EditorConfig::get_lastFontColor(void)
{
    // Пустая строка — легальное "цвета еще нет", поэтому чтения
    // напрямую из конфига: get_parameter() считает пустоту ошибкой
    return conf->value("lastFontColor").toString();
}


void EditorConfig::set_lastFontColor(const QString &color)
{
    conf->setValue("lastFontColor", color);
}


QString EditorConfig::get_lastBackgroundColor(void)
{
    // Пустая строка — легальное "цвета еще нет", поэтому чтения
    // напрямую из конфига: get_parameter() считает пустоту ошибкой
    return conf->value("lastBackgroundColor").toString();
}


void EditorConfig::set_lastBackgroundColor(const QString &color)
{
    conf->setValue("lastBackgroundColor", color);
}


bool EditorConfig::get_applyLastColorOnClick(void)
{
    if(get_parameter("applyLastColorOnClick").toInt()==1)
        return true;
    else
        return false;
}


void EditorConfig::set_applyLastColorOnClick(bool apply)
{
    if(apply==true)
        conf->setValue("applyLastColorOnClick", 1);
    else
        conf->setValue("applyLastColorOnClick", 0);
}


// Метод разрешения конфликтов если исходные и конечные типы не совпадают
// Должен включать в себя логику обработки только тех параметров
// и только для тех версий конфигов, которые действительно
// должны поменять тип. Если для принятых параметров не будет
// обработки, это значит что что-то сделано программистом не так
// и нужно дорабатывать код
QString EditorConfig::update_version_allowcollision(int versionFrom,
                                                    int versionTo,
                                                    QString name,
                                                    QString fromType,
                                                    QString fromValue,
                                                    QString toType,
                                                    QString toValue)
{
    criticalError("Error while update config version \nFrom: "+(QString::number(versionFrom))+
                  "\nTo: "+(QString::number(versionTo))+
                  "\nName: "+name+
                  "\nFrom type: "+fromType+
                  "\nFrom value: "+fromValue+
                  "\nTo type: "+toType+
                  "\nTo value: "+toValue);

    return QString();
}


// Метод изменения значения при неоходимости
// Тут находятся исключительные случаи
// В общем случае метод сохраняет предыдущее значение
QString EditorConfig::update_version_change_value(int versionFrom,
                                                  int versionTo,
                                                  QString name,
                                                  QString fromValue,
                                                  QString toValue)
{
    Q_UNUSED(toValue)

    QString result=fromValue;

    if(versionFrom==3 && versionTo==4 && name=="tools_line_2")
    {
        if(!result.contains("insert_image_from_file"))
            result=result+",insert_image_from_file";
    }

    if(versionFrom==6 && versionTo==7 && name=="tools_line_2")
    {
        if(!result.contains("show_text"))
            result=result+",show_text";
    }

    if(versionFrom==7 && versionTo==8 && name=="tools_line_1")
    {
        if(!result.contains("attach"))
            result=result+",attach";
    }

    if(versionFrom==8 && versionTo==9)
    {
        if(name=="tools_line_1")
        {
            if(result.contains("showhtml"))
                result.replace("showhtml", "reference");
            else
                result=result+",reference";
        }


        if(name=="tools_line_2")
            if(!result.contains("showhtml"))
                result=result+",showhtml";
    }


    if(versionFrom==9 && versionTo==10)
        if(name=="tools_line_2")
            if(!result.contains("table_properties"))
            {
                if(result.contains("createtable"))
                    result.replace("createtable", "createtable,table_properties");
                else
                    result=result+",table_properties";
            }

    if(versionFrom==10 && versionTo==11)
        if(name=="tools_line_2")
            if(!result.contains("fix_break_symbol"))
                result=result+",fix_break_symbol";

    if(versionFrom==11 && versionTo==12)
        if(name=="tools_line_1")
            if(!result.contains("table_properties"))
            {
                if(result.contains("code"))
                    result.replace("code", "code,text_only");
                else
                    result=result+",text_only";
            }

    if(versionFrom==12 && versionTo==13)
        if(name=="tools_line_1")
            if(!result.contains("math_expression"))
            {
                if(result.contains("insert_image_from_file"))
                    result.replace("insert_image_from_file", "insert_image_from_file,math_expression");
                else
                    result=result+",math_expression";
            }

    if(versionFrom==13 && versionTo==14)
        if(name=="tools_line_1")
        {
            if(!result.contains("insert_horizontal_line"))
            {
                if(result.contains("insert_image_from_file"))
                    result.replace("insert_image_from_file", "insert_image_from_file,insert_horizontal_line");
                else
                    result=result+",insert_horizontal_line";
            }
        }

    if(versionFrom==15 && versionTo==16)
        if(name=="tools_line_1")
        {
            if(!result.contains("strikeout"))
            {
                if(result.contains("underline"))
                    result.replace("underline", "underline,strikeout");
                else
                    result=result+",strikeout";
            }
        }

    if(versionFrom==16 && versionTo==17)
        if(name=="tools_line_1")
        {
            if(!result.contains("sup") && !result.contains("sub"))
            {
                if(result.contains("underline"))
                    result.replace("underline", "underline,sup,sub");
                else
                    result=result+",sup,sub";
            }
        }

    if(versionFrom==17 && versionTo==18)
        if(name=="tools_line_1")
        {
            if(!result.contains("undo") && !result.contains("redo"))
            {
                if(result.contains("clear"))
                    result.replace("clear", "clear,separator,undo,redo,separator");
                else
                    result=result+",separator,undo,redo,separator";
            }
        }


    if(versionFrom==18 && versionTo==19)
        if(name=="tools_line_2")
        {
            if(!result.contains("fontcolor") && !result.contains("backgroundcolor"))
            {
                if(result.contains("fontsize"))
                    result.replace("fontsize", "fontsize,separator,fontcolor,backgroundcolor,separator");
                else
                    result=result+",separator,fontcolor,backgroundcolor,separator";
            }
            else
            {
                if(result.contains("fontcolor"))
                    result.replace("fontcolor", "fontcolor,backgroundcolor,separator");
                else
                    result=result+",backgroundcolor,separator";
            }
        }

    if(versionFrom==20 && versionTo==21)
        if(name=="tools_line_1" or name=="tools_line_2")
        {
            if(result.contains("fontselect"))
            {
                result.replace("fontselect", "fontSelect");
            }
        }

    if(versionFrom==21 && versionTo==22)
        if(name=="tools_line_1" or name=="tools_line_2")
        {
            QMap<QString, QString> names;

            names["fontselect"]="fontSelect";
            names["aligncenter"]="alignCenter";
            names["alignleft"]="alignLeft";
            names["alignright"]="alignRight";
            names["alignwidth"]="alignWidth";
            names["attach"]="toAttach";
            names["backgroundcolor"]="backgroundColor";
            names["createtable"]="createTable";
            names["dotlist"]="dotList";
            names["expand_edit_area"]="expandEditArea";
            names["expand_tools_lines"]="expandToolsLines";
            names["find_in_base"]="findInBase";
            names["findtext"]="findText";
            names["fix_break_symbol"]="fixBreakSymbol";
            names["fontcolor"]="fontColor";
            names["fontselect"]="fontSelect";
            names["fontsize"]="fontSize";
            names["indentminus"]="indentMinus";
            names["indentplus"]="indentPlus";
            names["insert_horizontal_line"]="insertHorizontalLine";
            names["insert_image_from_file"]="insertImageFromFile";
            names["open_image"]="openImage";
            names["mic_record"]="micRecord";
            names["math_expression"]="mathExpression";
            names["numericlist"]="numericList";
            names["showformatting"]="showFormatting";
            names["showhtml"]="showHtml";
            names["show_text"]="showText";
            names["sub"]="subscript";
            names["sup"]="superscript";
            names["text_only"]="textOnly";
            names["table_add_col"]="tableAddCol";
            names["table_add_row"]="tableAddRow";
            names["table_merge_cells"]="tableMergeCells";
            names["table_properties"]="tableProperties";
            names["table_remove_col"]="tableRemoveCol";
            names["table_remove_row"]="tableRemoveRow";
            names["table_split_cell"]="tableSplitCell";

            for (auto key: names.keys())
            {
              auto value=names.value(key);

              result.replace(key, value);
            }
        }

    if(versionFrom==22 && versionTo==23)
        if(name=="tools_line_1")
        {
            // Кнопка секрета после reference, как в штатной поставке
            if(!result.contains("secret"))
            {
                if(result.contains("reference"))
                    result.replace("reference", "reference,secret");
                else if(result.contains("code"))
                    result.replace("code", "code,secret");
                else
                    result=result+",secret";
            }

            // Кнопка открытия картинки после вставки картинки.
            // Своих кнопок миграция не трогает и не дублирует
            if(!result.contains("open_image") && !result.contains("openImage"))
            {
                if(result.contains("insert_image_from_file"))
                    result.replace("insert_image_from_file", "insert_image_from_file,open_image");
                else if(result.contains("insertImageFromFile"))
                    result.replace("insertImageFromFile", "insertImageFromFile,openImage");
                else
                    result=result+",open_image";
            }
        }

    if(versionFrom==23 && versionTo==24)
        if(name=="tools_line_1")
        {
            // Кнопка микрофона после открытия картинки.
            // На версии 23 имена уже camelCase (алиасы отработали
            // на 21->22), поэтому вставляется сразу camel.
            // Своих кнопок миграция не трогает и не дублирует
            if(!result.contains("micRecord"))
            {
                if(result.contains("openImage"))
                    result.replace("openImage", "openImage,micRecord");
                else if(result.contains("insertImageFromFile"))
                    result.replace("insertImageFromFile", "insertImageFromFile,micRecord");
                else
                    result=result+",micRecord";
            }
        }

    if(versionFrom==24 && versionTo==25)
        if(name=="tools_line_1")
        {
            // Кнопка скрытия панели после распахивания линеек.
            // Имена уже camelCase, вставляется сразу camel.
            // Своих кнопок миграция не трогает и не дублирует
            if(!result.contains("toggleTools"))
            {
                if(result.contains("expandToolsLines"))
                    result.replace("expandToolsLines", "expandToolsLines,toggleTools");
                else
                    result=result+",toggleTools";
            }
        }

    if(versionFrom==25 && versionTo==26)
        if(name=="tools_line_2")
        {
            // Кнопка табов в пробелы после замены мягких переносов:
            // обе команды — построчные преобразования текста.
            // Своих кнопок миграция не трогает и не дублирует
            if(!result.contains("tabsToSpaces"))
            {
                if(result.contains("fixBreakSymbol"))
                    result.replace("fixBreakSymbol", "fixBreakSymbol,tabsToSpaces");
                else
                    result=result+",tabsToSpaces";
            }
        }

    if(versionFrom==31 && versionTo==32)
        if(name=="tools_line_1")
        {
            // Кнопка спецсимвола после горизонтальной линии:
            // обе команды вставляют готовое в курсор.
            // Своих кнопок миграция не трогает и не дублирует
            if(!result.contains("specialChar"))
            {
                if(result.contains("insertHorizontalLine"))
                    result.replace("insertHorizontalLine", "insertHorizontalLine,specialChar");
                else
                    result=result+",specialChar";
            }
        }


    // Перестановка кнопок тулбара по новому порядку.
    // Движки только перечисленные кнопки, остальной порядок
    // пользователя (включая свои кнопки и разделители) сохраняется.
    // Точные совпадения имен: работа через список, а не подстроки
    if(versionFrom==32 && versionTo==33)
    {
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");

            // secret между code и textOnly
            parts.removeAll("secret");
            if(parts.contains("code"))
                parts.insert(parts.indexOf("code")+1, "secret");
            else
                parts.append("secret");

            // micRecord (запись голосовой) после textOnly
            parts.removeAll("micRecord");
            if(parts.contains("textOnly"))
                parts.insert(parts.indexOf("textOnly")+1, "micRecord");
            else
                parts.append("micRecord");

            // specialChar (таблица символов) сразу после mathExpression
            parts.removeAll("specialChar");
            if(parts.contains("mathExpression"))
                parts.insert(parts.indexOf("mathExpression")+1, "specialChar");
            else
                parts.append("specialChar");

            // toggleTools с линейки 1 убирается, на линейку 2
            // встанет следующим шагом (версия 34)
            parts.removeAll("toggleTools");

            result=parts.join(",");
        }

        if(name=="tools_line_2")
        {
            // tabsToSpaces с линейки 2 убирается, на линейку 1
            // перед bold встанет следующим шагом (версия 34)
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("tabsToSpaces");
            result=parts.join(",");
        }
    }


    if(versionFrom==33 && versionTo==34)
    {
        if(name=="tools_line_1")
        {
            // tabsToSpaces (табы в пробелы) перед bold
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("tabsToSpaces");
            if(parts.contains("bold"))
                parts.insert(parts.indexOf("bold"), "tabsToSpaces");
            else
                parts.append("tabsToSpaces");
            result=parts.join(",");
        }

        if(name=="tools_line_2")
        {
            // toggleTools (показать/спрятать панель) после fixBreakSymbol
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("toggleTools");
            if(parts.contains("fixBreakSymbol"))
                parts.insert(parts.indexOf("fixBreakSymbol")+1, "toggleTools");
            else
                parts.append("toggleTools");
            result=parts.join(",");
        }
    }


    // Доделка расстановки версии 247: secret уезжает за backgroundColor,
    // а settings, expandEditArea и toAttach встают между fixBreakSymbol
    // и toggleTools. Движки только перечисленные кнопки, остальное
    // (включая свои кнопки пользователя) сохраняется
    if(versionFrom==34 && versionTo==35)
    {
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("secret");
            parts.removeAll("settings");
            parts.removeAll("expandEditArea");
            parts.removeAll("toAttach");
            result=parts.join(",");
        }

        if(name=="tools_line_2")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("secret");
            parts.removeAll("settings");
            parts.removeAll("expandEditArea");
            parts.removeAll("toAttach");

            // secret (скрыть секретом) за backgroundColor (цвет фона)
            if(parts.contains("backgroundColor"))
                parts.insert(parts.indexOf("backgroundColor")+1, "secret");
            else
                parts.append("secret");

            // Настройки, распахивание и прикрепить файл — между
            // заменой переносов и показом/прятаньем панели
            if(parts.contains("fixBreakSymbol"))
            {
                int pos=parts.indexOf("fixBreakSymbol")+1;
                parts.insert(pos, "settings");
                parts.insert(pos+1, "expandEditArea");
                parts.insert(pos+2, "toAttach");
            }
            else
            {
                parts.append("settings");
                parts.append("expandEditArea");
                parts.append("toAttach");
            }

            result=parts.join(",");
        }
    }


    // Кнопки заголовков H1/H2 после code. Коммит cfafac27 менял только
    // дефолт таблицы 3, поэтому существующие конфиги кнопок не получили.
    // Порядок пользователя сохраняется, дубли исключены
    if(versionFrom==37 && versionTo==38)
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            if(!parts.contains("heading1") && !parts.contains("heading2"))
            {
                if(parts.contains("code"))
                {
                    int pos=parts.indexOf("code")+1;
                    parts.insert(pos, "heading1");
                    parts.insert(pos+1, "heading2");
                }
                else
                {
                    parts.append("heading1");
                    parts.append("heading2");
                }
                result=parts.join(",");
            }
        }


    // Одна выпадашка заголовков вместо двух кнопок. Две кнопки
    // появились правилом 37->38, теперь схлопываются в heading
    // после code. Порядок пользователя сохраняется, дубли исключены
    if(versionFrom==38 && versionTo==39)
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            if(parts.contains("heading1") || parts.contains("heading2"))
            {
                parts.removeAll("heading1");
                parts.removeAll("heading2");
                parts.removeAll("heading");
                if(parts.contains("code"))
                    parts.insert(parts.indexOf("code")+1, "heading");
                else
                    parts.append("heading");
                result=parts.join(",");
            }
        }


    // Кнопка структуры после ссылки. Порядок пользователя
    // сохраняется, дубли исключены
    if(versionFrom==39 && versionTo==40)
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            if(!parts.contains("structure"))
            {
                if(parts.contains("reference"))
                    parts.insert(parts.indexOf("reference")+1, "structure");
                else
                    parts.append("structure");
                result=parts.join(",");
            }
        }


    // Кнопка оглавления за кнопкой структуры. Порядок пользователя
    // сохраняется, дубли исключены
    if(versionFrom==40 && versionTo==41)
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            if(!parts.contains("toc"))
            {
                if(parts.contains("structure"))
                    parts.insert(parts.indexOf("structure")+1, "toc");
                else
                    parts.append("toc");
                result=parts.join(",");
            }
        }


    // Кнопка скрытия панели toggleTools убирается с тулбара совсем:
    // остаются хоткей и пункт меню Вид. Кнопки heading,toc,structure
    // уезжают с первой линейки на вторую, за secret (а если следом
    // стоит createTable - встают между ними), с разделителями с обеих
    // сторон. Порядок пользователя сохраняется, дубли исключены
    if(versionFrom==41 && versionTo==42)
    {
        if(name=="tools_line_1")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("heading");
            parts.removeAll("toc");
            parts.removeAll("structure");
            result=parts.join(",");
        }

        if(name=="tools_line_2")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("toggleTools");
            parts.removeAll("heading");
            parts.removeAll("toc");
            parts.removeAll("structure");

            QStringList group;
            group << "separator" << "heading" << "toc" << "structure" << "separator";

            if(parts.contains("secret") && parts.contains("createTable") &&
               parts.indexOf("createTable")>parts.indexOf("secret"))
            {
                int pos=parts.indexOf("createTable");
                for(int i=0; i<group.size(); ++i)
                    parts.insert(pos+i, group[i]);
            }
            else if(parts.contains("secret"))
            {
                int pos=parts.indexOf("secret")+1;
                for(int i=0; i<group.size(); ++i)
                    parts.insert(pos+i, group[i]);
            }
            else
                parts.append(group);

            // Двойные разделители на стыках схлопываются в один
            for(int i=parts.size()-1; i>0; --i)
                if(parts[i]=="separator" && parts[i-1]=="separator")
                    parts.removeAt(i);

            result=parts.join(",");
        }
    }


    // Кнопка структуры убрана с тулбара совсем: ее заменяет плавающее
    // содержание. Остатки имени чистятся из обеих линеек, порядок
    // остального не трогается. Неизвестные имена и так пропускаются
    // с варнингом, но мусор в конфиге лучше не копить
    if(versionFrom==46 && versionTo==47)
    {
        if(name=="tools_line_1" || name=="tools_line_2")
        {
            QStringList parts=result.split(",");
            parts.removeAll("");
            parts.removeAll("structure");
            result=parts.join(",");
        }
    }

    if(versionFrom==47 && versionTo==48)
        if(name=="tools_line_1")
        {
            // Кнопка разрыва страницы после горизонтальной линии:
            // обе команды вставляют готовое в курсор.
            // Своих кнопок миграция не трогает и не дублирует
            if(!result.contains("insertPageBreak"))
            {
                if(result.contains("insertHorizontalLine"))
                    result.replace("insertHorizontalLine", "insertHorizontalLine,insertPageBreak");
                else
                    result=result+",insertPageBreak";
            }
        }

    // Дефолт фона содержания 50 -> 60: ключ живет один релиз
    // (появился в 49-м), сознательно выбранных 50 еще ни у кого нет,
    // поэтому значение старого дефолта двигается на новый.
    // Остальные значения не трогаются
    if(versionFrom==49 && versionTo==50)
        if(name=="float_toc_opacity" && result=="50")
            result="60";


    return result;
}


// Основной метод обновления версий конфига
void EditorConfig::update_version(int versionFrom,
                                  int versionTo,
                                  QStringList baseTable,
                                  QStringList finalTable)
{
    // Таблица исходных параметров преобразуется к более удобному для работы виду
    // И параллельно заполняется значениями из конфига
    QMap< QString, QMap< QString, QString > > fromTable;
    for(int i=0;i<100;i++)
    {
        QString name=        baseTable.at(i*3+0);
        QString type=        baseTable.at(i*3+1);
        QString defaultValue=baseTable.at(i*3+2);

        // Если достигнут конец массива
        if(name=="0" && type=="0" && defaultValue=="0") break;

        // Подготовка массива для текущего параметра
        QMap< QString, QString > line;
        line.clear();
        line["type"]=type;
        if(conf->contains(name))
            line["value"]=conf->value(name).toString(); // Значение из конфига
        else
            line["value"]=defaultValue; // Дефолтное значение

        // Для текущего имени параметра запоминается массив
        fromTable[name]=line;
    }


    // Таблица конечных параметров преобразуется к более удобному для работы виду
    // Параллельно создаётся список контролирующий обработанные параметры
    // Далее из контролирующего списка будут убираться обработанные параметры
    // Контролирующий список нужен для того, чтобы не удалять записи
    // из конечного массива во время обхода через итератор
    QMap< QString, QMap< QString, QString > > toTable;
    QStringList controlList;
    for(int i=0;i<100;i++)
    {
        QString name=     finalTable.at(i*3+0);
        QString type=     finalTable.at(i*3+1);
        QString defaultValue=finalTable.at(i*3+2);

        // Если достигнут конец массива
        if(name=="0" && type=="0" && defaultValue=="0") break;

        // Подготовка массива для текущего параметра
        QMap< QString, QString > line;
        line.clear();
        line["type"]=type;
        line["value"]=defaultValue; // Дефолтное значение

        // Для текущего имени параметра запоминается массив
        toTable[name]=line;
        controlList << name; // Имя заносится в контролирующий список
    }

    // qDebug() << "From table";
    // qDebug() << fromTable;
    // qDebug() << "To table";
    // qDebug() << toTable;

    // Перебирается конечный массив
    QMapIterator< QString, QMap< QString, QString > > i(toTable);
    while(i.hasNext())
    {
        i.next();

        // Данные для новой версии конфига
        QString toName=i.key();
        QMap< QString, QString > line=i.value();
        QString toType=line["type"];
        QString toValue=line["value"];

        // qDebug() << "To name: " << toName;
        // qDebug() << "To type: " << toType;
        // qDebug() << "To value: " << toValue;

        // Определяется, есть ли полный аналог параметра в предыдущей версии конфига
        int beforeParamFlag=0;
        QMap< QString, QString > line2;
        QString fromType;
        QString fromValue;
        if(fromTable.contains(toName))
        {
            line2=fromTable[toName];
            fromType=line2["type"];
            fromValue=line2["value"];

            // qDebug() << "Line2: " << line2;
            // qDebug() << "From type: " << fromType;
            // qDebug() << "From value: " << fromValue;

            if(toType==fromType)
                beforeParamFlag=1; // Параметр есть, и типы совпадают
            else
                beforeParamFlag=2; // Параметр есть, но типы не совпадают
        }


        // Параметра в предыдущей версии конфига не было
        if(beforeParamFlag==0)
        {
            // Будет просто сохранено новое дефолтное значение
            // Ничего с конечным параметром делать не нужно
            // Параметр из контролирующего массива исключается
            controlList.removeOne(toName);
        }


        // Параметр в предыдущей версии конфига есть, и типы совпадают
        if(beforeParamFlag==1)
        {
            // Будет в общем случае сохранено предыдущее значение
            toTable[toName]["value"]=update_version_change_value(versionFrom,versionTo,toName,
                                                                 fromValue,
                                                                 toValue);

            // Параметр из контролирующего массива исключается
            controlList.removeOne(toName);
        }


        // Параметр в предыдущей версии конфига есть, но типы не совпадают
        if(beforeParamFlag==2)
        {
            // Будет возвращено высчитанное значение
            toTable[toName]["value"]=update_version_allowcollision(versionFrom,versionTo,toName,
                                                                   fromType,fromValue,
                                                                   toType,toValue);

            // Параметр из контролирующего массива исключается
            controlList.removeOne(toName);
        }

    } // Закрылся перебор конечного массива


    // Если в контролирующем массиве остались необработанные параметры
    if(controlList.size()>0)
        criticalError( "Error while update config from "+(QString::number(versionFrom))+" to "+(QString::number(versionTo))+" Can not compute parameter "+controlList.join(",") );

    // Конфиг обнуляется
    conf->clear();

    // Конечный массив записывается в конфиг
    QMapIterator< QString, QMap< QString, QString > > j(toTable);
    while(j.hasNext())
    {
        j.next();

        QString toName=j.key();

        QMap< QString, QString > line=j.value();
        QString toType=line["type"];
        QString toValue=line["value"];

        if(toType=="QString")
            conf->setValue(toName,toValue);
        else if(toType=="int")
            conf->setValue(toName,toValue.toInt());
        else if(toType=="bool")
            conf->setValue(toName,toValue.toInt()); // Булевые переменные как 0 или 1
    }

    // Устанавливается новый номер версии
    set_config_version(versionTo);
}


QStringList EditorConfig::remove_option(QStringList table, QString optionName)
{
    // Перебираются строки таблицы
    for(int i=0; i<(table.length()/3); i++)
    {
        QString name=        table.at(i*3+0);
        QString type=        table.at(i*3+1);
        QString defaultValue=table.at(i*3+2);

        // Если достигнут конец массива
        if(name=="0" && type=="0" && defaultValue=="0") break;

        if(name==optionName)
        {
            table.removeAt(i*3);
            table.removeAt(i*3);
            table.removeAt(i*3);
            break;
        }
    }

    return table;
}
