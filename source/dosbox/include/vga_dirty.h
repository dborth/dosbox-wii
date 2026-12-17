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

#ifndef DOSBOX_VGA_DIRTY_H
#define DOSBOX_VGA_DIRTY_H
#if defined(__WIIU__)
#include "vga_dirty_core.h"

extern struct VDirtyCore vga_dirty;
extern bool vga_dirty_track;

static inline void VGA_DirtyMark(Bit32u off, Bit32u len) {
	if (vga_dirty_track) vdirty_mark(&vga_dirty, off, len);
}
void VGA_DirtyUpdateTracking(void);
void VGA_DirtyRearm(void);
void VGA_DirtyCursorTouch(void);
void VGA_DirtyFullFrame(void);
#endif
#endif
