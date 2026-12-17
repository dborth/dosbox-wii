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

#include <coreinit/core.h>
#include <coreinit/messagequeue.h>
#include <coreinit/mutex.h>
#include <coreinit/thread.h>
#include <stdint.h>

class WutAxThread
{
	public:
		typedef void (*Call)(void *arg);

		static bool onAxCore() { return !started || OSGetCoreId() == AX_CORE; }

		static void start()
		{
			if (started)
				return;
			OSInitMutex(&lock);
			OSInitMessageQueue(&requests, requestSlots, 1);
			OSInitMessageQueue(&answers, answerSlots, 1);
			if (!OSCreateThread(&thread, loop, 0, nullptr, stack + sizeof(stack), sizeof(stack),
			                    OSGetThreadPriority(OSGetCurrentThread()), OS_THREAD_ATTRIB_AFFINITY_CPU2))
				return;
			OSSetThreadName(&thread, "AX");
			OSResumeThread(&thread);
			started = true;
		}

		static void run(Call call, void *arg)
		{
			if (onAxCore())
			{
				call(arg);
				return;
			}
			OSMessage m = {};
			m.message = (void *)call;
			m.args[0] = (uint32_t)arg;
			OSLockMutex(&lock);
			OSSendMessage(&requests, &m, OS_MESSAGE_FLAGS_BLOCKING);
			OSReceiveMessage(&answers, &m, OS_MESSAGE_FLAGS_BLOCKING);
			OSUnlockMutex(&lock);
		}

		static void stop()
		{
			if (!started || OSGetCoreId() == AX_CORE)
				return;
			OSMessage m = {};
			OSLockMutex(&lock);
			OSSendMessage(&requests, &m, OS_MESSAGE_FLAGS_BLOCKING);
			OSUnlockMutex(&lock);
			int result;
			OSJoinThread(&thread, &result);
			started = false;
		}

	private:
		static constexpr uint32_t AX_CORE = 2;

		static int loop(int, void *)
		{
			for (;;)
			{
				OSMessage m;
				OSReceiveMessage(&requests, &m, OS_MESSAGE_FLAGS_BLOCKING);
				if (!m.message)
					return 0;
				((Call)m.message)((void *)m.args[0]);
				OSSendMessage(&answers, &m, OS_MESSAGE_FLAGS_BLOCKING);
			}
		}

		static inline bool started = false;
		static inline OSThread thread;
		static inline OSMutex lock;
		static inline OSMessageQueue requests, answers;
		static inline OSMessage requestSlots[1], answerSlots[1];
		alignas(16) static inline uint8_t stack[16 * 1024];
};

#define AX_THREAD_CALL(Type, method) \
	if (!WutAxThread::onAxCore()) { WutAxThread::run([](void *p) { static_cast<Type *>(p)->method(); }, this); return; }
