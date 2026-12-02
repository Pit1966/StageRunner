QT += core multimedia testlib
QT -= gui
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_videoaudiolevels
SOURCES += tst_videoaudiolevels.cpp
HEADERS += ../../system/audiooutput/videoaudiolevels.h
