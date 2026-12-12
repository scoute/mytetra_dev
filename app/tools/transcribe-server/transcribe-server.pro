# transcribe-server: localhost HTTP-сайдкар транскрибации.
# Qt-only (core + network), GUI нет — консольный сервер для портабла:
# Linux бинарь обслуживает и родной UI, и Windows/Wine по HTTP

TEMPLATE=app
QT -= gui
QT += core network
CONFIG += console
CONFIG -= app_bundle

TARGET = transcribe-server

# Бинарь всегда в bin/ сборки — предсказуемо для портабл-скриптов,
# без гаданий release/debug (см. build_portable_*.sh)
DESTDIR = $$OUT_PWD/bin
OBJECTS_DIR = $$OUT_PWD/build
MOC_DIR = $$OUT_PWD/build
RCC_DIR = $$OUT_PWD/build

INCLUDEPATH += $${_PRO_FILE_PWD_}/../../src

SOURCES = main.cpp \
          TranscribeServer.cpp \
          $${_PRO_FILE_PWD_}/../../src/libraries/VoiceTranscriptRunner.cpp

HEADERS = TranscribeServer.h \
          $${_PRO_FILE_PWD_}/../../src/libraries/VoiceTranscriptRunner.h \
          $${_PRO_FILE_PWD_}/../../src/libraries/VoiceTranscript.h
