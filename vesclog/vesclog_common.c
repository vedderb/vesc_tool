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
#include <math.h>
#include <strings.h>

uint16_t vesclog_crc16(const uint8_t *p, size_t len) {
	uint16_t crc = 0;
	while (len--) {
		uint8_t x = (crc >> 8) ^ *p++;
		x ^= x >> 4;
		crc = (crc << 8) ^ (x << 12) ^ (x << 5) ^ x;
	}
	return crc;
}

uint8_t *vesclog_put_uint(uint8_t *p, uint64_t x) {
	while (x >= 128) {
		*p++ = x | 128;
		x >>= 7;
	}
	*p++ = x;
	return p;
}

bool vesclog_get_uint(const uint8_t **p, const uint8_t *end, uint64_t *x) {
	*x = 0;
	for (unsigned shift = 0; *p < end; shift += 7) {
		unsigned byte = *(*p)++;
		if (shift == 63 && byte > 1) {
			return false;
		}
		*x |= (uint64_t)(byte & 127) << shift;
		if (byte < 128) {
			return true;
		}
	}
	return false;
}

uint8_t vesclog_precision(int precision) {
	return precision < 0 ? 6 : precision > VESCLOG_MAX_PRECISION ? VESCLOG_MAX_PRECISION : precision;
}

// Full product using 32-bit limbs, including on the RV32 and Xtensa targets.
static uint64_t multiply_wide(uint64_t ua, uint64_t ub, uint64_t *high) {
	uint32_t a0 = (uint32_t)ua, a1 = (uint32_t)(ua >> 32);
	uint32_t b0 = (uint32_t)ub, b1 = (uint32_t)(ub >> 32);
	uint64_t p00 = (uint64_t)a0 * b0;
	uint64_t p01 = (uint64_t)a0 * b1;
	uint64_t p10 = (uint64_t)a1 * b0;
	uint64_t p11 = (uint64_t)a1 * b1;
	uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
	*high = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
	return (mid << 32) | (uint32_t)p00;
}

// Convert the actual binary64 value to fixed decimals with a single rounding.
// Multiplying by 10^D in floating point first can turn 2.675 into an exact
// half at D=2 and yield 2.68 where printf would have written 2.67.
// The 53-bit mantissa times 5^18 needs at most 95 bits. The other factor,
// 2^D, is accounted for by the shift. D <= 4 needs only one 64-bit word.
bool vesclog_scale(double x, int precision, int64_t *value) {
	static const uint64_t pow5[] = {
		1, 5, 25, 125, 625, 3125, 15625, 78125, 390625, 1953125, 9765625,
		48828125, 244140625, 1220703125, 6103515625, 30517578125,
		152587890625, 762939453125, 3814697265625
	};
	uint64_t bits;
	memcpy(&bits, &x, sizeof(bits));
	int exponent = (bits >> 52) & 0x7ff;
	if (exponent == 0x7ff) {
		return false;
	}
	int p = vesclog_precision(precision);
	int shift = 1023 + 52 - exponent - p;
	if (shift > 95) {
		*value = 0;
		return true;
	}
	uint64_t m = (bits & ((UINT64_C(1) << 52) - 1)) | (UINT64_C(1) << 52);
	uint64_t hi = 0;
	uint64_t lo = p <= 4 ? m * (uint32_t)pow5[p] : multiply_wide(m, pow5[p], &hi);
	uint64_t mag;
	if (shift <= 0) {
		if (shift <= -63 || hi || lo > ((uint64_t)INT64_MAX >> -shift)) {
			goto saturated;
		}
		mag = lo << -shift;
	} else {
		bool sticky = false;
		if (shift > 64) {
			sticky = lo != 0;
			lo = hi;
			hi = 0;
			shift -= 64;
		}
		if (hi >> (shift - 1)) {
			goto saturated;
		}
		mag = shift == 64 ? hi : (hi << (64 - shift)) | (lo >> shift);
		uint64_t half = UINT64_C(1) << (shift - 1);
		if ((lo & half) && (sticky || (lo & (half - 1)) || (mag & 1))) {
			if (++mag > INT64_MAX) {
				goto saturated;
			}
		}
	}
	*value = bits >> 63 ? -(int64_t)mag : (int64_t)mag;
	return true;

saturated:
	*value = bits >> 63 ? INT64_MIN : INT64_MAX;
	return true;
}

static const char *const aliases[] = {
	NULL,
	"trip_vesc_abs\0tacho_abs_meters\0",
	"trip_vesc\0tacho_meters\0",
	"cnt_wh\0watt_hours_setup\0watt_hours_used\0wh_used\0watt hours\0esc watt hours\0*watt hours\0",
	"cnt_wh_chg\0watt_hours_charged_setup\0watt_hours_charged\0wh_charged\0wh chg\0",
	"cnt_ah\0amp_hours_setup\0amp_hours_used\0ah_used\0amp hours\0esc amp hours\0*amp hours\0",
	"cnt_ah_chg\0amp_hours_charged_setup\0amp_hours_charged\0ah_charged\0ah chg\0",
	"speed_meters_per_sec\0kmh_vesc\0gnss_h_vel\0gnss_gvel\0speed vesc\0speed\0",
	"gnss_lat\0lat\0latitude\0",
	"gnss_lon\0lon\0lng\0longitude\0"
};

static bool matches(const char *s, const char *id, bool key) {
	if (*id != '*') {
		return !strcasecmp(s, id);
	}
	size_t len = strlen(s);
	size_t suffix = strlen(++id);
	if (!key || len < suffix || strcasecmp(s + len - suffix, id)) {
		return false;
	}
	for (; *s; ++s) {
		if (!strncasecmp(s, "chg", 3) || !strncasecmp(s, "charged", 7)) {
			return false;
		}
	}
	return true;
}

void vesclog_assign_roles(vesclog_column_t *cols, unsigned ncols) {
	uint16_t taken = 0;
	for (unsigned c = 0; c < ncols; ++c) {
		cols[c].role = VESCLOG_NONE;
	}
	for (unsigned pass = 0; pass < 2; ++pass) {
		for (unsigned r = VESCLOG_DIST_ABS; r <= VESCLOG_LON; ++r) {
			const char *id = aliases[r];
			while (*id && !(taken & (1u << r))) {
				for (unsigned c = 0; c < ncols; ++c) {
					const char *s = pass ? cols[c].name : cols[c].key;
					if (!cols[c].role && matches(s, id, !pass)) {
						cols[c].role = r;
						taken |= 1u << r;
						break;
					}
				}
				id += strlen(id) + 1;
			}
		}
	}
}

void vesclog_accum_init(vesclog_accum_t *a, const vesclog_column_t *cols, unsigned ncols) {
	memset(a, 0, sizeof(*a));
	memset(a->col, 255, sizeof(a->col));
	for (unsigned c = 0; c < ncols; ++c) {
		unsigned r = cols[c].role;
		if (!r) {
			continue;
		}
		const char *unit = cols[c].unit;
		double factor = 1;
		if (r == VESCLOG_DIST || r == VESCLOG_DIST_ABS) {
			factor = !strcasecmp(unit, "km") ? 1000 : !strcasecmp(unit, "mi") ? 1609.344 : 1;
		} else if (r == VESCLOG_SPEED) {
			if (!strcasecmp(unit, "km/h") || !strcasecmp(unit, "kmh") || !strcasecmp(unit, "kph")) {
				factor = 1 / 3.6;
			} else if (!strcasecmp(unit, "mph")) {
				factor = 0.44704;
			}
		}
		double power = 1;
		for (unsigned p = 0; p < cols[c].precision; ++p) {
			power *= 10;
		}
		a->col[r - 1] = c;
		a->scale[r - 1] = factor / power;
		a->active = 1;
	}
}

static VESCLOG_COLD void add_fix(vesclog_accum_t *a, double lat, double lon) {
	if ((lat == 0 && lon == 0) || fabs(lat) > 90 || fabs(lon) > 180) {
		return;
	}
	if (a->seen & (1u << VESCLOG_LAT)) {
		// Local tangent plane. Only steps below 100 m contribute.
		const double rad = 0.017453292519943295;
		const double m_per_deg = 6371000 * rad;
		double dy = lat - a->lat;
		double dlon = fabs(lon - a->lon);
		if (dlon > 180) {
			dlon = 360 - dlon;
		}
		// Subtract in double before converting to float. Use the complementary
		// angle to keep precision near the poles without linking double libm.
		double colat = 90.0 - fabs((lat + a->lat) * 0.5);
		float dx = dlon ? dlon * sinf(colat * rad) : 0;
		float step = sqrtf(dx * dx + (float)(dy * dy)) * m_per_deg;
		if (step < 100.0f) {
			a->path += step;
		}
	}
	a->lat = lat;
	a->lon = lon;
	a->seen |= 1u << VESCLOG_LAT;
}

void vesclog_accum_row(vesclog_accum_t *a, const int64_t *values, const uint8_t *present, uint32_t t_ms) {
	if (!a->rows++) {
		a->first_ms = t_ms;
	}
	a->elapsed_ms = t_ms - a->first_ms;
	if (!a->active) {
		return;
	}
	for (unsigned r = VESCLOG_DIST_ABS; r <= VESCLOG_SPEED; ++r) {
		unsigned c = a->col[r - 1];
		if (c == 255 || !present_at(present, c)) {
			continue;
		}
		int64_t v = values[c];
		unsigned bit = 1u << r;
		if (!(a->seen & bit)) {
			if (r < VESCLOG_SPEED) {
				a->first[r - 1] = v;
			}
			a->seen |= bit;
		}
		if (r != VESCLOG_SPEED || magnitude(v) > magnitude(a->last[r - 1])) {
			a->last[r - 1] = v;
		}
	}
	unsigned lat = a->col[VESCLOG_LAT - 1], lon = a->col[VESCLOG_LON - 1];
	if (lat != 255 && lon != 255 && present_at(present, lat) && present_at(present, lon)) {
		add_fix(a, values[lat] * a->scale[VESCLOG_LAT - 1], values[lon] * a->scale[VESCLOG_LON - 1]);
	}
}

static float difference(const vesclog_accum_t *a, unsigned r) {
	int64_t x = a->last[r - 1], y = a->first[r - 1];
	double delta = x >= y ? (double)((uint64_t)x - y) : -(double)((uint64_t)y - x);
	return (float)(delta * a->scale[r - 1]);
}

void vesclog_accum_summary(const vesclog_accum_t *a, vesclog_summary_t *s) {
	s->rows = a->rows;
	s->elapsed_ms = a->elapsed_ms;
	s->valid = (a->seen >> 2) | ((a->seen >> 1) & 1);
	s->dist_m = (a->seen & (1u << VESCLOG_DIST_ABS)) ?
			fabsf(difference(a, VESCLOG_DIST_ABS)) : difference(a, VESCLOG_DIST);
	s->wh = difference(a, VESCLOG_WH);
	s->wh_chg = difference(a, VESCLOG_WH_CHG);
	s->ah = difference(a, VESCLOG_AH);
	s->ah_chg = difference(a, VESCLOG_AH_CHG);
	s->speed_max = (float)(magnitude(a->last[VESCLOG_SPEED - 1]) * a->scale[VESCLOG_SPEED - 1]);
	s->gnss_dist_m = (float)a->path;
}

void vesclog_summary_write(uint8_t *dst, const vesclog_summary_t *s) {
	put16(dst, 1);
	put16(dst + 2, s->valid);
	put32(dst + 4, s->rows);
	put32(dst + 8, s->elapsed_ms);
	const float fields[] = {s->dist_m, s->wh, s->wh_chg, s->ah, s->ah_chg, s->speed_max, s->gnss_dist_m};
	for (unsigned i = 0; i < 7; ++i) {
		uint32_t bits;
		memcpy(&bits, &fields[i], 4);
		put32(dst + 12 + i * 4, bits);
	}
}

bool vesclog_summary_read(vesclog_summary_t *s, const uint8_t *data, size_t len) {
	if (len < VESCLOG_SUMMARY_SIZE || !data[0]) {
		return false;
	}
	s->valid = get16(data + 2);
	s->rows = get32(data + 4);
	s->elapsed_ms = get32(data + 8);
	float *fields[] = {&s->dist_m, &s->wh, &s->wh_chg, &s->ah, &s->ah_chg, &s->speed_max, &s->gnss_dist_m};
	for (unsigned i = 0; i < 7; ++i) {
		uint32_t bits = get32(data + 12 + i * 4);
		memcpy(fields[i], &bits, 4);
	}
	return true;
}

static size_t column_record(uint8_t *p, const vesclog_column_t *col) {
	const char *str[] = {col->key, col->name, col->unit};
	if (col->precision > VESCLOG_MAX_PRECISION) {
		return 0;
	}
	p[0] = col->precision;
	p[1] = col->is_relative | (col->is_timestamp << 1);
	p[2] = col->role;
	uint8_t *q = p + 3;
	for (unsigned j = 0; j < 3; j++) {
		size_t size = strlen(str[j]) + 1;
		if (size > 64) {
			return 0;
		}
		memcpy(q, str[j], size);
		q += size;
	}
	return q - p;
}

size_t vesclog_header(uint8_t *dst, const vesclog_header_t *h, const vesclog_column_t *cols) {
	uint8_t record[3 + 3 * 64];
	size_t len = 24;
	for (unsigned i = 0; i < h->ncols; ++i) {
		size_t size = column_record(dst ? dst + len : record, &cols[i]);
		if (!size) {
			return 0;
		}
		len += size;
	}
	if (dst) {
		memcpy(dst, "VLOG\1", 5);
		dst[5] = h->flags;
		put16(dst + 6, len + 2);
		put16(dst + 8, h->ncols);
		dst[10] = h->pat_max;
		dst[11] = 0;
		put32(dst + 12, h->rate_mhz);
		put32(dst + 16, h->start_unix_s);
		put32(dst + 20, h->start_ms_today);
		put16(dst + len, vesclog_crc16(dst, len));
	}
	return len + 2;
}

size_t vesclog_parse_header(const uint8_t *data, size_t len, vesclog_header_t *h, vesclog_column_t *cols) {
	if (len < 26 || memcmp(data, "VLOG\1", 5)) {
		return 0;
	}
	unsigned size = get16(data + 6);
	unsigned nc = get16(data + 8);
	if (size < 26 || size > len || !nc || nc > VESCLOG_MAX_COLS || !data[10] ||
			data[10] > VESCLOG_MAX_PATTERNS || vesclog_crc16(data, size - 2) != get16(data + size - 2)) {
		return 0;
	}
	const uint8_t *p = data + 24, *end = data + size - 2;
	for (unsigned i = 0; i < nc; ++i) {
		if (end - p < 3 || p[0] > VESCLOG_MAX_PRECISION) {
			return 0;
		}
		vesclog_column_t col = {.precision = p[0], .role = p[2],
				.is_relative = p[1] & 1, .is_timestamp = p[1] & 2};
		p += 3;
		const char **str[] = {&col.key, &col.name, &col.unit};
		for (unsigned j = 0; j < 3; ++j) {
			*str[j] = (const char *)p;
			const uint8_t *nul = memchr(p, 0, end - p);
			if (!nul || nul - p > 63) {
				return 0;
			}
			p = nul + 1;
		}
		if (cols) {
			cols[i] = col;
		}
	}
	h->ncols = nc;
	h->pat_max = data[10];
	h->flags = data[5];
	h->rate_mhz = get32(data + 12);
	h->start_unix_s = get32(data + 16);
	h->start_ms_today = get32(data + 20);
	return size;
}
