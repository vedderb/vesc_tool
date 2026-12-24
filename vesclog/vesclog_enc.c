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

#include "vesclog_internal.h"

typedef struct {
	rice_t rice;
	int64_t last;
	uint32_t count, zeros[2], cost[2];
	uint8_t common;
} column_t;

struct vesclog_encoder {
	vesclog_accum_t accum;
	vesclog_write_fn write;
	void *ctx;
	uint8_t *block, *patterns, *current;
	unsigned nc, stride, pat_max, used;
	unsigned bits, limit, rows, interval, common_left;
	uint32_t key_time, last_time;
	column_t cols[];
};

size_t vesclog_encoder_size(unsigned ncols, unsigned pat_max) {
	if (!ncols || ncols > VESCLOG_MAX_COLS || !pat_max || pat_max > VESCLOG_MAX_PATTERNS) {
		return 0;
	}
	return sizeof(vesclog_encoder_t) + sizeof(column_t) * ncols + (pat_max + 1) * VESCLOG_BITMAP_BYTES(ncols);
}

size_t vesclog_block_min(unsigned ncols) {
	// KEY: frame, two u32 varints, summary, bases, descriptors and one worst-case row.
	return 9 + 10 + 1 + VESCLOG_SUMMARY_SIZE + 11 * ncols + (9 + 83 * ncols + 7) / 8;
}

vesclog_encoder_t *vesclog_begin(void *storage, size_t size, uint8_t *block, size_t block_size,
		const vesclog_header_t *h, const vesclog_column_t *cols, vesclog_write_fn write, void *ctx) {
	size_t needed = vesclog_encoder_size(h->ncols, h->pat_max);
	if (!needed || size < needed || block_size < vesclog_block_min(h->ncols)) {
		return NULL;
	}
	vesclog_encoder_t *e = memset(storage, 0, needed);
	e->write = write;
	e->ctx = ctx;
	e->block = block;
	e->limit = ((block_size > VESCLOG_MAX_BLOCK ? VESCLOG_MAX_BLOCK : block_size) - 2) * 8;
	e->nc = h->ncols;
	e->common_left = e->nc;
	e->pat_max = h->pat_max;
	e->stride = VESCLOG_BITMAP_BYTES(e->nc);
	e->current = (uint8_t *)(e->cols + e->nc);
	e->patterns = e->current + e->stride;
	for (unsigned c = 0; c < e->nc; ++c) {
		e->cols[c].common = 3;
		reset_rice(&e->cols[c].rice, cols[c].is_timestamp);
	}
	vesclog_accum_init(&e->accum, cols, e->nc);
	return e;
}

static bool flush(vesclog_encoder_t *e) {
	uint8_t *p = e->block;
	unsigned size = (e->bits + 7) / 8;
	p[0] = 0xa7;
	p[1] = 0x5e;
	put16(p + 3, size - 7);
	put16(p + 5, e->rows);
	put16(p + size, vesclog_crc16(p + 2, size - 2));
	e->rows = 0;
	if (!e->write(e->ctx, p, size + 2)) {
		e->write = NULL;
		return false;
	}
	return true;
}

bool vesclog_sync(vesclog_encoder_t *e) {
	return e->write && (!e->rows || flush(e));
}

static uint8_t *checkpoint(vesclog_encoder_t *e, unsigned type, uint32_t time) {
	vesclog_summary_t summary;
	vesclog_accum_summary(&e->accum, &summary);
	e->block[2] = type;
	uint8_t *p = vesclog_put_uint(e->block + 7, summary.rows);
	p = vesclog_put_uint(p, time);
	*p++ = VESCLOG_SUMMARY_SIZE;
	vesclog_summary_write(p, &summary);
	return p + VESCLOG_SUMMARY_SIZE;
}

bool vesclog_end(vesclog_encoder_t *e) {
	if (!vesclog_sync(e)) {
		return false;
	}
	e->bits = (checkpoint(e, VESCLOG_END, e->last_time) - e->block) * 8;
	bool ok = flush(e);
	e->write = NULL;
	return ok;
}

static uint8_t descriptor(column_t *col, bool first) {
	rice_t *m = &col->rice;
	int k = rice_k(m);
	unsigned shift = first ? 0 : col->common;
	if (col->count) {
		unsigned pred = col->cost[1] < col->cost[0];
		if (pred != m->pred) {
			k = (int)(col->cost[pred] / col->count) - 2;
			if (k < 0) {
				k = 0;
			}
		}
		m->pred = pred;
		m->hot = col->zeros[pred] * (k + 1) < col->count - col->zeros[pred];
		col->cost[0] = col->cost[1] = 0;
		col->zeros[0] = col->zeros[1] = col->count = 0;
	}
	// floor(10 * change / 3), including negative changes.
	static const int8_t adjustment[] = {-10, -7, -4, 0, 3, 6, 10};
	k -= adjustment[3 + shift - m->k10];
	k = k > 15 ? 15 : k < 0 ? 0 : k;
	uint8_t d = m->pred | (shift << 1) | (m->hot << 3) | (k << 4);
	reset_rice(m, d);
	return d;
}

static void start_key(vesclog_encoder_t *e, uint32_t t_ms) {
	uint8_t *p = checkpoint(e, VESCLOG_KEY, t_ms);
	for (unsigned c = 0; c < e->nc; ++c) {
		p = vesclog_put_uint(p, zigzag(e->cols[c].last));
	}
	for (unsigned c = 0; c < e->nc; ++c) {
		*p++ = descriptor(&e->cols[c], !e->accum.rows);
	}
	e->bits = (p - e->block) * 8;
	e->key_time = t_ms;
	e->used = e->interval = 0;
}

typedef struct {
	uint8_t *p;
	uint32_t acc;
	unsigned nbits;
} bitw_t;

// Write n <= 24 already-masked bits (all bits >= n in x must be zero).
static void bw_put_clean(bitw_t *w, uint32_t x, unsigned n) {
	w->acc |= x << w->nbits;
	w->nbits += n;
	while (w->nbits >= 8) {
		*w->p++ = (uint8_t)w->acc;
		w->acc >>= 8;
		w->nbits -= 8;
	}
}

static void bw_put64(bitw_t *w, uint64_t x, unsigned n) {
	while (n > 24) {
		bw_put_clean(w, (uint32_t)x & 0xffffffu, 24);
		x >>= 24;
		n -= 24;
	}
	if (n) {
		bw_put_clean(w, (uint32_t)x & ((1u << n) - 1), n);
	}
}

static bool same_mask(const uint8_t *a, const uint8_t *b, unsigned n) {
	for (unsigned i = 0; i < n; ++i) {
		if (a[i] != b[i]) {
			return false;
		}
	}
	return true;
}

static VESCLOG_COLD void put_pattern_miss(vesclog_encoder_t *e, bitw_t *bw, const uint8_t *present) {
	unsigned size = e->stride;
	memcpy(e->current, present, size);
	uint8_t *entry = e->patterns;
	uint8_t first = present[0];
	for (unsigned i = 0; i < e->used; ++i, entry += size) {
		if (entry[0] == first && same_mask(entry, present, size)) {
			bw_put_clean(bw, 1u | (i << 1), 9);
			return;
		}
	}
	bw_put_clean(bw, 511u, 9);
	for (unsigned c = 0; c < e->nc; c += 8) {
		unsigned rem = e->nc - c;
		bw_put_clean(bw, rem < 8 ? present[c / 8] & ((1u << rem) - 1) : present[c / 8],
				rem < 8 ? rem : 8);
	}
	if (e->used < e->pat_max) {
		memcpy(entry, present, size);
		++e->used;
	}
}

static unsigned bitlen(uint64_t x) {
	uint32_t high = (uint32_t)(x >> 32);
	return high ? 64u - (unsigned)__builtin_clz(high) : x ? 32u - (unsigned)__builtin_clz((uint32_t)x) : 0u;
}

static unsigned fast_rice_k(const rice_t *m) {
	if (m->a <= m->n) {
		return 0;
	}
	uint64_t x = m->a - 1;
	if (!(x >> 32)) {
		// m->n is always in 1..31; avoid a second __clzsi2 call on soft targets.
		unsigned n = m->n;
		unsigned clz_n = n < 8 ? (n < 2 ? 31u : n < 4 ? 30u : 29u) : (n < 16 ? 28u : 27u);
		uint32_t lo = (uint32_t)x;
		unsigned k = clz_n - (unsigned)__builtin_clz(lo);
		return k + ((lo >> k) >= n);
	}
	return rice_k(m);
}

// Multiplicative inverses and limits for 5^k (k = 1..3) mod 2^32.
static const uint32_t inv5_32[4] = {1u, 0xcccccccdU, 0xc28f5c29U, 0x26e978d5U};
static const uint32_t lim5_32[4] = {0xffffffffU, 0x33333333U, 0x0a3d70a3U, 0x020c49baU};

static void update_common(vesclog_encoder_t *e, bitw_t *bw, const int64_t *values,
		const uint8_t *present, unsigned last_mask, bool key) {
	for (unsigned b = 0; b < e->stride; ++b) {
		unsigned mask = present[b];
		if (b + 1 == e->stride) {
			mask &= last_mask;
		}
		for (unsigned c = b << 3; mask; mask >>= 1, ++c) {
			if (!(mask & 1)) {
				continue;
			}
			column_t *col = &e->cols[c];
			if (!col->common) {
				continue;
			}
			uint64_t v = magnitude(values[c]);
			while (col->common) {
				unsigned k = col->common;
				bool ok = !(v & ((1u << k) - 1)) && (v <= UINT32_MAX ?
						(uint32_t)(((uint32_t)v >> k) * inv5_32[k]) <= lim5_32[k] :
						!(v % power10(k)));
				if (ok) {
					break;
				}
				--col->common;
			}
			if (!col->common) {
				--e->common_left;
			}
			if (!key && col->common < col->rice.k10) {
				bw_put_clean(bw, 509u | (c << 9) | ((uint32_t)col->common << 17), 19);
				lower_shift(&col->rice, col->common);
			}
		}
	}
}

static void put_value(bitw_t *bw, column_t *col, int64_t v) {
	rice_t *m = &col->rice;
	uint64_t d = (uint64_t)v - (uint64_t)col->last;
	if (m->k10 && d) {
		// Divide the full unsigned distance. Both endpoints are multiples of 10^k10.
		bool negative = v < col->last;
		uint64_t diff = negative ? -d : d;
		unsigned k10 = m->k10;
		diff = diff <= UINT32_MAX ?
				(uint32_t)(((uint32_t)diff >> k10) * inv5_32[k10]) :
				diff / power10(k10);
		d = negative ? -diff : diff;
	}
	col->last = v;
	uint64_t dd = d - m->lastd;
	m->lastd = d;
	++col->count;
	uint64_t zd = zigzag(d);
	uint64_t zdd = zigzag(dd);
	if (zd) {
		col->cost[0] += bitlen(zd);
	} else {
		++col->zeros[0];
	}
	if (zdd) {
		col->cost[1] += bitlen(zdd);
	} else {
		++col->zeros[1];
	}

	uint64_t x = m->pred ? dd : d;
	uint64_t z = m->pred ? zdd : zd;
	unsigned prefix = 0;
	if (!m->hot) {
		if (!z) {
			bw_put_clean(bw, 0, 1);
			return;
		}
		--z;
		prefix = 1;
	}
	unsigned k = fast_rice_k(m);
	uint64_t q = !(z >> 32) ? (k < 32 ? (uint32_t)z >> k : 0u) : (z >> k);
	if (q < 12) {
		unsigned u = (unsigned)q + prefix;
		unsigned uw = u + 1;
		uint32_t unary = (1u << u) - 1;
		if (uw + k <= 24) {
			uint32_t rem = (uint32_t)z - ((uint32_t)q << k);
			bw_put_clean(bw, unary | (rem << uw), uw + k);
		} else {
			bw_put_clean(bw, unary, uw);
			bw_put64(bw, z, k);
		}
	} else {
		unsigned low = bitlen(z) - 1;
		unsigned ones = 12u + prefix;
		bw_put_clean(bw, ((1u << ones) - 1) | (low << ones), ones + 6);
		bw_put64(bw, z, low);
	}
	update_rice(m, x);
}

bool vesclog_row(vesclog_encoder_t *e, const int64_t *values, const uint8_t *present, uint32_t t_ms) {
	uint32_t rows = e->accum.rows;
	if (!e->write || rows == UINT32_MAX) {
		return false;
	}
	// Start KEYs at rows 0 and 32, then after 256 rows or 30 s.
	bool key = !rows || e->interval >= (rows == e->interval ? 32 : 256) || t_ms - e->key_time >= 30000;
	// At most 19 update bits, one presence bit and 82 token bits per column.
	if (e->rows && (key || e->rows == UINT16_MAX || e->bits + 9 + 102 * e->nc > e->limit)) {
		if (!flush(e)) {
			return false;
		}
	}
	if (!key && !e->rows) {
		e->block[2] = VESCLOG_DELTA;
		e->bits = 7 * 8;
	}
	bitw_t bw = {e->block + (e->bits >> 3), 0, e->bits & 7};
	if (!key && bw.nbits) {
		bw.acc = *bw.p;
	}
	unsigned last_mask = (e->nc & 7) ? ((1u << (e->nc & 7)) - 1) : 0xffu;
	if (e->common_left) {
		update_common(e, &bw, values, present, last_mask, key);
	}
	if (key) {
		start_key(e, t_ms);
		bw.p = e->block + (e->bits >> 3);
		bw.acc = 0;
		bw.nbits = 0;
	}
	if (e->used && same_mask(present, e->current, e->stride)) {
		bw_put_clean(&bw, 0, 1);
	} else {
		put_pattern_miss(e, &bw, present);
	}
	for (unsigned b = 0; b < e->stride; ++b) {
		unsigned mask = present[b];
		if (b + 1 == e->stride) {
			mask &= last_mask;
		}
		for (unsigned c = b << 3; mask; mask >>= 1, ++c) {
			if (mask & 1) {
				put_value(&bw, &e->cols[c], values[c]);
			}
		}
	}
	if (bw.nbits) {
		*bw.p = (uint8_t)bw.acc;
	}
	e->bits = (unsigned)(bw.p - e->block) * 8 + bw.nbits;
	vesclog_accum_row(&e->accum, values, present, t_ms);
	e->last_time = t_ms;
	++e->rows;
	++e->interval;
	return true;
}
