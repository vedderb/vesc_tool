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

size_t vesclog_read_block(const uint8_t *p, size_t len, vesclog_block_t *b, uint64_t *budget) {
	if (len < 9 || p[0] != 0xa7 || p[1] != 0x5e || p[2] < VESCLOG_KEY || p[2] > VESCLOG_END) {
		return 0;
	}
	unsigned size = get16(p + 3);
	unsigned rows = get16(p + 5);
	if (size + 9 > len || (p[2] == VESCLOG_END) != !rows || rows > size * 8) {
		return 0;
	}
	// A few large overlapping candidates must leave room to verify the
	// shorter, valid blocks that follow. A terminal END has at most two
	// 10-byte varints, a length byte and 255 bytes of summary.
	if (p[2] == VESCLOG_END && size > 276) {
		return 0;
	}
	if (size + 5 <= *budget / 2) {
		*budget -= size + 5;
	} else if (p[2] != VESCLOG_END || size + 9 != len) {
		return 0;
	}
	if (vesclog_crc16(p + 2, size + 5) != get16(p + 7 + size)) {
		return 0;
	}
	b->type = p[2];
	b->rows = rows;
	b->payload = p + 7;
	b->end = b->payload + size;
	return size + 9;
}

const uint8_t *vesclog_checkpoint(const vesclog_block_t *b, vesclog_scan_t *out) {
	const uint8_t *p = b->payload;
	uint64_t index, time;
	if (!vesclog_get_uint(&p, b->end, &index) || !vesclog_get_uint(&p, b->end, &time) || p == b->end) {
		return NULL;
	}
	unsigned len = *p++;
	if ((size_t)(b->end - p) < len || (b->type == VESCLOG_END && p + len != b->end)) {
		return NULL;
	}
	out->row_index = index;
	out->clean = b->type == VESCLOG_END;
	out->has_summary = vesclog_summary_read(&out->summary, p, len);
	if (!out->has_summary) {
		memset(&out->summary, 0, sizeof(out->summary));
	}
	return p + len;
}

bool vesclog_scan(const uint8_t *tail, size_t len, vesclog_scan_t *result) {
	memset(result, 0, sizeof(*result));
	bool found = false;
	uint64_t budget = (uint64_t)len * 4;
	while (len >= 9) {
		vesclog_block_t b;
		uint64_t remaining = budget;
		size_t size = vesclog_read_block(tail, len, &b, &remaining);
		if (size && b.type != VESCLOG_DELTA) {
			if (vesclog_checkpoint(&b, result)) {
				found = true;
				if (result->clean) {
					break;
				}
			} else {
				size = 0;
			}
		}
		if (!size) {
			budget = remaining + 4;
		}
		size_t skip = size ? size : 1;
		tail += skip;
		len -= skip;
	}
	return found;
}

void vesclog_info(uint8_t *dst, uint32_t start_unix_s, const vesclog_scan_t *result) {
	dst[0] = 1;
	dst[1] = result->clean;
	put32(dst + 2, start_unix_s);
	if (result->has_summary) {
		vesclog_summary_write(dst + 6, &result->summary);
	} else {
		memset(dst + 6, 0, VESCLOG_SUMMARY_SIZE);
	}
}
