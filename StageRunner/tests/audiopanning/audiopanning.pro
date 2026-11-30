QT += core multimedia testlib widgets
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_audiopanning
INCLUDEPATH += ../.. ../../system ../../tool ../../thirdparty ../../thirdparty/fftreal2
SOURCES += tst_audiopanning.cpp testlog.cpp \
    ../../system/audiooutput/audioformat.cpp \
    ../../tool/fftrealfixlenwrapper.cpp ../../tool/frqspectrum.cpp
HEADERS += ../../system/audiooutput/audioformat.h ../../system/log.h
equals(QT_MAJOR_VERSION, 6) {
    DEFINES += IS_QT6
    SOURCES += ../../system/audiooutput/audioiodevice6.cpp
    HEADERS += ../../system/audiooutput/audioiodevice6.h
} else {
    DEFINES += IS_QT5
    SOURCES += ../../system/audiooutput/audioiodevice.cpp
    HEADERS += ../../system/audiooutput/audioiodevice.h
}
