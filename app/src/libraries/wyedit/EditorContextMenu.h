#ifndef EDITORCONTEXTMENU_H
#define EDITORCONTEXTMENU_H

#include <QMenu>

class EditorContextMenu : public QMenu
{
 Q_OBJECT

public:
  EditorContextMenu(QWidget *parent=nullptr);
  ~EditorContextMenu(void);

 void update(void);

 // Подсказки орфографии сверху меню: слово под курсором с ошибкой,
 // за ним варианты исправления и добавление в словарь (см. 265).
 // Пункты динамические: пересоздаются при каждом показе
 void updateSpellActions(void);

 QList<QAction *> getActionsList(void);

 void setImageProperties(bool flag); // Активирование добавочного пункта меню "Свойства картинки")
 void setEditMathExpression(bool flag); // Активирование добавочного пункта меню "Редактирование формулы")
 void setGotoReference(bool flag); // Активирование добавочного пункта меню "Перейти по ссылке")
 void setPlayVoice(bool flag); // Пункт "Слушать" на голосовой ссылке
 void setRangeVoice(bool flag); // Пункт "Отрезок..." на голосовой ссылке/бабле
 void setTranscribeVoice(bool flag); // Пункт "Расшифровать..." на голосовой ссылке/бабле
 void setOriginalVoice(bool flag); // Пункт "Показать исходный бабл" на отрезке
 void setRenameVoice(bool flag);
 void setMoveVoice(bool flag); // Пункт "Переместить" на голосовой ссылке
 void setMoveAttach(bool flag); // Пункт "Переместить" на метке аттача
 void setRemoveFolderBadge(bool flag); // Пункт "Убрать метку" на метке папки
 void setDeleteVoice(bool flag); // Пункт "Удалить" на голосовой ссылке
 void setEditReference(bool flag); // Пункт "Редактировать ссылку", виден на ссылке
 void setPasteNoteReference(bool flag); // Пункт "Вставить ссылку на заметку", виден если в буфере внутренняя ссылка
 void setCopySecret(bool flag); // Показ пункта "Скопировать секрет"
 void setCopyCode(bool flag); // Показ пункта "Скопировать код"
 void setChangeSecretColor(bool flag); // Показ пункта "Изменить цвет секретов"
 void setPasteAsPlainText(bool flag);
 void setFormatToLowerCase(bool flag); // Активирование добавочного пункта меню "Строчные"
 void setFormatToUpperCase(bool flag); // Активирование добавочного пункта меню "ПРОПИСНЫЕ"

 // todo: разобраться, почему потребовалось иметь доступ к действиям Undo/Redo в этом месте
 inline QAction *getActionUndo() const {return actionUndo;}
 inline QAction *getActionRedo() const {return actionRedo;}

signals:
  void undo(void);
  void redo(void);
  void cut(void);
  void copy(void);
  void paste(void);
  void pasteAsPlainText(void);
  void selectAll(void);
  void contextMenuEditImageProperties(void);
  void contextMenuOpenImage(void);
  void contextMenuOpenImageWith(void);
  void contextMenuEditMathExpression(void);
  void contextMenuGotoReference(void);
  void contextMenuPlayVoice(void);
  void contextMenuRangeVoice(void);
  void contextMenuTranscribeVoice(void);
  void contextMenuOriginalVoice(void);
  void contextMenuRenameVoice(void);
  void contextMenuMoveVoice(void);
  void contextMenuMoveAttach(void);
  void contextMenuRemoveFolderBadge(void);
  void contextMenuShowNoteInFolder(void);
  void contextMenuDeleteVoice(void);
  void contextMenuEditReference(void);
  void contextMenuPasteNoteReference(void);
  void contextMenuInsertNoteReference(void);
  void contextMenuCopySecret(void);
 void contextMenuCopyCode(void);
  void contextMenuChangeSecretColor(void);
  void lowercase(void);
  void uppercase(void);

protected slots:

  void setupShortcuts(void);

private:

  QAction *actionUndo;
  QAction *actionRedo;
  QAction *actionCut;
  QAction *actionCopy;
  QAction *actionPaste;
  QAction *actionPasteAsPlainText;
  QAction *actionSelectAll;
  QAction *actionLowercase; // строчный
  QAction *actionUppercase; // ПРОПИСНЫЕ

  QAction *actionEditImageProperties;
  QAction *actionOpenImage;
  QAction *actionOpenImageWith;
  QAction *actionEditMathExpression;
  QAction *actionGotoReference;
  QAction *actionPlayVoice;
  QAction *actionRangeVoice;
  QAction *actionTranscribeVoice;
  QAction *actionOriginalVoice;
  QAction *actionRenameVoice;  QAction *actionMoveVoice;
  QAction *actionMoveAttach;
  QAction *actionRemoveFolderBadge;
  QAction *actionShowNoteInFolder;
  QAction *actionDeleteVoice;
  QAction *actionEditReference;
  QAction *actionPasteNoteReference;
  QAction *actionInsertNoteReference;
  QAction *actionCopySecret;
 QAction *actionCopyCode;
  QAction *actionChangeSecretColor;

  // Подменю аудио: Слушать, Отрезок, Исходник, Переименовать,
  // Переместить, Удалить. Видно только на голосе (см. update)
  QMenu *voiceMenu=nullptr;

  // Динамические пункты орфографии: чистятся при каждом update()
  QList<QAction *> spellActions;

  void setupActions(void);
  void setupSignals(void);
  void setupMenu(void);

protected slots:

  void onActionUndo(void);
  void onActionRedo(void);
  void onActionCut(void);
  void onActionCopy(void);
  void onActionPaste(void);
  void onActionPasteAsPlainText(void);
  void onActionSelectAll(void);
  void onActionContextMenuEditImageProperties(void);
  void onActionContextMenuOpenImage(void);
  void onActionContextMenuOpenImageWith(void);
  void onActionContextMenuEditMathExpression(void);
  void onActionContextMenuGotoReference(void);
  void onActionContextMenuPlayVoice(void);
  void onActionContextMenuRangeVoice(void);
  void onActionContextMenuTranscribeVoice(void);
  void onActionContextMenuOriginalVoice(void);
  void onActionContextMenuRenameVoice(void);
  void onActionContextMenuMoveVoice(void);
  void onActionContextMenuMoveAttach(void);
  void onActionContextMenuRemoveFolderBadge(void);
  void onActionContextMenuShowNoteInFolder(void);
  void onActionContextMenuDeleteVoice(void);
  void onActionContextMenuEditReference(void);
  void onActionContextMenuPasteNoteReference(void);
  void onActionContextMenuInsertNoteReference(void);
  void onActionContextMenuCopySecret(void);
 void onActionContextMenuCopyCode(void);
  void onActionContextMenuChangeSecretColor(void);

  void onActionLowercase();
  void onActionUppercase();

};

#endif // EDITORCONTEXTMENU_H
