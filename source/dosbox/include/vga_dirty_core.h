/*
 *  Copyright (C) 2026  Baptiste Mazin (https://github.com/Etsitpab)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#pragma once
#include <stdint.h>
#include <string.h>

#define VDIRTY_PAGE_SHIFT  12
#define VDIRTY_MAX_PAGES   2048
#define VDIRTY_WORDS       (VDIRTY_MAX_PAGES / 32)

struct VDirtyCore {
	uint32_t cur[VDIRTY_WORDS];
	uint32_t prev[VDIRTY_WORDS];
	uint32_t pages;
};

static inline void vdirty_init(struct VDirtyCore *d, uint32_t vmem_bytes) {
	memset(d, 0, sizeof *d);
	uint32_t p = vmem_bytes >> VDIRTY_PAGE_SHIFT;
	d->pages = p > VDIRTY_MAX_PAGES ? VDIRTY_MAX_PAGES : p;
}

static inline void vdirty_all(struct VDirtyCore *d) {
	memset(d->cur, 0xff, sizeof d->cur);
	memset(d->prev, 0xff, sizeof d->prev);
}

static inline int vdirty_page_is_dirty(const struct VDirtyCore *d, uint32_t page) {
	if (page >= d->pages) return 1;
	const uint32_t m = 1u << (page & 31);
	return ((d->cur[page >> 5] | d->prev[page >> 5]) & m) != 0;
}

static inline void vdirty_mark(struct VDirtyCore *d, uint32_t off, uint32_t len) {
	if (!len) return;
	uint32_t p0 = off >> VDIRTY_PAGE_SHIFT;
	uint32_t p1 = (off + len - 1) >> VDIRTY_PAGE_SHIFT;
	if (p1 < p0) p1 = d->pages - 1;
	for (uint32_t p = p0; p <= p1 && p < d->pages; p++)
		d->cur[p >> 5] |= 1u << (p & 31);
}

static inline int vdirty_cur_clean(const struct VDirtyCore *d, uint32_t off) {
	const uint32_t p = off >> VDIRTY_PAGE_SHIFT;
	if (p >= d->pages) return 0;
	return !(d->cur[p >> 5] & (1u << (p & 31)));
}

static inline int vdirty_line_clean(const struct VDirtyCore *d, uint32_t start, uint32_t len) {
	if (!len) return 0;
	const uint32_t end = start + len - 1;
	if (end < start) return 0;
	for (uint32_t p = start >> VDIRTY_PAGE_SHIFT; p <= (end >> VDIRTY_PAGE_SHIFT); p++)
		if (vdirty_page_is_dirty(d, p)) return 0;
	return 1;
}

static inline void vdirty_frame_end(struct VDirtyCore *d) {
	memcpy(d->prev, d->cur, sizeof d->prev);
	memset(d->cur, 0, sizeof d->cur);
}

static inline uint32_t vdirty_chain4_off(uint32_t addr) {
	return ((addr & ~3u) << 2) + (addr & 3u);
}
static inline void vdirty_mark_chain4(struct VDirtyCore *d, uint32_t addr, uint32_t size) {
	vdirty_mark(d, (addr & ~3u) << 2, 4);
	if (size > 1) vdirty_mark(d, ((addr + size - 1) & ~3u) << 2, 4);
}
