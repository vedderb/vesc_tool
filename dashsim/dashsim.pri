# The displays Dash35B, Dash35S and Dash16 for the Virtual VESC, see README.md
SOURCES += \
    $$PWD/dashcheck.cpp \
    $$PWD/dashcli.cpp \
    $$PWD/dashsim.cpp \
    $$PWD/rv32.cpp

HEADERS += \
    $$PWD/dashcheck.h \
    $$PWD/dashcli.h \
    $$PWD/dashsim.h \
    $$PWD/rv32.h \
    $$PWD/guest/dash_host.h

RESOURCES += $$PWD/dashsim.qrc
