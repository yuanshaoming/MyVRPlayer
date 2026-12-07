isEmpty(SNDFILE_ROOT): SNDFILE_ROOT = $$PWD/.deps/install
INCLUDEPATH += $$SNDFILE_ROOT/include
LIBS += -L$$SNDFILE_ROOT/lib -lsndfile
unix: QMAKE_RPATHDIR += $$SNDFILE_ROOT/lib
