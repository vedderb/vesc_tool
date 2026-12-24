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

#ifndef VESCLOG_INTERNAL_H
#define VESCLOG_INTERNAL_H

#include "vesclog.h"
#include <string.h>

// Inlining these paths into the row encoder costs instructions per row on RV32.
#if defined(__GNUC__) && defined(__riscv)
#define VESCLOG_COLD __attribute__((cold, noinline))
#else
#define VESCLOG_COLD
#endif

#define VESCLOG_MAX_PATTERNS 254
#define VESCLOG_MAX_PRECISION 18
#define VESCLOG_SUMMARY_SIZE 40
#define VESCLOG_MAX_BLOCK (65535u + 9u)

typedef struct {
	int64_t first[VESCLOG_AH_CHG], last[VESCLOG_SPEED];
	double scale[VESCLOG_LON];
	double lat, lon, path;
	uint32_t rows, first_ms, elapsed_ms;
	uint16_t seen;
	uint8_t col[VESCLOG_LON], active;
} vesclog_accum_t;

uint16_t vesclog_crc16(const uint8_t *data, size_t len);
void vesclog_accum_init(vesclog_accum_t *a, const vesclog_column_t *cols, unsigned ncols);
void vesclog_accum_row(vesclog_accum_t *a, const int64_t *values, const uint8_t *present, uint32_t t_ms);
void vesclog_accum_summary(const vesclog_accum_t *a, vesclog_summary_t *s);
void vesclog_summary_write(uint8_t *dst, const vesclog_summary_t *s);

enum { VESCLOG_KEY = 1, VESCLOG_DELTA, VESCLOG_END };

static inline uint16_t get16(const uint8_t *p) {
	return p[0] | (uint16_t)p[1] << 8;
}

static inline uint32_t get32(const uint8_t *p) {
	return get16(p) | (uint32_t)get16(p + 2) << 16;
}

static inline void put16(uint8_t *p, uint16_t x) {
	p[0] = x;
	p[1] = x >> 8;
}

static inline void put32(uint8_t *p, uint32_t x) {
	put16(p, x);
	put16(p + 2, x >> 16);
}

static inline bool present_at(const uint8_t *p, unsigned c) {
	return (p[c >> 3] >> (c & 7)) & 1;
}

// Keep all wrapping arithmetic in the unsigned domain.
static inline int64_t signed64(uint64_t x) {
	return x <= INT64_MAX ? (int64_t)x : -1 - (int64_t)~x;
}

static inline uint64_t magnitude(uint64_t x) {
	return x >> 63 ? -x : x;
}

static inline uint64_t zigzag(uint64_t x) {
	return (x << 1) ^ -(x >> 63);
}

static inline uint64_t unzigzag(uint64_t x) {
	return (x >> 1) ^ -(x & 1);
}

uint8_t *vesclog_put_uint(uint8_t *p, uint64_t x);
bool vesclog_get_uint(const uint8_t **p, const uint8_t *end, uint64_t *x);

typedef struct {
	uint64_t a, lastd;
	uint8_t n, k10, pred, hot;
} rice_t;

static inline unsigned power10(unsigned k) {
	static const uint16_t powers[] = {1, 10, 100, 1000};
	return powers[k];
}

static inline void reset_rice(rice_t *m, uint8_t d) {
	unsigned k = d >> 4;
	m->a = k ? 1u << k : 0;
	m->lastd = 0;
	m->n = 1;
	m->pred = d & 1;
	m->k10 = (d >> 1) & 3;
	m->hot = (d >> 3) & 1;
}

static inline void lower_shift(rice_t *m, unsigned k) {
	unsigned factor = power10(m->k10 - k);
	m->a = m->a > UINT64_MAX / factor ? UINT64_MAX : m->a * factor;
	m->lastd *= factor;
	m->k10 = k;
}

static inline unsigned rice_k(const rice_t *m) {
	if (!m->a) {
		return 0;
	}
	// ceil(log2(A/N)) is the bit length of (A - 1) / N.
	unsigned k = 0;
	for (uint64_t a = m->a - 1; a >= m->n && k < 48; a >>= 1) {
		++k;
	}
	return k;
}

static inline void update_rice(rice_t *m, uint64_t x) {
	uint64_t a = m->a + magnitude(x);
	m->a = a < m->a ? UINT64_MAX : a;
	if (++m->n == 32) {
		m->a >>= 1;
		m->n >>= 1;
	}
}

typedef struct {
	const uint8_t *payload, *end;
	unsigned type, rows;
} vesclog_block_t;

// Damaged input can contain many overlapping sync words with large lengths.
// Limit failed CRC checks to four times the input size initially and four
// more bytes per skipped byte. Accepted blocks pay for their own CRC.
size_t vesclog_read_block(const uint8_t *p, size_t len, vesclog_block_t *b, uint64_t *budget);
// Parses the KEY or END prefix. Returns the end of the summary or NULL.
const uint8_t *vesclog_checkpoint(const vesclog_block_t *b, vesclog_scan_t *out);

#endif
