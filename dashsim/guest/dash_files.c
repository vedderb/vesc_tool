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

// The memory card of the Dash35S, a folder on the computer. Below stdio, so that the functions for files and maps are
// the ones of the firmware.

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <sys/lock.h>
#include <sys/stat.h>
#include <unistd.h>
#include "dash_esp.h"

int open(const char *path, int flags, ...) {
    return (int)hc3(H_FILE, FILE_OPEN, path, (flags & O_ACCMODE) | (flags & O_CREAT ? FILE_CREATE : 0) |
                    (flags & O_TRUNC ? FILE_TRUNC : 0) | (flags & O_APPEND ? FILE_APPEND : 0));
}

int close(int file) {
    return (int)hc2(H_FILE, FILE_CLOSE, file);
}

ssize_t read(int file, void *data, size_t len) {
    return (ssize_t)hc4(H_FILE, FILE_READ, file, data, len);
}

ssize_t write(int file, const void *data, size_t len) {
    return (ssize_t)hc4(H_FILE, FILE_WRITE, file, data, len);
}

off_t lseek(int file, off_t offset, int whence) {
    return (off_t)(int32_t)hc4(H_FILE, FILE_SEEK, file, offset, whence);
}

int fstat(int file, struct stat *st) {
    return -1;
}

int fsync(int file) {
    return 0;
}

int mkdir(const char *path, mode_t mode) {
    return (int)hc2(H_FILE, FILE_MKDIR, path);
}

int rename(const char *from, const char *to) {
    return (int)hc3(H_FILE, FILE_RENAME, from, to);
}

typedef struct {
    DIR dir;
    uint32_t handle;
    struct dirent entry;
} dash_dir_t;

DIR *opendir(const char *path) {
    int handle = (int)hc2(H_FILE, FILE_DIR, path);
    dash_dir_t *dir = handle < 0 ? NULL : malloc(sizeof(dash_dir_t));
    if (!dir) {
        return NULL;
    }
    dir->handle = (uint32_t)handle;
    return &dir->dir;
}

struct dirent *readdir(DIR *d) {
    dash_dir_t *dir = (dash_dir_t*)d;
    int type = (int)hc4(H_FILE, FILE_DIR_NEXT, dir->handle, dir->entry.d_name, sizeof(dir->entry.d_name));
    dir->entry.d_type = (uint8_t)type;
    return type < 0 ? NULL : &dir->entry;
}

int closedir(DIR *d) {
    hc2(H_FILE, FILE_DIR_CLOSE, ((dash_dir_t*)d)->handle);
    free(d);
    return 0;
}

// Memory of malloc. The firmware has the rest of the external memory for it.
static uint8_t malloc_memory[12 * 1024 * 1024] BIG __attribute__((aligned(16)));

void *sbrk(ptrdiff_t size) {
    static size_t used;
    if (size > (ptrdiff_t)(sizeof(malloc_memory) - used)) {
        return (void*)-1;
    }
    used += (size_t)size;
    return malloc_memory + used - size;
}

// The evaluator and the task that draws maps use malloc at the same time. No file is used by both, so files have no lock.
struct __lock {
    lbm_mutex_t mutex;
    int count;
} __lock___libc_recursive_mutex;

void __retarget_lock_init_recursive(_LOCK_T *lock) {
    *lock = NULL;
}

void __retarget_lock_close(_LOCK_T lock) {
}

void __retarget_lock_acquire_recursive(_LOCK_T lock) {
    if (lock) {
        hc2(H_LOCK, &lock->mutex, LOCK_RECURSIVE);
        lock->count++;
    }
}

void __retarget_lock_release_recursive(_LOCK_T lock) {
    if (lock && --lock->count == 0) {
        hc1(H_UNLOCK, &lock->mutex);
    }
}

// The tasks that draw maps and write logs, on the other core

static uint8_t task_stacks[2][8192] __attribute__((aligned(16)));
static volatile bool nav_notified;

int xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, uint32_t stack, void *arg, int prio,
                            TaskHandle_t *task, int core) {
    static int tasks;
    uint8_t *mem = task_stacks[tasks++];
    if (task) {
        *task = mem;
    }
    hc2(H_TASK, fn, mem + sizeof(task_stacks[0]));
    return pdPASS;
}

void vTaskDelay(TickType_t ticks) {
    delay_ms(ticks);
}

void ulTaskNotifyTake(int clear, TickType_t ticks) {
    while (!nav_notified) {
        delay_ms(1);
    }
    nav_notified = false;
}

void xTaskNotifyGive(TaskHandle_t task) {
    nav_notified = true;
}

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    static lbm_mutex_t mutex;
    lbm_mutex_init(&mutex);
    return &mutex;
}

int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks) {
    return hc2(H_LOCK, mutex, ticks == 0 ? LOCK_TRY : LOCK_WAIT) != 0;
}

void xSemaphoreGive(SemaphoreHandle_t mutex) {
    lbm_mutex_unlock(mutex);
}

__attribute__((noinline)) uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *data, uint32_t len) {
    static const uint32_t table[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    crc = ~crc;
    for (uint32_t i = 0; i < len; i++) {
        crc = table[(crc ^ data[i]) & 15] ^ (crc >> 4);
        crc = table[(crc ^ (data[i] >> 4)) & 15] ^ (crc >> 4);
    }
    return ~crc;
}

// What the functions for files in lispif_vesc_extensions.c use, which build.sh copies to express_files.h

#define ESP_OK 0
#define SDMMC_FREQ_DEFAULT 20000
#define LBM_CHECK_ARGN_RANGE(min, max) if (argn < min || argn > max) { \
    lbm_set_error_reason((char*)lbm_error_str_num_args); return ENC_SYM_EERROR; }
#define lbm_memory_shrink_bytes(data, bytes) lbm_memory_shrink((lbm_uint*)(data), ((bytes) + 3) / 4)
#define lbm_set_esp_error_reason(res)
#define utils_gpio_is_valid(pin) pin_valid(pin)
#define utils_rmtree(path) (hc2(H_FILE, FILE_REMOVE, path) == 0)
#define log_unmount_card() hc2(H_FILE, FILE_MOUNT, 0)
#define log_unmount_nand_flash()
#define log_mount_nand_flash(mosi, miso, sck, cs, freq) (log_mount_card(mosi, miso, sck, cs, freq) == ESP_OK)

typedef int esp_err_t;
char *file_basepath = "/sdcard/";

static esp_err_t log_mount_card(int mosi, int miso, int sck, int cs, int freq) {
    hc2(H_FILE, FILE_MOUNT, 1);
    return ESP_OK;
}

static void esp_vfs_fat_info(const char *path, uint64_t *total, uint64_t *free) {
    uint64_t bytes[2] = {0, 0};
    hc2(H_FILE, FILE_SPACE, bytes);
    *total = bytes[0];
    *free = bytes[1];
}

#include "express_files.h"

// What the logger uses, which build.sh copies to express_log.h

#include "nmea.h"

#define m_card true // Without the chip there is no folder for the log
#define UTILS_AGE_S(x) ((float)(xTaskGetTickCount() - (x)) / 1000.0f)
#define utils_ms_tot() ((int64_t)tick)
#define utils_ms_today() ((int32_t)(tick % 86400000))
#define mempools_get_packet_buffer() packet_buffer
#define mempools_get_lbm_packet_buffer() packet_buffer
#define mempools_free_packet_buffer(buffer)
// Logs of other devices are not simulated
#define comm_can_send_buffer(id, data, len, send)
#define commands_send_packet(data, len)

typedef enum {
    COMM_LOG_START,
    COMM_LOG_STOP,
    COMM_LOG_CONFIG_FIELD,
    COMM_LOG_DATA_F32,
    COMM_LOG_DATA_F64,
} COMM_PACKET_ID;

static uint8_t packet_buffer[512]; // Only the evaluator uses it
void log_comm_send(int can_id, uint8_t *data, unsigned int len);

static bool is_symbol_true_false(lbm_value v) {
    return lbm_is_symbol_true(v) || lbm_is_symbol_nil(v);
}

nmea_state_t *nmea_get_state(void) {
    static nmea_state_t s = {.rmc.yy = -1};
    if (!isnan(h_get(NULL, "gnss-age", 0))) {
        int *date[] = {&s.rmc.yy, &s.rmc.mo, &s.rmc.dd, &s.rmc.hh, &s.rmc.mm, &s.rmc.ss, &s.rmc.ms};
        for (int i = 0; i < 7; i++) {
            *date[i] = (int)h_get(NULL, "gnss-date-time", i);
        }
        s.gga.ms_today = ((s.rmc.hh * 60 + s.rmc.mm) * 60 + s.rmc.ss) * 1000 + s.rmc.ms;
        s.gga.lat = h_get(NULL, "gnss-lat-lon", 0);
        s.gga.lon = h_get(NULL, "gnss-lat-lon", 1);
        s.gga.height = h_get(NULL, "gnss-height", 0);
        s.gga.h_dop = (float)h_get(NULL, "gnss-hdop", 0);
        s.rmc.speed = (float)h_get(NULL, "gnss-speed", 0);
        s.gga_cnt++;
        s.rmc_cnt++;
    }
    return &s;
}

#include "express_log.h"
