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

#ifndef VOODOO_LFBFILL_H
#define VOODOO_LFBFILL_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef struct {
    uint16_t *cs;        int csPitch;
    uint8_t  *csMask;    int csMaskPitch;
    uint8_t  *pmask, *dmask, *cmask;
    unsigned *npix, *cpix;
    unsigned  mstride;
} LFBS_FILL;

typedef struct {
    uint16_t *depth;     unsigned dPitch;
    uint8_t  *depthMask; unsigned dmStride;
} LFBS_DEPTHFILL;

#define LFBF_B2(n)  n, n+1, n+1, n+2
#define LFBF_B4(n)  LFBF_B2(n), LFBF_B2(n+1), LFBF_B2(n+1), LFBF_B2(n+2)
#define LFBF_B6(n)  LFBF_B4(n), LFBF_B4(n+1), LFBF_B4(n+1), LFBF_B4(n+2)
static const uint8_t lfbfill_pop8[256] = { LFBF_B6(0), LFBF_B6(1),
                                           LFBF_B6(1), LFBF_B6(2) };

static inline void lfbfill_16(uint16_t *d, uint16_t v, unsigned n) {
    if (!n) return;
    if ((uintptr_t)d & 2) { *d++ = v; n--; }
    uint64_t v64 = (uint64_t)v | ((uint64_t)v << 16) |
                   ((uint64_t)v << 32) | ((uint64_t)v << 48);
    while (n >= 4 && ((uintptr_t)d & 7)) {
        *(uint32_t *)d = (uint32_t)v64; d += 2; n -= 2;
    }
    while (n >= 4) { *(uint64_t *)d = v64; d += 4; n -= 4; }
    while (n--) *d++ = v;
}

static inline void lfbfill_and32(uint32_t *d, uint32_t m, unsigned n) {
    while (n && ((uintptr_t)d & 7)) {
        if (*d & ~m) *d &= m;
        d++; n--;
    }
    const uint64_t m64 = (uint64_t)m | ((uint64_t)m << 32);
    while (n >= 2) {
        uint64_t w;
        memcpy(&w, d, 8);
        if (w & ~m64) {
            w &= m64;
            memcpy(d, &w, 8);
        }
        d += 2; n -= 2;
    }
    if (n && (*d & ~m)) *d &= m;
}

static inline void lfbfill_zero8(uint8_t *d, unsigned n) {
    while (n && ((uintptr_t)d & 7)) {
        if (*d) *d = 0;
        d++; n--;
    }
    while (n >= 8) {
        uint64_t w;
        memcpy(&w, d, 8);
        if (w) memset(d, 0, 8);
        d += 8; n -= 8;
    }
    while (n--) { if (*d) *d = 0; d++; }
}

static inline void lfbfill_masks(uint8_t *pm, uint8_t *dm, uint8_t *cm,
                                 unsigned cl, unsigned cr,
                                 unsigned *npix, unsigned *cpix,
                                 bool targeted) {
    if (cr <= cl) return;
    const unsigned b0 = cl >> 3, b1 = (cr - 1) >> 3;
    uint8_t m0 = (uint8_t)(0xFFu << (cl & 7));
    const uint8_t m1 = (uint8_t)(0xFFu >> (7 - ((cr - 1) & 7)));
    unsigned np = *npix, cp = *cpix;
    for (unsigned b = b0; b <= b1; b++) {
        while (b > b0 && b + 8 <= b1) {
            uint64_t p8, d8, c8 = 0;
            memcpy(&p8, pm + b, 8);
            memcpy(&d8, dm + b, 8);
            if (cm) memcpy(&c8, cm + b, 8);
            if (p8 != ~0ull || d8 ||
                (cm && (targeted ? c8 != ~0ull : c8 != 0)))
                break;
            b += 8;
        }
        uint8_t m = (b == b0) ? m0 : (b == b1) ? m1 : 0xFFu;
        if (b == b0 && b == b1) m &= m1;
        const uint8_t pmb = pm[b], dmb = dm[b];
        const uint8_t cmb = cm ? cm[b] : 0;
        if ((pmb & m) == m && !(dmb & m) &&
            (!cm || (targeted ? (cmb & m) == m : !(cmb & m))))
            continue;
        np += lfbfill_pop8[(uint8_t)~pmb & m];
        pm[b] = (uint8_t)(pmb | m);
        dm[b] = (uint8_t)(dmb & ~m);
        if (cm) {
            if (targeted) {
                cp += lfbfill_pop8[(uint8_t)~cmb & m];
                cm[b] = (uint8_t)(cmb | m);
            } else {
                cp -= lfbfill_pop8[cmb & m];
                cm[b] = (uint8_t)(cmb & ~m);
            }
        }
    }
    *npix = np; *cpix = cp;
}

static inline void lfbfill_color_px(const LFBS_FILL *v,
                                    unsigned cl, unsigned ct,
                                    unsigned cr, unsigned cb,
                                    uint16_t cs16) {
    if (cr <= cl || cb <= ct) return;
    const unsigned n = cr - cl;
    for (unsigned y = ct; y < cb; y++) {
        if (v->cs)
            lfbfill_16(v->cs + (size_t)y * v->csPitch + cl, cs16, n);
        if (v->csMask)
            lfbfill_zero8(v->csMask + (size_t)y * v->csMaskPitch + cl, n);
    }
}

static inline void lfbfill_color_masks(const LFBS_FILL *v,
                                       unsigned cl, unsigned ct,
                                       unsigned cr, unsigned cb,
                                       bool targeted) {
    if (cr <= cl || cb <= ct || !v->pmask || !v->dmask) return;
    for (unsigned y = ct; y < cb; y++) {
        const size_t mo = (size_t)y * v->mstride;
        lfbfill_masks(v->pmask + mo, v->dmask + mo,
                      v->cmask ? v->cmask + mo : NULL,
                      cl, cr, v->npix, v->cpix, targeted);
    }
}

static inline void lfbfill_depth(const LFBS_DEPTHFILL *v,
                                 unsigned cl, unsigned ct,
                                 unsigned cr, unsigned cb,
                                 uint16_t cv) {
    if (cr <= cl || cb <= ct) return;
    const unsigned n = cr - cl;
    for (unsigned y = ct; y < cb; y++) {
        if (v->depth)
            lfbfill_16(v->depth + (size_t)y * v->dPitch + cl, cv, n);
        if (v->depthMask) {
            uint8_t *row = v->depthMask + (size_t)y * v->dmStride;
            const unsigned b0 = cl >> 3, b1 = (cr - 1) >> 3;
            const uint8_t m0 = (uint8_t)(0xFFu << (cl & 7));
            const uint8_t m1 = (uint8_t)(0xFFu >> (7 - ((cr - 1) & 7)));
            for (unsigned b = b0; b <= b1; b++) {
                uint8_t m = (b == b0) ? m0 : (b == b1) ? m1 : 0xFFu;
                if (b == b0 && b == b1) m &= m1;
                if (!(row[b] & m)) continue;
                row[b] &= (uint8_t)~m;
            }
        }
    }
}

#endif
