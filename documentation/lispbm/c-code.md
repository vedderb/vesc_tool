---
title: C code in LispBM scripts
keywords: c code, c block, c function, vesc_c_begin, vesc_c_end, translate c, convert c to lisp, c to lispbm, paste c, port c code, use c in a script, float, int32_t, uint8_t, byte array, pointer, sprintf, printf, lbm_value, define, macro, struct, library in c
sources: vesc_tool ctolisp.cpp expandBlocks lbm_value snprintf, widgets/scripteditor.cpp CToLisp, QCodeEditor/src/internal/QCodeEditor.cpp
---

# C code in LispBM scripts

C code can be written in a LispBM file between `@VESC_C_BEGIN` and `@VESC_C_END`. It is translated to LispBM on upload and when streaming, and then compiled to [bytecode](bytecode.md) like the rest of the code. This makes it possible to paste C functions and examples into scripts.

```
@VESC_C_BEGIN
#define LIMIT 20.0f
#define THRESHOLD 1000

float current_for(float rpm) {
    if (rpm > THRESHOLD) {
        return LIMIT;
    }
    return rpm / 50.0f;
}
@VESC_C_END

(loopwhile t {
    (set-current (current-for (get-rpm)))
    (sleep 0.01)
})
```

## Blocks in the editor

All C blocks of a file are translated together, so a function in one block can use the functions and variables of another. The translation keeps every line on its original line number, so error messages and line numbers of the Lisp code still match the editor.

Hover over `@VESC_C_BEGIN` to see the generated LispBM code, and click the popup or Ctrl + click the marker to open it in a window. Errors in a C block are [underlined](checking.md). Right-click in the editor and select **Paste C as LispBM** to translate C code from the clipboard without a block.

## Names

LispBM symbols are lower case and words are separated with `-`, so `_` becomes `-` and upper case becomes lower case. The C function `current_for` above is called as `(current-for ...)` from LispBM. C code can call LispBM functions, as described below, but cannot read LispBM variables. A leading `_` is kept. Names that clash with LispBM built-ins or with other names after lowering the case get a suffix, such as `max_1`.

## Types

| C | LispBM |
|---|---|
| `int` | `i`, 28 bits on 32-bit hardware |
| `int32_t`, `long` | `i32` |
| `unsigned`, `uint32_t`, `size_t` | `u32` |
| `long long`, `int64_t`, `uint64_t` | `i64`, `u64` |
| `float`, `double` | `float` |
| `bool` | `t` and `nil` |
| `char`, `uint8_t` | `byte` |
| `int8_t`, `int16_t`, `uint16_t`, `short` | `i`, wrapped to their width like in C |
| `char *` | a text |
| `lbm_value` | any value of LispBM, passed on as it is |

Arithmetic follows C: integer division truncates, unsigned types wrap around and narrow types are promoted to `int`. Note that `int` is only 28 bits, so use `int32_t` where the full range is needed.

Arrays become byte arrays, and arrays initialized with constants become byte array literals. Pointer parameters are byte arrays too, and the pointer can be moved with `p++`, `p += n` and `*p++`.

## Texts and lists

A `char *` is a text, and so is a `char` array that gets its content from a string literal or from `sprintf`. `strlen` gives its length and `strcmp` compares two of them. A format with one number becomes one `str-from-n`, and other formats are put together with `str-merge`:

```
char *names[] = {"Motor", "Battery"};

void show(int page, float volts) {
    char txt[16];
    sprintf(txt, "%.1f V", volts);          // (var txt (str-from-n volts "%.1f V"))
    printf("%s: %s\n", names[page], txt);   // (print (ix names page) ": " txt)
}
```

An array of `char *` or of `lbm_value` is a list, which is read with `x[i]` and changed with `x[i] = value`. `lbm_value` is the type for everything that is not a number or a text, such as an image, a list or what a LispBM function gives that C code only passes on:

```
lbm_value colors[] = {0x000000, 0xffffff};   // (define colors (list 0x000000 0xffffff))
```

A file is imported with `lbm_value font = import("font.bin");` outside of functions, which becomes `(import "font.bin" 'font)`.

## Calling C from LispBM

C functions assume that their arguments have the types of their parameters, and do not convert them when they are called from LispBM. Pass numbers of the right type, or the result can be wrong without an error:

```
uint32_t crc32_c(const uint8_t *buf, uint32_t len, uint32_t cksum);

(crc32-c data 9 0u32) ; Correct
(crc32-c data 9 0)    ; Wrong, as 0 is an i and ~cksum is not the same for i and u32
```

Use a suffix such as `u32`, `i32` or `b` on integer literals, a decimal point on floats such as `2.0` for a `float` parameter, and conversions such as `to-float` and `to-u32` for values that can have another type. A `float` parameter that gets an `i` does integer division, for example. Calls from C to C convert the arguments like in C, so this only matters for calls from LispBM.

## Calling LispBM from C

A function that is declared but not defined in C is a LispBM function, with `_` in the name replaced by `-`:

```
int twice(int x);  // Calls (twice x)
```

The arguments are converted to the declared types and the result is assumed to have the declared return type. A function can be declared once for each argument count, as many extensions take optional arguments:

```
float get_temp_fet(void);
float get_temp_fet(int fet);
```

Most VESC extensions that take and return numbers or byte arrays are declared already, such as `get_rpm`, `set_current`, `get_adc`, `systime`, `sleep`, the `canget_` and `canset_` functions, `crc16`, `uart_read` and `send_data`. They can be called without declaring them, and a declaration with the same argument count replaces the built-in one.

## Supported

- Functions, recursion and global and local variables
- `if`, `else`, `for`, `while`, `do`, `break`, `continue`, `return` and `switch` without fall-through
- All arithmetic, bitwise, logical, comparison and assignment operators, `++`, `--`, `?:` and casts
- One-dimensional arrays and pointer parameters
- `#define` of constants, `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else` and `#endif`
- `printf`, and the functions of `math.h` that LispBM has, such as `sinf`, `sqrtf` and `fabsf`
- Texts with `char *`, `sprintf`, `snprintf`, `strlen` and `strcmp`, and lists as arrays of `char *` or `lbm_value`
- Comments, which are kept when C is pasted as LispBM

## Not supported

- Structs, unions, enums and typedefs
- Local pointer variables, pointer assignment, `&` and multi-dimensional arrays
- `switch` with fall-through, `goto`, function-like macros and `#undef`
- Changing single characters of a text
- Reading LispBM variables
- Symbols
