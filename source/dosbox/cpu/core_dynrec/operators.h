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


#if defined(__WIIU__)
#define DRC_PF_TRY        { PFThrowArm _drc_pf_arm; try {
#define DRC_PF_CATCH_(v)  } catch (const GuestPageFaultException&) { return (v); } }
#define DRC_PF_CATCH_V    } catch (const GuestPageFaultException&) { return; } }
#else
#define DRC_PF_TRY
#define DRC_PF_CATCH_(v)
#define DRC_PF_CATCH_V
#endif

static Bit8u DRC_CALL_CONV dynrec_add_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_add_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=(Bit8u)(lf_var1b+lf_var2b);
	lflags.type=t_ADDb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_add_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_add_byte_simple(Bit8u op1,Bit8u op2) {
	return op1+op2;
}

static Bit8u DRC_CALL_CONV dynrec_adc_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_adc_byte(Bit8u op1,Bit8u op2) {
	lflags.oldcf=get_CF()!=0;
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=(Bit8u)(lf_var1b+lf_var2b+lflags.oldcf);
	lflags.type=t_ADCb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_adc_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_adc_byte_simple(Bit8u op1,Bit8u op2) {
	return (Bit8u)(op1+op2+(Bitu)(get_CF()!=0));
}

static Bit8u DRC_CALL_CONV dynrec_sub_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_sub_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=(Bit8u)(lf_var1b-lf_var2b);
	lflags.type=t_SUBb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_sub_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_sub_byte_simple(Bit8u op1,Bit8u op2) {
	return op1-op2;
}

static Bit8u DRC_CALL_CONV dynrec_sbb_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_sbb_byte(Bit8u op1,Bit8u op2) {
	lflags.oldcf=get_CF()!=0;
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=(Bit8u)(lf_var1b-(lf_var2b+lflags.oldcf));
	lflags.type=t_SBBb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_sbb_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_sbb_byte_simple(Bit8u op1,Bit8u op2) {
	return (Bit8u)(op1-(op2+(Bitu)(get_CF()!=0)));
}

static void DRC_CALL_CONV dynrec_cmp_byte(Bit8u op1,Bit8u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_cmp_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=(Bit8u)(lf_var1b-lf_var2b);
	lflags.type=t_CMPb;
}

static void DRC_CALL_CONV dynrec_cmp_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_cmp_byte_simple(Bit8u op1,Bit8u op2) {
}

static Bit8u DRC_CALL_CONV dynrec_xor_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_xor_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=lf_var1b ^ lf_var2b;
	lflags.type=t_XORb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_xor_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_xor_byte_simple(Bit8u op1,Bit8u op2) {
	return op1 ^ op2;
}

static Bit8u DRC_CALL_CONV dynrec_and_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_and_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=lf_var1b & lf_var2b;
	lflags.type=t_ANDb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_and_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_and_byte_simple(Bit8u op1,Bit8u op2) {
	return op1 & op2;
}

static Bit8u DRC_CALL_CONV dynrec_or_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_or_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=lf_var1b | lf_var2b;
	lflags.type=t_ORb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_or_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_or_byte_simple(Bit8u op1,Bit8u op2) {
	return op1 | op2;
}

static void DRC_CALL_CONV dynrec_test_byte(Bit8u op1,Bit8u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_test_byte(Bit8u op1,Bit8u op2) {
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=lf_var1b & lf_var2b;
	lflags.type=t_TESTb;
}

static void DRC_CALL_CONV dynrec_test_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_test_byte_simple(Bit8u op1,Bit8u op2) {
}

static Bit16u DRC_CALL_CONV dynrec_add_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_add_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=(Bit16u)(lf_var1w+lf_var2w);
	lflags.type=t_ADDw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_add_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_add_word_simple(Bit16u op1,Bit16u op2) {
	return op1+op2;
}

static Bit16u DRC_CALL_CONV dynrec_adc_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_adc_word(Bit16u op1,Bit16u op2) {
	lflags.oldcf=get_CF()!=0;
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=(Bit16u)(lf_var1w+lf_var2w+lflags.oldcf);
	lflags.type=t_ADCw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_adc_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_adc_word_simple(Bit16u op1,Bit16u op2) {
	return (Bit16u)(op1+op2+(Bitu)(get_CF()!=0));
}

static Bit16u DRC_CALL_CONV dynrec_sub_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_sub_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=(Bit16u)(lf_var1w-lf_var2w);
	lflags.type=t_SUBw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_sub_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_sub_word_simple(Bit16u op1,Bit16u op2) {
	return op1-op2;
}

static Bit16u DRC_CALL_CONV dynrec_sbb_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_sbb_word(Bit16u op1,Bit16u op2) {
	lflags.oldcf=get_CF()!=0;
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=(Bit16u)(lf_var1w-(lf_var2w+lflags.oldcf));
	lflags.type=t_SBBw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_sbb_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_sbb_word_simple(Bit16u op1,Bit16u op2) {
	return (Bit16u)(op1-(op2+(Bitu)(get_CF()!=0)));
}

static void DRC_CALL_CONV dynrec_cmp_word(Bit16u op1,Bit16u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_cmp_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=(Bit16u)(lf_var1w-lf_var2w);
	lflags.type=t_CMPw;
}

static void DRC_CALL_CONV dynrec_cmp_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_cmp_word_simple(Bit16u op1,Bit16u op2) {
}

static Bit16u DRC_CALL_CONV dynrec_xor_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_xor_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=lf_var1w ^ lf_var2w;
	lflags.type=t_XORw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_xor_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_xor_word_simple(Bit16u op1,Bit16u op2) {
	return op1 ^ op2;
}

static Bit16u DRC_CALL_CONV dynrec_and_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_and_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=lf_var1w & lf_var2w;
	lflags.type=t_ANDw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_and_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_and_word_simple(Bit16u op1,Bit16u op2) {
	return op1 & op2;
}

static Bit16u DRC_CALL_CONV dynrec_or_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_or_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=lf_var1w | lf_var2w;
	lflags.type=t_ORw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_or_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_or_word_simple(Bit16u op1,Bit16u op2) {
	return op1 | op2;
}

static void DRC_CALL_CONV dynrec_test_word(Bit16u op1,Bit16u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_test_word(Bit16u op1,Bit16u op2) {
	lf_var1w=op1;
	lf_var2w=op2;
	lf_resw=lf_var1w & lf_var2w;
	lflags.type=t_TESTw;
}

static void DRC_CALL_CONV dynrec_test_word_simple(Bit16u op1,Bit16u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_test_word_simple(Bit16u op1,Bit16u op2) {
}

static Bit32u DRC_CALL_CONV dynrec_add_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_add_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d+lf_var2d;
	lflags.type=t_ADDd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_add_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_add_dword_simple(Bit32u op1,Bit32u op2) {
	return op1 + op2;
}

static Bit32u DRC_CALL_CONV dynrec_adc_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_adc_dword(Bit32u op1,Bit32u op2) {
	lflags.oldcf=get_CF()!=0;
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d+lf_var2d+lflags.oldcf;
	lflags.type=t_ADCd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_adc_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_adc_dword_simple(Bit32u op1,Bit32u op2) {
	return op1+op2+(Bitu)(get_CF()!=0);
}

static Bit32u DRC_CALL_CONV dynrec_sub_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_sub_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d-lf_var2d;
	lflags.type=t_SUBd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_sub_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_sub_dword_simple(Bit32u op1,Bit32u op2) {
	return op1-op2;
}

static Bit32u DRC_CALL_CONV dynrec_sbb_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_sbb_dword(Bit32u op1,Bit32u op2) {
	lflags.oldcf=get_CF()!=0;
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d-(lf_var2d+lflags.oldcf);
	lflags.type=t_SBBd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_sbb_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_sbb_dword_simple(Bit32u op1,Bit32u op2) {
	return op1-(op2+(Bitu)(get_CF()!=0));
}

static void DRC_CALL_CONV dynrec_cmp_dword(Bit32u op1,Bit32u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_cmp_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d-lf_var2d;
	lflags.type=t_CMPd;
}

static void DRC_CALL_CONV dynrec_cmp_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_cmp_dword_simple(Bit32u op1,Bit32u op2) {
}

static Bit32u DRC_CALL_CONV dynrec_xor_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_xor_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d ^ lf_var2d;
	lflags.type=t_XORd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_xor_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_xor_dword_simple(Bit32u op1,Bit32u op2) {
	return op1 ^ op2;
}

static Bit32u DRC_CALL_CONV dynrec_and_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_and_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d & lf_var2d;
	lflags.type=t_ANDd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_and_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_and_dword_simple(Bit32u op1,Bit32u op2) {
	return op1 & op2;
}

static Bit32u DRC_CALL_CONV dynrec_or_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_or_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d | lf_var2d;
	lflags.type=t_ORd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_or_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_or_dword_simple(Bit32u op1,Bit32u op2) {
	return op1 | op2;
}

static void DRC_CALL_CONV dynrec_test_dword(Bit32u op1,Bit32u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_test_dword(Bit32u op1,Bit32u op2) {
	lf_var1d=op1;
	lf_var2d=op2;
	lf_resd=lf_var1d & lf_var2d;
	lflags.type=t_TESTd;
}

static void DRC_CALL_CONV dynrec_test_dword_simple(Bit32u op1,Bit32u op2) DRC_FC;
static void DRC_CALL_CONV dynrec_test_dword_simple(Bit32u op1,Bit32u op2) {
}


#define INLINE_ALU_FLAG 0x100

static void gen_inline_alu_lflags(Bitu flags_type, DualOps op, int size)
{
	Bit32u lf_addr = (Bit32u)&lflags;
	IMM_OP(15, HOST_R11, 0, (lf_addr + 0x8000) >> 16);
	IMM_OP(14, HOST_R11, HOST_R11, (Bit16s)(lf_addr & 0xFFFF));

	if (size == 2) {
		IMM_OP(36, FC_OP1, HOST_R11, 0);
		IMM_OP(36, FC_OP2, HOST_R11, 4);
	} else if (size == 1) {
		IMM_OP(44, FC_OP1, HOST_R11, 2);
		IMM_OP(44, FC_OP2, HOST_R11, 6);
	} else {
		IMM_OP(38, FC_OP1, HOST_R11, 3);
		IMM_OP(38, FC_OP2, HOST_R11, 7);
	}

	switch (op) {
		case DOP_ADD: EXT_OP(FC_RETOP, FC_OP1, FC_OP2, 266, 0); break;
		case DOP_SUB: EXT_OP(FC_RETOP, FC_OP2, FC_OP1, 40, 0);  break;
		case DOP_XOR: EXT_OP(FC_OP1, FC_RETOP, FC_OP2, 316, 0); break;
		case DOP_AND: EXT_OP(FC_OP1, FC_RETOP, FC_OP2, 28, 0);  break;
		case DOP_OR:  EXT_OP(FC_OP1, FC_RETOP, FC_OP2, 444, 0); break;
		default: break;
	}

	if (size == 2) {
		IMM_OP(36, FC_RETOP, HOST_R11, 8);
	} else if (size == 1) {
		IMM_OP(44, FC_RETOP, HOST_R11, 10);
	} else {
		IMM_OP(38, FC_RETOP, HOST_R11, 11);
	}

	gen_mov_word_to_reg_imm(HOST_R8, (Bit16u)flags_type);
	IMM_OP(36, HOST_R8, HOST_R11, 12);
}

#define INLINE_SOP_FLAG 0x200

static_assert(t_UNKNOWN == 0 && t_INCb + 5 == t_DECd &&
              t_INCw == t_INCb + 1 && t_INCd == t_INCb + 2 &&
              t_DECb == t_INCd + 1 && t_DECw == t_DECb + 1,
              "inline-SOP committed-CF set must stay {0} U [t_INCb,t_DECd]");
static void gen_inline_sop_lflags(bool is_dec, int size)
{
	Bitu idx = (is_dec ? 3 : 0) + (Bitu)size;
	IMM_OP(14, HOST_R9, 0, (Bit16s)idx);
	Bit8u* bl_pos = cache.pos;
	cache_addd(0x48000001 | ((cfb_stub_body - bl_pos) & 0x03FFFFFC));
}

static void dyn_dop_byte_gencall(DualOps op) {
	switch (op) {
		case DOP_ADD:
			InvalidateFlags(NULL, t_ADDb | INLINE_ALU_FLAG);
			gen_inline_alu_lflags(t_ADDb, DOP_ADD, 0);
			break;
		case DOP_ADC:
			AcquireFlags(FLAG_CF);
			InvalidateFlagsPartially((void*)&dynrec_adc_byte_simple,t_ADCb);
			gen_call_function_raw((void*)&dynrec_adc_byte, true, true);
			break;
		case DOP_SUB:
			InvalidateFlags(NULL, t_SUBb | INLINE_ALU_FLAG);
			gen_inline_alu_lflags(t_SUBb, DOP_SUB, 0);
			break;
		case DOP_SBB:
			AcquireFlags(FLAG_CF);
			InvalidateFlagsPartially((void*)&dynrec_sbb_byte_simple,t_SBBb);
			gen_call_function_raw((void*)&dynrec_sbb_byte, true, true);
			break;
		case DOP_CMP:
			InvalidateFlags((void*)&dynrec_cmp_byte_simple,t_CMPb);
			gen_call_function_raw((void*)&dynrec_cmp_byte, true, true);
			break;
		case DOP_XOR:
			InvalidateFlags(NULL, t_XORb | INLINE_ALU_FLAG);
			gen_inline_alu_lflags(t_XORb, DOP_XOR, 0);
			break;
		case DOP_AND:
			InvalidateFlags(NULL, t_ANDb | INLINE_ALU_FLAG);
			gen_inline_alu_lflags(t_ANDb, DOP_AND, 0);
			break;
		case DOP_OR:
			InvalidateFlags(NULL, t_ORb | INLINE_ALU_FLAG);
			gen_inline_alu_lflags(t_ORb, DOP_OR, 0);
			break;
		case DOP_TEST:
			InvalidateFlags((void*)&dynrec_test_byte_simple,t_TESTb);
			gen_call_function_raw((void*)&dynrec_test_byte, true, true);
			break;
		default: IllegalOptionDynrec("dyn_dop_byte_gencall");
	}
	if (op == DOP_CMP || op == DOP_TEST) {
		decode.cc_fusion_op = (Bitu)op;
		decode.cc_fusion_width = 1;
		decode.cc_fusion_cycle = decode.cycles;
		decode.cc_fusion_call_pos = mf_functions[0].pos;
	} else if (op == DOP_ADD || op == DOP_SUB || op == DOP_XOR ||
	           op == DOP_AND || op == DOP_OR) {
		decode.cc_fusion_op = (Bitu)op;
		decode.cc_fusion_width = 1;
		decode.cc_fusion_cycle = decode.cycles;
	} else {
		decode.cc_fusion_op = CC_FUSION_NONE;
	}
}

static void dyn_dop_word_gencall(DualOps op,bool dword) {
	if (dword) {
		switch (op) {
			case DOP_ADD:
				InvalidateFlags(NULL, t_ADDd | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_ADDd, DOP_ADD, 2);
				break;
			case DOP_ADC:
				AcquireFlags(FLAG_CF);
				InvalidateFlagsPartially((void*)&dynrec_adc_dword_simple,t_ADCd);
				gen_call_function_raw((void*)&dynrec_adc_dword, true, true);
				break;
			case DOP_SUB:
				InvalidateFlags(NULL, t_SUBd | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_SUBd, DOP_SUB, 2);
				break;
			case DOP_SBB:
				AcquireFlags(FLAG_CF);
				InvalidateFlagsPartially((void*)&dynrec_sbb_dword_simple,t_SBBd);
				gen_call_function_raw((void*)&dynrec_sbb_dword, true, true);
				break;
			case DOP_CMP:
				InvalidateFlags((void*)&dynrec_cmp_dword_simple,t_CMPd);
				gen_call_function_raw((void*)&dynrec_cmp_dword, true, true);
				break;
			case DOP_XOR:
				InvalidateFlags(NULL, t_XORd | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_XORd, DOP_XOR, 2);
				break;
			case DOP_AND:
				InvalidateFlags(NULL, t_ANDd | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_ANDd, DOP_AND, 2);
				break;
			case DOP_OR:
				InvalidateFlags(NULL, t_ORd | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_ORd, DOP_OR, 2);
				break;
			case DOP_TEST:
				InvalidateFlags((void*)&dynrec_test_dword_simple,t_TESTd);
				gen_call_function_raw((void*)&dynrec_test_dword, true, true);
				break;
			default: IllegalOptionDynrec("dyn_dop_dword_gencall");
		}
	} else {
		switch (op) {
			case DOP_ADD:
				InvalidateFlags(NULL, t_ADDw | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_ADDw, DOP_ADD, 1);
				break;
			case DOP_ADC:
				AcquireFlags(FLAG_CF);
				InvalidateFlagsPartially((void*)&dynrec_adc_word_simple,t_ADCw);
				gen_call_function_raw((void*)&dynrec_adc_word, true, true);
				break;
			case DOP_SUB:
				InvalidateFlags(NULL, t_SUBw | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_SUBw, DOP_SUB, 1);
				break;
			case DOP_SBB:
				AcquireFlags(FLAG_CF);
				InvalidateFlagsPartially((void*)&dynrec_sbb_word_simple,t_SBBw);
				gen_call_function_raw((void*)&dynrec_sbb_word, true, true);
				break;
			case DOP_CMP:
				InvalidateFlags((void*)&dynrec_cmp_word_simple,t_CMPw);
				gen_call_function_raw((void*)&dynrec_cmp_word, true, true);
				break;
			case DOP_XOR:
				InvalidateFlags(NULL, t_XORw | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_XORw, DOP_XOR, 1);
				break;
			case DOP_AND:
				InvalidateFlags(NULL, t_ANDw | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_ANDw, DOP_AND, 1);
				break;
			case DOP_OR:
				InvalidateFlags(NULL, t_ORw | INLINE_ALU_FLAG);
				gen_inline_alu_lflags(t_ORw, DOP_OR, 1);
				break;
			case DOP_TEST:
				InvalidateFlags((void*)&dynrec_test_word_simple,t_TESTw);
				gen_call_function_raw((void*)&dynrec_test_word, true, true);
				break;
			default: IllegalOptionDynrec("dyn_dop_word_gencall");
		}
	}
	if (op == DOP_CMP || op == DOP_TEST) {
		decode.cc_fusion_op = (Bitu)op;
		decode.cc_fusion_width = dword ? 4 : 2;
		decode.cc_fusion_cycle = decode.cycles;
		decode.cc_fusion_call_pos = mf_functions[0].pos;
	} else if (op == DOP_ADD || op == DOP_SUB || op == DOP_XOR ||
	           op == DOP_AND || op == DOP_OR) {
		decode.cc_fusion_op = (Bitu)op;
		decode.cc_fusion_width = dword ? 4 : 2;
		decode.cc_fusion_cycle = decode.cycles;
	} else {
		decode.cc_fusion_op = CC_FUSION_NONE;
	}
}


static Bit8u DRC_CALL_CONV dynrec_inc_byte(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_inc_byte(Bit8u op) {
	LoadCF;
	lf_var1b=op;
	lf_resb=lf_var1b+1;
	lflags.type=t_INCb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_inc_byte_simple(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_inc_byte_simple(Bit8u op) {
	return op+1;
}

static Bit8u DRC_CALL_CONV dynrec_dec_byte(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_dec_byte(Bit8u op) {
	LoadCF;
	lf_var1b=op;
	lf_resb=lf_var1b-1;
	lflags.type=t_DECb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_dec_byte_simple(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_dec_byte_simple(Bit8u op) {
	return op-1;
}

static Bit8u DRC_CALL_CONV dynrec_not_byte(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_not_byte(Bit8u op) {
	return ~op;
}

static Bit8u DRC_CALL_CONV dynrec_neg_byte(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_neg_byte(Bit8u op) {
	lf_var1b=op;
	lf_resb=0-lf_var1b;
	lflags.type=t_NEGb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_neg_byte_simple(Bit8u op) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_neg_byte_simple(Bit8u op) {
	return 0-op;
}

static Bit16u DRC_CALL_CONV dynrec_inc_word(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_inc_word(Bit16u op) {
	LoadCF;
	lf_var1w=op;
	lf_resw=lf_var1w+1;
	lflags.type=t_INCw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_inc_word_simple(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_inc_word_simple(Bit16u op) {
	return op+1;
}

static Bit16u DRC_CALL_CONV dynrec_dec_word(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dec_word(Bit16u op) {
	LoadCF;
	lf_var1w=op;
	lf_resw=lf_var1w-1;
	lflags.type=t_DECw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_dec_word_simple(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dec_word_simple(Bit16u op) {
	return op-1;
}

static Bit16u DRC_CALL_CONV dynrec_not_word(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_not_word(Bit16u op) {
	return ~op;
}

static Bit16u DRC_CALL_CONV dynrec_neg_word(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_neg_word(Bit16u op) {
	lf_var1w=op;
	lf_resw=0-lf_var1w;
	lflags.type=t_NEGw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_neg_word_simple(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_neg_word_simple(Bit16u op) {
	return 0-op;
}

static Bit32u DRC_CALL_CONV dynrec_inc_dword(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_inc_dword(Bit32u op) {
	LoadCF;
	lf_var1d=op;
	lf_resd=lf_var1d+1;
	lflags.type=t_INCd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_inc_dword_simple(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_inc_dword_simple(Bit32u op) {
	return op+1;
}

static Bit32u DRC_CALL_CONV dynrec_dec_dword(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dec_dword(Bit32u op) {
	LoadCF;
	lf_var1d=op;
	lf_resd=lf_var1d-1;
	lflags.type=t_DECd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_dec_dword_simple(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dec_dword_simple(Bit32u op) {
	return op-1;
}

static Bit32u DRC_CALL_CONV dynrec_not_dword(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_not_dword(Bit32u op) {
	return ~op;
}

static Bit32u DRC_CALL_CONV dynrec_neg_dword(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_neg_dword(Bit32u op) {
	lf_var1d=op;
	lf_resd=0-lf_var1d;
	lflags.type=t_NEGd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_neg_dword_simple(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_neg_dword_simple(Bit32u op) {
	return 0-op;
}

static Bit8u* dynrec_emit_cf_stub_body(void) {
	Bit8u* body = cache.pos;
	const int off_flags = (int)offsetof(CPU_Regs, flags);
	const Bit32u sg = (Bit32u)&sop_glue[0];

	Bit32u lf_addr = (Bit32u)&lflags;
	IMM_OP(15, HOST_R11, 0, (lf_addr + 0x8000) >> 16);
	IMM_OP(14, HOST_R11, HOST_R11, (Bit16s)(lf_addr & 0xFFFF));
	IMM_OP(32, HOST_R10, HOST_R11, 12);
	IMM_OP(11, 0, HOST_R10, t_UNKNOWN);
	cache_addd(0x418200E0);
	IMM_OP(14, HOST_R10, HOST_R10, (Bit16s)-t_INCb);
	IMM_OP(10, 0, HOST_R10, t_DECd - t_INCb);
	cache_addd(0x408100D4);
	IMM_OP(14, HOST_R10, HOST_R10, (Bit16s)t_INCb);

	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_ADDb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x40810064);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_SUBb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x40810064);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_CMPb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x40810058);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_ORb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x40810090);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_ANDb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x40810084);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_XORb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x40810078);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_TESTb);
	IMM_OP(10, 0, HOST_R8, 2);
	cache_addd(0x4081006C);

	RLW_OP(21, HOST_R9, HOST_R9, 2, 0, 29, 0);
	IMM_OP(15, HOST_R8, 0, (sg + 0x8000) >> 16);
	IMM_OP(14, HOST_R8, HOST_R8, (Bit16s)(sg & 0xFFFF));
	EXT_OP(HOST_R8, HOST_R8, HOST_R9, 23, 0);
	EXT_OP(HOST_R8, 9, 0, 467, 0);
	IMM_OP(19, 0x14, 0, 528 << 1);

	IMM_OP(32, HOST_R10, HOST_R11, 8);
	IMM_OP(32, HOST_R12, HOST_R11, 0);
	cache_addd(0x4800000C);
	IMM_OP(32, HOST_R10, HOST_R11, 0);
	IMM_OP(32, HOST_R12, HOST_R11, 4);
	IMM_OP(10, 0, HOST_R8, 1);
	cache_addd(0x4181001C);
	cache_addd(0x41820010);
	RLW_OP(21, HOST_R10, HOST_R10, 0, 24, 31, 0);
	RLW_OP(21, HOST_R12, HOST_R12, 0, 24, 31, 0);
	cache_addd(0x4800000C);
	RLW_OP(21, HOST_R10, HOST_R10, 0, 16, 31, 0);
	RLW_OP(21, HOST_R12, HOST_R12, 0, 16, 31, 0);
	EXT_OP(0, HOST_R10, HOST_R12, 32, 0);
	EXT_OP(HOST_R8, 0, 0, 19, 0);
	RLW_OP(21, HOST_R8, HOST_R8, 1, 31, 31, 0);
	IMM_OP(32, HOST_R12, HOST_R31, off_flags);
	RLW_OP(20, HOST_R8, HOST_R12, 0, 31, 31, 0);
	IMM_OP(36, HOST_R12, HOST_R31, off_flags);
	cache_addd(0x48000014);
	IMM_OP(14, HOST_R8, 0, 0);
	IMM_OP(32, HOST_R12, HOST_R31, off_flags);
	RLW_OP(20, HOST_R8, HOST_R12, 0, 31, 31, 0);
	IMM_OP(36, HOST_R12, HOST_R31, off_flags);
	IMM_OP(10, 0, HOST_R9, 3);
	cache_addd(0x40800010);
	IMM_OP(14, HOST_R12, HOST_R3, 1);
	IMM_OP(14, HOST_R10, HOST_R9, (Bit16s)t_INCb);
	cache_addd(0x48000010);
	IMM_OP(14, HOST_R9, HOST_R9, (Bit16s)-3);
	IMM_OP(14, HOST_R12, HOST_R3, (Bit16s)-1);
	IMM_OP(14, HOST_R10, HOST_R9, (Bit16s)t_DECb);
	IMM_OP(36, HOST_R10, HOST_R11, 12);
	IMM_OP(10, 0, HOST_R9, 1);
	cache_addd(0x41810028);
	cache_addd(0x41820014);
	IMM_OP(38, HOST_R3, HOST_R11, 3);
	IMM_OP(38, HOST_R12, HOST_R11, 11);
	IMM_OP(14, HOST_R3, HOST_R12, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	IMM_OP(44, HOST_R3, HOST_R11, 2);
	IMM_OP(44, HOST_R12, HOST_R11, 10);
	IMM_OP(14, HOST_R3, HOST_R12, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	IMM_OP(36, HOST_R3, HOST_R11, 0);
	IMM_OP(36, HOST_R12, HOST_R11, 8);
	IMM_OP(14, HOST_R3, HOST_R12, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	return body;
}

static void dynrec_emit_sop_glues(void) {
	sop_glue[0]=cache.pos; gen_function((void*)&dynrec_inc_byte);
	sop_glue[1]=cache.pos; gen_function((void*)&dynrec_inc_word);
	sop_glue[2]=cache.pos; gen_function((void*)&dynrec_inc_dword);
	sop_glue[3]=cache.pos; gen_function((void*)&dynrec_dec_byte);
	sop_glue[4]=cache.pos; gen_function((void*)&dynrec_dec_word);
	sop_glue[5]=cache.pos; gen_function((void*)&dynrec_dec_dword);
	cfb_stub_body = dynrec_emit_cf_stub_body();
}

#if defined(__WIIU__)
static Bit8u zf_stub_tbl[64];
static Bit8u* dynrec_emit_zf_fast_stub(void) {
	memset(zf_stub_tbl, 0xFF, sizeof(zf_stub_tbl));
	static const int trip[] = { t_ADDb, t_ORb, t_ADCb, t_SBBb, t_ANDb, t_SUBb, t_XORb,
		t_CMPb, t_INCb, t_DECb, t_TESTb, t_SHLb, t_SHRb, t_SARb, t_NEGb };
	for (unsigned g = 0; g < sizeof(trip) / sizeof(trip[0]); g++)
		for (int i = 0; i < 3; i++) zf_stub_tbl[trip[g] + i] = (Bit8u)i;
	zf_stub_tbl[t_DSHLw] = 1; zf_stub_tbl[t_DSHLd] = 2;
	zf_stub_tbl[t_DSHRw] = 1; zf_stub_tbl[t_DSHRd] = 2;
	zf_stub_tbl[t_UNKNOWN] = 3;
	zf_stub_tbl[t_MUL] = 4; zf_stub_tbl[t_DIV] = 4;

	Bit8u* entry = cache.pos;
	const int off_flags = (int)offsetof(CPU_Regs, flags);
	const Bit32u lf_addr = (Bit32u)&lflags;
	const Bit32u tb_addr = (Bit32u)&zf_stub_tbl[0];
	enum { L_SLOW, L_NOTRES, L_NOT3, L_WORD, L_CNT, L_N };
	struct { Bit8u* at; Bit32u op; int lbl; } fix[12];
	int nfix = 0;
	Bit8u* lbl[L_N] = {0};
#define ZFS_BR(OPC, L) do { fix[nfix].at = cache.pos; fix[nfix].op = (OPC); fix[nfix].lbl = (L); nfix++; cache_addd(0); } while (0)
	const Bit32u BEQ = 0x41820000, BNE = 0x40820000, BGT = 0x41810000, B = 0x48000000;

	IMM_OP(15, HOST_R11, 0, (lf_addr + 0x8000) >> 16);
	IMM_OP(14, HOST_R11, HOST_R11, (Bit16s)(lf_addr & 0xFFFF));
	IMM_OP(32, HOST_R10, HOST_R11, 12);
	IMM_OP(10, 0, HOST_R10, 63);
	ZFS_BR(BGT, L_SLOW);
	IMM_OP(15, HOST_R12, 0, (tb_addr + 0x8000) >> 16);
	IMM_OP(14, HOST_R12, HOST_R12, (Bit16s)(tb_addr & 0xFFFF));
	EXT_OP(HOST_R8, HOST_R12, HOST_R10, 87, 0);
	IMM_OP(10, 0, HOST_R8, 2);
	ZFS_BR(BGT, L_NOTRES);
	IMM_OP(32, HOST_R10, HOST_R11, 8);
	IMM_OP(10, 0, HOST_R8, 1);
	ZFS_BR(BGT, L_CNT);
	ZFS_BR(BEQ, L_WORD);
	RLW_OP(21, HOST_R10, HOST_R10, 0, 24, 31, 0);
	ZFS_BR(B, L_CNT);
	lbl[L_WORD] = cache.pos;
	RLW_OP(21, HOST_R10, HOST_R10, 0, 16, 31, 0);
	lbl[L_CNT] = cache.pos;
	EXT_OP(HOST_R10, HOST_R3, 0, 26, 0);
	RLW_OP(21, HOST_R3, HOST_R3, 27, 5, 31, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	lbl[L_NOTRES] = cache.pos;
	IMM_OP(10, 0, HOST_R8, 3);
	ZFS_BR(BNE, L_NOT3);
	IMM_OP(32, HOST_R3, HOST_R31, off_flags);
	RLW_OP(21, HOST_R3, HOST_R3, 26, 31, 31, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	lbl[L_NOT3] = cache.pos;
	IMM_OP(10, 0, HOST_R8, 4);
	ZFS_BR(BNE, L_SLOW);
	IMM_OP(14, HOST_R3, 0, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	lbl[L_SLOW] = cache.pos;
	gen_function((void*)get_ZF);
#undef ZFS_BR
	for (int k = 0; k < nfix; k++) {
		Bit32s off = (Bit32s)(lbl[fix[k].lbl] - fix[k].at);
		if (off <= 0) E_Exit("ZF_STUB: backward/zero branch at fix %d", k);
		Bit32u mask = (fix[k].op == B) ? 0x03FFFFFC : 0x0000FFFC;
		*(Bit32u*)fix[k].at = fix[k].op | ((Bit32u)off & mask);
	}
	return entry;
}
#endif

#if defined(__WIIU__)
static Bit8u* dynrec_emit_cf_fast_stub(void) {
	Bit8u* entry = cache.pos;
	const int off_flags = (int)offsetof(CPU_Regs, flags);
	const Bit32u lf_addr = (Bit32u)&lflags;
	enum { L_COMMIT, L_ADD, L_SUB, L_ZERO, L_SLOW, L_MASK, L_CMP, L_WORD, L_N };
	struct { Bit8u* at; Bit32u op; int lbl; } fix[24];
	int nfix = 0;
	Bit8u* lbl[L_N] = {0};
#define CFS_BR(OPC, L) do { fix[nfix].at = cache.pos; fix[nfix].op = (OPC); fix[nfix].lbl = (L); nfix++; cache_addd(0); } while (0)
	const Bit32u BEQ = 0x41820000, BLE = 0x40810000, BGT = 0x41810000, B = 0x48000000;

	IMM_OP(15, HOST_R11, 0, (lf_addr + 0x8000) >> 16);
	IMM_OP(14, HOST_R11, HOST_R11, (Bit16s)(lf_addr & 0xFFFF));
	IMM_OP(32, HOST_R10, HOST_R11, 12);
	IMM_OP(10, 0, HOST_R10, t_UNKNOWN);
	CFS_BR(BEQ, L_COMMIT);
	IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-t_INCb);
	IMM_OP(10, 0, HOST_R8, t_DECd - t_INCb);
	CFS_BR(BLE, L_COMMIT);
	IMM_OP(10, 0, HOST_R10, t_MUL);
	CFS_BR(BEQ, L_COMMIT);
	static const struct { int base; int lbl; } grp[] = {
		{ t_ADDb, L_ADD }, { t_SUBb, L_SUB }, { t_CMPb, L_SUB },
		{ t_ORb, L_ZERO }, { t_ANDb, L_ZERO }, { t_XORb, L_ZERO }, { t_TESTb, L_ZERO } };
	for (unsigned g = 0; g < sizeof(grp) / sizeof(grp[0]); g++) {
		IMM_OP(14, HOST_R8, HOST_R10, (Bit16s)-grp[g].base);
		IMM_OP(10, 0, HOST_R8, 2);
		CFS_BR(BLE, grp[g].lbl);
	}
	CFS_BR(B, L_SLOW);
	lbl[L_ADD] = cache.pos;
	IMM_OP(32, HOST_R10, HOST_R11, 8);
	IMM_OP(32, HOST_R12, HOST_R11, 0);
	CFS_BR(B, L_MASK);
	lbl[L_SUB] = cache.pos;
	IMM_OP(32, HOST_R10, HOST_R11, 0);
	IMM_OP(32, HOST_R12, HOST_R11, 4);
	lbl[L_MASK] = cache.pos;
	IMM_OP(10, 0, HOST_R8, 1);
	CFS_BR(BGT, L_CMP);
	CFS_BR(BEQ, L_WORD);
	RLW_OP(21, HOST_R10, HOST_R10, 0, 24, 31, 0);
	RLW_OP(21, HOST_R12, HOST_R12, 0, 24, 31, 0);
	CFS_BR(B, L_CMP);
	lbl[L_WORD] = cache.pos;
	RLW_OP(21, HOST_R10, HOST_R10, 0, 16, 31, 0);
	RLW_OP(21, HOST_R12, HOST_R12, 0, 16, 31, 0);
	lbl[L_CMP] = cache.pos;
	EXT_OP(0, HOST_R10, HOST_R12, 32, 0);
	EXT_OP(HOST_R3, 0, 0, 19, 0);
	RLW_OP(21, HOST_R3, HOST_R3, 1, 31, 31, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	lbl[L_ZERO] = cache.pos;
	IMM_OP(14, HOST_R3, 0, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	lbl[L_COMMIT] = cache.pos;
	IMM_OP(32, HOST_R3, HOST_R31, off_flags);
	RLW_OP(21, HOST_R3, HOST_R3, 0, 31, 31, 0);
	IMM_OP(19, 0x14, 0, 16 << 1);
	lbl[L_SLOW] = cache.pos;
	gen_function((void*)dynrec_get_cf01);
#undef CFS_BR
	for (int k = 0; k < nfix; k++) {
		Bit8u* tgt = lbl[fix[k].lbl];
		Bit32s off = (Bit32s)(tgt - fix[k].at);
		if (off <= 0) E_Exit("CF_STUB: backward/zero branch at fix %d", k);
		Bit32u mask = (fix[k].op == B) ? 0x03FFFFFC : 0x0000FFFC;
		*(Bit32u*)fix[k].at = fix[k].op | ((Bit32u)off & mask);
	}
	return entry;
}
#endif

static void dyn_sop_byte_gencall(SingleOps op) {
	switch (op) {
		case SOP_INC:
			InvalidateFlagsPartially(NULL, t_INCb | INLINE_SOP_FLAG);
			gen_inline_sop_lflags(false, 0);
			break;
		case SOP_DEC:
			InvalidateFlagsPartially(NULL, t_DECb | INLINE_SOP_FLAG);
			gen_inline_sop_lflags(true, 0);
			break;
		case SOP_NOT:
			gen_call_function_raw((void*)&dynrec_not_byte, true, true);
			break;
		case SOP_NEG:
			InvalidateFlags((void*)&dynrec_neg_byte_simple,t_NEGb);
			gen_call_function_raw((void*)&dynrec_neg_byte, true, true);
			break;
		default: IllegalOptionDynrec("dyn_sop_byte_gencall");
	}
	if (op != SOP_NOT) decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_sop_word_gencall(SingleOps op,bool dword) {
	if (dword) {
		switch (op) {
			case SOP_INC:
				InvalidateFlagsPartially(NULL, t_INCd | INLINE_SOP_FLAG);
				gen_inline_sop_lflags(false, 2);
				break;
			case SOP_DEC:
				InvalidateFlagsPartially(NULL, t_DECd | INLINE_SOP_FLAG);
				gen_inline_sop_lflags(true, 2);
				break;
			case SOP_NOT:
				gen_call_function_raw((void*)&dynrec_not_dword, true, true);
				break;
			case SOP_NEG:
				InvalidateFlags((void*)&dynrec_neg_dword_simple,t_NEGd);
				gen_call_function_raw((void*)&dynrec_neg_dword, true, true);
				break;
			default: IllegalOptionDynrec("dyn_sop_dword_gencall");
		}
	} else {
		switch (op) {
			case SOP_INC:
				InvalidateFlagsPartially(NULL, t_INCw | INLINE_SOP_FLAG);
				gen_inline_sop_lflags(false, 1);
				break;
			case SOP_DEC:
				InvalidateFlagsPartially(NULL, t_DECw | INLINE_SOP_FLAG);
				gen_inline_sop_lflags(true, 1);
				break;
			case SOP_NOT:
				gen_call_function_raw((void*)&dynrec_not_word, true, true);
				break;
			case SOP_NEG:
				InvalidateFlags((void*)&dynrec_neg_word_simple,t_NEGw);
				gen_call_function_raw((void*)&dynrec_neg_word, true, true);
				break;
			default: IllegalOptionDynrec("dyn_sop_word_gencall");
		}
	}
	if (op != SOP_NOT) {
		decode.cc_fusion_op = (Bitu)DOP_ADD;
		decode.cc_fusion_width = dword ? 4 : 2;
		decode.cc_fusion_cycle = decode.cycles;
	}
}


static Bit8u DRC_CALL_CONV dynrec_rol_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_rol_byte(Bit8u op1,Bit8u op2) {
	if (!(op2&0x7)) {
		if (op2&0x18) {
			FillFlagsNoCFOF();
			SETFLAGBIT(CF,op1 & 1);
			SETFLAGBIT(OF,(op1 & 1) ^ (op1 >> 7));
		}
		return op1;
	}
	FillFlagsNoCFOF();
	lf_var1b=op1;
	lf_var2b=op2&0x07;
	lf_resb=(lf_var1b << lf_var2b) | (lf_var1b >> (8-lf_var2b));
	SETFLAGBIT(CF,lf_resb & 1);
	SETFLAGBIT(OF,(lf_resb & 1) ^ (lf_resb >> 7));
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_rol_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_rol_byte_simple(Bit8u op1,Bit8u op2) {
	if (!(op2&0x7)) return op1;
	return (op1 << (op2&0x07)) | (op1 >> (8-(op2&0x07)));
}

static Bit8u DRC_CALL_CONV dynrec_ror_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_ror_byte(Bit8u op1,Bit8u op2) {
	if (!(op2&0x7)) {
		if (op2&0x18) {
			FillFlagsNoCFOF();
			SETFLAGBIT(CF,op1>>7);
			SETFLAGBIT(OF,(op1>>7) ^ ((op1>>6) & 1));
		}
		return op1;
	}
	FillFlagsNoCFOF();
	lf_var1b=op1;
	lf_var2b=op2&0x07;
	lf_resb=(lf_var1b >> lf_var2b) | (lf_var1b << (8-lf_var2b));
	SETFLAGBIT(CF,lf_resb & 0x80);
	SETFLAGBIT(OF,(lf_resb ^ (lf_resb<<1)) & 0x80);
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_ror_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_ror_byte_simple(Bit8u op1,Bit8u op2) {
	if (!(op2&0x7)) return op1;
	return (op1 >> (op2&0x07)) | (op1 << (8-(op2&0x07)));
}

static Bit8u DRC_CALL_CONV dynrec_rcl_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_rcl_byte(Bit8u op1,Bit8u op2) {
	if (op2%9) {
		Bit8u cf=(Bit8u)FillFlags()&0x1;
		lf_var1b=op1;
		lf_var2b=op2%9;
		lf_resb=(lf_var1b << lf_var2b) | (cf << (lf_var2b-1)) | (lf_var1b >> (9-lf_var2b));
		SETFLAGBIT(CF,((lf_var1b >> (8-lf_var2b)) & 1));
		SETFLAGBIT(OF,(reg_flags & 1) ^ (lf_resb >> 7));
		return lf_resb;
	} else return op1;
}

static Bit8u DRC_CALL_CONV dynrec_rcr_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_rcr_byte(Bit8u op1,Bit8u op2) {
	if (op2%9) {
		Bit8u cf=(Bit8u)FillFlags()&0x1;
		lf_var1b=op1;
		lf_var2b=op2%9;
	 	lf_resb=(lf_var1b >> lf_var2b) | (cf << (8-lf_var2b)) | (lf_var1b << (9-lf_var2b));					\
		SETFLAGBIT(CF,(lf_var1b >> (lf_var2b - 1)) & 1);
		SETFLAGBIT(OF,(lf_resb ^ (lf_resb<<1)) & 0x80);
		return lf_resb;
	} else return op1;
}

static Bit8u DRC_CALL_CONV dynrec_shl_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_shl_byte(Bit8u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=lf_var1b << lf_var2b;
	lflags.type=t_SHLb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_shl_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_shl_byte_simple(Bit8u op1,Bit8u op2) {
	if (!op2) return op1;
	return op1 << op2;
}

static Bit8u DRC_CALL_CONV dynrec_shr_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_shr_byte(Bit8u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1b=op1;
	lf_var2b=op2;
	lf_resb=lf_var1b >> lf_var2b;
	lflags.type=t_SHRb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_shr_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_shr_byte_simple(Bit8u op1,Bit8u op2) {
	if (!op2) return op1;
	return op1 >> op2;
}

static Bit8u DRC_CALL_CONV dynrec_sar_byte(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_sar_byte(Bit8u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1b=op1;
	lf_var2b=op2;
	if (lf_var2b>8) lf_var2b=8;
    if (lf_var1b & 0x80) {
		lf_resb=(lf_var1b >> lf_var2b)| (0xff << (8 - lf_var2b));
	} else {
		lf_resb=lf_var1b >> lf_var2b;
    }
	lflags.type=t_SARb;
	return lf_resb;
}

static Bit8u DRC_CALL_CONV dynrec_sar_byte_simple(Bit8u op1,Bit8u op2) DRC_FC;
static Bit8u DRC_CALL_CONV dynrec_sar_byte_simple(Bit8u op1,Bit8u op2) {
	if (!op2) return op1;
	if (op2>8) op2=8;
    if (op1 & 0x80) return (op1 >> op2) | (0xff << (8 - op2));
	else return op1 >> op2;
}

static Bit16u DRC_CALL_CONV dynrec_rol_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_rol_word(Bit16u op1,Bit8u op2) {
	if (!(op2&0xf)) {
		if (op2&0x10) {
			FillFlagsNoCFOF();
			SETFLAGBIT(CF,op1 & 1);
			SETFLAGBIT(OF,(op1 & 1) ^ (op1 >> 15));
		}
		return op1;
	}
	FillFlagsNoCFOF();
	lf_var1w=op1;
	lf_var2b=op2&0xf;
	lf_resw=(lf_var1w << lf_var2b) | (lf_var1w >> (16-lf_var2b));
	SETFLAGBIT(CF,lf_resw & 1);
	SETFLAGBIT(OF,(lf_resw & 1) ^ (lf_resw >> 15));
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_rol_word_simple(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_rol_word_simple(Bit16u op1,Bit8u op2) {
	if (!(op2&0xf)) return op1;
	return (op1 << (op2&0xf)) | (op1 >> (16-(op2&0xf)));
}

static Bit16u DRC_CALL_CONV dynrec_ror_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_ror_word(Bit16u op1,Bit8u op2) {
	if (!(op2&0xf)) {
		if (op2&0x10) {
			FillFlagsNoCFOF();
			SETFLAGBIT(CF,op1>>15);
			SETFLAGBIT(OF,(op1>>15) ^ ((op1>>14) & 1));
		}
		return op1;
	}
	FillFlagsNoCFOF();
	lf_var1w=op1;
	lf_var2b=op2&0xf;
	lf_resw=(lf_var1w >> lf_var2b) | (lf_var1w << (16-lf_var2b));
	SETFLAGBIT(CF,lf_resw & 0x8000);
	SETFLAGBIT(OF,(lf_resw ^ (lf_resw<<1)) & 0x8000);
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_ror_word_simple(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_ror_word_simple(Bit16u op1,Bit8u op2) {
	if (!(op2&0xf)) return op1;
	return (op1 >> (op2&0xf)) | (op1 << (16-(op2&0xf)));
}

static Bit16u DRC_CALL_CONV dynrec_rcl_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_rcl_word(Bit16u op1,Bit8u op2) {
	if (op2%17) {
		Bit16u cf=(Bit16u)FillFlags()&0x1;
		lf_var1w=op1;
		lf_var2b=op2%17;
		lf_resw=(lf_var1w << lf_var2b) | (cf << (lf_var2b-1)) | (lf_var1w >> (17-lf_var2b));
		SETFLAGBIT(CF,((lf_var1w >> (16-lf_var2b)) & 1));
		SETFLAGBIT(OF,(reg_flags & 1) ^ (lf_resw >> 15));
		return lf_resw;
	} else return op1;
}

static Bit16u DRC_CALL_CONV dynrec_rcr_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_rcr_word(Bit16u op1,Bit8u op2) {
	if (op2%17) {
		Bit16u cf=(Bit16u)FillFlags()&0x1;
		lf_var1w=op1;
		lf_var2b=op2%17;
	 	lf_resw=(lf_var1w >> lf_var2b) | (cf << (16-lf_var2b)) | (lf_var1w << (17-lf_var2b));
		SETFLAGBIT(CF,(lf_var1w >> (lf_var2b - 1)) & 1);
		SETFLAGBIT(OF,(lf_resw ^ (lf_resw<<1)) & 0x8000);
		return lf_resw;
	} else return op1;
}

static Bit16u DRC_CALL_CONV dynrec_shl_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_shl_word(Bit16u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1w=op1;
	lf_var2b=op2;
	lf_resw=lf_var1w << lf_var2b;
	lflags.type=t_SHLw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_shl_word_simple(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_shl_word_simple(Bit16u op1,Bit8u op2) {
	if (!op2) return op1;
	return op1 << op2;
}

static Bit16u DRC_CALL_CONV dynrec_shr_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_shr_word(Bit16u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1w=op1;
	lf_var2b=op2;
	lf_resw=lf_var1w >> lf_var2b;
	lflags.type=t_SHRw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_shr_word_simple(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_shr_word_simple(Bit16u op1,Bit8u op2) {
	if (!op2) return op1;
	return op1 >> op2;
}

static Bit16u DRC_CALL_CONV dynrec_sar_word(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_sar_word(Bit16u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1w=op1;
	lf_var2b=op2;
	if (lf_var2b>16) lf_var2b=16;
	if (lf_var1w & 0x8000) {
		lf_resw=(lf_var1w >> lf_var2b) | (0xffff << (16 - lf_var2b));
	} else {
		lf_resw=lf_var1w >> lf_var2b;
    }
	lflags.type=t_SARw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_sar_word_simple(Bit16u op1,Bit8u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_sar_word_simple(Bit16u op1,Bit8u op2) {
	if (!op2) return op1;
	if (op2>16) op2=16;
	if (op1 & 0x8000) return (op1 >> op2) | (0xffff << (16 - op2));
	else return op1 >> op2;
}

static Bit32u DRC_CALL_CONV dynrec_rol_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_rol_dword(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	FillFlagsNoCFOF();
	lf_var1d=op1;
	lf_var2b=op2;
	lf_resd=(lf_var1d << lf_var2b) | (lf_var1d >> (32-lf_var2b));
	SETFLAGBIT(CF,lf_resd & 1);
	SETFLAGBIT(OF,(lf_resd & 1) ^ (lf_resd >> 31));
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_rol_dword_simple(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_rol_dword_simple(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	return (op1 << op2) | (op1 >> (32-op2));
}

static Bit32u DRC_CALL_CONV dynrec_ror_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_ror_dword(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	FillFlagsNoCFOF();
	lf_var1d=op1;
	lf_var2b=op2;
	lf_resd=(lf_var1d >> lf_var2b) | (lf_var1d << (32-lf_var2b));
	SETFLAGBIT(CF,lf_resd & 0x80000000);
	SETFLAGBIT(OF,(lf_resd ^ (lf_resd<<1)) & 0x80000000);
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_ror_dword_simple(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_ror_dword_simple(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	return (op1 >> op2) | (op1 << (32-op2));
}

static Bit32u DRC_CALL_CONV dynrec_rcl_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_rcl_dword(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	Bit32u cf=(Bit32u)FillFlags()&0x1;
	lf_var1d=op1;
	lf_var2b=op2;
	if (lf_var2b==1) {
		lf_resd=(lf_var1d << 1) | cf;
	} else 	{
		lf_resd=(lf_var1d << lf_var2b) | (cf << (lf_var2b-1)) | (lf_var1d >> (33-lf_var2b));
	}
	SETFLAGBIT(CF,((lf_var1d >> (32-lf_var2b)) & 1));
	SETFLAGBIT(OF,(reg_flags & 1) ^ (lf_resd >> 31));
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_rcr_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_rcr_dword(Bit32u op1,Bit8u op2) {
	if (op2) {
		Bit32u cf=(Bit32u)FillFlags()&0x1;
		lf_var1d=op1;
		lf_var2b=op2;
		if (lf_var2b==1) {
			lf_resd=lf_var1d >> 1 | cf << 31;
		} else {
 			lf_resd=(lf_var1d >> lf_var2b) | (cf << (32-lf_var2b)) | (lf_var1d << (33-lf_var2b));
		}
		SETFLAGBIT(CF,(lf_var1d >> (lf_var2b - 1)) & 1);
		SETFLAGBIT(OF,(lf_resd ^ (lf_resd<<1)) & 0x80000000);
		return lf_resd;
	} else return op1;
}

static Bit32u DRC_CALL_CONV dynrec_shl_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_shl_dword(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1d=op1;
	lf_var2b=op2;
	lf_resd=lf_var1d << lf_var2b;
	lflags.type=t_SHLd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_shl_dword_simple(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_shl_dword_simple(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	return op1 << op2;
}

static Bit32u DRC_CALL_CONV dynrec_shr_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_shr_dword(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var1d=op1;
	lf_var2b=op2;
	lf_resd=lf_var1d >> lf_var2b;
	lflags.type=t_SHRd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_shr_dword_simple(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_shr_dword_simple(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	return op1 >> op2;
}

static Bit32u DRC_CALL_CONV dynrec_sar_dword(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_sar_dword(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	lf_var2b=op2;
	lf_var1d=op1;
	if (lf_var1d & 0x80000000) {
		lf_resd=(lf_var1d >> lf_var2b) | (0xffffffff << (32 - lf_var2b));
	} else {
		lf_resd=lf_var1d >> lf_var2b;
    }
	lflags.type=t_SARd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_sar_dword_simple(Bit32u op1,Bit8u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_sar_dword_simple(Bit32u op1,Bit8u op2) {
	if (!op2) return op1;
	if (op1 & 0x80000000) return (op1 >> op2) | (0xffffffff << (32 - op2));
	else return op1 >> op2;
}

static void dyn_shift_byte_gencall(ShiftOps op) {
	switch (op) {
		case SHIFT_ROL:
			InvalidateFlagsPartially((void*)&dynrec_rol_byte_simple,t_ROLb);
			gen_call_function_raw((void*)&dynrec_rol_byte, true, true);
			break;
		case SHIFT_ROR:
			InvalidateFlagsPartially((void*)&dynrec_ror_byte_simple,t_RORb);
			gen_call_function_raw((void*)&dynrec_ror_byte, true, true);
			break;
		case SHIFT_RCL:
			AcquireFlags(FLAG_CF);
			gen_call_function_raw((void*)&dynrec_rcl_byte, true, true);
			break;
		case SHIFT_RCR:
			AcquireFlags(FLAG_CF);
			gen_call_function_raw((void*)&dynrec_rcr_byte, true, true);
			break;
		case SHIFT_SHL:
		case SHIFT_SAL:
			InvalidateFlagsPartially((void*)&dynrec_shl_byte_simple,t_SHLb);
			gen_call_function_raw((void*)&dynrec_shl_byte, true, true);
			break;
		case SHIFT_SHR:
			InvalidateFlagsPartially((void*)&dynrec_shr_byte_simple,t_SHRb);
			gen_call_function_raw((void*)&dynrec_shr_byte, true, true);
			break;
		case SHIFT_SAR:
			InvalidateFlagsPartially((void*)&dynrec_sar_byte_simple,t_SARb);
			gen_call_function_raw((void*)&dynrec_sar_byte, true, true);
			break;
		default: IllegalOptionDynrec("dyn_shift_byte_gencall");
	}
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_shift_word_gencall(ShiftOps op,bool dword) {
	if (dword) {
		switch (op) {
			case SHIFT_ROL:
				InvalidateFlagsPartially((void*)&dynrec_rol_dword_simple,t_ROLd);
				gen_call_function_raw((void*)&dynrec_rol_dword, true, true);
				break;
			case SHIFT_ROR:
				InvalidateFlagsPartially((void*)&dynrec_ror_dword_simple,t_RORd);
				gen_call_function_raw((void*)&dynrec_ror_dword, true, true);
				break;
			case SHIFT_RCL:
				AcquireFlags(FLAG_CF);
				gen_call_function_raw((void*)&dynrec_rcl_dword, true, true);
				break;
			case SHIFT_RCR:
				AcquireFlags(FLAG_CF);
				gen_call_function_raw((void*)&dynrec_rcr_dword, true, true);
				break;
			case SHIFT_SHL:
			case SHIFT_SAL:
				InvalidateFlagsPartially((void*)&dynrec_shl_dword_simple,t_SHLd);
				gen_call_function_raw((void*)&dynrec_shl_dword, true, true);
				break;
			case SHIFT_SHR:
				InvalidateFlagsPartially((void*)&dynrec_shr_dword_simple,t_SHRd);
				gen_call_function_raw((void*)&dynrec_shr_dword, true, true);
				break;
			case SHIFT_SAR:
				InvalidateFlagsPartially((void*)&dynrec_sar_dword_simple,t_SARd);
				gen_call_function_raw((void*)&dynrec_sar_dword, true, true);
				break;
			default: IllegalOptionDynrec("dyn_shift_dword_gencall");
		}
	} else {
		switch (op) {
			case SHIFT_ROL:
				InvalidateFlagsPartially((void*)&dynrec_rol_word_simple,t_ROLw);
				gen_call_function_raw((void*)&dynrec_rol_word, true, true);
				break;
			case SHIFT_ROR:
				InvalidateFlagsPartially((void*)&dynrec_ror_word_simple,t_RORw);
				gen_call_function_raw((void*)&dynrec_ror_word, true, true);
				break;
			case SHIFT_RCL:
				AcquireFlags(FLAG_CF);
				gen_call_function_raw((void*)&dynrec_rcl_word, true, true);
				break;
			case SHIFT_RCR:
				AcquireFlags(FLAG_CF);
				gen_call_function_raw((void*)&dynrec_rcr_word, true, true);
				break;
			case SHIFT_SHL:
			case SHIFT_SAL:
				InvalidateFlagsPartially((void*)&dynrec_shl_word_simple,t_SHLw);
				gen_call_function_raw((void*)&dynrec_shl_word, true, true);
				break;
			case SHIFT_SHR:
				InvalidateFlagsPartially((void*)&dynrec_shr_word_simple,t_SHRw);
				gen_call_function_raw((void*)&dynrec_shr_word, true, true);
				break;
			case SHIFT_SAR:
				InvalidateFlagsPartially((void*)&dynrec_sar_word_simple,t_SARw);
				gen_call_function_raw((void*)&dynrec_sar_word, true, true);
				break;
			default: IllegalOptionDynrec("dyn_shift_word_gencall");
		}
	}
	if (op == SHIFT_SHL || op == SHIFT_SAL || op == SHIFT_SHR || op == SHIFT_SAR) {
		decode.cc_fusion_op = (Bitu)DOP_ADD;
		decode.cc_fusion_width = dword ? 4 : 2;
		decode.cc_fusion_cycle = decode.cycles;
	} else {
		decode.cc_fusion_op = CC_FUSION_NONE;
	}
}

static Bit16u DRC_CALL_CONV dynrec_dshl_word(Bit16u op1,Bit16u op2,Bit8u op3) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dshl_word(Bit16u op1,Bit16u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	lf_var2b=val;
	lf_var1d=(op1<<16)|op2;
	Bit32u tempd=lf_var1d << lf_var2b;
  	if (lf_var2b>16) tempd |= (op2 << (lf_var2b - 16));
	lf_resw=(Bit16u)(tempd >> 16);
	lflags.type=t_DSHLw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_dshl_word_simple(Bit16u op1,Bit16u op2,Bit8u op3) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dshl_word_simple(Bit16u op1,Bit16u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	Bit32u tempd=(Bit32u)((((Bit32u)op1)<<16)|op2) << val;
  	if (val>16) tempd |= (op2 << (val - 16));
	return (Bit16u)(tempd >> 16);
}

static Bit32u DRC_CALL_CONV dynrec_dshl_dword(Bit32u op1,Bit32u op2,Bit8u op3) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dshl_dword(Bit32u op1,Bit32u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	lf_var2b=val;
	lf_var1d=op1;
	lf_resd=(lf_var1d << lf_var2b) | (op2 >> (32-lf_var2b));
	lflags.type=t_DSHLd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_dshl_dword_simple(Bit32u op1,Bit32u op2,Bit8u op3) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dshl_dword_simple(Bit32u op1,Bit32u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	return (op1 << val) | (op2 >> (32-val));
}

static Bit16u DRC_CALL_CONV dynrec_dshr_word(Bit16u op1,Bit16u op2,Bit8u op3) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dshr_word(Bit16u op1,Bit16u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	lf_var2b=val;
	lf_var1d=(op2<<16)|op1;
	Bit32u tempd=lf_var1d >> lf_var2b;
  	if (lf_var2b>16) tempd |= (op2 << (32-lf_var2b ));
	lf_resw=(Bit16u)(tempd);
	lflags.type=t_DSHRw;
	return lf_resw;
}

static Bit16u DRC_CALL_CONV dynrec_dshr_word_simple(Bit16u op1,Bit16u op2,Bit8u op3) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dshr_word_simple(Bit16u op1,Bit16u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	Bit32u tempd=(Bit32u)((((Bit32u)op2)<<16)|op1) >> val;
  	if (val>16) tempd |= (op2 << (32-val));
	return (Bit16u)(tempd);
}

static Bit32u DRC_CALL_CONV dynrec_dshr_dword(Bit32u op1,Bit32u op2,Bit8u op3) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dshr_dword(Bit32u op1,Bit32u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	lf_var2b=val;
	lf_var1d=op1;
	lf_resd=(lf_var1d >> lf_var2b) | (op2 << (32-lf_var2b));
	lflags.type=t_DSHRd;
	return lf_resd;
}

static Bit32u DRC_CALL_CONV dynrec_dshr_dword_simple(Bit32u op1,Bit32u op2,Bit8u op3) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dshr_dword_simple(Bit32u op1,Bit32u op2,Bit8u op3) {
	Bit8u val=op3 & 0x1f;
	if (!val) return op1;
	return (op1 >> val) | (op2 << (32-val));
}

static void dyn_dpshift_word_gencall(bool left) {
	if (left) {
		DRC_PTR_SIZE_IM proc_addr=gen_call_function_R3((void*)&dynrec_dshl_word,FC_OP3);
		InvalidateFlagsPartially((void*)&dynrec_dshl_word_simple,proc_addr,t_DSHLw);
	} else {
		DRC_PTR_SIZE_IM proc_addr=gen_call_function_R3((void*)&dynrec_dshr_word,FC_OP3);
		InvalidateFlagsPartially((void*)&dynrec_dshr_word_simple,proc_addr,t_DSHRw);
	}
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_dpshift_dword_gencall(bool left) {
	if (left) {
		DRC_PTR_SIZE_IM proc_addr=gen_call_function_R3((void*)&dynrec_dshl_dword,FC_OP3);
		InvalidateFlagsPartially((void*)&dynrec_dshl_dword_simple,proc_addr,t_DSHLd);
	} else {
		DRC_PTR_SIZE_IM proc_addr=gen_call_function_R3((void*)&dynrec_dshr_dword,FC_OP3);
		InvalidateFlagsPartially((void*)&dynrec_dshr_dword_simple,proc_addr,t_DSHRd);
	}
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static Bit32u DRC_CALL_CONV dynrec_get_of(void)		DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_of(void)		{ return TFLG_O ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_nof(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_nof(void)	{ return TFLG_NO ? 1 : 0; }
#if !defined(__WIIU__)
static Bit32u DRC_CALL_CONV dynrec_get_cf(void)		DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_cf(void)		{ return TFLG_B ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_ncf(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_ncf(void)	{ return TFLG_NB ? 1 : 0; }
#endif
#if !defined(__WIIU__)
static Bit32u DRC_CALL_CONV dynrec_get_zf(void)		DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_zf(void)		{ return TFLG_Z ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_nzf(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_nzf(void)	{ return TFLG_NZ ? 1 : 0; }
#endif
static Bit32u DRC_CALL_CONV dynrec_get_sf(void)		DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_sf(void)		{ return TFLG_S ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_nsf(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_nsf(void)	{ return TFLG_NS ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_pf(void)		DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_pf(void)		{ return TFLG_P ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_npf(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_npf(void)	{ return TFLG_NP ? 1 : 0; }

static Bit32u DRC_CALL_CONV dynrec_get_cf_or_zf(void)			DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_cf_or_zf(void)			{ return TFLG_BE ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_ncf_and_nzf(void)		DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_ncf_and_nzf(void)		{ return TFLG_NBE ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_sf_neq_of(void)			DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_sf_neq_of(void)			{ return TFLG_L ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_sf_eq_of(void)			DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_sf_eq_of(void)			{ return TFLG_NL ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_zf_or_sf_neq_of(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_zf_or_sf_neq_of(void)	{ return TFLG_LE ? 1 : 0; }
static Bit32u DRC_CALL_CONV dynrec_get_nzf_and_sf_eq_of(void)	DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_get_nzf_and_sf_eq_of(void)	{ return TFLG_NLE ? 1 : 0; }

static void dyn_branchflag_to_reg(BranchTypes btype) {
	switch (btype) {
		case BR_O:gen_call_function_raw((void*)&dynrec_get_of, true, true);break;
		case BR_NO:gen_call_function_raw((void*)&dynrec_get_nof, true, true);break;
#if defined(__WIIU__)
		case BR_B:gen_call_function_raw((void*)getCF_glue, true, true);break;
		case BR_NB:gen_call_function_raw((void*)getCF_glue, true, true);
			EXT_OP(FC_RETOP, FC_RETOP, 0, 26, 0);
			RLW_OP(21, FC_RETOP, FC_RETOP, 27, 5, 31, 0);
			break;
#else
		case BR_B:gen_call_function_raw((void*)&dynrec_get_cf, true, true);break;
		case BR_NB:gen_call_function_raw((void*)&dynrec_get_ncf, true, true);break;
#endif
#if defined(__WIIU__)
		case BR_Z:gen_call_function_raw((void*)getZF_glue, true, true);break;
		case BR_NZ:gen_call_function_raw((void*)getZF_glue, true, true);
			EXT_OP(FC_RETOP, FC_RETOP, 0, 26, 0);
			RLW_OP(21, FC_RETOP, FC_RETOP, 27, 5, 31, 0);
			break;
#else
		case BR_Z:gen_call_function_raw((void*)&dynrec_get_zf, true, true);break;
		case BR_NZ:gen_call_function_raw((void*)&dynrec_get_nzf, true, true);break;
#endif
		case BR_BE:gen_call_function_raw((void*)&dynrec_get_cf_or_zf, true, true);break;
		case BR_NBE:gen_call_function_raw((void*)&dynrec_get_ncf_and_nzf, true, true);break;

		case BR_S:gen_call_function_raw((void*)&dynrec_get_sf, true, true);break;
		case BR_NS:gen_call_function_raw((void*)&dynrec_get_nsf, true, true);break;
		case BR_P:gen_call_function_raw((void*)&dynrec_get_pf, true, true);break;
		case BR_NP:gen_call_function_raw((void*)&dynrec_get_npf, true, true);break;
		case BR_L:gen_call_function_raw((void*)&dynrec_get_sf_neq_of, true, true);break;
		case BR_NL:gen_call_function_raw((void*)&dynrec_get_sf_eq_of, true, true);break;
		case BR_LE:gen_call_function_raw((void*)&dynrec_get_zf_or_sf_neq_of, true, true);break;
		case BR_NLE:gen_call_function_raw((void*)&dynrec_get_nzf_and_sf_eq_of, true, true);break;
	}
}


static void DRC_CALL_CONV dynrec_mul_byte(Bit8u op) DRC_FC;
static void DRC_CALL_CONV dynrec_mul_byte(Bit8u op) {
	FillFlagsNoCFOF();
	reg_ax=reg_al*op;
	SETFLAGBIT(ZF,reg_al == 0);
	if (reg_ax & 0xff00) {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	} else {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	}
}

static void DRC_CALL_CONV dynrec_imul_byte(Bit8u op) DRC_FC;
static void DRC_CALL_CONV dynrec_imul_byte(Bit8u op) {
	FillFlagsNoCFOF();
	reg_ax=((Bit8s)reg_al) * ((Bit8s)op);
	if ((reg_ax & 0xff80)==0xff80 || (reg_ax & 0xff80)==0x0000) {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	} else {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	}
}

static void DRC_CALL_CONV dynrec_mul_word(Bit16u op) DRC_FC;
static void DRC_CALL_CONV dynrec_mul_word(Bit16u op) {
	FillFlagsNoCFOF();
	Bitu tempu=(Bitu)reg_ax*(Bitu)op;
	reg_ax=(Bit16u)(tempu);
	reg_dx=(Bit16u)(tempu >> 16);
	SETFLAGBIT(ZF,reg_ax == 0);
	if (reg_dx) {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	} else {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	}
}

static void DRC_CALL_CONV dynrec_imul_word(Bit16u op) DRC_FC;
static void DRC_CALL_CONV dynrec_imul_word(Bit16u op) {
	FillFlagsNoCFOF();
	Bits temps=((Bit16s)reg_ax)*((Bit16s)op);
	reg_ax=(Bit16s)(temps);
	reg_dx=(Bit16s)(temps >> 16);
	if (((temps & 0xffff8000)==0xffff8000 || (temps & 0xffff8000)==0x0000)) {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	} else {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	}
}

static void DRC_CALL_CONV dynrec_mul_dword(Bit32u op) DRC_FC;
static void DRC_CALL_CONV dynrec_mul_dword(Bit32u op) {
	FillFlagsNoCFOF();
	Bit64u tempu=(Bit64u)reg_eax*(Bit64u)op;
	reg_eax=(Bit32u)(tempu);
	reg_edx=(Bit32u)(tempu >> 32);
	SETFLAGBIT(ZF,reg_eax == 0);
	if (reg_edx) {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	} else {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	}
}

static void DRC_CALL_CONV dynrec_imul_dword(Bit32u op) DRC_FC;
static void DRC_CALL_CONV dynrec_imul_dword(Bit32u op) {
	FillFlagsNoCFOF();
	Bit64s temps=((Bit64s)((Bit32s)reg_eax))*((Bit64s)((Bit32s)op));
	reg_eax=(Bit32u)(temps);
	reg_edx=(Bit32u)(temps >> 32);
	if ((reg_edx==0xffffffff) && (reg_eax & 0x80000000) ) {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	} else if ( (reg_edx==0x00000000) && (reg_eax< 0x80000000) ) {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	} else {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	}
}


static bool DRC_CALL_CONV dynrec_div_byte(Bit8u op) DRC_FC;
static bool DRC_CALL_CONV dynrec_div_byte(Bit8u op) {
	Bitu val=op;
	if (val==0) return CPU_PrepareException(0,0);
	Bitu quo=reg_ax / val;
	Bit8u rem=(Bit8u)(reg_ax % val);
	Bit8u quo8=(Bit8u)(quo&0xff);
	if (quo>0xff) return CPU_PrepareException(0,0);
	reg_ah=rem;
	reg_al=quo8;
	return false;
}

static bool DRC_CALL_CONV dynrec_idiv_byte(Bit8u op) DRC_FC;
static bool DRC_CALL_CONV dynrec_idiv_byte(Bit8u op) {
	Bits val=(Bit8s)op;
	if (val==0) return CPU_PrepareException(0,0);
	Bits quo=((Bit16s)reg_ax) / val;
	Bit8s rem=(Bit8s)((Bit16s)reg_ax % val);
	Bit8s quo8s=(Bit8s)(quo&0xff);
	if (quo!=(Bit16s)quo8s) return CPU_PrepareException(0,0);
	reg_ah=rem;
	reg_al=quo8s;
	return false;
}

static bool DRC_CALL_CONV dynrec_div_word(Bit16u op) DRC_FC;
static bool DRC_CALL_CONV dynrec_div_word(Bit16u op) {
	Bitu val=op;
	if (val==0)	return CPU_PrepareException(0,0);
	Bitu num=((Bit32u)reg_dx<<16)|reg_ax;
	Bitu quo=num/val;
	Bit16u rem=(Bit16u)(num % val);
	Bit16u quo16=(Bit16u)(quo&0xffff);
	if (quo!=(Bit32u)quo16) return CPU_PrepareException(0,0);
	reg_dx=rem;
	reg_ax=quo16;
	return false;
}

static bool DRC_CALL_CONV dynrec_idiv_word(Bit16u op) DRC_FC;
static bool DRC_CALL_CONV dynrec_idiv_word(Bit16u op) {
	Bits val=(Bit16s)op;
	if (val==0) return CPU_PrepareException(0,0);
	Bits num=(Bit32s)((reg_dx<<16)|reg_ax);
	Bits quo=num/val;
	Bit16s rem=(Bit16s)(num % val);
	Bit16s quo16s=(Bit16s)quo;
	if (quo!=(Bit32s)quo16s) return CPU_PrepareException(0,0);
	reg_dx=rem;
	reg_ax=quo16s;
	return false;
}

static bool DRC_CALL_CONV dynrec_div_dword(Bit32u op) DRC_FC;
static bool DRC_CALL_CONV dynrec_div_dword(Bit32u op) {
	Bitu val=op;
	if (val==0) return CPU_PrepareException(0,0);
	Bit64u num=(((Bit64u)reg_edx)<<32)|reg_eax;
	Bit64u quo=num/val;
	Bit32u rem=(Bit32u)(num % val);
	Bit32u quo32=(Bit32u)(quo&0xffffffff);
	if (quo!=(Bit64u)quo32) return CPU_PrepareException(0,0);
	reg_edx=rem;
	reg_eax=quo32;
	return false;
}

static bool DRC_CALL_CONV dynrec_idiv_dword(Bit32u op) DRC_FC;
static bool DRC_CALL_CONV dynrec_idiv_dword(Bit32u op) {
	Bits val=(Bit32s)op;
	if (val==0) return CPU_PrepareException(0,0);
	Bit64s num=(((Bit64u)reg_edx)<<32)|reg_eax;	
	Bit64s quo=num/val;
	Bit32s rem=(Bit32s)(num % val);
	Bit32s quo32s=(Bit32s)(quo&0xffffffff);
	if (quo!=(Bit64s)quo32s) return CPU_PrepareException(0,0);
	reg_edx=rem;
	reg_eax=quo32s;
	return false;
}


static Bit16u DRC_CALL_CONV dynrec_dimul_word(Bit16u op1,Bit16u op2) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_dimul_word(Bit16u op1,Bit16u op2) {
	FillFlagsNoCFOF();
	Bits res=((Bit16s)op1) * ((Bit16s)op2);
	if ((res>-32768)  && (res<32767)) {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	} else {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	}
	return (Bit16u)(res & 0xffff);
}

static Bit32u DRC_CALL_CONV dynrec_dimul_dword(Bit32u op1,Bit32u op2) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_dimul_dword(Bit32u op1,Bit32u op2) {
	FillFlagsNoCFOF();
	Bit64s res=((Bit64s)((Bit32s)op1))*((Bit64s)((Bit32s)op2));
	if ((res>-((Bit64s)(2147483647)+1)) && (res<(Bit64s)2147483647)) {
		SETFLAGBIT(CF,false);
		SETFLAGBIT(OF,false);
	} else {
		SETFLAGBIT(CF,true);
		SETFLAGBIT(OF,true);
	}
	return (Bit32s)res;
}



static Bit16u DRC_CALL_CONV dynrec_bsf_word(Bit16u src,Bit16u cur_dst) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_bsf_word(Bit16u src,Bit16u cur_dst) {
	FillFlags();
	if (src==0) {
		SETFLAGBIT(ZF,true);
		lflags.type=t_UNKNOWN;
		return cur_dst;
	}
	SETFLAGBIT(ZF,false);
	lflags.type=t_UNKNOWN;
	Bit16u result=0;
	Bit16u v=src;
	while ((v & 0x01)==0) { result++; v>>=1; }
	return result;
}

static Bit32u DRC_CALL_CONV dynrec_bsf_dword(Bit32u src,Bit32u cur_dst) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_bsf_dword(Bit32u src,Bit32u cur_dst) {
	FillFlags();
	if (src==0) {
		SETFLAGBIT(ZF,true);
		lflags.type=t_UNKNOWN;
		return cur_dst;
	}
	SETFLAGBIT(ZF,false);
	lflags.type=t_UNKNOWN;
	return (Bit32u)__builtin_ctz(src);
}

static Bit16u DRC_CALL_CONV dynrec_bsr_word(Bit16u src,Bit16u cur_dst) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_bsr_word(Bit16u src,Bit16u cur_dst) {
	FillFlags();
	if (src==0) {
		SETFLAGBIT(ZF,true);
		lflags.type=t_UNKNOWN;
		return cur_dst;
	}
	SETFLAGBIT(ZF,false);
	lflags.type=t_UNKNOWN;
	Bit16u result=15;
	Bit16u v=src;
	while ((v & 0x8000)==0) { result--; v<<=1; }
	return result;
}

static Bit32u DRC_CALL_CONV dynrec_bsr_dword(Bit32u src,Bit32u cur_dst) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_bsr_dword(Bit32u src,Bit32u cur_dst) {
	FillFlags();
	if (src==0) {
		SETFLAGBIT(ZF,true);
		lflags.type=t_UNKNOWN;
		return cur_dst;
	}
	SETFLAGBIT(ZF,false);
	lflags.type=t_UNKNOWN;
	return (Bit32u)(31 - __builtin_clz(src));
}

static Bit32u DRC_CALL_CONV dynrec_lar(Bit32u sel,Bit32u cur_dst) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_lar(Bit32u sel,Bit32u cur_dst) {
	Bitu ar=(Bitu)cur_dst;
	DRC_PF_TRY
	CPU_LAR((Bitu)sel,ar);
	DRC_PF_CATCH_(cur_dst)
	return (Bit32u)ar;
}
static Bit32u DRC_CALL_CONV dynrec_lsl(Bit32u sel,Bit32u cur_dst) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_lsl(Bit32u sel,Bit32u cur_dst) {
	Bitu limit=(Bitu)cur_dst;
	DRC_PF_TRY
	CPU_LSL((Bitu)sel,limit);
	DRC_PF_CATCH_(cur_dst)
	return (Bit32u)limit;
}

static Bit32u DRC_CALL_CONV dynrec_clts(void) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_clts(void) {
	if (cpu.pmode && cpu.cpl) return (Bit32u)CPU_PrepareException(EXCEPTION_GP,0);
	cpu.cr0&=(~CR0_TASKSWITCH);
	return 0;
}

static Bit16u DRC_CALL_CONV dynrec_cbw(Bit8u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_cbw(Bit8u op) {
	return (Bit8s)op;
}

static Bit32u DRC_CALL_CONV dynrec_cwde(Bit16u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_cwde(Bit16u op) {
	return (Bit16s)op;
}

static Bit16u DRC_CALL_CONV dynrec_cwd(Bit16u op) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_cwd(Bit16u op) {
	if (op & 0x8000) return 0xffff;
	else return 0;
}

static Bit32u DRC_CALL_CONV dynrec_cdq(Bit32u op) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_cdq(Bit32u op) {
	if (op & 0x80000000) return 0xffffffff;
	else return 0;
}


static void DRC_CALL_CONV dynrec_sahf(Bit16u op) DRC_FC;
static void DRC_CALL_CONV dynrec_sahf(Bit16u op) {
	SETFLAGBIT(OF,get_OF());
	lflags.type=t_UNKNOWN;
	CPU_SetFlags(op>>8,FMASK_NORMAL & 0xff);
}

static void DRC_CALL_CONV dynrec_lahf(void) DRC_FC;
static void DRC_CALL_CONV dynrec_lahf(void) {
	FillFlags();
	reg_ah=reg_flags&0xff;
}

static void DRC_CALL_CONV dynrec_cmc(void) DRC_FC;
static void DRC_CALL_CONV dynrec_cmc(void) {
	FillFlags();
	SETFLAGBIT(CF,!(reg_flags & FLAG_CF));
}
static void DRC_CALL_CONV dynrec_clc(void) DRC_FC;
static void DRC_CALL_CONV dynrec_clc(void) {
	FillFlags();
	SETFLAGBIT(CF,false);
}
static void DRC_CALL_CONV dynrec_stc(void) DRC_FC;
static void DRC_CALL_CONV dynrec_stc(void) {
	FillFlags();
	SETFLAGBIT(CF,true);
}
static void DRC_CALL_CONV dynrec_cld(void) DRC_FC;
static void DRC_CALL_CONV dynrec_cld(void) {
	SETFLAGBIT(DF,false);
	cpu.direction=1;
}
static void DRC_CALL_CONV dynrec_std(void) DRC_FC;
static void DRC_CALL_CONV dynrec_std(void) {
	SETFLAGBIT(DF,true);
	cpu.direction=-1;
}


#if defined(__WIIU__)
static INLINE Bit32u strpc_fit(PhysPt addr, Bit32s step, Bit32u sz) {
	const Bit32u off = addr & 0xfff;
	if (off + sz > 0x1000) return 0;
	return (step > 0) ? (0x1000 - off) / sz : off / sz + 1;
}
#endif

static Bit16u DRC_CALL_CONV dynrec_movsb_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_movsb_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writeb(di_base+reg_di,mem_readb(si_base+reg_si));
		reg_si+=add_index;
		reg_di+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_movsb_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_movsb_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	DRC_PF_TRY
#if defined(__WIIU__)
	while (count>0) {
		const PhysPt s=si_base+reg_esi, d=di_base+reg_edi;
		const HostPt hs=get_tlb_read(s), hd=get_tlb_write(d);
		Bit32u n=0;
		if (hs && hd) {
			n=strpc_fit(s,add_index,1);
			const Bit32u nd=strpc_fit(d,add_index,1);
			if (nd<n) n=nd;
			if (n>count) n=count;
		}
		if (n==0) {
			mem_writeb(d,mem_readb(s));
			reg_esi+=add_index;
			reg_edi+=add_index;
			count--;
			continue;
		}
		HostPt ps=hs+s, pd=hd+d;
		for (Bit32u i=0;i<n;i++) { *pd=*ps; ps+=add_index; pd+=add_index; }
		reg_esi+=(Bit32u)add_index*n;
		reg_edi+=(Bit32u)add_index*n;
		count-=n;
	}
#else
	for (;count>0;count--) {
		mem_writeb(di_base+reg_edi,mem_readb(si_base+reg_esi));
		reg_esi+=add_index;
		reg_edi+=add_index;
	}
#endif
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit16u DRC_CALL_CONV dynrec_movsw_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_movsw_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writew(di_base+reg_di,mem_readw(si_base+reg_si));
		reg_si+=add_index;
		reg_di+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_movsw_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_movsw_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writew(di_base+reg_edi,mem_readw(si_base+reg_esi));
		reg_esi+=add_index;
		reg_edi+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit16u DRC_CALL_CONV dynrec_movsd_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_movsd_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writed(di_base+reg_di,mem_readd(si_base+reg_si));
		reg_si+=add_index;
		reg_di+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_movsd_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_movsd_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=2;
	DRC_PF_TRY
#if defined(__WIIU__)
	while (count>0) {
		const PhysPt s=si_base+reg_esi, d=di_base+reg_edi;
		const HostPt hs=get_tlb_read(s), hd=get_tlb_write(d);
		Bit32u n=0;
		if (hs && hd) {
			n=strpc_fit(s,add_index,4);
			const Bit32u nd=strpc_fit(d,add_index,4);
			if (nd<n) n=nd;
			if (n>count) n=count;
		}
		if (n==0) {
			mem_writed(d,mem_readd(s));
			reg_esi+=add_index;
			reg_edi+=add_index;
			count--;
			continue;
		}
		HostPt ps=hs+s, pd=hd+d;
		for (Bit32u i=0;i<n;i++) {
			Bit32u v; memcpy(&v,ps,4); memcpy(pd,&v,4);
			ps+=add_index; pd+=add_index;
		}
		reg_esi+=(Bit32u)add_index*n;
		reg_edi+=(Bit32u)add_index*n;
		count-=n;
	}
#else
	for (;count>0;count--) {
		mem_writed(di_base+reg_edi,mem_readd(si_base+reg_esi));
		reg_esi+=add_index;
		reg_edi+=add_index;
	}
#endif
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}


static Bit16u DRC_CALL_CONV dynrec_lodsb_word(Bit16u count,Bit16s add_index,PhysPt si_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_lodsb_word(Bit16u count,Bit16s add_index,PhysPt si_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	DRC_PF_TRY
	for (;count>0;count--) {
		reg_al=mem_readb(si_base+reg_si);
		reg_si+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_lodsb_dword(Bit32u count,Bit32s add_index,PhysPt si_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_lodsb_dword(Bit32u count,Bit32s add_index,PhysPt si_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	DRC_PF_TRY
	for (;count>0;count--) {
		reg_al=mem_readb(si_base+reg_esi);
		reg_esi+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit16u DRC_CALL_CONV dynrec_lodsw_word(Bit16u count,Bit16s add_index,PhysPt si_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_lodsw_word(Bit16u count,Bit16s add_index,PhysPt si_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;count--) {
		reg_ax=mem_readw(si_base+reg_si);
		reg_si+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_lodsw_dword(Bit32u count,Bit32s add_index,PhysPt si_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_lodsw_dword(Bit32u count,Bit32s add_index,PhysPt si_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;count--) {
		reg_ax=mem_readw(si_base+reg_esi);
		reg_esi+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit16u DRC_CALL_CONV dynrec_lodsd_word(Bit16u count,Bit16s add_index,PhysPt si_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_lodsd_word(Bit16u count,Bit16s add_index,PhysPt si_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;count--) {
		reg_eax=mem_readd(si_base+reg_si);
		reg_si+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_lodsd_dword(Bit32u count,Bit32s add_index,PhysPt si_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_lodsd_dword(Bit32u count,Bit32s add_index,PhysPt si_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;count--) {
		reg_eax=mem_readd(si_base+reg_esi);
		reg_esi+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}


static Bit16u DRC_CALL_CONV dynrec_stosb_word(Bit16u count,Bit16s add_index,PhysPt di_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_stosb_word(Bit16u count,Bit16s add_index,PhysPt di_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writeb(di_base+reg_di,reg_al);
		reg_di+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_stosb_dword(Bit32u count,Bit32s add_index,PhysPt di_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_stosb_dword(Bit32u count,Bit32s add_index,PhysPt di_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writeb(di_base+reg_edi,reg_al);
		reg_edi+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit16u DRC_CALL_CONV dynrec_stosw_word(Bit16u count,Bit16s add_index,PhysPt di_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_stosw_word(Bit16u count,Bit16s add_index,PhysPt di_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writew(di_base+reg_di,reg_ax);
		reg_di+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_stosw_dword(Bit32u count,Bit32s add_index,PhysPt di_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_stosw_dword(Bit32u count,Bit32s add_index,PhysPt di_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writew(di_base+reg_edi,reg_ax);
		reg_edi+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit16u DRC_CALL_CONV dynrec_stosd_word(Bit16u count,Bit16s add_index,PhysPt di_base) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_stosd_word(Bit16u count,Bit16s add_index,PhysPt di_base) {
	Bit16u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=(Bit16u)(count-CPU_Cycles);
		count=(Bit16u)CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;count--) {
		mem_writed(di_base+reg_di,reg_eax);
		reg_di+=add_index;
	}
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}

static Bit32u DRC_CALL_CONV dynrec_stosd_dword(Bit32u count,Bit32s add_index,PhysPt di_base) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_stosd_dword(Bit32u count,Bit32s add_index,PhysPt di_base) {
	Bit32u count_left;
	if (count<(Bitu)CPU_Cycles) {
		count_left=0;
	} else {
		count_left=count-CPU_Cycles;
		count=CPU_Cycles;
		CPU_Cycles=0;
	}
	add_index<<=2;
	DRC_PF_TRY
#if defined(__WIIU__)
	while (count>0) {
		const PhysPt d=di_base+reg_edi;
		const HostPt hd=get_tlb_write(d);
		Bit32u n=0;
		if (hd) {
			n=strpc_fit(d,add_index,4);
			if (n>count) n=count;
		}
		if (n==0) {
			mem_writed(d,reg_eax);
			reg_edi+=add_index;
			count--;
			continue;
		}
		HostPt pd=hd+d;
		const Bit32u val=reg_eax;
		for (Bit32u i=0;i<n;i++) { host_writed(pd,val); pd+=add_index; }
		reg_edi+=(Bit32u)add_index*n;
		count-=n;
	}
#else
	for (;count>0;count--) {
		mem_writed(di_base+reg_edi,reg_eax);
		reg_edi+=add_index;
	}
#endif
	DRC_PF_CATCH_(count+count_left)
	return count_left;
}


static Bit16u DRC_CALL_CONV dynrec_scasb_word(Bit16u count,Bit16s add_index,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_scasb_word(Bit16u count,Bit16s add_index,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit8u val2=0;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val2=mem_readb(di_base+reg_di);
		reg_di+=add_index;
		if (repmode && ((reg_al==val2)!=repz)) break;
	}
	lf_var1b=reg_al;lf_var2b=val2;lf_resb=lf_var1b-lf_var2b;lflags.type=t_CMPb;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit32u DRC_CALL_CONV dynrec_scasb_dword(Bit32u count,Bit32s add_index,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_scasb_dword(Bit32u count,Bit32s add_index,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit8u val2=0;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val2=mem_readb(di_base+reg_edi);
		reg_edi+=add_index;
		if (repmode && ((reg_al==val2)!=repz)) break;
	}
	lf_var1b=reg_al;lf_var2b=val2;lf_resb=lf_var1b-lf_var2b;lflags.type=t_CMPb;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit16u DRC_CALL_CONV dynrec_scasw_word(Bit16u count,Bit16s add_index,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_scasw_word(Bit16u count,Bit16s add_index,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit16u val2=0;
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val2=mem_readw(di_base+reg_di);
		reg_di+=add_index;
		if (repmode && ((reg_ax==val2)!=repz)) break;
	}
	lf_var1w=reg_ax;lf_var2w=val2;lf_resw=lf_var1w-lf_var2w;lflags.type=t_CMPw;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit32u DRC_CALL_CONV dynrec_scasw_dword(Bit32u count,Bit32s add_index,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_scasw_dword(Bit32u count,Bit32s add_index,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit16u val2=0;
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val2=mem_readw(di_base+reg_edi);
		reg_edi+=add_index;
		if (repmode && ((reg_ax==val2)!=repz)) break;
	}
	lf_var1w=reg_ax;lf_var2w=val2;lf_resw=lf_var1w-lf_var2w;lflags.type=t_CMPw;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit16u DRC_CALL_CONV dynrec_scasd_word(Bit16u count,Bit16s add_index,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_scasd_word(Bit16u count,Bit16s add_index,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit32u val2=0;
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val2=mem_readd(di_base+reg_di);
		reg_di+=add_index;
		if (repmode && ((reg_eax==val2)!=repz)) break;
	}
	lf_var1d=reg_eax;lf_var2d=val2;lf_resd=lf_var1d-lf_var2d;lflags.type=t_CMPd;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit32u DRC_CALL_CONV dynrec_scasd_dword(Bit32u count,Bit32s add_index,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_scasd_dword(Bit32u count,Bit32s add_index,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit32u val2=0;
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val2=mem_readd(di_base+reg_edi);
		reg_edi+=add_index;
		if (repmode && ((reg_eax==val2)!=repz)) break;
	}
	lf_var1d=reg_eax;lf_var2d=val2;lf_resd=lf_var1d-lf_var2d;lflags.type=t_CMPd;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit16u DRC_CALL_CONV dynrec_cmpsb_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_cmpsb_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit8u val1=0,val2=0;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val1=mem_readb(si_base+reg_si);
		val2=mem_readb(di_base+reg_di);
		reg_si+=add_index;
		reg_di+=add_index;
		if (repmode && ((val1==val2)!=repz)) break;
	}
	lf_var1b=val1;lf_var2b=val2;lf_resb=lf_var1b-lf_var2b;lflags.type=t_CMPb;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit32u DRC_CALL_CONV dynrec_cmpsb_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_cmpsb_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit8u val1=0,val2=0;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val1=mem_readb(si_base+reg_esi);
		val2=mem_readb(di_base+reg_edi);
		reg_esi+=add_index;
		reg_edi+=add_index;
		if (repmode && ((val1==val2)!=repz)) break;
	}
	lf_var1b=val1;lf_var2b=val2;lf_resb=lf_var1b-lf_var2b;lflags.type=t_CMPb;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit16u DRC_CALL_CONV dynrec_cmpsw_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_cmpsw_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit16u val1=0,val2=0;
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val1=mem_readw(si_base+reg_si);
		val2=mem_readw(di_base+reg_di);
		reg_si+=add_index;
		reg_di+=add_index;
		if (repmode && ((val1==val2)!=repz)) break;
	}
	lf_var1w=val1;lf_var2w=val2;lf_resw=lf_var1w-lf_var2w;lflags.type=t_CMPw;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit32u DRC_CALL_CONV dynrec_cmpsw_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_cmpsw_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit16u val1=0,val2=0;
	add_index<<=1;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val1=mem_readw(si_base+reg_esi);
		val2=mem_readw(di_base+reg_edi);
		reg_esi+=add_index;
		reg_edi+=add_index;
		if (repmode && ((val1==val2)!=repz)) break;
	}
	lf_var1w=val1;lf_var2w=val2;lf_resw=lf_var1w-lf_var2w;lflags.type=t_CMPw;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit16u DRC_CALL_CONV dynrec_cmpsd_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_cmpsd_word(Bit16u count,Bit16s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit32u val1=0,val2=0;
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val1=mem_readd(si_base+reg_si);
		val2=mem_readd(di_base+reg_di);
		reg_si+=add_index;
		reg_di+=add_index;
		if (repmode && ((val1==val2)!=repz)) break;
	}
	lf_var1d=val1;lf_var2d=val2;lf_resd=lf_var1d-lf_var2d;lflags.type=t_CMPd;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit32u DRC_CALL_CONV dynrec_cmpsd_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_cmpsd_dword(Bit32u count,Bit32s add_index,PhysPt si_base,PhysPt di_base,Bitu repmode) {
	Bitu repz=(repmode==REP_Z)?1:0;
	if (!count) return 0;
	Bit32u val1=0,val2=0;
	add_index<<=2;
	DRC_PF_TRY
	for (;count>0;) {
		count--;CPU_Cycles--;
		val1=mem_readd(si_base+reg_esi);
		val2=mem_readd(di_base+reg_edi);
		reg_esi+=add_index;
		reg_edi+=add_index;
		if (repmode && ((val1==val2)!=repz)) break;
	}
	lf_var1d=val1;lf_var2d=val2;lf_resd=lf_var1d-lf_var2d;lflags.type=t_CMPd;
	DRC_PF_CATCH_(count+1)
	return count;
}

static Bit16u DRC_CALL_CONV dynrec_bt_regw(Bit16u val,Bit16u idx) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_bt_regw(Bit16u val,Bit16u idx) {
	FillFlags();
	Bit16u mask=1<<(idx&15);
	SETFLAGBIT(CF,(val & mask));
	return val;
}
static Bit16u DRC_CALL_CONV dynrec_bts_regw(Bit16u val,Bit16u idx) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_bts_regw(Bit16u val,Bit16u idx) {
	FillFlags();
	Bit16u mask=1<<(idx&15);
	SETFLAGBIT(CF,(val & mask));
	return val|mask;
}
static Bit16u DRC_CALL_CONV dynrec_btr_regw(Bit16u val,Bit16u idx) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_btr_regw(Bit16u val,Bit16u idx) {
	FillFlags();
	Bit16u mask=1<<(idx&15);
	SETFLAGBIT(CF,(val & mask));
	return val&~mask;
}
static Bit16u DRC_CALL_CONV dynrec_btc_regw(Bit16u val,Bit16u idx) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_btc_regw(Bit16u val,Bit16u idx) {
	FillFlags();
	Bit16u mask=1<<(idx&15);
	SETFLAGBIT(CF,(val & mask));
	return val^mask;
}
static Bit32u DRC_CALL_CONV dynrec_bt_regd(Bit32u val,Bit32u idx) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_bt_regd(Bit32u val,Bit32u idx) {
	FillFlags();
	Bit32u mask=1u<<(idx&31);
	SETFLAGBIT(CF,(val & mask));
	return val;
}
static Bit32u DRC_CALL_CONV dynrec_bts_regd(Bit32u val,Bit32u idx) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_bts_regd(Bit32u val,Bit32u idx) {
	FillFlags();
	Bit32u mask=1u<<(idx&31);
	SETFLAGBIT(CF,(val & mask));
	return val|mask;
}
static Bit32u DRC_CALL_CONV dynrec_btr_regd(Bit32u val,Bit32u idx) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_btr_regd(Bit32u val,Bit32u idx) {
	FillFlags();
	Bit32u mask=1u<<(idx&31);
	SETFLAGBIT(CF,(val & mask));
	return val&~mask;
}
static Bit32u DRC_CALL_CONV dynrec_btc_regd(Bit32u val,Bit32u idx) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_btc_regd(Bit32u val,Bit32u idx) {
	FillFlags();
	Bit32u mask=1u<<(idx&31);
	SETFLAGBIT(CF,(val & mask));
	return val^mask;
}
static void DRC_CALL_CONV dynrec_bt_memw(PhysPt eaa,Bit32u idx32) DRC_FC;
static void DRC_CALL_CONV dynrec_bt_memw(PhysPt eaa,Bit32u idx32) {
	const Bit16s idx=(Bit16s)idx32;
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit16s)idx>>4)*2;
	Bit16u mask=1<<(idx&15);
	Bit16u old=mem_readw(eaa);
	SETFLAGBIT(CF,(old & mask));
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_bts_memw(PhysPt eaa,Bit32u idx32) DRC_FC;
static void DRC_CALL_CONV dynrec_bts_memw(PhysPt eaa,Bit32u idx32) {
	const Bit16s idx=(Bit16s)idx32;
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit16s)idx>>4)*2;
	Bit16u mask=1<<(idx&15);
	Bit16u old=mem_readw(eaa);
	SETFLAGBIT(CF,(old & mask));
	mem_writew(eaa,old|mask);
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_btr_memw(PhysPt eaa,Bit32u idx32) DRC_FC;
static void DRC_CALL_CONV dynrec_btr_memw(PhysPt eaa,Bit32u idx32) {
	const Bit16s idx=(Bit16s)idx32;
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit16s)idx>>4)*2;
	Bit16u mask=1<<(idx&15);
	Bit16u old=mem_readw(eaa);
	SETFLAGBIT(CF,(old & mask));
	mem_writew(eaa,old&~mask);
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_btc_memw(PhysPt eaa,Bit32u idx32) DRC_FC;
static void DRC_CALL_CONV dynrec_btc_memw(PhysPt eaa,Bit32u idx32) {
	const Bit16s idx=(Bit16s)idx32;
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit16s)idx>>4)*2;
	Bit16u mask=1<<(idx&15);
	Bit16u old=mem_readw(eaa);
	SETFLAGBIT(CF,(old & mask));
	mem_writew(eaa,old^mask);
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_bt_memd(PhysPt eaa,Bit32s idx) DRC_FC;
static void DRC_CALL_CONV dynrec_bt_memd(PhysPt eaa,Bit32s idx) {
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit32s)idx>>5)*4;
	Bit32u mask=1u<<(idx&31);
	Bit32u old=mem_readd(eaa);
	SETFLAGBIT(CF,(old & mask));
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_bts_memd(PhysPt eaa,Bit32s idx) DRC_FC;
static void DRC_CALL_CONV dynrec_bts_memd(PhysPt eaa,Bit32s idx) {
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit32s)idx>>5)*4;
	Bit32u mask=1u<<(idx&31);
	Bit32u old=mem_readd(eaa);
	SETFLAGBIT(CF,(old & mask));
	mem_writed(eaa,old|mask);
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_btr_memd(PhysPt eaa,Bit32s idx) DRC_FC;
static void DRC_CALL_CONV dynrec_btr_memd(PhysPt eaa,Bit32s idx) {
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit32s)idx>>5)*4;
	Bit32u mask=1u<<(idx&31);
	Bit32u old=mem_readd(eaa);
	SETFLAGBIT(CF,(old & mask));
	mem_writed(eaa,old&~mask);
	DRC_PF_CATCH_V
}
static void DRC_CALL_CONV dynrec_btc_memd(PhysPt eaa,Bit32s idx) DRC_FC;
static void DRC_CALL_CONV dynrec_btc_memd(PhysPt eaa,Bit32s idx) {
	FillFlags();
	DRC_PF_TRY
	eaa+=((Bit32s)idx>>5)*4;
	Bit32u mask=1u<<(idx&31);
	Bit32u old=mem_readd(eaa);
	SETFLAGBIT(CF,(old & mask));
	mem_writed(eaa,old^mask);
	DRC_PF_CATCH_V
}

static void DRC_CALL_CONV dynrec_push_word(Bit16u value) DRC_FC;
static void DRC_CALL_CONV dynrec_push_word(Bit16u value) {
	Bit32u new_esp=(reg_esp&cpu.stack.notmask)|((reg_esp-2)&cpu.stack.mask);
	DRC_PF_TRY
	mem_writew(SegPhys(ss) + (new_esp & cpu.stack.mask),value);
	DRC_PF_CATCH_V
	reg_esp=new_esp;
}

static void DRC_CALL_CONV dynrec_push_dword(Bit32u value) DRC_FC;
static void DRC_CALL_CONV dynrec_push_dword(Bit32u value) {
	Bit32u new_esp=(reg_esp&cpu.stack.notmask)|((reg_esp-4)&cpu.stack.mask);
	DRC_PF_TRY
	mem_writed(SegPhys(ss) + (new_esp & cpu.stack.mask) ,value);
	DRC_PF_CATCH_V
	reg_esp=new_esp;
}

static Bit16u DRC_CALL_CONV dynrec_pop_word(void) DRC_FC;
static Bit16u DRC_CALL_CONV dynrec_pop_word(void) {
	Bit16u val;
	DRC_PF_TRY
	val=mem_readw(SegPhys(ss) + (reg_esp & cpu.stack.mask));
	DRC_PF_CATCH_(0)
	reg_esp=(reg_esp&cpu.stack.notmask)|((reg_esp+2)&cpu.stack.mask);
	return val;
}

static Bit32u DRC_CALL_CONV dynrec_pop_dword(void) DRC_FC;
static Bit32u DRC_CALL_CONV dynrec_pop_dword(void) {
	Bit32u val;
	DRC_PF_TRY
	val=mem_readd(SegPhys(ss) + (reg_esp & cpu.stack.mask));
	DRC_PF_CATCH_(0)
	reg_esp=(reg_esp&cpu.stack.notmask)|((reg_esp+4)&cpu.stack.mask);
	return val;
}


#if defined(__WIIU__)
#define DRC_PF_THUNK_TRY   { PFThrowArm _drc_pf_arm; try {
#define DRC_PF_THUNK_CATCH } catch (const GuestPageFaultException&) { return 1; } }

#define DRC_PF_THUNK0(name) \
static Bitu DRC_CALL_CONV drc_##name(void) DRC_FC; \
static Bitu DRC_CALL_CONV drc_##name(void) { \
	DRC_PF_THUNK_TRY name(); DRC_PF_THUNK_CATCH return 0; }
#define DRC_PF_THUNK1(name,t1) \
static Bitu DRC_CALL_CONV drc_##name(t1 a1) DRC_FC; \
static Bitu DRC_CALL_CONV drc_##name(t1 a1) { \
	DRC_PF_THUNK_TRY name(a1); DRC_PF_THUNK_CATCH return 0; }
#define DRC_PF_THUNK2(name,t1,t2) \
static Bitu DRC_CALL_CONV drc_##name(t1 a1,t2 a2) DRC_FC; \
static Bitu DRC_CALL_CONV drc_##name(t1 a1,t2 a2) { \
	DRC_PF_THUNK_TRY name(a1,a2); DRC_PF_THUNK_CATCH return 0; }
#define DRC_PF_THUNK3(name,t1,t2,t3) \
static Bitu DRC_CALL_CONV drc_##name(t1 a1,t2 a2,t3 a3) DRC_FC; \
static Bitu DRC_CALL_CONV drc_##name(t1 a1,t2 a2,t3 a3) { \
	DRC_PF_THUNK_TRY name(a1,a2,a3); DRC_PF_THUNK_CATCH return 0; }
#define DRC_PF_THUNK4(name,t1,t2,t3,t4) \
static Bitu DRC_CALL_CONV drc_##name(t1 a1,t2 a2,t3 a3,t4 a4) DRC_FC; \
static Bitu DRC_CALL_CONV drc_##name(t1 a1,t2 a2,t3 a3,t4 a4) { \
	DRC_PF_THUNK_TRY name(a1,a2,a3,a4); DRC_PF_THUNK_CATCH return 0; }

DRC_PF_THUNK2(CPU_IRET,Bitu,Bitu)
DRC_PF_THUNK3(CPU_Interrupt,Bitu,Bitu,Bitu)
DRC_PF_THUNK4(CPU_CALL,Bitu,Bitu,Bitu,Bitu)
DRC_PF_THUNK4(CPU_JMP,Bitu,Bitu,Bitu,Bitu)
DRC_PF_THUNK3(CPU_RET,Bitu,Bitu,Bitu)
DRC_PF_THUNK3(CPU_ENTER,Bitu,Bitu,Bitu)

static Bitu DRC_CALL_CONV drc_CPU_PopSeg(SegNames seg,Bitu use32) DRC_FC;
static Bitu DRC_CALL_CONV drc_CPU_PopSeg(SegNames seg,Bitu use32) {
	Bitu res;
	DRC_PF_TRY
	res=CPU_PopSeg(seg,use32!=0)?1u:0u;
	DRC_PF_CATCH_(1)
	return res;
}

#define CPU_IRET      drc_CPU_IRET
#define CPU_Interrupt drc_CPU_Interrupt
#define CPU_CALL      drc_CPU_CALL
#define CPU_JMP       drc_CPU_JMP
#define CPU_RET       drc_CPU_RET
#define CPU_ENTER     drc_CPU_ENTER
#define CPU_PopSeg    drc_CPU_PopSeg
#endif


#if defined(__WIIU__)
static bool a206_rebuildable(Bitu ftype) {
	switch (ftype & 0xFF) {
	case t_ADDb: case t_ADDw: case t_ADDd: case t_ORb: case t_ORw: case t_ORd:
	case t_ANDb: case t_ANDw: case t_ANDd: case t_SUBb: case t_SUBw: case t_SUBd:
	case t_XORb: case t_XORw: case t_XORd: case t_CMPb: case t_CMPw: case t_CMPd:
	case t_TESTb: case t_TESTw: case t_TESTd:
	case t_INCb: case t_INCw: case t_INCd: case t_DECb: case t_DECw: case t_DECd:
	case t_NEGb: case t_NEGw: case t_NEGd:
	case t_SHLb: case t_SHLw: case t_SHLd: case t_SHRb: case t_SHRw: case t_SHRd:
	case t_SARb: case t_SARw: case t_SARd: case t_ROLb: case t_ROLw: case t_ROLd:
	case t_RORw: case t_RORd:
		return true;
	default: return false;
	}
}
static void DRC_CALL_CONV dynrec_a206_rebuild(Bit32u * d) {
	Bitu n=d[0];
	for (Bitu i=0; i<n; i++) {
		Bitu ft=d[1+2*i] & 0xFF;
		const Bit32u * cap=(const Bit32u *)((const Bit8u *)&cpu_regs + d[2+2*i]);
		Bit32u a=cap[0], b=cap[1];
		switch (ft) {
		case t_ADDb: dynrec_add_byte((Bit8u)a,(Bit8u)b); break;
		case t_ADDw: dynrec_add_word((Bit16u)a,(Bit16u)b); break;
		case t_ADDd: dynrec_add_dword(a,b); break;
		case t_ORb: dynrec_or_byte((Bit8u)a,(Bit8u)b); break;
		case t_ORw: dynrec_or_word((Bit16u)a,(Bit16u)b); break;
		case t_ORd: dynrec_or_dword(a,b); break;
		case t_ANDb: dynrec_and_byte((Bit8u)a,(Bit8u)b); break;
		case t_ANDw: dynrec_and_word((Bit16u)a,(Bit16u)b); break;
		case t_ANDd: dynrec_and_dword(a,b); break;
		case t_SUBb: dynrec_sub_byte((Bit8u)a,(Bit8u)b); break;
		case t_SUBw: dynrec_sub_word((Bit16u)a,(Bit16u)b); break;
		case t_SUBd: dynrec_sub_dword(a,b); break;
		case t_XORb: dynrec_xor_byte((Bit8u)a,(Bit8u)b); break;
		case t_XORw: dynrec_xor_word((Bit16u)a,(Bit16u)b); break;
		case t_XORd: dynrec_xor_dword(a,b); break;
		case t_CMPb: dynrec_cmp_byte((Bit8u)a,(Bit8u)b); break;
		case t_CMPw: dynrec_cmp_word((Bit16u)a,(Bit16u)b); break;
		case t_CMPd: dynrec_cmp_dword(a,b); break;
		case t_TESTb: dynrec_test_byte((Bit8u)a,(Bit8u)b); break;
		case t_TESTw: dynrec_test_word((Bit16u)a,(Bit16u)b); break;
		case t_TESTd: dynrec_test_dword(a,b); break;
		case t_INCb: dynrec_inc_byte((Bit8u)a); break;
		case t_INCw: dynrec_inc_word((Bit16u)a); break;
		case t_INCd: dynrec_inc_dword(a); break;
		case t_DECb: dynrec_dec_byte((Bit8u)a); break;
		case t_DECw: dynrec_dec_word((Bit16u)a); break;
		case t_DECd: dynrec_dec_dword(a); break;
		case t_NEGb: dynrec_neg_byte((Bit8u)a); break;
		case t_NEGw: dynrec_neg_word((Bit16u)a); break;
		case t_NEGd: dynrec_neg_dword(a); break;
		case t_SHLb: dynrec_shl_byte((Bit8u)a,(Bit8u)b); break;
		case t_SHLw: dynrec_shl_word((Bit16u)a,(Bit8u)b); break;
		case t_SHLd: dynrec_shl_dword(a,(Bit8u)b); break;
		case t_SHRb: dynrec_shr_byte((Bit8u)a,(Bit8u)b); break;
		case t_SHRw: dynrec_shr_word((Bit16u)a,(Bit8u)b); break;
		case t_SHRd: dynrec_shr_dword(a,(Bit8u)b); break;
		case t_SARb: dynrec_sar_byte((Bit8u)a,(Bit8u)b); break;
		case t_SARw: dynrec_sar_word((Bit16u)a,(Bit8u)b); break;
		case t_SARd: dynrec_sar_dword(a,(Bit8u)b); break;
		case t_ROLb: dynrec_rol_byte((Bit8u)a,(Bit8u)b); break;
		case t_ROLw: dynrec_rol_word((Bit16u)a,(Bit8u)b); break;
		case t_ROLd: dynrec_rol_dword(a,(Bit8u)b); break;
		case t_RORw: dynrec_ror_word((Bit16u)a,(Bit8u)b); break;
		case t_RORd: dynrec_ror_dword(a,(Bit8u)b); break;
		default: E_Exit("A206 rebuild: producer type %u has no rebuild (a206_rebuildable out of step)", (unsigned)ft);
		}
	}
}
#endif
