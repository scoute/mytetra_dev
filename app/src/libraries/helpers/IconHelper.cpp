#include <QApplication>
#include <QAbstractButton>
#include <QAction>
#include <QComboBox>
#include <QFileInfo>
#include <QHash>
#include <QCache>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSet>

#include "IconHelper.h"

QString IconHelper::s_iconTheme;

namespace
{
// Подписчики на смену набора иконок (составные/динамические иконки)
struct ThemeChangeCallback
{
    QPointer<QObject> owner;
    std::function<void()> callback;
};

QList<ThemeChangeCallback> &themeChangeCallbacks(void)
{
    static QList<ThemeChangeCallback> callbacks;
    return callbacks;
}
}

// Карта замен базовых имён ресурсов resource/pic на ключи набора Juicy Duotone
static const QHash<QString, QString> &juicyOverrides(void)
{
    static const QHash<QString, QString> map={
        {"add_branch", "branch-add"},
        {"add_subbranch", "subbranch-add"},
        {"attach", "attach"},
        {"attach_add", "attach-add"},
        {"attach_add_from_url", "globe-link"},
        {"attach_add_link", "link-add"},
        {"attach_delete", "attach-del"},
        {"attach_edit", "attach-edit"},
        {"attach_exists", "attach"},
        {"attach_info", "info"},
        {"attach_is_file", "attach"},
        {"attach_is_link", "int-link"},
        {"attach_preview", "preview"},
        {"attach_save_as", "save-doc"},
        {"attach_switch_to_editor", "switch-editor"},
        {"backlinks", "int-link"},
        {"branch_closed", "lock"},
        {"branch_copy", "copy"},
        {"branch_cut", "cut"},
        {"branch_decrypt", "unlock"},
        {"branch_delete", "branch-del"},
        {"branch_edit", "branch-edit"},
        {"branch_encrypt", "lock"},
        {"branch_opened", "leaf"},
        {"branch_paste", "paste"},
        {"cb_copy", "copy"},
        {"cb_cut", "cut"},
        {"cb_paste", "paste"},
        {"collapse_all_subbranch", "collapse-all"},
        {"expand_all_subbranch", "expand-all"},
        {"dbmanagement_append", "db-append"},
        {"dbmanagement_create", "db-add"},
        {"dbmanagement_db_icon", "db-icon"},
        {"dbmanagement_delete", "trash"},
        {"dbmanagement_edit", "db-edit"},
        {"dbmanagement_select", "select-all"},
        {"dbmanagement_trash_icon", "trash"},
        {"detach_window_icon", "show-text"},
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
        {"edit_fixBreakSymbol", "break-fix"},
        {"edit_fontbackgroundcolor", "bg-color"},
        {"edit_fontcolor", "font-color"},
        {"edit_font_many", "font-many"},
        {"edit_heading", "heading"},
        {"edit_heading1", "heading-1"},
        {"edit_heading2", "heading-2"},
        {"edit_heading3", "heading-3"},
        {"edit_heading4", "heading-4"},
        {"edit_heading5", "heading-5"},
        {"edit_heading6", "heading-6"},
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
        {"edit_show_text", "show-text"},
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
        {"edit_table_split_h", "tbl-split-h"},
        {"edit_table_split_v", "tbl-split-v"},
        {"edit_tabs_to_spaces", "tabs-spaces"},
        {"edit_text_only", "txt-clean"},
        {"edit_toc", "toc"},
        {"edit_toggle_tools", "expand-area"},
        {"edit_underline", "underline"},
        {"edit_undo", "undo"},
        {"edit_zoom-in", "zoom-in"},
        {"edit_zoom-out", "zoom-out"},
        {"expand_console", "expand-area"},
        {"find_in_base", "search"},
        {"find_in_base_all", "find-all"},
        {"find_in_base_any", "find-any"},
        {"find_in_base_expand_tools", "expand-all"},
        {"find_in_base_search_all", "find-base"},
        {"find_in_base_search_branch", "find-branch"},
        {"find_in_base_separate", "find-words"},
        {"find_in_base_substring", "find-substr"},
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
        {"note_reference_plus", "link-add"},
        {"open_image", "image-open"},
        {"playlist", "playlist"},
        {"print_preview", "print"},
        {"print_table", "print"},
        {"secret", "lock"},
        {"set_icon", "tag"},
        {"sort", "sort"},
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
    if(s_iconTheme!="juicy" && s_iconTheme!="juicy_dark")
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
    if(s_iconTheme!="juicy" && s_iconTheme!="juicy_dark")
        return path;

    static const QString picPrefix=QStringLiteral(":/resource/pic/");

    if(!path.startsWith(picPrefix))
        return path;

    const QString baseName=QFileInfo(path).completeBaseName();
    const QString key=juicyKeyForFile(baseName);

    if(key.isEmpty())
        return path;

    const QString folder=(s_iconTheme=="juicy_dark") ?
        QStringLiteral("JuicyDuotoneDark") : QStringLiteral("JuicyDuotone");
    const QString replacement=QStringLiteral(":/resource/icons/%1/color_juicy_%2.svg")
        .arg(folder, key);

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

void IconHelper::addThemeChangeCallback(QObject *owner,
                                        std::function<void()> callback)
{
    if(owner==nullptr || !callback)
        return;

    themeChangeCallbacks().append(ThemeChangeCallback{QPointer<QObject>(owner),
                                                      callback});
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

        // Иконки пунктов выпадающих списков (например, опции поиска)
        if(QComboBox *combo=qobject_cast<QComboBox *>(widget))
        {
            for(int i=0; i<combo->count(); ++i)
            {
                const auto it=sources.constFind(combo->itemIcon(i).cacheKey());
                if(it!=sources.constEnd())
                    combo->setItemIcon(i, icon(it.value()));
            }
        }
    }

    // Составные иконки, которые собираются поверх базовой (цвет шрифта/фона)
    QList<ThemeChangeCallback> &callbacks=themeChangeCallbacks();
    for(int i=callbacks.size()-1; i>=0; --i)
    {
        if(callbacks.at(i).owner.isNull())
        {
            callbacks.removeAt(i);
            continue;
        }

        if(callbacks.at(i).callback)
            callbacks.at(i).callback();
    }
}
