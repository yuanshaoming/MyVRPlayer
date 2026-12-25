INCLUDEPATH += $$PWD/third_party/kissfft
SOURCES += $$PWD/src/noisereducer.cpp \
           $$PWD/third_party/kissfft/kiss_fft.c \
           $$PWD/third_party/kissfft/kiss_fftr.c
HEADERS += $$PWD/src/noisereducer.h
