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

#define GOV_V3_AX_MS      23.22
#define GOV_V3_MIN_CORE   50.0
#define GOV_V3_MIN_EXEC   2000.0
#define GOV_V3_MIN_CHECK_CORE 100.0
#define GOV_V3_DROP_US    100000.0
#define GOV_V3_BRAKE_SLACK_US 300.0

struct GovV3 {
	double k_mem, o_mem;
	int have_k, have_o;
	double pool_exec, pool_core;
	uint32_t pool_ms;
	uint32_t cold_ms;
};

static inline void gov_v3_reset(struct GovV3 *s) { memset(s, 0, sizeof *s); }

static inline void gov_v3_ms_end(struct GovV3 *s, double executed, double core_us, double ovh_us) {
	const double a = 1.0 / GOV_V3_AX_MS;
	if (ovh_us < 0) ovh_us = 0;
	if (!s->have_o) { s->o_mem = ovh_us; s->have_o = 1; }
	else s->o_mem += a * (ovh_us - s->o_mem);
	if (!s->have_k) s->cold_ms++;
	if (executed > 0 && core_us > 0) {
		s->pool_exec += executed;
		s->pool_core += core_us;
		s->pool_ms++;
	}
	if (s->pool_exec >= GOV_V3_MIN_EXEC && s->pool_core >= GOV_V3_MIN_CORE) {
		const double k = s->pool_core / s->pool_exec;
		if (!s->have_k) { s->k_mem = k; s->have_k = 1; }
		else {
			double n = s->pool_exec * s->k_mem / 1000.0;
			if (n > (double)s->pool_ms) n = (double)s->pool_ms;
			double keep = 1.0;
			while (n >= 1.0 && keep > 1e-6) { keep *= 1.0 - a; n -= 1.0; }
			keep *= 1.0 - a * n;
			s->k_mem += (1.0 - keep) * (k - s->k_mem);
		}
		s->pool_exec = s->pool_core = 0.0;
		s->pool_ms = 0;
	}
}

static inline int32_t gov_v3_floor(const struct GovV3 *s, double floor_us, int32_t lower, int32_t cap) {
	double f = (double)lower;
	if (s->have_k && s->k_mem > 0 && floor_us > 0 && floor_us / s->k_mem > f) f = floor_us / s->k_mem;
	if (f > (double)cap) f = (double)cap;
	return (int32_t)f;
}

static inline int32_t gov_v3_clamp(double g, int32_t lower, int32_t cap) {
	if (g > (double)cap) g = (double)cap;
	if (g < (double)lower) g = (double)lower;
	return (int32_t)g;
}

static inline double gov_v3_shed(double lag_us, double bound_us) {
	if (lag_us >= 0) return lag_us;
	return lag_us < -bound_us ? lag_us + bound_us : 0.0;
}

static inline double gov_v3_plan_end(double lag_us, double bound_us) { return lag_us - gov_v3_shed(lag_us, bound_us); }

static inline int32_t gov_v3_ms_grant(const struct GovV3 *s, double lag_us, double bound_us, double floor_us,
                                      int32_t lower, int32_t cap) {
	if (!s->have_k || s->k_mem <= 0) return -1;
	const double o = s->have_o ? s->o_mem : 0.0;
	const double avail = 1000.0 - gov_v3_shed(lag_us, bound_us) - o;
	const int32_t fl = gov_v3_floor(s, floor_us, lower, cap);
	if (avail <= 0) return fl;
	return gov_v3_clamp(avail / s->k_mem, fl, cap);
}

static inline double gov_v3_rate(double done, double core_us) {
	return (done >= GOV_V3_MIN_EXEC && core_us >= GOV_V3_MIN_CHECK_CORE) ? core_us / done : 0.0;
}

static inline double gov_v3_exec_so_far(double done, double free_so_far) {
	const double e = done - (free_so_far > 0 ? free_so_far : 0.0);
	return e > 0 ? e : 0.0;
}

static inline double gov_v3_o_left(const struct GovV3 *s, double rem, double cycle_max) {
	if (!s->have_o || cycle_max <= 0 || rem <= 0) return 0.0;
	return s->o_mem * (rem < cycle_max ? rem / cycle_max : 1.0);
}

static inline int64_t gov_v3_check(const struct GovV3 *s, double now_us, int64_t rem, double rate_k, double o_left_us,
                                   double bound_us, double lag0_us, int *braked) {
	const double k = rate_k > 0 ? rate_k : (s->have_k ? s->k_mem : 0.0);
	if (braked) *braked = 0;
	if (k <= 0 || rem < 0) return -1;
	const double end_lag = now_us + (double)rem * k + o_left_us;
	const double brake = gov_v3_plan_end(lag0_us, bound_us) + GOV_V3_BRAKE_SLACK_US;
	double target;
	if (end_lag < -bound_us) target = -bound_us;
	else if (end_lag < 0 && end_lag <= brake) return -1;
	else if (brake < 0) { target = brake; if (braked) *braked = 1; }
	else target = 0.0;
	const double left = target - now_us - o_left_us;
	const int64_t want = left > 0 ? (int64_t)(left / k) : 0;
	return want > 1 ? want : 1;
}

static inline int gov_v3_interval_ok(double core_us, double wall_us, double slp_us) {
	return core_us >= 0 && wall_us >= 0 && slp_us >= 0 && core_us <= wall_us - slp_us + 5.0;
}

static inline double gov_v3_park_lag(const struct GovV3 *s, double lag_us, int idle, double bound_us) {
	if (lag_us >= 0) return lag_us;
	if (idle) return 0.0;
	const double spend_max = 1000.0 - (s->have_o ? s->o_mem : 0.0);
	const double floor_lag = -(bound_us + (spend_max > 0 ? spend_max : 0.0));
	return lag_us < floor_lag ? floor_lag : lag_us;
}

static inline double gov_v3_drop_us(double lag_us) {
	return lag_us > GOV_V3_DROP_US ? lag_us - GOV_V3_DROP_US : 0.0;
}

struct GovRefit { int changed; int32_t cycle_max, cycle_left, cycles; };

static inline struct GovRefit gov_refit(int32_t cycle_max, int32_t cycle_left, int32_t cycles, int64_t want,
                                        int32_t lower, int32_t limit) {
	struct GovRefit r = { 0, cycle_max, cycle_left, cycles };
	const int64_t rem = (int64_t)cycle_left + cycles;
	if (rem <= 0 || cycle_max <= 0 || cycles < 0) return r;
	if (want < 1) want = 1;
	int64_t mx = (want * cycle_max + rem - 1) / rem;
	int clamped = 0;
	if (limit > 0 && mx > limit) { mx = limit; clamped = 1; }
	if (mx > 0x7fffffff) { mx = 0x7fffffff; clamped = 1; }
	if (mx < lower) { mx = lower; clamped = 1; }
	int64_t rem2 = clamped ? (mx * rem) / cycle_max : want;
	if (rem2 < 1) rem2 = 1;
	int64_t cyc2 = ((int64_t)cycles * mx) / cycle_max;
	if (cyc2 > rem2) cyc2 = rem2;
	if (mx == cycle_max && rem2 == rem && cyc2 == cycles) return r;
	r.changed = 1; r.cycle_max = (int32_t)mx; r.cycles = (int32_t)cyc2; r.cycle_left = (int32_t)(rem2 - cyc2);
	return r;
}
