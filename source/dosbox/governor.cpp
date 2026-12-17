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

#include "dosbox.h"
#include "governor.h"

#if defined(__WIIU__) || defined(HW_RVL)
#if defined(__WIIU__)
#include <coreinit/thread.h>
#include "fio_worker.h"
#endif
#include "cpu.h"
#include "setup.h"
#include "control.h"
#include "governor_v3.h"

#define GOV_CHECK_US 300
#define GOV_FIRST_US 250
#define GOV_FLOOR_US 100
#define GOV_HARD_MAX 2000000

extern bool ticksLocked;

int gov_on = 0;
Bit32u gov_next_check = 0;
volatile Bit32u gov_halts = 0;
Bit64u gov_io_ticks = 0;
Bit64u gov_core_ticks = 0;
Bit64u gov_core_in = 0;
int gov_in_core = 0;

static struct {
	struct GovV3 g;
	Bit64u dl;
	Bit64u ms_w0, ms_io0;
	Bit64s ms_free0;
	Bit32s set_max;
	int first;
	double tpus;
	Bit32u chk_tb;
	Bit32u halts0;
	double bound_us;
	double exec_acc, done_mark;
	double lag_ms0;
} v3;

static inline double v3_us(Bit64s ticks) { return (double)ticks / v3.tpus; }
static inline Bit64u v3_ticks(double us) { return (Bit64u)OSMicrosecondsToTicks((Bit64u)us); }
static inline Bit32s v3_cap(void) { return CPU_CycleLimit > 0 ? CPU_CycleLimit : (Bit32s)GOV_HARD_MAX; }
static inline bool v3_takes(void) { return CPU_CycleAutoAdjust && !CPU_SkipCycleAutoAdjust && !ticksLocked; }
static inline Bit64s v3_free_total(void) { return CPU_IODelayBanked + CPU_IODelayRemoved; }

static void v3_ms_begin(Bit64u now) {
	v3.ms_w0 = now;
	v3.halts0 = gov_halts;
	v3.ms_io0 = gov_io_ticks;
	v3.ms_free0 = v3_free_total();
	gov_core_ticks = 0;
	v3.first = 1;
	v3.exec_acc = 0;
	v3.done_mark = 0;
	v3.set_max = CPU_CycleMax;
	Bit32u t;
	__asm__ __volatile__("mftb %0" : "=r"(t));
	gov_next_check = t + v3.chk_tb;
}

static void v3_restart(Bit64u now) {
	gov_v3_reset(&v3.g);
	Section_prop *mixer = control ? static_cast<Section_prop *>(control->GetSection("mixer")) : 0;
	const int prebuffer = mixer ? mixer->Get_int("prebuffer") : 20;
	v3.bound_us = (double)prebuffer * 500.0;
	if (v3.tpus <= 0) {
		v3.tpus = (double)OSMicrosecondsToTicks(1000000) / 1e6;
		v3.chk_tb = (Bit32u)OSMicrosecondsToTicks(GOV_CHECK_US);
	}
	v3.lag_ms0 = 0;
	v3.dl = now + OSMicrosecondsToTicks(1000);
}

static void v3_park_until(Bit64u t) {
	const Bit64u t0 = (Bit64u)OSGetSystemTime();
	if ((Bit64s)(t - t0) <= 0) return;
	OSSleepTicks((OSTime)(t - t0));
}

bool GOV_MsBoundary(void) {
	if (!v3_takes()) {
		if (gov_on) {
			CPU_IODelayBanked += CPU_IODelayRemoved;
			CPU_IODelayRemoved = 0;
		}
		gov_on = 0;
		return false;
	}
	Bit64u now = (Bit64u)OSGetSystemTime();
	if (!gov_on || CPU_CycleMax != v3.set_max) {
		v3_restart(now);
		gov_on = 1;
	} else {
		Bit64s freec = v3_free_total() - v3.ms_free0;
		if (freec < 0) freec = 0;
		const double d_end = (double)CPU_CycleMax - (double)CPU_CycleLeft - (double)CPU_Cycles;
		const double executed = v3.exec_acc + (d_end - v3.done_mark) - (double)freec;
		const double core_us = v3_us((Bit64s)gov_core_ticks);
		const double wall_us = v3_us((Bit64s)(now - v3.ms_w0));
		const double io_us = v3_us((Bit64s)(gov_io_ticks - v3.ms_io0));
		if (gov_v3_interval_ok(core_us, wall_us, 0.0))
			gov_v3_ms_end(&v3.g, executed, core_us, wall_us - core_us - io_us);
		double lag = v3_us((Bit64s)(now - v3.dl));
		const double drop = gov_v3_drop_us(lag);
		if (drop > 0) {
			v3.dl += v3_ticks(drop);
			lag -= drop;
		}
		if (lag < 0) {
			const int idle = gov_halts != v3.halts0;
			const double pl = gov_v3_park_lag(&v3.g, lag, idle, v3.bound_us);
			if (pl > lag) {
#if defined(__WIIU__)
				if (idle && FIOW_BiosWaitActive()) {
					if (v3_us((Bit64s)((Bit64u)OSGetSystemTime() - v3.dl)) < -v3.bound_us)
						v3_park_until(v3.dl - v3_ticks(v3.bound_us));
					FIOW_WaitWake(v3.dl);
				} else
#endif
				v3_park_until(pl < 0 ? v3.dl - v3_ticks(-pl) : v3.dl);
				now = (Bit64u)OSGetSystemTime();
				lag = v3_us((Bit64s)(now - v3.dl));
			}
		}
		v3.dl += OSMicrosecondsToTicks(1000);
		v3.lag_ms0 = lag;
		const Bit32s grant = gov_v3_ms_grant(&v3.g, lag, v3.bound_us, GOV_FLOOR_US, CPU_CYCLES_LOWER_LIMIT, v3_cap());
		if (grant > 0) CPU_CycleMax = grant;
	}
	v3_ms_begin(now);
	return true;
}

void GOV_CheckSlow(Bit32u tb) {
	gov_next_check = tb + v3.chk_tb;
	if (CPU_CycleMax != v3.set_max) return;
	const Bit64s rem = (Bit64s)CPU_CycleLeft + (Bit64s)CPU_Cycles;
	const Bit64s done = (Bit64s)CPU_CycleMax - rem;
	if (rem <= 0 || done < 0) return;
	const Bit64u now = (Bit64u)OSGetSystemTime();
	const double core_us = v3_us((Bit64s)(gov_core_ticks + (gov_in_core ? now - gov_core_in : 0)));
	Bit64s freec = v3_free_total() - v3.ms_free0;
	const double in_wall = v3_us((Bit64s)(now - v3.ms_w0));
	const double real_done = v3.exec_acc + ((double)done - v3.done_mark);
	const double rate = gov_v3_interval_ok(core_us, in_wall, 0.0)
		? gov_v3_rate(gov_v3_exec_so_far(real_done, (double)(freec > 0 ? freec : 0)), core_us) : 0.0;
	const double now_us = v3_us((Bit64s)(now - v3.dl));
	const Bit32s cap = v3_cap();
	const double o_left = gov_v3_o_left(&v3.g, (double)rem, (double)CPU_CycleMax);
	int braked = 0;
	const int64_t want = gov_v3_check(&v3.g, now_us, rem, rate, o_left, v3.bound_us, v3.lag_ms0, &braked);
	if (want < 0) return;
	const struct GovRefit r = gov_refit(CPU_CycleMax, CPU_CycleLeft, CPU_Cycles, want,
	                                    gov_v3_floor(&v3.g, GOV_FLOOR_US, CPU_CYCLES_LOWER_LIMIT, cap), cap);
	if (!r.changed) return;
	v3.exec_acc += (double)done - v3.done_mark;
	v3.done_mark = (double)r.cycle_max - (double)r.cycle_left - (double)r.cycles;
	CPU_CycleMax = r.cycle_max;
	CPU_CycleLeft = r.cycle_left;
	CPU_Cycles = r.cycles;
	v3.set_max = r.cycle_max;
}

void GOV_FirstSlice(void) {
	if (!v3.first) return;
	v3.first = 0;
	if (!v3.g.have_k || v3.g.k_mem <= 0) return;
	const Bits q = (Bits)(GOV_FIRST_US / v3.g.k_mem);
	if (q > 0 && CPU_Cycles > q) CPU_Cycles = q;
}
#endif
