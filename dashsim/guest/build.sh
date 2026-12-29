#!/bin/bash
# Compiles the program for the simulated displays with the compiler of ESP-IDF, for the C3 (Dash35B and Dash16)
# and the S31 (Dash35S). Run it when lispBM/lispBM, lispBM/vl_node.c or a file in this folder changes.
#   dashsim/guest/build.sh vesc_express checkout, for the list of functions and the code for files, maps and logs
set -e
EXPRESS=$(realpath "${1:?needs the path of a vesc_express checkout}")/main
cd "$(dirname "$0")"
python3 names.py "$EXPRESS/.."

# The one with picolibc, which ESP-IDF 6 uses
CC=${CC:-$(ls -d ~/.espressif/tools/riscv32-esp-elf/*/riscv32-esp-elf/picolibc | sort -V | tail -1 | sed 's|picolibc$|bin/riscv32-esp-elf-gcc|')}
L=../../lispBM/lispBM
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
# As one file the compiler sees that LispBM reads headers of arrays as numbers, in the firmware it does not
FLAGS="-std=gnu17 -O2 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter
    -fno-strict-aliasing -Wno-array-bounds -Wno-sign-compare -ffunction-sections
    -fdata-sections -fno-jump-tables -fno-tree-switch-conversion --specs=picolibc.specs -DLBM_USE_DYN_ARRAYS
    -I. -Iinclude -I$OUT -I$L/include -I$L/include/extensions -I$L/src/extensions -I$L/utils -I$L/repl"

sed -n '/^\/\/ File System$/,/^typedef struct {$/p' "$EXPRESS/lispif_vesc_extensions.c" | head -n -1 > "$OUT/express_files.h"
{
    # Without the functions that mount the memory card
    sed -n -e '/^typedef struct {$/,/^#define LOG_MAX_FIELDS/p' -e '/^bool log_init/,$p' \
        -e '/^static volatile log_header m_headers/,/^esp_err_t log_mount_card(/{/^esp_err_t/!p}' "$EXPRESS/log.c"
    sed -n '/^void log_comm_start(/,$p' "$EXPRESS/log_comm.c"
    sed -n '/^\/\/ Logging$/,/^\/\/ GNSS$/p' "$EXPRESS/lispif_vesc_extensions.c"
} > "$OUT/express_log.h"
cp "$EXPRESS/nmea.h" "$OUT"
# What the map code needs from these is in dash_esp.h
mkdir -p "$OUT"/{sys,freertos}
touch "$OUT"/{hw,esp_heap_caps,esp_rom_crc,sys/endian,freertos/{FreeRTOS,semphr,task}}.h

build() {
    if [ "$1" = dash_s31 ]; then
        "$CC" $FLAGS "${@:2}" -include dash_esp.h -I"$EXPRESS/lowzip" -c "$EXPRESS/navigation/lispif_nav_extensions.c" -o "$OUT/$1_nav.o"
        "$CC" $FLAGS "${@:2}" -c "$EXPRESS/lowzip/lowzip.c" -o "$OUT/$1_lowzip.o"
    fi
    "$CC" $FLAGS "${@:2}" -c dash_guest.c -o "$OUT/$1.o"
    [ -n "$KEEP" ] && cp "$OUT/$1.o" "$KEEP"
    ID=$(cat "$OUT/$1"*.o | md5sum | cut -c1-8)
    echo "#include <stdint.h>
    const uint32_t guest_id = 0x$ID;" | "$CC" $FLAGS "${@:2}" -x c -c - -o "$OUT/$1_id.o"
    "$CC" $FLAGS "${@:2}" -nostartfiles -Wl,--gc-sections -Wl,-Map="$OUT/$1.map" -T guest.ld "$OUT/$1"*.o \
        -lm -o "$OUT/$1.elf" 2>&1 | grep -v "is not implemented and\|garbage collection into\|in function\|^$" || true
    "${CC%gcc}objcopy" -O binary "$OUT/$1.elf" "../$1.bin"
    "${CC%gcc}size" -A "$OUT/$1.elf" | grep -E '^\.(flash|rom|data|bss|psram)' | tr -s ' ' | cut -d' ' -f1,2 | tr '\n' ' '
    echo "$1.bin"
    [ -n "$KEEP" ] && cp "$OUT/$1".* "$KEEP"
    true
}

# CHIP=c3 or CHIP=s31 builds only that one
[ "$CHIP" = s31 ] || build dash_c3 -march=rv32imc_zicsr_zifencei -mabi=ilp32 &
C3=$!
[ "$CHIP" = c3 ] || build dash_s31 -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -DDASH_S31 &
wait $C3
wait $!
