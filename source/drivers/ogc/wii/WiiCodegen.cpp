/****************************************************************************
 * Platform Abstraction Layer (OGC driver)
 * Daryl Borth 2026
 * WiiCodegen.cpp
 *
 * JIT code cache support for the Wii
 *
 * The Wii has no execute protection, so the code cache is plain heap memory
 * and a write window only has to flush the written range from the D-cache
 * and invalidate it in the I-cache when it closes.
 ***************************************************************************/
#include "../../Codegen.h"
#include "../../BulkMemory.h"

#include <malloc.h>

namespace {
	int       writeDepth = 0;

	const int DIRTY_MAX = 16;
	const size_t DIRTY_GAP = 64;
	uint8_t * dirtyLo[DIRTY_MAX];
	uint8_t * dirtyHi[DIRTY_MAX];
	int       dirtyN = 0;

	const uintptr_t CACHE_LINE = 32;

	void flushRange(uint8_t * lo, uint8_t * hi)
	{
		uint8_t * first = (uint8_t *)((uintptr_t)lo & ~(CACHE_LINE - 1));
		uint8_t * line;

		for (line = first; line < hi; line += CACHE_LINE)
			asm volatile("dcbst %y0" :: "Z"(*line));
		asm volatile("sync");
		for (line = first; line < hi; line += CACHE_LINE)
			asm volatile("icbi %y0" :: "Z"(*line));
		asm volatile("sync\n\t isync");
	}
}

uint8_t * Codegen::acquire(size_t preferred, size_t minimum, size_t & got)
{
	uint8_t * mem = (uint8_t *)mem1_memalign(32, preferred);
	got = preferred;

	if (!mem && minimum < preferred)
	{
		mem = (uint8_t *)mem1_memalign(32, minimum);
		got = minimum;
	}
	if (!mem) got = 0;
	return mem;
}

void Codegen::beginWrite()
{
	writeDepth++;
}

void Codegen::markDirty(const void * p, size_t n)
{
	if (n == 0) return;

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
	for (int i = 0; i < dirtyN; i++)
		flushRange(dirtyLo[i], dirtyHi[i]);
	dirtyLo[0] = lo;
	dirtyHi[0] = hi;
	dirtyN = 1;
}

void Codegen::endWrite()
{
	if (writeDepth == 0 || --writeDepth > 0) return;

	for (int i = 0; i < dirtyN; i++)
		flushRange(dirtyLo[i], dirtyHi[i]);
	dirtyN = 0;
}

bool Codegen::isPlainMemory()
{
	return true;
}
