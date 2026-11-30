QT += core testlib
QT -= gui
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_audiolevelmeter
SOURCES += tst_audiolevelmeter.cpp
HEADERS += ../../system/audiooutput/audiolevelmeter.h
