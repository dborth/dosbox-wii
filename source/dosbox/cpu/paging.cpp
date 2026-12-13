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


#include <stdlib.h>
#include <assert.h>
#include <string.h>

#include "dosbox.h"
#include "mem.h"
#include "paging.h"
#include "core_dynrec_nested.h"
#include "callback.h"
#include "regs.h"
#include "lazyflags.h"
#include "cpu.h"
#include "debug.h"
#include "setup.h"
#include "drivers/BulkMemory.h"
#include "vga.h"

extern bool do_pse;
#include "bios_disk.h"

#define LINK_TOTAL		(64*1024)

#define USERWRITE_PROHIBITED			((cpu.cpl&cpu.mpl)==3)


PagingBlock paging;


Bitu PageHandler::readb(PhysPt addr) {
	E_Exit("No byte handler for read from %d",addr);	
	return 0;
}
Bitu PageHandler::readw(PhysPt addr) {
	Bitu ret = (readb(addr+0) << 0);
	ret     |= (readb(addr+1) << 8);
	return ret;
}
Bitu PageHandler::readd(PhysPt addr) {
	Bitu ret = (readb(addr+0) << 0);
	ret     |= (readb(addr+1) << 8);
	ret     |= (readb(addr+2) << 16);
	ret     |= (readb(addr+3) << 24);
	return ret;
}

void PageHandler::writeb(PhysPt addr,Bitu /*val*/) {
	E_Exit("No byte handler for write to %d",addr);	
}

void PageHandler::writew(PhysPt addr,Bitu val) {
	writeb(addr+0,(Bit8u) (val >> 0));
	writeb(addr+1,(Bit8u) (val >> 8));
}
void PageHandler::writed(PhysPt addr,Bitu val) {
	writeb(addr+0,(Bit8u) (val >> 0));
	writeb(addr+1,(Bit8u) (val >> 8));
	writeb(addr+2,(Bit8u) (val >> 16));
	writeb(addr+3,(Bit8u) (val >> 24));
}

HostPt PageHandler::GetHostReadPt(Bitu /*phys_page*/) {
	return 0;
}

HostPt PageHandler::GetHostWritePt(Bitu /*phys_page*/) {
	return 0;
}

bool PageHandler::readb_checked(PhysPt addr, Bit8u * val) {
	*val=(Bit8u)readb(addr);	return false;
}
bool PageHandler::readw_checked(PhysPt addr, Bit16u * val) {
	*val=(Bit16u)readw(addr);	return false;
}
bool PageHandler::readd_checked(PhysPt addr, Bit32u * val) {
	*val=(Bit32u)readd(addr);	return false;
}
bool PageHandler::writeb_checked(PhysPt addr,Bitu val) {
	writeb(addr,val);	return false;
}
bool PageHandler::writew_checked(PhysPt addr,Bitu val) {
	writew(addr,val);	return false;
}
bool PageHandler::writed_checked(PhysPt addr,Bitu val) {
	writed(addr,val);	return false;
}



#if defined(__WIIU__)
#define PAGING_WRITEPROT 1
#if defined(__WIIU__)
bool VGA_DirtyWriteProt(PageHandler *handler, Bitu phys_page);
bool Voodoo_LfbWriteProt(PageHandler *handler, Bitu phys_page);
#endif
static INLINE bool PAGING_WriteProtHook(PageHandler *handler, Bitu phys_page) {
#if defined(__WIIU__)
	if (VGA_DirtyWriteProt(handler, phys_page)) return true;
	if (Voodoo_LfbWriteProt(handler, phys_page)) return true;
#endif
	return false;
}
#endif

struct PF_Entry {
	Bitu cs;
	Bitu eip;
	Bitu page_addr;
	Bitu mpl;
	PhysPt lin_addr;
	Bit64u resolved_at;
	Bit64u created_at;
};

#define PF_QUEUESIZE 48
static struct {
	Bitu used;
	PF_Entry entries[PF_QUEUESIZE];
} pf_queue;

#define PF_RESOLVE_GRACE_STEPS 400000

#define PF_ABANDON_STEPS 1500000
#define PF_ABANDON_MAX_CYCLES 12
static unsigned pf_abandon_cycles = 0;
static PhysPt pf_abandon_lin = 0;

static bool pf_exhausted = false;

static CPU_Decoder * pf_outer_decoder = NULL;

void PAGING_PfUnwindReset(void) {
	pf_queue.used = 0;
	pf_exhausted = false;
	if (pf_outer_decoder) { cpudecoder = pf_outer_decoder; pf_outer_decoder = NULL; }
}

static PhysPt s_ram_top = 0;
static INLINE Bit32u PAGING_ReadTableEntry(PhysPt addr) {
	if (GCC_UNLIKELY(!s_ram_top)) s_ram_top = (PhysPt)MEM_TotalPages() * 4096u;
	if (GCC_UNLIKELY(addr >= s_ram_top)) return 0;
	return phys_readd(addr);
}
static INLINE void PAGING_WriteTableEntry(PhysPt addr,Bit32u val) {
	if (GCC_UNLIKELY(!s_ram_top)) s_ram_top = (PhysPt)MEM_TotalPages() * 4096u;
	if (GCC_UNLIKELY(addr >= s_ram_top)) return;
	phys_writed(addr,val);
}
#define phys_readd(_A) PAGING_ReadTableEntry(_A)
#define phys_writed(_A,_V) PAGING_WriteTableEntry(_A,_V)

#define PF_CORE_MAX_STEPS 8000000
static Bit64u pf_steps = 0;

Bitu   PAGING_PfQueueDepth(void) { return pf_queue.used; }
Bit64u PAGING_PfSteps(void)      { return pf_steps; }

static void PF_DumpChain(const char * why) {
	LOG_MSG("PF resolution aborted (%s)", why);
	for (Bitu i=0;i<pf_queue.used && i<PF_QUEUESIZE;i++)
		LOG_MSG("PFQ[%u] lin=%08X pte=%08X cs=%04X eip=%08X mpl=%u",
		        (unsigned)i, (unsigned)pf_queue.entries[i].lin_addr,
		        (unsigned)pf_queue.entries[i].page_addr,
		        (unsigned)pf_queue.entries[i].cs,
		        (unsigned)pf_queue.entries[i].eip,
		        (unsigned)pf_queue.entries[i].mpl);
}

static void PF_Exhaust(const char * why) {
	pf_exhausted=true;
	PF_DumpChain(why);
	if (DOSBOX_WarmReboot()) {
		LOG_MSG("PF triple fault - warm reboot armed (fires after unwind)");
		return;
	}
	LOG_MSG("PF resolution aborted (%s) — no reset possible, continuing degraded", why);
}

static Bits PageFaultCore(void) {
	if (GCC_UNLIKELY(pf_exhausted)) {
		return -1;
	}
	if (GCC_UNLIKELY(++pf_steps >= PF_CORE_MAX_STEPS)) {
		PF_Exhaust("fault handler step bound reached");
		return -1;
	}
	CPU_CycleLeft+=CPU_Cycles;
	CPU_Cycles=1;
	Bits ret=CPU_Core_Full_Run();
	CPU_CycleLeft+=CPU_Cycles;
	if (ret<0) E_Exit("Got a dosbox close machine in pagefault core?");
	if (ret) 
		return ret;
	if (!pf_queue.used) E_Exit("PF Core without PF");
	PF_Entry * entry=&pf_queue.entries[pf_queue.used-1];
	X86PageEntry pentry;
	pentry.load=PAGING_ReadTableEntry(entry->page_addr);
	if (pentry.block.p) {
		if (!entry->resolved_at) entry->resolved_at = pf_steps;
		if (entry->cs == SegValue(cs) && entry->eip==reg_eip) {
			cpu.mpl=entry->mpl;
			return -1;
		}
		if (pf_steps - entry->resolved_at >= PF_RESOLVE_GRACE_STEPS) {
			LOG(LOG_PAGING,LOG_NORMAL)("PF entry resolved but context abandoned — pop after grace");
			cpu.mpl=entry->mpl;
			return -1;
		}
	}
	else if (pf_steps - entry->created_at >= PF_ABANDON_STEPS) {
		if (entry->lin_addr == pf_abandon_lin) pf_abandon_cycles++;
		else { pf_abandon_lin = entry->lin_addr; pf_abandon_cycles = 1; }
		if (pf_abandon_cycles >= PF_ABANDON_MAX_CYCLES) {
			PF_Exhaust("abandoned fault context (cycles)");
			return -1;
		}
		LOG(LOG_PAGING,LOG_NORMAL)("PF abandoned-context grace pop lin=%X cs=%X eip=%X cycle %u",
			entry->lin_addr,entry->cs,entry->eip,pf_abandon_cycles);
		cpu.mpl=entry->mpl;
		return -1;
	}
	return 0;
}
#if C_DEBUG
Bitu DEBUG_EnableDebugger(void);
#endif

bool first=false;

void PAGING_PageFault(PhysPt lin_addr,Bitu page_addr,Bitu faultcode) {
	struct PFJitScopeClear {
		Bitu old;
		PFJitScopeClear()  : old(drc_jit_active) { drc_jit_active=0; }
		~PFJitScopeClear() { drc_jit_active=old; }
	} _jit_scope_clear;
#if (C_DYNREC)
	struct PFDynrecKeep {
		DynrecNestedKeep k;
		PFDynrecKeep() { CPU_Core_Dynrec_NestedSave(k); }
		~PFDynrecKeep() { CPU_Core_Dynrec_NestedRestore(k); }
	} _dynrec_keep;
#endif
	/* Save the state of the cpu cores */
	LazyFlags old_lflags;
	memcpy(&old_lflags,&lflags,sizeof(LazyFlags));
	CPU_Decoder * old_cpudecoder;
	old_cpudecoder=cpudecoder;
	cpudecoder=&PageFaultCore;
	paging.cr2=lin_addr;
	if (!pf_queue.used) { pf_steps=0; pf_outer_decoder=old_cpudecoder; }
	if (GCC_UNLIKELY(pf_queue.used >= PF_QUEUESIZE)) {
		cpudecoder=old_cpudecoder;
		memcpy(&lflags,&old_lflags,sizeof(LazyFlags));
		PF_Exhaust("nested fault queue full");
		return;
	}
	PF_Entry * entry=&pf_queue.entries[pf_queue.used++];
	LOG(LOG_PAGING,LOG_NORMAL)("PageFault at %X type [%x] queue %d",lin_addr,faultcode,pf_queue.used);
//	LOG_MSG("EAX:%04X ECX:%04X EDX:%04X EBX:%04X",reg_eax,reg_ecx,reg_edx,reg_ebx);
//	LOG_MSG("CS:%04X EIP:%08X SS:%04x SP:%08X",SegValue(cs),reg_eip,SegValue(ss),reg_esp);
	entry->cs=SegValue(cs);
	entry->eip=reg_eip;
	entry->page_addr=page_addr;
	entry->mpl=cpu.mpl;
	entry->lin_addr=lin_addr;
	entry->resolved_at=0;
	entry->created_at=pf_steps;
	cpu.mpl=3;

	CPU_Exception(EXCEPTION_PF,faultcode);
#if C_DEBUG
//	DEBUG_EnableDebugger();
#endif
	for (;;) {
		Bits ret=PageFaultCore();
		if (ret<0) break;
		if (ret>0) {
			if (ret>=CB_MAX) break;
			cpudecoder=old_cpudecoder;
			Bitu cbret=(*CallBack_Handlers[ret])();
			cpudecoder=&PageFaultCore;
			if (cbret) break;
		}
	}
	pf_queue.used--;
	LOG(LOG_PAGING,LOG_NORMAL)("Left PageFault for %x queue %d",lin_addr,pf_queue.used);
	memcpy(&lflags,&old_lflags,sizeof(LazyFlags));
	cpudecoder=old_cpudecoder;
//	LOG_MSG("SS:%04x SP:%08X",SegValue(ss),reg_esp);
}

static INLINE void InitPageUpdateLink(Bitu relink,PhysPt addr) {
	if (relink==0) return;
	if (paging.links.used) {
		if (paging.links.entries[paging.links.used-1]==(addr>>12)) {
			paging.links.used--;
			PAGING_UnlinkPages(addr>>12,1);
		}
	}
	if (relink>1) PAGING_LinkPage_ReadOnly(addr>>12,relink);
}

bool pf_throw_armed=false;
Bitu drc_jit_active=0;
Bitu drc_in_delivery=0;

static INLINE void RaisePageFault(PhysPt lin_addr,PhysPt page_addr,Bitu faultcode) {
	if (GCC_UNLIKELY(CPU_DF_Delivery_In_Progress)) {
		DOSBOX_WarmReboot();
		paging.cr2=lin_addr;
		cpu.exception.which=EXCEPTION_PF;
		cpu.exception.error=faultcode;
#if defined(__WIIU__)
		if (GCC_UNLIKELY(drc_jit_active)) { pf_exhausted=1; return; }
#endif
		throw GuestPageFaultException(lin_addr,faultcode);
	}
	bool on_decode_thread = pf_throw_armed;
	if (GCC_UNLIKELY(on_decode_thread)) {
		paging.cr2=lin_addr;
		cpu.exception.which=EXCEPTION_PF;
		cpu.exception.error=faultcode;
		throw GuestPageFaultException(lin_addr,faultcode);
	}
	PAGING_PageFault(lin_addr,page_addr,faultcode);
}

static INLINE void InitPageCheckPresence(PhysPt lin_addr,bool writing,X86PageEntry& table,X86PageEntry& entry) {
	Bitu lin_page=lin_addr >> 12;
	Bitu d_index=lin_page >> 10;
	Bitu t_index=lin_page & 0x3ff;
	Bitu table_addr=(paging.base.page<<12)+d_index*4;
	table.load=PAGING_ReadTableEntry(table_addr);
	if (GCC_UNLIKELY(pf_exhausted)) {
		table.load = (((Bitu)MEM_TotalPages()-1u)<<12) | 0x07u;
		entry.load = (((Bitu)MEM_TotalPages()-1u)<<12) | 0x07u;
		return;
	}
	if (!table.block.p) {
		LOG(LOG_PAGING,LOG_NORMAL)("NP Table");
		for (int pfr=0; pfr<16 && !table.block.p; pfr++) {
			RaisePageFault(lin_addr,table_addr,
				(writing?0x02:0x00) | (((cpu.cpl&cpu.mpl)==0)?0x00:0x04));
			table.load=PAGING_ReadTableEntry(table_addr);
		}
		if (GCC_UNLIKELY(!table.block.p)) {
			if (GCC_UNLIKELY(pf_exhausted)) {
				table.load = (((Bitu)MEM_TotalPages()-1u)<<12) | 0x07u;
				entry.load = (((Bitu)MEM_TotalPages()-1u)<<12) | 0x07u;
				return;
			}
			E_Exit("Pagefault didn't correct table");
		}
	}
	if (do_pse && table.dirblock.ps) {
		entry.load=table.load;
		entry.block.base=(Bitu)table.dirblock4mb.getBase(lin_page);
		return;
	}
	if (do_pse && table.dirblock.ps) {
		/* 4MB PSE page - no PTE. Synthesize entry from the PDE so the
		 * shared perm/a/d checks and base resolution work unchanged. */
		entry.load=table.load;
		entry.block.base=(Bitu)table.dirblock4mb.getBase(lin_page);
		return;
	}
	Bitu entry_addr=(table.block.base<<12)+t_index*4;
	entry.load=PAGING_ReadTableEntry(entry_addr);
	if (!entry.block.p) {
//		LOG(LOG_PAGING,LOG_NORMAL)("NP Page");
		for (int pfr=0; pfr<16 && !entry.block.p; pfr++) {
			RaisePageFault(lin_addr,entry_addr,
				(writing?0x02:0x00) | (((cpu.cpl&cpu.mpl)==0)?0x00:0x04));
			entry.load=PAGING_ReadTableEntry(entry_addr);
		}
		if (GCC_UNLIKELY(!entry.block.p)) {
			if (GCC_UNLIKELY(pf_exhausted)) {
				entry.load = (((Bitu)MEM_TotalPages()-1u)<<12) | 0x07u;
			} else {
				E_Exit("Pagefault didn't correct page");
			}
		}
	}
}

/* Write entry a/d back - under PSE there is no PTE slot, so the bits
 * fold into the PDE (same bit positions on dirblock4mb). */
static INLINE void InitPage_WriteEntryBits(Bitu lin_page,X86PageEntry& table,X86PageEntry& entry) {
	if (do_pse && table.dirblock.ps) {
		table.dirblock4mb.a=entry.block.a;
		table.dirblock4mb.d=entry.block.d;
		phys_writed((paging.base.page<<12)+(lin_page >> 10)*4,table.load);
	} else {
		phys_writed((table.block.base<<12)+(lin_page & 0x3ff)*4,entry.load);
	}
}
			
static INLINE bool InitPageCheckPresence_CheckOnly(PhysPt lin_addr,bool writing,X86PageEntry& table,X86PageEntry& entry) {
	Bitu lin_page=lin_addr >> 12;
	Bitu d_index=lin_page >> 10;
	Bitu t_index=lin_page & 0x3ff;
	Bitu table_addr=(paging.base.page<<12)+d_index*4;
	table.load=PAGING_ReadTableEntry(table_addr);
	if (!table.block.p) {
		paging.cr2=lin_addr;
		cpu.exception.which=EXCEPTION_PF;
		cpu.exception.error=(writing?0x02:0x00) | (((cpu.cpl&cpu.mpl)==0)?0x00:0x04);
		return false;
	}
	if (do_pse && table.dirblock.ps) {
		entry.load=table.load;
		entry.block.base=(Bitu)table.dirblock4mb.getBase(lin_page);
		return true;
	}
	Bitu entry_addr=(table.block.base<<12)+t_index*4;
	entry.load=PAGING_ReadTableEntry(entry_addr);
	if (!entry.block.p) {
		paging.cr2=lin_addr;
		cpu.exception.which=EXCEPTION_PF;
		cpu.exception.error=(writing?0x02:0x00) | (((cpu.cpl&cpu.mpl)==0)?0x00:0x04);
		return false;
	}
	return true;
}

// check if a user-level memory access would trigger a privilege page fault
static INLINE bool InitPage_CheckUseraccess(Bitu u1,Bitu u2) {
	switch (CPU_ArchitectureType) {
	case CPU_ARCHTYPE_MIXED:
	case CPU_ARCHTYPE_386SLOW:
	case CPU_ARCHTYPE_386FAST:
	default:
		return ((u1)==0) && ((u2)==0);
	case CPU_ARCHTYPE_486OLDSLOW:
	case CPU_ARCHTYPE_486NEWSLOW:
	case CPU_ARCHTYPE_PENTIUMSLOW:
		return ((u1)==0) || ((u2)==0);
	}
}

#if defined(__WIIU__)
static void PAGING_LinkPage_ReadInit(Bitu lin_page,Bitu phys_page);
static void PAGING_AddSupervisorLink(Bitu lin_page);
#endif

class InitPageHandler : public PageHandler {
public:
	InitPageHandler() {
		flags=PFLAG_INIT|PFLAG_NOCODE;
	}
	Bitu readb(PhysPt addr) {
		Bitu needs_reset=InitPage(addr,false);
		Bit8u val=mem_readb(addr);
		InitPageUpdateLink(needs_reset,addr);
		return val;
	}
	Bitu readw(PhysPt addr) {
		Bitu needs_reset=InitPage(addr,false);
		Bit16u val=mem_readw(addr);
		InitPageUpdateLink(needs_reset,addr);
		return val;
	}
	Bitu readd(PhysPt addr) {
		Bitu needs_reset=InitPage(addr,false);
		Bit32u val=mem_readd(addr);
		InitPageUpdateLink(needs_reset,addr);
		return val;
	}
	void writeb(PhysPt addr,Bitu val) {
		Bitu needs_reset=InitPage(addr,true);
		mem_writeb(addr,val);
		InitPageUpdateLink(needs_reset,addr);
	}
	void writew(PhysPt addr,Bitu val) {
		Bitu needs_reset=InitPage(addr,true);
		mem_writew(addr,val);
		InitPageUpdateLink(needs_reset,addr);
	}
	void writed(PhysPt addr,Bitu val) {
		Bitu needs_reset=InitPage(addr,true);
		mem_writed(addr,val);
		InitPageUpdateLink(needs_reset,addr);
	}
	bool readb_checked(PhysPt addr, Bit8u * val) {
		if (InitPageCheckOnly(addr,false)) {
			*val=mem_readb(addr);
			return false;
		} else return true;
	}
	bool readw_checked(PhysPt addr, Bit16u * val) {
		if (InitPageCheckOnly(addr,false)){
			*val=mem_readw(addr);
			return false;
		} else return true;
	}
	bool readd_checked(PhysPt addr, Bit32u * val) {
		if (InitPageCheckOnly(addr,false)) {
			*val=mem_readd(addr);
			return false;
		} else return true;
	}
	bool writeb_checked(PhysPt addr,Bitu val) {
		if (InitPageCheckOnly(addr,true)) {
			mem_writeb(addr,val);
			return false;
		} else return true;
	}
	bool writew_checked(PhysPt addr,Bitu val) {
		if (InitPageCheckOnly(addr,true)) {
			mem_writew(addr,val);
			return false;
		} else return true;
	}
	bool writed_checked(PhysPt addr,Bitu val) {
		if (InitPageCheckOnly(addr,true)) {
			mem_writed(addr,val);
			return false;
		} else return true;
	}
	Bitu InitPage(Bitu lin_addr,bool writing) {
		Bitu lin_page=lin_addr >> 12;
		Bitu phys_page;
		if (paging.enabled) {
			X86PageEntry table;
			X86PageEntry entry;
			InitPageCheckPresence(lin_addr,writing,table,entry);

			// 0: no action
			// 1: can (but currently does not) fail a user-level access privilege check
			// 2: can (but currently does not) fail a write privilege check
			// 3: fails a privilege check
			Bitu priv_check=0;
			if (InitPage_CheckUseraccess(entry.block.us,table.block.us)) {
				if ((cpu.cpl&cpu.mpl)==3) priv_check=3;
				else {
					switch (CPU_ArchitectureType) {
					case CPU_ARCHTYPE_MIXED:
					case CPU_ARCHTYPE_386FAST:
					default:
//						priv_check=0;	// default
						break;
					case CPU_ARCHTYPE_386SLOW:
					case CPU_ARCHTYPE_486OLDSLOW:
					case CPU_ARCHTYPE_486NEWSLOW:
					case CPU_ARCHTYPE_PENTIUMSLOW:
						priv_check=1;
						break;
					}
				}
			}
			if ((entry.block.wr==0) || (table.block.wr==0)) {
				// page is write-protected for user mode
				if (priv_check==0) {
					switch (CPU_ArchitectureType) {
					case CPU_ARCHTYPE_MIXED:
					case CPU_ARCHTYPE_386FAST:
					default:
//						priv_check=0;	// default
						break;
					case CPU_ARCHTYPE_386SLOW:
					case CPU_ARCHTYPE_486OLDSLOW:
					case CPU_ARCHTYPE_486NEWSLOW:
					case CPU_ARCHTYPE_PENTIUMSLOW:
						priv_check=2;
						break;
					}
				}
				// check if actually failing the write-protected check
				if (writing && USERWRITE_PROHIBITED) priv_check=3;
			}
			if (priv_check==3) {
				LOG(LOG_PAGING,LOG_NORMAL)("Page access denied: cpl=%i, %x:%x:%x:%x",
					cpu.cpl,entry.block.us,table.block.us,entry.block.wr,table.block.wr);
				RaisePageFault(lin_addr,(table.block.base<<12)+(lin_page & 0x3ff)*4,0x05 | (writing?0x02:0x00));
				priv_check=0;
			}

			if (!table.block.a) {
				table.block.a=1;		// set page table accessed
				PAGING_WriteTableEntry((paging.base.page<<12)+(lin_page >> 10)*4,table.load);
			}
			if ((!entry.block.a) || (!entry.block.d)) {
				entry.block.a=1;		// set page accessed

				// page is dirty if we're writing to it, or if we're reading but the
				// page will be fully linked so we can't track later writes
				if (writing || (priv_check==0)) entry.block.d=1;		// mark page as dirty

				InitPage_WriteEntryBits(lin_page,table,entry);
			}

			phys_page=entry.block.base;


			// now see how the page should be linked best, if we need to catch privilege
			// checks later on it should be linked as read-only page
			if (priv_check==0) {
				// if reading we could link the page as read-only to later cacth writes,
				// will slow down pretty much but allows catching all dirty events
				PAGING_LinkPage(lin_page,phys_page);
			} else {
				if (priv_check==1) {
#if defined(__WIIU__)
					if (cpu.cpl!=3) {
						const bool was_readable=paging.tlb.read[lin_page]!=0;
						if (entry.block.d) PAGING_LinkPage(lin_page,phys_page);
						else PAGING_LinkPage_ReadInit(lin_page,phys_page);
						if (!(writing && was_readable)) PAGING_AddSupervisorLink(lin_page);
						return 0;
					}
#endif
					PAGING_LinkPage(lin_page,phys_page);
					return 1;
				} else if (writing) {
					PageHandler * handler=MEM_GetPageHandler(phys_page);
					PAGING_LinkPage(lin_page,phys_page);
					if (!(handler->flags & PFLAG_READABLE)) return 1;
					if (!(handler->flags & PFLAG_WRITEABLE)) return 1;
					if (get_tlb_read(lin_addr)!=get_tlb_write(lin_addr)) return 1;
					if (phys_page>1) return phys_page;
					else return 1;
				} else {
					PAGING_LinkPage_ReadOnly(lin_page,phys_page);
				}
			}
		} else {
			if (lin_page<LINK_START) phys_page=paging.firstmb[lin_page];
			else phys_page=lin_page;
			PAGING_LinkPage(lin_page,phys_page);
		}
		return 0;
	}
	bool InitPageCheckOnly(Bitu lin_addr,bool writing) {
		Bitu lin_page=lin_addr >> 12;
		if (paging.enabled) {
			X86PageEntry table;
			X86PageEntry entry;
			if (!InitPageCheckPresence_CheckOnly(lin_addr,writing,table,entry)) return false;

			if (!USERWRITE_PROHIBITED) return true;

			if (InitPage_CheckUseraccess(entry.block.us,table.block.us) ||
					(((entry.block.wr==0) || (table.block.wr==0)) && writing)) {
				LOG(LOG_PAGING,LOG_NORMAL)("Page access denied: cpl=%i, %x:%x:%x:%x",
					cpu.cpl,entry.block.us,table.block.us,entry.block.wr,table.block.wr);
				paging.cr2=lin_addr;
				cpu.exception.which=EXCEPTION_PF;
				cpu.exception.error=0x05 | (writing?0x02:0x00);
				return false;
			}
		} else {
			Bitu phys_page;
			if (lin_page<LINK_START) phys_page=paging.firstmb[lin_page];
			else phys_page=lin_page;
			PAGING_LinkPage(lin_page,phys_page);
		}
		return true;
	}
	void InitPageForced(Bitu lin_addr) {
		Bitu lin_page=lin_addr >> 12;
		Bitu phys_page;
		if (paging.enabled) {
			X86PageEntry table;
			X86PageEntry entry;
			InitPageCheckPresence(lin_addr,false,table,entry);

			if (!table.block.a) {
				table.block.a=1;		//Set access
				PAGING_WriteTableEntry((paging.base.page<<12)+(lin_page >> 10)*4,table.load);
			}
			if (!entry.block.a) {
				entry.block.a=1;					//Set access
				InitPage_WriteEntryBits(lin_page,table,entry);
			}
			phys_page=entry.block.base;
			// maybe use read-only page here if possible
		} else {
			if (lin_page<LINK_START) phys_page=paging.firstmb[lin_page];
			else phys_page=lin_page;
		}
		PAGING_LinkPage(lin_page,phys_page);
	}
};

class InitPageUserROHandler : public PageHandler {
public:
	InitPageUserROHandler() {
		flags=PFLAG_INIT|PFLAG_NOCODE;
	}
	void writeb(PhysPt addr,Bitu val) {
		InitPage(addr,(Bit8u)(val&0xff));
		host_writeb(get_tlb_read(addr)+addr,(Bit8u)(val&0xff));
	}
	void writew(PhysPt addr,Bitu val) {
		InitPage(addr,(Bit16u)(val&0xffff));
		host_writew(get_tlb_read(addr)+addr,(Bit16u)(val&0xffff));
	}
	void writed(PhysPt addr,Bitu val) {
		InitPage(addr,(Bit32u)val);
		host_writed(get_tlb_read(addr)+addr,(Bit32u)val);
	}
	bool writeb_checked(PhysPt addr,Bitu val) {
		Bitu writecode=InitPageCheckOnly(addr,(Bit8u)(val&0xff));
		if (writecode) {
			HostPt tlb_addr;
			if (writecode>1) tlb_addr=get_tlb_read(addr);
			else tlb_addr=get_tlb_write(addr);
			host_writeb(tlb_addr+addr,(Bit8u)(val&0xff));
			return false;
		}
		return true;
	}
	bool writew_checked(PhysPt addr,Bitu val) {
		Bitu writecode=InitPageCheckOnly(addr,(Bit16u)(val&0xffff));
		if (writecode) {
			HostPt tlb_addr;
			if (writecode>1) tlb_addr=get_tlb_read(addr);
			else tlb_addr=get_tlb_write(addr);
			host_writew(tlb_addr+addr,(Bit16u)(val&0xffff));
			return false;
		}
		return true;
	}
	bool writed_checked(PhysPt addr,Bitu val) {
		Bitu writecode=InitPageCheckOnly(addr,(Bit32u)val);
		if (writecode) {
			HostPt tlb_addr;
			if (writecode>1) tlb_addr=get_tlb_read(addr);
			else tlb_addr=get_tlb_write(addr);
			host_writed(tlb_addr+addr,(Bit32u)val);
			return false;
		}
		return true;
	}
	void InitPage(Bitu lin_addr,Bitu val) {
		Bitu lin_page=lin_addr >> 12;
		Bitu phys_page;
		if (paging.enabled) {
			if (!USERWRITE_PROHIBITED) return;

			X86PageEntry table;
			X86PageEntry entry;
			InitPageCheckPresence(lin_addr,true,table,entry);

			LOG(LOG_PAGING,LOG_NORMAL)("Page access denied: cpl=%i, %x:%x:%x:%x",
				cpu.cpl,entry.block.us,table.block.us,entry.block.wr,table.block.wr);
			RaisePageFault(lin_addr,(table.block.base<<12)+(lin_page & 0x3ff)*4,0x07);

			if (!table.block.a) {
				table.block.a=1;		//Set access
				PAGING_WriteTableEntry((paging.base.page<<12)+(lin_page >> 10)*4,table.load);
			}
			if ((!entry.block.a) || (!entry.block.d)) {
				entry.block.a=1;	//Set access
				entry.block.d=1;	//Set dirty
				InitPage_WriteEntryBits(lin_page,table,entry);
			}
			phys_page=entry.block.base;
			PAGING_LinkPage(lin_page,phys_page);
		} else {
			if (lin_page<LINK_START) phys_page=paging.firstmb[lin_page];
			else phys_page=lin_page;
			PAGING_LinkPage(lin_page,phys_page);
		}
	}
	Bitu InitPageCheckOnly(Bitu lin_addr,Bitu val) {
		Bitu lin_page=lin_addr >> 12;
		if (paging.enabled) {
			if (!USERWRITE_PROHIBITED) return 2;

			X86PageEntry table;
			X86PageEntry entry;
			if (!InitPageCheckPresence_CheckOnly(lin_addr,true,table,entry)) return 0;

			if (InitPage_CheckUseraccess(entry.block.us,table.block.us) || (((entry.block.wr==0) || (table.block.wr==0)))) {
				LOG(LOG_PAGING,LOG_NORMAL)("Page access denied: cpl=%i, %x:%x:%x:%x",
					cpu.cpl,entry.block.us,table.block.us,entry.block.wr,table.block.wr);
				paging.cr2=lin_addr;
				cpu.exception.which=EXCEPTION_PF;
				cpu.exception.error=0x07;
				return 0;
			}
			PAGING_LinkPage(lin_page,entry.block.base);
		} else {
			Bitu phys_page;
			if (lin_page<LINK_START) phys_page=paging.firstmb[lin_page];
			else phys_page=lin_page;
			PAGING_LinkPage(lin_page,phys_page);
		}
		return 1;
	}
	void InitPageForced(Bitu lin_addr) {
		Bitu lin_page=lin_addr >> 12;
		Bitu phys_page;
		if (paging.enabled) {
			X86PageEntry table;
			X86PageEntry entry;
			InitPageCheckPresence(lin_addr,true,table,entry);

			if (!table.block.a) {
				table.block.a=1;		//Set access
				PAGING_WriteTableEntry((paging.base.page<<12)+(lin_page >> 10)*4,table.load);
			}
			if (!entry.block.a) {
				entry.block.a=1;	//Set access
				InitPage_WriteEntryBits(lin_page,table,entry);
			}
			phys_page=entry.block.base;
		} else {
			if (lin_page<LINK_START) phys_page=paging.firstmb[lin_page];
			else phys_page=lin_page;
		}
		PAGING_LinkPage(lin_page,phys_page);
	}
};


bool PAGING_MakePhysPage(Bitu & page) {
	if (paging.enabled) {
		Bitu d_index=page >> 10;
		Bitu t_index=page & 0x3ff;
		X86PageEntry table;
		table.load=PAGING_ReadTableEntry((paging.base.page<<12)+d_index*4);
		if (!table.block.p) return false;
		if (do_pse && table.dirblock.ps) {
			page=(Bitu)table.dirblock4mb.getBase(page);
			return true;
		}
		X86PageEntry entry;
		entry.load=PAGING_ReadTableEntry((table.block.base<<12)+t_index*4);
		if (!entry.block.p) return false;
		page=entry.block.base;
	} else {
		if (page<LINK_START) page=paging.firstmb[page];
		//Else keep it the same
	}
	return true;
}

static InitPageHandler init_page_handler;
static InitPageUserROHandler init_page_handler_userro;

#if defined(__WIIU__)
Bitu paging_suplinks=0;
static Bit32u suplink_pages[PAGING_LINKS];
static Bitu suplink_mark=0;

static void PAGING_LinkPage_ReadInit(Bitu lin_page,Bitu phys_page) {
	PAGING_LinkPage(lin_page,phys_page);
	paging.tlb.write[lin_page]=0;
	paging.tlb.writehandler[lin_page]=&init_page_handler;
}

static void PAGING_AddSupervisorLink(Bitu lin_page) {
	if (paging_suplinks>=PAGING_LINKS) {
		LOG(LOG_PAGING,LOG_NORMAL)("Supervisor link list full, dropping it");
		PAGING_DropSupervisorLinks();
	}
	if (!paging_suplinks) suplink_mark=paging.links.used ? paging.links.used-1 : 0;
	suplink_pages[paging_suplinks++]=(Bit32u)lin_page;
}

void PAGING_DropSupervisorLinks(void) {
	for (Bitu i=0;i<paging_suplinks;i++) {
		const Bitu page=suplink_pages[i];
		paging.tlb.read[page]=0;
		paging.tlb.write[page]=0;
		paging.tlb.readhandler[page]=&init_page_handler;
		paging.tlb.writehandler[page]=&init_page_handler;
	}
	paging_suplinks=0;
	if (suplink_mark>paging.links.used) suplink_mark=paging.links.used;
	Bitu w=suplink_mark;
	for (Bitu r=suplink_mark;r<paging.links.used;r++) {
		const Bit32u p=paging.links.entries[r];
		if (paging.tlb.readhandler[p]!=&init_page_handler) paging.links.entries[w++]=p;
	}
	paging.links.used=w;
	CPU_Core_Dynrec_JmpCacheFlush(JCFS_UNLINK);
}
#endif


Bitu PAGING_GetDirBase(void) {
	return paging.cr3;
}

bool PAGING_ForcePageInit(Bitu lin_addr) {
	PageHandler * handler=get_tlb_readhandler(lin_addr);
	if (handler==&init_page_handler) {
		init_page_handler.InitPageForced(lin_addr);
		return true;
	} else if (handler==&init_page_handler_userro) {
		PAGING_UnlinkPages(lin_addr>>12,1);
		init_page_handler_userro.InitPageForced(lin_addr);
		return true;
	}
	return false;
}

bool PAGING_RangeIdentity(Bitu lin_page,Bitu count) {
	if (!paging.enabled) return true;
	const Bitu ram_top=(Bitu)MEM_TotalPages() << 12;
	if (paging.base.addr+4096>ram_top) return false;
	for (Bitu p=lin_page;p<lin_page+count;p++) {
		X86PageEntry pde,pte;
		pde.load=phys_readd(paging.base.addr+(p >> 10)*4);
		if (!pde.block.p || !pde.block.wr || !pde.block.us) return false;
		if (do_pse && pde.dirblock.ps) return false;
		const Bitu table=(Bitu)pde.block.base << 12;
		if (table+4096>ram_top) return false;
		pte.load=phys_readd(table+(p & 0x3ff)*4);
		if (!pte.block.p || !pte.block.wr || !pte.block.us || !pte.block.d) return false;
		if (pte.block.base!=p) return false;
	}
	return true;
}

static bool s_a0_identity=false;
static void PAGING_RecomputeA0Identity(void) {
	s_a0_identity=paging.enabled && PAGING_RangeIdentity(0xA0,16);
}
bool PAGING_A0Identity(void) { return s_a0_identity; }

void PAGING_InitTLB(void) {
	if (!paging.tlb.read) {
		/* One block for all five arrays; pointer-sized arrays first so every
		   array stays naturally aligned behind a suitably aligned base. */
		const size_t bytes=(size_t)TLB_SIZE*(2*sizeof(HostPt)+2*sizeof(PageHandler *)+sizeof(Bit32u));
		Bit8u * mem=(Bit8u *)BulkMemory::allocate(bytes);
		if (!mem) E_Exit("Can't allocate paging TLB (%d MB)",(int)(bytes/(1024*1024)));
		paging.tlb.read=(HostPt *)mem;						mem+=TLB_SIZE*sizeof(HostPt);
		paging.tlb.write=(HostPt *)mem;						mem+=TLB_SIZE*sizeof(HostPt);
		paging.tlb.readhandler=(PageHandler **)mem;			mem+=TLB_SIZE*sizeof(PageHandler *);
		paging.tlb.writehandler=(PageHandler **)mem;		mem+=TLB_SIZE*sizeof(PageHandler *);
		paging.tlb.phys_page=(Bit32u *)mem;
	}
	for (Bitu i=0;i<TLB_SIZE;i++) {
		paging.tlb.read[i]=0;
		paging.tlb.write[i]=0;
		paging.tlb.readhandler[i]=&init_page_handler;
		paging.tlb.writehandler[i]=&init_page_handler;
	}
	paging.links.used=0;
#if defined(__WIIU__)
	paging_suplinks=0;
#endif
}

static void PAGING_ClearTLBEntries(void) {
	Bit32u * entries=&paging.links.entries[0];
	for (;paging.links.used>0;paging.links.used--) {
		Bitu page=*entries++;
		paging.tlb.read[page]=0;
		paging.tlb.write[page]=0;
		paging.tlb.readhandler[page]=&init_page_handler;
		paging.tlb.writehandler[page]=&init_page_handler;
	}
	paging.links.used=0;
#if defined(__WIIU__)
	paging_suplinks=0;
#endif
	if (paging.enabled) {
		PAGING_RecomputeA0Identity();
		WIIU_VGA_Fastwrite_Refresh();
	}
}

void PAGING_ClearTLB(void) {
	CPU_Core_Dynrec_JmpCacheFlush(JCFS_CLEARTLB);
	PAGING_ClearTLBEntries();
}

void PAGING_ClearTLBKeepJC(void) {
	CPU_Core_Dynrec_JmpCacheFlush(JCFS_CLEARTLB);
	PAGING_ClearTLBEntries();
}

void PAGING_UnlinkPages(Bitu lin_page,Bitu pages) {
	CPU_Core_Dynrec_JmpCacheFlush(JCFS_UNLINK);
	for (;pages>0;pages--) {
		paging.tlb.read[lin_page]=0;
		paging.tlb.write[lin_page]=0;
		paging.tlb.readhandler[lin_page]=&init_page_handler;
		paging.tlb.writehandler[lin_page]=&init_page_handler;
		lin_page++;
	}
}

void PAGING_MapPage(Bitu lin_page,Bitu phys_page) {
	CPU_Core_Dynrec_JmpCacheFlush(JCFS_MAPPAGE);
	if (lin_page<LINK_START) {
		paging.firstmb[lin_page]=phys_page;
		paging.tlb.read[lin_page]=0;
		paging.tlb.write[lin_page]=0;
		paging.tlb.readhandler[lin_page]=&init_page_handler;
		paging.tlb.writehandler[lin_page]=&init_page_handler;
	} else {
		PAGING_LinkPage(lin_page,phys_page);
	}
}

void PAGING_LinkPage(Bitu lin_page,Bitu phys_page) {
	PageHandler * handler=MEM_GetPageHandler(phys_page);
	Bitu lin_base=lin_page << 12;
	if (lin_page>=TLB_SIZE || phys_page>=TLB_SIZE) 
		E_Exit("Illegal page");

	if (paging.links.used>=PAGING_LINKS) {
		LOG(LOG_PAGING,LOG_NORMAL)("Not enough paging links, resetting cache");
		PAGING_ClearTLBKeepJC();
	}

	paging.tlb.phys_page[lin_page]=phys_page;
	if (handler->flags & PFLAG_READABLE) paging.tlb.read[lin_page]=handler->GetHostReadPt(phys_page)-lin_base;
	else paging.tlb.read[lin_page]=0;
	if (handler->flags & PFLAG_WRITEABLE) paging.tlb.write[lin_page]=handler->GetHostWritePt(phys_page)-lin_base;
	else paging.tlb.write[lin_page]=0;
#if defined(PAGING_WRITEPROT)
	if (paging.tlb.write[lin_page] && PAGING_WriteProtHook(handler, phys_page))
		paging.tlb.write[lin_page]=0;
#endif

	paging.links.entries[paging.links.used++]=lin_page;
	paging.tlb.readhandler[lin_page]=handler;
	paging.tlb.writehandler[lin_page]=handler;
}

void PAGING_LinkPage_ReadOnly(Bitu lin_page,Bitu phys_page) {
	PageHandler * handler=MEM_GetPageHandler(phys_page);
	Bitu lin_base=lin_page << 12;
	if (lin_page>=TLB_SIZE || phys_page>=TLB_SIZE) 
		E_Exit("Illegal page");

	if (paging.links.used>=PAGING_LINKS) {
		LOG(LOG_PAGING,LOG_NORMAL)("Not enough paging links, resetting cache");
		PAGING_ClearTLBKeepJC();
	}

	paging.tlb.phys_page[lin_page]=phys_page;
	if (handler->flags & PFLAG_READABLE) paging.tlb.read[lin_page]=handler->GetHostReadPt(phys_page)-lin_base;
	else paging.tlb.read[lin_page]=0;
	paging.tlb.write[lin_page]=0;

	paging.links.entries[paging.links.used++]=lin_page;
	paging.tlb.readhandler[lin_page]=handler;
	paging.tlb.writehandler[lin_page]=&init_page_handler_userro;
}

#if defined(PAGING_WRITEPROT)
void PAGING_ReprotectWrites(PageHandler *handler) {
	for (Bitu i = 0; i < paging.links.used; i++) {
		const PhysPt lin = (PhysPt)paging.links.entries[i] << 12;
		if (get_tlb_writehandler(lin) == handler &&
		    PAGING_WriteProtHook(handler, PAGING_TlbPhysPage(lin)))
			PAGING_TlbWriteClear(lin);
	}
}
#endif




static bool PAGING_VerifyIdentityMapping(void) {
	const Bitu total_pages=MEM_TotalPages();
	if (!total_pages) return false;
	const Bitu ram_top=total_pages << 12;
	const Bitu dir_base=paging.base.page << 12;
	if (dir_base+4096>ram_top) return false;
	for (Bitu lin_page=0x200;lin_page<total_pages;) {
		const Bitu d_index=lin_page >> 10;
		X86PageEntry pde;
		pde.load=phys_readd(dir_base+d_index*4);
		if (!pde.block.p) {
			lin_page=(d_index+1) << 10;
			continue;
		}
		if (do_pse && pde.dirblock.ps) {
			if (pde.dirblock4mb.base22!=(d_index & 0x3ff)) return false;
			lin_page=(d_index+1) << 10;
			continue;
		}
		const Bitu table_base=pde.block.base << 12;
		if (table_base+4096>ram_top) return false;
		Bitu t_end=0x400;
		if ((d_index << 10)+t_end>total_pages) t_end=total_pages-(d_index << 10);
		for (Bitu t=lin_page & 0x3ff;t<t_end;t++) {
			X86PageEntry pte;
			pte.load=phys_readd(table_base+t*4);
			if (!pte.block.p) continue;
			if (pte.block.base!=(d_index << 10)+t) return false;
		}
		lin_page=(d_index+1) << 10;
	}
	return true;
}

bool PAGING_IdentityMapped(void) {
	if (!paging.enabled) return false;
	if (paging.identity_cr3==paging.cr3) return paging.identity_mapped;
	paging.identity_mapped=PAGING_VerifyIdentityMapping();
	paging.identity_cr3=paging.cr3;
	return paging.identity_mapped;
}

void PAGING_SetDirBase(Bitu cr3) {
	paging.cr3=cr3;
	
	paging.base.page=cr3 >> 12;
	paging.base.addr=cr3 & ~4095;
	if (paging.identity_cr3!=cr3) {
		paging.identity_cr3=~cr3;
		paging.identity_mapped=false;
		WIIU_VGA_Fastwrite_Refresh();
	}
//	LOG(LOG_PAGING,LOG_NORMAL)("CR3:%X Base %X",cr3,paging.base.page);
	if (paging.enabled) {
		PAGING_ClearTLB();
	}
}

void PAGING_Enable(bool enabled) {
	/* If paging is disabled, we work from a default paging table */
	if (paging.enabled==enabled) return;
	paging.enabled=enabled;
	if (!pf_queue.used) pf_exhausted=false;
	CPU_Core_Dynrec_JmpCacheFlush(JCFS_ENABLE);
	if (enabled) {
//		LOG(LOG_PAGING,LOG_NORMAL)("Enabled");
		PAGING_SetDirBase(paging.cr3);
	}
	PAGING_ClearTLB();
	WIIU_VGA_Fastwrite_Refresh();
}

bool PAGING_Enabled(void) {
	return paging.enabled;
}

class PAGING:public Module_base{
public:
	PAGING(Section* configuration):Module_base(configuration){
		/* Setup default Page Directory, force it to update */
		paging.cr2=0;paging.cr3=0;paging.base.page=0;paging.base.addr=0;	/* a first boot's registers */
		paging.enabled=false;
		paging.identity_mapped=false;
		paging.identity_cr3=0;
		PAGING_InitTLB();
		Bitu i;
		for (i=0;i<LINK_START;i++) {
			paging.firstmb[i]=i;
		}
		pf_queue.used=0;
		pf_exhausted=false;
	}
	~PAGING(){}
};

static PAGING* test;
void PAGING_UnlinkPhysAliases(Bitu phys_page,Bitu except_lin_page) {
	const Bitu used=paging.links.used;
	for (Bitu i=0;i<used;i++) {
		const Bitu lp=paging.links.entries[i];
		if (lp==except_lin_page) continue;
		if ((PAGING_GetPhysicalPage(lp<<12)>>12)!=phys_page) continue;
		PAGING_UnlinkPages(lp,1);
	}
}

void PAGING_Init(Section * sec) {
	test = new PAGING(sec);
}
