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

// some configuring defines that specify the capabilities of this architecture
// or aspects of the recompiling

// protect FC_ADDR over function calls if necessaray
//#define DRC_PROTECT_ADDR_REG

// try to use non-flags generating functions if possible
#define DRC_FLAGS_INVALIDATION
// try to replace _simple functions by code
#define DRC_FLAGS_INVALIDATION_DCODE

// type with the same size as a pointer
#define DRC_PTR_SIZE_IM Bit32u

// calling convention modifier
#define DRC_FC /* nothing */
#define DRC_CALL_CONV /* nothing */

#define DRC_USE_REGS_ADDR
#define DRC_USE_SEGS_ADDR

// WUT neither defines _SDA_BASE_ (wut.ld folds .sdata into .data) nor sets up r13 (crt0_rpx.s)
#if defined(_CALL_SYSV) && !defined(__WIIU__)
// disable if your toolchain doesn't provide a _SDA_BASE_ symbol (r13 constant value)
#define USE_SDA_BASE
#endif

// register mapping
enum HostReg {
	HOST_R0=0,
	HOST_R1,
	HOST_R2,
	HOST_R3,
	HOST_R4,
	HOST_R5,
	HOST_R6,
	HOST_R7,
	HOST_R8,
	HOST_R9,
	HOST_R10,
	HOST_R11,
	HOST_R12,
	HOST_R13,
	HOST_R14,
	HOST_R15,
	HOST_R16,
	HOST_R17,
	HOST_R18,
	HOST_R19,
	HOST_R20,
	HOST_R21,
	HOST_R22,
	HOST_R23,
	HOST_R24,
	HOST_R25,
	HOST_R26,  // generic non-volatile (used for inline adc/sbb)
	HOST_R27,  // points to current CacheBlockDynRec (decode.block)
	HOST_R28,  // points to fpu
	HOST_R29,  // FC_ADDR
	HOST_R30,  // points to Segs
	HOST_R31,  // points to cpu_regs

	HOST_NONE
};

#define FC_REGMAP_EAX HOST_R14
#define FC_REGMAP_ECX HOST_R15
#define FC_REGMAP_EDX HOST_R16
#define FC_REGMAP_EBX HOST_R17

#define FC_SEG_DS HOST_R22

#define FC_JC_ADDR HOST_R25

static const HostReg RegParams[] = {
	HOST_R3, HOST_R4, HOST_R5, HOST_R6,
	HOST_R7, HOST_R8, HOST_R9, HOST_R10
};

#if C_FPU
#include "fpu.h"
extern struct FPU_rec fpu;
#endif


// register that holds function return values
#define FC_RETOP HOST_R3

// register used for address calculations, if the ABI does not
// state that this register is preserved across function calls
// then define DRC_PROTECT_ADDR_REG above
#define FC_ADDR HOST_R29

// register that points to Segs[]
#define FC_SEGS_ADDR HOST_R30
// register that points to cpu_regs[]
#define FC_REGS_ADDR HOST_R31

#define FC_TLBW_ADDR HOST_R24

#define FC_FLAT_MEMBASE HOST_R18

// register that holds the first parameter
#define FC_OP1 RegParams[0]

// register that holds the second parameter
#define FC_OP2 RegParams[1]

// special register that holds the third parameter for _R3 calls (byte accessible)
#define FC_OP3 RegParams[2]

// register that holds byte-accessible temporary values
#define FC_TMP_BA1 FC_OP2

// register that holds byte-accessible temporary values
#define FC_TMP_BA2 FC_OP1

// temporary register for LEA
#define TEMP_REG_DRC HOST_R10

#define IMM(op, regsd, rega, imm)           (((op)<<26)|((regsd)<<21)|((rega)<<16)|             (((Bit32u)(imm))&0xFFFF))
#define EXT(regsd, rega, regb, op, rc)      (  (31<<26)|((regsd)<<21)|((rega)<<16)|((regb)<<11)|          ((op)<<1)|(rc))
#define RLW(op, regs, rega, sh, mb, me, rc) (((op)<<26)|((regs) <<21)|((rega)<<16)|  ((sh)<<11)|((mb)<<6)|((me)<<1)|(rc))

#define IMM_OP(op, regsd, rega, imm)           cache_addd(IMM(op, regsd, rega, imm))
#define EXT_OP(regsd, rega, regb, op, rc)      cache_addd(EXT(regsd, rega, regb, op, rc))
#define RLW_OP(op, regs, rega, sh, mb, me, rc) cache_addd(RLW(op, regs, rega, sh, mb, me, rc))

// move a full register from reg_src to reg_dst
static void gen_mov_regs(HostReg reg_dst,HostReg reg_src)
{
	if (reg_dst != reg_src)
		EXT_OP(reg_src,reg_dst,reg_src,444,0); // or dst,src,src (mr dst,src)
}

// move a 16bit constant value into dest_reg
// the upper 16bit of the destination register may be destroyed
static void gen_mov_word_to_reg_imm(HostReg dest_reg,Bit16u imm)
{
	if (imm & 0x8000) {
		IMM_OP(14, dest_reg, 0, 0);          // li dest,0
		IMM_OP(24, dest_reg, dest_reg, imm); // ori dest,dest,imm
	} else {
		IMM_OP(14, dest_reg, 0, imm);        // li dest,imm
	}
}

DRC_PTR_SIZE_IM block_ptr;

// Helper for loading addresses
static HostReg INLINE gen_addr(Bit32s &addr, HostReg dest)
{
	Bit32s off;

	if ((Bit16s)addr == addr)
		return HOST_R0;

	off = addr - (Bit32s)&Segs;
	if ((Bit16s)off == off)
	{
		addr = off;
		return FC_SEGS_ADDR;
	}

	off = addr - (Bit32s)&cpu_regs;
	if ((Bit16s)off == off)
	{
		addr = off;
		return FC_REGS_ADDR;
	}

	off = addr - (Bit32s)block_ptr;
	if ((Bit16s)off == off)
	{
		addr = off;
		return HOST_R27;
	}

#if C_FPU
	off = addr - (Bit32s)&fpu;
	if ((Bit16s)off == off)
	{
		addr = off;
		return HOST_R28;
	}
#endif


	IMM_OP(15, dest, 0, ((Bit32u)addr+0x8000u)>>16); // lis dest, addr@ha
	addr = (Bit16s)addr;
	return dest;
}

// move a 32bit constant value into dest_reg
static void gen_mov_dword_to_reg_imm(HostReg dest_reg,Bit32u imm)
{
	HostReg ld = gen_addr((Bit32s&)imm, dest_reg);
	if (imm || ld != dest_reg)
		IMM_OP(14, dest_reg, ld, imm);   // addi dest_reg, ldr, imm@l
}

// move a 32bit (dword==true) or 16bit (dword==false) value from memory into dest_reg
// 16bit moves may destroy the upper 16bit of the destination register
static void gen_mov_word_to_reg(HostReg dest_reg,void* data,bool dword)
{
	Bit32s addr = (Bit32s)data;
	HostReg ld = gen_addr(addr, dest_reg);
	IMM_OP(dword ? 32:40, dest_reg, ld, addr);  // lwz/lhz dest, addr@l(ld)
}

// move a 32bit (dword==true) or 16bit (dword==false) value from host memory into dest_reg
static void gen_mov_LE_word_to_reg(HostReg dest_reg,void* data, bool dword) {
	Bit32u addr = (Bit32u)data;
	gen_mov_dword_to_reg_imm(dest_reg, addr);
	EXT_OP(dest_reg, 0, dest_reg, dword ? 534 : 790, 0); // lwbrx/lhbrx dest, 0, dest
}

// move an 8bit constant value into dest_reg
// the upper 24bit of the destination register can be destroyed
// this function does not use FC_OP1/FC_OP2 as dest_reg as these
// registers might not be directly byte-accessible on some architectures
static void gen_mov_byte_to_reg_low_imm(HostReg dest_reg,Bit8u imm) {
	gen_mov_word_to_reg_imm(dest_reg, imm);
}

// move an 8bit constant value into dest_reg
// the upper 24bit of the destination register can be destroyed
// this function can use FC_OP1/FC_OP2 as dest_reg which are
// not directly byte-accessible on some architectures
static void gen_mov_byte_to_reg_low_imm_canuseword(HostReg dest_reg,Bit8u imm) {
	gen_mov_word_to_reg_imm(dest_reg, imm);
}

// move 32bit (dword==true) or 16bit (dword==false) of a register into memory
static void gen_mov_word_from_reg(HostReg src_reg,void* dest,bool dword)
{
	Bit32s addr = (Bit32s)dest;
	HostReg ld = gen_addr(addr, HOST_R8);
	if (ld == HOST_R8 && src_reg == HOST_R8) E_Exit("DYNREC: store source clobbered by r8 scratch");
	IMM_OP(dword ? 36 : 44, src_reg, ld, addr);  // stw/sth src,addr@l(ld)
}

// move an 8bit value from memory into dest_reg
// the upper 24bit of the destination register can be destroyed
// this function does not use FC_OP1/FC_OP2 as dest_reg as these
// registers might not be directly byte-accessible on some architectures
static void gen_mov_byte_to_reg_low(HostReg dest_reg,void* data)
{
	Bit32s addr = (Bit32s)data;
	HostReg ld = gen_addr(addr, dest_reg);
	IMM_OP(34, dest_reg, ld, addr);  // lbz dest,addr@l(ld)
}

// move an 8bit value from memory into dest_reg
// the upper 24bit of the destination register can be destroyed
// this function can use FC_OP1/FC_OP2 as dest_reg which are
// not directly byte-accessible on some architectures
static void gen_mov_byte_to_reg_low_canuseword(HostReg dest_reg,void* data) {
	gen_mov_byte_to_reg_low(dest_reg, data);
}

// move the lowest 8bit of a register into memory
static void gen_mov_byte_from_reg_low(HostReg src_reg,void* dest)
{
	Bit32s addr = (Bit32s)dest;
	HostReg ld = gen_addr(addr, HOST_R8);
	if (ld == HOST_R8 && src_reg == HOST_R8) E_Exit("DYNREC: store source clobbered by r8 scratch");
	IMM_OP(38, src_reg, ld, addr);  // stb src_reg,addr@l(ld)
}

// convert an 8bit word to a 32bit dword
// the register is zero-extended (sign==false) or sign-extended (sign==true)
static void gen_extend_byte(bool sign,HostReg reg)
{
	if (sign)
		EXT_OP(reg, reg, 0, 954, 0); // extsb reg, src
	else
		RLW_OP(21, reg, reg, 0, 24, 31, 0); // rlwinm reg, src, 0, 24, 31
}

// convert a 16bit word to a 32bit dword
// the register is zero-extended (sign==false) or sign-extended (sign==true)
static void gen_extend_word(bool sign,HostReg reg)
{
	if (sign)
		EXT_OP(reg, reg, 0, 922, 0); // extsh reg, reg
	else
		RLW_OP(21, reg, reg, 0, 16, 31, 0); // rlwinm reg, reg, 0, 16, 31
}

static void gen_add_regs(HostReg dest, HostReg src) {
	EXT_OP(dest,dest,src,266,0);
}

// add a 32bit value from memory to a full register
static void gen_add(HostReg reg,void* op)
{
	gen_mov_word_to_reg(HOST_R8, op, true); // r8 = *(Bit32u*)op
	EXT_OP(reg,reg,HOST_R8,266,0);          // add reg,reg,r8
}

// add a 32bit value from host memory to a full register
static void gen_add_LE(HostReg reg,void* op)
{
	gen_mov_LE_word_to_reg(HOST_R8, op, true); // r8 = op[0]|(op[1]<<8)|(op[2]<<16)|(op[3]<<24);
	EXT_OP(reg,reg,HOST_R8,266,0);       // add reg,reg,r8
}

// add a 32bit constant value to a full register
static void gen_add_imm(HostReg reg,Bit32u imm)
{
	if (reg == HOST_R0 && imm) E_Exit("DYNREC: gen_add_imm on r0 would load, not add");
	if ((Bit16s)imm != (Bit32s)imm)
		IMM_OP(15, reg, reg, (imm+0x8000)>>16); // addis reg,reg,imm@ha
	if ((Bit16s)imm)
		IMM_OP(14, reg, reg, imm);              // addi reg, reg, imm@l
}

// and a 32bit constant value with a full register
static void gen_and_imm(HostReg reg,Bit32u imm) {
	Bits sbit,ebit,tbit,bbit,abit,i;

	// sbit = number of leading 0 bits
	// ebit = number of trailing 0 bits
	// tbit = number of total 0 bits
	// bbit = number of leading 1 bits
	// abit = number of trailing 1 bits

	if (imm == 0xFFFFFFFF)
		return;

	if (!imm)
		return gen_mov_word_to_reg_imm(reg, 0);

	sbit = ebit = tbit = bbit = abit = 0;
	for (i=0; i < 32; i++)
	{
		if (!(imm & (1<<(31-i))))
		{
			abit = 0;
			tbit++;
			if (sbit == i)
				sbit++;
			ebit++;
		}
		else
		{
			ebit = 0;
			if (bbit == i)
				bbit++;
			abit++;
		}
	}

	if (sbit + ebit == tbit)
	{
		RLW_OP(21,reg,reg,0,sbit,31-ebit,0); // rlwinm reg,reg,0,sbit,31-ebit
		return;
	}

	if (sbit >= 16)
	{
		IMM_OP(28,reg,reg,imm); // andi. reg,reg,imm
		return;
	}
	if (ebit >= 16)
	{
		IMM_OP(29,reg,reg,imm>>16); // andis. reg,reg,(imm>>16)
		return;
	}

	if (bbit + abit == (32 - tbit))
	{
		RLW_OP(21,reg,reg,0,32-abit,bbit-1,0); // rlwinm reg,reg,0,32-abit,bbit-1
		return;
	}

	IMM_OP(28, reg, HOST_R0, imm); // andi. r0, reg, imm@l
	IMM_OP(29, reg, reg, imm>>16); // andis. reg, reg, imm@h
	EXT_OP(reg, reg, HOST_R0, 444, 0); // or reg, reg, r0
}

// move a 32bit constant value into memory
static void gen_mov_direct_dword(void* dest,Bit32u imm) {
	gen_mov_dword_to_reg_imm(HOST_R9, imm);
	gen_mov_word_from_reg(HOST_R9, dest, 1);
}

// move an address into memory (assumes address != NULL)
static void INLINE gen_mov_direct_ptr(void* dest,DRC_PTR_SIZE_IM imm)
{
	block_ptr = 0;
	gen_mov_dword_to_reg_imm(HOST_R27, imm);
	// this will be used to look-up the linked blocks
	block_ptr = imm;
	gen_mov_word_from_reg(HOST_R27, dest, 1);
}

// add a 32bit (dword==true) or 16bit (dword==false) constant value to a 32bit memory value
static void gen_add_direct_word(void* dest,Bit32u imm,bool dword)
{
	HostReg ld;
	Bit32s addr = (Bit32s)dest;

	if (!dword)
	{
		imm &= 0xFFFF;
		addr += 2;
	}

	if (!imm)
		return;

	ld = gen_addr(addr, HOST_R8);
	IMM_OP(dword ? 32 : 40, HOST_R9, ld, addr); // lwz/lhz r9, addr@l(ld)
	if (dword && (Bit16s)imm != (Bit32s)imm)
		IMM_OP(15, HOST_R9, HOST_R9, (imm+0x8000)>>16); // addis r9,r9,imm@ha
	if (!dword || (Bit16s)imm)
		IMM_OP(14, HOST_R9, HOST_R9, imm);      // addi r9,r9,imm@l
	IMM_OP(dword ? 36 : 44, HOST_R9, ld, addr); // stw/sth r9, addr@l(ld)
}

// subtract a 32bit (dword==true) or 16bit (dword==false) constant value from a 32-bit memory value
static void gen_sub_direct_word(void* dest,Bit32u imm,bool dword) {
	gen_add_direct_word(dest, -(Bit32s)imm, dword);
}

// effective address calculation, destination is dest_reg
// scale_reg is scaled by scale (scale_reg*(2^scale)) and
// added to dest_reg, then the immediate value is added
static INLINE void gen_lea(HostReg dest_reg,HostReg scale_reg,Bitu scale,Bits imm)
{
	if (scale)
	{
		RLW_OP(21, scale_reg, HOST_R8, scale, 0, 31-scale, 0); // slwi scale_reg,r8,scale
		scale_reg = HOST_R8;
	}

	gen_add_imm(dest_reg, imm);
	EXT_OP(dest_reg, dest_reg, scale_reg, 266, 0); // add dest,dest,scaled
}

// effective address calculation, destination is dest_reg
// dest_reg is scaled by scale (dest_reg*(2^scale)),
// then the immediate value is added
static INLINE void gen_lea(HostReg dest_reg,Bitu scale,Bits imm)
{
	if (scale)
	{
		RLW_OP(21, dest_reg, dest_reg, scale, 0, 31-scale, 0); // slwi dest,dest,scale
	}

	gen_add_imm(dest_reg, imm);
}

// helper function to choose direct or indirect call
static int INLINE do_gen_call(void *func, Bit32u *pos, bool pad)
{
	Bit32s f = (Bit32s)func;
	Bit32s off = f - (Bit32s)pos;

	// relative branches are limited to +/- ~32MB
	if (off < 0x02000000 && off >= -0x02000000)
	{
		pos[0] = 0x48000001 | (off & 0x03FFFFFC); // bl func
		if (pad)
		{
			pos[1] = 0x4800000C;       // b 12+
			pos[2] = pos[3] = IMM(24, 0, 0, 0); // nop
			return 16;
		}
		return 4;
	}

	pos[0] = IMM(15, HOST_R8, 0, f>>16);      // lis r8,imm@h
	pos[1] = IMM(24, HOST_R8, HOST_R8, f);    // ori r8,r8,imm@l
	pos[2] = EXT(HOST_R8, 9, 0, 467, 0);      // mtctr r8
	pos[3] = IMM(19, 0x14, 0, (528<<1)|1); // bctrl
	return 16;
}

static void gen_regmap_load(void);
static void gen_regmap_flush(void);
static void gen_regmap_reload(void);

// generate a call to a parameterless function
static void INLINE gen_call_function_raw(void * func,bool fastcall=true,bool esp_safe=false)
{
	cache.pos += do_gen_call(func, (Bit32u*)cache.pos, fastcall);
}

// generate a call to a function with paramcount parameters
// note: the parameters are loaded in the architecture specific way
// using the gen_load_param_ functions below
static Bit32u INLINE gen_call_function_setup(void * func,Bitu paramcount,bool fastcall=false,bool esp_safe=false)
{
	Bit32u proc_addr=(Bit32u)cache.pos;
	gen_call_function_raw(func,fastcall,esp_safe);
	return proc_addr;
}

// load an immediate value as param'th function parameter
static void INLINE gen_load_param_imm(Bitu imm,Bitu param) {
	gen_mov_dword_to_reg_imm(RegParams[param], imm);
}

// load an address as param'th function parameter
static void INLINE gen_load_param_addr(Bitu addr,Bitu param) {
	gen_load_param_imm(addr, param);
}

// load a host-register as param'th function parameter
static void INLINE gen_load_param_reg(Bitu reg,Bitu param) {
	gen_mov_regs(RegParams[param], (HostReg)reg);
}

// load a value from memory as param'th function parameter
static void INLINE gen_load_param_mem(Bitu mem,Bitu param) {
	gen_mov_word_to_reg(RegParams[param], (void*)mem, true);
}

// jump to an address pointed at by ptr, offset is in imm
static void gen_jmp_ptr(void * ptr,Bits imm=0) {
	gen_mov_word_to_reg(HOST_R8,ptr,true);                // r8 = *(Bit32u*)ptr
	if ((Bit16s)imm != (Bit32s)imm)
		IMM_OP(15, HOST_R8, HOST_R8, (imm + 0x8000)>>16); // addis r8, r8, imm@ha
	IMM_OP(32, HOST_R8, HOST_R8, imm);                    // lwz r8, imm@l(r8)
	EXT_OP(HOST_R8, 9, 0, 467, 0);                        // mtctr r8
	IMM_OP(19, 0x14, 0, 528<<1);                       // bctr
}

static void gen_direct_link(CacheBlockDynRec * block, Bitu index) {
	Bit8u * target = link_blocks[index].cache.start;
	Bit32s disp = (Bit32s)(target - cache.pos);
	cache_addd(0x48000000 | (((Bit32u)disp) & 0x03FFFFFC));
	block->link[index].branch_addr = cache.pos - 4;
}

// short conditional jump (+-127 bytes) if register is zero
// the destination is set by gen_fill_branch() later
static Bit32u gen_create_branch_on_zero(HostReg reg,bool dword)
{
	if (!dword)
		IMM_OP(28,reg,HOST_R0,0xFFFF); // andi. r0,reg,0xFFFF
	else
		IMM_OP(11, 0, reg, 0);         // cmpwi cr0, reg, 0

	IMM_OP(16, 0x0C, 2, 0); // bc 12,CR0[Z] (beq)
	return ((Bit32u)cache.pos-4);
}

// short conditional jump (+-127 bytes) if register is nonzero
// the destination is set by gen_fill_branch() later
static Bit32u gen_create_branch_on_nonzero(HostReg reg,bool dword)
{
	if (!dword)
		IMM_OP(28,reg,HOST_R0,0xFFFF); // andi. r0,reg,0xFFFF
	else
		IMM_OP(11, 0, reg, 0);         // cmpwi cr0, reg, 0

	IMM_OP(16, 0x04, 2, 0); // bc 4,CR0[Z] (bne)
	return ((Bit32u)cache.pos-4);
}

// calculate relative offset and fill it into the location pointed to by data
static void gen_fill_branch(DRC_PTR_SIZE_IM data)
{
	{
		Bits len=(Bit32u)cache.pos-data;
		if (len<0) len=-len;
		if (len >= 0x8000) E_Exit("DYNREC: short branch out of range (%d bytes)",(int)len);
	}

	((Bit16u*)data)[1] =((Bit32u)cache.pos-data) & 0xFFFC;
}


// conditional jump if register is nonzero
// for isdword==true the 32bit of the register are tested
// for isdword==false the lowest 8bit of the register are tested
static Bit32u gen_create_branch_long_nonzero(HostReg reg,bool dword)
{
	if (!dword)
		IMM_OP(28,reg,HOST_R0,0xFF); // andi. r0,reg,0xFF
	else
		IMM_OP(11, 0, reg, 0);       // cmpwi cr0, reg, 0

	IMM_OP(16, 0x04, 2, 0); // bne
	return ((Bit32u)cache.pos-4);
}

// compare 32bit-register against zero and jump if value less/equal than zero
static Bit32u gen_create_branch_long_leqzero(HostReg reg)
{
	IMM_OP(11, 0, reg, 0); // cmpwi cr0, reg, 0

	IMM_OP(16, 0x04, 1, 0); // ble
	return ((Bit32u)cache.pos-4);
}

// calculate long relative offset and fill it into the location pointed to by data
static void gen_fill_branch_long(Bit32u data) {
	return gen_fill_branch((DRC_PTR_SIZE_IM)data);
}

static void gen_jmp_cache_probe(int eip_src = -1, bool dword = true)
{
	Bit32s cs_off = (Bit32s)(void*)&Segs.phys[DRC_SEG_CS];
	HostReg cs_base = gen_addr(cs_off, HOST_R10);
	IMM_OP(32, HOST_R10, cs_base, cs_off);

	if (eip_src >= 0) {
		EXT_OP(HOST_R9, (HostReg)eip_src, HOST_R10, 266, 0);
	} else {
		Bit32s eip_off = (Bit32s)(void*)&reg_eip;
		HostReg eip_base = gen_addr(eip_off, HOST_R9);
		IMM_OP(32, HOST_R9, eip_base, eip_off);
		EXT_OP(HOST_R9, HOST_R9, HOST_R10, 266, 0);
	}

	RLW_OP(21, HOST_R9, HOST_R11, 3, 32-DRC_JC_BITS-3, 28, 0);

	EXT_OP(HOST_R11, HOST_R11, FC_JC_ADDR, 266, 0);

	IMM_OP(32, HOST_R10, HOST_R11, 0);

	IMM_OP(32, HOST_R12, HOST_R11, 4);

	EXT_OP(0, HOST_R10, HOST_R9, 0, 0);

	IMM_OP(16, 0x04, 2, 0);
	DRC_PTR_SIZE_IM miss_branch = (DRC_PTR_SIZE_IM)(cache.pos - 4);

	Bit32u cg_lo = (Bit32u)(void*)cache_code;
	Bit32u cg_hi = cg_lo + CACHE_TOTAL;
	DRC_PTR_SIZE_IM lo_b, hi_b;
	IMM_OP(15, HOST_R10, 0, cg_lo >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, cg_lo);
	EXT_OP(4, HOST_R12, HOST_R10, 0, 0);
	IMM_OP(16, 0x0C, 4, 0);
	lo_b = (DRC_PTR_SIZE_IM)(cache.pos - 4);
	IMM_OP(15, HOST_R10, 0, cg_hi >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, cg_hi);
	EXT_OP(4, HOST_R12, HOST_R10, 0, 0);
	IMM_OP(16, 0x04, 4, 0);
	hi_b = (DRC_PTR_SIZE_IM)(cache.pos - 4);

	if (eip_src >= 0) {
		gen_mov_word_from_reg((HostReg)eip_src,
			dword ? (void*)&reg_eip : (void*)&reg_ip, dword);
	}

	EXT_OP(HOST_R12, 9, 0, 467, 0);

	IMM_OP(19, 0x14, 0, 528 << 1);

	gen_fill_branch(miss_branch);
	gen_fill_branch(lo_b);
	gen_fill_branch(hi_b);

	if (eip_src >= 0) {
		gen_mov_word_from_reg((HostReg)eip_src,
			dword ? (void*)&reg_eip : (void*)&reg_ip, dword);
	}
}

#include "paging.h"

#define TLB_SCRATCH1 HOST_R11
#define TLB_SCRATCH2 HOST_R12

#define PPC_LWZX  23
#define PPC_LBZX  87
#define PPC_STWX  151
#define PPC_STBX  215
#define PPC_LWBRX 534
#define PPC_LHBRX 790
#define PPC_STWBRX 662
#define PPC_STHBRX 918

static void gen_tlb_lookup_preamble(HostReg reg_addr,
                                     void* tlb_array,
                                     Bit16u page_limit,
                                     Bit32u &slow_branch1, Bit32u &slow_branch2,
                                     Bit32u &slow_branch3)
{
	slow_branch3 = 0;

	if (page_limit > 0) {
		RLW_OP(21, reg_addr, TLB_SCRATCH1, 0, 20, 31, 0);
		IMM_OP(11, 0, TLB_SCRATCH1, page_limit);
		IMM_OP(16, 0x04, 0, 0);
		slow_branch1 = (Bit32u)cache.pos - 4;
	} else {
		slow_branch1 = 0;
	}

	RLW_OP(21, reg_addr, TLB_SCRATCH2, 20, 12, 31, 0);

	RLW_OP(21, TLB_SCRATCH2, TLB_SCRATCH2, 2, 0, 29, 0);

	Bit32u tlb_base = (Bit32u)tlb_array;

#if defined(FC_TLBW_ADDR)
	if (tlb_array == (void*)&paging.tlb.write[0]) {
		EXT_OP(TLB_SCRATCH1, FC_TLBW_ADDR, TLB_SCRATCH2, PPC_LWZX, 0);
	} else {
		IMM_OP(15, TLB_SCRATCH1, 0, tlb_base >> 16);
		IMM_OP(24, TLB_SCRATCH1, TLB_SCRATCH1, tlb_base);
		EXT_OP(TLB_SCRATCH1, TLB_SCRATCH1, TLB_SCRATCH2, PPC_LWZX, 0);
	}
#else
	IMM_OP(15, TLB_SCRATCH1, 0, tlb_base >> 16);
	IMM_OP(24, TLB_SCRATCH1, TLB_SCRATCH1, tlb_base);

	EXT_OP(TLB_SCRATCH1, TLB_SCRATCH1, TLB_SCRATCH2, PPC_LWZX, 0);
#endif

	IMM_OP(11, 0, TLB_SCRATCH1, 0);
	IMM_OP(16, 0x0C, 2, 0);
	slow_branch2 = (Bit32u)cache.pos - 4;

	EXT_OP(TLB_SCRATCH1, TLB_SCRATCH1, reg_addr, 266, 0);
}

static void gen_fill_branch_forward(Bit32u branch_pos)
{
	Bit32s off = (Bit32s)((Bit32u)cache.pos - branch_pos);
	*(Bit32u*)branch_pos = 0x48000000 | (off & 0x03FFFFFC);
}

static Bit32u gen_create_branch_forward(void)
{
	IMM_OP(18, 0, 0, 0);
	return (Bit32u)cache.pos - 4;
}

static void gen_branch_to(Bit32u target_addr)
{
	Bit32s off = (Bit32s)(target_addr - (Bit32u)cache.pos);
	cache_addd(0x48000000 | (off & 0x03FFFFFC));
}

// the range is flushed/invalidated when the write window closes, see drivers/Codegen.h
static void cache_block_closing(Bit8u* block_start,Bitu block_size)
{
	Codegen::markDirty(block_start, block_size);
}

static void cache_block_before_close(void) {}

static void gen_function(void* func)
{
	Bit32s off = (Bit32s)func - (Bit32s)cache.pos;

	// relative branches are limited to +/- 32MB
	if (off < 0x02000000 && off >= -0x02000000) {
		cache_addd(0x48000000 | (off & 0x03FFFFFC)); // b func
		return;
	}

	gen_mov_dword_to_reg_imm(HOST_R8, (Bit32u)func); // r8 = func
	EXT_OP(HOST_R8, 9, 0, 467, 0);  // mtctr r8
	IMM_OP(19, 0x14, 0, 528<<1); // bctr
}

// gen_run_code is assumed to be called exactly once, gen_return_function() jumps back to it
static void* epilog_addr;
static void* epilog_addr_noflush;
static Bit8u *getCF_glue;
static Bit32u dynrec_get_cf01(void) { return get_CF() != 0; }
#if defined(__WIIU__)
static Bit8u *getZF_glue;
static Bit8u* dynrec_emit_zf_fast_stub(void);
#endif
#if defined(__WIIU__)
static Bit8u* dynrec_emit_cf_fast_stub(void);
#endif
static Bit8u* sop_glue[6];
static void dynrec_emit_sop_glues(void);
static Bit8u* cfb_stub_body;
static Bit8u* vga_fw_bglue;
static void gen_vgafw_bglue(void)
{
	vga_fw_bglue = cache.pos;
	RLW_OP(21, TLB_SCRATCH2, HOST_R9, 2, 0, 29, 0);
	RLW_OP(21, TLB_SCRATCH1, HOST_R0, 2, 22, 29, 0);
	IMM_OP(15, HOST_R10, 0, (Bit32u)ExpandTable >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, (Bit32u)ExpandTable);
	EXT_OP(HOST_R0, HOST_R10, HOST_R0, PPC_LWZX, 0);
	IMM_OP(15, HOST_R10, 0, (Bit32u)&wiiu_vga_fw >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, (Bit32u)&wiiu_vga_fw);
	IMM_OP(32, HOST_R8, HOST_R10, offsetof(WIIU_VGA_FW, linear));
	IMM_OP(32, TLB_SCRATCH1, HOST_R10, offsetof(WIIU_VGA_FW, fmm_p));
	EXT_OP(TLB_SCRATCH1, 0, TLB_SCRATCH1, PPC_LWZX, 0);
	EXT_OP(HOST_R0, HOST_R0, TLB_SCRATCH1, 28, 0);
	IMM_OP(32, TLB_SCRATCH1, HOST_R10, offsetof(WIIU_VGA_FW, fnmm_p));
	EXT_OP(TLB_SCRATCH1, 0, TLB_SCRATCH1, PPC_LWZX, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R9, PPC_LWZX, 0);
	EXT_OP(HOST_R10, HOST_R10, TLB_SCRATCH1, 28, 0);
	EXT_OP(HOST_R10, HOST_R10, HOST_R0, 444, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R9, PPC_STWX, 0);
#if defined(VGA_KEEP_CHANGES)
	IMM_OP(15, HOST_R10, 0, (Bit32u)&wiiu_vga_fw >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, (Bit32u)&wiiu_vga_fw);
	IMM_OP(32, HOST_R8, HOST_R10, offsetof(WIIU_VGA_FW, changemap));
	IMM_OP(32, TLB_SCRATCH1, HOST_R10, offsetof(WIIU_VGA_FW, wrmask_p));
	IMM_OP(34, TLB_SCRATCH1, TLB_SCRATCH1, 0);
	RLW_OP(21, HOST_R9, HOST_R0, 23, 9, 31, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R0, PPC_LBZX, 0);
	EXT_OP(HOST_R10, HOST_R10, TLB_SCRATCH1, 444, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R0, PPC_STBX, 0);
#endif
	IMM_OP(19, 0x14, 0, 16<<1);
}
static Bit8u* vga_fw_wglue;
static void gen_vgafw_wglue(void)
{
	vga_fw_wglue = cache.pos;
	RLW_OP(21, TLB_SCRATCH2, HOST_R9, 2, 0, 29, 0);
	RLW_OP(21, TLB_SCRATCH1, HOST_R0, 2, 22, 29, 0);
	RLW_OP(21, TLB_SCRATCH1, TLB_SCRATCH2, 26, 22, 29, 0);
	IMM_OP(15, HOST_R10, 0, (Bit32u)ExpandTable >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, (Bit32u)ExpandTable);
	EXT_OP(HOST_R0, HOST_R10, HOST_R0, PPC_LWZX, 0);
	EXT_OP(TLB_SCRATCH2, HOST_R10, TLB_SCRATCH2, PPC_LWZX, 0);
	IMM_OP(15, HOST_R10, 0, (Bit32u)&wiiu_vga_fw >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, (Bit32u)&wiiu_vga_fw);
	IMM_OP(32, HOST_R8, HOST_R10, offsetof(WIIU_VGA_FW, linear));
	IMM_OP(32, TLB_SCRATCH1, HOST_R10, offsetof(WIIU_VGA_FW, fmm_p));
	EXT_OP(TLB_SCRATCH1, 0, TLB_SCRATCH1, PPC_LWZX, 0);
	EXT_OP(HOST_R0, HOST_R0, TLB_SCRATCH1, 28, 0);
	EXT_OP(TLB_SCRATCH2, TLB_SCRATCH2, TLB_SCRATCH1, 28, 0);
	IMM_OP(32, TLB_SCRATCH1, HOST_R10, offsetof(WIIU_VGA_FW, fnmm_p));
	EXT_OP(TLB_SCRATCH1, 0, TLB_SCRATCH1, PPC_LWZX, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R9, PPC_LWZX, 0);
	EXT_OP(HOST_R10, HOST_R10, TLB_SCRATCH1, 28, 0);
	EXT_OP(HOST_R10, HOST_R10, HOST_R0, 444, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R9, PPC_STWX, 0);
	IMM_OP(14, HOST_R0, HOST_R9, 4);
	EXT_OP(HOST_R10, HOST_R8, HOST_R0, PPC_LWZX, 0);
	EXT_OP(HOST_R10, HOST_R10, TLB_SCRATCH1, 28, 0);
	EXT_OP(HOST_R10, HOST_R10, TLB_SCRATCH2, 444, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R0, PPC_STWX, 0);
#if defined(VGA_KEEP_CHANGES)
	IMM_OP(15, HOST_R10, 0, (Bit32u)&wiiu_vga_fw >> 16);
	IMM_OP(24, HOST_R10, HOST_R10, (Bit32u)&wiiu_vga_fw);
	IMM_OP(32, HOST_R8, HOST_R10, offsetof(WIIU_VGA_FW, changemap));
	IMM_OP(32, TLB_SCRATCH1, HOST_R10, offsetof(WIIU_VGA_FW, wrmask_p));
	IMM_OP(34, TLB_SCRATCH1, TLB_SCRATCH1, 0);
	RLW_OP(21, HOST_R9, HOST_R0, 23, 9, 31, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R0, PPC_LBZX, 0);
	EXT_OP(HOST_R10, HOST_R10, TLB_SCRATCH1, 444, 0);
	EXT_OP(HOST_R10, HOST_R8, HOST_R0, PPC_STBX, 0);
#endif
	IMM_OP(19, 0x14, 0, 16<<1);
}
static void gen_run_code(void)
{
	// prolog
	IMM_OP(37, HOST_R1, HOST_R1, -256); // stwu sp,-256(sp)
	EXT_OP(FC_OP1, 9, 0, 467, 0); // mtctr FC_OP1
	EXT_OP(HOST_R0, 8, 0, 339, 0); // mflr r0

	IMM_OP(47, HOST_R14, HOST_R1, 128);

	IMM_OP(15, FC_SEGS_ADDR, 0, ((Bit32u)&Segs)>>16);  // lis FC_SEGS_ADDR, Segs@h
	IMM_OP(24, FC_SEGS_ADDR, FC_SEGS_ADDR, &Segs);     // ori FC_SEGS_ADDR, FC_SEGS_ADDR, Segs@l

	IMM_OP(15, FC_REGS_ADDR, 0, ((Bit32u)&cpu_regs)>>16);  // lis FC_REGS_ADDR, cpu_regs@h
	IMM_OP(24, FC_REGS_ADDR, FC_REGS_ADDR, &cpu_regs);     // ori FC_REGS_ADDR, FC_REGS_ADDR, cpu_regs@l

#if C_FPU
	IMM_OP(15, HOST_R28, 0, ((Bit32u)&fpu)>>16);  // lis r28, fpu@h
	IMM_OP(24, HOST_R28, HOST_R28, &fpu);         // ori r28, r28, fpu@l
#endif

	{
		Bit32u jc = (Bit32u)&drc_jmp_cache[0];
		IMM_OP(15, FC_JC_ADDR, 0, jc >> 16);
		IMM_OP(24, FC_JC_ADDR, FC_JC_ADDR, jc);
	}

#if defined(FC_TLBW_ADDR)
	{
		Bit32u tlw = (Bit32u)&paging.tlb.write[0];
		IMM_OP(15, FC_TLBW_ADDR, 0, tlw >> 16);
		IMM_OP(24, FC_TLBW_ADDR, FC_TLBW_ADDR, tlw);
	}
#endif

	IMM_OP(36, HOST_R0, HOST_R1, 256+4); // stw r0,256+4(sp)
	gen_regmap_load();
	IMM_OP(19, 0x14, 0, 528<<1);     // bctr

	// epilog
	epilog_addr = cache.pos;
	gen_regmap_flush();
	IMM_OP(32, HOST_R0, HOST_R1, 256+4); // lwz r0,256+4(sp)
	IMM_OP(46, HOST_R14, HOST_R1, 128);
	EXT_OP(HOST_R0, 8, 0, 467, 0);       // mtlr r0
	IMM_OP(14, HOST_R1, HOST_R1, 256);   // addi sp, sp, 256
	IMM_OP(19, 0x14, 0, 16<<1);       // blr

	epilog_addr_noflush = cache.pos;
	IMM_OP(32, HOST_R0, HOST_R1, 256+4); // lwz r0,256+4(sp)
	IMM_OP(46, HOST_R14, HOST_R1, 128);
	EXT_OP(HOST_R0, 8, 0, 467, 0);       // mtlr r0
	IMM_OP(14, HOST_R1, HOST_R1, 256);   // addi sp, sp, 256
	IMM_OP(19, 0x14, 0, 16<<1);       // blr

#if defined(__WIIU__)
	getCF_glue = dynrec_emit_cf_fast_stub();
#else
	getCF_glue = cache.pos;
	gen_function((void*)dynrec_get_cf01);
#endif

#if defined(__WIIU__)
	getZF_glue = dynrec_emit_zf_fast_stub();
#endif
	dynrec_emit_sop_glues();
	gen_vgafw_bglue();
	gen_vgafw_wglue();
}

// return from a function
static void gen_return_function(void)
{
	gen_function(epilog_addr);
}

static void gen_return_function_noflush(void)
{
	gen_function(epilog_addr_noflush);
}

// called when a call to a function can be replaced by a
// call to a simpler function
static void gen_fill_function_ptr_cap(Bit8u * pos,void* fct_ptr,Bitu flags_type,Bits cap_off);
static void gen_fill_function_ptr(Bit8u * pos,void* fct_ptr,Bitu flags_type)
{
	gen_fill_function_ptr_cap(pos,fct_ptr,flags_type,-1);
}
static Bitu gen_capture_ops(Bitu t) {
	switch (t & 0xFF) {
	case t_INCb: case t_INCw: case t_INCd: case t_DECb: case t_DECw: case t_DECd:
	case t_NEGb: case t_NEGw: case t_NEGd: return 1;
	default: return 2;
	}
}
static Bits gen_short_len(Bitu t) {
	switch (t & 0xFF) {
	case t_ADDb: case t_ADDw: case t_ADDd: case t_ORb: case t_ORw: case t_ORd:
	case t_ANDb: case t_ANDw: case t_ANDd: case t_SUBb: case t_SUBw: case t_SUBd:
	case t_XORb: case t_XORw: case t_XORd: case t_INCb: case t_INCw: case t_INCd:
	case t_DECb: case t_DECw: case t_DECd: case t_NEGb: case t_NEGw: case t_NEGd:
	case t_SHLb: case t_SHLw: case t_SHLd: case t_SHRb: case t_SHRw: case t_SHRd:
	case t_SARd: case t_ROLd: return 1;
	case t_CMPb: case t_CMPw: case t_CMPd: case t_TESTb: case t_TESTw: case t_TESTd: return 0;
	case t_SARb: case t_SARw: case t_ROLw: case t_RORd: return 2;
	case t_ROLb: case t_RORw: return 3;
	default: return -1;
	}
}
static Bitu gen_slot_len(Bitu flags_type) {
	if (flags_type & 0x200) {
		return 2;
	}
	if (flags_type & 0x100) return 8;
	return 4;
}
static bool gen_capture_fits(Bitu flags_type) {
#if !defined(DRC_FLAGS_INVALIDATION_DCODE)
	return false;
#else
	Bits n=gen_short_len(flags_type);
	if (n<0) return false;
	return (Bitu)n+gen_capture_ops(flags_type) <= gen_slot_len(flags_type);
#endif
}
static void gen_fill_function_ptr_cap(Bit8u * pos,void* fct_ptr,Bitu flags_type,Bits cap_off)
{
	Bit32u *op = (Bit32u*)pos;
	bool is_inline_alu = (flags_type & 0x100) != 0;
	bool is_inline_sop = (flags_type & 0x200) != 0;
	flags_type &= 0xFF;
	Bit32u *end = op + (is_inline_sop ? 2 : (is_inline_alu ? 8 : 4));

	if (cap_off >= 0) {
		*op++ = IMM(36, FC_OP1, FC_REGS_ADDR, cap_off);
		if (gen_capture_ops(flags_type) > 1)
			*op++ = IMM(36, FC_OP2, FC_REGS_ADDR, cap_off + 4);
	}
	switch (flags_type) {
#if defined(DRC_FLAGS_INVALIDATION_DCODE)
		// try to avoid function calls but rather directly fill in code
		case t_ADDb:
		case t_ADDw:
		case t_ADDd:
			*op++ = EXT(FC_RETOP, FC_OP1, FC_OP2, 266, 0); // add FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_ORb:
		case t_ORw:
		case t_ORd:
			*op++ = EXT(FC_OP1, FC_RETOP, FC_OP2, 444, 0); // or FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_ADCb:
		case t_ADCw:
		case t_ADCd:
			op[0] = EXT(HOST_R26, FC_OP1, FC_OP2, 266, 0); // r26 = FC_OP1 + FC_OP2
			op[1] = 0x48000001 | ((getCF_glue-(pos+4)) & 0x03FFFFFC); // bl get_CF
			op[2] = IMM(12, HOST_R0, FC_RETOP, -1);        // addic r0, FC_RETOP, 0xFFFFFFFF (XER[CA] = !!CF)
			op[3] = EXT(FC_RETOP, HOST_R26, 0, 202, 0);    // addze; FC_RETOP = r26 + !!CF
			return;
		case t_SBBb:
		case t_SBBw:
		case t_SBBd:
			op[0] = EXT(HOST_R26, FC_OP2, FC_OP1, 40, 0);  // r26 = FC_OP1 - FC_OP2
			op[1] = 0x48000001 | ((getCF_glue-(pos+4)) & 0x03FFFFFC); // bl get_CF
			op[2] = IMM(8, HOST_R0, FC_RETOP, 0);          // subfic r0, FC_RETOP, 0 (XER[CA] = !CF)
			op[3] = EXT(FC_RETOP, HOST_R26, 0, 234, 0);    // addme; FC_RETOP = r26 - 1 + !CF
			return;
		case t_ANDb:
		case t_ANDw:
		case t_ANDd:
			*op++ = EXT(FC_OP1, FC_RETOP, FC_OP2, 28, 0); // and FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_SUBb:
		case t_SUBw:
		case t_SUBd:
			*op++ = EXT(FC_RETOP, FC_OP2, FC_OP1, 40, 0); // subf FC_RETOP, FC_OP2, FC_OP1
			break;
		case t_XORb:
		case t_XORw:
		case t_XORd:
			*op++ = EXT(FC_OP1, FC_RETOP, FC_OP2, 316, 0); // xor FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_CMPb:
		case t_CMPw:
		case t_CMPd:
		case t_TESTb:
		case t_TESTw:
		case t_TESTd:
			break;
		case t_INCb:
		case t_INCw:
		case t_INCd:
			*op++ = IMM(14, FC_RETOP, FC_OP1, 1); // addi FC_RETOP, FC_OP1, #1
			break;
		case t_DECb:
		case t_DECw:
		case t_DECd:
			*op++ = IMM(14, FC_RETOP, FC_OP1, -1); // addi FC_RETOP, FC_OP1, #-1
			break;
		case t_NEGb:
		case t_NEGw:
		case t_NEGd:
			*op++ = EXT(FC_RETOP, FC_OP1, 0, 104, 0); // neg FC_RETOP, FC_OP1
			break;
		case t_SHLb:
		case t_SHLw:
		case t_SHLd:
			*op++ = EXT(FC_OP1, FC_RETOP, FC_OP2, 24, 0); // slw FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_SHRb:
		case t_SHRw:
		case t_SHRd:
			*op++ = EXT(FC_OP1, FC_RETOP, FC_OP2, 536, 0); // srw FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_SARb:
			*op++ = EXT(FC_OP1, FC_RETOP, 0, 954, 0); // extsb FC_RETOP, FC_OP1
		case t_SARw:
			if (flags_type == t_SARw)
				*op++ = EXT(FC_OP1, FC_RETOP, 0, 922, 0); // extsh FC_RETOP, FC_OP1
		case t_SARd:
			*op++ = EXT(FC_OP1, FC_RETOP, FC_OP2, 792, 0); // sraw FC_RETOP, FC_OP1, FC_OP2
			break;

		case t_ROLb:
			*op++ = RLW(20, FC_OP1, FC_OP1, 8, 16, 23, 0);
			*op++ = RLW(20, FC_OP1, FC_OP1, 16, 0, 15, 0);
			*op++ = RLW(23, FC_OP1, FC_RETOP, FC_OP2, 0, 31, 0); // rotlw FC_RETOP, FC_OP1, FC_OP2
			break;
		case t_ROLw:
			if (flags_type == t_ROLw)
				*op++ = RLW(20, FC_OP1, FC_OP1, 16, 0, 15, 0); // rlwimi FC_OP1, FC_OP1, 16, 0, 15
		case t_ROLd:
			*op++ = RLW(23, FC_OP1, FC_RETOP, FC_OP2, 0, 31, 0); // rotlw FC_RETOP, FC_OP1, FC_OP2
			break;

		case t_RORw:
			if (flags_type == t_RORw)
				*op++ = RLW(20, FC_OP1, FC_OP1, 16, 0, 15, 0); // rlwimi FC_OP1, FC_OP1, 16, 0, 15
		case t_RORd:
			*op++ = IMM(8, FC_OP2, FC_OP2, 32); // subfic FC_OP2, FC_OP2, 32 (FC_OP2 = 32 - FC_OP2)
			*op++ = RLW(23, FC_OP1, FC_RETOP, FC_OP2, 0, 31, 0); // rotlw FC_RETOP, FC_OP1, FC_OP2
			break;

		case t_DSHLw: // technically not correct for FC_OP3 > 16
			*op++ = RLW(20, FC_OP2, FC_RETOP, 16, 0, 15, 0); // rlwimi FC_RETOP, FC_OP2, 16, 0, 5
			*op++ = RLW(23, FC_RETOP, FC_RETOP, FC_OP3, 0, 31, 0); // rotlw FC_RETOP, FC_RETOP, FC_OP3
			break;
		case t_DSHLd:
			op[0] = EXT(FC_OP1, FC_RETOP, FC_OP3, 24, 0); // slw FC_RETOP, FC_OP1, FC_OP3
			op[1] = IMM(8, FC_OP3, FC_OP3, 32); // subfic FC_OP3, FC_OP3, 32 (FC_OP3 = 32 - FC_OP3)
			op[2] = EXT(FC_OP2, FC_OP2, FC_OP3, 536, 0); // srw FC_OP2, FC_OP2, FC_OP3
			op[3] = EXT(FC_RETOP, FC_RETOP, FC_OP2, 444, 0); // or FC_RETOP, FC_RETOP, FC_OP2
			return;
		case t_DSHRw: // technically not correct for FC_OP3 > 16
			*op++ = RLW(20, FC_OP2, FC_RETOP, 16, 0, 15, 0); // rlwimi FC_RETOP, FC_OP2, 16, 0, 5
			*op++ = EXT(FC_RETOP, FC_RETOP, FC_OP3, 536, 0); // srw FC_RETOP, FC_RETOP, FC_OP3
			break;
		case t_DSHRd:
			op[0] = EXT(FC_OP1, FC_RETOP, FC_OP3, 536, 0); // srw FC_RETOP, FC_OP1, FC_OP3
			op[1] = IMM(8, FC_OP3, FC_OP3, 32); // subfic FC_OP3, FC_OP3, 32 (FC_OP32 = 32 - FC_OP3)
			op[2] = EXT(FC_OP2, FC_OP2, FC_OP3, 24, 0); // slw FC_OP2, FC_OP2, FC_OP3
			op[3] = EXT(FC_RETOP, FC_RETOP, FC_OP2, 444, 0); // or FC_RETOP, FC_RETOP, FC_OP2
			return;
#endif
		default:
			do_gen_call(fct_ptr, op, true);
			return;
	}

	if (op >= end) return;
	*op = 0x48000000 + 4*(end-op); // b end
}

// mov 16bit value from Segs[index] into dest_reg using FC_SEGS_ADDR (index modulo 2 must be zero)
// 16bit moves may destroy the upper 16bit of the destination register
static void gen_mov_seg16_to_reg(HostReg dest_reg,Bitu index) {
	gen_mov_word_to_reg(dest_reg, (Bit8u*)&Segs + index, false);
}

// mov 32bit value from Segs[index] into dest_reg using FC_SEGS_ADDR (index modulo 4 must be zero)
static void gen_mov_seg32_to_reg(HostReg dest_reg,Bitu index) {
	gen_mov_word_to_reg(dest_reg, (Bit8u*)&Segs + index, true);
}

// add a 32bit value from Segs[index] to a full register using FC_SEGS_ADDR (index modulo 4 must be zero)
static void gen_add_seg32_to_reg(HostReg reg,Bitu index) {
	gen_add(reg, (Bit8u*)&Segs + index);
}

// mov 16bit value from cpu_regs[index] into dest_reg using FC_REGS_ADDR (index modulo 2 must be zero)
// 16bit moves may destroy the upper 16bit of the destination register
static void gen_mov_regval16_to_reg(HostReg dest_reg,Bitu index)
{
	gen_mov_word_to_reg(dest_reg, (Bit8u*)&cpu_regs + index, false);
}

// mov 32bit value from cpu_regs[index] into dest_reg using FC_REGS_ADDR (index modulo 4 must be zero)
static void gen_mov_regval32_to_reg(HostReg dest_reg,Bitu index)
{
	gen_mov_word_to_reg(dest_reg, (Bit8u*)&cpu_regs + index, true);
}

// move an 8bit value from cpu_regs[index]  into dest_reg using FC_REGS_ADDR
// the upper 24bit of the destination register can be destroyed
// this function does not use FC_OP1/FC_OP2 as dest_reg as these
// registers might not be directly byte-accessible on some architectures
static void gen_mov_regbyte_to_reg_low(HostReg dest_reg,Bitu index)
{
	gen_mov_byte_to_reg_low(dest_reg, (Bit8u*)&cpu_regs + index);
}

// move an 8bit value from cpu_regs[index]  into dest_reg using FC_REGS_ADDR
// the upper 24bit of the destination register can be destroyed
// this function can use FC_OP1/FC_OP2 as dest_reg which are
// not directly byte-accessible on some architectures
static void INLINE gen_mov_regbyte_to_reg_low_canuseword(HostReg dest_reg,Bitu index) {
	gen_mov_byte_to_reg_low_canuseword(dest_reg, (Bit8u*)&cpu_regs + index);
}

// move 16bit of register into cpu_regs[index] using FC_REGS_ADDR (index modulo 2 must be zero)
static void gen_mov_regval16_from_reg(HostReg src_reg,Bitu index)
{
	gen_mov_word_from_reg(src_reg, (Bit8u*)&cpu_regs + index, false);
}

// move 32bit of register into cpu_regs[index] using FC_REGS_ADDR (index modulo 4 must be zero)
static void gen_mov_regval32_from_reg(HostReg src_reg,Bitu index)
{
	gen_mov_word_from_reg(src_reg, (Bit8u*)&cpu_regs + index, true);
}

// move the lowest 8bit of a register into cpu_regs[index] using FC_REGS_ADDR
static void gen_mov_regbyte_from_reg_low(HostReg src_reg,Bitu index)
{
	gen_mov_byte_from_reg_low(src_reg, (Bit8u*)&cpu_regs + index);
}

// add a 32bit value from cpu_regs[index] to a full register using FC_REGS_ADDR (index modulo 4 must be zero)
static void gen_add_regval32_to_reg(HostReg reg,Bitu index)
{
	gen_add(reg, (Bit8u*)&cpu_regs + index);
}

// move 32bit (dword==true) or 16bit (dword==false) of a register into cpu_regs[index] using FC_REGS_ADDR (if dword==true index modulo 4 must be zero) (if dword==false index modulo 2 must be zero)
static void gen_mov_regword_from_reg(HostReg src_reg,Bitu index,bool dword) {
	if (dword)
		gen_mov_regval32_from_reg(src_reg, index);
	else
		gen_mov_regval16_from_reg(src_reg, index);
}

// move a 32bit (dword==true) or 16bit (dword==false) value from cpu_regs[index] into dest_reg using FC_REGS_ADDR (if dword==true index modulo 4 must be zero) (if dword==false index modulo 2 must be zero)
// 16bit moves may destroy the upper 16bit of the destination register
static void gen_mov_regword_to_reg(HostReg dest_reg,Bitu index,bool dword) {
	if (dword)
		gen_mov_regval32_to_reg(dest_reg, index);
	else
		gen_mov_regval16_to_reg(dest_reg, index);
}

static inline HostReg dynrec_regmap_host(Bitu reg_index);

static void gen_regmap_load(void) {
#if defined(FC_REGMAP_EAX)
	if (dynrec_regmap_host(0) != HOST_NONE) gen_mov_word_to_reg(FC_REGMAP_EAX, DRCD_REG_WORD(0,true), true);
#endif
#if defined(FC_REGMAP_ECX)
	if (dynrec_regmap_host(1) != HOST_NONE) gen_mov_word_to_reg(FC_REGMAP_ECX, DRCD_REG_WORD(1,true), true);
#endif
#if defined(FC_REGMAP_EDX)
	if (dynrec_regmap_host(2) != HOST_NONE) gen_mov_word_to_reg(FC_REGMAP_EDX, DRCD_REG_WORD(2,true), true);
#endif
#if defined(FC_REGMAP_EBX)
	if (dynrec_regmap_host(3) != HOST_NONE) gen_mov_word_to_reg(FC_REGMAP_EBX, DRCD_REG_WORD(3,true), true);
#endif
}

static void gen_regmap_flush(void) {
#if defined(FC_REGMAP_EAX)
	if (dynrec_regmap_host(0) != HOST_NONE) gen_mov_word_from_reg(FC_REGMAP_EAX, DRCD_REG_WORD(0,true), true);
#endif
#if defined(FC_REGMAP_ECX)
	if (dynrec_regmap_host(1) != HOST_NONE) gen_mov_word_from_reg(FC_REGMAP_ECX, DRCD_REG_WORD(1,true), true);
#endif
#if defined(FC_REGMAP_EDX)
	if (dynrec_regmap_host(2) != HOST_NONE) gen_mov_word_from_reg(FC_REGMAP_EDX, DRCD_REG_WORD(2,true), true);
#endif
#if defined(FC_REGMAP_EBX)
	if (dynrec_regmap_host(3) != HOST_NONE) gen_mov_word_from_reg(FC_REGMAP_EBX, DRCD_REG_WORD(3,true), true);
#endif
}

static void gen_regmap_reload(void) {
	gen_regmap_load();
}

static void gen_regmap_extract16(HostReg dest, HostReg src) {
	RLW_OP(21, src, dest, 0, 16, 31, 0);
}

static void gen_regmap_insert16(HostReg dest, HostReg src) {
	RLW_OP(20, src, dest, 0, 16, 31, 0);
}

static void gen_regmap_extract_lo8(HostReg dest, HostReg src) {
	RLW_OP(21, src, dest, 0, 24, 31, 0);
}

static void gen_regmap_extract_hi8(HostReg dest, HostReg src) {
	RLW_OP(21, src, dest, 24, 24, 31, 0);
}

static void gen_regmap_insert_lo8(HostReg dest, HostReg src) {
	RLW_OP(20, src, dest, 0, 24, 31, 0);
}

static void gen_regmap_insert_hi8(HostReg dest, HostReg src) {
	RLW_OP(20, src, dest, 8, 16, 23, 0);
}
