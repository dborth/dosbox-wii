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

#ifndef VOODOO_GX2_CACHE_H
#define VOODOO_GX2_CACHE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    GX2_LUT_NONE = 0,
    GX2_LUT_PALETTE,
    GX2_LUT_PALETTEA,
    GX2_LUT_NCC0,
    GX2_LUT_NCC1
};

static inline int gx2_lookup_lutkind(const void *lookup,
                                     const void *palette,
                                     const void *palettea,
                                     const void *ncc0texel,
                                     const void *ncc1texel)
{
    if (lookup == palette)   return GX2_LUT_PALETTE;
    if (lookup == palettea)  return GX2_LUT_PALETTEA;
    if (lookup == ncc0texel) return GX2_LUT_NCC0;
    if (lookup == ncc1texel) return GX2_LUT_NCC1;
    return GX2_LUT_NONE;
}

static inline uint64_t gx2_lut_hash_n(const uint32_t *table, unsigned n)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (unsigned i = 0; i < n; i++) {
        h ^= table[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}
static inline uint64_t gx2_lut_hash(const uint32_t *table)
{
    return gx2_lut_hash_n(table, 256);
}

static inline bool gx2_slot_paldep_ok(int lutKind, uint64_t slotPalHash,
                                      uint64_t curPalHash)
{
    return lutKind == GX2_LUT_NONE || slotPalHash == curPalHash;
}

static inline bool gx2_tex_pagestale(const uint32_t *pageEpoch,
                                     uint32_t base, uint32_t end,
                                     uint32_t slotDirtySeq,
                                     uint32_t maxPage)
{
    if (end <= base) return false;
    uint32_t p0 = base >> 12, p1 = (end - 1) >> 12;
    if (p0 > maxPage) p0 = maxPage;
    if (p1 > maxPage) p1 = maxPage;
    for (uint32_t p = p0; p <= p1; p++)
        if (pageEpoch[p] > slotDirtySeq) return true;
    return false;
}

#ifdef __cplusplus
}
#endif

#endif
