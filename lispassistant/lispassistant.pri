# The Lisp assistant: the panel of the Lisp page, the index of the documentation and the examples for its prompts,
# the check and the trial run of the code that the model writes, and its options of the command line. The examples
# for the model are in recipes/, each in LispBM and in C.

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/lispai.h \
    $$PWD/lispaitrial.h \
    $$PWD/lispaicli.h \
    $$PWD/lispassistant.h

SOURCES += \
    $$PWD/lispai.cpp \
    $$PWD/lispaitrial.cpp \
    $$PWD/lispaicli.cpp \
    $$PWD/lispassistant.cpp

RESOURCES += $$PWD/lispassistant.qrc
