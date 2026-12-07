QT += core gui widgets multimedia
CONFIG += c++11 release
CONFIG -= debug debug_and_release
TARGET = MyVRPlayer
TEMPLATE = app
DEFINES += QT_DEPRECATED_WARNINGS
SOURCES += src/main.cpp src/audiofile.cpp src/playbackengine.cpp src/waveform.cpp src/timelinewidget.cpp src/mainwindow.cpp
HEADERS += src/audiofile.h src/playbackengine.h src/waveform.h src/timelinewidget.h src/mainwindow.h
include(sndfile.pri)
macx: QMAKE_MACOSX_DEPLOYMENT_TARGET = 10.12
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
