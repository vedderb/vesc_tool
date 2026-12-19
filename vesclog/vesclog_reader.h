/*
    Copyright 2026 Jeffrey M. Friesen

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

#ifndef VESCLOG_READER_H
#define VESCLOG_READER_H

#include "vesclog.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VESCLOG_CELL_SIZE 22

typedef struct {
	const int64_t *values; // Forward-filled, initially zero. Test bit c of present for an update.
	const uint8_t *present;
} vesclog_row_t;

typedef struct {
	uint64_t rows, skipped_rows;
	size_t skipped_bytes;
	bool clean;
} vesclog_stats_t;

typedef bool (*vesclog_row_fn)(void *ctx, const vesclog_row_t *row);
// Returns false only for a bad header or callback cancellation. Row views expire on return.
bool vesclog_decode(const uint8_t *data, size_t len, vesclog_row_fn row, void *ctx, vesclog_stats_t *stats);

// Write a NUL-terminated string, returning its length excluding NUL. Precision is at most 18.
size_t vesclog_cell(char dst[VESCLOG_CELL_SIZE], int64_t value, unsigned precision);

#ifdef __cplusplus
}
#endif
#endif
