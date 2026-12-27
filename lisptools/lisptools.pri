# Tools for LispBM code, for the editor and the Lisp assistant:
# lispcheck   Finds mistakes in code without running it
# lispcli     The options of the command line, for other programs that write code
# lispdefinition  Where code defines names
# lispindex   The documentation, examples and libraries that VESC Tool has, for the names and signatures of functions
# lispparser  The expressions of code with their places
# lisppart    What can run on its own at a place in a file, for the run button of the editor
# lispserver  A language server, for other editors
# lisptrial   Runs code in a simulation

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/lispcheck.h \
    $$PWD/lispcli.h \
    $$PWD/lispdefinition.h \
    $$PWD/lispindex.h \
    $$PWD/lisppart.h \
    $$PWD/lispparser.h \
    $$PWD/lispserver.h \
    $$PWD/lisptrial.h

SOURCES += \
    $$PWD/lispcheck.cpp \
    $$PWD/lispcli.cpp \
    $$PWD/lispdefinition.cpp \
    $$PWD/lispindex.cpp \
    $$PWD/lisppart.cpp \
    $$PWD/lispparser.cpp \
    $$PWD/lispserver.cpp \
    $$PWD/lisptrial.cpp
