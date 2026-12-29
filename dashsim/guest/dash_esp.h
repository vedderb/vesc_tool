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

// What the code for maps and logs of vesc_express uses from ESP-IDF, in dash_files.c

#ifndef DASH_ESP_H
#define DASH_ESP_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "platform_mutex.h"

#define HW_USE_NAV

#define MALLOC_CAP_8BIT 0
#define heap_caps_malloc(size, caps) malloc(size)
#define heap_caps_realloc(ptr, size, caps) realloc(ptr, size)

#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
#define portMAX_DELAY UINT32_MAX
#define portNUM_PROCESSORS 2
#define tskNO_AFFINITY 0
#define configTICK_RATE_HZ 1000
#define xPortGetCoreID() 0

typedef uint32_t TickType_t;
typedef const void *TaskHandle_t;
typedef lbm_mutex_t *SemaphoreHandle_t;

uint32_t xTaskGetTickCount(void);
void vTaskDelay(TickType_t ticks);
int xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, uint32_t stack, void *arg, int prio,
                            TaskHandle_t *task, int core);
void ulTaskNotifyTake(int clear, TickType_t ticks);
void xTaskNotifyGive(TaskHandle_t task);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks);
void xSemaphoreGive(SemaphoreHandle_t mutex);

uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *data, uint32_t len);

static inline uint16_t le16dec(const void *data) {
    uint16_t v;
    memcpy(&v, data, 2);
    return v;
}

static inline uint32_t le32dec(const void *data) {
    uint32_t v;
    memcpy(&v, data, 4);
    return v;
}

#endif // DASH_ESP_H
