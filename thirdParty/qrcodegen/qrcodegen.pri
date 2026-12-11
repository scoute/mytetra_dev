# Nayuki QR Code generator, vendored for MyTetra (QR pairing, SyncPairQr).
# Подключается из app/app.pro одной строкой:
#   include(../thirdParty/qrcodegen/qrcodegen.pri)
# Все пути через $$PWD, поэтому в Qt Creator файлы лежат
# аккуратным деревом, а не как ../internal (см. комментарий
# в app.pro у qcodeeditor/hunspell).
# Лицензия: MIT, см. COPYING.

INCLUDEPATH += $$PWD

HEADERS += $$PWD/qrcodegen.hpp

SOURCES += $$PWD/qrcodegen.cpp
