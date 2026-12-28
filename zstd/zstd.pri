HEADERS += \
    $$PWD/zstd.h \
    $$PWD/zstd_errors.h \
    $$PWD/zstdif.h

SOURCES += \
    $$PWD/zstd_decoder.c \
    $$PWD/zstdif.cpp

OTHER_FILES += \
    $$PWD/zstddeclib.c
