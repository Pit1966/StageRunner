QT += core multimedia testlib
QT -= gui
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_multichannelaudio
SOURCES += tst_multichannelaudio.cpp
HEADERS += ../../system/audiooutput/multichannelaudiobuffer.h
equals(QT_MAJOR_VERSION, 6) {
    SOURCES += ../../system/audiooutput/multichannelaudiodevice6.cpp
    HEADERS += ../../system/audiooutput/multichannelaudiodevice6.h
} else {
    SOURCES += ../../system/audiooutput/multichannelaudiodevice.cpp
    HEADERS += ../../system/audiooutput/multichannelaudiodevice.h
}

SOURCES += ../../system/audiooutput/audiofileinfo.cpp
HEADERS += ../../system/audiooutput/audiofileinfo.h
