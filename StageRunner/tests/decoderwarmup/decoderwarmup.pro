QT += core multimedia testlib
QT -= gui
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_decoderwarmup
SOURCES += tst_decoderwarmup.cpp ../../system/audiooutput/decoderwarmup.cpp
HEADERS += ../../system/audiooutput/decoderwarmup.h
