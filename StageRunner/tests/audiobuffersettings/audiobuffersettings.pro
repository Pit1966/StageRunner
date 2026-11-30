QT += core multimedia testlib
QT -= gui
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_audiobuffersettings
SOURCES += tst_audiobuffersettings.cpp
HEADERS += ../../system/audiooutput/audiobuffersettings.h ../../system/audiooutput/multichannelaudiobuffer.h
