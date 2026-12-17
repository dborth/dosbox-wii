/*
 *  Copyright (C) 2002-2019  The DOSBox Team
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

static inline void cache_codegen_write_mode(void) { Codegen::beginWrite(); }
static inline void cache_codegen_exec_mode(void) { Codegen::endWrite(); }

class CodePageHandlerDynRec;	// forward

static INLINE void cache_direct_link_patch_raw(Bit8u* branch_pos, Bit8u* target_code) {
	Bit32s disp = (Bit32s)(target_code - branch_pos);
	*(Bit32u*)branch_pos = 0x48000000 | (((Bit32u)disp) & 0x03FFFFFC);
	Codegen::markDirty(branch_pos, 4);
}

static void cache_direct_link_patch(Bit8u* branch_pos, Bit8u* target_code) {
	cache_codegen_write_mode();
	cache_direct_link_patch_raw(branch_pos, target_code);
	cache_codegen_exec_mode();
}

// basic cache block representation
class CacheBlockDynRec {
public:
	void Clear(void);
	// link this cache block to another block, index specifies the code
	// path (always zero for unconditional links, 0/1 for conditional ones
	void LinkTo(Bitu index,CacheBlockDynRec * toblock) {
		assert(toblock);
		link[index].to=toblock;
		link[index].next=toblock->link[index].from;	// set target block
		toblock->link[index].from=this;				// remember who links me
		if (link[index].branch_addr && toblock->cache.start) {
			Bit8u * target=toblock->cache.start;
			if (toblock->fast_off_skip) {
				if (toblock->fast_cls==fast_cls || toblock->fast_cls==2) {
					if ((Bitu)toblock>(Bitu)this) {
						target+=toblock->fast_off_skip;
					} else {
						target+=toblock->fast_off_r18;
					}
				} else {
				}
			}
			cache_direct_link_patch(link[index].branch_addr, target);
		}
	}
	struct {
		Bit16u start,end;		// where in the page is the original code
		CodePageHandlerDynRec * handler;			// page containing this code
	} page;
	struct {
		Bit8u * start;			// where in the cache are we
		Bitu size;
		CacheBlockDynRec * next;
		// writemap masking maskpointer/start/length
		// to allow holes in the writemap
		Bit8u * wmapmask;
		Bit16u maskstart;
		Bit16u masklen;
	} cache;
	struct {
		Bitu index;
		CacheBlockDynRec * next;
	} hash;
	struct {
		CacheBlockDynRec * to;		// this block can transfer control to the to-block
		CacheBlockDynRec * next;
		CacheBlockDynRec * from;	// the from-block can transfer control to this block
		Bit8u * branch_addr;
		Bit32u lin;
		Bit8u m16;
	} link[2];	// maximum two links (conditional jumps)
	Bit32u entry_lin;
	Bit16u fast_off_r18;
	Bit16u fast_off_skip;
	Bit8u  fast_cls;
	Bit8u  fast_pad;
	CacheBlockDynRec * crossblock;
};

static struct {
	struct {
		CacheBlockDynRec * first;		// the first cache block in the list
		CacheBlockDynRec * active;		// the current cache block
		CacheBlockDynRec * free;		// pointer to the free list
		CacheBlockDynRec * running;		// the last block that was entered for execution
	} block;
	Bit8u * pos;		// position in the cache block
	CodePageHandlerDynRec * free_pages;		// pointer to the free list
	CodePageHandlerDynRec * used_pages;		// pointer to the list of used pages
	CodePageHandlerDynRec * last_page;		// the last used page
} cache;


// cache memory pointers, to be malloc'd later
static Bit8u * cache_code_start_ptr=NULL;
static Bit8u * cache_code=NULL;
static Bit8u * cache_code_link_blocks=NULL;

static CacheBlockDynRec * cache_blocks=NULL;
static CacheBlockDynRec link_blocks[2];		// default linking (specially marked)


#if defined(__WIIU__)
#define INVMAP_PARK() (invmap_parked = smc_hist_park(phys_page, invalidation_map))
#define SMC_HIST_MAX 1024
static Bit8u ** smc_hist = NULL;
static Bitu smc_hist_pages = 0, smc_hist_count = 0;
static Bit8u * smc_hist_take(Bitu phys_page) {
	if (!smc_hist || phys_page >= smc_hist_pages) return NULL;
	return smc_hist[phys_page];
}
static bool smc_hist_park(Bitu phys_page, Bit8u * map) {
	if (!smc_hist) {
		smc_hist_pages = (Bitu)MEM_TotalPages();
		smc_hist = (Bit8u **)calloc(smc_hist_pages, sizeof(Bit8u *));
		if (!smc_hist) { smc_hist_pages = 0; return false; }
	}
	if (phys_page >= smc_hist_pages) return false;
	if (smc_hist[phys_page] == map) return true;
	if (smc_hist[phys_page]) return false;
	if (smc_hist_count >= SMC_HIST_MAX) return false;
	smc_hist[phys_page] = map; smc_hist_count++;
	return true;
}
#else
#define INVMAP_PARK() do {} while (0)
#endif

// the CodePageHandlerDynRec class provides access to the contained
// cache blocks and intercepts writes to the code for special treatment
/* Invalidation maps (4096 bytes, one per code page that is written to) come
 * from a pool and go back to it: nothing here is freed, so restarts and cache
 * flushes do not churn the heap. The link goes through the first bytes of a
 * pooled block. */
static Bit8u * invalidation_pool=NULL;

static Bit8u * InvalidationMap_Get(void) {
	Bit8u * map=invalidation_pool;
	if (map) {
		invalidation_pool=*(Bit8u **)map;
		memset(map,0,4096+4);
		return map;
	}
	map=(Bit8u*)malloc(4096+4);
	if (map) memset(map,0,4096+4);
	return map;
}

static void InvalidationMap_Put(Bit8u * map) {
	*(Bit8u **)map=invalidation_pool;
	invalidation_pool=map;
}

class CodePageHandlerDynRec : public PageHandler {
public:
	CodePageHandlerDynRec() {
		invalidation_map=NULL;
#if defined(__WIIU__)
		invmap_parked=false;
#endif
	}

	void SetupAt(Bitu _phys_page,PageHandler * _old_pagehandler) {
		// initialize this codepage handler
		phys_page=_phys_page;
		// save the old pagehandler to provide direct read access to the memory,
		// and to be able to restore it later on
		old_pagehandler=_old_pagehandler;

		// adjust flags
		flags=old_pagehandler->flags|(cpu.code.big ? PFLAG_HASCODE32:PFLAG_HASCODE16);
		flags&=~PFLAG_WRITEABLE;

		active_blocks=0;
		active_count=16;

		// initialize the maps with zero (no cache blocks as well as code present)
		memset(&hash_map,0,sizeof(hash_map));
		memset(&write_map,0,sizeof(write_map));
#if defined(__WIIU__)
		if (invalidation_map!=NULL && !invmap_parked) free(invalidation_map);
		invalidation_map=smc_hist_take(phys_page);
		invmap_parked=(invalidation_map!=NULL);
#else
		if (invalidation_map!=NULL) {
			InvalidationMap_Put(invalidation_map);
			invalidation_map=NULL;
		}
#endif
	}

	// clear out blocks that contain code which has been modified
	bool InvalidateRange(Bitu start,Bitu end,bool from_jit=false) {
		if (end>4095) end=4095;
		Bits index=1+(end>>DYN_HASH_SHIFT);
		Bit32u ip_point=SegPhys(cs)+reg_eip;
		ip_point=(PAGING_GetPhysicalPage(ip_point)-(phys_page<<12))+(ip_point&0xfff);
		bool is_current_block=false;	// if the current block is modified, it has to be exited as soon as possible

		while (index>=0) {
			Bitu map=0;
			// see if there is still some code in the range
			for (Bitu count=start;count<=end;count++) map+=write_map[count];
			if (!map) return is_current_block;	// no more code, finished

			CacheBlockDynRec * block=hash_map[index];
			while (block) {
				CacheBlockDynRec * nextblock=block->hash.next;
				// test if this block is in the range
				if (start<=block->page.end && end>=block->page.start) {
					if (from_jit) {
						CacheBlockDynRec * run=cache.block.running;
						if (run && (block==run || block->crossblock==run)) is_current_block=true;
					} else
					if (ip_point<=block->page.end && ip_point>=block->page.start) is_current_block=true;
					if (block == cache.block.running) {
						is_current_block = true;
					}
					block->Clear();		// clear the block, decrements the write_map accordingly
				}
				block=nextblock;
			}
			index--;
		}
		return is_current_block;
	}

	// the following functions will clean all cache blocks that are invalid now due to the write
	void writeb(PhysPt addr,Bitu val){
		addr&=4095;
		if (host_readb(hostmem+addr)==(Bit8u)val) return;
		host_writeb(hostmem+addr,val);
		// see if there's code where we are writing to
		if (!write_map[addr]) {
			if (active_blocks) return;		// still some blocks in this page
			active_count--;
			if (!active_count) Release();	// delay page releasing until active_count is zero
			return;
		} else if (!invalidation_map) {
			invalidation_map=InvalidationMap_Get(); INVMAP_PARK();
			memset(invalidation_map,0,4096+4);
		}
		invalidation_map[addr]++;
		if (InvalidateRange(addr,addr)) { cpu.exception.which=SMC_CURRENT_BLOCK; }
	}
	void writew(PhysPt addr,Bitu val){
		addr&=4095;
		if (host_readw(hostmem+addr)==(Bit16u)val) return;
		host_writew(hostmem+addr,val);
		// see if there's code where we are writing to
		if (!*(Bit16u*)&write_map[addr]) {
			if (active_blocks) return;		// still some blocks in this page
			active_count--;
			if (!active_count) Release();	// delay page releasing until active_count is zero
			return;
		} else if (!invalidation_map) {
			invalidation_map=InvalidationMap_Get(); INVMAP_PARK();
			memset(invalidation_map,0,4096+4);
		}
#if !defined(C_UNALIGNED_MEMORY)
		host_writew(&invalidation_map[addr],
			host_readw(&invalidation_map[addr])+0x101);
#else
		(*(Bit16u*)&invalidation_map[addr])+=0x101;
#endif
		if (InvalidateRange(addr,addr+1)) { cpu.exception.which=SMC_CURRENT_BLOCK; }
	}
	void writed(PhysPt addr,Bitu val){
		addr&=4095;
		if (host_readd(hostmem+addr)==(Bit32u)val) return;
		host_writed(hostmem+addr,val);
		// see if there's code where we are writing to
		if (!*(Bit32u*)&write_map[addr]) {
			if (active_blocks) return;		// still some blocks in this page
			active_count--;
			if (!active_count) Release();	// delay page releasing until active_count is zero
			return;
		} else if (!invalidation_map) {
			invalidation_map=InvalidationMap_Get(); INVMAP_PARK();
			memset(invalidation_map,0,4096+4);
		}
#if !defined(C_UNALIGNED_MEMORY)
		host_writed(&invalidation_map[addr],
			host_readd(&invalidation_map[addr])+0x1010101);
#else
		(*(Bit32u*)&invalidation_map[addr])+=0x1010101;
#endif
		if (InvalidateRange(addr,addr+3)) { cpu.exception.which=SMC_CURRENT_BLOCK; }
	}
	bool writeb_checked(PhysPt addr,Bitu val) {
		addr&=4095;
		if (host_readb(hostmem+addr)==(Bit8u)val) return false;
		// see if there's code where we are writing to
		if (!host_readb(&write_map[addr])) {
			if (!active_blocks) {
				// no blocks left in this page, still delay the page releasing a bit
				active_count--;
				if (!active_count) Release();
			}
		} else {
			if (!invalidation_map) {
				invalidation_map=InvalidationMap_Get(); INVMAP_PARK();
				memset(invalidation_map,0,4096+4);
			}
			invalidation_map[addr]++;
			if (InvalidateRange(addr,addr,true)) {
				cpu.exception.which=SMC_CURRENT_BLOCK;
				return true;
			}
		}
		host_writeb(hostmem+addr,val);
		return false;
	}
	bool writew_checked(PhysPt addr,Bitu val) {
		addr&=4095;
		if (host_readw(hostmem+addr)==(Bit16u)val) return false;
		// see if there's code where we are writing to
		if (!*(Bit16u*)&write_map[addr]) {
			if (!active_blocks) {
				// no blocks left in this page, still delay the page releasing a bit
				active_count--;
				if (!active_count) Release();
			}
		} else {
			if (!invalidation_map) {
				invalidation_map=InvalidationMap_Get(); INVMAP_PARK();
				memset(invalidation_map,0,4096+4);
			}
#if !defined(C_UNALIGNED_MEMORY)
			host_writew(&invalidation_map[addr],
				host_readw(&invalidation_map[addr])+0x101);
#else
			(*(Bit16u*)&invalidation_map[addr])+=0x101;
#endif
			if (InvalidateRange(addr,addr+1,true)) {
				cpu.exception.which=SMC_CURRENT_BLOCK;
				return true;
			}
		}
		host_writew(hostmem+addr,val);
		return false;
	}
	bool writed_checked(PhysPt addr,Bitu val) {
		addr&=4095;
		if (host_readd(hostmem+addr)==(Bit32u)val) return false;
		// see if there's code where we are writing to
		if (!*(Bit32u*)&write_map[addr]) {
			if (!active_blocks) {
				// no blocks left in this page, still delay the page releasing a bit
				active_count--;
				if (!active_count) Release();
			}
		} else {
			if (!invalidation_map) {
				invalidation_map=InvalidationMap_Get(); INVMAP_PARK();
				memset(invalidation_map,0,4096+4);
			}
#if !defined(C_UNALIGNED_MEMORY)
			host_writed(&invalidation_map[addr],
				host_readd(&invalidation_map[addr])+0x1010101);
#else
			(*(Bit32u*)&invalidation_map[addr])+=0x1010101;
#endif
			if (InvalidateRange(addr,addr+3,true)) {
				cpu.exception.which=SMC_CURRENT_BLOCK;
				return true;
			}
		}
		host_writed(hostmem+addr,val);
		return false;
	}

    // add a cache block to this page and note it in the hash map
	void AddCacheBlock(CacheBlockDynRec * block) {
		Bitu index=1+(block->page.start>>DYN_HASH_SHIFT);
		block->hash.next=hash_map[index];	// link to old block at index from the new block
		block->hash.index=index;
		hash_map[index]=block;				// put new block at hash position
		block->page.handler=this;
		active_blocks++;
	}
	// there's a block whose code started in a different page
    void AddCrossBlock(CacheBlockDynRec * block) {
		block->hash.next=hash_map[0];
		block->hash.index=0;
		hash_map[0]=block;
		block->page.handler=this;
		active_blocks++;
	}
	// remove a cache block
	void DelCacheBlock(CacheBlockDynRec * block) {
		active_blocks--;
		active_count=16;
		CacheBlockDynRec * * bwhere=&hash_map[block->hash.index];
		while (*bwhere!=block) {
			bwhere=&((*bwhere)->hash.next);
			//Will crash if a block isn't found, which should never happen.
		}
		*bwhere=block->hash.next;

		// remove the cleared block from the write map
		if (GCC_UNLIKELY(block->cache.wmapmask!=NULL)) {
			// first part is not influenced by the mask
			for (Bitu i=block->page.start;i<block->cache.maskstart;i++) {
				if (write_map[i]) write_map[i]--;
			}
			Bitu maskct=0;
			// last part sticks to the writemap mask
			for (Bitu i=block->cache.maskstart;i<=block->page.end;i++,maskct++) {
				if (write_map[i]) {
					// only adjust writemap if it isn't masked
					if ((maskct>=block->cache.masklen) || (!block->cache.wmapmask[maskct])) write_map[i]--;
				}
			}
			free(block->cache.wmapmask);
			block->cache.wmapmask=NULL;
		} else {
			for (Bitu i=block->page.start;i<=block->page.end;i++) {
				if (write_map[i]) write_map[i]--;
			}
		}
	}

	void Release(void) {
		MEM_SetPageHandler(phys_page,1,old_pagehandler);	// revert to old handler
		PAGING_ClearTLBKeepJC();

		// remove page from the lists
		if (prev) prev->next=next;
		else cache.used_pages=next;
		if (next) next->prev=prev;
		else cache.last_page=prev;
		next=cache.free_pages;
		cache.free_pages=this;
		prev=0;
	}
	void ClearRelease(void) {
		// clear out all cache blocks in this page
		for (Bitu index=0;index<(1+DYN_PAGE_HASH);index++) {
			CacheBlockDynRec * block=hash_map[index];
			while (block) {
				CacheBlockDynRec * nextblock=block->hash.next;
				block->page.handler=0;			// no need, full clear
				block->Clear();
				block=nextblock;
			}
		}
		Release();	// now can release this page
	}

	CacheBlockDynRec * FindCacheBlock(Bitu start) {
		CacheBlockDynRec * block=hash_map[1+(start>>DYN_HASH_SHIFT)];
		// see if there's a cache block present at the start address
		while (block) {
			if (block->page.start==start) return block;	// found
			block=block->hash.next;
		}
		return 0;	// none found
	}

	HostPt GetHostReadPt(Bitu phys_page) {
		hostmem=old_pagehandler->GetHostReadPt(phys_page);
		return hostmem;
	}
	HostPt GetHostWritePt(Bitu phys_page) {
		return GetHostReadPt( phys_page );
	}
	Bitu GetPhysPage(void) const { return phys_page; }
public:
	// the write map, there are write_map[i] cache blocks that cover the byte at address i
	Bit8u write_map[4096+4];
	Bit8u * invalidation_map;
#if defined(__WIIU__)
	bool invmap_parked;
#endif
	CodePageHandlerDynRec * next, * prev;	// page linking
private:
	PageHandler * old_pagehandler;

	// hash map to quickly find the cache blocks in this page
	CacheBlockDynRec * hash_map[1+DYN_PAGE_HASH];

	Bitu active_blocks;		// the number of cache blocks in this page
	Bitu active_count;		// delaying parameter to not immediately release a page
	HostPt hostmem;
	Bitu phys_page;
};


#define DRC_JC_BITS   10
#define DRC_JC_SIZE   (1 << DRC_JC_BITS)
#define DRC_JC_MASK   (DRC_JC_SIZE - 1)

struct DrcJmpCacheEntry {
	Bit32u   lin_addr;
	Bit8u  * code;
};

static DrcJmpCacheEntry drc_jmp_cache[DRC_JC_SIZE] __attribute__((aligned(32)));
#if defined(__WIIU__)
#define DRC_JC_TRACK 64
static Bit16u drc_jc_used[DRC_JC_TRACK];
static Bitu   drc_jc_nused = 0;
static bool   drc_jc_used_overflow = true;
#endif

static INLINE Bitu drc_jc_index(Bit32u lin) { return lin & DRC_JC_MASK; }

static void drc_jmp_cache_flush_all(Bitu src) {
#if defined(__WIIU__)
	if (!drc_jc_used_overflow) {
		for (Bitu k = 0; k < drc_jc_nused; k++) {
			DrcJmpCacheEntry *e = &drc_jmp_cache[drc_jc_used[k]];
			e->lin_addr = 0;
			e->code     = 0;
		}
		drc_jc_nused = 0;
		return;
	}
	drc_jc_nused = 0;
	drc_jc_used_overflow = false;
#endif
	memset(drc_jmp_cache, 0, sizeof(drc_jmp_cache));
}

static void drc_jmp_cache_remove_code(Bit8u * code, Bitu size) {
	for (Bitu i = 0; i < DRC_JC_SIZE; i++) {
		if (drc_jmp_cache[i].code >= code &&
		    drc_jmp_cache[i].code <  code + size) {
			drc_jmp_cache[i].lin_addr = 0;
			drc_jmp_cache[i].code     = 0;
		}
	}
}

static void drc_jmp_cache_insert(Bit32u lin, CacheBlockDynRec * block) {
	Bitu i = drc_jc_index(lin);
#if defined(__WIIU__)
	if (!drc_jmp_cache[i].lin_addr && !drc_jc_used_overflow) {
		if (drc_jc_nused < DRC_JC_TRACK) drc_jc_used[drc_jc_nused++] = (Bit16u)i;
		else drc_jc_used_overflow = true;
	}
#endif
	drc_jmp_cache[i].code     = block->cache.start;
	drc_jmp_cache[i].lin_addr = lin;
}

static Bitu cache_free_blocks=0;

static INLINE void cache_addunusedblock(CacheBlockDynRec * block) {
	// block has become unused, add it to the freelist
	block->cache.next=cache.block.free;
	cache.block.free=block;
	cache_free_blocks++;
}

static CacheBlockDynRec * cache_getblock(void) {
	// get a free cache block and advance the free pointer
	CacheBlockDynRec * ret=cache.block.free;
	if (!ret) E_Exit("Ran out of CacheBlocks" );
	cache.block.free=ret->cache.next;
	ret->cache.next=0;
	cache_free_blocks--;
	return ret;
}

void CacheBlockDynRec::Clear(void) {
	if (hash.index) {
		drc_jmp_cache_remove_code(cache.start, cache.size);
	}
	Bitu ind;
	// check if this is not a cross page block
	if (hash.index) {
		cache_codegen_write_mode();
		for (ind=0;ind<2;ind++) {
		CacheBlockDynRec * fromlink=link[ind].from;
		link[ind].from=0;
		while (fromlink) {
			CacheBlockDynRec * nextlink=fromlink->link[ind].next;
			// clear the next-link and let the block point to the standard linkcode
			fromlink->link[ind].next=0;
			fromlink->link[ind].to=&link_blocks[ind];
			if (fromlink->link[ind].branch_addr) {
				cache_direct_link_patch_raw(fromlink->link[ind].branch_addr,
				                            link_blocks[ind].cache.start);
			}
			fromlink=nextlink;
		}
		if (link[ind].to!=&link_blocks[ind]) {
			// not linked to the standard linkcode, find the block that links to this block
			CacheBlockDynRec * * wherelink=&link[ind].to->link[ind].from;
			while (*wherelink != this && *wherelink) {
				wherelink = &(*wherelink)->link[ind].next;
			}
			// now remove the link
			if(*wherelink)
				*wherelink = (*wherelink)->link[ind].next;
			else {
				LOG(LOG_CPU,LOG_ERROR)("Cache anomaly. please investigate");
			}
		}
		}
		cache_codegen_exec_mode();
	} else
		cache_addunusedblock(this);
	if (crossblock) {
		// clear out the crossblock (in the page before) as well
		crossblock->crossblock=0;
		crossblock->Clear();
		crossblock=0;
	}
	if (page.handler) {
		// clear out the code page handler
		page.handler->DelCacheBlock(this);
		page.handler=0;
	}
	if (cache.wmapmask){
		free(cache.wmapmask);
		cache.wmapmask=NULL;
	}
}


static CacheBlockDynRec * cache_openblock(void) {
	// open the write window, closed by dyn_closeblock()
	Codegen::beginWrite();
	CacheBlockDynRec * block=cache.block.active;
	// check for enough space in this block
	Bitu size=block->cache.size;
	CacheBlockDynRec * nextblock=block->cache.next;
	if (block->page.handler) {
		block->Clear();
	}
	// block size must be at least CACHE_MAXSIZE
	while (size<CACHE_MAXSIZE) {
		if (!nextblock)
			goto skipresize;
		// merge blocks
		size+=nextblock->cache.size;
		CacheBlockDynRec * tempblock=nextblock->cache.next;
		if (nextblock->page.handler) {
			nextblock->Clear();
		}
		// block is free now
		cache_addunusedblock(nextblock);
		nextblock=tempblock;
	}
skipresize:
	// adjust parameters and open this block
	block->cache.size=size;
	block->cache.next=nextblock;
	cache.pos=block->cache.start;
	block->fast_off_r18=0;
	block->fast_off_skip=0;
	block->fast_cls=0;
	block->link[0].lin=0;
	block->link[1].lin=0;
	block->link[0].m16=0;
	block->link[1].m16=0;
	block->link[0].branch_addr=0;
	block->link[1].branch_addr=0;
	return block;
}

static void cache_closeblock(void) {
	CacheBlockDynRec * block=cache.block.active;
	// links point to the default linking code
	block->link[0].to=&link_blocks[0];
	block->link[1].to=&link_blocks[1];
	block->link[0].from=0;
	block->link[1].from=0;
	block->link[0].next=0;
	block->link[1].next=0;
	// close the block with correct alignment
	Bitu written=(Bitu)(cache.pos-block->cache.start);
	if (written>block->cache.size) {
		if (!block->cache.next) {
			if (written>block->cache.size+CACHE_MAXSIZE) E_Exit("CacheBlock overrun 1 %d",written-block->cache.size);
			block->cache.size=((written-1)|(CACHE_ALIGN-1))+1;
		} else E_Exit("CacheBlock overrun 2 written %d size %d",written,block->cache.size);
	} else {
		Bitu new_size;
		Bitu left=block->cache.size-written;
		// smaller than cache align then don't bother to resize
		if (left>CACHE_ALIGN) {
			new_size=((written-1)|(CACHE_ALIGN-1))+1;
			CacheBlockDynRec * newblock=cache_getblock();
			// align block now to CACHE_ALIGN
			newblock->cache.start=block->cache.start+new_size;
			newblock->cache.size=block->cache.size-new_size;
			newblock->cache.next=block->cache.next;
			block->cache.next=newblock;
			block->cache.size=new_size;
		}
	}
	// advance the active block pointer
	if (!block->cache.next || (block->cache.next->cache.start>(cache_code_start_ptr + cache_total - CACHE_MAXSIZE))) {
//		LOG_MSG("Cache full restarting");
		cache.block.active=cache.block.first;
	} else {
		cache.block.active=block->cache.next;
	}
}


// place an 8bit value into the cache
static INLINE void cache_addb(Bit8u val) {
	*cache.pos++=val;
}

// place a 16bit value into the cache
static INLINE void cache_addw(Bit16u val) {
	*(Bit16u*)cache.pos=val;
	cache.pos+=2;
}

// place a 32bit value into the cache
static INLINE void cache_addd(Bit32u val) {
	*(Bit32u*)cache.pos=val;
	cache.pos+=4;
}

// place a 64bit value into the cache
static INLINE void cache_addq(Bit64u val) {
	*(Bit64u*)cache.pos=val;
	cache.pos+=8;
}


static void dyn_return(BlockReturn retcode,bool ret_exception,bool skip_flush);
static void dyn_run_code(void);
static void cache_block_before_close(void);
static void cache_block_closing(Bit8u* block_start,Bitu block_size);


/* Define temporary pagesize so the MPROTECT case and the regular case share as much code as possible */
#if (C_HAVE_MPROTECT)
#define PAGESIZE_TEMP PAGESIZE
#else
#define PAGESIZE_TEMP 4096
#endif

static bool cache_initialized = false;
static bool cache_unavailable = false;

// returns false if the cache was requested but could not be set up
static bool cache_init(bool enable) {
	Bits i;
	if (enable) {
		// see if cache is already initialized
		if (cache_initialized) return true;
		if (cache_unavailable) return false;
		if (cache_blocks == NULL) {
			// allocate the cache blocks memory
			cache_blocks=(CacheBlockDynRec*)BulkMemory::allocate(CACHE_BLOCKS*sizeof(CacheBlockDynRec));
			if(!cache_blocks) E_Exit("Allocating cache_blocks has failed");
			memset(cache_blocks,0,sizeof(CacheBlockDynRec)*CACHE_BLOCKS);
			cache.block.free=&cache_blocks[0];
			// initialize the cache blocks
			for (i=0;i<CACHE_BLOCKS-1;i++) {
				cache_blocks[i].link[0].to=(CacheBlockDynRec *)1;
				cache_blocks[i].link[1].to=(CacheBlockDynRec *)1;
				cache_blocks[i].cache.next=&cache_blocks[i+1];
			}
			cache_free_blocks=CACHE_BLOCKS;
		}
		if (cache_code_start_ptr==NULL) {
			// allocate the code cache memory (see drivers/Codegen.h), the platform
			// may give us less than we'd like
			const Bitu overhead=CACHE_MAXSIZE+PAGESIZE_TEMP-1+PAGESIZE_TEMP;
			size_t got=0;
			cache_code_start_ptr=(Bit8u*)Codegen::acquire(CACHE_TOTAL_MAX+overhead,CACHE_TOTAL_MIN+overhead,got);
			if(!cache_code_start_ptr) {
				cache_unavailable=true;
				LOG_MSG("Dynamic core: no code cache available, using the normal core");
				return false;
			}
			cache_total=(got-overhead) & ~(Bitu)(PAGESIZE_TEMP-1);
			if (cache_total<CACHE_TOTAL_MAX) LOG_MSG("Dynamic core: code cache reduced to %d KB",(int)(cache_total/1024));

			// align the cache at a page boundary
			cache_code=(Bit8u*)(((Bitu)cache_code_start_ptr + PAGESIZE_TEMP-1) & ~(PAGESIZE_TEMP-1));//Bitu is same size as a pointer.

			cache_code_link_blocks=cache_code;
			cache_code=cache_code+PAGESIZE_TEMP;

			CacheBlockDynRec * block=cache_getblock();
			cache.block.first=block;
			cache.block.active=block;
			block->cache.start=&cache_code[0];
			block->cache.size=cache_total;
			block->cache.next=0;						// last block in the list
		}
		cache_initialized = true;
		// setup the default blocks for block linkage returns
		Codegen::beginWrite();
		cache.pos=&cache_code_link_blocks[0];
		core_dynrec.runcode=(BlockReturn (*)(Bit8u*))cache.pos;
		// can use op to PAGESIZE_TEMP-64 bytes
		dyn_run_code();
		cache_block_before_close();
		cache_block_closing(cache_code_link_blocks, cache.pos-cache_code_link_blocks);

		cache.pos=&cache_code_link_blocks[PAGESIZE_TEMP-64];
		link_blocks[0].cache.start=cache.pos;
		// link code that returns with a special return code
		// must be less than 32 bytes
		dyn_return(BR_Link1,false,false);
		cache_block_before_close();
		cache_block_closing(link_blocks[0].cache.start, cache.pos-link_blocks[0].cache.start);

		cache.pos=&cache_code_link_blocks[PAGESIZE_TEMP-32];
		link_blocks[1].cache.start=cache.pos;
		// link code that returns with a special return code
		// must be less than 32 bytes
		dyn_return(BR_Link2,false,false);
		cache_block_before_close();
		cache_block_closing(link_blocks[1].cache.start, cache.pos-link_blocks[1].cache.start);
		Codegen::endWrite();

		cache.free_pages=0;
		cache.last_page=0;
		cache.used_pages=0;
		// setup the code pages
		for (i=0;i<CACHE_PAGES;i++) {
			CodePageHandlerDynRec * newpage=new CodePageHandlerDynRec();
			newpage->next=cache.free_pages;
			cache.free_pages=newpage;
		}
		drc_jmp_cache_flush_all(JCFS_OTHER);
	}
	return true;
}

/* The code cache can be lent out as scratch memory while the menu is open (see
 * memmanager.cpp). Everything translated is thrown away first, and ClearRelease()
 * also unpatches the jumps between blocks, which needs the code still in place -
 * so this has to happen before the memory is reused. Afterwards no page holds
 * code and no block is in use, so nothing refers to the memory. The block area
 * carries no data of its own (blocks are described in cache_blocks) and does not
 * include the run/link stubs at the start of the cache, which stay untouched.
 * While lent, the core must not run: CPU_Core_Dynrec_Run() checks. */
static bool cache_lent=false;

static bool cache_lend(Bit8u ** base,size_t * size) {
	if (!cache_initialized || cache_lent || !Codegen::isPlainMemory()) return false;
	while (cache.used_pages) cache.used_pages->ClearRelease();
	drc_jmp_cache_flush_all(JCFS_OTHER);
	cache_lent=true;
	*base=cache_code;
	*size=cache_total;
	return true;
}

static void cache_reclaim(void) {
	cache_lent=false;
}

/* Throws away everything translated, like cache_lend() does before the menu
 * borrows the memory. Needed when the core shuts down for a restart: the new
 * run's memory and page handlers start over, so code translated for the last
 * game must not stay in the cache (it would sit in pages nothing refers to any
 * more, using up the pool of code pages until they are recycled). The menu
 * only flushes when the cache is lent, which is not always possible (Wii U). */
static void cache_flush(void) {
	if (!cache_initialized || cache_lent) return;
	while (cache.used_pages) cache.used_pages->ClearRelease();
}

static void cache_reset(void) {
	while (cache.used_pages) cache.used_pages->ClearRelease();
	CacheBlockDynRec * block=cache.block.first->cache.next;
	while (block) {
		CacheBlockDynRec * nextblock=block->cache.next;
		cache_addunusedblock(block);
		block=nextblock;
	}
	cache.block.first->cache.next=0;
	cache.block.first->cache.size=cache_total;
	cache.block.active=cache.block.first;
	cache.block.running=0;
	drc_jmp_cache_flush_all(JCFS_OTHER);
}

static void cache_close(void) {
	drc_jmp_cache_flush_all(JCFS_OTHER);
/*	for (;;) {
		if (cache.used_pages) {
			CodePageHandler * cpage=cache.used_pages;
			CodePageHandler * npage=cache.used_pages->next;
			cpage->ClearRelease();
			delete cpage;
			cache.used_pages=npage;
		} else break;
	}
	if (cache_blocks != NULL) {
		free(cache_blocks);
		cache_blocks = NULL;
	}
	if (cache_code_start_ptr != NULL) {
		### care: under windows VirtualFree() has to be used if
		###       VirtualAlloc was used for memory allocation
		free(cache_code_start_ptr);
		cache_code_start_ptr = NULL;
	}
	cache_code = NULL;
	cache_code_link_blocks = NULL;
	cache_initialized = false; */
}

