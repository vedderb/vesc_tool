# All that uses the language model:
# llm           What the rest of VESC Tool uses of it. llm_none is in its place in a build without the model.
# llmclient     The client of the server that runs the model
# llmlocal      The models and the server that VESC Tool downloads and runs on this computer
# llmmodels     The page of the preferences where a model is chosen, and llmsettings the other settings
# llmlog        The log of what the model is asked
# llmspelling   The spelling check
# helpask       The questions to the help, and helpaskpanel the help panel with them
# The assistant of the Lisp page is in lispassistant/. The settings start with lispAi/ and the environment variables with
# LISPAI_, also those that the help uses.

HEADERS += $$PWD/llm.h

no_llm {
    SOURCES += $$PWD/llm_none.cpp
} else {
    HEADERS += \
        $$PWD/helpask.h \
        $$PWD/helpaskpanel.h \
        $$PWD/llmclient.h \
        $$PWD/llmlocal.h \
        $$PWD/llmlog.h \
        $$PWD/llmmodels.h \
        $$PWD/llmsettings.h \
        $$PWD/llmspelling.h

    SOURCES += \
        $$PWD/helpask.cpp \
        $$PWD/helpaskpanel.cpp \
        $$PWD/llm.cpp \
        $$PWD/llmclient.cpp \
        $$PWD/llmlocal.cpp \
        $$PWD/llmlog.cpp \
        $$PWD/llmmodels.cpp \
        $$PWD/llmsettings.cpp \
        $$PWD/llmspelling.cpp

    include(../lispassistant/lispassistant.pri)
}
