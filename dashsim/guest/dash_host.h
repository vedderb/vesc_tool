/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

// What the program on the simulated chip and the simulator agree on

#ifndef DASH_HOST_H
#define DASH_HOST_H

#include <stdint.h>

#define DASH_MAGIC 0x48534144
#define DASH_VERSION 4

// Memory map
#define DASH_ROM 0x40000000u        // Functions that the chip has in its ROM, no cache misses
#define DASH_FLASH 0x42000000u      // Code and constants, through the cache
#define DASH_LISP 0x3C780000u       // The Lisp partition, through the cache
#define DASH_LISP_SIZE 0x80000u
#define DASH_RAM 0x3FC80000u
#define DASH_RAM_SIZE 0x60000u
#define DASH_PSRAM 0x48000000u      // Only on the S31
#define DASH_PSRAM_SIZE 0x1000000u
#define DASH_MBOX 0x50000000u       // Not on the chip, for the arguments of the commands
#define DASH_MBOX_SIZE 0x100000u

enum { DASH_35B, DASH_35S, DASH_16 };

// Calls to the simulator, the number is in a7
enum {
    H_WAIT,         // () -> next command for the command thread
    H_DONE,         // (result), the command is done
    H_RUN,          // (), start the evaluator thread
    H_SLEEP,        // (ticks, idle), idle is 1 when the evaluator has nothing to do
    H_LOCK,         // (mutex, LOCK_) -> not 0 when the thread has it
    H_UNLOCK,       // (mutex)
    H_PRINT,        // (str)
    H_SEND,         // (what, id, arg, data, len)
    H_GET,          // (what, id, double*)
    H_SET,          // (what, id, const double*)
    H_CONF,         // (name, double*, set, default) -> is integer
    H_EEPROM,       // (address, uint32_t*, store) -> ok
    H_FLASH,        // (byte offset in the Lisp partition, value, bytes to keep after it) -> ok
    H_GLOBAL,       // (name, const double*)
    H_NAME,         // (name)
    H_STUB,         // (name), a function that is not simulated was called
    H_I2C,          // (address, tx, tx length, rx, rx length) -> error
    H_BUS,          // (bytes), a write to the I/O expander of the display
    H_PIN_SETUP,    // (), the pins change between the CPU and the GPIO driver
    H_PANEL,        // (command, arguments, number), to the display controller
    H_PANEL_DATA,   // (data, bytes, last), queued to the display over SPI
    H_JOB_GET,      // () -> index of a free render slot, waits for one
    H_JOB,          // (index, x << 16 | y, width << 16 | height, clear, address of the pixels or color), to the display worker
    H_JOB_SYNC,     // (), waits until the display worker is done
    H_EVAL_DONE,    // (), the REPL expression is done
    H_TASK,         // (function, stack), start a thread on the other core
    H_FILE,         // (FILE_, arguments) -> as in C, -1 when it does not work
};

enum { LOCK_WAIT, LOCK_TRY, LOCK_RECURSIVE };

// The memory card of the Dash35S. Paths start with /sdcard.
enum {
    FILE_MOUNT,     // (on)
    FILE_OPEN,      // (path, flags) -> file
    FILE_CLOSE,     // (file)
    FILE_READ,      // (file, data, len) -> bytes
    FILE_WRITE,     // (file, data, len) -> bytes
    FILE_SEEK,      // (file, offset, whence) -> position
    FILE_DIR,       // (path) -> folder
    FILE_DIR_NEXT,  // (folder, name, size) -> 1 for a file and 2 for a folder as in dirent.h, -1 at the end
    FILE_DIR_CLOSE, // (folder)
    FILE_MKDIR,     // (path)
    FILE_RENAME,    // (path, path)
    FILE_REMOVE,    // (path), a folder with all that is in it
    FILE_SPACE,     // (uint64_t *) -> total and free bytes
};

// The flags of FILE_OPEN, with 0 to read, 1 to write and 2 for both
enum { FILE_CREATE = 4, FILE_TRUNC = 8, FILE_APPEND = 16 };

// Commands, with the arguments in the mailbox
enum {
    CMD_START,      // arg: 1 to load the code, id: print
    CMD_REPL,
    CMD_STREAM,
    CMD_EVENT,      // what, id, arg and data
    CMD_STATS,      // arg: also the globals
    CMD_NAMES,
    CMD_PAUSE,
    CMD_THREADS,
};

enum { EVENT_CAN_SID, EVENT_CAN_EID, EVENT_DATA_RX, EVENT_RMSG };

typedef struct {
    uint32_t hw;
    uint32_t heap_cells;
    uint32_t memory_kb;
    uint32_t code_len;      // The payload of the Lisp partition, 0 without code
    uint32_t display;       // Width << 16 | height, kept until the display restarts. 0 before it is set up.
    int32_t what;
    int32_t id;
    int32_t arg;
    int32_t len;
    float heap_use;         // Results of CMD_STATS
    float mem_use;
    int32_t threads;        // Results of CMD_THREADS
    int32_t done;
    uint32_t data[];
} dash_mbox_t;

typedef struct {
    uint32_t vma, offset, size;
} dash_seg_t;

// First in the flash. All pointers are addresses on the chip.
typedef struct {
    uint32_t magic, version;
    dash_seg_t seg[2];      // The functions in ROM and the initial values in RAM
    uint32_t command, eval; // The two threads
    uint32_t command_sp, eval_sp, eval_stack_size, tp;
    uint32_t tick;          // Milliseconds since the start
    uint32_t ctx_running, ctx_id, ctx_name, ctx_state, gc_bit;
    uint32_t heap_num_free, heap_least_free, gc_num, mem_num_free, mem_min_free, mem_words;
} dash_header_t;

#endif // DASH_HOST_H
