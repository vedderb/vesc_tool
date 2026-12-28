#!/bin/bash
# Runs every C program in cases/ natively and translated in the LispBM REPL and compares the output.
# Usage: run.sh [path to LispBM repl]
# Cases in cases/errors/ must be rejected by the translator instead, and those in cases/lisp/ use the names of
# LispBM, so they are not C that a compiler takes and have the output they print next to them.

set -e
cd "$(dirname "$0")"
QT=${QT:-/opt/Qt/6.12.0/gcc_64}
REPL=${1:-../../../bldc/lispBM/lispBM/repl/repl}
OUT=${OUT:-$(mktemp -d)}

gcc -c -I../../lispBM/lispBM/include ../../lispBM/lispBM/utils/lbmc/lbmc_builtins.c -o "$OUT/builtins.o"
g++ -std=c++17 -fPIC -I"$QT/include" -I"$QT/include/QtCore" -I../.. main.cpp ../../ctolisp.cpp "$OUT/builtins.o" \
    -L"$QT/lib" -Wl,-rpath,"$QT/lib" -lQt6Core -o "$OUT/ctolisp"

# What the program prints. The REPL can print the results of the file and its threads after that, which are left out.
run_repl() {
    cp "$OUT/$n.lisp" "$OUT/$n.run.lisp"
    printf '\n(print "end of the program")\n' >> "$OUT/$n.run.lisp"
    timeout 20 "$REPL" --silent --terminate -s "$OUT/$n.run.lisp" 2>&1 | sed '/^end of the program$/,$d' > "$OUT/$n.actual" || true
}

pass=0
fail=0
for c in cases/*.c; do
    n=$(basename "$c" .c)
    gcc -O0 -w "$c" -lm -o "$OUT/$n" && "$OUT/$n" > "$OUT/$n.expected"
    if ! "$OUT/ctolisp" "$c" > "$OUT/$n.lisp"; then
        echo "FAIL $n (translation)"
        fail=$((fail + 1))
        continue
    fi
    echo "(main)" >> "$OUT/$n.lisp"
    run_repl
    if diff -q "$OUT/$n.expected" "$OUT/$n.actual" > /dev/null; then
        pass=$((pass + 1))
    else
        echo "FAIL $n"
        diff "$OUT/$n.expected" "$OUT/$n.actual" | head -20
        fail=$((fail + 1))
    fi
done

# LispBM files with C blocks, which must keep their line count, next to the output they print
for l in cases/blocks/*.lbm; do
    n=$(basename "$l" .lbm)
    if ! "$OUT/ctolisp" --blocks "$l" > "$OUT/$n.lisp"; then
        echo "FAIL $n (translation)"
        fail=$((fail + 1))
        continue
    fi
    run_repl
    if [ "$(wc -l < "$l")" != "$(wc -l < "$OUT/$n.lisp")" ]; then
        echo "FAIL $n (line count changed)"
        fail=$((fail + 1))
    elif diff -q "cases/blocks/$n.expected" "$OUT/$n.actual" > /dev/null; then
        pass=$((pass + 1))
    else
        echo "FAIL $n"
        diff "cases/blocks/$n.expected" "$OUT/$n.actual" | head -20
        fail=$((fail + 1))
    fi
done

for c in cases/lisp/*.c; do
    n=$(basename "$c" .c)
    if ! "$OUT/ctolisp" --lisp "$c" > "$OUT/$n.lisp"; then
        echo "FAIL $n (translation)"
        fail=$((fail + 1))
        continue
    fi
    echo "(main)" >> "$OUT/$n.lisp"
    run_repl
    if diff -q "cases/lisp/$n.expected" "$OUT/$n.actual" > /dev/null; then
        pass=$((pass + 1))
    else
        echo "FAIL $n"
        diff "cases/lisp/$n.expected" "$OUT/$n.actual" | head -20
        fail=$((fail + 1))
    fi
done

for c in cases/errors/*.c cases/errors/*.lbm; do
    mode=$([ "${c##*.}" = lbm ] && echo --blocks || true)
    if "$OUT/ctolisp" $mode "$c" > /dev/null 2> "$OUT/err.txt"; then
        echo "FAIL $(basename "$c") (should be rejected)"
        fail=$((fail + 1))
    else
        pass=$((pass + 1))
    fi
done

echo "$pass passed, $fail failed (output in $OUT)"
[ "$fail" -eq 0 ]
