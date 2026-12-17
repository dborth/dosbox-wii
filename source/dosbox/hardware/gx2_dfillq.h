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

#define DGPUFILL_MAX 8
typedef struct {
	unsigned n;
	struct {
		float x0, y0, x1, y1;
		float d;
	} f[DGPUFILL_MAX];
} Gx2DFillQ;

static inline unsigned dfq_on_scene_resize(Gx2DFillQ *q) {
	unsigned n = q->n;
	q->n = 0;
	return n;
}

static inline void dfq_zero_d24(uint8_t *img, unsigned surfW,
                                float x0, float y0, float x1, float y1,
                                unsigned *ty0o, unsigned *ty1o) {
	const unsigned tilesX = surfW / 8;
	const unsigned ix0 = (unsigned)x0, iy0 = (unsigned)y0;
	const unsigned ix1 = (unsigned)x1, iy1 = (unsigned)y1;
	const unsigned ty0 = iy0 / 8, ty1 = (iy1 + 7) / 8;
	for (unsigned ty = ty0; ty < ty1; ty++) {
		const unsigned tx0 = ix0 / 8, tx1 = (ix1 + 7) / 8;
		for (unsigned tx = tx0; tx < tx1; tx++) {
			uint8_t *tile = img + (size_t)(ty * tilesX + tx) * 256;
			const unsigned lx0 = (tx * 8 > ix0) ? 0 : ix0 - tx * 8;
			const unsigned ly0 = (ty * 8 > iy0) ? 0 : iy0 - ty * 8;
			const unsigned lx1 = (tx * 8 + 8 <= ix1) ? 8 : ix1 - tx * 8;
			const unsigned ly1 = (ty * 8 + 8 <= iy1) ? 8 : iy1 - ty * 8;
			for (unsigned ly = ly0; ly < ly1; ly++)
				for (unsigned lx = lx0; lx < lx1; lx++)
					memset(tile + 64 + (ly * 8 + lx) * 3, 0, 3);
		}
	}
	*ty0o = ty0;
	*ty1o = ty1;
}
