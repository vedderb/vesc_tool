# LispBM for the Virtual VESC, one copy per simulated device. The include
# paths are for C only, so that the LispBM headers do not shadow others,
# except the platform headers that platform_mutex.cpp needs.
L = $$PWD/lispBM
QMAKE_CFLAGS += -I$$shell_quote($$L/include) -I$$shell_quote($$L/include/extensions) \
    -I$$shell_quote($$L/src/extensions) -I$$shell_quote($$L/utils) \
    -I$$shell_quote($$L/platform/qt5/include) -I$$shell_quote($$L/repl)
QMAKE_CXXFLAGS += -I$$shell_quote($$L/platform/qt5/include)

# The SEH unwind of MinGW's longjmp crashes on LispBM errors, a plain jump is what LispBM expects
mingw: QMAKE_CFLAGS += -D__USE_MINGW_SETJMP_NON_SEH

SOURCES += \
    $$PWD/vl_node0.c \
    $$PWD/vl_node1.c \
    $$PWD/vl_node2.c \
    $$PWD/vl_node3.c \
    $$PWD/vl_node4.c \
    $$PWD/vl_node5.c \
    $$L/platform/qt5/src/platform_mutex.cpp

HEADERS += $$PWD/vl_api.h
