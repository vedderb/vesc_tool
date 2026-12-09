# The LispBM bytecode compiler, also without the Virtual VESC
LBMC = $$PWD/lispBM/utils/lbmc
QMAKE_CFLAGS += -I$$shell_quote($$PWD/lispBM/include)

SOURCES += \
    $$LBMC/lbmc.c \
    $$LBMC/lbmc_builtins.c \
    $$LBMC/lbmc_number.c \
    $$LBMC/lbmc_disasm.c \
    $$LBMC/lbmc_peephole.c \
    $$LBMC/lbmc_rules.c
