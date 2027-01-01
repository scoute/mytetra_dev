# Please, set manual your target OS
# ANY_OS - for desktop Windows and Linux
# MEEGO_OS - for MEEGO
# ANDROID_OS - for Android
TARGET_OS=ANY_OS

# Build type
# "debug" or "release" (перекрывается из командной строки qmake:
# qmake ... BUILD_TYPE=release — портабл-скрипты так и делают)
isEmpty(BUILD_TYPE): BUILD_TYPE="debug"

# Enable console for Windows
# 0 - disable, 1 - enable (this is for compile mytetra.exe and rename to mytetra_debug.exe)
WINDOWS_CONSOLE_ENABLE=1

# Profiling enable
# 0 - disable, 1 - enable
PROFILING_ENABLE=0


##################
# Configure logic
##################

message(Building running in Qt major version: $${QT_MAJOR_VERSION})

# message(Value of QT_NO_SESSIONMANAGER is: $${QT_NO_SESSIONMANAGER})

# Flags for profile application
equals(PROFILING_ENABLE, 1) {
  message(Enable profiling)
  QMAKE_CXXFLAGS_DEBUG += -pg
  QMAKE_LFLAGS_DEBUG += -pg
}

# Enable C++14
greaterThan(QT_MAJOR_VERSION, 4) {
  CONFIG += c++14
} else {
  QMAKE_CXXFLAGS += -std=c++14
}

# Create define variable in C++ code
DEFINES+="ANY_OS=1"
DEFINES+="MEEGO_OS=2"
DEFINES+="ANDROID_OS=3"
DEFINES+="TARGET_OS=$${TARGET_OS}"

TEMPLATE = app
QT = gui \
    core \
    xml \
    svg \
    network \
    sql \
    concurrent
CONFIG += qt \
    warn_on

# If debug build
equals(BUILD_TYPE, "debug") {
  message(Is debug build)
  CONFIG += debug
} else {
  message(Is release build)
}

# If Windows console enable
equals(WINDOWS_CONSOLE_ENABLE, 1) {
  message(Is enable Windows console)
  CONFIG += console
}

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets \
                                        printsupport \
                                        multimedia

contains(TARGET_OS, ANY_OS) {
  DESTDIR = bin
  OBJECTS_DIR = build
  MOC_DIR = build
  UI_DIR = build
}


TARGET = mytetra
RESOURCES = bin/mytetra.qrc \
            bin/icons.qrc \ 
            bin/themes.qrc 
TRANSLATIONS = bin/resource/translations/mytetra_ru.ts \ 
               bin/resource/translations/mytetra_fr.ts \
               bin/resource/translations/mytetra_de.ts \
               bin/resource/translations/mytetra_ja.ts \
               bin/resource/translations/mytetra_zh.ts \
               bin/resource/translations/mytetra_hy.ts \
               bin/resource/translations/mytetra_es.ts \
               bin/resource/translations/mytetra_it.ts \
               bin/resource/translations/mytetra_pt.ts \
               bin/resource/translations/mytetra_nl.ts
CODECFORSRC  = utf8

# .qm собираются из .ts при каждой сборке и в репозиторий не коммитятся
# (бинарник 200КБ перекоммичивался при каждой правке перевода).
# lrelease обязан идти ДО rcc: иначе в ресурсы вшьются старые .qm
# или сборка упадет на свежих клонах, где .qm еще нет
win32: QMAKE_LRELEASE = $$[QT_INSTALL_BINS]/lrelease.exe
else: QMAKE_LRELEASE = $$[QT_INSTALL_BINS]/lrelease
for(ts, TRANSLATIONS): ABS_TS += $$_PRO_FILE_PWD_/$$ts
updateqm.input = ABS_TS
updateqm.output = ${QMAKE_FILE_PATH}/${QMAKE_FILE_BASE}.qm
updateqm.commands = $$QMAKE_LRELEASE ${QMAKE_FILE_IN} -qm ${QMAKE_FILE_OUT}
updateqm.CONFIG += no_link target_predeps
QMAKE_EXTRA_COMPILERS += updateqm

# QMAKE_LFLAGS += -L/usr/lib/qt4/lib
INCLUDEPATH += $${_PRO_FILE_PWD_}/src

# Прекомпилированный заголовок: Qt-модули и STL компилируются один раз.
# Состав в src/stable.h, только стабильное (см. комментарий в файле).
# CONFIG нужен явно: без precompile_header qmake игнорирует переменную
CONFIG += precompile_header
PRECOMPILED_HEADER = src/stable.h

contains(TARGET_OS, ANY_OS) {
  message(Building the any OS version...)
  SYSTEM_PROGRAM_NAME=mytetra
  BINARY_INSTALL_PATH=/usr/local/bin
}

contains(TARGET_OS, MEEGO_OS){
  message(Building the MeeGo OS version...)
  SYSTEM_PROGRAM_NAME=ru.webhamster.mytetra
  BINARY_INSTALL_PATH=/opt/$${SYSTEM_PROGRAM_NAME}/bin
}

contains(TARGET_OS, ANDROID_OS){
  message(Building the Android OS version...)
  SYSTEM_PROGRAM_NAME=mytetra
  BINARY_INSTALL_PATH=/
}


message(Set installation directory for binary file to $${BINARY_INSTALL_PATH})

# mytetra_binary.path=$${BINARY_INSTALL_PATH}
# mytetra_binary.files=bin/mytetra
# INSTALLS+=mytetra_binary
target.path=$${BINARY_INSTALL_PATH}
INSTALLS+=target

desktop_file.path=/usr/share/applications
contains(TARGET_OS, ANY_OS) {
  desktop_file.files=desktop/any/mytetra.desktop
}
contains(TARGET_OS, MEEGO_OS) {
  desktop_file.files=desktop/meego/mytetra.desktop
}
contains(TARGET_OS, ANDROID_OS) {
  desktop_file.files=desktop/any/mytetra.desktop
}
INSTALLS+=desktop_file

icon_scalable_file.path=/usr/share/icons/hicolor/scalable/apps
icon_scalable_file.files=desktop/mytetra.svg
INSTALLS+=icon_scalable_file

icon_48_file.path=/usr/share/icons/hicolor/48x48/apps
icon_48_file.files=desktop/mytetra.png
INSTALLS+=icon_48_file


HEADERS = src/main.h \
    src/stable.h \
    src/controllers/databasesManagement/DatabasesManagementController.h \
    src/libraries/InternalClipboard.h \
    src/libraries/OrderedMap.h \
    src/libraries/RandomInitter.h \
    src/libraries/helpers/ActionHelper.h \
    src/libraries/helpers/ConfigEditorHelper.h \
    src/libraries/helpers/CssHelper.h \
    src/libraries/helpers/IconHelper.h \
    src/libraries/helpers/DebugHelper.h \
    src/libraries/helpers/DiskHelper.h \
    src/libraries/helpers/GestureHelper.h \
    src/libraries/helpers/HtmlHelper.h \
    src/libraries/helpers/LinkHelper.h \
    src/libraries/helpers/LanguageHelper.h \
    src/libraries/helpers/MessageHelper.h \
    src/libraries/helpers/ObjectHelper.h \
    src/libraries/helpers/PaletteHelper.h \
    src/libraries/helpers/ScreenHelper.h \
    src/libraries/helpers/SortHelper.h \
    src/libraries/helpers/UniqueIdHelper.h \
    src/libraries/mcp/McpServer.h \
    src/libraries/mcp/McpServerPrivate.h \
    src/libraries/mcp/McpTools.h \
    src/libraries/mcp/McpToolsPrivate.h \
    src/libraries/OpusFileWriter.h \
    src/libraries/OpusFileReader.h \
    src/libraries/OpusPlayer.h \
    src/libraries/SpectralNoiseSuppress.h \
    src/libraries/wyedit/EditorConfigMathExpression.h \
    src/libraries/wyedit/EditorDropDownButton.h \
    src/libraries/wyedit/EditorShowTextDispatcher.h \
    src/libraries/wyedit/EditorFloatToc.h \
    src/libraries/wyedit/EditorToolPseudoButton.h \
    src/libraries/wyedit/mvc/models/editorToolbarSettings/EditorToolbarSettingsAbstractModel.h \
    src/libraries/wyedit/mvc/models/editorToolbarSettings/EditorToolbarSettingsAvailableToolsModel.h \
    src/libraries/wyedit/mvc/models/editorToolbarSettings/EditorToolbarSettingsUsedToolsModel.h \
    src/libraries/wyedit/mvc/views/editorToolbarSettings/EditorToolbarCommandsListView.h \
    src/models/appConfig/AppFiles.h \
    src/models/databasesManagement/DatabasesManagementModel.h \
    src/models/databasesManagement/KnownBasesConfig.h \
    src/views/appConfigWindow/AppConfigPage_Appearance.h \
    src/views/appConfigWindow/AppConfigPage_History.h \
    src/views/appConfigWindow/AppConfigPage_Favorites.h \
    src/views/appConfigWindow/AppConfigPage_Search.h \
    src/views/appConfigWindow/AppConfigPage_Spellcheck.h \
    src/views/appConfigWindow/AppConfigPage_Clipper.h \
    src/views/appConfigWindow/AppConfigPage_Mcp.h \
    src/views/appConfigWindow/AppConfigPage_Voice.h \
    src/views/appConfigWindow/AppConfigPage_Theme.h \
    src/views/mcpHistory/McpHistoryDialog.h \
    src/views/consoleEmulator/CommandRunner.h \
    src/views/databasesManagement/DatabasesManagementPathDelegate.h \
    src/views/databasesManagement/DatabasesManagementScreen.h \
    src/views/databasesManagement/DatabasesManagementTable.h \
    src/views/installDialog/InstallDialog.h \
    src/views/themeChooseDialog/ThemeChooseDialog.h \
    src/views/recordTable/RecordTableScreen.h \
    src/views/recordTable/RecordTableView.h \
    src/views/record/RecordInfoFieldsEditor.h \
    src/views/record/InfoFieldEnter.h \
    src/views/record/MetaEditor.h \
    src/views/historyPanel/HistoryPanel.h \
    src/views/tagsPanel/TagsPanel.h \
    src/views/favoritesPanel/FavoritesPanel.h \
    src/views/backlinksPanel/BacklinksPanel.h \
    src/views/notePicker/NotePickerDialog.h \
    src/views/clipBranchDialog/ClipBranchDialog.h \
    src/views/contentGallery/ContentGallery.h \
    src/views/contentGallery/GalleryTileDelegate.h \
    src/views/changeHistory/ChangeHistoryDialog.h \
    src/views/voiceNote/VoiceRecorderDialog.h \
    src/views/voiceNote/TranscribeEngineDialog.h \
    src/views/voiceNote/VoicePlayerDialog.h \
    src/views/voiceNote/AudioTagDialog.h \
    src/libraries/wyedit/Editor.h \
    src/libraries/wyedit/EditorConfig.h \
    src/libraries/wyedit/EditorConfigDialog.h \
    src/libraries/wyedit/EditorConfigFont.h \
    src/libraries/wyedit/EditorConfigMisc.h \
    src/libraries/wyedit/EditorFindDialog.h \
    src/libraries/wyedit/EditorFindBar.h \
    src/libraries/wyedit/EditorImageOpenDialog.h \
    src/views/mainWindow/MainWindow.h \
    src/views/mainWindow/McpGuiBridge.h \
    src/views/mainWindow/MenuBuilder.h \
    src/views/mainWindow/TrayManager.h \
    src/views/printPreview/PrintPreview.h \
    src/views/printPreview/PreviewView.h \
    src/views/toolbarSettings/MainToolbarSettingsScreen.h \
    src/models/tree/XmlTree.h \
    src/models/tree/TreeModel.h \
    src/models/tree/TreeItem.h \
    src/models/tree/KnowTreeModel.h \
    src/models/recordTable/RecordTableData.h \
    src/models/recordTable/RecordTableModel.h \
    src/models/recordTable/RecordTableProxyModel.h \
    src/models/appConfig/AppConfig.h \
    src/views/record/AddNewRecord.h \
    src/libraries/ClipboardRecords.h \
    src/views/tree/TreeScreen.h \
    src/views/findInBaseScreen/FindScreen.h \
    src/views/findInBaseScreen/VariantPrefixProxy.h \
    src/views/findInBaseScreen/FindTableWidget.h \
    src/views/semanticSearch/SemanticIndexDialog.h \
    src/views/appConfigWindow/AppConfigDialog.h \
    src/views/appConfigWindow/ConfigDialog.h \
    src/views/appConfigWindow/ConfigPage.h \
    src/views/appConfigWindow/AppConfigPage_Main.h \
    src/views/appConfigWindow/AppConfigPage_Misc.h \
    src/views/appConfigWindow/AppConfigPage_Crypt.h \
    src/views/appConfigWindow/AppConfigPage_Synchro.h \
    src/views/appConfigWindow/AppConfigPage_RecordTable.h \
    src/views/appConfigWindow/AppConfigPage_Tree.h \
    src/libraries/telegram/TelegramImport.h \
    src/views/telegram/TelegramImportDialog.h \
    src/models/appConfig/AppConfigUpdater.h \
    src/libraries/TrashMonitoring.h \
    src/libraries/wyedit/EditorContextMenu.h \
    src/libraries/wyedit/EditorTextArea.h \
    src/libraries/wyedit/indentslider/IndentSlider.h \
    src/libraries/wyedit/EditorSplitCellForm.h \
    src/libraries/wyedit/EditorAbsTableCell.h \
    src/libraries/wyedit/EditorAbsTable.h \
    src/libraries/wyedit/EditorAddTableForm.h \
    src/libraries/wyedit/EditorImageProperties.h \
    src/libraries/wyedit/EditorSpecialCharDialog.h \
    src/libraries/wyedit/EditorMultiLineInputDialog.h \
    src/libraries/wyedit/HtmlSourceEdit.h \
    src/libraries/wyedit/HtmlTagTree.h \
    src/libraries/FixedParameters.h \
    src/libraries/WindowSwitcher.h \
    src/libraries/wyedit/EditorShowText.h \
    src/views/recordTable/RecordTablePrint.h \
    src/models/recordTable/Record.h \
    src/models/attachTable/Attach.h \
    src/models/attachTable/AttachTableData.h \
    src/models/attachTable/AttachTableModel.h \
    src/views/attachTable/AttachTableView.h \
    src/views/attachTable/AttachTableTileView.h \
    src/views/attachTable/AttachTableTileDelegate.h \
    src/views/attachTable/AttachTableScreen.h \
    src/controllers/attachTable/AttachTableController.h \
    src/controllers/recordTable/RecordTableController.h \
    src/views/dialog/ReduceMessageBox.h \
    src/views/dialog/OverTextToolButton.h \
    src/libraries/crypt/CryptService.h \
    src/libraries/crypt/CryptMigrate.h \
    src/libraries/crypt/CipherBackend.h \
    src/libraries/crypt/RC5CipherBackend.h \
    src/libraries/crypt/XChaChaCipherBackend.h \
    src/libraries/wyedit/EditorToolBar.h \
    src/libraries/wyedit/formatters/TypefaceFormatter.h \
    src/libraries/wyedit/formatters/Formatter.h \
    src/libraries/wyedit/formatters/PlacementFormatter.h \
    src/libraries/wyedit/formatters/ListFormatter.h \
    src/libraries/wyedit/formatters/TableFormatter.h \
    src/libraries/wyedit/formatters/ImageFormatter.h \
    src/libraries/wyedit/formatters/AudioFormatter.h \
    src/libraries/wyedit/formatters/VoiceBubbleObject.h \
    src/libraries/wyedit/EditorIndentSliderAssistant.h \
    src/libraries/wyedit/EditorToolBarAssistant.h \
    src/libraries/TraceLogger.h \
    src/libraries/wyedit/formatters/ReferenceFormatter.h \
    src/libraries/wyedit/formatters/SecretFormatter.h \
    src/libraries/wyedit/EditorCursorPositionDetector.h \
    src/libraries/Downloader.h \
    src/views/actionLog/ActionLogScreen.h \
    src/views/actionLog/ActionLogView.h \
    src/controllers/actionLog/ActionLogController.h \
    src/models/actionLog/ActionLogModel.h \
    src/libraries/ActionLogger.h \
    src/libraries/wyedit/EditorTablePropertiesForm.h \
    src/views/appConfigWindow/AppConfigPage_Attach.h \
    src/libraries/TimerMonitoring.h \
    src/libraries/PreviewFileDialog.h \
    src/libraries/IconSelectDialog.h \
    src/libraries/PeriodicCheckBase.h \
    src/libraries/PeriodicSyncro.h \
    src/libraries/wyedit/EditorFontSizeComboBox.h \
    src/libraries/wyedit/EditorFontFamilyComboBox.h \
    src/libraries/wyedit/formatters/MathExpressionFormatter.h \
    src/libraries/ShortcutManager.h \
    src/views/shortcutSettings/ShortcutSettingsScreen.h \
    src/views/shortcutSettings/ShortcutSettingsView.h \
    src/controllers/shortcutSettings/ShortcutSettingsController.h \
    src/models/shortcutSettings/ShortcutSettingsModel.h \
    src/views/appConfigWindow/AppConfigPage_Keyboard.h \
    src/views/shortcutSettings/HotKeyGrabber.h \
    src/libraries/wyedit/mvc/views/editorToolbarSettings/EditorToolbarSettingsScreen.h \
    src/libraries/wyedit/mvc/controllers/editorToolbarSettings/EditorToolbarUsedCommandsController.h \
    src/libraries/wyedit/mvc/controllers/editorToolbarSettings/EditorToolbarAvailableCommandsController.h \
    src/libraries/wyedit/EditorConfigToolbars.h \
    src/libraries/wyedit/EditorMathExpressionDialog.h

lessThan(QT_MAJOR_VERSION,5) {
HEADERS+=src/libraries/qtSingleApplication/qtsingleapplication.h \
    src/libraries/qtSingleApplication/qtlockedfile.h \
    src/libraries/qtSingleApplication/qtlocalpeer.h \
    src/libraries/qtSingleApplication/qtsinglecoreapplication.h
}
else {
HEADERS+=src/libraries/qtSingleApplication5/qtsingleapplication.h \
    src/libraries/qtSingleApplication5/qtlockedfile.h \
    src/libraries/qtSingleApplication5/qtlocalpeer.h \
    src/libraries/qtSingleApplication5/qtsinglecoreapplication.h
}

HEADERS+=\
    src/libraries/ClipboardBranch.h \
    src/libraries/GitHelper.h \
    src/libraries/UnifiedDiff.h \
    src/libraries/ChangeHistory.h \
    src/libraries/VoiceNoteHelper.h \
    src/libraries/VoiceTranscript.h \
    src/libraries/SemanticSidecarClient.h \
    src/libraries/SemanticChunker.h \
    src/libraries/SemanticIndexer.h \
    src/libraries/VoiceTranscriptRunner.h \
    src/libraries/TinyTranscriptRunner.h \
    src/libraries/audio/PlaylistStorage.h \
    src/libraries/audio/PlaylistPlayer.h \
    src/views/playlistPanel/PlaylistPanel.h \
    src/libraries/GlobalParameters.h \
    src/libraries/AppContext.h \
    src/libraries/crypt/CryptKeyHolder.h \
    src/models/dataBaseConfig/DataBaseConfig.h \
    src/models/appConfig/AppConfigStorage.h \
    src/models/appConfig/SettingsTransfer.h \
    src/models/appConfig/AppConfigUi.h \
    src/models/appConfig/AppConfigFind.h \
    src/models/appConfig/AppConfigSync.h \
    src/models/appConfig/AppConfigGeneral.h \
    src/models/appConfig/AppConfigCrypto.h \
    src/models/appConfig/AppConfigRecordTable.h \
    src/models/appConfig/AppConfigClipper.h \
    src/models/appConfig/AppConfigServices.h \
    src/views/enterPassword/EnterPassword.h \
    src/views/consoleEmulator/ConsoleEmulator.h \
    src/views/waitClock/WaitClock.h \
    src/libraries/WalkHistory.h \
    src/libraries/VisitHistory.h \
    src/libraries/Favorites.h \
    src/libraries/BacklinkIndex.h \
    src/libraries/FtsTextIndex.h \
    src/libraries/SemanticSearchEngine.h \
    src/libraries/SpellChecker.h \
    src/libraries/SpellHighlighter.h \
    src/libraries/SearchVariants.h \
    src/libraries/Clipper.h \
    src/libraries/ClipperPrivate.h \
    src/libraries/crypt/Pbkdf2Qt.h \
    src/libraries/crypt/RC5Simple.h \
    src/libraries/crypt/Password.h \
    src/libraries/MtComboBox.h \
    src/libraries/MtTableWidget.h \
    src/views/tree/KnowTreeView.h \
    src/views/tree/KnowTreeDelegate.h \
    src/libraries/MtStyledItemDelegate.h \
    src/libraries/sync/SyncIdentity.h \
    src/libraries/sync/SyncPairCrypto.h \
    src/libraries/sync/SyncTls.h \
    src/libraries/sync/SyncDataCrypto.h \
    src/libraries/sync/SyncPairQr.h \
    src/libraries/sync/SyncPairing.h \
    src/libraries/sync/SyncPairFlow.h \
    src/libraries/sync/SyncServer.h \
    src/libraries/sync/SyncHandshake.h \
    src/libraries/sync/SyncSidecar.h \
    src/libraries/sync/SyncDiscovery.h \
    src/libraries/sync/SyncDiff.h \
    src/libraries/sync/SyncPreview.h \
    src/libraries/sync/SyncManifest.h \
    src/libraries/sync/SyncHub.h \
    src/libraries/sync/SyncNoteIo.h \
    src/libraries/sync/SyncValidation.h \
    src/libraries/sync/SyncCounts.h \
    src/libraries/sync/SyncScope.h \
    src/libraries/sync/SyncTombstones.h \
    src/libraries/sync/SyncHttp.h \
    src/libraries/sync/SyncSession.h \
    src/libraries/sync/SyncClient.h \
    src/libraries/sync/SyncDebug.h \
    src/views/sync/SyncPreviewDialog.h \
    src/views/sync/SyncProgressWindow.h \
    src/views/sync/SyncMeld.h \
    src/views/sync/SyncDevicesDialog.h \
    src/views/sync/SyncPairDialogs.h

SOURCES = src/main.cpp \
    src/controllers/databasesManagement/DatabasesManagementController.cpp \
    src/libraries/InternalClipboard.cpp \
    src/libraries/OrderedMap.cpp \
    src/libraries/RandomInitter.cpp \
    src/libraries/helpers/ActionHelper.cpp \
    src/libraries/helpers/ConfigEditorHelper.cpp \
    src/libraries/helpers/CssHelper.cpp \
    src/libraries/helpers/IconHelper.cpp \
    src/libraries/helpers/DebugHelper.cpp \
    src/libraries/helpers/DiskHelper.cpp \
    src/libraries/helpers/GestureHelper.cpp \
    src/libraries/helpers/HtmlHelper.cpp \
    src/libraries/helpers/LinkHelper.cpp \
    src/libraries/helpers/LanguageHelper.cpp \
    src/libraries/helpers/MessageHelper.cpp \
    src/libraries/helpers/ObjectHelper.cpp \
    src/libraries/helpers/PaletteHelper.cpp \
    src/libraries/helpers/ScreenHelper.cpp \
    src/libraries/helpers/SortHelper.cpp \
    src/libraries/helpers/UniqueIdHelper.cpp \
    src/libraries/mcp/McpServer.cpp \
    src/libraries/mcp/McpServerTools.cpp \
    src/libraries/mcp/McpServerGui.cpp \
    src/libraries/mcp/McpServerSession.cpp \
    src/libraries/mcp/McpServerBatch.cpp \
    src/libraries/mcp/McpTools.cpp \
    src/libraries/mcp/McpToolsRead.cpp \
    src/libraries/mcp/McpToolsWrite.cpp \
    src/libraries/mcp/McpToolsTags.cpp \
    src/libraries/mcp/McpToolsAttach.cpp \
    src/libraries/OpusFileWriter.cpp \
    src/libraries/OpusFileReader.cpp \
    src/libraries/OpusPlayer.cpp \
    src/libraries/SpectralNoiseSuppress.cpp \
    src/libraries/wyedit/EditorConfigMathExpression.cpp \
    src/libraries/wyedit/EditorDropDownButton.cpp \
    src/libraries/wyedit/EditorShowTextDispatcher.cpp \
    src/libraries/wyedit/EditorFloatToc.cpp \
    src/libraries/wyedit/EditorToolPseudoButton.cpp \
    src/libraries/wyedit/mvc/models/editorToolbarSettings/EditorToolbarSettingsAbstractModel.cpp \
    src/libraries/wyedit/mvc/models/editorToolbarSettings/EditorToolbarSettingsAvailableToolsModel.cpp \
    src/libraries/wyedit/mvc/models/editorToolbarSettings/EditorToolbarSettingsUsedToolsModel.cpp \
    src/libraries/wyedit/mvc/views/editorToolbarSettings/EditorToolbarCommandsListView.cpp \
    src/models/appConfig/AppFiles.cpp \
    src/models/databasesManagement/DatabasesManagementModel.cpp \
    src/models/databasesManagement/KnownBasesConfig.cpp \
    src/views/appConfigWindow/AppConfigPage_Appearance.cpp \
    src/views/appConfigWindow/AppConfigPage_History.cpp \
    src/views/appConfigWindow/AppConfigPage_Favorites.cpp \
    src/views/appConfigWindow/AppConfigPage_Search.cpp \
    src/views/appConfigWindow/AppConfigPage_Spellcheck.cpp \
    src/views/appConfigWindow/AppConfigPage_Clipper.cpp \
    src/views/appConfigWindow/AppConfigPage_Mcp.cpp \
    src/views/appConfigWindow/AppConfigPage_Voice.cpp \
    src/views/appConfigWindow/AppConfigPage_Theme.cpp \
    src/views/mcpHistory/McpHistoryDialog.cpp \
    src/views/consoleEmulator/CommandRunner.cpp \
    src/views/databasesManagement/DatabasesManagementPathDelegate.cpp \
    src/views/databasesManagement/DatabasesManagementScreen.cpp \
    src/views/databasesManagement/DatabasesManagementTable.cpp \
    src/views/installDialog/InstallDialog.cpp \
    src/views/themeChooseDialog/ThemeChooseDialog.cpp \
    src/views/recordTable/RecordTableScreen.cpp \
    src/views/recordTable/RecordTableView.cpp \
    src/views/record/RecordInfoFieldsEditor.cpp \
    src/views/record/InfoFieldEnter.cpp \
    src/views/record/MetaEditor.cpp \
    src/views/historyPanel/HistoryPanel.cpp \
    src/views/tagsPanel/TagsPanel.cpp \
    src/views/favoritesPanel/FavoritesPanel.cpp \
    src/views/backlinksPanel/BacklinksPanel.cpp \
    src/views/notePicker/NotePickerDialog.cpp \
    src/views/clipBranchDialog/ClipBranchDialog.cpp \
    src/views/contentGallery/ContentGallery.cpp \
    src/views/contentGallery/GalleryTileDelegate.cpp \
    src/views/changeHistory/ChangeHistoryDialog.cpp \
    src/views/voiceNote/VoiceRecorderDialog.cpp \
    src/views/voiceNote/TranscribeEngineDialog.cpp \
    src/views/voiceNote/VoicePlayerDialog.cpp \
    src/views/voiceNote/AudioTagDialog.cpp \
    src/libraries/wyedit/Editor.cpp \
    src/libraries/wyedit/EditorConfig.cpp \
    src/libraries/wyedit/EditorConfigDialog.cpp \
    src/libraries/wyedit/EditorConfigFont.cpp \
    src/libraries/wyedit/EditorConfigMisc.cpp \
    src/libraries/wyedit/EditorFindDialog.cpp \
    src/libraries/wyedit/EditorFindBar.cpp \
    src/libraries/wyedit/EditorImageOpenDialog.cpp \
    src/views/mainWindow/MainWindow.cpp \
    src/views/mainWindow/MainWindowMenus.cpp \
    src/views/mainWindow/MainWindowLayout.cpp \
    src/views/mainWindow/MainWindowMcp.cpp \
    src/views/mainWindow/MainWindowTray.cpp \
    src/views/mainWindow/McpGuiBridge.cpp \
    src/views/mainWindow/MenuBuilder.cpp \
    src/views/mainWindow/TrayManager.cpp \
    src/views/printPreview/PrintPreview.cpp \
    src/views/printPreview/PreviewView.cpp \
    src/views/toolbarSettings/MainToolbarSettingsScreen.cpp \
    src/models/tree/XmlTree.cpp \
    src/models/tree/TreeModel.cpp \
    src/models/tree/TreeItem.cpp \
    src/models/tree/KnowTreeModel.cpp \
    src/models/tree/KnowTreeModelSync.cpp \
    src/models/recordTable/RecordTableData.cpp \
    src/models/recordTable/RecordTableDataSync.cpp \
    src/models/recordTable/RecordTableModel.cpp \
    src/models/recordTable/RecordTableProxyModel.cpp \
    src/models/appConfig/AppConfig.cpp \
    src/views/record/AddNewRecord.cpp \
    src/libraries/ClipboardRecords.cpp \
    src/views/tree/TreeScreen.cpp \
    src/views/tree/TreeScreenSetup.cpp \
    src/views/tree/TreeScreenEdit.cpp \
    src/views/tree/TreeScreenClipboard.cpp \
    src/views/tree/TreeScreenView.cpp \
    src/views/findInBaseScreen/FindScreen.cpp \
    src/views/findInBaseScreen/VariantPrefixProxy.cpp \
    src/views/findInBaseScreen/FindTableWidget.cpp \
    src/views/semanticSearch/SemanticIndexDialog.cpp \
    src/views/appConfigWindow/AppConfigDialog.cpp \
    src/views/appConfigWindow/ConfigDialog.cpp \
    src/views/appConfigWindow/ConfigPage.cpp \
    src/views/appConfigWindow/AppConfigPage_Main.cpp \
    src/views/appConfigWindow/AppConfigPage_Misc.cpp \
    src/views/appConfigWindow/AppConfigPage_Crypt.cpp \
    src/views/appConfigWindow/AppConfigPage_Synchro.cpp \
    src/views/appConfigWindow/AppConfigPage_RecordTable.cpp \
    src/views/appConfigWindow/AppConfigPage_Tree.cpp \
    src/libraries/telegram/TelegramImport.cpp \
    src/views/telegram/TelegramImportDialog.cpp \
    src/models/appConfig/AppConfigUpdater.cpp \
    src/libraries/TrashMonitoring.cpp \
    src/libraries/wyedit/EditorContextMenu.cpp \
    src/libraries/wyedit/EditorTextArea.cpp \
    src/libraries/wyedit/indentslider/IndentSlider.cpp \
    src/libraries/wyedit/EditorSplitCellForm.cpp \
    src/libraries/wyedit/EditorAbsTableCell.cpp \
    src/libraries/wyedit/EditorAbsTable.cpp \
    src/libraries/wyedit/EditorAddTableForm.cpp \
    src/libraries/wyedit/EditorImageProperties.cpp \
    src/libraries/wyedit/EditorSpecialCharDialog.cpp \
    src/libraries/wyedit/EditorMultiLineInputDialog.cpp \
    src/libraries/wyedit/HtmlSourceEdit.cpp \
    src/libraries/wyedit/HtmlTagTree.cpp \
    src/libraries/FixedParameters.cpp \
    src/libraries/WindowSwitcher.cpp \
    src/libraries/wyedit/EditorShowText.cpp \
    src/views/recordTable/RecordTablePrint.cpp \
    src/models/recordTable/Record.cpp \
    src/models/attachTable/Attach.cpp \
    src/models/attachTable/AttachTableData.cpp \
    src/models/attachTable/AttachTableModel.cpp \
    src/views/attachTable/AttachTableView.cpp \
    src/views/attachTable/AttachTableTileView.cpp \
    src/views/attachTable/AttachTableTileDelegate.cpp \
    src/views/attachTable/AttachTableScreen.cpp \
    src/controllers/recordTable/RecordTableController.cpp \
    src/controllers/attachTable/AttachTableController.cpp \
    src/views/dialog/ReduceMessageBox.cpp \
    src/views/dialog/OverTextToolButton.cpp \
    src/libraries/crypt/CryptService.cpp \
    src/libraries/crypt/CryptMigrate.cpp \
    src/libraries/crypt/RC5CipherBackend.cpp \
    src/libraries/crypt/XChaChaCipherBackend.cpp \
    src/libraries/wyedit/EditorToolBar.cpp \
    src/libraries/wyedit/formatters/TypefaceFormatter.cpp \
    src/libraries/wyedit/formatters/TypefaceFormatterCode.cpp \
    src/libraries/wyedit/formatters/TypefaceFormatterHeadings.cpp \
    src/libraries/wyedit/formatters/TypefaceFormatterFont.cpp \
    src/libraries/wyedit/formatters/TypefaceFormatterCleanup.cpp \
    src/libraries/wyedit/formatters/Formatter.cpp \
    src/libraries/wyedit/formatters/PlacementFormatter.cpp \
    src/libraries/wyedit/formatters/ListFormatter.cpp \
    src/libraries/wyedit/formatters/TableFormatter.cpp \
    src/libraries/wyedit/formatters/ImageFormatter.cpp \
    src/libraries/wyedit/formatters/AudioFormatter.cpp \
    src/libraries/wyedit/formatters/VoiceBubbleObject.cpp \
    src/libraries/wyedit/EditorIndentSliderAssistant.cpp \
    src/libraries/wyedit/EditorToolBarAssistant.cpp \
    src/libraries/TraceLogger.cpp \
    src/libraries/wyedit/formatters/ReferenceFormatter.cpp \
    src/libraries/wyedit/formatters/SecretFormatter.cpp \
    src/libraries/wyedit/EditorCursorPositionDetector.cpp \
    src/libraries/Downloader.cpp \
    src/views/actionLog/ActionLogScreen.cpp \
    src/views/actionLog/ActionLogView.cpp \
    src/controllers/actionLog/ActionLogController.cpp \
    src/models/actionLog/ActionLogModel.cpp \
    src/libraries/ActionLogger.cpp \
    src/libraries/wyedit/EditorTablePropertiesForm.cpp \
    src/views/appConfigWindow/AppConfigPage_Attach.cpp \
    src/libraries/TimerMonitoring.cpp \
    src/libraries/PreviewFileDialog.cpp \
    src/libraries/IconSelectDialog.cpp \
    src/libraries/PeriodicCheckBase.cpp \
    src/libraries/PeriodicSyncro.cpp \
    src/libraries/wyedit/EditorFontSizeComboBox.cpp \
    src/libraries/wyedit/EditorFontFamilyComboBox.cpp \
    src/libraries/wyedit/formatters/MathExpressionFormatter.cpp \
    src/libraries/ShortcutManager.cpp \
    src/views/shortcutSettings/ShortcutSettingsScreen.cpp \
    src/views/shortcutSettings/ShortcutSettingsView.cpp \
    src/controllers/shortcutSettings/ShortcutSettingsController.cpp \
    src/models/shortcutSettings/ShortcutSettingsModel.cpp \
    src/views/appConfigWindow/AppConfigPage_Keyboard.cpp \
    src/views/shortcutSettings/HotKeyGrabber.cpp \
    src/libraries/wyedit/mvc/views/editorToolbarSettings/EditorToolbarSettingsScreen.cpp \
    src/libraries/wyedit/mvc/controllers/editorToolbarSettings/EditorToolbarUsedCommandsController.cpp \
    src/libraries/wyedit/mvc/controllers/editorToolbarSettings/EditorToolbarAvailableCommandsController.cpp \
    src/libraries/wyedit/EditorConfigToolbars.cpp \
    src/libraries/wyedit/EditorMathExpressionDialog.cpp

lessThan(QT_MAJOR_VERSION,5) {
SOURCES+=src/libraries/qtSingleApplication/qtsingleapplication.cpp \
    src/libraries/qtSingleApplication/qtlockedfile.cpp \
    src/libraries/qtSingleApplication/qtlockedfile_unix.cpp \
    src/libraries/qtSingleApplication/qtlockedfile_win.cpp \
    src/libraries/qtSingleApplication/qtlocalpeer.cpp \
    src/libraries/qtSingleApplication/qtsinglecoreapplication.cpp
}
else {
SOURCES+=src/libraries/qtSingleApplication5/qtsingleapplication.cpp \
    src/libraries/qtSingleApplication5/qtlockedfile.cpp \
    src/libraries/qtSingleApplication5/qtlockedfile_unix.cpp \
    src/libraries/qtSingleApplication5/qtlockedfile_win.cpp \
    src/libraries/qtSingleApplication5/qtlocalpeer.cpp \
    src/libraries/qtSingleApplication5/qtsinglecoreapplication.cpp
}

SOURCES+=\
    src/libraries/ClipboardBranch.cpp \
    src/libraries/GitHelper.cpp \
    src/libraries/UnifiedDiff.cpp \
    src/libraries/ChangeHistory.cpp \
    src/libraries/VoiceNoteHelper.cpp \
    src/libraries/VoiceTranscript.cpp \
    src/libraries/SemanticSidecarClient.cpp \
    src/libraries/SemanticChunker.cpp \
    src/libraries/SemanticIndexer.cpp \
    src/libraries/VoiceTranscriptRunner.cpp \
    src/libraries/TinyTranscriptRunner.cpp \
    src/libraries/audio/PlaylistStorage.cpp \
    src/libraries/audio/PlaylistPlayer.cpp \
    src/views/playlistPanel/PlaylistPanel.cpp \
    src/libraries/GlobalParameters.cpp \
    src/libraries/AppContext.cpp \
    src/libraries/crypt/CryptKeyHolder.cpp \
    src/models/dataBaseConfig/DataBaseConfig.cpp \
    src/models/appConfig/AppConfigStorage.cpp \
    src/models/appConfig/SettingsTransfer.cpp \
    src/models/appConfig/AppConfigUi.cpp \
    src/models/appConfig/AppConfigFind.cpp \
    src/models/appConfig/AppConfigSync.cpp \
    src/models/appConfig/AppConfigWifiSync.cpp \
    src/models/appConfig/AppConfigGeneral.cpp \
    src/models/appConfig/AppConfigCrypto.cpp \
    src/models/appConfig/AppConfigRecordTable.cpp \
    src/models/appConfig/AppConfigClipper.cpp \
    src/models/appConfig/AppConfigServices.cpp \
    src/models/appConfig/AppConfigTables.cpp \
    src/views/enterPassword/EnterPassword.cpp \
    src/views/consoleEmulator/ConsoleEmulator.cpp \
    src/views/waitClock/WaitClock.cpp \
    src/libraries/WalkHistory.cpp \
    src/libraries/VisitHistory.cpp \
    src/libraries/Favorites.cpp \
    src/libraries/BacklinkIndex.cpp \
    src/libraries/FtsTextIndex.cpp \
    src/libraries/SemanticSearchEngine.cpp \
    src/libraries/SpellChecker.cpp \
    src/libraries/SpellHighlighter.cpp \
    src/libraries/SearchVariants.cpp \
    src/libraries/Clipper.cpp \
    src/libraries/ClipperParse.cpp \
    src/libraries/ClipperPipeline.cpp \
    src/libraries/ClipperHotkey.cpp \
    src/libraries/crypt/Pbkdf2Qt.cpp \
    src/libraries/crypt/RC5Simple.cpp \
    src/libraries/crypt/Password.cpp \
    src/libraries/MtComboBox.cpp \
    src/libraries/MtTableWidget.cpp \
    src/views/tree/KnowTreeView.cpp \
    src/views/tree/KnowTreeDelegate.cpp \
    src/libraries/MtStyledItemDelegate.cpp \
    src/libraries/sync/SyncIdentity.cpp \
    src/libraries/sync/SyncPairCrypto.cpp \
    src/libraries/sync/SyncTls.cpp \
    src/libraries/sync/SyncDataCrypto.cpp \
    src/libraries/sync/SyncPairQr.cpp \
    src/libraries/sync/SyncPairing.cpp \
    src/libraries/sync/SyncPairFlow.cpp \
    src/libraries/sync/SyncServer.cpp \
    src/libraries/sync/SyncHandshake.cpp \
    src/libraries/sync/SyncSidecar.cpp \
    src/libraries/sync/SyncDiscovery.cpp \
    src/libraries/sync/SyncDiff.cpp \
    src/libraries/sync/SyncPreview.cpp \
    src/libraries/sync/SyncManifest.cpp \
    src/libraries/sync/SyncHub.cpp \
    src/libraries/sync/SyncClient.cpp \
    src/libraries/sync/SyncNoteIo.cpp \
    src/libraries/sync/SyncHttp.cpp \
    src/libraries/sync/SyncCounts.cpp \
    src/libraries/sync/SyncScope.cpp \
    src/libraries/sync/SyncSession.cpp \
    src/views/mainWindow/MainWindowSync.cpp \
    src/views/mainWindow/MainWindowSyncServer.cpp \
    src/views/sync/SyncPreviewDialog.cpp \
    src/views/sync/SyncProgressWindow.cpp \
    src/views/sync/SyncMeld.cpp \
    src/views/sync/SyncDevicesDialog.cpp \
    src/views/sync/SyncPairDialogs.cpp

# Вендоренные статические библиотеки для голосовых заметок:
# Opus-кодек + Ogg-контейнер. Собираются своими .pro в thirdParty
# (как mimetex): внутренние заголовки opus неуникальны (main.h и др.),
# держать их в общем INCLUDEPATH приложения нельзя.
OPUS_LIB_DIR = $${_PRO_FILE_PWD_}/../thirdParty/opus/build/lib
OGG_LIB_DIR = $${_PRO_FILE_PWD_}/../thirdParty/ogg/build/lib
MONOCYPHER_LIB_DIR = $${_PRO_FILE_PWD_}/../thirdParty/monocypher/build/lib
INCLUDEPATH += $${_PRO_FILE_PWD_}/../thirdParty/opus/include \
               $${_PRO_FILE_PWD_}/../thirdParty/ogg/include \
               $${_PRO_FILE_PWD_}/../thirdParty/monocypher
LIBS += -L$$OPUS_LIB_DIR -lopus \
        -L$$OGG_LIB_DIR -logg \
        -L$$MONOCYPHER_LIB_DIR -lmonocypher
unix: LIBS += -lm
win32-msvc* {
  PRE_TARGETDEPS += $$OPUS_LIB_DIR/opus.lib \
                    $$OGG_LIB_DIR/ogg.lib \
                    $$MONOCYPHER_LIB_DIR/monocypher.lib
} else {
  PRE_TARGETDEPS += $$OPUS_LIB_DIR/libopus.a \
                    $$OGG_LIB_DIR/libogg.a \
                    $$MONOCYPHER_LIB_DIR/libmonocypher.a
}

wince* {
    CONFIG(debug, release|debug):addPlugins.sources = $$QT_BUILD_TREE/plugins/imageformats/qsvgd4.dll
    CONFIG(release, release|debug):addPlugins.sources = $$QT_BUILD_TREE/plugins/imageformats/qsvg4.dll
    addPlugins.path = imageformats
    DEPLOYMENT += addPlugins
}

ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android

OTHER_FILES += \
    android/AndroidManifest.xml

# win icon
win32:RC_FILE = desktop/win.rc


###################
# Post linking copy
###################
defineReplace(copyToDir) {
    files = $$1
    DIR = $$2
    LINK =

    for(FILE, files) {
        LINK += $$QMAKE_COPY $$shell_path($$FILE) $$shell_path($$DIR) $$escape_expand(\\n\\t)
        # LINK += $$QMAKE_COPY $$quote($$FILE) $$quote($$DIR) $$escape_expand(\\n\\t)
    }
    return($$LINK)
}

win32 {
    MIMETEX_BINARY=mimetex.exe
}
!win32 {
    MIMETEX_BINARY=mimetex
}

!android {
QMAKE_POST_LINK += $$copyToDir($${_PRO_FILE_PWD_}/../thirdParty/mimetex/build/bin/$${MIMETEX_BINARY}, $${OUT_PWD}/bin/$${MIMETEX_BINARY})
}

# Windows: OpenSSL 1.1 рядом с exe (см. fix/575, fix/576). Qt 5.15.2
# грузит libssl-1_1/libcrypto-1_1 напрямую через LoadLibrary из каталога
# программы (отдельных tls-плагинов в этом SDK нет), а ставит их туда
# никто: запуск из Qt Creator без них дает "TLS initialization failed"
# в Downloader. Копируются как mimetex выше, из вендора thirdParty/win32
win32:!android {
  WIN32_SSL_DLLS = libssl-1_1.dll libcrypto-1_1.dll msvcr100.dll

  for(SSL_DLL, WIN32_SSL_DLLS) {
    QMAKE_POST_LINK += $$copyToDir($${_PRO_FILE_PWD_}/../thirdParty/win32/$${SSL_DLL}, $${OUT_PWD}/bin/$${SSL_DLL})
  }
}

# Бинарник mimetex обязан лежать рядом с mytetra, иначе не рендерятся формулы.
# Раньше make install ставил только mytetra, и установленное приложение
# молча не генерировало картинки формул
!android {
  mimetex_binary.path=$${BINARY_INSTALL_PATH}
  mimetex_binary.files=$${OUT_PWD}/bin/$${MIMETEX_BINARY}
  INSTALLS+=mimetex_binary
}

FORMS += \
    src/samples/buttonwidth.ui \
    src/views/installDialog/InstallDialog.ui


# Вендорное ядро подсветки кода (QCodeEditor): заголовки, исходники
# и ресурсы лежат в thirdParty и подключаются через pri, чтобы в
# Qt Creator они показывались своим деревом, а не как ../internal.
# Подключается строго в конце: списки SOURCES/HEADERS выше заданы
# через "=", которое затирает все накопленное ранее
include(../thirdParty/qcodeeditor/qcodeeditor.pri)

# Вендорный Hunspell 1.7.2 для проверки орфографии (см. feat/265).
# Подключается здесь же последним по той же причине
include(../thirdParty/hunspell/hunspell.pri)

# Вендорный генератор QR-кодов Nayuki (QR спаривания, SyncPairQr).
# Раньше висел в HEADERS/SOURCES напрямую через ../thirdParty
# и в Qt Creator показывался как ../../qrcodegen — вынесен в pri
# по общей конвенции (см. выше): файлы через $$PWD, своим деревом.
# Подключается здесь же последним по той же причине
include(../thirdParty/qrcodegen/qrcodegen.pri)

# Словари Hunspell обязаны лежать в подкаталоге dicts рядом
# с бинарем, иначе SpellChecker молча выключен. Копируются как
# mimetex выше, из вендора thirdParty/hunspell/dicts.
# Каталог dicts создается заранее: cp сам его не делает.
# Windows: голый mkdir падает на существующем каталоге и роняет
# пересборку (dicts остается от прошлого билда), поэтому там
# терпим существующий каталог через if not exist (см. 637).
# На остальных системах хватает mkdir -p из QMAKE_MKDIR
!android {
MKDIR_DICTS = $$QMAKE_MKDIR $$shell_path($${OUT_PWD}/bin/dicts)
win32: MKDIR_DICTS = if not exist $$shell_path($${OUT_PWD}/bin/dicts) $$QMAKE_MKDIR $$shell_path($${OUT_PWD}/bin/dicts)
QMAKE_POST_LINK += $${MKDIR_DICTS}$$escape_expand(\\n\\t)$$copyToDir($${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/en_US.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/en_US.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/ru_RU.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/ru_RU.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/fr_FR.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/fr_FR.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/de_DE.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/de_DE.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/hy_AM.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/hy_AM.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/es_ES.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/es_ES.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/it_IT.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/it_IT.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/pt_PT.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/pt_PT.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/nl_NL.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/nl_NL.dic, $${OUT_PWD}/bin/dicts)
}

# Установленное приложение без словарей тоже молча осталось бы
# без орфографии: ставятся вместе с бинарем как mimetex_binary выше
!android {
  spellcheck_dicts.path=$${BINARY_INSTALL_PATH}/dicts
  spellcheck_dicts.files=$${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/en_US.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/en_US.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/ru_RU.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/ru_RU.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/fr_FR.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/fr_FR.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/de_DE.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/de_DE.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/hy_AM.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/hy_AM.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/es_ES.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/es_ES.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/it_IT.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/it_IT.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/pt_PT.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/pt_PT.dic $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/nl_NL.aff $${_PRO_FILE_PWD_}/../thirdParty/hunspell/dicts/nl_NL.dic
  INSTALLS+=spellcheck_dicts
}
