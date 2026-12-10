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

#include "dosbox.h"

extern Bit64s CPU_IODelayBanked;

#if defined(__WIIU__) || defined(HW_RVL)
#if defined(__WIIU__)
#include <coreinit/time.h>
bool FIOW_OnWorker(void);
#else
#include <ogc/lwp_watchdog.h>
#include <unistd.h>
typedef s64 OSTime;
static inline OSTime OSGetSystemTime(void) { return (OSTime)gettime(); }
#define OSMicrosecondsToTicks(us) microsecs_to_ticks(us)
static inline void OSSleepTicks(OSTime t) { usleep((useconds_t)ticks_to_microsecs(t)); }
#include "fio_worker.h"
#endif

extern int gov_on;
extern Bit32u gov_next_check;
extern volatile Bit32u gov_halts;
extern Bit64u gov_io_ticks;
extern Bit64u gov_core_ticks;
extern Bit64u gov_core_in;
extern int gov_in_core;

bool GOV_MsBoundary(void);
void GOV_CheckSlow(Bit32u tb);
void GOV_FirstSlice(void);

static inline void GOV_Check(void) {
	if (gov_on) {
		Bit32u t;
		__asm__ __volatile__("mftb %0" : "=r"(t));
		if ((Bit32s)(t - gov_next_check) >= 0) GOV_CheckSlow(t);
	}
}

static inline void GOV_CoreEnter(void) {
	if (gov_on) { gov_core_in = (Bit64u)OSGetSystemTime(); gov_in_core = 1; }
}

static inline void GOV_CoreLeave(void) {
	if (gov_in_core) { gov_core_ticks += (Bit64u)OSGetSystemTime() - gov_core_in; gov_in_core = 0; }
}

#define GOV_CHECK() GOV_Check()
#define GOV_FIRST_SLICE() do { if (gov_on) GOV_FirstSlice(); } while (0)
#define GOV_HALT() (gov_halts = gov_halts + 1)
struct GovIoScope {
	OSTime t0;
	GovIoScope() : t0(OSGetSystemTime()) {}
	~GovIoScope() { if (!FIOW_OnWorker()) gov_io_ticks += (Bit64u)(OSGetSystemTime() - t0); }
};
#define GOV_IO_SCOPE() GovIoScope gov_io_scope
#else
static inline bool GOV_MsBoundary(void) { return false; }
static inline void GOV_CoreEnter(void) {}
static inline void GOV_CoreLeave(void) {}
#define GOV_CHECK() ((void)0)
#define GOV_FIRST_SLICE() ((void)0)
#define GOV_HALT() ((void)0)
#define GOV_IO_SCOPE() ((void)0)
#endif
