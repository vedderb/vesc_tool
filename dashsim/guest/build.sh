#!/bin/bash
# Compiles the program for the simulated displays with the compiler of ESP-IDF, for the C3 (Dash35B and Dash16)
# and the S31 (Dash35S). Run it when lispBM/lispBM, lispBM/vl_node.c or a file in this folder changes.
#   dashsim/guest/build.sh [vesc_express checkout, to also update the list of functions]
set -e
cd "$(dirname "$0")"
[ -n "$1" ] && python3 names.py "$1"

# The one with picolibc, which ESP-IDF 6 uses
CC=${CC:-$(ls -d ~/.espressif/tools/riscv32-esp-elf/*/riscv32-esp-elf/picolibc | sort -V | tail -1 | sed 's|picolibc$|bin/riscv32-esp-elf-gcc|')}
L=../../lispBM/lispBM
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
# As one file the compiler sees that LispBM reads headers of arrays as numbers, in the firmware it does not
FLAGS="-std=gnu17 -O2 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter
    -fno-strict-aliasing -Wno-array-bounds -Wno-sign-compare -ffunction-sections
    -fdata-sections -fno-jump-tables -fno-tree-switch-conversion --specs=picolibc.specs -DLBM_USE_DYN_ARRAYS
    -Iinclude -I$L/include -I$L/include/extensions -I$L/src/extensions -I$L/utils -I$L/repl"

build() {
    "$CC" $FLAGS "${@:2}" -c dash_guest.c -o "$OUT/$1.o"
    [ -n "$KEEP" ] && cp "$OUT/$1.o" "$KEEP"
    ID=$(md5sum < "$OUT/$1.o" | cut -c1-8)
    echo "#include <stdint.h>
    const uint32_t guest_id = 0x$ID;" | "$CC" $FLAGS "${@:2}" -x c -c - -o "$OUT/$1_id.o"
    "$CC" $FLAGS "${@:2}" -nostartfiles -Wl,--gc-sections -Wl,-Map="$OUT/$1.map" -T guest.ld "$OUT/$1.o" "$OUT/$1_id.o" \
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
