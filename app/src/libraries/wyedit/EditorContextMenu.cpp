#include <QAction>
#include "libraries/helpers/IconHelper.h"
#include <QDebug>
#include <QtGui>

#include "EditorContextMenu.h"
#include "Editor.h"
#include "libraries/SpellChecker.h"
#include "EditorCursorPositionDetector.h"
#include "libraries/ShortcutManager.h"
#include "libraries/helpers/LinkHelper.h"
#include "libraries/VoiceNoteHelper.h"
#include "formatters/ReferenceFormatter.h"
#include "libraries/AppContext.h"

EditorContextMenu::EditorContextMenu(QWidget *parent) : QMenu(parent)
{
    setupActions();
    setupShortcuts();
    setupSignals();
    setupMenu();
}

EditorContextMenu::~EditorContextMenu(void)
{

}

void EditorContextMenu::setupActions(void)
{
 actionUndo=new QAction(this);
 actionUndo->setIcon(IconHelper::icon(":/resource/pic/edit_undo.svg"));
 actionUndo->setEnabled(false); // undo недоступно при создании actionUndo еще не было ни одного действия с текстом
 actionRedo=new QAction(this);
 actionRedo->setIcon(IconHelper::icon(":/resource/pic/edit_redo.svg"));
 actionRedo->setEnabled(false); // redo недоступно при создании actionRedo еще не было ни одного действия с текстом

 actionCut=new QAction(this);
 actionCopy=new QAction(this);
 actionPaste=new QAction(this);
 actionPasteAsPlainText=new QAction(this);
 actionSelectAll=new QAction(this);

 actionEditImageProperties=new QAction(this);
 actionOpenImage=new QAction(this);
 actionOpenImageWith=new QAction(this);
 actionEditMathExpression=new QAction(this);
 actionGotoReference=new QAction(this);
 actionPlayVoice=new QAction(this);
 actionRangeVoice=new QAction(this);
 actionRangeVoice->setText(tr("Make segment link..."));
 actionTranscribeVoice=new QAction(this);
 actionTranscribeVoice->setText(tr("Transcribe..."));
 actionOriginalVoice=new QAction(this);
 actionOriginalVoice->setText(tr("Show source"));
 actionRenameVoice=new QAction(this);actionMoveVoice=new QAction(this);
actionMoveAttach=new QAction(this);
actionRemoveFolderBadge=new QAction(this);
 actionShowNoteInFolder=new QAction(this);
 actionShowNoteInFolder->setObjectName(QStringLiteral("editor_showNoteInFolder"));
 actionDeleteVoice=new QAction(this);
 actionEditReference=new QAction(this);
 actionEditReference->setObjectName(QStringLiteral("editor_editReference"));
 actionPasteNoteReference=new QAction(this);
 actionPasteNoteReference->setObjectName(QStringLiteral("editor_pasteNoteReference"));
 actionPasteNoteReference->setIcon(IconHelper::icon(":/resource/pic/note_reference_plus.svg"));
 actionInsertNoteReference=new QAction(this);
 actionInsertNoteReference->setObjectName(QStringLiteral("editor_insertNoteReference"));
 actionInsertNoteReference->setIcon(IconHelper::icon(":/resource/pic/note_reference_plus.svg"));
 actionCopySecret=new QAction(this);
 actionChangeSecretColor=new QAction(this);
actionCopyCode=new QAction(this);
actionCopyCode->setIcon(IconHelper::icon(":/resource/pic/edit_code.svg"));

 actionLowercase=new QAction(this);
 actionUppercase=new QAction(this);
}

void EditorContextMenu::setupShortcuts(void)
{
    qDebug() << "Setup shortcut for" << this->metaObject()->className();

    AppContext::instance().shortcutManager()->initAction("editor-undo", actionUndo );
    AppContext::instance().shortcutManager()->initAction("editor-redo", actionRedo );
    AppContext::instance().shortcutManager()->initAction("editor-cut", actionCut );
    AppContext::instance().shortcutManager()->initAction("editor-copy", actionCopy );
    AppContext::instance().shortcutManager()->initAction("editor-paste", actionPaste );
    AppContext::instance().shortcutManager()->initAction("editor-pasteAsPlainText", actionPasteAsPlainText );
    AppContext::instance().shortcutManager()->initAction("editor-selectAll", actionSelectAll );

    // "Умное" действие Вставить изображение / Редактировать свойства изображения
    AppContext::instance().shortcutManager()->initAction("editor-insertImageFromFile", actionEditImageProperties );
    actionEditImageProperties->setText(tr("Edit image properties")); // В контекстном меню это редактирование свойств изображения

    // "Умное" действие открытия изображения во внешней программе
    AppContext::instance().shortcutManager()->initAction("editor-openImage", actionOpenImage );
    actionOpenImage->setText(tr("Open image"));

    // Открытие изображения в выбранной программе, без своего шортката
    actionOpenImageWith->setText(tr("Open image with..."));

    // "Умное" действие Вставить / Редактировать формулу
    AppContext::instance().shortcutManager()->initAction("editor-mathExpression", actionEditMathExpression );
    actionEditMathExpression->setText(tr("Edit math expression")); // В контекстном меню это редактирование формулы

    AppContext::instance().shortcutManager()->initAction("editor-gotoReference", actionGotoReference );

    AppContext::instance().shortcutManager()->initAction("editor-playVoice", actionPlayVoice );
    AppContext::instance().shortcutManager()->initAction("editor-renameVoice", actionRenameVoice );
    AppContext::instance().shortcutManager()->initAction("editor-moveVoice", actionMoveVoice );
    AppContext::instance().shortcutManager()->initAction("editor-moveAttach", actionMoveAttach );

    actionRemoveFolderBadge->setText(tr("Remove folder link...")); // Убрать метку папки, без шортката
    AppContext::instance().shortcutManager()->initAction("editor-showNoteInFolder", actionShowNoteInFolder );
    AppContext::instance().shortcutManager()->initAction("editor-deleteVoice", actionDeleteVoice );

    AppContext::instance().shortcutManager()->initAction("editor-editReference", actionEditReference );

    AppContext::instance().shortcutManager()->initAction("editor-pasteNoteReference", actionPasteNoteReference );

    AppContext::instance().shortcutManager()->initAction("editor-insertNoteReference", actionInsertNoteReference );

    actionCopySecret->setText(tr("Copy secret")); // Скопировать содержимое секрета
    actionCopyCode->setText(tr("Copy code")); // Скопировать код блока целиком

    actionChangeSecretColor->setText(tr("Change secret color...")); // Сменить глобальный цвет секретов

    AppContext::instance().shortcutManager()->initAction("editor-lowercase", actionLowercase );
    AppContext::instance().shortcutManager()->initAction("editor-uppercase", actionUppercase );
}

void EditorContextMenu::update(void)
{
    // Подсказки орфографии сверху: слово под курсором с ошибкой
    updateSpellActions();

    // Сначала скрываются пункты редактирования формулы и картинки
    setEditMathExpression( false );
    setImageProperties( false );
    setCopySecret( false );
    setChangeSecretColor( false );

    setFormatToLowerCase( true );
    setFormatToUpperCase( true );

    // Если выбрана формула или курсор находится на позиции формулы
    if(static_cast<Editor*>(this->parent())->cursorPositionDetector->isMathExpressionSelect() ||
       static_cast<Editor*>(this->parent())->cursorPositionDetector->isCursorOnMathExpression()) {
        setEditMathExpression( true );
        setFormatToLowerCase( false );
        setFormatToUpperCase( false );
    } else {

        // Если выбрана картинка или курсор находится на позиции картинки
        if(static_cast<Editor*>(this->parent())->cursorPositionDetector->isImageSelect() ||
           static_cast<Editor*>(this->parent())->cursorPositionDetector->isCursorOnImage()) {
            setImageProperties( true );
            setFormatToLowerCase( false );
            setFormatToUpperCase( false );
        }
    }

    // Если курсор находится на ссылке (URL)
    if(static_cast<Editor*>(this->parent())->cursorPositionDetector->isCursorOnReference()) {
        // Голосовая ссылка обслуживается своими пунктами,
        // общий переход прячется чтобы не дублировать плеер
        const QString href=static_cast<Editor*>(this->parent())->cursorPositionDetector->referenceHref();
        const bool voiceLink=VoiceNoteHelper::isVoiceHref(href);

        // Обычная file://-ссылка на аудио/видео: в подменю только отрезок
        // (с него и начинается весь путь: отрезок материализуется
        // в бабл). Остальное — как было, внешнее поведение не меняем.
        // attach://-аудио/видео (вложение, feat/310, видео feat/313):
        // тот же набор — отрезок и расшифровка (видео — по звуковой
        // дорожке, движки demux'ят сами), открытие — как было
        const bool fileAudioLink=!voiceLink && VoiceNoteHelper::isAudioFileHref(href);
        const bool attachAudioLink=!voiceLink && !fileAudioLink &&
                                  VoiceNoteHelper::isAttachAudioHref(href);

        setGotoReference( !voiceLink );
        setPlayVoice( voiceLink );
        setRangeVoice( voiceLink || fileAudioLink || attachAudioLink );
        setTranscribeVoice( voiceLink || fileAudioLink || attachAudioLink );
        setOriginalVoice( voiceLink &&
                          VoiceNoteHelper::rangeFromHref(href).has );
        setRenameVoice( voiceLink );
        setMoveVoice( voiceLink );
        setMoveAttach( ReferenceFormatter::isAttachHref(href) );
        setRemoveFolderBadge( ReferenceFormatter::isFolderLinkHref(href) );
        setDeleteVoice( voiceLink );
        setEditReference( true );
    } else {
        // Бабл не ссылка: смотрится формат символа у курсора
        Editor *cursorEditor=static_cast<Editor*>(this->parent());
        const QString bubbleHref=cursorEditor->voiceBubbleHrefAtCursor();
        const bool voiceBubble=!bubbleHref.isEmpty();

        setGotoReference( false );
        setPlayVoice( voiceBubble );
        setRangeVoice( voiceBubble );
        setTranscribeVoice( voiceBubble );
        setOriginalVoice( voiceBubble &&
                          VoiceNoteHelper::rangeFromHref(bubbleHref).has );
        setRenameVoice( voiceBubble );
        setMoveVoice( voiceBubble );
        setMoveAttach( false );
        setMoveAttach( false );
        setRemoveFolderBadge( false );
        setDeleteVoice( voiceBubble );
        setEditReference( false );
    }

    // Если в буфере внутренняя ссылка на заметку, доступен пункт ее вставки
    setPasteNoteReference( LinkHelper::isHrefInternal( QGuiApplication::clipboard()->text().trimmed() ) ||
                           LinkHelper::isHrefBranch( QGuiApplication::clipboard()->text().trimmed() ) );

    // Курсор в секрете: доступны копирование содержимого и смена цвета
    setCopySecret(static_cast<Editor*>(this->parent())->cursorPositionDetector->isCursorOnSecret());
    setChangeSecretColor(static_cast<Editor*>(this->parent())->cursorPositionDetector->isCursorOnSecret());

    // Курсор в блоке кода: доступно копирование кода блока целиком
    setCopyCode(static_cast<Editor*>(this->parent())->typefaceFormatter->isCursorInCodeBlock());

    // Если в буфере обмена есть текст
    if(QGuiApplication::clipboard()->text().size()>0) {
        setPasteAsPlainText( true );
    } else {
        setPasteAsPlainText( false );
    }

    // Подменю аудио видно только на голосе, иначе пустое место в меню.
    // Важно: видимостью рулит menuAction(), а не setVisible самого
    // QMenu — прямой setVisible показывает подменю отдельным окном
    // в углу экрана сразу при открытии меню
    if(voiceMenu!=nullptr)
        voiceMenu->menuAction()->setVisible(actionPlayVoice->isVisible() ||
                                           actionRangeVoice->isVisible() ||
                                           actionTranscribeVoice->isVisible() ||
                                           actionOriginalVoice->isVisible() ||
                                           actionRenameVoice->isVisible() ||
                                           actionMoveVoice->isVisible() ||
                                           actionDeleteVoice->isVisible());
}

// Подсказки орфографии сверху меню: слово под курсором с ошибкой,
// за ним варианты исправления и добавление в словарь.
// Пункты динамические: старые убираются при каждом показе,
// первые вставляются в обратном порядке чтобы сохранить очередность
void EditorContextMenu::updateSpellActions(void)
{
    foreach(QAction *action, spellActions)
    {
        removeAction(action);
        delete action;
    }

    spellActions.clear();

    Editor *editor=static_cast<Editor *>(parent());

    if(editor==nullptr || editor->spellChecker==nullptr)
        return;

    const QString badWord=editor->misspelledWordUnderCursor();

    if(badWord.isEmpty())
        return;

    const QStringList fixes=editor->spellChecker->suggest(badWord, 5);

    QList<QAction *> fresh;

    foreach(const QString &fix, fixes)
    {
        QAction *action=new QAction(fix, this);

        connect(action, &QAction::triggered,
                this, [editor, fix]() { editor->applySpellSuggestion(fix); });

        fresh << action;
    }

    if(!fixes.isEmpty())
    {
        QAction *separator=new QAction(this);
        separator->setSeparator(true);
        fresh << separator;
    }

    QAction *addAction=new QAction(tr("Add to dictionary"), this);

    connect(addAction, &QAction::triggered,
            this, [editor]() { editor->addWordToDictionary(); });

    fresh << addAction;

    QAction *firstAction=actions().value(0, nullptr);

    for(int i=fresh.size()-1; i>=0; --i)
    {
        insertAction(firstAction, fresh.at(i));
        spellActions << fresh.at(i);
    }
}


QList<QAction *> EditorContextMenu::getActionsList()
{
    QList<QAction *> list;

    // Следующие действия уже есть на панели инструментов, они не должны добавляться на виджет редактора
    // << actionEditImageProperties
    // << actionEditMathExpression

    list << actionUndo
         << actionRedo
         << actionCut
         << actionCopy
         << actionPaste
         << actionPasteAsPlainText
         << actionSelectAll
         << actionPasteNoteReference
         << actionInsertNoteReference
         << actionGotoReference
         << actionEditReference;

    return list;
}

// Показывать или нет пункт редактирования свойств изображения
void EditorContextMenu::setImageProperties(bool flag)
{
    qDebug() << "In EditorContextMenu::setImageProperties() " << flag;

    actionOpenImage->setVisible(flag);
    actionOpenImage->setEnabled(flag);

    actionOpenImageWith->setVisible(flag);
    actionOpenImageWith->setEnabled(flag);

    actionEditImageProperties->setVisible(flag);
    actionEditImageProperties->setEnabled(flag);
}

// Показывать или нет пункт редактирования математического выражения
void EditorContextMenu::setEditMathExpression(bool flag)
{
    qDebug() << "In EditorContextMenu::setEditMathExpression() " << flag;

    actionEditMathExpression->setVisible(flag);
    actionEditMathExpression->setEnabled(flag);

}

// Показывать или нет пункт перехода по ссылке
void EditorContextMenu::setGotoReference(bool flag)
{
  actionGotoReference->setVisible(flag);
  actionGotoReference->setEnabled(flag);
}

// Показывать или нет пункты голосовой заметки
void EditorContextMenu::setPlayVoice(bool flag)
{
  actionPlayVoice->setVisible(flag);
  actionPlayVoice->setEnabled(flag);
}

// Показывать или нет пункт отрезка (идёт парой со "Слушать")
void EditorContextMenu::setRangeVoice(bool flag)
{
  actionRangeVoice->setVisible(flag);
  actionRangeVoice->setEnabled(flag);
}

void EditorContextMenu::setTranscribeVoice(bool flag)
{
  actionTranscribeVoice->setVisible(flag);
  actionTranscribeVoice->setEnabled(flag);
}

void EditorContextMenu::setOriginalVoice(bool flag)
{
  actionOriginalVoice->setVisible(flag);
  actionOriginalVoice->setEnabled(flag);
}

void EditorContextMenu::setRenameVoice(bool flag)
{
  actionRenameVoice->setVisible(flag);
  actionRenameVoice->setEnabled(flag);
}

void EditorContextMenu::setMoveVoice(bool flag)
{
  actionMoveVoice->setVisible(flag);
  actionMoveVoice->setEnabled(flag);
}

void EditorContextMenu::setMoveAttach(bool flag)
{
  actionMoveAttach->setVisible(flag);
  actionMoveAttach->setEnabled(flag);
}

void EditorContextMenu::setRemoveFolderBadge(bool flag)
{
  actionRemoveFolderBadge->setVisible(flag);
  actionRemoveFolderBadge->setEnabled(flag);
}

void EditorContextMenu::setDeleteVoice(bool flag)
{
  actionDeleteVoice->setVisible(flag);
  actionDeleteVoice->setEnabled(flag);
}

// Показывать или нет пункт редактирования ссылки под курсором
void EditorContextMenu::setEditReference(bool flag)
{
  actionEditReference->setVisible(flag);
  actionEditReference->setEnabled(flag);
}

// Показывать или нет пункт вставки ссылки на заметку из буфера
void EditorContextMenu::setPasteNoteReference(bool flag)
{
  actionPasteNoteReference->setVisible(flag);
  actionPasteNoteReference->setEnabled(flag);
}

// Показывать или нет пункт копирования секрета
void EditorContextMenu::setCopySecret(bool flag)
{
    qDebug() << "In EditorContextMenu::setCopySecret() " << flag;

    actionCopySecret->setVisible(flag);
    actionCopySecret->setEnabled(flag);
}

// Показ пункта "Скопировать код"
void EditorContextMenu::setCopyCode(bool flag)
{
    actionCopyCode->setVisible(flag);
    actionCopyCode->setEnabled(flag);
}

// Показывать или нет пункт смены цвета секрета
void EditorContextMenu::setChangeSecretColor(bool flag)
{
    actionChangeSecretColor->setVisible(flag);
    actionChangeSecretColor->setEnabled(flag);
}

// Показывать или нет пункт "Вставить только текст"
void EditorContextMenu::setPasteAsPlainText(bool flag)
{
  actionPasteAsPlainText->setVisible(flag);
  actionPasteAsPlainText->setEnabled(flag);
}

// Показывать или нет пункт "Строчные"
void EditorContextMenu::setFormatToLowerCase(bool flag)
{
  actionLowercase->setVisible(flag);
  actionLowercase->setEnabled(flag);
}

// Показывать или нет пункт "ПРОПИСНЫЕ"
void EditorContextMenu::setFormatToUpperCase(bool flag)
{
  actionUppercase->setVisible(flag);
  actionUppercase->setEnabled(flag);
}

void EditorContextMenu::setupSignals(void)
{
    connect(actionUndo,            &QAction::triggered, this, &EditorContextMenu::onActionUndo);
    connect(actionRedo,            &QAction::triggered, this, &EditorContextMenu::onActionRedo);
    connect(actionCut,             &QAction::triggered, this, &EditorContextMenu::onActionCut);
    connect(actionCopy,            &QAction::triggered, this, &EditorContextMenu::onActionCopy);
    connect(actionPaste,           &QAction::triggered, this, &EditorContextMenu::onActionPaste);
    connect(actionPasteAsPlainText,&QAction::triggered, this, &EditorContextMenu::onActionPasteAsPlainText);
    connect(actionSelectAll,       &QAction::triggered, this, &EditorContextMenu::onActionSelectAll);

    connect(actionEditImageProperties,&QAction::triggered, this, &EditorContextMenu::onActionContextMenuEditImageProperties);
    connect(actionOpenImage,            &QAction::triggered, this, &EditorContextMenu::onActionContextMenuOpenImage);
    connect(actionOpenImageWith,        &QAction::triggered, this, &EditorContextMenu::onActionContextMenuOpenImageWith);
    connect(actionEditMathExpression, &QAction::triggered, this, &EditorContextMenu::onActionContextMenuEditMathExpression);
    connect(actionGotoReference,      &QAction::triggered, this, &EditorContextMenu::onActionContextMenuGotoReference);
    connect(actionPlayVoice,          &QAction::triggered, this, &EditorContextMenu::onActionContextMenuPlayVoice);
    connect(actionRangeVoice,         &QAction::triggered, this, &EditorContextMenu::onActionContextMenuRangeVoice);
    connect(actionTranscribeVoice,    &QAction::triggered, this, &EditorContextMenu::onActionContextMenuTranscribeVoice);
    connect(actionOriginalVoice,      &QAction::triggered, this, &EditorContextMenu::onActionContextMenuOriginalVoice);
    connect(actionRenameVoice,        &QAction::triggered, this, &EditorContextMenu::onActionContextMenuRenameVoice);
    connect(actionMoveVoice,          &QAction::triggered, this, &EditorContextMenu::onActionContextMenuMoveVoice);
    connect(actionMoveAttach,         &QAction::triggered, this, &EditorContextMenu::onActionContextMenuMoveAttach);
    connect(actionRemoveFolderBadge,  &QAction::triggered, this, &EditorContextMenu::onActionContextMenuRemoveFolderBadge);
    connect(actionShowNoteInFolder,   &QAction::triggered, this, &EditorContextMenu::onActionContextMenuShowNoteInFolder);
    connect(actionDeleteVoice,        &QAction::triggered, this, &EditorContextMenu::onActionContextMenuDeleteVoice);
    connect(actionEditReference,      &QAction::triggered, this, &EditorContextMenu::onActionContextMenuEditReference);
    connect(actionPasteNoteReference, &QAction::triggered, this, &EditorContextMenu::onActionContextMenuPasteNoteReference);
    connect(actionInsertNoteReference, &QAction::triggered, this, &EditorContextMenu::onActionContextMenuInsertNoteReference);
    connect(actionCopySecret,&QAction::triggered, this, &EditorContextMenu::onActionContextMenuCopySecret);
    connect(actionCopyCode,&QAction::triggered, this, &EditorContextMenu::onActionContextMenuCopyCode);
    connect(actionChangeSecretColor,&QAction::triggered, this, &EditorContextMenu::onActionContextMenuChangeSecretColor);

    connect(actionLowercase, &QAction::triggered, this, &EditorContextMenu::onActionLowercase);
    connect(actionUppercase, &QAction::triggered, this, &EditorContextMenu::onActionUppercase);

    // Обновление горячих клавиш, если они были изменены
    connect(AppContext::instance().shortcutManager(), &ShortcutManager::updateWidgetShortcut, this, &EditorContextMenu::setupShortcuts);
}

void EditorContextMenu::setupMenu(void)
{
    this->addAction(actionCut);
    this->addAction(actionCopy);
    this->addAction(actionCopyCode);
    this->addAction(actionPaste);
    this->addAction(actionPasteAsPlainText);

    this->addSeparator();

    this->addAction(actionUndo);
    this->addAction(actionRedo);

    this->addSeparator();

    this->addAction(actionLowercase);
    this->addAction(actionUppercase);

    this->addSeparator();

    this->addAction(actionSelectAll);
    this->addAction(actionOpenImage);
    this->addAction(actionOpenImageWith);
    this->addAction(actionEditImageProperties);
    this->addAction(actionEditMathExpression);
    this->addAction(actionGotoReference);

    // Аудио-действия — в подменю, их уже шесть и будет больше.
    // Название без "ссылки": покрывает вложения (feat/310)
    // и видео (feat/313, расшифровка по звуковой дорожке)
    voiceMenu=new QMenu(tr("Voice note / audio / video"), this);
    voiceMenu->setIcon(IconHelper::icon(":/resource/pic/playlist.svg"));
    voiceMenu->addAction(actionPlayVoice);
    voiceMenu->addAction(actionRangeVoice);
    voiceMenu->addAction(actionTranscribeVoice);
    voiceMenu->addAction(actionOriginalVoice);
    voiceMenu->addAction(actionRenameVoice);
    voiceMenu->addAction(actionMoveVoice);
    voiceMenu->addAction(actionDeleteVoice);
    this->addMenu(voiceMenu);

    this->addAction(actionMoveAttach);
    this->addAction(actionRemoveFolderBadge);
    this->addAction(actionShowNoteInFolder);
    this->addAction(actionEditReference);
    this->addAction(actionPasteNoteReference);
    this->addAction(actionInsertNoteReference);
    this->addAction(actionCopySecret);
    this->addAction(actionChangeSecretColor);
}

void EditorContextMenu::onActionUndo()
{
    update();
    if(actionUndo->isEnabled()) {
        emit undo();
    }
}

void EditorContextMenu::onActionRedo()
{
    update();
    if(actionRedo->isEnabled()) {
        emit redo();
    }
}

void EditorContextMenu::onActionCut()
{
    update();
    if(actionCut->isEnabled()) {
        emit cut();
    }
}

void EditorContextMenu::onActionCopy()
{
    update();
    if(actionCopy->isEnabled()) {
        emit copy();
    }
}

void EditorContextMenu::onActionPaste()
{
    update();
    if(actionPaste->isEnabled()) {
        emit paste();
    }
}

void EditorContextMenu::onActionPasteAsPlainText()
{
    update();
    if(actionPasteAsPlainText->isEnabled()) {
        emit pasteAsPlainText();
    }
}

void EditorContextMenu::onActionSelectAll()
{
    update();
    if(actionSelectAll->isEnabled()) {
        emit selectAll();
    }
}

void EditorContextMenu::onActionContextMenuEditImageProperties()
{
    update();
    if(actionEditImageProperties->isEnabled()) {
        emit contextMenuEditImageProperties();
    }
}

void EditorContextMenu::onActionContextMenuOpenImage()
{
    update();
    if(actionOpenImage->isEnabled()) {
        emit contextMenuOpenImage();
    }
}

void EditorContextMenu::onActionContextMenuOpenImageWith()
{
    update();
    if(actionOpenImageWith->isEnabled()) {
        emit contextMenuOpenImageWith();
    }
}

void EditorContextMenu::onActionContextMenuEditMathExpression()
{
    update();
    if(actionEditMathExpression->isEnabled()) {
        emit contextMenuEditMathExpression();
    }
}

void EditorContextMenu::onActionContextMenuGotoReference()
{
    update();
    if(actionGotoReference->isEnabled()) {
        emit contextMenuGotoReference();
    }
}

void EditorContextMenu::onActionContextMenuPlayVoice()
{
    update();
    if(actionPlayVoice->isEnabled()) {
        emit contextMenuPlayVoice();
    }
}

void EditorContextMenu::onActionContextMenuRangeVoice()
{
    update();
    if(actionRangeVoice->isEnabled()) {
        emit contextMenuRangeVoice();
    }
}

void EditorContextMenu::onActionContextMenuTranscribeVoice()
{
    update();
    if(actionTranscribeVoice->isEnabled()) {
        emit contextMenuTranscribeVoice();
    }
}

void EditorContextMenu::onActionContextMenuOriginalVoice()
{
    update();
    if(actionOriginalVoice->isEnabled()) {
        emit contextMenuOriginalVoice();
    }
}

void EditorContextMenu::onActionContextMenuRenameVoice()
{
    update();
    if(actionRenameVoice->isEnabled()) {
        emit contextMenuRenameVoice();
    }
}

void EditorContextMenu::onActionContextMenuMoveVoice()
{
    update();
    if(actionMoveVoice->isEnabled()) {
        emit contextMenuMoveVoice();
    }
}

void EditorContextMenu::onActionContextMenuMoveAttach()
{
    update();
    if(actionMoveAttach->isEnabled()) {
        emit contextMenuMoveAttach();
    }
}

void EditorContextMenu::onActionContextMenuRemoveFolderBadge()
{
    update();
    if(actionRemoveFolderBadge->isEnabled()) {
        emit contextMenuRemoveFolderBadge();
    }
}

void EditorContextMenu::onActionContextMenuShowNoteInFolder()
{
    update();
    if(actionShowNoteInFolder->isEnabled()) {
        emit contextMenuShowNoteInFolder();
    }
}

void EditorContextMenu::onActionContextMenuDeleteVoice()
{
    update();
    if(actionDeleteVoice->isEnabled()) {
        emit contextMenuDeleteVoice();
    }
}

void EditorContextMenu::onActionContextMenuEditReference()
{
    update();
    if(actionEditReference->isEnabled()) {
        emit contextMenuEditReference();
    }
}

void EditorContextMenu::onActionContextMenuPasteNoteReference()
{
    update();
    if(actionPasteNoteReference->isEnabled()) {
        emit contextMenuPasteNoteReference();
    }
}

void EditorContextMenu::onActionContextMenuInsertNoteReference()
{
    update();
    if(actionInsertNoteReference->isEnabled()) {
        emit contextMenuInsertNoteReference();
    }
}

void EditorContextMenu::onActionContextMenuCopySecret()
{
    update();
    if(actionCopySecret->isEnabled()) {
        emit contextMenuCopySecret();
    }
}

void EditorContextMenu::onActionContextMenuCopyCode()
{
    update();
    if(actionCopyCode->isEnabled()) {
        emit contextMenuCopyCode();
    }
}

void EditorContextMenu::onActionContextMenuChangeSecretColor()
{
    update();
    if(actionChangeSecretColor->isEnabled()) {
        emit contextMenuChangeSecretColor();
    }
}

void EditorContextMenu::onActionLowercase()
{
    update();
    if(actionLowercase->isEnabled()) {
        emit lowercase();
    }
}

void EditorContextMenu::onActionUppercase()
{
    update();
    if(actionUppercase->isEnabled()) {
        emit uppercase();
    }
}

