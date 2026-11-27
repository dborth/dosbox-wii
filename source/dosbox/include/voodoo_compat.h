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

#ifndef DOSBOX_VOODOO_COMPAT_H
#define DOSBOX_VOODOO_COMPAT_H

#include "dosbox.h"

static inline bool GFX_LazyFullscreenRequested(void) { return false; }

static inline void CPU_Core_Dyn_X86_SaveDHFPUState(void) {}
static inline void CPU_Core_Dyn_X86_RestoreDHFPUState(void) {}

typedef int MEM_Callout_t;
#define MEM_Callout_t_none (-1)

#endif
