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



/*
	This file provides some definitions and basic level functions
	that use code generating functions from risc_?.h
	Important is the function call generation including parameter
	loading, the effective address calculation and the memory
	access functions.
*/


// instructions that use one operand
enum SingleOps {
	SOP_INC,SOP_DEC,
	SOP_NOT,SOP_NEG
};

// instructions that use two operand
enum DualOps {
	DOP_ADD,DOP_ADC,
	DOP_SUB,DOP_SBB,
	DOP_CMP,DOP_XOR,
	DOP_AND,DOP_OR,
	DOP_TEST,
	DOP_MOV,
	DOP_XCHG
};

// shift and rotate functions
enum ShiftOps {
	SHIFT_ROL,SHIFT_ROR,
	SHIFT_RCL,SHIFT_RCR,
	SHIFT_SHL,SHIFT_SHR,
	SHIFT_SAL,SHIFT_SAR
};

// branch conditions
enum BranchTypes {
	BR_O,BR_NO,BR_B,BR_NB,
	BR_Z,BR_NZ,BR_BE,BR_NBE,
	BR_S,BR_NS,BR_P,BR_NP,
	BR_L,BR_NL,BR_LE,BR_NLE
};

// string instructions
enum StringOps {
	STR_OUTSB=0,STR_OUTSW,STR_OUTSD,
	STR_INSB=4,STR_INSW,STR_INSD,
	STR_MOVSB=8,STR_MOVSW,STR_MOVSD,
	STR_LODSB=12,STR_LODSW,STR_LODSD,
	STR_STOSB=16,STR_STOSW,STR_STOSD,
	STR_SCASB=20,STR_SCASW,STR_SCASD,
	STR_CMPSB=24,STR_CMPSW,STR_CMPSD
};

// repeat prefix type (for string operations)
enum REP_Type {
	REP_NONE=0,REP_NZ,REP_Z
};

// loop type
enum LoopTypes {
	LOOP_NONE,LOOP_NE,LOOP_E,LOOP_JCXZ
};

// rotate operand type
enum grp2_types {
	grp2_1,grp2_imm,grp2_cl
};

// opcode mapping for group1 instructions
static DualOps grp1_table[8]={
	DOP_ADD,DOP_OR,DOP_ADC,DOP_SBB,DOP_AND,DOP_SUB,DOP_XOR,DOP_CMP
};


// decoding information used during translation of a code block
static struct DynDecode {
	PhysPt code;			// pointer to next byte in the instruction stream
	PhysPt code_start;		// pointer to the start of the current code block
	PhysPt op_start;		// pointer to the start of the current instruction
	bool big_op;			// operand modifier
	bool big_addr;			// address modifier
	REP_Type rep;			// current repeat prefix
	Bitu cycles;			// number cycles used by currently translated code
	bool seg_prefix_used;	// segment overridden
	Bit8u seg_prefix;		// segment prefix (if seg_prefix_used==true)

	// block that contains the first instruction translated
	CacheBlockDynRec * block;
	// block that contains the current byte of the instruction stream
	CacheBlockDynRec * active_block;

	// the active page (containing the current byte of the instruction stream)
	struct {
		CodePageHandlerDynRec * code;
		Bitu index;		// index to the current byte of the instruction stream
		Bit8u * wmap;	// write map that indicates code presence for every byte of this page
		Bit8u * invmap;	// invalidation map
		Bitu first;		// page number 
	} page;

	bool page_abort;
	Bit8u * op_cache_pos;

	// modrm state of the current instruction (if used)
	struct {
//		Bitu val;
		Bitu mod;
		Bitu rm;
		Bitu reg;
	} modrm;

#define CC_FUSION_NONE ((Bitu)~0u)
	Bitu cc_fusion_op;
	Bit8u cc_fusion_width;
	Bitu cc_fusion_cycle;
	Bit8u* cc_fusion_call_pos;

	bool ds_local_valid;

	Bit8u * loop_head_pos;
	Bitu    loop_head_cycles;
	bool    backedge_taken;
	bool    jmp_followed;
	Bit8u   mem_cls;
} decode;

#define DECODE_FLAT()     (decode.mem_cls ? decode.mem_cls == 1 : !paging.enabled)
#define DECODE_IDENTITY() (decode.mem_cls ? decode.mem_cls == 2 \
                           : (paging.enabled && PAGING_IdentityMapped()))

static bool MakeCodePage(Bitu lin_addr,CodePageHandlerDynRec * &cph) {
	Bit8u rdval;
	const Bitu cflag = cpu.code.big ? PFLAG_HASCODE32:PFLAG_HASCODE16;
	//Ensure page contains memory:
	if (GCC_UNLIKELY(mem_readb_checked(lin_addr,&rdval))) return true;

	PageHandler * handler=get_tlb_readhandler(lin_addr);
	if (handler->flags & PFLAG_HASCODE) {
		// this is a codepage handler, make sure it matches current code size
		cph=(CodePageHandlerDynRec *)handler;
		if (handler->flags & cflag) return false;
		// wrong code size/stale dynamic code, drop it
		cph->ClearRelease();
		cph=0;
		// handler was changed, refresh
		handler=get_tlb_readhandler(lin_addr);
	}
	if (handler->flags & PFLAG_NOCODE) {
		if (PAGING_ForcePageInit(lin_addr)) {
			handler=get_tlb_readhandler(lin_addr);
			if (handler->flags & PFLAG_HASCODE) {
				cph=(CodePageHandlerDynRec *)handler;
				if (handler->flags & cflag) return false;
				cph->ClearRelease();
				cph=0;
				handler=get_tlb_readhandler(lin_addr);
			}
		}
		if (handler->flags & PFLAG_NOCODE) {
			LOG_MSG("DYNREC:Can't run code in this page");
			cph=0;
			return false;
		}
	} 
	Bitu lin_page=lin_addr>>12;
	Bitu phys_page=lin_page;
	// find the physical page that the linear page is mapped to
	if (!PAGING_MakePhysPage(phys_page)) {
		LOG_MSG("DYNREC:Can't find physpage");
		cph=0;
		return false;
	}
	// find a free CodePage
	if (!cache.free_pages) {
		if (cache.used_pages!=decode.page.code) cache.used_pages->ClearRelease();
		else {
			// try another page to avoid clearing our source-crosspage
			if ((cache.used_pages->next) && (cache.used_pages->next!=decode.page.code))
				cache.used_pages->next->ClearRelease();
			else {
				LOG_MSG("DYNREC:Invalid cache links");
				cache.used_pages->ClearRelease();
			}
		}
	}
	CodePageHandlerDynRec * cpagehandler=cache.free_pages;
	cache.free_pages=cache.free_pages->next;

	// adjust previous and next page pointer
	cpagehandler->prev=cache.last_page;
	cpagehandler->next=0;
	if (cache.last_page) cache.last_page->next=cpagehandler;
	cache.last_page=cpagehandler;
	if (!cache.used_pages) cache.used_pages=cpagehandler;

	// initialize the code page handler and add the handler to the memory page
	cpagehandler->SetupAt(phys_page,handler);
	MEM_SetPageHandler(phys_page,1,cpagehandler);
	PAGING_UnlinkPages(lin_page,1);
#if defined(__WIIU__)
	if (paging.enabled) {
		PAGING_UnlinkPhysAliases(phys_page,lin_page);
	}
#endif
	cph=cpagehandler;
	return false;
}

static Bit8u decode_dead_wmap[8192];
static Bit8u decode_dead_invmap[8192];

static bool decode_make_code_page(Bitu faddr,CodePageHandlerDynRec * &cph) {
	if (GCC_UNLIKELY(MakeCodePage(faddr,cph))) {
		if (GCC_UNLIKELY(MakeCodePage(faddr,cph))) return false;
	}
	return cph != 0;
}

static bool decode_nextpage_ok(void) {
	Bitu faddr=(decode.page.first+1) << 12;
	CodePageHandlerDynRec * np=0;
	if (!MEM_LinReadableNoFault((PhysPt)faddr,cpu.cpl==3)) return false;
	mem_readb(faddr);
	if (GCC_UNLIKELY(MakeCodePage(faddr,np)))
		(void)MakeCodePage(faddr,np);
	return np != 0;
}

static void decode_advancepage(void) {
	if (GCC_UNLIKELY(decode.page_abort)) return;
	// Advance to the next page
	decode.active_block->page.end=4095;
	// trigger possible page fault here
	decode.page.first++;
	Bitu faddr=decode.page.first << 12;
	mem_readb(faddr);
	if (GCC_UNLIKELY(!decode_make_code_page(faddr,decode.page.code))) {
		decode.page_abort=true;
		decode.page.wmap=decode_dead_wmap;
		decode.page.invmap=decode_dead_invmap;
		decode.page.index=0;
		return;
	}
	CacheBlockDynRec * newblock=cache_getblock();
	decode.active_block->crossblock=newblock;
	newblock->crossblock=decode.active_block;
	decode.active_block=newblock;
	decode.active_block->page.start=0;
	decode.page.code->AddCrossBlock(decode.active_block);
	decode.page.wmap=decode.page.code->write_map;
	decode.page.invmap=decode.page.code->invalidation_map;
	decode.page.index=0;
}

// fetch the next byte of the instruction stream
static Bit8u decode_fetchb(void) {
	if (GCC_UNLIKELY(decode.page_abort)) return 0;
	if (GCC_UNLIKELY(decode.page.index>=4096)) {
		decode_advancepage();
	}
	decode.page.wmap[decode.page.index]+=0x01;
	decode.page.index++;
	decode.code+=1;
	return mem_readb(decode.code-1);
}
// fetch the next word of the instruction stream
static Bit16u decode_fetchw(void) {
	if (GCC_UNLIKELY(decode.page.index>=4095)) {
   		Bit16u val=decode_fetchb();
		val|=decode_fetchb() << 8;
		return val;
	}
	*(Bit16u *)&decode.page.wmap[decode.page.index]+=0x0101;
	decode.code+=2;decode.page.index+=2;
	return mem_readw(decode.code-2);
}
// fetch the next dword of the instruction stream
static Bit32u decode_fetchd(void) {
	if (GCC_UNLIKELY(decode.page.index>=4093)) {
   		Bit32u val=decode_fetchb();
		val|=decode_fetchb() << 8;
		val|=decode_fetchb() << 16;
		val|=decode_fetchb() << 24;
		return val;
        /* Advance to the next page */
	}
	*(Bit32u *)&decode.page.wmap[decode.page.index]+=0x01010101;
	decode.code+=4;decode.page.index+=4;
	return mem_readd(decode.code-4);
}

#define START_WMMEM 64

// adjust writemap mask to care for map holes due to special
// codefetch functions
static void INLINE decode_increase_wmapmask(Bitu size) {
	Bitu mapidx;
	CacheBlockDynRec* activecb=decode.active_block; 
	if (GCC_UNLIKELY(!activecb->cache.wmapmask)) {
		// no mask memory yet allocated, start with a small buffer
		activecb->cache.wmapmask=(Bit8u*)malloc(START_WMMEM);
		memset(activecb->cache.wmapmask,0,START_WMMEM);
		activecb->cache.maskstart=decode.page.index;	// start of buffer is current code position
		activecb->cache.masklen=START_WMMEM;
		mapidx=0;
	} else {
		mapidx=decode.page.index-activecb->cache.maskstart;
		if (GCC_UNLIKELY(mapidx+size>=activecb->cache.masklen)) {
			// mask buffer too small, increase
			Bitu newmasklen=activecb->cache.masklen*4;
			if (newmasklen<mapidx+size) newmasklen=((mapidx+size)&~3)*2;
			Bit8u* tempmem=(Bit8u*)malloc(newmasklen);
			memset(tempmem,0,newmasklen);
			memcpy(tempmem,activecb->cache.wmapmask,activecb->cache.masklen);
			free(activecb->cache.wmapmask);
			activecb->cache.wmapmask=tempmem;
			activecb->cache.masklen=newmasklen;
		}
	}
	// update mask entries
	switch (size) {
		case 1 : activecb->cache.wmapmask[mapidx]+=0x01; break;
		case 2 : (*(Bit16u*)&activecb->cache.wmapmask[mapidx])+=0x0101; break;
		case 4 : (*(Bit32u*)&activecb->cache.wmapmask[mapidx])+=0x01010101; break;
	}
}

// fetch a byte, val points to the code location if possible,
// otherwise val contains the current value read from the position
static bool decode_fetchb_imm(Bitu & val) {
	if (GCC_UNLIKELY(decode.page.index>=4096)) {
		decode_advancepage();
	}
	// see if position is directly accessible
	if (decode.page.invmap != NULL) {
		if (decode.page.invmap[decode.page.index] == 0) {
			// position not yet modified
			val=(Bit32u)decode_fetchb();
			return false;
		}

		HostPt tlb_addr=get_tlb_read(decode.code);
		if (tlb_addr) {
			val=(Bitu)(tlb_addr+decode.code);
			decode_increase_wmapmask(1);
			decode.code++;
			decode.page.index++;
			return true;
		}
	}
	// first time decoding or not directly accessible, just fetch the value
	val=(Bit32u)decode_fetchb();
	return false;
}

// fetch a word, val points to the code location if possible,
// otherwise val contains the current value read from the position
static bool decode_fetchw_imm(Bitu & val) {
	if (decode.page.index<4095) {
		if (decode.page.invmap != NULL) {
			if ((decode.page.invmap[decode.page.index] == 0) &&
				(decode.page.invmap[decode.page.index + 1] == 0)) {
				// position not yet modified
				val=decode_fetchw();
				return false;
			}

			HostPt tlb_addr=get_tlb_read(decode.code);
			// see if position is directly accessible
			if (tlb_addr) {
				val=(Bitu)(tlb_addr+decode.code);
				decode_increase_wmapmask(2);
				decode.code+=2;
				decode.page.index+=2;
				return true;
			}
		}
	}
	// first time decoding or not directly accessible, just fetch the value
	val=decode_fetchw();
	return false;
}

// fetch a dword, val points to the code location if possible,
// otherwise val contains the current value read from the position
static bool decode_fetchd_imm(Bitu & val) {
	if (decode.page.index<4093) {
		if (decode.page.invmap != NULL) {
			if ((decode.page.invmap[decode.page.index] == 0) &&
				(decode.page.invmap[decode.page.index + 1] == 0) &&
				(decode.page.invmap[decode.page.index + 2] == 0) &&
				(decode.page.invmap[decode.page.index + 3] == 0)) {
				// position not yet modified
				val=decode_fetchd();
				return false;
			}

			HostPt tlb_addr=get_tlb_read(decode.code);
			// see if position is directly accessible
			if (tlb_addr) {
				val=(Bitu)(tlb_addr+decode.code);
				decode_increase_wmapmask(4);
				decode.code+=4;
				decode.page.index+=4;
				return true;
			}
		}
	}
	// first time decoding or not directly accessible, just fetch the value
	val=decode_fetchd();
	return false;
}


// modrm decoding helper
static void INLINE dyn_get_modrm(void) {
	Bitu val=decode_fetchb();
	decode.modrm.mod=(val >> 6) & 3;
	decode.modrm.reg=(val >> 3) & 7;
	decode.modrm.rm=(val & 7);
}

#define DYN_EA_SEG_SS do { seg_base=DRC_SEG_SS; } while(0)

#define MOV_SEG_VAL_TO_HOST_REG(host_reg, seg_index) gen_mov_seg16_to_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_SEG_VAL(seg_index)) - (DRC_PTR_SIZE_IM)(&Segs))

static void INLINE dyn_ds_local_load(void) {
	if (!decode.ds_local_valid) {
		gen_mov_seg32_to_reg(FC_SEG_DS,
			(DRC_PTR_SIZE_IM)(DRCD_SEG_PHYS(DRC_SEG_DS)) - (DRC_PTR_SIZE_IM)(&Segs));
		decode.ds_local_valid = true;
	}
}
static void INLINE dyn_mov_seg_phys_to_host(HostReg host_reg, Bitu seg_index) {
	if (seg_index == DRC_SEG_DS) {
		dyn_ds_local_load();
		gen_mov_regs(host_reg, FC_SEG_DS);
	}
	else gen_mov_seg32_to_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_SEG_PHYS(seg_index)) - (DRC_PTR_SIZE_IM)(&Segs));
}
static void INLINE dyn_add_seg_phys_to_host(HostReg host_reg, Bitu seg_index) {
	if (seg_index == DRC_SEG_DS) {
		dyn_ds_local_load();
		gen_add_regs(host_reg, FC_SEG_DS);
	}
	else gen_add_seg32_to_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_SEG_PHYS(seg_index)) - (DRC_PTR_SIZE_IM)(&Segs));
}
#define MOV_SEG_PHYS_TO_HOST_REG(host_reg, seg_index) dyn_mov_seg_phys_to_host(host_reg, seg_index)
#define ADD_SEG_PHYS_TO_HOST_REG(host_reg, seg_index) dyn_add_seg_phys_to_host(host_reg, seg_index)




static inline HostReg dynrec_regmap_host(Bitu reg_index) {
	switch(reg_index) {
#if defined(FC_REGMAP_EAX)
		case 0: return FC_REGMAP_EAX;
#endif
#if defined(FC_REGMAP_ECX)
		case 1: return FC_REGMAP_ECX;
#endif
#if defined(FC_REGMAP_EDX)
		case 2: return FC_REGMAP_EDX;
#endif
#if defined(FC_REGMAP_EBX)
		case 3: return FC_REGMAP_EBX;
#endif
		default: return HOST_NONE;
	}
}

static inline void dyn_regmap_mov32_to_host(HostReg host_reg, Bitu reg_index) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE) gen_mov_regs(host_reg, mr);
	else gen_mov_regval32_to_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_WORD(reg_index,true)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
}

static inline void dyn_regmap_mov32_from_host(HostReg host_reg, Bitu reg_index) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE) {
		gen_mov_regs(mr, host_reg);
	}
	else {
		gen_mov_regval32_from_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_WORD(reg_index,true)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
	}
}

static inline void dyn_regmap_add32_to_host(HostReg host_reg, Bitu reg_index) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE) gen_add_regs(host_reg, mr);
	else gen_add_regval32_to_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_VAL(reg_index)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
}

#define MOV_REG_VAL_TO_HOST_REG(host_reg, reg_index) dyn_regmap_mov32_to_host(host_reg, reg_index)
#define ADD_REG_VAL_TO_HOST_REG(host_reg, reg_index) dyn_regmap_add32_to_host(host_reg, reg_index)

#define MOV_REG_WORD32_TO_HOST_REG(host_reg, reg_index) dyn_regmap_mov32_to_host(host_reg, reg_index)

#define MOV_REG_WORD32_FROM_HOST_REG(host_reg, reg_index) dyn_regmap_mov32_from_host(host_reg, reg_index)

static inline void dyn_regmap_mov16_to_host(HostReg host_reg, Bitu reg_index) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE)
		gen_regmap_extract16(host_reg, mr);
	else
		gen_mov_regval16_to_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_WORD(reg_index,false)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
}
static inline void dyn_regmap_mov16_from_host(HostReg host_reg, Bitu reg_index) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE) {
		gen_regmap_insert16(mr, host_reg);
	} else {
		gen_mov_regval16_from_reg(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_WORD(reg_index,false)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
	}
}
static inline void dyn_regmap_mov8_to_host(HostReg host_reg, Bitu reg_index, Bitu high_byte) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE) {
		if (high_byte) gen_regmap_extract_hi8(host_reg, mr);
		else           gen_regmap_extract_lo8(host_reg, mr);
	} else {
		gen_mov_regbyte_to_reg_low(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_BYTE(reg_index,high_byte)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
	}
}
static inline void dyn_regmap_mov8_from_host(HostReg host_reg, Bitu reg_index, Bitu high_byte) {
	HostReg mr = dynrec_regmap_host(reg_index);
	if (mr != HOST_NONE) {
		if (high_byte) gen_regmap_insert_hi8(mr, host_reg);
		else           gen_regmap_insert_lo8(mr, host_reg);
	} else {
		gen_mov_regbyte_from_reg_low(host_reg,(DRC_PTR_SIZE_IM)(DRCD_REG_BYTE(reg_index,high_byte)) - (DRC_PTR_SIZE_IM)(&cpu_regs));
	}
}

#define MOV_REG_WORD16_TO_HOST_REG(host_reg, reg_index) dyn_regmap_mov16_to_host(host_reg, reg_index)
#define MOV_REG_WORD16_FROM_HOST_REG(host_reg, reg_index) dyn_regmap_mov16_from_host(host_reg, reg_index)

#define MOV_REG_BYTE_TO_HOST_REG_LOW(host_reg, reg_index, high_byte) dyn_regmap_mov8_to_host(host_reg, reg_index, high_byte)
#define MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(host_reg, reg_index, high_byte) dyn_regmap_mov8_to_host(host_reg, reg_index, high_byte)
#define MOV_REG_BYTE_FROM_HOST_REG_LOW(host_reg, reg_index, high_byte) dyn_regmap_mov8_from_host(host_reg, reg_index, high_byte)

#define MOV_REG_WORD_TO_HOST_REG(host_reg, reg_index, dword) do { if (dword) dyn_regmap_mov32_to_host(host_reg, reg_index); else dyn_regmap_mov16_to_host(host_reg, reg_index); } while(0)
#define MOV_REG_WORD_FROM_HOST_REG(host_reg, reg_index, dword) do { if (dword) dyn_regmap_mov32_from_host(host_reg, reg_index); else dyn_regmap_mov16_from_host(host_reg, reg_index); } while(0)




#define DYN_LEA_MEM_MEM(ea_reg, op1, op2, scale, imm) dyn_lea_mem_mem(ea_reg,op1,op2,scale,imm)


#define DYN_LEA_SEG_PHYS_REG_VAL(ea_reg, op1_index, op2_index, scale, imm) dyn_lea_segphys_regval(ea_reg,op1_index,op2_index,scale,imm)
#define DYN_LEA_REG_VAL_REG_VAL(ea_reg, op1_index, op2_index, scale, imm) dyn_lea_regval_regval(ea_reg,op1_index,op2_index,scale,imm)
#define DYN_LEA_MEM_REG_VAL(ea_reg, op1, op2_index, scale, imm) dyn_lea_mem_regval(ea_reg,op1,op2_index,scale,imm)




// adjust CPU_Cycles value
static void dyn_reduce_cycles(void) {
	if (!decode.cycles) decode.cycles++;
	gen_sub_direct_word(&CPU_Cycles,decode.cycles,true);
}

static INLINE void gen_load_eip_lin(HostReg reg,Bit32u lin) {
	gen_mov_dword_to_reg_imm(reg,lin);
	Bit32s cs_off=(Bit32s)(void*)&Segs.phys[DRC_SEG_CS];
	HostReg cs_base=gen_addr(cs_off,HOST_R10);
	IMM_OP(32,HOST_R10,cs_base,cs_off);
	EXT_OP(reg,HOST_R10,reg,40,0);
}

static INLINE void gen_store_eip_lin(Bit32u lin,bool dword) {
	gen_load_eip_lin(HOST_R9,lin);
	gen_mov_word_from_reg(HOST_R9,dword?(void*)&reg_eip:(void*)&reg_ip,dword);
}

// set reg to the start of the next instruction
// set reg_eip to the start of the current instruction
static INLINE void dyn_set_eip_last_end(HostReg reg) {
	gen_load_eip_lin(reg,(Bit32u)decode.code);
	gen_store_eip_lin((Bit32u)decode.op_start,cpu.code.big);
}

// set reg_eip to the start of the current instruction
static INLINE void dyn_set_eip_last(void) {
	gen_store_eip_lin((Bit32u)decode.op_start,cpu.code.big);
}

// set reg_eip to the start of the next instruction
static INLINE void dyn_set_eip_end(void) {
	gen_store_eip_lin((Bit32u)decode.code,cpu.code.big);
}

// set reg_eip to the start of the next instruction plus an offset (imm)
static INLINE void dyn_set_eip_end(HostReg reg,Bit32u imm=0) {
	gen_load_eip_lin(reg,(Bit32u)(decode.code+imm));
}



// the following functions generate function calls
// parameters are loaded by generating code using gen_load_param_ which
// is architecture dependent
// R=host register; I=32bit immediate value; A=address value; m=memory

static DRC_PTR_SIZE_IM INLINE gen_call_function_R(void * func,Bitu op,bool esp_safe=false) {
	gen_load_param_reg(op,0);
	return gen_call_function_setup(func, 1, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_R3(void * func,Bitu op,bool esp_safe=false) {
	gen_load_param_reg(op,2);
	return gen_call_function_setup(func, 3, true, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_RI(void * func,Bitu op1,Bitu op2,bool esp_safe=false) {
	gen_load_param_imm(op2,1);
	gen_load_param_reg(op1,0);
	return gen_call_function_setup(func, 2, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_RA(void * func,Bitu op1,DRC_PTR_SIZE_IM op2,bool esp_safe=false) {
	gen_load_param_addr(op2,1);
	gen_load_param_reg(op1,0);
	return gen_call_function_setup(func, 2, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_RR(void * func,Bitu op1,Bitu op2,bool esp_safe=false) {
	gen_load_param_reg(op2,1);
	gen_load_param_reg(op1,0);
	return gen_call_function_setup(func, 2, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_IR(void * func,Bitu op1,Bitu op2,bool esp_safe=false) {
	gen_load_param_reg(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 2, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_I(void * func,Bitu op,bool esp_safe=false) {
	gen_load_param_imm(op,0);
	return gen_call_function_setup(func, 1, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_II(void * func,Bitu op1,Bitu op2,bool esp_safe=false) {
	gen_load_param_imm(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 2, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_III(void * func,Bitu op1,Bitu op2,Bitu op3,bool esp_safe=false) {
	gen_load_param_imm(op3,2);
	gen_load_param_imm(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 3, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_IA(void * func,Bitu op1,DRC_PTR_SIZE_IM op2,bool esp_safe=false) {
	gen_load_param_addr(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 2, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_IIR(void * func,Bitu op1,Bitu op2,Bitu op3,bool esp_safe=false) {
	gen_load_param_reg(op3,2);
	gen_load_param_imm(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 3, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_IIIR(void * func,Bitu op1,Bitu op2,Bitu op3,Bitu op4,bool esp_safe=false) {
	gen_load_param_reg(op4,3);
	gen_load_param_imm(op3,2);
	gen_load_param_imm(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 4, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_IRRR(void * func,Bitu op1,Bitu op2,Bitu op3,Bitu op4,bool esp_safe=false) {
	gen_load_param_reg(op4,3);
	gen_load_param_reg(op3,2);
	gen_load_param_reg(op2,1);
	gen_load_param_imm(op1,0);
	return gen_call_function_setup(func, 4, false, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_m(void * func,Bitu op,bool esp_safe=false) {
	gen_load_param_mem(op,2);
	return gen_call_function_setup(func, 3, true, esp_safe);
}

static DRC_PTR_SIZE_IM INLINE gen_call_function_mm(void * func,Bitu op1,Bitu op2,bool esp_safe=false) {
	gen_load_param_mem(op2,3);
	gen_load_param_mem(op1,2);
	return gen_call_function_setup(func, 4, true, esp_safe);
}

enum save_info_type {db_exception, cycle_check, string_break};

// function that is called on exceptions
static BlockReturn DynRunException(Bit32u eip_add,Bit32u cycle_sub) {
	reg_eip=eip_add-(Bit32u)SegPhys(cs);
	CPU_Cycles-=cycle_sub;
	if (cpu.exception.which==SMC_CURRENT_BLOCK) return BR_SMCBlock;
	Bitu which=cpu.exception.which,error=cpu.exception.error;
	cpu.exception.which=0;
	CPU_Exception(which,error);
	return BR_Normal;
}


// array with information about code that is generated at the
// end of a cache block because it is rarely reached (like exceptions)
static struct {
	save_info_type type;
	DRC_PTR_SIZE_IM branch_pos;
	Bit32u eip_change;
	Bitu cycles;
	Bit16s a206_desc;
} save_info_dynrec[512];
static Bit16s a206_cur_desc=-1;
#if defined(__WIIU__)
static void a206_emit_rebuild(Bit16s desc, Bit32u eip_change);
static bool a206_rebuildable(Bitu ftype);
static void DRC_CALL_CONV dynrec_a206_rebuild(Bit32u * d) DRC_FC;
#endif

Bitu used_save_info_dynrec=0;

static struct {
	Bit32u slow_br1, slow_br2, slow_br3;
	Bit32u done_addr;
	HostReg reg_addr;
	HostReg reg_dst_or_val;
	int size;
	bool is_write;
	Bit32u eip_change;
	Bitu cycles;
} tlb_deferred[128];

static Bitu num_tlb_deferred = 0;

static void dyn_emit_deferred_tlb_slow_paths(void);

static struct {
	Bit32u slow_branch;
	Bit32u align_branch;
	Bit32u done_addr;
	HostReg reg_addr;
	HostReg reg_dst_or_val;
	int size;
	bool is_write;
	Bitu cycles;
	Bitu eip_change;
} flat_deferred[128];

static Bitu num_flat_deferred = 0;

static void dyn_emit_deferred_flat_stubs(void);

// return from current block, with returncode
static void dyn_return(BlockReturn retcode,bool ret_exception=false,bool skip_flush=false) {
	if (!ret_exception) {
		gen_mov_dword_to_reg_imm(FC_RETOP,retcode);
	}
	if (skip_flush) gen_return_function_noflush();
	else gen_return_function();
}

static void dyn_run_code(void) {
	gen_run_code();
	gen_return_function();
}

// fill in code at the end of the block that contains rarely-executed code
// which is executed conditionally (like exceptions)
static void dyn_fill_blocks(void) {
	dyn_emit_deferred_flat_stubs();
	dyn_emit_deferred_tlb_slow_paths();
	for (Bitu sct=0; sct<used_save_info_dynrec; sct++) {
		gen_fill_branch_long(save_info_dynrec[sct].branch_pos);
		switch (save_info_dynrec[sct].type) {
			case db_exception:
				// code for exception handling, load cycles and call DynRunException
				decode.cycles=save_info_dynrec[sct].cycles;
				gen_regmap_flush();
#if defined(__WIIU__)
				a206_emit_rebuild(save_info_dynrec[sct].a206_desc, save_info_dynrec[sct].eip_change);
#endif
				gen_call_function_II((void *)&DynRunException,
					(Bitu)decode.code_start + (cpu.code.big ? save_info_dynrec[sct].eip_change : (save_info_dynrec[sct].eip_change&0xffff)),
					save_info_dynrec[sct].cycles);
				dyn_return(BR_Normal,true,true);
				break;
			case cycle_check:
				// cycles are <=0 so exit the core
				{
					DRC_PTR_SIZE_IM saved_block_ptr = block_ptr;
					block_ptr = 0;
					gen_store_eip_lin((Bit32u)decode.code_start,cpu.code.big);
					block_ptr = saved_block_ptr;
				}
				dyn_return(BR_Cycles);
				break;
			case string_break:
				// interrupt looped string instruction, can be continued later
				gen_store_eip_lin((Bit32u)decode.code_start+save_info_dynrec[sct].eip_change,cpu.code.big);
				dyn_return(BR_Cycles);
				break;
		}
	}
	used_save_info_dynrec=0;
}


static void dyn_closeblock(void) {
	//Shouldn't create empty block normally but let's do it like this
	dyn_fill_blocks();
	cache_block_before_close();
	cache_closeblock();
	cache_block_closing(decode.block->cache.start,decode.block->cache.size);
	Codegen::endWrite();
}


// Leave the block after an IF-enabling instruction (STI, POPF) when an IRQ is pending, so
// that it is delivered with IF=1 even in a loop like "sti; nop; cli; jmp back".
// Leave the block after an IF-enabling instruction (STI, POPF) when an IRQ is pending, so
// that it is delivered with IF=1 even in a loop like "sti; nop; cli; jmp back".
static void dyn_check_irqrequest(void) {
	gen_mov_word_to_reg(FC_OP1,(void*)&PIC_IRQCheck,true);
	save_info_dynrec[used_save_info_dynrec].branch_pos=gen_create_branch_long_nonzero(FC_OP1,true);
	if (!decode.cycles) decode.cycles++;
	save_info_dynrec[used_save_info_dynrec].cycles=decode.cycles;
	save_info_dynrec[used_save_info_dynrec].eip_change=decode.code-decode.code_start;
	if (!cpu.code.big) save_info_dynrec[used_save_info_dynrec].eip_change&=0xffff;
	save_info_dynrec[used_save_info_dynrec].type=string_break;
	used_save_info_dynrec++;
}

// add a check that can branch to the exception handling
static void AcquireFlags(Bitu flags_mask);
#define DRC_ACQ_STORE() AcquireFlags(FMASK_TEST)
static void AcquireFlagsPriorOps(void);
#if defined(__WIIU__)
static void A206bCross(bool prior_ops_only);
#undef DRC_ACQ_STORE
#define DRC_ACQ_STORE() A206bCross(false)
#define DRC_ACQ_STORE_WRITE() A206bCross(true)
#else
#define DRC_ACQ_STORE_WRITE() AcquireFlagsPriorOps()
#endif
static void dyn_check_exception(HostReg reg) {
	save_info_dynrec[used_save_info_dynrec].branch_pos=gen_create_branch_long_nonzero(reg,false);
	if (!decode.cycles) decode.cycles++;
	save_info_dynrec[used_save_info_dynrec].cycles=decode.cycles;
	// in case of an exception eip will point to the start of the current instruction
	save_info_dynrec[used_save_info_dynrec].eip_change=decode.op_start-decode.code_start;
	if (!cpu.code.big) save_info_dynrec[used_save_info_dynrec].eip_change&=0xffff;
	save_info_dynrec[used_save_info_dynrec].type=db_exception;
	save_info_dynrec[used_save_info_dynrec].a206_desc=a206_cur_desc;
	used_save_info_dynrec++;
}

#if defined(__WIIU__)
#define DRC_EMIT_RETCHECK()	dyn_check_exception(FC_RETOP)
#define DRC_EMIT_PF_CHECK()	do { \
	gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true); \
	dyn_check_exception(FC_OP2); } while(0)
#else
#define DRC_EMIT_RETCHECK()	do{}while(0)
#define DRC_EMIT_PF_CHECK()	do{}while(0)
#endif

#define DRC_CC_NEXT 0
#define DRC_CC_END  1
static void dyn_check_exception_committed(int cont,bool reload_regs=false) {
	DRC_ACQ_STORE();
	gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
	Bit32u no_exc=gen_create_branch_on_zero(FC_OP2,true);
	gen_add_imm(FC_OP2,(Bit32u)(0-(Bit32u)SMC_CURRENT_BLOCK));
	if (cont==DRC_CC_NEXT) {
		Bit32u not_smc=gen_create_branch_on_nonzero(FC_OP2,true);
		if (reload_regs) gen_regmap_reload();
		gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
		dyn_check_exception(FC_OP2);
		Bitu next=(Bitu)(decode.code-decode.code_start);
		if (!cpu.code.big) next&=0xffff;
		save_info_dynrec[used_save_info_dynrec-1].eip_change=next;
		gen_fill_branch(not_smc);
		gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
		dyn_check_exception(FC_OP2);
	} else {
		Bit32u is_smc=gen_create_branch_on_zero(FC_OP2,true);
		gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
		dyn_check_exception(FC_OP2);
		gen_fill_branch(is_smc);
		gen_mov_dword_to_reg_imm(FC_OP2,0);
		gen_mov_word_from_reg(FC_OP2,&cpu.exception.which,true);
	}
	gen_fill_branch(no_exc);
}

bool DRC_CALL_CONV mem_readb_checked_drc(PhysPt address) DRC_FC;
bool DRC_CALL_CONV mem_readb_checked_drc(PhysPt address) {
	HostPt tlb_addr=get_tlb_read(address);
	if (tlb_addr) {
		*((Bit8u*)(&core_dynrec.readdata))=host_readb(tlb_addr+address);
		return false;
	} else {
		bool exc = get_tlb_readhandler(address)->readb_checked(address, (Bit8u*)(&core_dynrec.readdata));
		return exc;
	}
}

bool DRC_CALL_CONV mem_writeb_checked_drc(PhysPt address,Bit8u val) DRC_FC;
bool DRC_CALL_CONV mem_writeb_checked_drc(PhysPt address,Bit8u val) {
	HostPt tlb_addr=get_tlb_write(address);
	if (tlb_addr) {
		host_writeb(tlb_addr+address,val);
		return false;
	} else {
		bool exc = get_tlb_writehandler(address)->writeb_checked(address,val);
		return exc;
	}
}

bool DRC_CALL_CONV mem_readw_checked_drc(PhysPt address) DRC_FC;
bool DRC_CALL_CONV mem_readw_checked_drc(PhysPt address) {
	if ((address & 0xfff)<0xfff) {
		HostPt tlb_addr=get_tlb_read(address);
		if (tlb_addr) {
			*((Bit16u*)(&core_dynrec.readdata))=host_readw(tlb_addr+address);
			return false;
		} else {
			bool exc = (get_tlb_readhandler(address)->readw_checked(address, (Bit16u*)(&core_dynrec.readdata)));
			return exc;
		}
	} else return (mem_unalignedreadw_checked(address, ((Bit16u*)(&core_dynrec.readdata))));
}

bool DRC_CALL_CONV mem_readd_checked_drc(PhysPt address) DRC_FC;
bool DRC_CALL_CONV mem_readd_checked_drc(PhysPt address) {
	if ((address & 0xfff)<0xffd) {
		HostPt tlb_addr=get_tlb_read(address);
		if (tlb_addr) {
			*((Bit32u*)(&core_dynrec.readdata))=host_readd(tlb_addr+address);
			return false;
		} else {
			bool exc = (get_tlb_readhandler(address)->readd_checked(address, (Bit32u*)(&core_dynrec.readdata)));
			return exc;
		}
	} else return (mem_unalignedreadd_checked(address, ((Bit32u*)(&core_dynrec.readdata))));
}

bool DRC_CALL_CONV mem_writew_checked_drc(PhysPt address,Bit16u val) DRC_FC;
bool DRC_CALL_CONV mem_writew_checked_drc(PhysPt address,Bit16u val) {
	if ((address & 0xfff)<0xfff) {
		HostPt tlb_addr=get_tlb_write(address);
		if (tlb_addr) {
		host_writew(tlb_addr+address,val);
			return false;
		} else {
			bool exc = (get_tlb_writehandler(address)->writew_checked(address,val));
			return exc;
		}
	} else return (mem_unalignedwritew_checked(address,val));
}

bool DRC_CALL_CONV mem_writed_checked_drc(PhysPt address,Bit32u val) DRC_FC;
bool DRC_CALL_CONV mem_writed_checked_drc(PhysPt address,Bit32u val) {
	if ((address & 0xfff)<0xffd) {
		HostPt tlb_addr=get_tlb_write(address);
		if (tlb_addr) {
		host_writed(tlb_addr+address,val);
			return false;
		} else {
			bool exc = (get_tlb_writehandler(address)->writed_checked(address,val));
			return exc;
		}
	} else return (mem_unalignedwrited_checked(address,val));
}


// functions that enable access to the memory

static void dyn_emit_deferred_tlb_slow_paths(void) {
	for (Bitu i = 0; i < num_tlb_deferred; i++) {
		if (tlb_deferred[i].slow_br1) gen_fill_branch(tlb_deferred[i].slow_br1);
		gen_fill_branch(tlb_deferred[i].slow_br2);
		if (tlb_deferred[i].slow_br3) gen_fill_branch(tlb_deferred[i].slow_br3);

		if (tlb_deferred[i].is_write) {
			gen_mov_regs(FC_OP2, tlb_deferred[i].reg_dst_or_val);
			gen_mov_regs(FC_OP1, tlb_deferred[i].reg_addr);
			if (tlb_deferred[i].size == 4) gen_call_function_raw((void *)&mem_writed_checked_drc, true, true);
			else if (tlb_deferred[i].size == 2) gen_call_function_raw((void *)&mem_writew_checked_drc, true, true);
			else gen_call_function_raw((void *)&mem_writeb_checked_drc, true, true);
		} else {
			gen_mov_regs(FC_OP1, tlb_deferred[i].reg_addr);
			if (tlb_deferred[i].size == 4) gen_call_function_raw((void *)&mem_readd_checked_drc, true, true);
			else if (tlb_deferred[i].size == 2) gen_call_function_raw((void *)&mem_readw_checked_drc, true, true);
			else gen_call_function_raw((void *)&mem_readb_checked_drc, true, true);
		}

		save_info_dynrec[used_save_info_dynrec].branch_pos = gen_create_branch_long_nonzero(FC_RETOP, false);
		save_info_dynrec[used_save_info_dynrec].cycles = tlb_deferred[i].cycles;
		save_info_dynrec[used_save_info_dynrec].eip_change = tlb_deferred[i].eip_change;
		save_info_dynrec[used_save_info_dynrec].type = db_exception;
		save_info_dynrec[used_save_info_dynrec].a206_desc = -1;
		used_save_info_dynrec++;

		if (!tlb_deferred[i].is_write) {
			HostReg reg_dst = tlb_deferred[i].reg_dst_or_val;
			int size = tlb_deferred[i].size;
			if (size >= 2)
				gen_mov_word_to_reg(reg_dst, &core_dynrec.readdata, size == 4);
			else
				gen_mov_byte_to_reg_low(reg_dst, &core_dynrec.readdata);
		}

		gen_branch_to(tlb_deferred[i].done_addr);
	}
	num_tlb_deferred = 0;
}

static void dyn_emit_deferred_flat_stubs(void) {
	for (Bitu i = 0; i < num_flat_deferred; i++) {
		auto& d = flat_deferred[i];
		int size = d.size;

		gen_fill_branch(d.slow_branch);
		if (d.align_branch)
			gen_fill_branch(d.align_branch);

		if (d.is_write) {
			gen_mov_regs(FC_OP2, d.reg_dst_or_val);
			gen_mov_regs(FC_OP1, d.reg_addr);
			if (size == 4) gen_call_function_raw((void *)&mem_writed_checked_drc, true, true);
			else if (size == 2) gen_call_function_raw((void *)&mem_writew_checked_drc, true, true);
			else gen_call_function_raw((void *)&mem_writeb_checked_drc, true, true);
		} else {
			gen_mov_regs(FC_OP1, d.reg_addr);
			if (size == 4) gen_call_function_raw((void *)&mem_readd_checked_drc, true, true);
			else if (size == 2) gen_call_function_raw((void *)&mem_readw_checked_drc, true, true);
			else gen_call_function_raw((void *)&mem_readb_checked_drc, true, true);
		}

		save_info_dynrec[used_save_info_dynrec].branch_pos = gen_create_branch_long_nonzero(FC_RETOP, false);
		save_info_dynrec[used_save_info_dynrec].cycles = d.cycles;
		save_info_dynrec[used_save_info_dynrec].eip_change = d.eip_change;
		save_info_dynrec[used_save_info_dynrec].type = db_exception;
		save_info_dynrec[used_save_info_dynrec].a206_desc = -1;
		used_save_info_dynrec++;

		if (!d.is_write) {
			if (size >= 2)
				gen_mov_word_to_reg(d.reg_dst_or_val, &core_dynrec.readdata, size == 4);
			else
				gen_mov_byte_to_reg_low(d.reg_dst_or_val, &core_dynrec.readdata);
		}

		gen_branch_to(d.done_addr);
	}
	num_flat_deferred = 0;
}

static void gen_mem_read_inline(HostReg reg_addr, HostReg reg_dst, int size)
{
	if (DECODE_IDENTITY()) {
		Bit32u id_align_branch = 0;
		if (size == 4) {
			IMM_OP(28, reg_addr, 0, 3);
			IMM_OP(16, 0x04, 2, 0);
			id_align_branch = (Bit32u)cache.pos - 4;
		} else if (size == 2) {
			IMM_OP(28, reg_addr, 0, 1);
			IMM_OP(16, 0x04, 2, 0);
			id_align_branch = (Bit32u)cache.pos - 4;
		}
		RLW_OP(21, reg_addr, TLB_SCRATCH2, 20, 12, 31, 0);
		RLW_OP(21, TLB_SCRATCH2, TLB_SCRATCH2, 2, 0, 29, 0);
		EXT_OP(TLB_SCRATCH1, FC_FLAT_MEMBASE, TLB_SCRATCH2, PPC_LWZX, 0);
		IMM_OP(11, 0, TLB_SCRATCH1, 0);
		IMM_OP(16, 0x0C, 2, 0);
		Bit32u id_slow_branch = (Bit32u)cache.pos - 4;
		EXT_OP(TLB_SCRATCH1, TLB_SCRATCH1, reg_addr, 266, 0);
		if (size == 4)
			EXT_OP(reg_dst, 0, TLB_SCRATCH1, PPC_LWBRX, 0);
		else if (size == 2)
			EXT_OP(reg_dst, 0, TLB_SCRATCH1, PPC_LHBRX, 0);
		else
			EXT_OP(reg_dst, 0, TLB_SCRATCH1, PPC_LBZX, 0);

		if (num_flat_deferred >= 128) E_Exit("Flat deferred overflow (identity read): %d", (int)num_flat_deferred);
		Bitu didx = num_flat_deferred++;
		flat_deferred[didx].slow_branch = id_slow_branch;
		flat_deferred[didx].align_branch = id_align_branch;
		flat_deferred[didx].done_addr = (Bit32u)cache.pos;
		flat_deferred[didx].reg_addr = reg_addr;
		flat_deferred[didx].reg_dst_or_val = reg_dst;
		flat_deferred[didx].size = size;
		flat_deferred[didx].is_write = false;
		Bitu cyc = decode.cycles;
		if (!cyc) cyc++;
		flat_deferred[didx].cycles = cyc;
		flat_deferred[didx].eip_change = decode.op_start - decode.code_start;
		if (!cpu.code.big) flat_deferred[didx].eip_change &= 0xffff;
		return;
	}
	if (DECODE_FLAT() && MEM_TotalPages() >= 0x400) {
		Bitu flat_upper = (MEM_TotalPages() >> 9) - 1;
		if (flat_upper > 0x7FFF) E_Exit("DYNREC: flat bound %u out of cmplwi range", (unsigned)flat_upper);
		RLW_OP(21, reg_addr, TLB_SCRATCH1, 11, 21, 31, 0);
		IMM_OP(14, TLB_SCRATCH1, TLB_SCRATCH1, 0xFFFF);
		IMM_OP(10, 0, TLB_SCRATCH1, flat_upper);
		IMM_OP(16, 0x04, 0, 0);
		Bit32u flat_slow_branch = (Bit32u)cache.pos - 4;

		if (size == 4)
			EXT_OP(reg_dst, FC_FLAT_MEMBASE, reg_addr, PPC_LWBRX, 0);
		else if (size == 2)
			EXT_OP(reg_dst, FC_FLAT_MEMBASE, reg_addr, PPC_LHBRX, 0);
		else
			EXT_OP(reg_dst, FC_FLAT_MEMBASE, reg_addr, PPC_LBZX, 0);

		if (num_flat_deferred >= 128) E_Exit("Flat deferred overflow (read): %d", (int)num_flat_deferred);
		Bitu didx = num_flat_deferred++;
		flat_deferred[didx].slow_branch = flat_slow_branch;
		flat_deferred[didx].align_branch = 0;
		flat_deferred[didx].done_addr = (Bit32u)cache.pos;
		flat_deferred[didx].reg_addr = reg_addr;
		flat_deferred[didx].reg_dst_or_val = reg_dst;
		flat_deferred[didx].size = size;
		flat_deferred[didx].is_write = false;
		Bitu cyc = decode.cycles;
		if (!cyc) cyc++;
		flat_deferred[didx].cycles = cyc;
		flat_deferred[didx].eip_change = decode.op_start - decode.code_start;
		if (!cpu.code.big) flat_deferred[didx].eip_change &= 0xffff;
		return;
	}

	Bit16u page_limit = (size == 4) ? 0xffd : (size == 2) ? 0xfff : 0;
	Bit32u slow_br1, slow_br2, slow_br3;

	gen_tlb_lookup_preamble(reg_addr, (void*)&paging.tlb.read[0],
	                        page_limit, slow_br1, slow_br2, slow_br3);

	if (size == 4)
		EXT_OP(reg_dst, 0, TLB_SCRATCH1, PPC_LWBRX, 0);
	else if (size == 2)
		EXT_OP(reg_dst, 0, TLB_SCRATCH1, PPC_LHBRX, 0);
	else
		EXT_OP(reg_dst, 0, TLB_SCRATCH1, PPC_LBZX, 0);

	if (num_tlb_deferred >= 128) E_Exit("TLB deferred overflow (read): %d", (int)num_tlb_deferred);
	Bitu didx = num_tlb_deferred++;
	tlb_deferred[didx].slow_br1 = slow_br1;
	tlb_deferred[didx].slow_br2 = slow_br2;
	tlb_deferred[didx].slow_br3 = slow_br3;
	tlb_deferred[didx].done_addr = (Bit32u)cache.pos;
	tlb_deferred[didx].reg_addr = reg_addr;
	tlb_deferred[didx].reg_dst_or_val = reg_dst;
	tlb_deferred[didx].size = size;
	tlb_deferred[didx].is_write = false;
	Bitu cyc = decode.cycles;
	if (!cyc) cyc++;
	tlb_deferred[didx].cycles = cyc;
	tlb_deferred[didx].eip_change = decode.op_start - decode.code_start;
	if (!cpu.code.big) tlb_deferred[didx].eip_change &= 0xffff;
}

static void gen_mem_write_inline(HostReg reg_addr, HostReg reg_val, int size)
{
	DRC_ACQ_STORE_WRITE();
	Bit32u vga_n1 = 0, vga_n2 = 0, vga_done = 0;
	const bool vga_emit = (wiiu_vga_fw.emit_ok != 0);
	if (vga_emit && size == 1) {
		IMM_OP(15, TLB_SCRATCH2, reg_addr, 0xFFF6);
		IMM_OP(10, 0, TLB_SCRATCH2, 0xFFFF);
		IMM_OP(16, 0x0C, 1, 0);
		vga_n1 = (Bit32u)cache.pos - 4;
		IMM_OP(15, TLB_SCRATCH1, 0, (Bit32u)&wiiu_vga_fw >> 16);
		IMM_OP(24, TLB_SCRATCH1, TLB_SCRATCH1, (Bit32u)&wiiu_vga_fw);
		IMM_OP(34, HOST_R10, TLB_SCRATCH1, offsetof(WIIU_VGA_FW, ok));
		IMM_OP(11, 0, HOST_R10, 0);
		IMM_OP(16, 0x0C, 2, 0);
		vga_n2 = (Bit32u)cache.pos - 4;
		gen_mov_regs(TLB_SCRATCH1, reg_val);
		{
			Bit8u* bl_pos = cache.pos;
			cache_addd(0x48000001 | ((vga_fw_bglue - bl_pos) & 0x03FFFFFC));
		}
		vga_done = gen_create_branch_forward();
		gen_fill_branch(vga_n1);
		gen_fill_branch(vga_n2);
	}
	else if (vga_emit && size == 2) {
		IMM_OP(15, TLB_SCRATCH2, reg_addr, 0xFFF6);
		IMM_OP(10, 0, TLB_SCRATCH2, 0xFFFE);
		IMM_OP(16, 0x0C, 1, 0);
		vga_n1 = (Bit32u)cache.pos - 4;
		IMM_OP(15, TLB_SCRATCH1, 0, (Bit32u)&wiiu_vga_fw >> 16);
		IMM_OP(24, TLB_SCRATCH1, TLB_SCRATCH1, (Bit32u)&wiiu_vga_fw);
		IMM_OP(34, HOST_R10, TLB_SCRATCH1, offsetof(WIIU_VGA_FW, ok));
		IMM_OP(11, 0, HOST_R10, 0);
		IMM_OP(16, 0x0C, 2, 0);
		vga_n2 = (Bit32u)cache.pos - 4;
		gen_mov_regs(TLB_SCRATCH1, reg_val);
		{
			Bit8u* bl_pos = cache.pos;
			cache_addd(0x48000001 | ((vga_fw_wglue - bl_pos) & 0x03FFFFFC));
		}
		vga_done = gen_create_branch_forward();
		gen_fill_branch(vga_n1);
		gen_fill_branch(vga_n2);
	}

	if (DECODE_IDENTITY()) {
		Bit32u id_align_branch = 0;
		if (size == 4) {
			IMM_OP(28, reg_addr, 0, 3);
			IMM_OP(16, 0x04, 2, 0);
			id_align_branch = (Bit32u)cache.pos - 4;
		} else if (size == 2) {
			IMM_OP(28, reg_addr, 0, 1);
			IMM_OP(16, 0x04, 2, 0);
			id_align_branch = (Bit32u)cache.pos - 4;
		}
		RLW_OP(21, reg_addr, TLB_SCRATCH2, 20, 12, 31, 0);
		RLW_OP(21, TLB_SCRATCH2, TLB_SCRATCH2, 2, 0, 29, 0);
#if defined(FC_TLBW_ADDR)
		EXT_OP(TLB_SCRATCH1, FC_TLBW_ADDR, TLB_SCRATCH2, PPC_LWZX, 0);
#else
		{
			Bit32u write_base = (Bit32u)&paging.tlb.write[0];
			IMM_OP(15, TLB_SCRATCH1, 0, write_base >> 16);
			IMM_OP(24, TLB_SCRATCH1, TLB_SCRATCH1, write_base);
		}
		EXT_OP(TLB_SCRATCH1, TLB_SCRATCH1, TLB_SCRATCH2, PPC_LWZX, 0);
#endif
		IMM_OP(11, 0, TLB_SCRATCH1, 0);
		IMM_OP(16, 0x0C, 2, 0);
		Bit32u id_slow_branch = (Bit32u)cache.pos - 4;
		EXT_OP(TLB_SCRATCH1, TLB_SCRATCH1, reg_addr, 266, 0);
		if (size == 4)
			EXT_OP(reg_val, 0, TLB_SCRATCH1, PPC_STWBRX, 0);
		else if (size == 2)
			EXT_OP(reg_val, 0, TLB_SCRATCH1, PPC_STHBRX, 0);
		else
			EXT_OP(reg_val, 0, TLB_SCRATCH1, PPC_STBX, 0);

		if (num_flat_deferred >= 128) E_Exit("Flat deferred overflow (identity write): %d", (int)num_flat_deferred);
		Bitu didx = num_flat_deferred++;
		flat_deferred[didx].slow_branch = id_slow_branch;
		flat_deferred[didx].align_branch = id_align_branch;
		flat_deferred[didx].done_addr = (Bit32u)cache.pos;
		flat_deferred[didx].reg_addr = reg_addr;
		flat_deferred[didx].reg_dst_or_val = reg_val;
		flat_deferred[didx].size = size;
		flat_deferred[didx].is_write = true;
		Bitu cyc = decode.cycles;
		if (!cyc) cyc++;
		flat_deferred[didx].cycles = cyc;
		flat_deferred[didx].eip_change = decode.op_start - decode.code_start;
		if (!cpu.code.big) flat_deferred[didx].eip_change &= 0xffff;
		if (vga_done) gen_fill_branch_forward(vga_done);
		return;
	}
	Bit16u page_limit = (size == 4) ? 0xffd : (size == 2) ? 0xfff : 0;
	Bit32u slow_br1, slow_br2, slow_br3;

	gen_tlb_lookup_preamble(reg_addr, (void*)&paging.tlb.write[0],
	                        page_limit, slow_br1, slow_br2, slow_br3);

	if (size == 4)
		EXT_OP(reg_val, 0, TLB_SCRATCH1, PPC_STWBRX, 0);
	else if (size == 2)
		EXT_OP(reg_val, 0, TLB_SCRATCH1, PPC_STHBRX, 0);
	else
		EXT_OP(reg_val, 0, TLB_SCRATCH1, PPC_STBX, 0);

	if (num_tlb_deferred >= 128) E_Exit("TLB deferred overflow (write): %d", (int)num_tlb_deferred);
	Bitu didx = num_tlb_deferred++;
	tlb_deferred[didx].slow_br1 = slow_br1;
	tlb_deferred[didx].slow_br2 = slow_br2;
	tlb_deferred[didx].slow_br3 = slow_br3;
	tlb_deferred[didx].done_addr = (Bit32u)cache.pos;
	tlb_deferred[didx].reg_addr = reg_addr;
	tlb_deferred[didx].reg_dst_or_val = reg_val;
	tlb_deferred[didx].size = size;
	tlb_deferred[didx].is_write = true;
	Bitu cyc = decode.cycles;
	if (!cyc) cyc++;
	tlb_deferred[didx].cycles = cyc;
	tlb_deferred[didx].eip_change = decode.op_start - decode.code_start;
	if (!cpu.code.big) tlb_deferred[didx].eip_change &= 0xffff;

	if (vga_done) gen_fill_branch_forward(vga_done);
}

// read a byte from a given address and store it in reg_dst
static void dyn_read_byte(HostReg reg_addr,HostReg reg_dst) {
	gen_mem_read_inline(reg_addr, reg_dst, 1);
}
static void dyn_read_byte_canuseword(HostReg reg_addr,HostReg reg_dst) {
	gen_mem_read_inline(reg_addr, reg_dst, 1);
}

// write a byte from reg_val into the memory given by the address
static void dyn_write_byte(HostReg reg_addr,HostReg reg_val) {
	DRC_ACQ_STORE_WRITE();
	gen_mem_write_inline(reg_addr, reg_val, 1);
}

// read a 32bit (dword=true) or 16bit (dword=false) value
// from a given address and store it in reg_dst
static void dyn_read_word(HostReg reg_addr,HostReg reg_dst,bool dword) {
	gen_mem_read_inline(reg_addr, reg_dst, dword ? 4 : 2);
}

// write a 32bit (dword=true) or 16bit (dword=false) value
// from reg_val into the memory given by the address
static void dyn_write_word(HostReg reg_addr,HostReg reg_val,bool dword) {
	DRC_ACQ_STORE_WRITE();
	gen_mem_write_inline(reg_addr, reg_val, dword ? 4 : 2);
}



// effective address calculation helper, op2 has to be present!
// loads op1 into ea_reg and adds the scaled op2 and the immediate to it
static void dyn_lea_mem_mem(HostReg ea_reg,void* op1,void* op2,Bitu scale,Bits imm) {
	if (scale || imm) {
		if (op1!=NULL) {
			gen_mov_word_to_reg(ea_reg,op1,true);
			gen_mov_word_to_reg(TEMP_REG_DRC,op2,true);

			gen_lea(ea_reg,TEMP_REG_DRC,scale,imm);
		} else {
			gen_mov_word_to_reg(ea_reg,op2,true);
			gen_lea(ea_reg,scale,imm);
		}
	} else {
		gen_mov_word_to_reg(ea_reg,op2,true);
		if (op1!=NULL) gen_add(ea_reg,op1);
	}
}

// effective address calculation helper
// loads op1 into ea_reg and adds the scaled op2 and the immediate to it
// op1 is cpu_regs[op1_index], op2 is cpu_regs[op2_index] 
static void dyn_lea_regval_regval(HostReg ea_reg,Bitu op1_index,Bitu op2_index,Bitu scale,Bits imm) {
	if (scale || imm) {
		MOV_REG_VAL_TO_HOST_REG(ea_reg,op1_index);
		MOV_REG_VAL_TO_HOST_REG(TEMP_REG_DRC,op2_index);

		gen_lea(ea_reg,TEMP_REG_DRC,scale,imm);
	} else {
		MOV_REG_VAL_TO_HOST_REG(ea_reg,op2_index);
		ADD_REG_VAL_TO_HOST_REG(ea_reg,op1_index);
	}
}

// effective address calculation helper
// loads op1 into ea_reg and adds the scaled op2 and the immediate to it
// op2 is cpu_regs[op2_index] 
static void dyn_lea_mem_regval(HostReg ea_reg,void* op1,Bitu op2_index,Bitu scale,Bits imm) {
	if (scale || imm) {
		if (op1!=NULL) {
			gen_mov_word_to_reg(ea_reg,op1,true);
			MOV_REG_VAL_TO_HOST_REG(TEMP_REG_DRC,op2_index);

			gen_lea(ea_reg,TEMP_REG_DRC,scale,imm);
		} else {
			MOV_REG_VAL_TO_HOST_REG(ea_reg,op2_index);
			gen_lea(ea_reg,scale,imm);
		}
	} else {
		MOV_REG_VAL_TO_HOST_REG(ea_reg,op2_index);
		if (op1!=NULL) gen_add(ea_reg,op1);
	}
}

// effective address calculation helper
// loads op1 into ea_reg and adds the scaled op2 and the immediate to it
// op1 is Segs[op1_index], op2 is cpu_regs[op2_index] 
static void dyn_lea_segphys_regval(HostReg ea_reg,Bitu op1_index,Bitu op2_index,Bitu scale,Bits imm) {
	if (scale || imm) {
		MOV_SEG_PHYS_TO_HOST_REG(ea_reg,op1_index);
		MOV_REG_VAL_TO_HOST_REG(TEMP_REG_DRC,op2_index);

		gen_lea(ea_reg,TEMP_REG_DRC,scale,imm);
	} else {
		MOV_REG_VAL_TO_HOST_REG(ea_reg,op2_index);
		ADD_SEG_PHYS_TO_HOST_REG(ea_reg,op1_index);
	}
}


// calculate the effective address and store it in ea_reg
static void dyn_fill_ea(HostReg ea_reg,bool addseg=true) {
	Bit8u seg_base=DRC_SEG_DS;
	if (!decode.big_addr) {
		Bits imm;
		switch (decode.modrm.mod) {
		case 0:imm=0;break;
		case 1:imm=(Bit8s)decode_fetchb();break;
		case 2:imm=(Bit16s)decode_fetchw();break;
		}
		switch (decode.modrm.rm) {
		case 0:// BX+SI
			DYN_LEA_REG_VAL_REG_VAL(ea_reg,DRC_REG_EBX,DRC_REG_ESI,0,imm);
			break;
		case 1:// BX+DI
			DYN_LEA_REG_VAL_REG_VAL(ea_reg,DRC_REG_EBX,DRC_REG_EDI,0,imm);
			break;
		case 2:// BP+SI
			DYN_LEA_REG_VAL_REG_VAL(ea_reg,DRC_REG_EBP,DRC_REG_ESI,0,imm);
			DYN_EA_SEG_SS;
			break;
		case 3:// BP+DI
			DYN_LEA_REG_VAL_REG_VAL(ea_reg,DRC_REG_EBP,DRC_REG_EDI,0,imm);
			DYN_EA_SEG_SS;
			break;
		case 4:// SI
			MOV_REG_VAL_TO_HOST_REG(ea_reg,DRC_REG_ESI);
			if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
			break;
		case 5:// DI
			MOV_REG_VAL_TO_HOST_REG(ea_reg,DRC_REG_EDI);
			if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
			break;
		case 6:// imm/BP
			if (!decode.modrm.mod) {
				imm=decode_fetchw();
				gen_mov_dword_to_reg_imm(ea_reg,(Bit32u)imm);
				goto skip_extend_word;
			} else {
				MOV_REG_VAL_TO_HOST_REG(ea_reg,DRC_REG_EBP);
				gen_add_imm(ea_reg,(Bit32u)imm);
				DYN_EA_SEG_SS;
			}
			break;
		case 7: // BX
			MOV_REG_VAL_TO_HOST_REG(ea_reg,DRC_REG_EBX);
			if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
			break;
		}
		// zero out the high 16bit so ea_reg can be used as full register
		gen_extend_word(false,ea_reg);
skip_extend_word:
		if (addseg) {
			// add the physical segment value if requested
			ADD_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
		}
	} else {
		Bits imm=0;
		Bit8u base_reg;
		Bit8u scaled_reg;
		Bitu scale=0;
		switch (decode.modrm.rm) {
		case 0:base_reg=DRC_REG_EAX;break;
		case 1:base_reg=DRC_REG_ECX;break;
		case 2:base_reg=DRC_REG_EDX;break;
		case 3:base_reg=DRC_REG_EBX;break;
		case 4:	// SIB
			{
				Bitu sib=decode_fetchb();
				bool scaled_reg_used=false;
				static Bit8u scaledtable[8]={
					DRC_REG_EAX,DRC_REG_ECX,DRC_REG_EDX,DRC_REG_EBX,
							0,DRC_REG_EBP,DRC_REG_ESI,DRC_REG_EDI
				};
				// see if scaling should be used and which register is to be scaled in this case
				if (((sib >> 3) &7)!=4) scaled_reg_used=true;
				scaled_reg=scaledtable[(sib >> 3) &7];
				scale=(sib >> 6);

				switch (sib & 7) {
				case 0:base_reg=DRC_REG_EAX;break;
				case 1:base_reg=DRC_REG_ECX;break;
				case 2:base_reg=DRC_REG_EDX;break;
				case 3:base_reg=DRC_REG_EBX;break;
				case 4:base_reg=DRC_REG_ESP;DYN_EA_SEG_SS;break;
				case 5:
					if (decode.modrm.mod) {
						base_reg=DRC_REG_EBP;DYN_EA_SEG_SS;
					} else {
						// no basereg, maybe scalereg
						Bitu val;
						// try to get a pointer to the next dword code position
						if (decode_fetchd_imm(val)) {
							// succeeded, use the pointer to avoid code invalidation
							if (!addseg) {
								if (!scaled_reg_used) {
									gen_mov_LE_word_to_reg(ea_reg,(void*)val,true);
								} else {
									DYN_LEA_MEM_REG_VAL(ea_reg,NULL,scaled_reg,scale,0);
									gen_add_LE(ea_reg,(void*)val);
								}
							} else {
								if (!scaled_reg_used) {
									MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
								} else {
									DYN_LEA_SEG_PHYS_REG_VAL(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base),scaled_reg,scale,0);
								}
								gen_add_LE(ea_reg,(void*)val);
							}
							return;
						}
						// couldn't get a pointer, use the current value
						imm=(Bit32s)val;

						if (!addseg) {
							if (!scaled_reg_used) {
								gen_mov_dword_to_reg_imm(ea_reg,(Bit32u)imm);
							} else {
								DYN_LEA_MEM_REG_VAL(ea_reg,NULL,scaled_reg,scale,imm);
							}
						} else {
							if (!scaled_reg_used) {
								MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
								if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
							} else {
								DYN_LEA_SEG_PHYS_REG_VAL(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base),scaled_reg,scale,imm);
							}
						}

						return;
					}
					break;
				case 6:base_reg=DRC_REG_ESI;break;
				case 7:base_reg=DRC_REG_EDI;break;
				}
				// basereg, maybe scalereg
				switch (decode.modrm.mod) {
				case 1:
					imm=(Bit8s)decode_fetchb();
					break;
				case 2: {
					Bitu val;
					// try to get a pointer to the next dword code position
					if (decode_fetchd_imm(val)) {
						// succeeded, use the pointer to avoid code invalidation
						if (!addseg) {
							if (!scaled_reg_used) {
								MOV_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
								gen_add_LE(ea_reg,(void*)val);
							} else {
								DYN_LEA_REG_VAL_REG_VAL(ea_reg,base_reg,scaled_reg,scale,0);
								gen_add_LE(ea_reg,(void*)val);
							}
						} else {
							if (!scaled_reg_used) {
								MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
							} else {
								DYN_LEA_SEG_PHYS_REG_VAL(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base),scaled_reg,scale,0);
							}
							ADD_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
							gen_add_LE(ea_reg,(void*)val);
						}
						return;
					}
					// couldn't get a pointer, use the current value
					imm=(Bit32s)val;
					break;
					}
				}

				if (!addseg) {
					if (!scaled_reg_used) {
						MOV_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
						gen_add_imm(ea_reg,(Bit32u)imm);
					} else {
						DYN_LEA_REG_VAL_REG_VAL(ea_reg,base_reg,scaled_reg,scale,imm);
					}
				} else {
					if (!scaled_reg_used) {
						MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
						ADD_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
						if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
					} else {
						DYN_LEA_SEG_PHYS_REG_VAL(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base),scaled_reg,scale,imm);
						ADD_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
					}
				}

				return;
			}	
			break;	// SIB Break
		case 5:
			if (decode.modrm.mod) {
				base_reg=DRC_REG_EBP;DYN_EA_SEG_SS;
			} else {
				// no base, no scalereg

				imm=(Bit32s)decode_fetchd();
				if (!addseg) {
					gen_mov_dword_to_reg_imm(ea_reg,(Bit32u)imm);
				} else {
					MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
					if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
				}

				return;
			}
			break;
		case 6:base_reg=DRC_REG_ESI;break;
		case 7:base_reg=DRC_REG_EDI;break;
		}

		// no scalereg, but basereg

		switch (decode.modrm.mod) {
		case 1:
			imm=(Bit8s)decode_fetchb();
			break;
		case 2: {
			Bitu val;
			// try to get a pointer to the next dword code position
			if (decode_fetchd_imm(val)) {
				// succeeded, use the pointer to avoid code invalidation
				if (!addseg) {
					MOV_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
					gen_add_LE(ea_reg,(void*)val);
				} else {
					MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
					ADD_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
					gen_add_LE(ea_reg,(void*)val);
				}
				return;
			}
			// couldn't get a pointer, use the current value
			imm=(Bit32s)val;
			break;
			}
		}

		if (!addseg) {
			MOV_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
			if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
		} else {
			MOV_SEG_PHYS_TO_HOST_REG(ea_reg,(decode.seg_prefix_used ? decode.seg_prefix : seg_base));
			ADD_REG_VAL_TO_HOST_REG(ea_reg,base_reg);
			if (imm) gen_add_imm(ea_reg,(Bit32u)imm);
		}
	}
}



// add code that checks if port access is allowed
// the port is given in a register
#if C_TARGETCPU == POWERPC
#define DRC_IOCHK_TMP HOST_R9
#else
#define DRC_IOCHK_TMP TEMP_REG_DRC
#endif
static void dyn_add_iocheck_call(HostReg reg_port,Bit8u const_port,bool is_const,Bitu access_size) {
	DRC_PTR_SIZE_IM br_skip=0;
	const bool guarded=!cpu.pmode;
	if (guarded) {
		gen_mov_byte_to_reg_low(DRC_IOCHK_TMP,(void*)&cpu.pmode);
		br_skip=gen_create_branch_on_zero(DRC_IOCHK_TMP,true);
	}
	if (is_const) gen_call_function_II((void *)&CPU_IO_Exception,const_port,access_size,true);
	else gen_call_function_RI((void *)&CPU_IO_Exception,reg_port,access_size,true);
	dyn_check_exception(FC_RETOP);
	if (guarded) gen_fill_branch(br_skip);
}

static void dyn_add_iocheck(HostReg reg_port,Bitu access_size) {
	dyn_add_iocheck_call(reg_port,0,false,access_size);
}

// add code that checks if port access is allowed
// the port is a constant
static void dyn_add_iocheck_var(Bit8u accessed_port,Bitu access_size) {
	dyn_add_iocheck_call(DRC_IOCHK_TMP,accessed_port,true,access_size);
}



// save back the address register
static void gen_protect_addr_reg(void) {
#ifdef DRC_PROTECT_ADDR_REG
	gen_mov_word_from_reg(FC_ADDR,&core_dynrec.protected_regs[FC_ADDR],true);
#endif
}

// restore the address register
static void gen_restore_addr_reg(void) {
#ifdef DRC_PROTECT_ADDR_REG
	gen_mov_word_to_reg(FC_ADDR,&core_dynrec.protected_regs[FC_ADDR],true);
#endif
}

// save back an arbitrary register
static void gen_protect_reg(HostReg reg) {
	gen_mov_word_from_reg(reg,&core_dynrec.protected_regs[reg],true);
}

// restore an arbitrary register
static void gen_restore_reg(HostReg reg) {
	gen_mov_word_to_reg(reg,&core_dynrec.protected_regs[reg],true);
}

// restore an arbitrary register into a different register
static void gen_restore_reg(HostReg reg,HostReg dest_reg) {
	gen_mov_word_to_reg(dest_reg,&core_dynrec.protected_regs[reg],true);
}



// flags optimization functions
// they try to find out if a function can be replaced by another
// one that does not generate any flags at all

static Bitu mf_functions_num=0;
static struct {
	Bit8u* pos;
	void* fct_ptr;
	Bitu ftype;
	Bit8s cap_slot;
} mf_functions[64];
#if defined(__WIIU__)
#define A206B_CAP_OFF(slot) ((Bits)(offsetof(CPU_Regs, a206_cap) + (slot)*8))
#define A206B_FILL(ct) do { if (mf_functions[ct].cap_slot>=0) { \
		a206_prod[mf_functions[ct].cap_slot].elided=true; \
		gen_fill_function_ptr_cap(mf_functions[ct].pos,mf_functions[ct].fct_ptr,mf_functions[ct].ftype,A206B_CAP_OFF(mf_functions[ct].cap_slot)); } \
	else gen_fill_function_ptr(mf_functions[ct].pos,mf_functions[ct].fct_ptr,mf_functions[ct].ftype); } while (0)
#else
#define A206B_FILL(ct) gen_fill_function_ptr(mf_functions[ct].pos,mf_functions[ct].fct_ptr,mf_functions[ct].ftype)
#endif
#if defined(__WIIU__)
static Bitu a206b_slots_used;
static struct { Bitu ftype; bool elided; } a206_prod[A206B_CAP_SLOTS];
#define A206_DESC_MAX 128
#define A206_DSLOT_MAX 512
static Bit8u a206_dslot[A206_DSLOT_MAX];
static Bitu a206_dslot_used;
static struct { Bit16u start; Bit8u n; Bit8u prior_only; Bit32u op_off; } a206_desc[A206_DESC_MAX];
static Bitu a206_desc_num;
#endif

static void InitFlagsOptimization(void) {
	mf_functions_num=0;
#if defined(__WIIU__)
	a206b_slots_used=0; a206_dslot_used=0; a206_desc_num=0; a206_cur_desc=-1;
#endif
}

// replace all queued functions with their simpler variants
// because the current instruction destroys all condition flags and
// the flags are not required before
static void InvalidateFlags(void) {
#ifdef DRC_FLAGS_INVALIDATION
	for (Bitu ct=0; ct<mf_functions_num; ct++) {
		A206B_FILL(ct);
	}
	mf_functions_num=0;
#endif
}

// replace all queued functions with their simpler variants
// because the current instruction destroys all condition flags and
// the flags are not required before
static void InvalidateFlags(void* current_simple_function,Bitu flags_type) {
#ifdef DRC_FLAGS_INVALIDATION
	for (Bitu ct=0; ct<mf_functions_num; ct++) {
		A206B_FILL(ct);
	}
	mf_functions_num=1;
	mf_functions[0].pos=cache.pos;
	mf_functions[0].fct_ptr=current_simple_function;
	mf_functions[0].ftype=flags_type;
	mf_functions[0].cap_slot=-1;
#endif
}

// enqueue this instruction, if later an instruction is encountered that
// destroys all condition flags and the flags weren't needed in-between
// this function can be replaced by a simpler one as well
static void InvalidateFlagsPartially(void* current_simple_function,Bitu flags_type) {
#ifdef DRC_FLAGS_INVALIDATION
	mf_functions[mf_functions_num].pos=cache.pos;
	mf_functions[mf_functions_num].fct_ptr=current_simple_function;
	mf_functions[mf_functions_num].ftype=flags_type;
	mf_functions[mf_functions_num].cap_slot=-1;
	mf_functions_num++;
#endif
}

// enqueue this instruction, if later an instruction is encountered that
// destroys all condition flags and the flags weren't needed in-between
// this function can be replaced by a simpler one as well
static void InvalidateFlagsPartially(void* current_simple_function,DRC_PTR_SIZE_IM cpos,Bitu flags_type) {
#ifdef DRC_FLAGS_INVALIDATION
	mf_functions[mf_functions_num].pos=(Bit8u*)cpos;
	mf_functions[mf_functions_num].fct_ptr=current_simple_function;
	mf_functions[mf_functions_num].ftype=flags_type;
	mf_functions[mf_functions_num].cap_slot=-1;
	mf_functions_num++;
#endif
}

// the current function needs the condition flags thus reset the queue
static void AcquireFlags(Bitu flags_mask) {
#ifdef DRC_FLAGS_INVALIDATION
	mf_functions_num=0;
#endif
}

#if defined(__WIIU__)
static void A206bCross(bool prior_ops_only) {
#ifdef DRC_FLAGS_INVALIDATION
	Bitu kept=0;
	for (Bitu ct=0; ct<mf_functions_num; ct++) {
		bool keep=true;
		if (!(prior_ops_only && mf_functions[ct].pos >= decode.op_cache_pos) && mf_functions[ct].cap_slot<0) {
			if (!gen_capture_fits(mf_functions[ct].ftype) || !a206_rebuildable(mf_functions[ct].ftype)) { keep=false; }
			else if (a206b_slots_used>=A206B_CAP_SLOTS) { keep=false; }
			else {
				Bitu sl=a206b_slots_used++;
				mf_functions[ct].cap_slot=(Bit8s)sl; a206_prod[sl].ftype=mf_functions[ct].ftype; a206_prod[sl].elided=false;
			}
		}
		if (keep) mf_functions[kept++]=mf_functions[ct];
	}
	mf_functions_num=kept;
	Bitu n=0;
	for (Bitu ct=0; ct<mf_functions_num; ct++)
		if (mf_functions[ct].cap_slot>=0 && !(prior_ops_only && mf_functions[ct].pos >= decode.op_cache_pos)) n++;
	if (!n) { a206_cur_desc=-1; return; }
	if (a206_desc_num>=A206_DESC_MAX || a206_dslot_used+n>A206_DSLOT_MAX) {
 mf_functions_num=0; a206_cur_desc=-1; return;
	}
	Bitu d=a206_desc_num++;
	a206_desc[d].start=(Bit16u)a206_dslot_used; a206_desc[d].n=(Bit8u)n; a206_desc[d].prior_only=prior_ops_only;
	Bit32u off=(Bit32u)(decode.op_start-decode.code_start); if (!cpu.code.big) off&=0xffff;
	a206_desc[d].op_off=off;
	for (Bitu ct=0; ct<mf_functions_num; ct++)
		if (mf_functions[ct].cap_slot>=0 && !(prior_ops_only && mf_functions[ct].pos >= decode.op_cache_pos))
			a206_dslot[a206_dslot_used++]=(Bit8u)mf_functions[ct].cap_slot;
	a206_cur_desc=(Bit16s)d;
#endif
}

static void a206_emit_rebuild(Bit16s desc, Bit32u eip_change) {
	if (desc<0 && !cpu.code.big) eip_change&=0xffff;
	if (desc<0) {
		for (Bitu d=a206_desc_num; d-- > 0; ) if (a206_desc[d].op_off==eip_change && a206_desc[d].prior_only) { desc=(Bit16s)d; break; }
		if (desc<0) return;
	}
	Bitu st=a206_desc[desc].start, n=a206_desc[desc].n, first=0;
	for (Bitu i=0; i<n; i++) if (!a206_prod[a206_dslot[st+i]].elided) first=i+1;
	if (first>=n) return;
	Bit32u data[1+2*A206B_CAP_SLOTS]; Bitu w=1;
	for (Bitu i=first; i<n; i++) { Bitu sl=a206_dslot[st+i]; data[w++]=(Bit32u)a206_prod[sl].ftype; data[w++]=(Bit32u)A206B_CAP_OFF(sl); }
	data[0]=(Bit32u)(n-first);
	Bit8u * skip=cache.pos; cache_addd(0);
	Bit8u * at=cache.pos; for (Bitu i=0; i<w; i++) cache_addd(data[i]);
	*(Bit32u*)skip = 0x48000000 + (Bit32u)(cache.pos-skip);
	gen_mov_dword_to_reg_imm(FC_OP1,(Bit32u)at);
	gen_call_function_raw((void *)&dynrec_a206_rebuild);
}
#endif

static void AcquireFlagsPriorOps(void) {
#ifdef DRC_FLAGS_INVALIDATION
	Bitu kept=0;
	for (Bitu ct=0; ct<mf_functions_num; ct++)
		if (mf_functions[ct].pos >= decode.op_cache_pos) mf_functions[kept++]=mf_functions[ct];
	mf_functions_num=kept;
#endif
}

