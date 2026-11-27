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
	The functions in this file are called almost exclusively by	decoder.h,
	they translate an (or a set of) instruction(s) into hostspecific code
	and use the lower-level functions from decoder_basic.h and generating
	functions from risc_?.h
	Some complex instructions as well as most instructions that can modify
	the condition flags are translated by generating a call to a C-function
	(see operators.h). Parameter loading and result writeback is done
	according to the instruction.
*/

static bool INLINE gen_cc_can_fuse(BranchTypes btype)
{
	return (btype != BR_O && btype != BR_NO && btype != BR_P && btype != BR_NP);
}

static bool INLINE gen_cc_needs_unsigned(BranchTypes btype)
{
	return (btype == BR_B || btype == BR_NB || btype == BR_BE || btype == BR_NBE);
}

static bool INLINE gen_cc_uses_result_only(BranchTypes btype)
{
	return (btype == BR_Z || btype == BR_NZ || btype == BR_S || btype == BR_NS);
}

static Bit32u gen_create_branch_on_cc(BranchTypes btype)
{
	Bit32u br_pos;
	Bit32u bo, bi;
	switch (btype) {
		case BR_Z:   bo = 12; bi = 2; break;
		case BR_NZ:  bo = 4;  bi = 2; break;
		case BR_B:   bo = 12; bi = 0; break;
		case BR_NB:  bo = 4;  bi = 0; break;
		case BR_BE:  bo = 4;  bi = 1; break;
		case BR_NBE: bo = 12; bi = 1; break;
		case BR_L:   bo = 12; bi = 0; break;
		case BR_NL:  bo = 4;  bi = 0; break;
		case BR_LE:  bo = 4;  bi = 1; break;
		case BR_NLE: bo = 12; bi = 1; break;
		case BR_S:   bo = 12; bi = 0; break;
		case BR_NS:  bo = 4;  bi = 0; break;
		default:     bo = 4;  bi = 2; break;
	}
	IMM_OP(16, bo, bi, 0);
	br_pos = (Bit32u)cache.pos - 4;
	return br_pos;
}

static void gen_cc_emit_compare(BranchTypes btype, Bitu cc_op, Bit8u width)
{
	if (cc_op == (Bitu)DOP_TEST || gen_cc_uses_result_only(btype)) {
		if (width == 1) {
			gen_mov_byte_to_reg_low(FC_RETOP, (void*)&lf_resb);
			EXT_OP(FC_RETOP, FC_RETOP, 0, 954, 0);
		} else {
			gen_mov_word_to_reg(FC_RETOP,
				width == 4 ? (void*)&lflags.res.dword[DW_INDEX]
				           : (void*)&lflags.res.word[W_INDEX],
				width == 4);
			if (width == 2) {
				EXT_OP(FC_RETOP, FC_RETOP, 0, 922, 0);
			}
		}
		IMM_OP(11, 0, FC_RETOP, 0);
	} else if (gen_cc_needs_unsigned(btype)) {
		if (width == 1) {
			gen_mov_byte_to_reg_low(FC_OP1, (void*)&lf_var1b);
			gen_mov_byte_to_reg_low(FC_OP2, (void*)&lf_var2b);
		} else {
			gen_mov_word_to_reg(FC_OP1,
				width == 4 ? (void*)&lflags.var1.dword[DW_INDEX]
				           : (void*)&lflags.var1.word[W_INDEX],
				width == 4);
			gen_mov_word_to_reg(FC_OP2,
				width == 4 ? (void*)&lflags.var2.dword[DW_INDEX]
				           : (void*)&lflags.var2.word[W_INDEX],
				width == 4);
		}
		EXT_OP(0, FC_OP1, FC_OP2, 32, 0);
	} else {
		if (width == 1) {
			gen_mov_byte_to_reg_low(FC_OP1, (void*)&lf_var1b);
			gen_mov_byte_to_reg_low(FC_OP2, (void*)&lf_var2b);
			EXT_OP(FC_OP1, FC_OP1, 0, 954, 0);
			EXT_OP(FC_OP2, FC_OP2, 0, 954, 0);
		} else {
			gen_mov_word_to_reg(FC_OP1,
				width == 4 ? (void*)&lflags.var1.dword[DW_INDEX]
				           : (void*)&lflags.var1.word[W_INDEX],
				width == 4);
			gen_mov_word_to_reg(FC_OP2,
				width == 4 ? (void*)&lflags.var2.dword[DW_INDEX]
				           : (void*)&lflags.var2.word[W_INDEX],
				width == 4);
			if (width == 2) {
				EXT_OP(FC_OP1, FC_OP1, 0, 922, 0);
				EXT_OP(FC_OP2, FC_OP2, 0, 922, 0);
			}
		}
		EXT_OP(0, FC_OP1, FC_OP2, 0, 0);
	}
}

static bool INLINE gen_cc_test_can_fuse(BranchTypes btype)
{
	return (btype == BR_Z || btype == BR_NZ || btype == BR_S || btype == BR_NS
		|| btype == BR_L || btype == BR_NL || btype == BR_LE || btype == BR_NLE);
}

static void INLINE gen_cc_emit_inline_lflags(Bitu cc_op, bool dword)
{
	gen_mov_dword_to_reg_imm(HOST_R11, (Bit32u)&lflags);

	if (dword) {
		IMM_OP(36, FC_OP1, HOST_R11, 0);
		IMM_OP(36, FC_OP2, HOST_R11, 4);
	} else {
		IMM_OP(44, FC_OP1, HOST_R11, 2);
		IMM_OP(44, FC_OP2, HOST_R11, 6);
	}

	if (cc_op == (Bitu)DOP_CMP) {
		EXT_OP(HOST_R0, FC_OP2, FC_OP1, 40, 0);
	} else {
		EXT_OP(FC_OP1, HOST_R0, FC_OP2, 28, 0);
	}

	if (dword) {
		IMM_OP(36, HOST_R0, HOST_R11, 8);
	} else {
		IMM_OP(44, HOST_R0, HOST_R11, 10);
	}

	Bit16u type_val = (Bit16u)(cc_op == (Bitu)DOP_CMP
		? (dword ? t_CMPd : t_CMPw)
		: (dword ? t_TESTd : t_TESTw));
	gen_mov_word_to_reg_imm(HOST_R8, type_val);
	IMM_OP(36, HOST_R8, HOST_R11, 12);
}

static void INLINE gen_cc_emit_compare_from_regs(BranchTypes btype, Bitu cc_op, bool dword)
{
	if (cc_op == (Bitu)DOP_TEST || gen_cc_uses_result_only(btype)) {
		if (!dword) {
			EXT_OP(HOST_R0, HOST_R0, 0, 922, 0);
		}
		IMM_OP(11, 0, HOST_R0, 0);
	} else if (gen_cc_needs_unsigned(btype)) {
		if (!dword) {
			RLW_OP(21, FC_OP1, FC_OP1, 0, 16, 31, 0);
			RLW_OP(21, FC_OP2, FC_OP2, 0, 16, 31, 0);
		}
		EXT_OP(0, FC_OP1, FC_OP2, 32, 0);
	} else {
		if (dword) {
			EXT_OP(0, FC_OP1, FC_OP2, 0, 0);
		} else {
			EXT_OP(FC_OP1, FC_OP1, 0, 922, 0);
			EXT_OP(FC_OP2, FC_OP2, 0, 922, 0);
			EXT_OP(0, FC_OP1, FC_OP2, 0, 0);
		}
	}
}
static void dyn_dop_ebgb(DualOps op) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_byte_canuseword(FC_ADDR,FC_OP1);
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP2,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		dyn_dop_byte_gencall(op);

		if ((op!=DOP_CMP) && (op!=DOP_TEST)) {
			gen_restore_addr_reg();
			dyn_write_byte(FC_ADDR,FC_RETOP);
		}
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP2,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		dyn_dop_byte_gencall(op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_dop_ebgb_mov(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		dyn_write_byte(FC_ADDR,FC_TMP_BA1);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_dop_ebib_mov(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_mov_byte_to_reg_low_imm(FC_TMP_BA1,decode_fetchb());
		dyn_write_byte(FC_ADDR,FC_TMP_BA1);
	} else {
		gen_mov_byte_to_reg_low_imm(FC_TMP_BA1,decode_fetchb());
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_dop_ebgb_xchg(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_byte(FC_ADDR,FC_TMP_BA1);
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA2,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);

		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		gen_restore_addr_reg();
		dyn_write_byte(FC_ADDR,FC_TMP_BA2);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA2,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA2,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_dop_gbeb(DualOps op) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_byte_canuseword(FC_ADDR,FC_OP2);
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		dyn_dop_byte_gencall(op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP2,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
		dyn_dop_byte_gencall(op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
	}
}

static void dyn_dop_gbeb_mov(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_byte(FC_ADDR,FC_TMP_BA1);
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.reg&3,(decode.modrm.reg>>2)&1);
	}
}

static void dyn_dop_evgv(DualOps op) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
		gen_protect_addr_reg();
		MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
		dyn_dop_word_gencall(op,decode.big_op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) {
			gen_restore_addr_reg();
			dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
		}
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
		MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
		dyn_dop_word_gencall(op,decode.big_op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
}

static void dyn_dop_evgv_mov(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
		dyn_write_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
}

static void dyn_dop_eviv_mov(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP1,decode_fetchd());
		else gen_mov_word_to_reg_imm(FC_OP1,decode_fetchw());
		dyn_write_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP1,decode_fetchd());
		else gen_mov_word_to_reg_imm(FC_OP1,decode_fetchw());
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
}

static void dyn_dop_evgv_xchg(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
		MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);

		gen_protect_reg(FC_OP1);
		gen_restore_addr_reg();
		dyn_write_word(FC_ADDR,FC_OP2,decode.big_op);
		gen_restore_reg(FC_OP1);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
		MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP2,decode.modrm.rm,decode.big_op);
	}
}

static void dyn_xchg_ax(Bit8u reg) {
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_EAX,decode.big_op);
	MOV_REG_WORD_TO_HOST_REG(FC_OP2,reg,decode.big_op);
	MOV_REG_WORD_FROM_HOST_REG(FC_OP1,reg,decode.big_op);
	MOV_REG_WORD_FROM_HOST_REG(FC_OP2,DRC_REG_EAX,decode.big_op);
}

static void dyn_dop_gvev(DualOps op) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP2,decode.big_op);
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
		dyn_dop_word_gencall(op,decode.big_op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) {
			gen_restore_addr_reg();
			MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.reg,decode.big_op);
		}
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.rm,decode.big_op);
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
		dyn_dop_word_gencall(op,decode.big_op);
		if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.reg,decode.big_op);
	}
}

static void dyn_dop_gvev_mov(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
	}
}

static void dyn_dop_byte_imm(DualOps op,Bit8u reg,Bit8u idx) {
	MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,reg,idx);
	gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,decode_fetchb());
	dyn_dop_byte_gencall(op);
	if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,reg,idx);
}

static void dyn_dop_byte_imm_mem(DualOps op,Bit8u reg,Bit8u idx) {
	MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,reg,idx);
	Bitu val;
	if (decode_fetchb_imm(val)) {
		gen_mov_byte_to_reg_low_canuseword(FC_OP2,(void*)val);
	} else {
		gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,(Bit8u)val);
	}
	dyn_dop_byte_gencall(op);
	if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,reg,idx);
}

static void dyn_prep_word_imm(Bit8u reg) {
	Bitu val;
	if (decode.big_op) {
		if (decode_fetchd_imm(val)) {
			gen_mov_LE_word_to_reg(FC_OP2,(void*)val,true);
			return;
		}
	} else {
		if (decode_fetchw_imm(val)) {
			gen_mov_LE_word_to_reg(FC_OP2,(void*)val,false);
			return;
		}
	}
	if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,(Bit32u)val);
	else gen_mov_word_to_reg_imm(FC_OP2,(Bit16u)val);
}

static void dyn_dop_word_imm(DualOps op,Bit8u reg) {
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,reg,decode.big_op);
	dyn_prep_word_imm(reg);
	dyn_dop_word_gencall(op,decode.big_op);
	if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,reg,decode.big_op);
}

static void dyn_dop_word_imm_old(DualOps op,Bit8u reg,Bitu imm) {
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,reg,decode.big_op);
	if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,(Bit32u)imm);
	else gen_mov_word_to_reg_imm(FC_OP2,(Bit16u)imm);
	dyn_dop_word_gencall(op,decode.big_op);
	if ((op!=DOP_CMP) && (op!=DOP_TEST)) MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,reg,decode.big_op);
}

static void dyn_mov_byte_imm(Bit8u reg,Bit8u idx,Bit8u imm) {
	gen_mov_byte_to_reg_low_imm(FC_TMP_BA1,imm);
	MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,reg,idx);
}

static void dyn_mov_word_imm(Bit8u reg) {
	Bitu val;
	if (decode.big_op) {
		if (decode_fetchd_imm(val)) {
			gen_mov_LE_word_to_reg(FC_OP1,(void*)val,true);
			MOV_REG_WORD32_FROM_HOST_REG(FC_OP1,reg);
			return;
		}
	} else {
		if (decode_fetchw_imm(val)) {
			gen_mov_LE_word_to_reg(FC_OP1,(void*)val,false);
			MOV_REG_WORD16_FROM_HOST_REG(FC_OP1,reg);
			return;
		}
	}
	if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP1,(Bit32u)val);
	else gen_mov_word_to_reg_imm(FC_OP1,(Bit16u)val);
	MOV_REG_WORD_FROM_HOST_REG(FC_OP1,reg,decode.big_op);
}


static void dyn_sop_word(SingleOps op,Bit8u reg) {
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,reg,decode.big_op);
	dyn_sop_word_gencall(op,decode.big_op);
	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,reg,decode.big_op);
}


static void dyn_xlat(void) {
	MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,DRC_REG_EAX,0);
	if (decode.big_addr) {
		MOV_REG_VAL_TO_HOST_REG(FC_ADDR,DRC_REG_EBX);
	} else {
		MOV_REG_WORD16_TO_HOST_REG(FC_ADDR,DRC_REG_EBX);
	}
	gen_add_regs(FC_ADDR,FC_TMP_BA1);
	if (!decode.big_addr) gen_and_imm(FC_ADDR,0xFFFF);
	ADD_SEG_PHYS_TO_HOST_REG(FC_ADDR,(decode.seg_prefix_used ? decode.seg_prefix : DRC_SEG_DS));
	dyn_read_byte(FC_ADDR,FC_TMP_BA1);
	MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,DRC_REG_EAX,0);
}

static void dyn_mov_byte_al_direct(Bitu imm) {
	MOV_SEG_PHYS_TO_HOST_REG(FC_ADDR,(decode.seg_prefix_used ? decode.seg_prefix : DRC_SEG_DS));
	gen_add_imm(FC_ADDR,imm);
	dyn_read_byte(FC_ADDR,FC_TMP_BA1);
	MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_TMP_BA1,DRC_REG_EAX,0);
}

static void dyn_mov_byte_ax_direct(Bitu imm) {
	MOV_SEG_PHYS_TO_HOST_REG(FC_ADDR,(decode.seg_prefix_used ? decode.seg_prefix : DRC_SEG_DS));
	gen_add_imm(FC_ADDR,imm);
	dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	MOV_REG_WORD_FROM_HOST_REG(FC_OP1,DRC_REG_EAX,decode.big_op);
}

static void dyn_mov_byte_direct_al() {
	MOV_SEG_PHYS_TO_HOST_REG(FC_ADDR,(decode.seg_prefix_used ? decode.seg_prefix : DRC_SEG_DS));
	if (decode.big_addr) {
		Bitu val;
		if (decode_fetchd_imm(val)) {
			gen_add_LE(FC_ADDR,(void*)val);
		} else {
			gen_add_imm(FC_ADDR,(Bit32u)val);
		}
	} else {
		gen_add_imm(FC_ADDR,decode_fetchw());
	}
	MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,DRC_REG_EAX,0);
	dyn_write_byte(FC_ADDR,FC_TMP_BA1);
}

static void dyn_mov_byte_direct_ax(Bitu imm) {
	MOV_SEG_PHYS_TO_HOST_REG(FC_ADDR,(decode.seg_prefix_used ? decode.seg_prefix : DRC_SEG_DS));
	gen_add_imm(FC_ADDR,imm);
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_EAX,decode.big_op);
	dyn_write_word(FC_ADDR,FC_OP1,decode.big_op);
}


static void dyn_movx_ev_gb(bool sign) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_byte(FC_ADDR,FC_TMP_BA1);
		gen_extend_byte(sign,FC_TMP_BA1);
		MOV_REG_WORD_FROM_HOST_REG(FC_TMP_BA1,decode.modrm.reg,decode.big_op);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_TMP_BA1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
		gen_extend_byte(sign,FC_TMP_BA1);
		MOV_REG_WORD_FROM_HOST_REG(FC_TMP_BA1,decode.modrm.reg,decode.big_op);
	}
}

static void dyn_movx_ev_gw(bool sign) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,false);
		gen_extend_word(sign,FC_OP1);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
	} else {
		MOV_REG_WORD16_TO_HOST_REG(FC_OP1,decode.modrm.rm);
		gen_extend_word(sign,FC_OP1);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
	}
}


static void dyn_mov_ev_seg(void) {
	dyn_get_modrm();
	MOV_SEG_VAL_TO_HOST_REG(FC_OP1,decode.modrm.reg);
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_write_word(FC_ADDR,FC_OP1,false);
	} else {
		if (decode.big_op) gen_extend_word(false,FC_OP1);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
}


static void dyn_lea(void) {
	dyn_get_modrm();
	dyn_fill_ea(FC_ADDR,false);
	MOV_REG_WORD_FROM_HOST_REG(FC_ADDR,decode.modrm.reg,decode.big_op);
}


static void gen_inline_push(HostReg reg_val, bool dword) {
	DRC_ACQ_STORE();
	gen_mov_word_to_reg(HOST_R9, DRCD_REG_VAL(DRC_REG_ESP), true);
	gen_mov_word_to_reg(HOST_R10, &cpu.stack.mask, true);
	gen_mov_word_to_reg(HOST_R8, &cpu.stack.notmask, true);
	EXT_OP(HOST_R9, HOST_R8, HOST_R8, 28, 0);
	gen_add_imm(HOST_R9, dword ? (Bit32u)-4 : (Bit32u)-2);
	EXT_OP(HOST_R9, HOST_R9, HOST_R10, 28, 0);
	EXT_OP(HOST_R9, HOST_R9, HOST_R8, 444, 0);
	gen_protect_reg(HOST_R9);
	EXT_OP(HOST_R9, HOST_R10, HOST_R10, 28, 0);
	HostReg push_addr = FC_ADDR;
	gen_mov_word_to_reg(push_addr, DRCD_SEG_PHYS(DRC_SEG_SS), true);
	EXT_OP(push_addr, push_addr, HOST_R10, 266, 0);
	gen_mem_write_inline(push_addr, reg_val, dword ? 4 : 2);
	gen_restore_reg(HOST_R9);
	gen_mov_word_from_reg(HOST_R9, DRCD_REG_VAL(DRC_REG_ESP), true);
}

static void gen_inline_pop(bool dword) {
	gen_mov_word_to_reg(HOST_R9, DRCD_REG_VAL(DRC_REG_ESP), true);
	gen_mov_word_to_reg(HOST_R10, &cpu.stack.mask, true);
	HostReg pop_addr = FC_ADDR;
	EXT_OP(HOST_R9, pop_addr, HOST_R10, 28, 0);
	gen_mov_word_to_reg(HOST_R8, DRCD_SEG_PHYS(DRC_SEG_SS), true);
	EXT_OP(pop_addr, pop_addr, HOST_R8, 266, 0);
	gen_mov_word_to_reg(HOST_R8, &cpu.stack.notmask, true);
	EXT_OP(HOST_R9, HOST_R8, HOST_R8, 28, 0);
	gen_add_imm(HOST_R9, dword ? 4 : 2);
	EXT_OP(HOST_R9, HOST_R9, HOST_R10, 28, 0);
	EXT_OP(HOST_R9, HOST_R9, HOST_R8, 444, 0);
	gen_protect_reg(HOST_R9);
	gen_mem_read_inline(pop_addr, FC_RETOP, dword ? 4 : 2);
	gen_restore_reg(HOST_R9);
	gen_mov_word_from_reg(HOST_R9, DRCD_REG_VAL(DRC_REG_ESP), true);
}

static void dyn_push_seg(Bit8u seg) {
	MOV_SEG_VAL_TO_HOST_REG(FC_OP1,seg);
	if (decode.big_op) {
		gen_extend_word(false,FC_OP1);
		gen_inline_push(FC_OP1, true); return;
	} else {
		gen_inline_push(FC_OP1, false); return;
	}
	dyn_check_exception_committed(DRC_CC_NEXT);
}

static void dyn_pop_seg(Bit8u seg) {
	gen_call_function_II((void *)&CPU_PopSeg,seg,decode.big_op);
	dyn_check_exception(FC_RETOP);
	if (seg == DRC_SEG_DS) decode.ds_local_valid = false;
}

static void dyn_push_reg(Bit8u reg) {
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,reg,decode.big_op);
	gen_inline_push(FC_OP1, decode.big_op); return;
}

static void dyn_pop_reg(Bit8u reg) {
	gen_inline_pop(decode.big_op); MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,reg,decode.big_op); return;
}

static void dyn_push_byte_imm(Bit8s imm) {
	gen_mov_dword_to_reg_imm(FC_OP1,(Bit32u)imm);
	gen_inline_push(FC_OP1, decode.big_op); return;
}

static void dyn_push_word_imm(Bitu imm) {
	if (decode.big_op) {
		gen_mov_dword_to_reg_imm(FC_OP1,imm);
		gen_inline_push(FC_OP1, true); return;
	} else {
		gen_mov_word_to_reg_imm(FC_OP1,(Bit16u)imm);
		gen_inline_push(FC_OP1, false); return;
	}
	dyn_check_exception_committed(DRC_CC_NEXT);
}

static void dyn_pop_ev(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		// save original ESP
		MOV_REG_WORD32_TO_HOST_REG(FC_OP2,DRC_REG_ESP);
		gen_protect_reg(FC_OP2);
		if (decode.big_op) gen_call_function_raw((void*)&dynrec_pop_dword);
		else gen_call_function_raw((void*)&dynrec_pop_word);
		DRC_EMIT_PF_CHECK();
		dyn_fill_ea(FC_ADDR);
		gen_mov_regs(FC_OP2,FC_RETOP);
		gen_mov_regs(FC_OP1,FC_ADDR);
		if (decode.big_op) gen_call_function_raw((void *)&mem_writed_checked_drc, true, true);
		else gen_call_function_raw((void *)&mem_writew_checked_drc, true, true);
		gen_extend_byte(false,FC_RETOP); // bool -> dword
		DRC_PTR_SIZE_IM no_fault = gen_create_branch_on_zero(FC_RETOP, true);
		// restore original ESP
		gen_restore_reg(FC_OP2);
		MOV_REG_WORD32_FROM_HOST_REG(FC_OP2,DRC_REG_ESP);
		dyn_check_exception(FC_RETOP);
		gen_fill_branch(no_fault);
	} else {
		if (decode.big_op) gen_call_function_raw((void*)&dynrec_pop_dword);
		else gen_call_function_raw((void*)&dynrec_pop_word);
		DRC_EMIT_PF_CHECK();
		MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
}


static void dyn_segprefix(Bit8u seg) {
//	if (GCC_UNLIKELY(decode.seg_prefix_used)) IllegalOptionDynrec("dyn_segprefix");
	decode.seg_prefix=seg;
	decode.seg_prefix_used=true;
}

static void dyn_emit_pmode_guarded_segset(Bitu seg) {
	gen_mov_byte_to_reg_low(HOST_R9,(void*)&cpu.pmode);
	DRC_PTR_SIZE_IM br_inline=gen_create_branch_on_zero(HOST_R9,true);
	gen_call_function_IR((void *)&CPU_SetSegGeneral,seg,FC_RETOP,true);
	dyn_check_exception(FC_RETOP);
	Bit8u * br_end=cache.pos;
	cache_addd(0x48000000);
	gen_fill_branch(br_inline);
	gen_mov_word_from_reg(FC_RETOP, &Segs.val[seg], false);
	RLW_OP(21, FC_RETOP, HOST_R9, 4, 12, 27, 0);
	gen_mov_word_from_reg(HOST_R9, &Segs.phys[seg], true);
	*(Bit32u*)br_end = 0x48000000 | (((Bit32u)(cache.pos - br_end)) & 0x03FFFFFC);
}

 static void dyn_mov_seg_ev(void) {
	dyn_get_modrm();
	if (GCC_UNLIKELY(decode.modrm.reg==DRC_SEG_CS)) IllegalOptionDynrec("dyn_mov_seg_ev");
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_RETOP,false);
	} else {
		MOV_REG_WORD16_TO_HOST_REG(FC_RETOP,decode.modrm.rm);
	}
	if (decode.modrm.reg != DRC_SEG_SS) {
		dyn_emit_pmode_guarded_segset(decode.modrm.reg);
	} else {
		gen_call_function_IR((void *)&CPU_SetSegGeneral,decode.modrm.reg,FC_RETOP,true);
		dyn_check_exception(FC_RETOP);
	}
	if (decode.modrm.reg == DRC_SEG_DS) decode.ds_local_valid = false;
}

static void dyn_load_seg_off_ea(Bit8u seg) {
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
		gen_protect_reg(FC_OP1);

		gen_restore_addr_reg();
		gen_add_imm(FC_ADDR,decode.big_op ? 4:2);
		dyn_read_word(FC_ADDR,FC_RETOP,false);

		if (seg != DRC_SEG_SS) {
			dyn_emit_pmode_guarded_segset(seg);
		} else {
			gen_call_function_IR((void *)&CPU_SetSegGeneral,seg,FC_RETOP,true);
			dyn_check_exception(FC_RETOP);
		}
		if (seg == DRC_SEG_DS) decode.ds_local_valid = false;

		gen_restore_reg(FC_OP1);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,decode.modrm.reg,decode.big_op);
	} else {
		IllegalOptionDynrec("dyn_load_seg_off_ea");
	}
}



static void dyn_imul_gvev(Bitu immsize) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}

	switch (immsize) {
		case 0:
			MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
			break;
		case 1:
			if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,(Bit8s)decode_fetchb());
			else  gen_mov_word_to_reg_imm(FC_OP2,(Bit8s)decode_fetchb());
			break;
		case 2:
			if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,(Bit16s)decode_fetchw());
			else gen_mov_word_to_reg_imm(FC_OP2,(Bit16s)decode_fetchw());
			break;
		case 4:
			if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,(Bit32s)decode_fetchd());
			else gen_mov_word_to_reg_imm(FC_OP2,(Bit16u)((Bit32s)decode_fetchd()));
			break;
	}

	if (decode.big_op) gen_call_function_raw((void*)dynrec_dimul_dword, true, true);
	else gen_call_function_raw((void*)dynrec_dimul_word, true, true);

	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.reg,decode.big_op);
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_dshift_ev_gv(bool left,bool immediate) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
	MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
	if (immediate) gen_mov_byte_to_reg_low_imm(FC_OP3,decode_fetchb()&0x1f);
	else {
		MOV_REG_BYTE_TO_HOST_REG_LOW(FC_OP3,DRC_REG_ECX,0);
		gen_and_imm(FC_OP3,0x1f);
	}
	if (decode.big_op) dyn_dpshift_dword_gencall(left);
	else dyn_dpshift_word_gencall(left);

	if (decode.modrm.mod<3) {
		gen_restore_addr_reg();
		dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
	} else {
		MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
}


static void dyn_grp1_eb_ib(void) {
	dyn_get_modrm();
	DualOps op=grp1_table[decode.modrm.reg];
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_byte_canuseword(FC_ADDR,FC_OP1);
		gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,decode_fetchb());
		dyn_dop_byte_gencall(op);

		if ((op!=DOP_CMP) && (op!=DOP_TEST)) {
			gen_restore_addr_reg();
			dyn_write_byte(FC_ADDR,FC_RETOP);
		}
	} else {
		dyn_dop_byte_imm_mem(op,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_grp1_ev_iv(bool withbyte) {
	dyn_get_modrm();
	DualOps op=grp1_table[decode.modrm.reg];
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);

		if (!withbyte) {
			dyn_prep_word_imm(FC_OP2);
		} else {
			Bits imm=(Bit8s)decode_fetchb(); 
			if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,(Bit32u)imm);
			else gen_mov_word_to_reg_imm(FC_OP2,(Bit16u)imm);
		}

		dyn_dop_word_gencall(op,decode.big_op);

		if ((op!=DOP_CMP) && (op!=DOP_TEST)) {
			gen_restore_addr_reg();
			dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
		}
	} else {
		if (!withbyte) {
			dyn_dop_word_imm(op,decode.modrm.rm);
		} else {
			Bits imm=withbyte ? (Bit8s)decode_fetchb() : (decode.big_op ? decode_fetchd(): decode_fetchw()); 
			dyn_dop_word_imm_old(op,decode.modrm.rm,imm);
		}
	}
}


static void dyn_grp2_eb(grp2_types type) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_byte_canuseword(FC_ADDR,FC_OP1);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
	switch (type) {
	case grp2_1:
		gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,1);
		dyn_shift_byte_gencall((ShiftOps)decode.modrm.reg);
		break;
	case grp2_imm: {
		Bit8u imm=decode_fetchb();
		if (imm) {
			gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,imm&0x1f);
			dyn_shift_byte_gencall((ShiftOps)decode.modrm.reg);
		} else return;
		}
		break;
	case grp2_cl:
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP2,DRC_REG_ECX,0);
		gen_and_imm(FC_OP2,0x1f);
		dyn_shift_byte_gencall((ShiftOps)decode.modrm.reg);
		break;
	}
	if (decode.modrm.mod<3) {
		gen_restore_addr_reg();
		dyn_write_byte(FC_ADDR,FC_RETOP);
	} else {
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_grp2_ev(grp2_types type) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
	switch (type) {
	case grp2_1:
		gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,1);
		dyn_shift_word_gencall((ShiftOps)decode.modrm.reg,decode.big_op);
		break;
	case grp2_imm: {
		Bitu val;
		if (decode_fetchb_imm(val)) {
			gen_mov_byte_to_reg_low_canuseword(FC_OP2,(void*)val);
			gen_and_imm(FC_OP2,0x1f);
			dyn_shift_word_gencall((ShiftOps)decode.modrm.reg,decode.big_op);
			decode.cc_fusion_op = CC_FUSION_NONE;
			break;
		}
		Bit8u imm=(Bit8u)val & 0x1f;
		if (imm) {
			gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,imm);
			dyn_shift_word_gencall((ShiftOps)decode.modrm.reg,decode.big_op);
		} else return;
		}
		break;
	case grp2_cl:
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP2,DRC_REG_ECX,0);
		gen_and_imm(FC_OP2,0x1f);
		dyn_shift_word_gencall((ShiftOps)decode.modrm.reg,decode.big_op);
		decode.cc_fusion_op = CC_FUSION_NONE;
		break;
	}
	if (decode.modrm.mod<3) {
		gen_restore_addr_reg();
		dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
	} else {
		MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
}


static void dyn_grp3_eb(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		if ((decode.modrm.reg==2) || (decode.modrm.reg==3)) gen_protect_addr_reg();
		dyn_read_byte_canuseword(FC_ADDR,FC_OP1);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
	switch (decode.modrm.reg) {
	case 0x0:	// test eb,ib
		gen_mov_byte_to_reg_low_imm_canuseword(FC_OP2,decode_fetchb());
		dyn_dop_byte_gencall(DOP_TEST);
		return;
	case 0x2:	// NOT Eb
		dyn_sop_byte_gencall(SOP_NOT);
		break;
	case 0x3:	// NEG Eb
		dyn_sop_byte_gencall(SOP_NEG);
		break;
	case 0x4:	// mul Eb
		gen_regmap_flush();
		gen_call_function_raw((void*)&dynrec_mul_byte, true, true);
		gen_regmap_reload();
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	case 0x5:	// imul Eb
		gen_regmap_flush();
		gen_call_function_raw((void*)&dynrec_imul_byte, true, true);
		gen_regmap_reload();
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	case 0x6:	// div Eb
		gen_regmap_flush();
		gen_call_function_raw((void*)&dynrec_div_byte, true, true);
		gen_regmap_reload();
		dyn_check_exception(FC_RETOP);
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	case 0x7:	// idiv Eb
		gen_regmap_flush();
		gen_call_function_raw((void*)&dynrec_idiv_byte, true, true);
		gen_regmap_reload();
		dyn_check_exception(FC_RETOP);
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	}
	// Save the result if memory op
	if (decode.modrm.mod<3) {
		gen_restore_addr_reg();
		dyn_write_byte(FC_ADDR,FC_RETOP);
	} else {
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_grp3_ev(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		if ((decode.modrm.reg==2) || (decode.modrm.reg==3)) gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
	switch (decode.modrm.reg) {
	case 0x0:	// test ev,iv
		if (decode.big_op) gen_mov_dword_to_reg_imm(FC_OP2,decode_fetchd());
		else gen_mov_word_to_reg_imm(FC_OP2,decode_fetchw());
		dyn_dop_word_gencall(DOP_TEST,decode.big_op);
		return;
	case 0x2:	// NOT Ev
		dyn_sop_word_gencall(SOP_NOT,decode.big_op);
		break;
	case 0x3:	// NEG Eb
		dyn_sop_word_gencall(SOP_NEG,decode.big_op);
		break;
	case 0x4:	// mul Eb
		gen_regmap_flush();
		if (decode.big_op) gen_call_function_raw((void*)&dynrec_mul_dword, true, true);
		else gen_call_function_raw((void*)&dynrec_mul_word, true, true);
		gen_regmap_reload();
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	case 0x5:	// imul Eb
		gen_regmap_flush();
		if (decode.big_op) gen_call_function_raw((void*)&dynrec_imul_dword, true, true);
		else gen_call_function_raw((void*)&dynrec_imul_word, true, true);
		gen_regmap_reload();
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	case 0x6:	// div Eb
		gen_regmap_flush();
		if (decode.big_op) gen_call_function_raw((void*)&dynrec_div_dword, true, true);
		else gen_call_function_raw((void*)&dynrec_div_word, true, true);
		gen_regmap_reload();
		dyn_check_exception(FC_RETOP);
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	case 0x7:	// idiv Eb
		gen_regmap_flush();
		if (decode.big_op) gen_call_function_raw((void*)&dynrec_idiv_dword, true, true);
		else gen_call_function_raw((void*)&dynrec_idiv_word, true, true);
		gen_regmap_reload();
		dyn_check_exception(FC_RETOP);
		decode.cc_fusion_op = CC_FUSION_NONE;
		return;
	}
	// Save the result if memory op
	if (decode.modrm.mod<3) {
		gen_restore_addr_reg();
		dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
	} else {
		MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
}


static bool dyn_grp4_eb(void) {
	dyn_get_modrm();
	switch (decode.modrm.reg) {
	case 0x0://INC Eb
	case 0x1://DEC Eb
		if (decode.modrm.mod<3) {
			dyn_fill_ea(FC_ADDR);
			gen_protect_addr_reg();
			dyn_read_byte_canuseword(FC_ADDR,FC_OP1);
			dyn_sop_byte_gencall(decode.modrm.reg==0 ? SOP_INC : SOP_DEC);
			gen_restore_addr_reg();
			dyn_write_byte(FC_ADDR,FC_RETOP);
		} else {
			MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
			dyn_sop_byte_gencall(decode.modrm.reg==0 ? SOP_INC : SOP_DEC);
			MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
		}
		break;
	case 0x7:		//CALBACK Iw
		gen_mov_direct_dword(&core_dynrec.callback,decode_fetchw());
		dyn_set_eip_end();
		dyn_reduce_cycles();
		dyn_return(BR_CallBack);
		dyn_closeblock();
		return true;
	default:
		IllegalOptionDynrec("dyn_grp4_eb");
		break;
	}
	return false;
}

static Bitu dyn_grp4_ev(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		if ((decode.modrm.reg<2) || (decode.modrm.reg==3) || (decode.modrm.reg==5))  gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
	switch (decode.modrm.reg) {
	case 0x0://INC Ev
	case 0x1://DEC Ev
		dyn_sop_word_gencall(decode.modrm.reg==0 ? SOP_INC : SOP_DEC,decode.big_op);
		if (decode.modrm.mod<3) {
			gen_restore_addr_reg();
			dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
		} else {
			MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
		}
		break;
	case 0x2:	// CALL Ev
		gen_mov_regs(FC_ADDR,FC_OP1);
		gen_protect_reg(FC_ADDR);
		gen_load_eip_lin(FC_OP1,(Bit32u)decode.code);
		gen_inline_push(FC_OP1, decode.big_op);

		gen_restore_reg(FC_ADDR);
		gen_mov_word_from_reg(FC_ADDR,decode.big_op?(void*)(&reg_eip):(void*)(&reg_ip),decode.big_op);
		return 3;
	case 0x4:	// JMP Ev
		gen_mov_word_from_reg(FC_OP1,decode.big_op?(void*)(&reg_eip):(void*)(&reg_ip),decode.big_op);
		return 3;
	case 0x3:	// CALL Ep
	case 0x5:	// JMP Ep
		if (!decode.big_op) gen_extend_word(false,FC_OP1);
		if (decode.modrm.mod<3) gen_restore_addr_reg();
		gen_protect_reg(FC_OP1);
		gen_add_imm(FC_ADDR,decode.big_op?4:2);
		dyn_read_word(FC_ADDR,FC_OP2,decode.big_op);
		gen_extend_word(false,FC_OP2);

		dyn_set_eip_last_end(FC_RETOP);
		gen_restore_reg(FC_OP1,FC_ADDR);
		gen_regmap_flush();
		gen_call_function_IRRR(decode.modrm.reg == 3 ? (void*)(&CPU_CALL) : (void*)(&CPU_JMP),
			decode.big_op,FC_OP2,FC_ADDR,FC_RETOP);
		DRC_EMIT_RETCHECK();
		return 3;
	case 0x6:		// PUSH Ev
		gen_inline_push(FC_OP1, decode.big_op);
		break;
	default:
//		IllegalOptionDynrec("dyn_grp4_ev");
		return 2;
	}
	return 0;
}


static bool dyn_grp6(void) {
	dyn_get_modrm();
	switch (decode.modrm.reg) {
		case 0x00:	// SLDT
		case 0x01:	// STR
			if (decode.modrm.reg==0) gen_call_function_raw((void*)CPU_SLDT, true, true);
			else gen_call_function_raw((void*)CPU_STR, true, true);
			if (decode.modrm.mod<3) {
				dyn_fill_ea(FC_ADDR);
				dyn_write_word(FC_ADDR,FC_RETOP,false);
			} else {
				MOV_REG_WORD16_FROM_HOST_REG(FC_RETOP,decode.modrm.rm);
			}
			break;
		case 0x02:	// LLDT
		case 0x03:	// LTR
		case 0x04:	// VERR
		case 0x05:	// VERW
			if (decode.modrm.mod<3) {
				dyn_fill_ea(FC_ADDR);
				dyn_read_word(FC_ADDR,FC_RETOP,false);
			} else {
				MOV_REG_WORD16_TO_HOST_REG(FC_RETOP,decode.modrm.rm);
			}
			gen_extend_word(false,FC_RETOP);
			switch (decode.modrm.reg) {
				case 0x02:	// LLDT
//					if (cpu.cpl) return CPU_PrepareException(EXCEPTION_GP,0);
					if (cpu.cpl) E_Exit("lldt cpl>0");
					gen_call_function_R((void*)CPU_LLDT,FC_RETOP,true);
					dyn_check_exception(FC_RETOP);
					break;
				case 0x03:	// LTR
//					if (cpu.cpl) return CPU_PrepareException(EXCEPTION_GP,0);
					if (cpu.cpl) E_Exit("ltr cpl>0");
					gen_call_function_R((void*)CPU_LTR,FC_RETOP,true);
					dyn_check_exception(FC_RETOP);
					break;
				case 0x04:	// VERR
					gen_call_function_R((void*)CPU_VERR,FC_RETOP,true);
					decode.cc_fusion_op = CC_FUSION_NONE;
					break;
				case 0x05:	// VERW
					gen_call_function_R((void*)CPU_VERW,FC_RETOP,true);
					decode.cc_fusion_op = CC_FUSION_NONE;
					break;
			}
			break;
		default: IllegalOptionDynrec("dyn_grp6");
	}
	return false;
}

static bool dyn_grp7(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		switch (decode.modrm.reg) {
			case 0x00:	// SGDT
				gen_call_function_raw((void*)CPU_SGDT_limit, true, true);
				dyn_fill_ea(FC_ADDR);
				gen_protect_addr_reg();
				dyn_write_word(FC_ADDR,FC_RETOP,false);
				gen_call_function_raw((void*)CPU_SGDT_base, true, true);
				gen_restore_addr_reg();
				gen_add_imm(FC_ADDR,2);
				dyn_write_word(FC_ADDR,FC_RETOP,true);
				break;
			case 0x01:	// SIDT
				gen_call_function_raw((void*)CPU_SIDT_limit, true, true);
				dyn_fill_ea(FC_ADDR);
				gen_protect_addr_reg();
				dyn_write_word(FC_ADDR,FC_RETOP,false);
				gen_call_function_raw((void*)CPU_SIDT_base, true, true);
				gen_restore_addr_reg();
				gen_add_imm(FC_ADDR,2);
				dyn_write_word(FC_ADDR,FC_RETOP,true);
				break;
			case 0x02:	// LGDT
			case 0x03:	// LIDT
//				if (cpu.pmode && cpu.cpl) EXCEPTION(EXCEPTION_GP);
				if (cpu.pmode && cpu.cpl) IllegalOptionDynrec("lgdt nonpriviledged");
				dyn_fill_ea(FC_ADDR);
				gen_protect_addr_reg();
				dyn_read_word(FC_ADDR,FC_OP1,false);
				gen_extend_word(false,FC_OP1);
				gen_protect_reg(FC_OP1);

				gen_restore_addr_reg();
				gen_add_imm(FC_ADDR,2);
				dyn_read_word(FC_ADDR,FC_OP2,true);
				if (!decode.big_op) gen_and_imm(FC_OP2,0xffffff);

				gen_restore_reg(FC_OP1);
				if (decode.modrm.reg==2) gen_call_function_RR((void*)CPU_LGDT,FC_OP1,FC_OP2,true);
				else gen_call_function_RR((void*)CPU_LIDT,FC_OP1,FC_OP2,true);
				break;
			case 0x04:	// SMSW
				gen_call_function_raw((void*)CPU_SMSW, true, true);
				dyn_fill_ea(FC_ADDR);
				dyn_write_word(FC_ADDR,FC_RETOP,false);
				break;
			case 0x06:	// LMSW
				dyn_fill_ea(FC_ADDR);
				dyn_read_word(FC_ADDR,FC_RETOP,false);
				gen_regmap_flush();
				gen_call_function_R((void*)CPU_LMSW,FC_RETOP,true);
				dyn_check_exception(FC_RETOP);
				dyn_set_eip_end();
				dyn_reduce_cycles();
				dyn_return(BR_Normal,false,true);
				dyn_closeblock();
				return true;
			case 0x07:	// INVLPG
//				if (cpu.pmode && cpu.cpl) EXCEPTION(EXCEPTION_GP);
				if (cpu.pmode && cpu.cpl) IllegalOptionDynrec("invlpg nonpriviledged");
				gen_call_function_raw((void*)PAGING_ClearTLB, true, true);
				break;
			default: IllegalOptionDynrec("dyn_grp7_1");
		}
	} else {
		switch (decode.modrm.reg) {
			case 0x04:	// SMSW
				gen_call_function_raw((void*)CPU_SMSW, true, true);
				MOV_REG_WORD16_FROM_HOST_REG(FC_RETOP,decode.modrm.rm);
				break;
			case 0x06:	// LMSW
				MOV_REG_WORD16_TO_HOST_REG(FC_RETOP,decode.modrm.rm);
				gen_regmap_flush();
				gen_call_function_R((void*)CPU_LMSW,FC_RETOP,true);
				dyn_check_exception(FC_RETOP);
				dyn_set_eip_end();
				dyn_reduce_cycles();
				dyn_return(BR_Normal,false,true);
				dyn_closeblock();
				return true;
			default: IllegalOptionDynrec("dyn_grp7_2");
		}
	}
	return false;
}


/*
static void dyn_larlsl(bool is_lar) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_RETOP,false);
	} else {
		MOV_REG_WORD16_TO_HOST_REG(FC_RETOP,decode.modrm.rm);
	}
	gen_extend_word(false,FC_RETOP);
	if (is_lar) gen_call_function((void*)CPU_LAR,"%R%A",FC_RETOP,(DRC_PTR_SIZE_IM)&core_dynrec.readdata);
	else gen_call_function((void*)CPU_LSL,"%R%A",FC_RETOP,(DRC_PTR_SIZE_IM)&core_dynrec.readdata);
	DRC_PTR_SIZE_IM brnz=gen_create_branch_on_nonzero(FC_RETOP,true);
	gen_mov_word_to_reg(FC_OP2,&core_dynrec.readdata,true);
	MOV_REG_WORD_FROM_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
	gen_fill_branch(brnz);
}
*/

static void dyn_larlsl(bool is_lar) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,false);
	} else {
		MOV_REG_WORD16_TO_HOST_REG(FC_OP1,decode.modrm.rm);
	}
	MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
	gen_call_function_raw((void*)(is_lar ? (void*)dynrec_lar : (void*)dynrec_lsl), true, true);
	DRC_EMIT_PF_CHECK();
	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.reg,decode.big_op);
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_clts(void) {
	gen_call_function_raw((void*)dynrec_clts, true, true);
	dyn_check_exception(FC_RETOP);
}

static void dyn_bswap(Bitu reg) {
	if (decode.big_op) {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,reg,true);
		RLW_OP(21,FC_OP1,FC_OP2,24,0,31,0);
		RLW_OP(20,FC_OP1,FC_OP2,8,8,15,0);
		RLW_OP(20,FC_OP1,FC_OP2,8,24,31,0);
		MOV_REG_WORD_FROM_HOST_REG(FC_OP2,reg,true);
	} else {
		gen_mov_word_to_reg_imm(FC_OP1,0);
		MOV_REG_WORD16_FROM_HOST_REG(FC_OP1,reg);
	}
}

static void dyn_mov_from_crx(void) {
	dyn_get_modrm();
	gen_call_function_IA((void*)CPU_READ_CRX,decode.modrm.reg,(DRC_PTR_SIZE_IM)&core_dynrec.readdata,true);
	dyn_check_exception(FC_RETOP);
	gen_mov_word_to_reg(FC_OP2,&core_dynrec.readdata,true);
	MOV_REG_WORD32_FROM_HOST_REG(FC_OP2,decode.modrm.rm);
}

static void dyn_mov_to_crx(void) {
	dyn_get_modrm();
	MOV_REG_WORD32_TO_HOST_REG(FC_RETOP,decode.modrm.rm);
	gen_regmap_flush();
	gen_call_function_IR((void*)CPU_WRITE_CRX,decode.modrm.reg,FC_RETOP,true);
	dyn_check_exception(FC_RETOP);
	dyn_set_eip_end();
	dyn_reduce_cycles();
	dyn_return(BR_Normal,false,true);
	dyn_closeblock();
}

static void dyn_mov_from_drx(void) {
	dyn_get_modrm();
	gen_call_function_IA((void*)CPU_READ_DRX,decode.modrm.reg,(DRC_PTR_SIZE_IM)&core_dynrec.readdata,true);
	dyn_check_exception(FC_RETOP);
	gen_mov_word_to_reg(FC_OP2,&core_dynrec.readdata,true);
	MOV_REG_WORD32_FROM_HOST_REG(FC_OP2,decode.modrm.rm);
}

static void dyn_mov_to_drx(void) {
	dyn_get_modrm();
	MOV_REG_WORD32_TO_HOST_REG(FC_RETOP,decode.modrm.rm);
	gen_regmap_flush();
	gen_call_function_IR((void*)CPU_WRITE_DRX,decode.modrm.reg,FC_RETOP,true);
	dyn_check_exception(FC_RETOP);
	dyn_set_eip_end();
	dyn_reduce_cycles();
	dyn_return(BR_Normal,false,true);
	dyn_closeblock();
}

static void dyn_bitop_evgv(Bitu op) {
	static void * const bt_memw[4]={(void*)&dynrec_bt_memw,(void*)&dynrec_bts_memw,(void*)&dynrec_btr_memw,(void*)&dynrec_btc_memw};
	static void * const bt_memd[4]={(void*)&dynrec_bt_memd,(void*)&dynrec_bts_memd,(void*)&dynrec_btr_memd,(void*)&dynrec_btc_memd};
	static void * const bt_regw[4]={(void*)&dynrec_bt_regw,(void*)&dynrec_bts_regw,(void*)&dynrec_btr_regw,(void*)&dynrec_btc_regw};
	static void * const bt_regd[4]={(void*)&dynrec_bt_regd,(void*)&dynrec_bts_regd,(void*)&dynrec_btr_regd,(void*)&dynrec_btc_regd};
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		gen_load_param_reg((Bitu)FC_ADDR,0);
		MOV_REG_WORD_TO_HOST_REG(RegParams[1],decode.modrm.reg,decode.big_op);
		gen_call_function_setup(decode.big_op?bt_memd[op]:bt_memw[op],2,true,true);
		dyn_check_exception_committed(DRC_CC_NEXT);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
		MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
		gen_call_function_raw(decode.big_op?bt_regd[op]:bt_regw[op],true,true);
		MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_grp8_evib(void) {
	static void * const bt_regw[4]={(void*)&dynrec_bt_regw,(void*)&dynrec_bts_regw,(void*)&dynrec_btr_regw,(void*)&dynrec_btc_regw};
	static void * const bt_regd[4]={(void*)&dynrec_bt_regd,(void*)&dynrec_bts_regd,(void*)&dynrec_btr_regd,(void*)&dynrec_btc_regd};
	Bitu op=decode.modrm.reg-4;
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		Bit8u imm=decode_fetchb();
		gen_protect_addr_reg();
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
		gen_mov_dword_to_reg_imm(FC_OP2,(Bitu)imm);
		gen_call_function_raw(decode.big_op?bt_regd[op]:bt_regw[op],true,true);
		gen_restore_addr_reg();
		if (op) dyn_write_word(FC_ADDR,FC_RETOP,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
		gen_mov_dword_to_reg_imm(FC_OP2,(Bitu)decode_fetchb());
		gen_call_function_raw(decode.big_op?bt_regd[op]:bt_regw[op],true,true);
		MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.rm,decode.big_op);
	}
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_cbw(void) {
	if (decode.big_op) {
		MOV_REG_WORD16_TO_HOST_REG(FC_OP1,DRC_REG_EAX);
		gen_call_function_raw((void *)&dynrec_cwde, true, true);
		MOV_REG_WORD32_FROM_HOST_REG(FC_RETOP,DRC_REG_EAX);
	} else {
		MOV_REG_BYTE_TO_HOST_REG_LOW_CANUSEWORD(FC_OP1,DRC_REG_EAX,0);
		gen_call_function_raw((void *)&dynrec_cbw, true, true);
		MOV_REG_WORD16_FROM_HOST_REG(FC_RETOP,DRC_REG_EAX);
	}
}

static void dyn_cwd(void) {
	MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_EAX,decode.big_op);
	if (decode.big_op) {
		gen_call_function_raw((void *)&dynrec_cdq, true, true);
		MOV_REG_WORD32_FROM_HOST_REG(FC_RETOP,DRC_REG_EDX);
	} else {
		gen_call_function_raw((void *)&dynrec_cwd, true, true);
		MOV_REG_WORD16_FROM_HOST_REG(FC_RETOP,DRC_REG_EDX);
	}
}

static void dyn_sahf(void) {
	AcquireFlags(FMASK_TEST);
	MOV_REG_WORD16_TO_HOST_REG(FC_OP1,DRC_REG_EAX);
	gen_call_function_raw((void *)&dynrec_sahf, true, true);
	InvalidateFlags();
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_lahf(void) {
	AcquireFlags(FMASK_TEST);
	gen_regmap_flush();
	gen_call_function_raw((void *)&dynrec_lahf, true, true);
	gen_regmap_reload();
}


static void dyn_exit_link(Bits eip_change) {
	Bitu eip_base = decode.code - decode.code_start;
	bool backedge =
		   decode.loop_head_pos != NULL
		&& (Bit32s)(eip_base) + (Bit32s)eip_change == 0
		&& eip_change < 0
		&& eip_base > 0
		&& !decode.page.invmap
		&& (decode.code >> 12) == decode.page.first
		&& used_save_info_dynrec < 480;

	if (backedge) {
		Bitu iter_cycles = decode.cycles - decode.loop_head_cycles;
		if (!iter_cycles) iter_cycles = 1;
		gen_sub_direct_word(&CPU_Cycles, iter_cycles, true);
		gen_mov_word_to_reg(FC_RETOP, &CPU_Cycles, true);

		save_info_dynrec[used_save_info_dynrec].branch_pos =
			gen_create_branch_long_leqzero(FC_RETOP);
		save_info_dynrec[used_save_info_dynrec].eip_change = 0;
		save_info_dynrec[used_save_info_dynrec].type = string_break;
		used_save_info_dynrec++;

		gen_branch_to((Bit32u)decode.loop_head_pos);

		decode.cycles = 0;
		decode.cc_fusion_op = CC_FUSION_NONE;
		decode.cc_fusion_call_pos = NULL;
#ifdef DRC_FLAGS_INVALIDATION
		mf_functions_num = 0;
#endif
		decode.backedge_taken = true;
		return;
	}

	if (eip_change > 0
		&& !decode.page.invmap
		&& (decode.code >> 12) == decode.page.first
		&& ((decode.code + eip_change) >> 12) == decode.page.first
		&& (cache.pos - decode.block->cache.start) < CACHE_MAXSIZE - 1024
		&& used_save_info_dynrec < 480) {
		for (Bits gap = 0; gap < eip_change; gap++) {
			decode_increase_wmapmask(1);
			decode.page.index++;
		}
		decode.code += eip_change;
		decode.cc_fusion_op = CC_FUSION_NONE;
		decode.jmp_followed = true;
		return;
	}

	decode.block->link[0].lin=(Bit32u)(decode.code+eip_change);
	decode.block->link[0].m16=!decode.big_op;
	dyn_reduce_cycles();
	gen_direct_link(decode.block, 0);
	dyn_closeblock();
}


static void dyn_branched_exit(BranchTypes btype,Bit32s eip_add) {
	Bitu eip_base=decode.code-decode.code_start;

	bool backedge =
		   decode.loop_head_pos != NULL
		&& (Bit32s)(eip_base) + eip_add == 0
		&& eip_add < 0
		&& !decode.page.invmap
		&& (decode.code >> 12) == decode.page.first
		&& used_save_info_dynrec < 480;

	if (backedge) {
		DRC_PTR_SIZE_IM not_taken = 0;
		dyn_branchflag_to_reg(btype);
		not_taken = gen_create_branch_on_zero(FC_RETOP, true);

		Bitu iter_cycles = decode.cycles - decode.loop_head_cycles;
		if (!iter_cycles) iter_cycles = 1;
		gen_sub_direct_word(&CPU_Cycles, iter_cycles, true);
		gen_mov_word_to_reg(FC_RETOP, &CPU_Cycles, true);

		save_info_dynrec[used_save_info_dynrec].branch_pos =
			gen_create_branch_long_leqzero(FC_RETOP);
		save_info_dynrec[used_save_info_dynrec].eip_change = 0;
		save_info_dynrec[used_save_info_dynrec].type = string_break;
		used_save_info_dynrec++;

		gen_branch_to((Bit32u)decode.loop_head_pos);

		gen_fill_branch(not_taken);

		decode.cycles = 0;
		decode.cc_fusion_op = CC_FUSION_NONE;
		decode.cc_fusion_call_pos = NULL;
#ifdef DRC_FLAGS_INVALIDATION
		mf_functions_num = 0;
#endif
		decode.backedge_taken = true;
		return;
	}

	dyn_reduce_cycles();

	if (decode.cc_fusion_op != CC_FUSION_NONE &&
	    (decode.cc_fusion_op == (Bitu)DOP_CMP || decode.cc_fusion_op == (Bitu)DOP_TEST) &&
	    decode.cc_fusion_width != 1 &&
	    decode.cc_fusion_cycle + 1 == decode.cycles &&
	    gen_cc_can_fuse(btype) &&
	    (decode.cc_fusion_op != (Bitu)DOP_TEST || gen_cc_test_can_fuse(btype))) {
		Bitu nop_type = decode.cc_fusion_width == 4
			? (decode.cc_fusion_op == (Bitu)DOP_CMP ? t_CMPd : t_TESTd)
			: (decode.cc_fusion_op == (Bitu)DOP_CMP ? t_CMPw : t_TESTw);
		gen_fill_function_ptr(decode.cc_fusion_call_pos, NULL,
			nop_type | (mf_functions[0].ftype & 0x300));
#ifdef DRC_FLAGS_INVALIDATION
		mf_functions_num = 0;
#endif
		gen_cc_emit_inline_lflags(decode.cc_fusion_op, decode.cc_fusion_width == 4);
		gen_cc_emit_compare_from_regs(btype, decode.cc_fusion_op, decode.cc_fusion_width == 4);
		DRC_PTR_SIZE_IM data = gen_create_branch_on_cc(btype);

		decode.block->link[0].lin=(Bit32u)decode.code;
		decode.block->link[0].m16=!decode.big_op;
		gen_direct_link(decode.block, 0);
		gen_fill_branch(data);

		decode.block->link[1].lin=(Bit32u)(decode.code+eip_add);
		decode.block->link[1].m16=!decode.big_op;
		gen_direct_link(decode.block, 1);
		dyn_closeblock();
		return;
	}

	if (decode.cc_fusion_op != CC_FUSION_NONE && gen_cc_can_fuse(btype)) {
		bool is_cmp  = (decode.cc_fusion_op == (Bitu)DOP_CMP);
		bool is_test = (decode.cc_fusion_op == (Bitu)DOP_TEST);
		bool is_sub  = (decode.cc_fusion_op == (Bitu)DOP_SUB);
		bool lf_ok = false;
		Bitu lf_emit_op = DOP_CMP;

		if (is_cmp) {
			lf_ok = true;
		} else if (is_test) {
			lf_ok = gen_cc_test_can_fuse(btype);
			lf_emit_op = DOP_TEST;
		} else if (is_sub || gen_cc_uses_result_only(btype)) {
			lf_ok = true;
		}

		if (lf_ok) {
#ifdef DRC_FLAGS_INVALIDATION
			mf_functions_num = 0;
#endif
			gen_cc_emit_compare(btype, lf_emit_op, decode.cc_fusion_width);
			DRC_PTR_SIZE_IM data = gen_create_branch_on_cc(btype);

			decode.block->link[0].lin=(Bit32u)decode.code;
			decode.block->link[0].m16=!decode.big_op;
			gen_direct_link(decode.block, 0);
			gen_fill_branch(data);

			decode.block->link[1].lin=(Bit32u)(decode.code+eip_add);
			decode.block->link[1].m16=!decode.big_op;
			gen_direct_link(decode.block, 1);
			dyn_closeblock();
			return;
		}
	}

	dyn_branchflag_to_reg(btype);
	DRC_PTR_SIZE_IM data=gen_create_branch_on_nonzero(FC_RETOP,true);

 	// Branch not taken
	decode.block->link[0].lin=(Bit32u)decode.code;
	decode.block->link[0].m16=!decode.big_op;
 	gen_direct_link(decode.block, 0);
 	gen_fill_branch(data);

 	// Branch taken
	decode.block->link[1].lin=(Bit32u)(decode.code+eip_add);
	decode.block->link[1].m16=!decode.big_op;
 	gen_direct_link(decode.block, 1);
 	dyn_closeblock();
}

static void dyn_set_byte_on_condition(BranchTypes btype) {
	dyn_get_modrm();
	dyn_branchflag_to_reg(btype);
	gen_and_imm(FC_RETOP,1);
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_write_byte(FC_ADDR,FC_RETOP);
	} else {
		MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,decode.modrm.rm&3,(decode.modrm.rm>>2)&1);
	}
}

static void dyn_bsf_word(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
	MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
	if (decode.big_op) gen_call_function_raw((void*)dynrec_bsf_dword, true, true);
	else gen_call_function_raw((void*)dynrec_bsf_word, true, true);
	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.reg,decode.big_op);
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_bsr_word(void) {
	dyn_get_modrm();
	if (decode.modrm.mod<3) {
		dyn_fill_ea(FC_ADDR);
		dyn_read_word(FC_ADDR,FC_OP1,decode.big_op);
	} else {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,decode.modrm.rm,decode.big_op);
	}
	MOV_REG_WORD_TO_HOST_REG(FC_OP2,decode.modrm.reg,decode.big_op);
	if (decode.big_op) gen_call_function_raw((void*)dynrec_bsr_dword, true, true);
	else gen_call_function_raw((void*)dynrec_bsr_word, true, true);
	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,decode.modrm.reg,decode.big_op);
	decode.cc_fusion_op = CC_FUSION_NONE;
}

static void dyn_loop(LoopTypes type) {
	Bits eip_add=(Bit8s)decode_fetchb();
	Bitu eip_base=decode.code-decode.code_start;

	if (type == LOOP_NONE
		&& decode.loop_head_pos != NULL
		&& (Bit32s)(eip_base) + eip_add == 0
		&& eip_add < 0
		&& !decode.page.invmap
		&& (decode.code >> 12) == decode.page.first
		&& used_save_info_dynrec < 480) {
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
		gen_add_imm(FC_OP1,(Bit32u)(-1));
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
		DRC_PTR_SIZE_IM branch_exit=gen_create_branch_on_zero(FC_OP1,decode.big_addr);

		Bitu iter_cycles = decode.cycles - decode.loop_head_cycles;
		if (!iter_cycles) iter_cycles = 1;
		gen_sub_direct_word(&CPU_Cycles, iter_cycles, true);
		gen_mov_word_to_reg(FC_RETOP, &CPU_Cycles, true);

		save_info_dynrec[used_save_info_dynrec].branch_pos =
			gen_create_branch_long_leqzero(FC_RETOP);
		save_info_dynrec[used_save_info_dynrec].eip_change = 0;
		save_info_dynrec[used_save_info_dynrec].type = string_break;
		used_save_info_dynrec++;

		gen_branch_to((Bit32u)decode.loop_head_pos);

		gen_fill_branch(branch_exit);
		decode.cycles = 0;
		decode.cc_fusion_op = CC_FUSION_NONE;
		decode.cc_fusion_call_pos = NULL;
#ifdef DRC_FLAGS_INVALIDATION
		mf_functions_num = 0;
#endif
		decode.backedge_taken = true;
		return;
	}

	dyn_reduce_cycles();
	DRC_PTR_SIZE_IM branch1=0;
	DRC_PTR_SIZE_IM branch2=0;
	switch (type) {
	case LOOP_E:
		dyn_branchflag_to_reg(BR_NZ);
		branch1=gen_create_branch_on_nonzero(FC_RETOP,true);
		break;
	case LOOP_NE:
		dyn_branchflag_to_reg(BR_Z);
		branch1=gen_create_branch_on_nonzero(FC_RETOP,true);
		break;
	}
	switch (type) {
	case LOOP_E:
	case LOOP_NE:
	case LOOP_NONE:
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
		gen_add_imm(FC_OP1,(Bit32u)(-1));
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
		branch2=gen_create_branch_on_zero(FC_OP1,decode.big_addr);
		break;
	case LOOP_JCXZ:
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
		branch2=gen_create_branch_on_nonzero(FC_OP1,decode.big_addr);
		break;
	}
	decode.block->link[0].lin=(Bit32u)(decode.code+eip_add);
	decode.block->link[0].m16=0;
	gen_direct_link(decode.block, 0);
	if (branch1) {
		gen_fill_branch(branch1);
		MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
		gen_add_imm(FC_OP1,(Bit32u)(-1));
		MOV_REG_WORD_FROM_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
	}
	// Branch taken
	gen_fill_branch(branch2);
	decode.block->link[1].lin=(Bit32u)decode.code;
	decode.block->link[1].m16=!decode.big_op;
	gen_direct_link(decode.block, 1);
	dyn_closeblock();
}


static void dyn_ret_near(Bitu bytes) {
	dyn_reduce_cycles();

	gen_inline_pop(decode.big_op);

	if (bytes) {
		gen_add_direct_word(&reg_esp,bytes,true);
	}
	gen_jmp_cache_probe(FC_RETOP,decode.big_op);
	dyn_return(BR_Normal);
	dyn_closeblock();
}

static void dyn_call_near_imm(void) {
	Bits imm;
	if (decode.big_op) imm=(Bit32s)decode_fetchd();
	else imm=(Bit16s)decode_fetchw();
	dyn_set_eip_end(FC_OP1);
	gen_inline_push(FC_OP1, decode.big_op);

	decode.block->link[0].lin=(Bit32u)(decode.code+imm);
	decode.block->link[0].m16=!decode.big_op;

	dyn_reduce_cycles();
	gen_direct_link(decode.block, 0);
	dyn_closeblock();
}

static void dyn_ret_far(Bitu bytes) {
	dyn_reduce_cycles();
	dyn_set_eip_last_end(FC_RETOP);
	gen_regmap_flush();
	gen_call_function_IIR((void*)&CPU_RET,decode.big_op,bytes,FC_RETOP);
	DRC_EMIT_RETCHECK();
	dyn_return(BR_Normal,false,true);
	dyn_closeblock();
}

static void dyn_call_far_imm(void) {
	Bitu sel,off;
	off=decode.big_op ? decode_fetchd() : decode_fetchw();
	sel=decode_fetchw();
	dyn_reduce_cycles();
	dyn_set_eip_last_end(FC_RETOP);
	gen_regmap_flush();
	gen_call_function_IIIR((void*)&CPU_CALL,decode.big_op,sel,off,FC_RETOP);
	DRC_EMIT_RETCHECK();
	dyn_return(BR_Normal,false,true);
	dyn_closeblock();
}

static void dyn_jmp_far_imm(void) {
	Bitu sel,off;
	off=decode.big_op ? decode_fetchd() : decode_fetchw();
	sel=decode_fetchw();
	dyn_reduce_cycles();
	dyn_set_eip_last_end(FC_RETOP);
	gen_regmap_flush();
	gen_call_function_IIIR((void*)&CPU_JMP,decode.big_op,sel,off,FC_RETOP);
	DRC_EMIT_RETCHECK();
	dyn_return(BR_Normal,false,true);
	dyn_closeblock();
}

static void dyn_iret(void) {
	dyn_reduce_cycles();
	dyn_set_eip_last_end(FC_RETOP);
	gen_regmap_flush();
	gen_call_function_IR((void*)&CPU_IRET,decode.big_op,FC_RETOP);
	DRC_EMIT_RETCHECK();
	dyn_return(BR_Iret,false,true);
	dyn_closeblock();
}

static void dyn_interrupt(Bit8u num) {
	dyn_reduce_cycles();
	dyn_set_eip_last_end(FC_RETOP);
	gen_regmap_flush();
	gen_call_function_IIR((void*)&CPU_Interrupt,num,CPU_INT_SOFTWARE,FC_RETOP);
	DRC_EMIT_RETCHECK();
	dyn_return(BR_Normal,false,true);
	dyn_closeblock();
}



static void dyn_string(StringOps op) {
	DRC_ACQ_STORE();
	gen_regmap_flush();
	if (decode.rep) MOV_REG_WORD_TO_HOST_REG(FC_OP1,DRC_REG_ECX,decode.big_addr);
	else gen_mov_dword_to_reg_imm(FC_OP1,1);
	gen_mov_word_to_reg(FC_OP2,&cpu.direction,true);
	Bit8u di_base_addr=decode.seg_prefix_used ? decode.seg_prefix : DRC_SEG_DS;
	switch (op) {
		case STR_MOVSB:
			if (decode.big_addr) gen_call_function_mm((void*)&dynrec_movsb_dword,(Bitu)DRCD_SEG_PHYS(di_base_addr),(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			else gen_call_function_mm((void*)&dynrec_movsb_word,(Bitu)DRCD_SEG_PHYS(di_base_addr),(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			break;
		case STR_MOVSW:
			if (decode.big_addr) gen_call_function_mm((void*)&dynrec_movsw_dword,(Bitu)DRCD_SEG_PHYS(di_base_addr),(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			else gen_call_function_mm((void*)&dynrec_movsw_word,(Bitu)DRCD_SEG_PHYS(di_base_addr),(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			break;
		case STR_MOVSD:
			if (decode.big_addr) gen_call_function_mm((void*)&dynrec_movsd_dword,(Bitu)DRCD_SEG_PHYS(di_base_addr),(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			else gen_call_function_mm((void*)&dynrec_movsd_word,(Bitu)DRCD_SEG_PHYS(di_base_addr),(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			break;

		case STR_LODSB:
			if (decode.big_addr) gen_call_function_m((void*)&dynrec_lodsb_dword,(Bitu)DRCD_SEG_PHYS(di_base_addr),true);
			else gen_call_function_m((void*)&dynrec_lodsb_word,(Bitu)DRCD_SEG_PHYS(di_base_addr),true);
			break;
		case STR_LODSW:
			if (decode.big_addr) gen_call_function_m((void*)&dynrec_lodsw_dword,(Bitu)DRCD_SEG_PHYS(di_base_addr),true);
			else gen_call_function_m((void*)&dynrec_lodsw_word,(Bitu)DRCD_SEG_PHYS(di_base_addr),true);
			break;
		case STR_LODSD:
			if (decode.big_addr) gen_call_function_m((void*)&dynrec_lodsd_dword,(Bitu)DRCD_SEG_PHYS(di_base_addr),true);
			else gen_call_function_m((void*)&dynrec_lodsd_word,(Bitu)DRCD_SEG_PHYS(di_base_addr),true);
			break;

		case STR_STOSB:
			if (decode.big_addr) gen_call_function_m((void*)&dynrec_stosb_dword,(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			else gen_call_function_m((void*)&dynrec_stosb_word,(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			break;
		case STR_STOSW:
			if (decode.big_addr) gen_call_function_m((void*)&dynrec_stosw_dword,(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			else gen_call_function_m((void*)&dynrec_stosw_word,(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			break;
		case STR_STOSD:
			if (decode.big_addr) gen_call_function_m((void*)&dynrec_stosd_dword,(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			else gen_call_function_m((void*)&dynrec_stosd_word,(Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),true);
			break;

		case STR_SCASB:
			gen_load_param_imm((Bitu)decode.rep,3);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),2);
			if (decode.big_addr) gen_call_function_setup((void*)&dynrec_scasb_dword,4,true,true);
			else gen_call_function_setup((void*)&dynrec_scasb_word,4,true,true);
			break;
		case STR_SCASW:
			gen_load_param_imm((Bitu)decode.rep,3);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),2);
			if (decode.big_addr) gen_call_function_setup((void*)&dynrec_scasw_dword,4,true,true);
			else gen_call_function_setup((void*)&dynrec_scasw_word,4,true,true);
			break;
		case STR_SCASD:
			gen_load_param_imm((Bitu)decode.rep,3);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),2);
			if (decode.big_addr) gen_call_function_setup((void*)&dynrec_scasd_dword,4,true,true);
			else gen_call_function_setup((void*)&dynrec_scasd_word,4,true,true);
			break;
		case STR_CMPSB:
			gen_load_param_imm((Bitu)decode.rep,4);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),3);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(di_base_addr),2);
			if (decode.big_addr) gen_call_function_setup((void*)&dynrec_cmpsb_dword,5,true,true);
			else gen_call_function_setup((void*)&dynrec_cmpsb_word,5,true,true);
			break;
		case STR_CMPSW:
			gen_load_param_imm((Bitu)decode.rep,4);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),3);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(di_base_addr),2);
			if (decode.big_addr) gen_call_function_setup((void*)&dynrec_cmpsw_dword,5,true,true);
			else gen_call_function_setup((void*)&dynrec_cmpsw_word,5,true,true);
			break;
		case STR_CMPSD:
			gen_load_param_imm((Bitu)decode.rep,4);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(DRC_SEG_ES),3);
			gen_load_param_mem((Bitu)DRCD_SEG_PHYS(di_base_addr),2);
			if (decode.big_addr) gen_call_function_setup((void*)&dynrec_cmpsd_dword,5,true,true);
			else gen_call_function_setup((void*)&dynrec_cmpsd_word,5,true,true);
			break;
		default: IllegalOptionDynrec("dyn_string");
	}
	gen_regmap_reload();
	if (decode.rep) MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,DRC_REG_ECX,decode.big_addr);
	gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
	if (decode.rep) {
		dyn_check_exception(FC_OP2);
	} else {
		Bit32u no_exc=gen_create_branch_on_zero(FC_OP2,true);
		gen_add_imm(FC_OP2,(Bit32u)(0-(Bit32u)SMC_CURRENT_BLOCK));
		Bit32u not_smc=gen_create_branch_on_nonzero(FC_OP2,true);
		gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
		dyn_check_exception(FC_OP2);
		Bitu next=(Bitu)(decode.code-decode.code_start);
		if (!cpu.code.big) next&=0xffff;
		save_info_dynrec[used_save_info_dynrec-1].eip_change=next;
		gen_fill_branch(not_smc);
		gen_mov_word_to_reg(FC_OP2,&cpu.exception.which,true);
		dyn_check_exception(FC_OP2);
		gen_fill_branch(no_exc);
	}

	if (op<STR_SCASB) {
		// those string operations are allowed for premature termination
		// when not enough cycles left
		if (!decode.big_addr) gen_extend_word(false,FC_RETOP);
		save_info_dynrec[used_save_info_dynrec].branch_pos=gen_create_branch_long_nonzero(FC_RETOP,true);
		save_info_dynrec[used_save_info_dynrec].eip_change=decode.op_start-decode.code_start;
		save_info_dynrec[used_save_info_dynrec].type=string_break;
		used_save_info_dynrec++;
	} else {
		if (decode.rep) AcquireFlags(FMASK_TEST);
		else InvalidateFlags();
		decode.cc_fusion_op = CC_FUSION_NONE;
	}
}


static void dyn_read_port_byte_direct(Bit8u port) {
	dyn_add_iocheck_var(port,1);
	gen_call_function_I((void*)&IO_ReadB,port,true);
	MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,DRC_REG_EAX,0);
}

static void dyn_read_port_word_direct(Bit8u port) {
	dyn_add_iocheck_var(port,decode.big_op?4:2);
	gen_call_function_I(decode.big_op?((void*)&IO_ReadD):((void*)&IO_ReadW),port,true);
	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,DRC_REG_EAX,decode.big_op);
}

static void dyn_write_port_byte_direct(Bit8u port) {
	dyn_add_iocheck_var(port,1);
	MOV_REG_BYTE_TO_HOST_REG_LOW(FC_RETOP,DRC_REG_EAX,0);
	gen_extend_byte(false,FC_RETOP);
	gen_call_function_IR((void*)&IO_WriteB,port,FC_RETOP,true);
}

static void dyn_write_port_word_direct(Bit8u port) {
	dyn_add_iocheck_var(port,decode.big_op?4:2);
	MOV_REG_WORD_TO_HOST_REG(FC_RETOP,DRC_REG_EAX,decode.big_op);
	if (!decode.big_op) gen_extend_word(false,FC_RETOP);
	gen_call_function_IR(decode.big_op?((void*)&IO_WriteD):((void*)&IO_WriteW),port,FC_RETOP,true);
}


static void dyn_read_port_byte(void) {
	MOV_REG_WORD16_TO_HOST_REG(FC_ADDR,DRC_REG_EDX);
	gen_extend_word(false,FC_ADDR);
	gen_protect_addr_reg();
	dyn_add_iocheck(FC_ADDR,1);
	gen_restore_addr_reg();
	gen_call_function_R((void*)&IO_ReadB,FC_ADDR,true);
	MOV_REG_BYTE_FROM_HOST_REG_LOW(FC_RETOP,DRC_REG_EAX,0);
}

static void dyn_read_port_word(void) {
	MOV_REG_WORD16_TO_HOST_REG(FC_ADDR,DRC_REG_EDX);
	gen_extend_word(false,FC_ADDR);
	gen_protect_addr_reg();
	dyn_add_iocheck(FC_ADDR,decode.big_op?4:2);
	gen_restore_addr_reg();
	gen_call_function_R(decode.big_op?((void*)&IO_ReadD):((void*)&IO_ReadW),FC_ADDR,true);
	MOV_REG_WORD_FROM_HOST_REG(FC_RETOP,DRC_REG_EAX,decode.big_op);
}

static void dyn_write_port_byte(void) {
	MOV_REG_WORD16_TO_HOST_REG(FC_ADDR,DRC_REG_EDX);
	gen_extend_word(false,FC_ADDR);
	gen_protect_addr_reg();
	dyn_add_iocheck(FC_ADDR,1);
	MOV_REG_BYTE_TO_HOST_REG_LOW(FC_RETOP,DRC_REG_EAX,0);
	gen_extend_byte(false,FC_RETOP);
	gen_restore_addr_reg();
	gen_call_function_RR((void*)&IO_WriteB,FC_ADDR,FC_RETOP,true);
}

static void dyn_write_port_word(void) {
	MOV_REG_WORD16_TO_HOST_REG(FC_ADDR,DRC_REG_EDX);
	gen_extend_word(false,FC_ADDR);
	gen_protect_addr_reg();
	dyn_add_iocheck(FC_ADDR,decode.big_op?4:2);
	MOV_REG_WORD_TO_HOST_REG(FC_RETOP,DRC_REG_EAX,decode.big_op);
	if (!decode.big_op) gen_extend_word(false,FC_RETOP);
	gen_restore_addr_reg();
	gen_call_function_RR(decode.big_op?((void*)&IO_WriteD):((void*)&IO_WriteW),FC_ADDR,FC_RETOP,true);
}


static void dyn_enter(void) {
	Bitu bytes=decode_fetchw();
	Bitu level=decode_fetchb();
	gen_regmap_flush();
	gen_call_function_III((void *)&CPU_ENTER,decode.big_op,bytes,level);
	DRC_EMIT_RETCHECK();
	dyn_check_exception_committed(DRC_CC_NEXT,true);
	gen_regmap_reload();
}

static void dynrec_leave_word(void) {
	DRC_PF_TRY
	reg_esp&=cpu.stack.notmask;
	reg_esp|=(reg_ebp&cpu.stack.mask);
	reg_bp=(Bit16u)CPU_Pop16();
	DRC_PF_CATCH_V
}

static void dynrec_leave_dword(void) {
	DRC_PF_TRY
	reg_esp&=cpu.stack.notmask;
	reg_esp|=(reg_ebp&cpu.stack.mask);
	reg_ebp=CPU_Pop32();
	DRC_PF_CATCH_V
}

static void dyn_leave(void) {
	gen_regmap_flush();
	if (decode.big_op) gen_call_function_raw((void *)dynrec_leave_dword);
	else gen_call_function_raw((void *)dynrec_leave_word);
	DRC_EMIT_PF_CHECK();
	gen_regmap_reload();
}


#if defined(__WIIU__)
#define DRC_PF_CATCH_RESTORE_ESP(old) } catch (const GuestPageFaultException&) { reg_esp=(old); return; } }
#else
#define DRC_PF_CATCH_RESTORE_ESP(old)
#endif

static void dynrec_pusha_word(void) {
	Bit16u old_sp=reg_sp;
	const Bit32u old_esp=reg_esp;
	DRC_PF_TRY
	CPU_Push16(reg_ax);CPU_Push16(reg_cx);CPU_Push16(reg_dx);CPU_Push16(reg_bx);
	CPU_Push16(old_sp);CPU_Push16(reg_bp);CPU_Push16(reg_si);CPU_Push16(reg_di);
	DRC_PF_CATCH_RESTORE_ESP(old_esp)
}

static void dynrec_pusha_dword(void) {
	Bitu tmpesp = reg_esp;
	DRC_PF_TRY
	CPU_Push32(reg_eax);CPU_Push32(reg_ecx);CPU_Push32(reg_edx);CPU_Push32(reg_ebx);
	CPU_Push32(tmpesp);CPU_Push32(reg_ebp);CPU_Push32(reg_esi);CPU_Push32(reg_edi);
	DRC_PF_CATCH_RESTORE_ESP((Bit32u)tmpesp)
}

static void dynrec_popa_word(void) {
	const Bit32u old_esp=reg_esp;
	DRC_PF_TRY
	reg_di=(Bit16u)CPU_Pop16();reg_si=(Bit16u)CPU_Pop16();
	reg_bp=(Bit16u)CPU_Pop16();CPU_Pop16();		//Don't save SP
	reg_bx=(Bit16u)CPU_Pop16();reg_dx=(Bit16u)CPU_Pop16();
	reg_cx=(Bit16u)CPU_Pop16();reg_ax=(Bit16u)CPU_Pop16();
	DRC_PF_CATCH_RESTORE_ESP(old_esp)
}

static void dynrec_popa_dword(void) {
	const Bit32u old_esp=reg_esp;
	DRC_PF_TRY
	reg_edi=CPU_Pop32();reg_esi=CPU_Pop32();reg_ebp=CPU_Pop32();CPU_Pop32();	//Don't save ESP
	reg_ebx=CPU_Pop32();reg_edx=CPU_Pop32();reg_ecx=CPU_Pop32();reg_eax=CPU_Pop32();
	DRC_PF_CATCH_RESTORE_ESP(old_esp)
}
