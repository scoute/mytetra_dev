#include <QDebug>
#include "libraries/helpers/IconHelper.h"
#include <QStringList>
#include <QToolButton>
#include <QMenu>

#include "main.h"
#include "EditorToolBar.h"
#include "EditorConfigDialog.h"
#include "EditorDropDownButton.h"
#include "EditorFontSizeComboBox.h"
#include "EditorFontFamilyComboBox.h"
#include "libraries/ShortcutManager.h"
#include "libraries/helpers/DebugHelper.h"
#include "libraries/helpers/ActionHelper.h"
#include "libraries/AppContext.h"

EditorToolBar::EditorToolBar(QWidget *parent) : QWidget(parent)
{
    isInit=false;
}

EditorToolBar::~EditorToolBar()
{

}

// Установка списка имен инструментов для строки 1
void EditorToolBar::initToolsLine1(QStringList toolsLine)
{
    if(isInit)
    {
        criticalError("Method "+QString(__FUNCTION__)+" has running before init() only.");
    }

    toolsListInLine1=toolsLine;
}

// Установка списка имен инструментов для строки 2
void EditorToolBar::initToolsLine2(QStringList toolsLine)
{
    if(isInit)
    {
        criticalError("Method "+QString(__FUNCTION__)+" has running before init() only.");
    }

    toolsListInLine2=toolsLine;
}

// Установка списка имен инструментов, которые не должны отображаться на панели инструментов
void EditorToolBar::initDisableToolList(QStringList toolNames)
{
    if(isInit)
    {
        criticalError("Method "+QString(__FUNCTION__)+" has running before init() only.");
    }

    disableToolList=toolNames;
}

// Инициализация панели инструментов
// Ранее в этот метод передавался параметр mode
// Если mode=WYEDIT_DESKTOP_MODE - происходит обычная инициализация
// Если mode=WYEDIT_MOBILE_MODE - при инициализации в первую строку панели инструментов, слева, добавляется кнопка back
// Теперь доп. кнопки добавляются в конструкторе EditorToolBarAssistant
// todo: Нужно проверить, что для доп. кнопок выставляются правильные QAction в mobile-режиме
void EditorToolBar::init()
{
    isInit=true;

    this->setupToolBarTools();
    this->setupShortcuts();
    this->setupSignals();
    this->registryActionsToToolBarWidget();
    this->assemblyButtons();
}

QAction* EditorToolBar::generateAction(QIcon icon)
{
    actions.resize( actions.size()+1 );

    int currentIndex=actions.size()-1;

    actions[currentIndex]=new QAction();
    actions[currentIndex]->setIcon(icon);

    return actions[currentIndex];
}

void EditorToolBar::setupSignals()
{
    // Обновление горячих клавиш, если они были изменены
    connect(AppContext::instance().shortcutManager(), &ShortcutManager::updateWidgetShortcut, this, &EditorToolBar::setupShortcuts);

    // Контекстные меню линеек: только на пустом месте, там единственный
    // пункт перехода в настройки редактора
    toolsLine1.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&toolsLine1, &QToolBar::customContextMenuRequested,
            this,          &EditorToolBar::onToolbarContextMenu);

    toolsLine2.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&toolsLine2, &QToolBar::customContextMenuRequested,
            this,          &EditorToolBar::onToolbarContextMenu);
}

void EditorToolBar::onToolbarContextMenu(const QPoint &pos)
{
    QToolBar *line=qobject_cast<QToolBar *>(sender());

    if(line==nullptr)
        return;

    QMenu menu(this);
    QAction *setupAction=menu.addAction(tr("Editor settings..."));

    if(menu.exec(line->mapToGlobal(pos))==setupAction)
    {
        // Диалог модалит сам в конструкторе, exec вызывать не надо
        EditorConfigDialog editorDialog(this);
    }
}

// Создание объектов для линейки форматирования текста
void EditorToolBar::setupToolBarTools(void)
{
    // Для того, чтобы WyEdit нормально добавлял кнопки на панель согласно файлу editorconf.ini,
    // имена объектов должны начинаться на "editor_tb"

    // Кнопка Undo
    undo=new QAction(this);
    undo->setIcon(IconHelper::icon(":/resource/pic/edit_undo.svg"));
    undo->setObjectName("editor_tb_undo");
    undo->setEnabled(false); // undo недоступно, т.к. при создании кнопки еще не было ни одного действия с текстом

    // Кнопка Redo
    redo=new QAction(this);
    redo->setIcon(IconHelper::icon(":/resource/pic/edit_redo.svg"));
    redo->setObjectName("editor_tb_redo");
    redo->setEnabled(false); // redo недоступно, т.к. при создании кнопки еще не было ни одного действия с текстом

    // Кнопка Bold
    bold=new QAction(this);
    bold->setCheckable(true);
    bold->setIcon(IconHelper::icon(":/resource/pic/edit_bold.svg"));
    bold->setObjectName("editor_tb_bold");

    // Кнопка Italic
    italic=new QAction(this);
    italic->setCheckable(true);
    italic->setIcon(IconHelper::icon(":/resource/pic/edit_italic.svg"));
    italic->setObjectName("editor_tb_italic");

    // Кнопка Underline
    underline=new QAction(this);
    underline->setCheckable(true);
    underline->setIcon(IconHelper::icon(":/resource/pic/edit_underline.svg"));
    underline->setObjectName("editor_tb_underline");

    // Кнопка StrikeOut
    strikeout=new QAction(this);
    strikeout->setCheckable(true);
    strikeout->setIcon(IconHelper::icon(":/resource/pic/edit_strikeout.svg"));
    strikeout->setObjectName("editor_tb_strikeout");

    // Кнопка SuperScript
    superscript=new QAction(this);
    superscript->setCheckable(true);
    superscript->setIcon(IconHelper::icon(":/resource/pic/edit_sup.svg"));
    superscript->setObjectName("editor_tb_superscript");

    // Кнопка SubScript
    subscript=new QAction(this);
    subscript->setCheckable(true);
    subscript->setIcon(IconHelper::icon(":/resource/pic/edit_sub.svg"));
    subscript->setObjectName("editor_tb_subscript");

    // Кнопка Monospace
    monospace=new QAction(this);
    monospace->setIcon(IconHelper::icon(":/resource/pic/edit_monospace.svg"));
    monospace->setObjectName("editor_tb_monospace");

    // Кнопка Code: выпадашка с выбором языка подсветки.
    // Клик по иконке и хоткей сразу открывают меню (InstantPopup),
    // пункт 0 - старый обычный код без подсветки
    code=new EditorDropDownButton(this);
    code->setObjectName("editor_tb_code");
    code->setIcon(IconHelper::icon(":/resource/pic/edit_code.svg"));
    code->setInstantPopup(true);
    codePlainAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Plain code"), this);
    codeAngularAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Angular"), this);
    codeBashAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Bash"), this);
    codeCAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("C"), this);
    codeCMakeAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("CMake"), this);
    codeCssAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("CSS"), this);
    codeCxxAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("C++"), this);
    codeCSharpAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("C#"), this);
    codeGlslAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("GLSL"), this);
    codeGoAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Go"), this);
    codeHtmlAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("HTML"), this);
    codeIniAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("INI"), this);
    codeJavaAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Java"), this);
    codeJsAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("JavaScript"), this);
    codeJsonAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("JSON"), this);
    codeLuaAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Lua"), this);
    codeMakeAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Make"), this);
    codePhpAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("PHP"), this);
    codePythonAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Python"), this);
    codeQmlAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("QML"), this);
    codeReactAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("React"), this);
    codeRustAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("Rust"), this);
    codeSqlAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("SQL"), this);
    codeTypescriptAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("TypeScript"), this);
    codeXmlAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("XML"), this);
    codeYamlAction=new QAction(IconHelper::icon(":/resource/pic/edit_code.svg"), tr("YAML"), this);
    code->addAction(codePlainAction);
    code->addAction(codeAngularAction);
    code->addAction(codeBashAction);
    code->addAction(codeCAction);
    code->addAction(codeCMakeAction);
    code->addAction(codeCssAction);
    code->addAction(codeCxxAction);
    code->addAction(codeCSharpAction);
    code->addAction(codeGlslAction);
    code->addAction(codeGoAction);
    code->addAction(codeHtmlAction);
    code->addAction(codeIniAction);
    code->addAction(codeJavaAction);
    code->addAction(codeJsAction);
    code->addAction(codeJsonAction);
    code->addAction(codeLuaAction);
    code->addAction(codeMakeAction);
    code->addAction(codePhpAction);
    code->addAction(codePythonAction);
    code->addAction(codeQmlAction);
    code->addAction(codeReactAction);
    code->addAction(codeRustAction);
    code->addAction(codeSqlAction);
    code->addAction(codeTypescriptAction);
    code->addAction(codeXmlAction);
    code->addAction(codeYamlAction);
    // Пунктов стало много: список показывает 15 и прокручивается
    code->setListMode(true);
    code->setMaxVisibleItems(15);

    // Кнопка заголовков: одна выпадашка на 7 пунктов (H1-H6,
    // обычный текст). Места на тулбаре мало, два отдельных H1/H2
    // раздували линейку. Клик сразу открывает меню (InstantPopup),
    // актуальный уровень помечается галкой из onUpdateOutlineButtonHiglight
    heading=new EditorDropDownButton(this);
    heading->setObjectName("editor_tb_heading");
    heading->setIcon(IconHelper::icon(":/resource/pic/edit_heading.svg"));
    heading->setInstantPopup(true);
    headingH1Action=new QAction(IconHelper::icon(":/resource/pic/edit_heading1.svg"), tr("Heading 1"), this);
    headingH2Action=new QAction(IconHelper::icon(":/resource/pic/edit_heading2.svg"), tr("Heading 2"), this);
    headingH3Action=new QAction(IconHelper::icon(":/resource/pic/edit_heading3.svg"), tr("Heading 3"), this);
    headingH4Action=new QAction(IconHelper::icon(":/resource/pic/edit_heading4.svg"), tr("Heading 4"), this);
    headingH5Action=new QAction(IconHelper::icon(":/resource/pic/edit_heading5.svg"), tr("Heading 5"), this);
    headingH6Action=new QAction(IconHelper::icon(":/resource/pic/edit_heading6.svg"), tr("Heading 6"), this);
    headingNormalAction=new QAction(tr("Normal text"), this);
    headingH1Action->setCheckable(true);
    headingH2Action->setCheckable(true);
    headingH3Action->setCheckable(true);
    headingH4Action->setCheckable(true);
    headingH5Action->setCheckable(true);
    headingH6Action->setCheckable(true);
    headingNormalAction->setCheckable(true);
    heading->addAction(headingH1Action);
    heading->addAction(headingH2Action);
    heading->addAction(headingH3Action);
    heading->addAction(headingH4Action);
    heading->addAction(headingH5Action);
    heading->addAction(headingH6Action);
    heading->addAction(headingNormalAction);

    // Кнопка Clear
    clear=new QAction(this);
    clear->setIcon(IconHelper::icon(":/resource/pic/edit_clear.svg"));
    clear->setObjectName("editor_tb_clear");

    // Кнопка TextOnly - преобразование выделенного фрагмента в чистый текст
    textOnly=new QAction(this);
    textOnly->setIcon(IconHelper::icon(":/resource/pic/edit_text_only.svg"));
    textOnly->setObjectName("editor_tb_textOnly");

    // Кнопка замены символов мягкого переноса (тег <br/> заменяется на разрыв параграфа </p><p>)
    fixBreakSymbol=new QAction(this);
    fixBreakSymbol->setIcon(IconHelper::icon(":/resource/pic/edit_fixBreakSymbol.svg"));
    fixBreakSymbol->setObjectName("editor_tb_fixBreakSymbol");

    // Кнопка преобразования табуляций в пробелы
    tabsToSpaces=new QAction(this);
    tabsToSpaces->setIcon(IconHelper::icon(":/resource/pic/edit_tabs_to_spaces.svg"));
    tabsToSpaces->setObjectName("editor_tb_tabsToSpaces");

    // Кнопка нумерованного списка
    numericList=new QAction(this);
    numericList->setIcon(IconHelper::icon(":/resource/pic/edit_listnumeric.svg"));
    numericList->setObjectName("editor_tb_numericList");

    // Кнопка списка с точками
    dotList=new QAction(this);
    dotList->setIcon(IconHelper::icon(":/resource/pic/edit_listdot.svg"));
    dotList->setObjectName("editor_tb_dotList");

    // Кнопка увеличения отступа
    indentPlus=new QAction(this);
    indentPlus->setIcon(IconHelper::icon(":/resource/pic/edit_indentplus.svg"));
    indentPlus->setObjectName("editor_tb_indentPlus");

    // Кнопка уменьшения отступа
    indentMinus=new QAction(this);
    indentMinus->setIcon(IconHelper::icon(":/resource/pic/edit_indentminus.svg"));
    indentMinus->setObjectName("editor_tb_indentMinus");

    // Кнопка выравнивания по левому краю
    alignLeft=new QAction(this);
    alignLeft->setCheckable(true);
    alignLeft->setIcon(IconHelper::icon(":/resource/pic/edit_alignleft.svg"));
    alignLeft->setObjectName("editor_tb_alignLeft");

    // Кнопка выравнивания по центру
    alignCenter=new QAction(this);
    alignCenter->setCheckable(true);
    alignCenter->setIcon(IconHelper::icon(":/resource/pic/edit_aligncenter.svg"));
    alignCenter->setObjectName("editor_tb_alignCenter");

    // Кнопка выравнивания по правому краю
    alignRight=new QAction(this);
    alignRight->setCheckable(true);
    alignRight->setIcon(IconHelper::icon(":/resource/pic/edit_alignright.svg"));
    alignRight->setObjectName("editor_tb_alignRight");

    // Кнопка выравнивания по ширине
    alignWidth=new QAction(this);
    alignWidth->setCheckable(true);
    alignWidth->setIcon(IconHelper::icon(":/resource/pic/edit_alignwidth.svg"));
    alignWidth->setObjectName("editor_tb_alignWidth");

    // Выбор шрифта
    fontSelect=new EditorFontFamilyComboBox(this);
    fontSelect->setObjectName("editor_tb_fontSelect");

    // Выбор размера шрифта
    fontSize=new EditorFontSizeComboBox(this);
    fontSize->setObjectName("editor_tb_fontSize");

    // Кнопка выбора цвета шрифта
    fontColor=new EditorDropDownButton(this);
    fontColor->setObjectName("editor_tb_fontColor");
    fontColorSelectAction=new QAction(IconHelper::icon(":/resource/pic/edit_fontcolor.svg"), tr("Select color"), this);
    fontColorNoColorAction=new QAction(IconHelper::icon(":/resource/pic/edit_no_color.svg"), tr("No color"), this);
    fontColor->addAction(fontColorSelectAction);
    fontColor->addAction(fontColorNoColorAction);

    // Кнопка выбора цвета фона текста
    backgroundColor=new EditorDropDownButton(this);
    backgroundColor->setObjectName("editor_tb_backgroundColor");
    backgroundColorSelectAction=new QAction(IconHelper::icon(":/resource/pic/edit_fontbackgroundcolor.svg"), tr("Select color"), this);
    backgroundColorNoColorAction=new QAction(IconHelper::icon(":/resource/pic/edit_no_color.svg"), tr("No color"), this);
    backgroundColor->addAction(backgroundColorSelectAction);
    backgroundColor->addAction(backgroundColorNoColorAction);

    // Кнопка вызова виджета поиска текста
    findText=new QAction(this);
    findText->setIcon(IconHelper::icon(":/resource/pic/edit_findtext.svg"));
    findText->setObjectName("editor_tb_findText");

    // Кнопка вызова виджета конфигурирования редактора
    settings=new QAction(this);
    settings->setIcon(IconHelper::icon(":/resource/pic/edit_settings.svg"));
    settings->setObjectName("editor_tb_settings");

    // Кнопка редактирования ссылки (URL)
    reference=new QAction(this);
    reference->setIcon(IconHelper::icon(":/resource/pic/edit_reference.svg"));
    reference->setObjectName("editor_tb_reference");

    // Кнопка оглавления: вставка снимка H1-H3 в текст, повторный вызов
    // обновляет снимок на месте. В линейке сразу за структурой
    toc=new QAction(this);
    toc->setIcon(IconHelper::icon(":/resource/pic/edit_toc.svg"));
    toc->setObjectName("editor_tb_toc");

    // Кнопка закрашивания секретов
    secret=new QAction(this);
    secret->setIcon(IconHelper::icon(":/resource/pic/secret.svg"));
    secret->setObjectName("editor_tb_secret");

    // Кнопка просмотра HTML кода
    showHtml=new QAction(this);
    showHtml->setIcon(IconHelper::icon(":/resource/pic/edit_showhtml.svg"));
    showHtml->setObjectName("editor_tb_showHtml");

    // Кнопка включения отображения символов фарматирования
    showFormatting=new QAction(this);
    showFormatting->setCheckable(true);
    showFormatting->setIcon(IconHelper::icon(":/resource/pic/edit_showformatting.svg"));
    showFormatting->setObjectName("editor_tb_showFormatting");

    // Кнопка добавления новой таблицы
    createTable=new QAction(this);
    createTable->setIcon(IconHelper::icon(":/resource/pic/edit_createtable.svg"));
    createTable->setObjectName("editor_tb_createTable");

    tableRemoveRow=new QAction(this);
    tableRemoveRow->setIcon(IconHelper::icon(":/resource/pic/edit_table_remove_row.svg"));
    tableRemoveRow->setObjectName("editor_tb_tableRemoveRow");

    tableRemoveCol=new QAction(this);
    tableRemoveCol->setIcon(IconHelper::icon(":/resource/pic/edit_table_remove_col.svg"));
    tableRemoveCol->setObjectName("editor_tb_tableRemoveCol");

    tableAddRow=new QAction(this);
    tableAddRow->setIcon(IconHelper::icon(":/resource/pic/edit_table_add_row.svg"));
    tableAddRow->setObjectName("editor_tb_tableAddRow");

    tableAddCol=new QAction(this);
    tableAddCol->setIcon(IconHelper::icon(":/resource/pic/edit_table_add_col.svg"));
    tableAddCol->setObjectName("editor_tb_tableAddCol");

    tableMergeCells=new QAction(this);
    tableMergeCells->setIcon(IconHelper::icon(":/resource/pic/edit_table_merge_cells.svg"));
    tableMergeCells->setObjectName("editor_tb_tableMergeCells");

    tableSplitCell=new QAction(this);
    tableSplitCell->setIcon(IconHelper::icon(":/resource/pic/edit_table_split_cell.svg"));
    tableSplitCell->setObjectName("editor_tb_tableSplitCell");

    tableProperties=new QAction(this);
    tableProperties->setIcon(IconHelper::icon(":/resource/pic/edit_table_properties.svg"));
    tableProperties->setObjectName("editor_tb_tableProperties");

    insertImageFromFile=new QAction(this);
    insertImageFromFile->setIcon(IconHelper::icon(":/resource/pic/edit_insert_image_from_file.svg"));
    insertImageFromFile->setObjectName("editor_tb_insertImageFromFile");

    openImage=new QAction(this);
    openImage->setIcon(IconHelper::icon(":/resource/pic/open_image.svg"));
    openImage->setObjectName("editor_tb_openImage");

    micRecord=new QAction(this);
    micRecord->setIcon(IconHelper::icon(":/resource/pic/edit_mic_record.svg"));
    micRecord->setObjectName("editor_tb_micRecord");

    insertHorizontalLine=new QAction(this);
    insertHorizontalLine->setIcon(IconHelper::icon(":/resource/pic/edit_insert_horizontal_line.svg"));
    insertHorizontalLine->setObjectName("editor_tb_insertHorizontalLine");

    insertPageBreak=new QAction(this);
    insertPageBreak->setIcon(IconHelper::icon(":/resource/pic/edit_insert_page_break.svg"));
    insertPageBreak->setObjectName("editor_tb_insertPageBreak");

    specialChar=new QAction(this);
    specialChar->setIcon(IconHelper::icon(":/resource/pic/edit_special_char.svg"));
    specialChar->setObjectName("editor_tb_specialChar");

    mathExpression=new QAction(this);
    mathExpression->setIcon(IconHelper::icon(":/resource/pic/edit_math_expression.svg"));
    mathExpression->setObjectName("editor_tb_mathExpression");

    expandEditArea=new QAction(this);
    expandEditArea->setIcon(IconHelper::icon(":/resource/pic/edit_expand_text_area.svg"));
    expandEditArea->setObjectName("editor_tb_expandEditArea");

    expandToolsLines=new QAction(this);
    expandToolsLines->setIcon(IconHelper::icon(":/resource/pic/edit_expand_tools_lines.svg"));
    expandToolsLines->setObjectName("editor_tb_expandToolsLines");

    toggleTools=new QAction(this);
    toggleTools->setIcon(IconHelper::icon(":/resource/pic/edit_toggle_tools.svg"));
    toggleTools->setObjectName("editor_tb_toggleTools");

    save=new QAction(this);
    save->setStatusTip(tr("Save (Ctrl+S)"));
    save->setIcon(IconHelper::icon(":/resource/pic/edit_save.svg"));
    save->setObjectName("editor_tb_save");

    // Кнопка редактора "назад", используется в мобильном интерфейсе, для нее не может быть горячей клавиши
    mobileBack=new QAction(this);
    mobileBack->setStatusTip(tr("Back"));
    mobileBack->setIcon(IconHelper::icon(":/resource/pic/mobile_back.svg"));
    mobileBack->setObjectName("editor_tb_back");

    // Кнопка редактора "поиск по базе", используется в мобильном интерфейсе, для нее не может быть горячей клавиши
    mobileFindInBase=new QAction(this);
    mobileFindInBase->setStatusTip(tr("Find in base"));
    mobileFindInBase->setIcon(IconHelper::icon(":/resource/pic/find_in_base.svg"));
    mobileFindInBase->setObjectName("editor_tb_findInBase");

    // Кнопка "показать текст" для просмотра текста в отдельном окне
    showText=new QAction(this);
    showText->setIcon(IconHelper::icon(":/resource/pic/edit_show_text.svg"));
    showText->setObjectName("editor_tb_showText");

    // Кнопка переключения на аттачи
    iconAttachNotExists = IconHelper::icon(":/resource/pic/attach.svg");
    iconAttachExists = IconHelper::icon(":/resource/pic/attach_exists.svg");
    toAttach=new QAction(this);
    toAttach->setIcon(iconAttachNotExists);
    toAttach->setObjectName("editor_tb_toAttach");

    // Все только что созданные элементы скрываются
    this->hideAllToolsElements();
}

void EditorToolBar::setupShortcuts(void)
{
    qDebug() << "Setup shortcut for" << this->metaObject()->className();

    AppContext::instance().shortcutManager()->initAction("editor-bold", bold );
    AppContext::instance().shortcutManager()->initAction("editor-italic", italic);
    AppContext::instance().shortcutManager()->initAction("editor-underline", underline);
    AppContext::instance().shortcutManager()->initAction("editor-strikeout", strikeout);
    AppContext::instance().shortcutManager()->initAction("editor-superscript", superscript);
    AppContext::instance().shortcutManager()->initAction("editor-subscript", subscript);
    AppContext::instance().shortcutManager()->initAction("editor-monospace", monospace);
    AppContext::instance().shortcutManager()->initAction("editor-code", code->toolPseudoButton.getSelectAction() );
    code->setStatusTip( AppContext::instance().shortcutManager()->getFullDescription("editor-code") );
    code->setToolTip( AppContext::instance().shortcutManager()->getDescriptionWithShortcut("editor-code") );
    AppContext::instance().shortcutManager()->initAction("editor-heading1", headingH1Action);
    AppContext::instance().shortcutManager()->initAction("editor-heading2", headingH2Action);
    AppContext::instance().shortcutManager()->initAction("editor-heading3", headingH3Action);
    AppContext::instance().shortcutManager()->initAction("editor-heading4", headingH4Action);
    AppContext::instance().shortcutManager()->initAction("editor-heading5", headingH5Action);
    AppContext::instance().shortcutManager()->initAction("editor-heading6", headingH6Action);
    AppContext::instance().shortcutManager()->initAction("editor-clear", clear);
    AppContext::instance().shortcutManager()->initAction("editor-textOnly", textOnly);
    AppContext::instance().shortcutManager()->initAction("editor-fixBreakSymbol", fixBreakSymbol);
    AppContext::instance().shortcutManager()->initAction("editor-tabsToSpaces", tabsToSpaces);
    AppContext::instance().shortcutManager()->initAction("editor-undo", undo );
    AppContext::instance().shortcutManager()->initAction("editor-redo", redo );
    AppContext::instance().shortcutManager()->initAction("editor-numericList", numericList);
    AppContext::instance().shortcutManager()->initAction("editor-dotList", dotList);
    AppContext::instance().shortcutManager()->initAction("editor-indentPlus", indentPlus);
    AppContext::instance().shortcutManager()->initAction("editor-indentMinus", indentMinus);
    AppContext::instance().shortcutManager()->initAction("editor-alignLeft", alignLeft);
    AppContext::instance().shortcutManager()->initAction("editor-alignCenter", alignCenter);
    AppContext::instance().shortcutManager()->initAction("editor-alignRight", alignRight);
    AppContext::instance().shortcutManager()->initAction("editor-alignWidth", alignWidth);

    // AppContext::instance().shortcutManager()->initAction("editor-fontColor", fontColor);
    AppContext::instance().shortcutManager()->initAction("editor-fontColor", fontColor->toolPseudoButton.getSelectAction() );
    fontColor->setStatusTip( AppContext::instance().shortcutManager()->getFullDescription("editor-fontColor") );
    fontColor->setToolTip( AppContext::instance().shortcutManager()->getDescriptionWithShortcut("editor-fontColor") );

    // AppContext::instance().shortcutManager()->initAction("editor-backgroundColor", backgroundColor);
    AppContext::instance().shortcutManager()->initAction("editor-backgroundColor", backgroundColor->toolPseudoButton.getSelectAction() );
    backgroundColor->setStatusTip( AppContext::instance().shortcutManager()->getFullDescription("editor-backgroundColor") );
    backgroundColor->setToolTip( AppContext::instance().shortcutManager()->getDescriptionWithShortcut("editor-backgroundColor") );

    // Настраиваются скрытые кнопки действия, а надписи настраиваются для самого виджета
    // Скрытые кнопки нужны чтобы работал выбор виджета по грячим кнопкам
    AppContext::instance().shortcutManager()->initAction("editor-fontSelect", fontSelect->toolPseudoButton.getSelectAction() );
    fontSelect->setStatusTip( AppContext::instance().shortcutManager()->getFullDescription("editor-fontSelect") );
    fontSelect->setToolTip( AppContext::instance().shortcutManager()->getDescriptionWithShortcut("editor-fontSelect") );

    AppContext::instance().shortcutManager()->initAction("editor-fontSize", fontSize->toolPseudoButton.getSelectAction() );
    fontSize->setStatusTip( AppContext::instance().shortcutManager()->getFullDescription("editor-fontSize") );
    fontSize->setToolTip( AppContext::instance().shortcutManager()->getDescriptionWithShortcut("editor-fontSize") );

    AppContext::instance().shortcutManager()->initAction("editor-findText", findText);
    AppContext::instance().shortcutManager()->initAction("editor-settings", settings);
    AppContext::instance().shortcutManager()->initAction("editor-reference", reference);
    AppContext::instance().shortcutManager()->initAction("editor-toc", toc);
    AppContext::instance().shortcutManager()->initAction("editor-secret", secret);
    AppContext::instance().shortcutManager()->initAction("editor-showHtml", showHtml);
    AppContext::instance().shortcutManager()->initAction("editor-showFormatting", showFormatting);
    AppContext::instance().shortcutManager()->initAction("editor-createTable", createTable);
    AppContext::instance().shortcutManager()->initAction("editor-tableRemoveRow", tableRemoveRow);
    AppContext::instance().shortcutManager()->initAction("editor-tableRemoveCol", tableRemoveCol);
    AppContext::instance().shortcutManager()->initAction("editor-tableAddRow", tableAddRow);
    AppContext::instance().shortcutManager()->initAction("editor-tableAddCol", tableAddCol);
    AppContext::instance().shortcutManager()->initAction("editor-tableMergeCells", tableMergeCells);
    AppContext::instance().shortcutManager()->initAction("editor-tableSplitCell", tableSplitCell);
    AppContext::instance().shortcutManager()->initAction("editor-tableProperties", tableProperties);
    AppContext::instance().shortcutManager()->initAction("editor-insertImageFromFile", insertImageFromFile);
    AppContext::instance().shortcutManager()->initAction("editor-openImage", openImage);
    AppContext::instance().shortcutManager()->initAction("editor-micRecord", micRecord);
    AppContext::instance().shortcutManager()->initAction("editor-insertHorizontalLine", insertHorizontalLine);
    AppContext::instance().shortcutManager()->initAction("editor-insertPageBreak", insertPageBreak);
    AppContext::instance().shortcutManager()->initAction("editor-specialChar", specialChar);
    AppContext::instance().shortcutManager()->initAction("editor-mathExpression", mathExpression);
    AppContext::instance().shortcutManager()->initAction("editor-expandEditArea", expandEditArea);
    AppContext::instance().shortcutManager()->initAction("editor-expandToolsLines", expandToolsLines);
    AppContext::instance().shortcutManager()->initAction("editor-toggleTools", toggleTools);
    AppContext::instance().shortcutManager()->initAction("editor-save", save);
    AppContext::instance().shortcutManager()->initAction("editor-showText", showText);
    AppContext::instance().shortcutManager()->initAction("editor-toAttach", toAttach);
}

// Прямые тексты: пункты выпадашек цвета и подсказки без шорткатов.
// Остальное освежает setupShortcuts по сигналу updateWidgetShortcut
void EditorToolBar::retranslateUi(void)
{
    fontColorSelectAction->setText(tr("Select color"));
    fontColorNoColorAction->setText(tr("No color"));

    backgroundColorSelectAction->setText(tr("Select color"));
    backgroundColorNoColorAction->setText(tr("No color"));

    codePlainAction->setText(tr("Plain code"));
    codeAngularAction->setText(tr("Angular"));
    codeBashAction->setText(tr("Bash"));
    codeCAction->setText(tr("C"));
    codeCMakeAction->setText(tr("CMake"));
    codeCssAction->setText(tr("CSS"));
    codeCxxAction->setText(tr("C++"));
    codeCSharpAction->setText(tr("C#"));
    codeGlslAction->setText(tr("GLSL"));
    codeGoAction->setText(tr("Go"));
    codeHtmlAction->setText(tr("HTML"));
    codeIniAction->setText(tr("INI"));
    codeJavaAction->setText(tr("Java"));
    codeJsAction->setText(tr("JavaScript"));
    codeJsonAction->setText(tr("JSON"));
    codeLuaAction->setText(tr("Lua"));
    codeMakeAction->setText(tr("Make"));
    codePhpAction->setText(tr("PHP"));
    codePythonAction->setText(tr("Python"));
    codeQmlAction->setText(tr("QML"));
    codeReactAction->setText(tr("React"));
    codeRustAction->setText(tr("Rust"));
    codeSqlAction->setText(tr("SQL"));
    codeTypescriptAction->setText(tr("TypeScript"));
    codeXmlAction->setText(tr("XML"));
    codeYamlAction->setText(tr("YAML"));

    headingH1Action->setText(tr("Heading 1"));
    headingH2Action->setText(tr("Heading 2"));
    headingH3Action->setText(tr("Heading 3"));
    headingNormalAction->setText(tr("Normal text"));
    heading->setToolTip(tr("Heading"));

    // save покрыт шорткатом editor-save через setupShortcuts, здесь
    // только подсказки кнопок без горячих клавиш (мобильные)
    mobileBack->setStatusTip(tr("Back"));
    mobileFindInBase->setStatusTip(tr("Find in base"));
}

// Список названий всех контролов (команд) панелей инструментов
QStringList EditorToolBar::getCommandNameList()
{
    QRegularExpression nameMask("editor_tb_.*");
    QList<QWidget *> widgetList = this->findChildren<QWidget *>(nameMask);
    QList<QAction *> actionList = this->findChildren<QAction *>(nameMask);

    QStringList controlsNameList;

    for (int i=0; i!=widgetList.size(); ++i) {
        controlsNameList.append(widgetList.at(i)->objectName().replace("editor_tb_", ""));
    }
    for (int i=0; i!=actionList.size(); ++i) {
        controlsNameList.append(actionList.at(i)->objectName().replace("editor_tb_", ""));
    }
    controlsNameList.sort();

    return controlsNameList;
}

// Выяснение иконки для инструмента панели управления по его имени
QIcon EditorToolBar::getIcon(const QString &name)
{
    QRegularExpression nameMask("editor_tb_"+name);
    QList<QWidget *> widgetList = this->findChildren<QWidget *>(nameMask);
    QList<QAction *> actionList = this->findChildren<QAction *>(nameMask);

    // Если инструмент является виджетом, то у виджета нет иконки
    if (widgetList.size()>0) {
        return QIcon(); // Возвращается пустая иконка
    }

    if (actionList.size()>0) {
        return actionList.at(0)->icon();
    }

    return QIcon();
}

void EditorToolBar::hideAllToolsElements(void)
{
    QStringList commandNameList=this->getCommandNameList();

    for(auto commandName : commandNameList)
    {
        QWidget *widget=this->findChild<QWidget *>(QString("editor_tb_")+commandName);
        if(widget)
        {
            widget->setVisible(false);
        }

        QAction *action=this->findChild<QAction *>(QString("editor_tb_")+commandName);
        if(action)
        {
            action->setVisible(false);
        }
    }
}

// Установка или снятие доступности кнопок, модифицирующих текст
void EditorToolBar::setEnableModifyTextButton(bool state)
{
    // Перечень суффиксов имен кнопок, которые не влияют на форматирование
    QStringList noModifyButton;
    noModifyButton << "settings" \
                   << "findText" \
                   << "showFormatting" \
                   << "expandEditArea" \
                   << "expandToolsLines" \
                   << "toggleTools" \
                   << "back" \
                   << "findInBase"
                   << "showText" \
                   << "toAttach";

    // Перечень имен всех элементов управления на панели
    QStringList commandNameList=this->getCommandNameList();

    for(auto commandName : commandNameList)
    {
        // Если элемент влияет на форматирование
        if( !noModifyButton.contains( commandName ) )
        {
            QWidget *widget=this->findChild<QWidget *>(QString("editor_tb_")+commandName);
            if(widget)
            {
                widget->setEnabled(state);
            }

            QAction *action=this->findChild<QAction *>(QString("editor_tb_")+commandName);
            if(action)
            {
                action->setEnabled(state);
            }
        }
    }

}

// Сборка линейки редактирования текста в горизонтальную линейку
void EditorToolBar::assemblyButtons(void)
{
    // Заполнение горизонтальных линеек с кнопками форматирования текста
    updateToolsLines();

    /*
    QSize toolIconSize(16, 16);
    toolsLine1->setIconSize(toolIconSize);
    toolsLine2->setIconSize(toolIconSize);
    */

    // Горизонтальные линейки собираются
    textformatButtonsLayout.addWidget( &toolsLine1 );
    textformatButtonsLayout.addWidget( &toolsLine2 );

    // Полученый набор элементов устанавливается для текущего виджета
    setLayout( &textformatButtonsLayout );

    // Границы убираются, так как данный объект будет использоваться как виджет
    QLayout *lt;
    lt=layout();
    lt->setContentsMargins(0,0,0,0);

    lt->update();
}

// Убирание всех инструментов с тулбара (но не очистка списков имен элементов на тулбарах)
void EditorToolBar::clearToolsLines(void)
{
    // Особенность Qt
    // Владение QWidget-ми, которые вставлены в тулбары через addWidget(),
    // забирается от тулбаров и возвращается текущему объекту
    // Однако, данное действие не нужно делать для QAction,
    // которые вствленны через addAction(), так как для QAction,
    // в момент вставки в тулбар, владение не передается

    // Тулбар 1
    QList<QObject*> objectList=toolsLine1.children();
    for (auto object : objectList)
    {
        QWidget *widget=dynamic_cast<QWidget *>(object);
        if(widget)
        {
            widget->setParent(this);
        }
    }

    // Тулбар 2
    objectList=toolsLine2.children();
    for (auto object : objectList)
    {
        QWidget *widget=dynamic_cast<QWidget *>(object);
        if(widget)
        {
            widget->setParent(this);
        }
    }

    // Очистка тулбаров
    toolsLine1.clear();
    toolsLine2.clear();
}

// Засовывание инструментов на тулбары согласно спискам инструментов на тулбарах
void EditorToolBar::updateToolsLines(void)
{
    this->clearToolsLines();

    for (int i=0;i<toolsListInLine1.size();++i)
    {
        QString b=toolsListInLine1.at(i).trimmed();
        this->insertButtonToToolsLine(b, toolsLine1);
    }

    for (int i=0;i<toolsListInLine2.size();++i)
    {
        QString b=toolsListInLine2.at(i).trimmed();
        this->insertButtonToToolsLine(b, toolsLine2);
    }
}

// В линейку кнопок вставляется нужный инструмент
// Метод принимает имя инструмента
// и указатель на линейку
void EditorToolBar::insertButtonToToolsLine(QString toolName, QToolBar &line)
{
    // qDebug() << "EditorToolBar::insert_button_to_tools_line() disableToolList : " << disableToolList;

    if(toolName=="separator") // Постой разделитель
    {
        line.addSeparator();
    }
    else if(toolName=="spring") // Пружина, расталкивающая виджеты кнопок
    {
        QWidget* empty = new QWidget(this);
        empty->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
        line.addWidget(empty);
    }
    else
    {
        QString name("editor_tb_"+toolName);

        QWidget *toolAsWidget=qobject_cast<QWidget *>(this->findChild<QObject *>(name));
        QAction *toolAsAction=qobject_cast<QAction *>(this->findChild<QObject *>(name));

        if(!toolAsWidget && !toolAsAction) {
            // Неизвестный инструмент пропускается с предупреждением, а не роняет
            // программу: в конфиге может остаться имя из более новой версии
            // (откат бинарника), при обратном обновлении кнопка вернется сама
            qWarning() << "WyEdit: skip unknown editor tool" << toolName;
            return;
        }

        // Если данный инструмент не содержится в списке заблокированных
        if(!disableToolList.contains(toolName))
        {
            // Если добавляемый инструмент - это виджет
            if(toolAsWidget)
            {
                toolAsWidget->setVisible(true);
                line.addWidget(toolAsWidget); // Инструмент добавляется на панель инструментов как виджет

                // Для специальных классов добавляются действия активации виджета
                // как невидимые кнопки
                // При динамическом приведении типа, если тип не соответсвует заданному,
                // dynamic_cast вернет NULL для типа указателя коим является toolAsWidget.
                // Т. е. условие сработает только если тип будет успешно приведен к целевому
                if( dynamic_cast<EditorFontFamilyComboBox*>(toolAsWidget) )
                {
                    insertActionAsButton(&line,
                                         static_cast<EditorFontFamilyComboBox*>(toolAsWidget)->toolPseudoButton.getSelectAction(),
                                         false);
                }
                if( dynamic_cast<EditorFontSizeComboBox*>(toolAsWidget) )
                {
                    insertActionAsButton(&line,
                                         static_cast<EditorFontSizeComboBox*>(toolAsWidget)->toolPseudoButton.getSelectAction(),
                                         false);
                }
                if( dynamic_cast<EditorDropDownButton*>(toolAsWidget) )
                {
                    insertActionAsButton(&line,
                                         static_cast<EditorDropDownButton*>(toolAsWidget)->toolPseudoButton.getSelectAction(),
                                         false);
                }
            }

            // Если добавляемый инструмент - это действие
            if(toolAsAction)
            {
                toolAsAction->setVisible(true);
                line.addAction(toolAsAction); // Инструмент добавляется на панель инструментов как кнопка с привязанным действием

                QToolButton* currentButton=qobject_cast<QToolButton*>(line.widgetForAction(toolAsAction));
                currentButton->setAutoRaise(true); // От автоподсвечивания зависит видимость границ кнопок
            }
        }
        else
        {
            if(toolAsWidget) {
                toolAsWidget->setEnabled(false);
            }

            if(toolAsAction) {
                toolAsAction->setEnabled(false);
            }
        }
    }
}

// Действия с шорткатами добавляются к виджету EditorToolBar,
// чтобы шорткаты срабатывали даже если нет кнопок на панелях редактора
void EditorToolBar::registryActionsToToolBarWidget()
{
    // Перебираются все инструменты редактора с шорткатами
    for(auto toolName : AppContext::instance().shortcutManager()->getActionsNameList("editor") )
    {
        // Запрещенные действия добавляться не должны
        if( disableToolList.contains(toolName) )
        {
            continue;
        }

        QAction *toolAsAction=qobject_cast<QAction *>(this->findChild<QObject *>( "editor_tb_"+toolName ));

        // Добавляются только действия, но не виджеты (так как виджеты будут
        // восприняты как дочерние виджеты текущего виджета)
        if(toolAsAction)
        {
            this->addAction( toolAsAction );
        }
    }
}

void EditorToolBar::switchAttachIconExists(bool isExists)
{
    if(isExists)
        toAttach->setIcon( iconAttachExists );
    else
        toAttach->setIcon( iconAttachNotExists );
}
