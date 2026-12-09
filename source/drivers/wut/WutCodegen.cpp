/****************************************************************************
 * Platform Abstraction Layer (WUT driver)
 * Daryl Borth 2026
 * WutCodegen.cpp
 *
 * JIT support functions
 ***************************************************************************/
#include "WutCodegen.h"
#include "WutPlatform.h"
#include "../Codegen.h"

#include <coreinit/codegen.h>
#include <coreinit/cache.h>
#include <coreinit/core.h>
#include <coreinit/thread.h>

#include "../Logger.h"

namespace {
	void *   codegenBase   = nullptr;
	uint32_t codegenBytes  = 0;
	int      writeDepth    = 0;
	int32_t  codegenCore   = -1;
	int32_t  pinnedCore    = -1;

	const int DIRTY_MAX = 16;
	const size_t DIRTY_GAP = 64;
	uint8_t* dirtyLo[DIRTY_MAX];
	uint8_t* dirtyHi[DIRTY_MAX];
	int      dirtyN = 0;
}

uint32_t * WutCodegenAcquire(size_t wanted) {
	void *   addr = nullptr;
	uint32_t size = 0;
	OSGetCodegenVirtAddrRange(&addr, &size);

	if (addr == nullptr || size == 0 || size < wanted) {
		return nullptr;
	}

	codegenBase  = addr;
	codegenBytes = size;
	codegenCore  = (int32_t)OSGetCodegenCore();

	// Codegen is granted to exactly one core (OSGetCodegenCore()). Every
	// RW-/R-X toggle and every write/execute against this slot has to
	// happen from that core, so pin the calling (emulation) thread here
	// now that we know the slot actually exists.
	WutPlatform * wutPlatform = static_cast<WutPlatform*>(platform);

	if(!wutPlatform->isCemu()) {
		OSSetThreadAffinity(OSGetCurrentThread(), 1u << codegenCore);
	}

	LOG_INFO("[JIT] codegen slot acquired: base=%p size=%u codegenCore=%d", addr, (unsigned)size, codegenCore);
	return (uint32_t *)addr;
}

int32_t WutCodegenGetCore() { return codegenCore; }
int32_t WutCodegenGetPinnedCore() { return pinnedCore; }

void WutCodegenBeginWrite() {
	if (!codegenBase) return;
	if (writeDepth++ == 0) {
		if (pinnedCore < 0) {
			pinnedCore = (int32_t)OSGetCoreId();
			LOG_INFO("[JIT] first codegen write on core=%d (codegenCore=%d)", pinnedCore, codegenCore);
		}
		OSSwitchSecCodeGenMode(CODEGEN_RW_);
	}
}

void WutCodegenMarkDirty(const void * p, size_t n) {
	if (!codegenBase || n == 0) return;

	uint8_t * lo = (uint8_t *)p;
	uint8_t * hi = lo + n;
	for (int i = 0; i < dirtyN; i++) {
		if (lo <= dirtyHi[i] + DIRTY_GAP && hi + DIRTY_GAP >= dirtyLo[i]) {
			if (lo < dirtyLo[i]) dirtyLo[i] = lo;
			if (hi > dirtyHi[i]) dirtyHi[i] = hi;
			return;
		}
	}
	if (dirtyN < DIRTY_MAX) {
		dirtyLo[dirtyN] = lo;
		dirtyHi[dirtyN] = hi;
		dirtyN++;
		return;
	}
	int best = 0;
	size_t bestGrow = (size_t)-1;
	for (int i = 0; i < dirtyN; i++) {
		uint8_t * nl = lo < dirtyLo[i] ? lo : dirtyLo[i];
		uint8_t * nh = hi > dirtyHi[i] ? hi : dirtyHi[i];
		size_t grow = (size_t)(nh - nl) - (size_t)(dirtyHi[i] - dirtyLo[i]);
		if (grow < bestGrow) { bestGrow = grow; best = i; }
	}
	if (lo < dirtyLo[best]) dirtyLo[best] = lo;
	if (hi > dirtyHi[best]) dirtyHi[best] = hi;
}

void WutCodegenEndWrite() {
	if (!codegenBase) return;
	if (writeDepth == 0 || --writeDepth > 0) return;
	for (int i = 0; i < dirtyN; i++)
		DCStoreRange(dirtyLo[i], (uint32_t)(dirtyHi[i] - dirtyLo[i]));
	OSSwitchSecCodeGenMode(CODEGEN_R_X);
	for (int i = 0; i < dirtyN; i++)
		ICInvalidateRange(dirtyLo[i], (uint32_t)(dirtyHi[i] - dirtyLo[i]));
	asm volatile("isync" ::: "memory");
	dirtyN = 0;
}

// Codegen interface (drivers/Codegen.h) on top of the functions above

uint8_t * Codegen::acquire(size_t preferred, size_t minimum, size_t & got) {
	void *   addr = nullptr;
	uint32_t size = 0;
	OSGetCodegenVirtAddrRange(&addr, &size);

	// no slot (codegen not enabled for the title), or not enough of one
	if (addr == nullptr || size < minimum) {
		got = 0;
		return nullptr;
	}

	got = (size < preferred) ? size : preferred;
	return (uint8_t *)WutCodegenAcquire(got);
}

void Codegen::beginWrite() { WutCodegenBeginWrite(); }
void Codegen::markDirty(const void * p, size_t n) { WutCodegenMarkDirty(p, n); }
void Codegen::endWrite() { WutCodegenEndWrite(); }

bool Codegen::isPlainMemory()
{
	return false;
}
