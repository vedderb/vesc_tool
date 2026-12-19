/*
	Copyright 2026 Jeffrey M. Friesen

	This file is part of the VESC firmware.

	The VESC firmware is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    The VESC firmware is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

#ifndef VESCLOG_H
#define VESCLOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VESCLOG_FLAG_RT_CSV 1 // Export keys only, with a trailing semicolon on each line.
#define VESCLOG_MAX_COLS 255
#define VESCLOG_BITMAP_BYTES(n) (((n) + 7) / 8)
#define VESCLOG_INFO_SIZE 46

enum {
	VESCLOG_NONE, VESCLOG_DIST_ABS, VESCLOG_DIST, VESCLOG_WH, VESCLOG_WH_CHG, VESCLOG_AH, VESCLOG_AH_CHG,
	VESCLOG_SPEED, VESCLOG_LAT, VESCLOG_LON
};

typedef struct {
	const char *key, *name, *unit;
	uint8_t precision, role;
	bool is_relative, is_timestamp;
} vesclog_column_t;

typedef struct {
	uint16_t ncols;
	uint8_t pat_max, flags;
	uint32_t rate_mhz, start_unix_s, start_ms_today;
} vesclog_header_t;

typedef struct {
	uint16_t valid;
	uint32_t rows, elapsed_ms;
	float dist_m, wh, wh_chg, ah, ah_chg, speed_max, gnss_dist_m;
} vesclog_summary_t;

typedef bool (*vesclog_write_fn)(void *ctx, const uint8_t *data, size_t len);

uint8_t vesclog_precision(int precision);
bool vesclog_scale(double x, int precision, int64_t *value);
void vesclog_assign_roles(vesclog_column_t *cols, unsigned ncols);
bool vesclog_summary_read(vesclog_summary_t *s, const uint8_t *data, size_t len);

// Returns header length or 0. Optional cols must hold VESCLOG_MAX_COLS entries.
// Their strings point into data.
size_t vesclog_parse_header(const uint8_t *data, size_t len, vesclog_header_t *h, vesclog_column_t *cols);
// Returns the header length, or 0 for an invalid column. NULL dst only measures.
size_t vesclog_header(uint8_t *dst, const vesclog_header_t *h, const vesclog_column_t *cols);

typedef struct vesclog_encoder vesclog_encoder_t;

size_t vesclog_encoder_size(unsigned ncols, unsigned pat_max);
size_t vesclog_block_min(unsigned ncols);
// Use suitably aligned storage (as from malloc). Write the header before the first row.
// Only storage, block and callback context must outlive begin.
vesclog_encoder_t *vesclog_begin(void *storage, size_t size, uint8_t *block, size_t block_size,
		const vesclog_header_t *h, const vesclog_column_t *cols, vesclog_write_fn write, void *ctx);
bool vesclog_row(vesclog_encoder_t *enc, const int64_t *values, const uint8_t *present, uint32_t t_ms);
bool vesclog_sync(vesclog_encoder_t *enc);
bool vesclog_end(vesclog_encoder_t *enc);

typedef struct {
	bool clean, has_summary;
	uint64_t row_index;
	vesclog_summary_t summary;
} vesclog_scan_t;

// Pass the tail after the header, starting at any byte. False if no checkpoint is available.
bool vesclog_scan(const uint8_t *tail, size_t len, vesclog_scan_t *result);
void vesclog_info(uint8_t *dst, uint32_t start_unix_s, const vesclog_scan_t *result);

#ifdef __cplusplus
}
#endif
#endif
