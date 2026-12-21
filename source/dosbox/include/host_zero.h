/*
 *  Copyright (C) 2002-2019  The DOSBox Team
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

#ifndef DOSBOX_HOST_ZERO_H
#define DOSBOX_HOST_ZERO_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* memset of a large uncached buffer reads every cache line before writing it;
 * dcbz claims the whole 32-byte lines without the read */
static inline void host_zero(void *p, size_t n) {
#if defined(__WIIU__) || defined(HW_RVL)
	uint8_t *b = (uint8_t *)p;
	uint8_t *e = b + n;
	uint8_t *a = (uint8_t *)(((uintptr_t)b + 31) & ~(uintptr_t)31);
	uint8_t *z = (uint8_t *)((uintptr_t)e & ~(uintptr_t)31);
	if (a >= z) { memset(p, 0, n); return; }
	memset(b, 0, (size_t)(a - b));
	for (uint8_t *l = a; l < z; l += 32)
		__asm__ volatile ("dcbz 0,%0" : : "r"(l) : "memory");
	memset(z, 0, (size_t)(e - z));
#else
	memset(p, 0, n);
#endif
}

static inline void host_fill(void *p, uint8_t v, size_t n) {
#if defined(__WIIU__) || defined(HW_RVL)
	uint8_t *b = (uint8_t *)p;
	uint8_t *e = b + n;
	uint8_t *a = (uint8_t *)(((uintptr_t)b + 31) & ~(uintptr_t)31);
	uint8_t *z = (uint8_t *)((uintptr_t)e & ~(uintptr_t)31);
	if (a >= z) { memset(p, v, n); return; }
	memset(b, v, (size_t)(a - b));
	const uint32_t w = 0x01010101u * v;
	for (uint8_t *l = a; l < z; l += 32) {
		__asm__ volatile ("dcbz 0,%0" : : "r"(l) : "memory");
		uint32_t *q = (uint32_t *)l;
		q[0] = w; q[1] = w; q[2] = w; q[3] = w; q[4] = w; q[5] = w; q[6] = w; q[7] = w;
	}
	memset(z, v, (size_t)(e - z));
#else
	memset(p, v, n);
#endif
}

#endif
