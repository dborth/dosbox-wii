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

#if defined(__WIIU__)

#include <coreinit/debug.h>
#include <coreinit/event.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <malloc.h>
#include <stdint.h>
#include "callback.h"
#include "cpu.h"
#include "regs.h"
#include "mem.h"
#include "dos_inc.h"
#include "fio_worker.h"
#include "drivers/Platform.h"

/* Jobs live on the frame of the call that posts them, which waits for them.
 * Only the emulation thread posts; a call made by guest interrupt code during
 * a wait queues behind the one in flight. */
struct FiowJob {
	const std::function<void()> * fn;
	volatile int done;
	volatile int err_set;
	volatile Bit16u err;
	void (* volatile after)(void);
};

#define FIOW_RING 16
#define FIOW_STACK (64 * 1024)
#define FIOW_HOSTWAIT_US 1000
#define FIOW_STOP_MS 2000
#define FIOW_BUF_DEPTH 8

static FiowJob * volatile s_ring[FIOW_RING];
/* The worker and a waiter that gives up both claim a finished slot; the winner owns the job's frame */
static FiowJob * volatile s_claim[FIOW_RING];
static volatile unsigned s_head, s_tail;
static FiowJob * volatile s_cur;
static OSEvent s_event;
static OSThread s_thread;
alignas(16) static uint8_t s_stack[FIOW_STACK];
static OSThread * s_emu;
static volatile bool s_quit;
static bool s_created, s_live, s_left_behind, s_abandoned;
static int s_int21;
static Bit8u * s_copybuf[FIOW_BUF_DEPTH];

static inline uint64_t fiow_us(OSTime t) { return (uint64_t)OSTicksToMicroseconds(t); }

static int fiow_loop(int, void *) {
	for (;;) {
		while (s_head == s_tail) {
			if (s_quit) return 0;
			OSWaitEvent(&s_event);
			if (s_quit) return 0;
		}
		__sync_synchronize();
		const unsigned slot = s_head % FIOW_RING;
		FiowJob * j = s_ring[slot];
		s_cur = j;
		(*j->fn)();
		const bool mine = __sync_bool_compare_and_swap(&s_claim[slot], j, (FiowJob *)NULL);
		s_cur = NULL;
		__sync_synchronize();
		s_head = s_head + 1;
		__sync_synchronize();
		if (mine) j->done = 1;
	}
}

static void fiow_release(void);

void FIOW_Init(void) {
	if (s_live || s_left_behind) return;
	s_emu = OSGetCurrentThread();
	s_head = 0;
	s_tail = 0;
	s_cur = NULL;
	s_quit = false;
	s_abandoned = false;
	s_int21 = 0;
	OSInitEvent(&s_event, FALSE, OS_EVENT_MODE_AUTO);
	/* not on the emulation thread's core: it spins for a moment on each job */
	if (!OSCreateThread(&s_thread, fiow_loop, 0, NULL, s_stack + sizeof(s_stack), sizeof(s_stack),
	                    16, OS_THREAD_ATTRIB_AFFINITY_CPU0)) {
		LOG_MSG("DOS: file worker not started, file calls stay on the emulation thread");
		return;
	}
	OSSetThreadName(&s_thread, "DOS files");
	OSResumeThread(&s_thread);
	s_created = true;
	s_live = true;
	platform->setSaveHandler(&fiow_release);
}

void FIOW_Shutdown(void) {
	if (!s_live) return;
	platform->setSaveHandler(NULL);
	s_live = false;
	s_quit = true;
	__sync_synchronize();
	OSSignalEvent(&s_event);
	const OSTime t0 = OSGetTime();
	while (!OSIsThreadTerminated(&s_thread) && fiow_us(OSGetTime() - t0) < FIOW_STOP_MS * 1000u)
		OSSleepTicks(OSMillisecondsToTicks(1));
	if (!OSIsThreadTerminated(&s_thread)) {
		LOG_MSG("DOS: file worker did not stop in %u ms, left behind", FIOW_STOP_MS);
		s_left_behind = true;
		return;
	}
	OSJoinThread(&s_thread, NULL);
	s_created = false;
}

bool FIOW_Busy(void) { return s_head != s_tail; }

bool FIOW_OnWorker(void) { return s_created && OSGetCurrentThread() == &s_thread; }

void FIOW_NotOnWorker(void) {
	if (FIOW_OnWorker()) OSFatal("DOSBox: guest code reached the DOS file worker thread");
}

void FIOW_SetJobError(Bit16u code) {
	FiowJob * j = s_cur;
	if (j) {
		j->err = code;
		j->err_set = 1;
	}
}

/* Guest-side work a host file call ends with runs on the emulation thread, right after the job */
void FIOW_AfterJob(void (*fn)(void)) {
	FiowJob * j = FIOW_OnWorker() ? s_cur : NULL;
	if (!j) {
		fn();
		return;
	}
	if (j->after && j->after != fn) OSFatal("DOSBox: two after-job actions in one DOS file call");
	j->after = fn;
}

void FIOW_Int21Enter(void) { s_int21++; }
void FIOW_Int21Leave(void) { if (s_int21 > 0) s_int21--; }

/* A call nested in a wait runs between the outer call's host read and its copy to guest memory: one buffer per depth */
Bit8u * FIOW_CopyBuf(void) {
	int d = s_int21 - 1;
	if (d <= 0) return dos_copybuf;
	if (d >= FIOW_BUF_DEPTH) d = FIOW_BUF_DEPTH - 1;
	if (!s_copybuf[d]) {
		s_copybuf[d] = (Bit8u *)memalign(64, sizeof(dos_copybuf));
		if (!s_copybuf[d]) {
			LOG_MSG("DOS: no memory for a nested copy buffer, sharing the first one");
			return dos_copybuf;
		}
	}
	return s_copybuf[d];
}

/* The emulation thread may idle in a guest DOS call made from real or virtual 8086 mode only */
static inline bool fiow_can_idle(void) {
	return s_int21 > 0 && (!cpu.pmode || GETFLAG(VM));
}

void FIOW_Drain(void) {
	if (!s_live || OSGetCurrentThread() != s_emu) return;
	while (s_head != s_tail) {
		if (fiow_can_idle()) CALLBACK_IdleTick();
		else OSSleepTicks(OSMicrosecondsToTicks(100));
	}
}

void FIOW_RunInline(const std::function<void()> &fn) {
	FIOW_Drain();
	fn();
}

static inline Bit8u indos_get(void) { return real_readb(DOS_SDA_SEG, DOS_SDA_OFS + 0x01); }
static inline void indos_set(Bit8u v) { real_writeb(DOS_SDA_SEG, DOS_SDA_OFS + 0x01, v); }
static inline void indos_dec(void) { const Bit8u v = indos_get(); indos_set(v ? v - 1 : 0); }

void FIOW_Run(const std::function<void()> &fn) {
	if (!s_live || OSGetCurrentThread() != s_emu) {
		fn();
		return;
	}
	if (s_abandoned || !fiow_can_idle() || s_tail - s_head >= FIOW_RING || platform->getStatus() != Status::Running) {
		FIOW_Drain();
		fn();
		return;
	}
	FiowJob j;
	j.fn = &fn;
	j.done = 0;
	j.err_set = 0;
	j.err = 0;
	j.after = NULL;
	const unsigned slot = s_tail % FIOW_RING;
	s_ring[slot] = &j;
	s_claim[slot] = &j;
	__sync_synchronize();
	s_tail = s_tail + 1;
	__sync_synchronize();
	OSSignalEvent(&s_event);

	indos_set(indos_get() + 1);
	/* a short call ends here, without the cost of a whole tick */
	const OSTime h0 = OSGetTime();
	while (!j.done && fiow_us(OSGetTime() - h0) < FIOW_HOSTWAIT_US) { }
	try {
		while (!j.done) CALLBACK_IdleTick();
	} catch (...) {
		/* leaving the emulation (exit, restart) frees this frame: wait for the job, or make the worker skip it */
		const OSTime t0 = OSGetTime();
		while (!j.done && fiow_us(OSGetTime() - t0) < FIOW_STOP_MS * 1000u) OSSleepTicks(OSMillisecondsToTicks(1));
		if (!j.done) {
			if (__sync_bool_compare_and_swap(&s_claim[slot], &j, (FiowJob *)NULL)) {
				s_abandoned = true;
				LOG_MSG("DOS: gave up waiting for a file call after %u ms", FIOW_STOP_MS);
			} else {
				while (!j.done) OSSleepTicks(OSMicrosecondsToTicks(50));
			}
		}
		indos_dec();
		throw;
	}
	indos_dec();
	__sync_synchronize();
	if (j.err_set) DOS_SetError(j.err);
	if (j.after) j.after();
}

/* The OS takes the foreground once this returns: let the call in flight finish first, for a bounded time.
 * Nothing new is posted until the foreground is back (FIOW_Run checks the platform status). */
static void fiow_release(void) {
	const OSTime t0 = OSGetTime();
	while (s_head != s_tail && fiow_us(OSGetTime() - t0) < FIOW_STOP_MS * 1000u) OSSleepTicks(OSMillisecondsToTicks(1));
	if (s_head != s_tail) LOG_MSG("DOS: a file call is still running after %u ms, releasing the foreground", FIOW_STOP_MS);
}

#endif
