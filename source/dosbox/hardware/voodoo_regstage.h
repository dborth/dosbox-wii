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

#ifndef VOODOO_REGSTAGE_H
#define VOODOO_REGSTAGE_H

#include <stdbool.h>
#include <stdint.h>

#define VOODOO_REGSTAGE_NCC_IQ_LO 0xcd

static inline bool voodoo_regstage_cell(uint32_t c)
{
	const unsigned r = c & 0xff;
	return (r >= 0x02 && r <= 0x1f) || (r >= 0x22 && r <= 0x3f) ||
	       (r >= 0x98 && r <= 0xa7) || (r >= 0xc9 && r <= 0xe0);
}

static inline bool voodoo_regstage_storable(uint32_t c, uint32_t val)
{
	if ((val & 0x80000000u) && (c & 0xff) >= VOODOO_REGSTAGE_NCC_IQ_LO)
		return false;
	return voodoo_regstage_cell(c);
}

#endif
