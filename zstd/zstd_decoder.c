// The functions stay inside VESC Tool, as Qt can use another version of zstd
#if defined(__GNUC__) && !defined(_WIN32)
#define ZSTDLIB_VISIBLE __attribute__((visibility("hidden")))
#define ZSTDERRORLIB_VISIBLE __attribute__((visibility("hidden")))
#endif

#include "zstddeclib.c"
