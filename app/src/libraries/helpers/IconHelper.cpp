#include <QApplication>
#include <QAbstractButton>
#include <QAction>
#include <QFileInfo>
#include <QHash>
#include <QCache>
#include <QMap>
#include <QSet>

#include "IconHelper.h"

QString IconHelper::s_iconTheme;

// Карта замен базовых имён ресурсов resource/pic на ключи набора Juicy Duotone
static const QHash<QString, QString> &juicyOverrides(void)
{
    static const QHash<QString, QString> map={
        {"add_branch", "branch-add"},
        {"add_subbranch", "subbranch-add"},
        {"attach", "attach"},
        {"attach_add", "note-add"},
        {"attach_add_from_url", "globe-link"},
        {"attach_add_link", "int-link"},
        {"attach_delete", "note-del"},
        {"attach_edit", "note-edit"},
        {"attach_exists", "attach"},
        {"attach_info", "info"},
        {"attach_is_file", "attach"},
        {"attach_is_link", "int-link"},
        {"attach_preview", "search"},
        {"attach_save_as", "save-doc"},
        {"attach_switch_to_editor", "expand-area"},
        {"backlinks", "int-link"},
        {"branch_closed", "lock"},
        {"branch_copy", "copy"},
        {"branch_cut", "cut"},
        {"branch_decrypt", "lock"},
        {"branch_encrypt", "lock"},
        {"branch_opened", "leaf"},
        {"branch_paste", "paste"},
        {"cb_copy", "copy"},
        {"cb_cut", "cut"},
        {"cb_paste", "paste"},
        {"collapse_all_subbranch", "collapse-all"},
        {"expand_all_subbranch", "expand-all"},
        {"dbmanagement_append", "note-add"},
        {"dbmanagement_create", "note-add"},
        {"dbmanagement_db_icon", "info"},
        {"dbmanagement_delete", "note-del"},
        {"dbmanagement_edit", "note-edit"},
        {"dbmanagement_select", "select-all"},
        {"dbmanagement_trash_icon", "note-del"},
        {"detach_window_icon", "expand-area"},
        {"edit_aligncenter", "align-c"},
        {"edit_alignleft", "align-l"},
        {"edit_alignright", "align-r"},
        {"edit_alignwidth", "align-j"},
        {"edit_bold", "bold"},
        {"edit_clear", "clear-fmt"},
        {"edit_code", "code"},
        {"edit_createtable", "tbl-new"},
        {"edit_expand_text_area", "expand-area"},
        {"edit_expand_tools_lines", "expand-area"},
        {"edit_findtext", "find-doc"},
        {"edit_fixBreakSymbol", "pilcrow"},
        {"edit_fontbackgroundcolor", "bg-color"},
        {"edit_fontcolor", "font-color"},
        {"edit_font_many", "font-color"},
        {"edit_heading", "pilcrow"},
        {"edit_heading1", "pilcrow"},
        {"edit_heading2", "pilcrow"},
        {"edit_heading3", "pilcrow"},
        {"edit_heading4", "pilcrow"},
        {"edit_heading5", "pilcrow"},
        {"edit_heading6", "pilcrow"},
        {"edit_indentminus", "indent-dec"},
        {"edit_indentplus", "indent-inc"},
        {"edit_insert_horizontal_line", "hr"},
        {"edit_insert_image_from_file", "image"},
        {"edit_insert_page_break", "anchor"},
        {"edit_italic", "italic"},
        {"edit_listdot", "list-bul"},
        {"edit_listnumeric", "list-num"},
        {"edit_math_expression", "math"},
        {"edit_mic_record", "mic"},
        {"edit_monospace", "mono"},
        {"edit_no_color", "swatch"},
        {"edit_redo", "redo"},
        {"edit_reference", "globe-link"},
        {"edit_save", "save-doc"},
        {"edit_settings", "wrench"},
        {"edit_showformatting", "show-chars"},
        {"edit_showhtml", "html-src"},
        {"edit_show_text", "show-chars"},
        {"edit_special_char", "omega"},
        {"edit_strikeout", "strike"},
        {"edit_sub", "sub"},
        {"edit_sup", "sup"},
        {"edit_table_add_col", "tbl-col-add"},
        {"edit_table_add_row", "tbl-row-add"},
        {"edit_table_merge_cells", "tbl-merge"},
        {"edit_table_properties", "tbl-prop"},
        {"edit_table_remove_col", "tbl-col-del"},
        {"edit_table_remove_row", "tbl-row-del"},
        {"edit_table_split_cell", "tbl-split"},
        {"edit_table_split_h", "tbl-split"},
        {"edit_table_split_v", "tbl-split"},
        {"edit_tabs_to_spaces", "txt-clean"},
        {"edit_text_only", "txt-clean"},
        {"edit_toc", "anchor"},
        {"edit_toggle_tools", "expand-area"},
        {"edit_underline", "underline"},
        {"edit_undo", "undo"},
        {"edit_zoom-in", "search"},
        {"edit_zoom-out", "search"},
        {"expand_console", "expand-area"},
        {"find_in_base", "search"},
        {"find_in_base_all", "search"},
        {"find_in_base_any", "search"},
        {"find_in_base_expand_tools", "expand-all"},
        {"find_in_base_search_all", "search"},
        {"find_in_base_search_branch", "search"},
        {"find_in_base_separate", "search"},
        {"find_in_base_substring", "search"},
        {"history", "clock"},
        {"mobile_back", "hist-prev"},
        {"move_dn", "down"},
        {"move_left", "hist-prev"},
        {"move_right", "hist-next"},
        {"move_up", "up"},
        {"note_add", "note-add"},
        {"note_block", "lock"},
        {"note_delete", "note-del"},
        {"note_edit", "note-edit"},
        {"note_favorite", "star"},
        {"note_reference", "int-link"},
        {"note_reference_plus", "int-link"},
        {"open_image", "image"},
        {"playlist", "list-bul"},
        {"print_preview", "print"},
        {"print_table", "print"},
        {"secret", "lock"},
        {"set_icon", "tag"},
        {"sort", "list-num"},
        {"switch_note_selection_mode", "select-all"},
        {"synchronization", "sync"},
        {"tag", "tag"},
        {"triangl_dn", "down"},
        {"triangl_up", "up"},
        {"waitclock_00", "clock"},
        {"waitclock_01", "clock"},
        {"waitclock_02", "clock"},
        {"walk_history_next", "hist-next"},
        {"walk_history_previous", "hist-prev"},
    };
    return map;
}

// Хранилище исходных путей для иконок: ключ кэша QIcon -> исходный путь.
// Нужно, чтобы при смене темы вернуть или подменить иконки живым виджетам
static QHash<qint64, QString> &iconSourceByKey(void)
{
    static QHash<qint64, QString> map;
    return map;
}

QString IconHelper::juicyKeyForFile(const QString &baseName)
{
    if(s_iconTheme!="juicy")
        return QString();

    return juicyOverrides().value(baseName);
}

QString IconHelper::currentIconTheme(void)
{
    return s_iconTheme;
}

void IconHelper::setIconTheme(const QString &themeName)
{
    if(s_iconTheme==themeName)
        return;

    s_iconTheme=themeName;
    refreshIcons();
}

QString IconHelper::resolve(const QString &path)
{
    if(s_iconTheme!="juicy")
        return path;

    static const QString picPrefix=QStringLiteral(":/resource/pic/");

    if(!path.startsWith(picPrefix))
        return path;

    const QString baseName=QFileInfo(path).completeBaseName();
    const QString key=juicyKeyForFile(baseName);

    if(key.isEmpty())
        return path;

    const QString replacement=QStringLiteral(":/resource/icons/JuicyDuotone/color_juicy_%1.svg").arg(key);

    if(QFileInfo::exists(replacement))
        return replacement;

    return path;
}

// Кэш самих QIcon по (тема, исходный путь): icon() зовётся из
// DecorationRole на каждую отрисовку строки, создание QIcon (SVG-парсинг)
// на каждый вызов — лишняя нагрузка и рост iconSourceByKey. QCache
// вытесняет старые записи при переполнении
static QCache<QString, QIcon> &iconCache(void)
{
    static QCache<QString, QIcon> cache(512);
    return cache;
}


QIcon IconHelper::icon(const QString &path)
{
    const QString cacheKey=s_iconTheme+QLatin1Char('|')+path;

    if(QIcon *cached=iconCache().object(cacheKey))
        return *cached;

    const QString resolved=resolve(path);
    QIcon *result=new QIcon(resolved);
    iconCache().insert(cacheKey, result);

    // Один исходный путь на ключ кэша QIcon: дубли не плодят записей
    if(!iconSourceByKey().contains(result->cacheKey()))
        iconSourceByKey().insert(result->cacheKey(), path);

    return *result;
}

QPixmap IconHelper::pixmap(const QString &path)
{
    return QPixmap(resolve(path));
}

void IconHelper::refreshIcons(void)
{
    if(qApp==nullptr)
        return;

    QHash<qint64, QString> &sources=iconSourceByKey();
    QSet<QAction *> seenActions;

    // Действия живут внутри окон/меню/тулбаров, а не под qApp:
    // обходим все виджеты и их действия
    const QWidgetList widgets=QApplication::allWidgets();
    for(QWidget *widget : widgets)
    {
        if(widget==nullptr)
            continue;

        QList<QAction *> actions=widget->findChildren<QAction *>();
        actions+=widget->actions();
        for(QAction *action : actions)
        {
            if(action==nullptr || seenActions.contains(action))
                continue;

            seenActions.insert(action);

            const auto it=sources.constFind(action->icon().cacheKey());
            if(it!=sources.constEnd())
                action->setIcon(icon(it.value()));
        }

        if(QAbstractButton *button=qobject_cast<QAbstractButton *>(widget))
        {
            const auto it=sources.constFind(button->icon().cacheKey());
            if(it!=sources.constEnd())
                button->setIcon(icon(it.value()));
        }
    }
}
