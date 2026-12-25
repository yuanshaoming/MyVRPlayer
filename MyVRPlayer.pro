QT += core gui widgets multimedia
CONFIG += c++11 release
CONFIG -= debug debug_and_release
TARGET = MyVRPlayer
TEMPLATE = app
DEFINES += QT_DEPRECATED_WARNINGS
SOURCES += src/main.cpp src/audiofile.cpp src/playbackengine.cpp src/waveform.cpp src/timelinewidget.cpp src/mainwindow.cpp
HEADERS += src/audiofile.h src/playbackengine.h src/waveform.h src/timelinewidget.h src/mainwindow.h
include(sndfile.pri)
include(denoise.pri)
macx: QMAKE_MACOSX_DEPLOYMENT_TARGET = 10.12
# MSVC: 指定源文件和执行字符集为UTF-8，避免中文乱码
msvc: QMAKE_CXXFLAGS += /utf-8
