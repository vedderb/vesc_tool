# The Lisp assistant:
# lispassistant       The panel of the Lisp page
# lispaiconversation  A conversation with the model: the request, the answers and the requests to fix them
# lispaiprompt        What the model gets, with the examples from recipes/, which are in LispBM and in C (lispairecipes)
# lispaifix           Fixes mistakes in the code of the model. lispaifix_c is for what it writes in C.
# lispaiedit          The file in the editor, and where the code goes in it
# lispaicli           The options of the command line
# What finds mistakes in code and runs it in a simulation is in lisptools/, as it also works without a model.

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/lispaiconversation.h \
    $$PWD/lispaiedit.h \
    $$PWD/lispaifix.h \
    $$PWD/lispaiprompt.h \
    $$PWD/lispairecipes.h \
    $$PWD/lispaicli.h \
    $$PWD/lispassistant.h

SOURCES += \
    $$PWD/lispaiconversation.cpp \
    $$PWD/lispaiedit.cpp \
    $$PWD/lispaifix.cpp \
    $$PWD/lispaifix_c.cpp \
    $$PWD/lispaiprompt.cpp \
    $$PWD/lispairecipes.cpp \
    $$PWD/lispaicli.cpp \
    $$PWD/lispassistant.cpp

RESOURCES += $$PWD/lispassistant.qrc
