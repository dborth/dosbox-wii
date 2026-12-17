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

#ifndef DOSBOX_FIO_WORKER_H
#define DOSBOX_FIO_WORKER_H

/* A host file call made by a guest DOS call runs on a worker thread while
 * the emulation thread idles one PIC tick at a time, so interrupts and sound
 * keep running during the card access. Anywhere else it runs inline. */

#if defined(__WIIU__)
#include <functional>

void FIOW_Init(void);
void FIOW_Shutdown(void);
void FIOW_Run(const std::function<void()> &fn);
void FIOW_RunBios(const std::function<void()> &fn);
bool FIOW_BiosWaitActive(void);
bool FIOW_WaitWake(Bit64u until);
void FIOW_RunInline(const std::function<void()> &fn);
void FIOW_Drain(void);
bool FIOW_Busy(void);
bool FIOW_GaveUp(void);
void FIOW_WaitIdleHost(void);
bool FIOW_OnSdCard(const char * path);
bool FIOW_OnWorker(void);
void FIOW_NotOnWorker(void);
void FIOW_SetJobError(Bit16u code);
void FIOW_AfterJob(void (*fn)(void));
void FIOW_Int21Enter(void);
void FIOW_Int21Leave(void);
Bit8u * FIOW_CopyBuf(void);

template<class F> static inline bool FIOW_Call(bool hostio, F f) {
	bool ret = false;
	if (hostio) FIOW_Run([&] { ret = f(); });
	else FIOW_RunInline([&] { ret = f(); });
	return ret;
}
/* obj is the DOS_File or DOS_Drive the call goes to: only host I/O goes to the worker */
#define FIOW_CALL(obj, ...) FIOW_Call((obj)->HostIOOnly(), [&] { return (__VA_ARGS__); })

#else

#define FIOW_CALL(obj, ...) (__VA_ARGS__)
static inline void FIOW_Drain(void) {}
static inline bool FIOW_Busy(void) { return false; }
static inline void FIOW_WaitIdleHost(void) {}
static inline bool FIOW_OnSdCard(const char * /*path*/) { return false; }
static inline bool FIOW_OnWorker(void) { return false; }
static inline void FIOW_NotOnWorker(void) {}
static inline void FIOW_AfterJob(void (*fn)(void)) { fn(); }
extern Bit8u dos_copybuf[0x10000];
static inline Bit8u * FIOW_CopyBuf(void) { return dos_copybuf; }

#endif

#endif
