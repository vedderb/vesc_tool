# Tools for LispBM code, for the editor and the Lisp assistant:
# lispcheck   Finds mistakes in code without running it
# lispindex   The documentation, examples and libraries that VESC Tool has, for the names and signatures of functions
# lispparser  The expressions of code with their places
# lisptrial   Runs code in a simulation

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/lispcheck.h \
    $$PWD/lispindex.h \
    $$PWD/lispparser.h \
    $$PWD/lisptrial.h

SOURCES += \
    $$PWD/lispcheck.cpp \
    $$PWD/lispindex.cpp \
    $$PWD/lispparser.cpp \
    $$PWD/lisptrial.cpp
