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

#include "vesclog_reader.h"
#include "vesclog_internal.h"

typedef struct {
	const uint8_t *data;
	unsigned pos, limit;
	bool failed;
} bits_t;

static uint64_t take(bits_t *b, unsigned n) {
	if (n > b->limit - b->pos) {
		b->failed = true;
		return 0;
	}
	uint64_t x = 0;
	for (unsigned i = 0; i < n;) {
		unsigned offset = b->pos & 7;
		unsigned count = 8 - offset < n - i ? 8 - offset : n - i;
		unsigned byte = b->data[b->pos >> 3] >> offset;
		x |= (uint64_t)(byte & ((1u << count) - 1)) << i;
		b->pos += count;
		i += count;
	}
	return x;
}

typedef struct {
	rice_t rice[VESCLOG_MAX_COLS];
	int64_t values[VESCLOG_MAX_COLS];
	uint8_t current[VESCLOG_BITMAP_BYTES(VESCLOG_MAX_COLS)];
	uint8_t patterns[VESCLOG_MAX_PATTERNS * VESCLOG_BITMAP_BYTES(VESCLOG_MAX_COLS)];
	unsigned used;
} state_t;

static bool pattern(bits_t *bits, state_t *s, const vesclog_header_t *h) {
	unsigned stride = VESCLOG_BITMAP_BYTES(h->ncols);
	while (take(bits, 1)) {
		unsigned id = take(bits, 8);
		if (id == 254) {
			unsigned c = take(bits, 8);
			unsigned k = take(bits, 2);
			if (bits->failed || c >= h->ncols || k > s->rice[c].k10) {
				return false;
			}
			lower_shift(&s->rice[c], k);
		} else if (id == 255) {
			for (unsigned c = 0; c < h->ncols; c += 8) {
				s->current[c / 8] = take(bits, h->ncols - c < 8 ? h->ncols - c : 8);
			}
			if (s->used < h->pat_max) {
				memcpy(s->patterns + s->used++ * stride, s->current, stride);
			}
			break;
		} else if (id < s->used) {
			memcpy(s->current, s->patterns + id * stride, stride);
			break;
		} else {
			return false;
		}
	}
	return s->used && !bits->failed;
}

static uint64_t residual(bits_t *bits, rice_t *m) {
	if (!m->hot && !take(bits, 1)) {
		return 0;
	}
	unsigned q = 0;
	while (q < 12 && take(bits, 1)) {
		++q;
	}
	uint64_t z;
	if (q < 12) {
		unsigned k = rice_k(m);
		z = ((uint64_t)q << k) | take(bits, k);
	} else {
		unsigned low = take(bits, 6);
		z = (UINT64_C(1) << low) | take(bits, low);
	}
	if (z == UINT64_MAX && !m->hot) {
		bits->failed = true;
	}
	uint64_t x = unzigzag(z + !m->hot);
	update_rice(m, x);
	return x;
}

// Returns 1 for a valid stream, 0 for damage and -1 if the callback stops.
static int decode_rows(state_t *s, const vesclog_header_t *h, bits_t bits, unsigned count,
		vesclog_row_fn emit, void *ctx) {
	for (unsigned i = 0; i < count; ++i) {
		if (!pattern(&bits, s, h)) {
			return 0;
		}
		for (unsigned c = 0; c < h->ncols; ++c) {
			if (!present_at(s->current, c)) {
				continue;
			}
			rice_t *m = &s->rice[c];
			uint64_t d = residual(&bits, m);
			if (bits.failed) {
				return 0;
			}
			if (m->pred) {
				d += m->lastd;
				m->lastd = d;
			}
			s->values[c] = signed64((uint64_t)s->values[c] + d * power10(m->k10));
		}
		vesclog_row_t row = {s->values, s->current};
		if (emit && !emit(ctx, &row)) {
			return -1;
		}
	}
	unsigned pad = bits.limit - bits.pos;
	return pad < 8 && !take(&bits, pad);
}

bool vesclog_decode(const uint8_t *data, size_t len, vesclog_row_fn emit, void *ctx, vesclog_stats_t *stats) {
	vesclog_header_t h;
	size_t pos = vesclog_parse_header(data, len, &h, NULL);
	memset(stats, 0, sizeof(*stats));
	if (!pos) {
		return false;
	}
	state_t s;
	bool linked = false;
	uint64_t next = 0;
	uint64_t budget = (uint64_t)(len - pos) * 4;
	while (pos < len) {
		vesclog_block_t b;
		uint64_t remaining = budget;
		if (!linked && len - pos >= 3 && data[pos + 2] == VESCLOG_DELTA) {
			goto gap;
		}
		size_t size = vesclog_read_block(data + pos, len - pos, &b, &remaining);
		if (!size) {
			goto gap;
		}
		const uint8_t *p = b.payload;
		uint64_t index = next;
		if (b.type != VESCLOG_DELTA) {
			vesclog_scan_t key;
			p = vesclog_checkpoint(&b, &key);
			if (!p || key.row_index < next) {
				goto gap;
			}
			index = key.row_index;
			if (key.clean) {
				stats->skipped_rows += index - next;
				stats->clean = true;
				break;
			}
			for (unsigned c = 0; c < h.ncols; ++c) {
				uint64_t z;
				if (!vesclog_get_uint(&p, b.end, &z)) {
					goto gap;
				}
				s.values[c] = signed64(unzigzag(z));
			}
			if ((size_t)(b.end - p) < h.ncols) {
				goto gap;
			}
			for (unsigned c = 0; c < h.ncols; ++c) {
				reset_rice(&s.rice[c], p[c]);
				if (s.rice[c].k10 && s.values[c] % power10(s.rice[c].k10)) {
					goto gap;
				}
			}
			p += h.ncols;
			s.used = 0;
		}
		bits_t bits = {p, 0, (unsigned)(b.end - p) * 8, false};
		int ok = decode_rows(&s, &h, bits, b.rows, emit, ctx);
		if (ok < 0) {
			return false;
		}
		if (!ok) {
			goto gap;
		}
		stats->skipped_rows += index - next;
		stats->rows += b.rows;
		next = index + b.rows;
		linked = true;
		pos += size;
		continue;

gap:
		budget = remaining + 4;
		linked = false;
		++stats->skipped_bytes;
		++pos;
	}
	return true;
}

size_t vesclog_cell(char dst[VESCLOG_CELL_SIZE], int64_t value, unsigned precision) {
	uint64_t v = magnitude(value);
	char rev[VESCLOG_CELL_SIZE];
	unsigned n = 0, digits = 0;
	do {
		if (precision && digits == precision) {
			rev[n++] = '.';
		}
		rev[n++] = '0' + v % 10;
		v /= 10;
		++digits;
	} while (v || digits <= precision);
	if (value < 0) {
		rev[n++] = '-';
	}
	for (unsigned i = 0; i < n; ++i) {
		dst[i] = rev[n - 1 - i];
	}
	dst[n] = 0;
	return n;
}
