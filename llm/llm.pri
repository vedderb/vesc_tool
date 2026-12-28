# The language model that the help panel and the Lisp assistant ask: the client of its server with the log, the models
# and the server that VESC Tool downloads and runs on this computer, and the window with the settings of all of it. The
# settings start with lispAi/ and the environment variables with LISPAI_, as they are from before the help used it.

HEADERS += \
    $$PWD/llmclient.h \
    $$PWD/llmhelplog.h \
    $$PWD/llmlocal.h \
    $$PWD/llmmodels.h \
    $$PWD/llmspelling.h

SOURCES += \
    $$PWD/llmclient.cpp \
    $$PWD/llmhelplog.cpp \
    $$PWD/llmlocal.cpp \
    $$PWD/llmmodels.cpp \
    $$PWD/llmspelling.cpp
