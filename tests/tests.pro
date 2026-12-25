QT += core gui widgets multimedia testlib
CONFIG += c++11 testcase console release
CONFIG -= app_bundle debug debug_and_release
TEMPLATE = app
TARGET = player_tests
INCLUDEPATH += ../src
SOURCES += test_player.cpp ../src/audiofile.cpp ../src/playbackengine.cpp ../src/waveform.cpp ../src/timelinewidget.cpp ../src/mainwindow.cpp
HEADERS += ../src/audiofile.h ../src/playbackengine.h ../src/waveform.h ../src/timelinewidget.h ../src/mainwindow.h
include(../sndfile.pri)
include(../denoise.pri)
macx: QMAKE_MACOSX_DEPLOYMENT_TARGET = 10.12
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
