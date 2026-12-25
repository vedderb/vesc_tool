# The Lisp assistant:
# lispassistant       The panel of the Lisp page
# lispaiconversation  A conversation with the model: the request, the answers and the requests to fix them
# lispaiprompt        What the model gets, with the examples from recipes/, which are in LispBM and in C (lispairecipes)
# lispaiindex         The documentation, examples and libraries that VESC Tool has, to find what a request needs
# lispaicheck         Finds and fixes mistakes in the code of the model. lispaicheck_c is for what it writes in C.
# lispaiedit          The file in the editor, and where the code goes in it
# lispaiparser        The expressions of LispBM code with their places, for the ones above
# lispaitrial         Runs the code in a simulation
# lispaicli           The options of the command line

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/lispaicheck.h \
    $$PWD/lispaiconversation.h \
    $$PWD/lispaiedit.h \
    $$PWD/lispaiindex.h \
    $$PWD/lispaiparser.h \
    $$PWD/lispaiprompt.h \
    $$PWD/lispairecipes.h \
    $$PWD/lispaitrial.h \
    $$PWD/lispaicli.h \
    $$PWD/lispassistant.h

SOURCES += \
    $$PWD/lispaicheck.cpp \
    $$PWD/lispaicheck_c.cpp \
    $$PWD/lispaiconversation.cpp \
    $$PWD/lispaiedit.cpp \
    $$PWD/lispaiindex.cpp \
    $$PWD/lispaiparser.cpp \
    $$PWD/lispaiprompt.cpp \
    $$PWD/lispairecipes.cpp \
    $$PWD/lispaitrial.cpp \
    $$PWD/lispaicli.cpp \
    $$PWD/lispassistant.cpp

RESOURCES += $$PWD/lispassistant.qrc
