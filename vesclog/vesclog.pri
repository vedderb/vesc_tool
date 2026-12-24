# The writer and summary scanner mirror vesc_express/main/vesclog.
SOURCES += $$PWD/vesclog_common.c \
    $$PWD/vesclog_enc.c \
    $$PWD/vesclog_scan.c \
    $$PWD/vesclog_dec.c

HEADERS += $$PWD/vesclog.h \
    $$PWD/vesclog_internal.h \
    $$PWD/vesclog_reader.h
