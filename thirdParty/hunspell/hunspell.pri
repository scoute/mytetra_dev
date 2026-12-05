# Hunspell spellcheck core 1.7.2, vendored for MyTetra.
# Подключается из app/app.pro одной строкой:
#   include(../thirdParty/hunspell/hunspell.pri)
# Лицензии: license.hunspell (GPL/LGPL/MPL), словари в dicts/
# под лицензиями LibreOffice (MPL/LGPL, см. шапки .aff).
# Словари рядом с бинарем копируются из app.pro (QMAKE_POST_LINK),
# в поставку кладутся через INSTALLS там же.

INCLUDEPATH += $$PWD/src

HEADERS += $$PWD/src/hunspell.h

SOURCES += $$PWD/src/affentry.cxx \
           $$PWD/src/affixmgr.cxx \
           $$PWD/src/csutil.cxx \
           $$PWD/src/filemgr.cxx \
           $$PWD/src/hashmgr.cxx \
           $$PWD/src/hunspell.cxx \
           $$PWD/src/hunzip.cxx \
           $$PWD/src/phonet.cxx \
           $$PWD/src/replist.cxx \
           $$PWD/src/suggestmgr.cxx

# Статическая влинковка в бинарь: на Windows без этого
# hunvisapi.h требует DLL-импорт
win32: DEFINES += HUNSPELL_STATIC
