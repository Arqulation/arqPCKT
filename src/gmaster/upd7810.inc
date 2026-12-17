/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The uPD78C11's interpreter, included by the machine that has one (gm.c), which defines first:
//   U                                   its struct Upd7810
//   uint8_t updRead(uint16_t address)   the bus outside the CPU's RAM (the internal ROM is the machine's)
//   void updWrite(uint16_t address, uint8_t data)
//   uint8_t updPortIn(int port)         the pins of a port (UPD_PA...), as the outside drives them
//   void updPortOut(int port, uint8_t data, uint64_t at) a port's pins changed, at that state
// Written from the behaviour of MAME's upd7810 (BSD-3-Clause, read only), with its opcode map recoded
// (upd7810tab.inc). Where we differ from it: carries and half carries are the adder's (MAME's half carry
// misses one with a carry in), and the counter's overflow flag is set and tested in one register.

enum { UPD_PA, UPD_PB, UPD_PC, UPD_PD, UPD_PF };

enum { PSW_CY = 0x01, PSW_L0 = 0x04, PSW_L1 = 0x08, PSW_HC = 0x10, PSW_SK = 0x20, PSW_Z = 0x40 };

// Interrupt requests (irr)
enum {
	IRQ_NMI = 0x0001, IRQ_FT0 = 0x0002, IRQ_FT1 = 0x0004, IRQ_F1 = 0x0008, IRQ_F2 = 0x0010, IRQ_FE0 = 0x0020,
	IRQ_FE1 = 0x0040, IRQ_FEIN = 0x0080, IRQ_FAD = 0x0100, IRQ_FSR = 0x0200, IRQ_FST = 0x0400, IRQ_ER = 0x0800,
	IRQ_OV = 0x1000,
};
// Test flags (itf)
enum { ITF_AN4 = 0x01, ITF_AN5 = 0x02, ITF_AN6 = 0x04, ITF_AN7 = 0x08, ITF_SB = 0x10 };

enum UpdKind {
	K_ILL, K_NOP, K_PRE, K_ALU, K_ALU16, K_MOV, K_MOV16, K_MVIA, K_MVIL, K_LXIH, K_INR, K_DCR, K_INX, K_DCX,
	K_PUSH, K_POP, K_BIT, K_SK, K_SKN, K_SKIT, K_SKNIT, K_SLL, K_SLR, K_SLLC, K_SLRC, K_RLL, K_RLR, K_MUL, K_DIV,
	K_DSLL, K_DSLR, K_DRLL, K_DRLR, K_RLD, K_RRD, K_DAA, K_NEGA, K_STC, K_CLC, K_EI, K_DI, K_HLT, K_STOP, K_EXA,
	K_EXX, K_EXH, K_EXR, K_BLOCK, K_TABLE, K_JB, K_JR, K_JRE, K_JEA, K_CALB, K_CALF, K_CALT, K_RET, K_RETS,
	K_RETI, K_SOFTI, K_JMP, K_CALL,
};
enum UpdAlu { A_ADD, A_ADC, A_ADDNC, A_SUB, A_SBB, A_SUBNB, A_ANA, A_ORA, A_XRA, A_GTA, A_LTA, A_NEA, A_EQA, A_ONA, A_OFFA };
// 8-bit operands: registers, special registers, then memory
enum UpdOperand {
	O_V, O_A, O_B, O_C, O_D, O_E, O_H, O_L, O_EAH, O_EAL, O_PA, O_PB, O_PC, O_PD, O_PF, O_PT, O_MKH, O_MKL, O_ANM,
	O_SMH, O_SML, O_EOM, O_ETMM, O_TMM, O_TM0, O_TM1, O_MA, O_MB, O_MCC, O_MC, O_MM, O_MF, O_MT, O_TXB, O_RXB,
	O_ZCM, O_CR0, O_CR1, O_CR2, O_CR3,
	O_IMM, O_ABS, O_WA, O_X_BC, O_X_DE, O_X_HL, O_X_DEP, O_X_HLP, O_X_DEM, O_X_HLM, O_X_DEI, O_X_HLA, O_X_HLB,
	O_X_HLEA, O_X_HLI,
	O_EA, O_BC, O_DE, O_HL, // the 16-bit ALU's operands
};
// 16-bit operands
enum UpdWide {
	W_BC, W_DE, W_HL, W_EA, W_VA, W_SP, W_ECNT, W_ECPT, W_ETM0, W_ETM1, W_IMM, W_ABS,
	W_X_DE, W_X_HL, W_X_DEP, W_X_HLP, W_X_DEI, W_X_HLA, W_X_HLB, W_X_HLEA, W_X_HLI,
};
enum UpdCondition { C_CY, C_HC, C_Z, C_NV };
enum UpdTest {
	I_NMI, I_FT0, I_FT1, I_F1, I_F2, I_FE0, I_FE1, I_FEIN, I_FAD, I_FSR, I_FST, I_ER, I_OV, I_AN4, I_AN5, I_AN6,
	I_AN7, I_SB,
};
enum { T_48 = 1, T_4C, T_4D, T_60, T_64, T_70, T_74 };

struct UpdOp {
	uint8_t kind, alu, a, b, length, states, skipStates, clears;
};

#include "upd7810tab.inc"

static const struct UpdOp* const updTables[8] = { opXX, op48, op4C, op4D, op60, op64, op70, op74 };

#define UPD_A ((uint8_t) U.va)
#define UPD_V ((uint8_t) (U.va >> 8))

static uint8_t updRm(uint16_t address) {
	if (address >= 0xff00 && (U.mm & 0x08)) {
		return U.ram[address & 0xff];
	}
	return updRead(address);
}

static void updWm(uint16_t address, uint8_t data) {
	if (address >= 0xff00 && (U.mm & 0x08)) {
		U.ram[address & 0xff] = data;
		return;
	}
	updWrite(address, data);
}

static uint8_t updFetch(void) {
	return updRm(U.pc++);
}

static uint16_t updFetch16(void) {
	uint8_t const low = updFetch();
	return (uint16_t) (low | updFetch() << 8);
}

static void setLow(uint16_t* r, uint8_t v) {
	*r = (uint16_t) ((*r & 0xff00) | v);
}

static void setHigh(uint16_t* r, uint8_t v) {
	*r = (uint16_t) ((*r & 0x00ff) | v << 8);
}

// Ports

static uint64_t updEventAt; // when the output that changes now changed

static uint8_t pcPins(uint8_t data) {
	// Port C's pins in their control mode show the function's level; only TO, CO0 and CO1 are modelled
	if (U.mcc & 0x10) {
		data = (uint8_t) ((data & ~0x10) | (U.to ? 0x10 : 0));
	}
	if (U.mcc & 0x40) {
		data = (uint8_t) ((data & ~0x40) | (U.co0 ? 0x40 : 0));
	}
	if (U.mcc & 0x80) {
		data = (uint8_t) ((data & ~0x80) | (U.co1 ? 0x80 : 0));
	}
	return data;
}

static uint8_t updReadPort(int port) {
	switch (port) {
	case UPD_PA:
		return (uint8_t) ((updPortIn(UPD_PA) & U.ma) | (U.paOut & ~U.ma));
	case UPD_PB:
		return (uint8_t) ((updPortIn(UPD_PB) & U.mb) | (U.pbOut & ~U.mb));
	case UPD_PC:
		return pcPins((uint8_t) ((updPortIn(UPD_PC) & U.mc) | (U.pcOut & ~U.mc)));
	case UPD_PD:
		return (U.mm & 7) == 0 ? updPortIn(UPD_PD) : (U.mm & 7) == 1 ? U.pdOut : 0xff;
	case UPD_PF: {
		uint8_t const data = (uint8_t) ((updPortIn(UPD_PF) & U.mf) | (U.pfOut & ~U.mf));
		static const uint8_t extension[4] = { 0x00, 0x0f, 0x3f, 0xff };
		return data | extension[(U.mm >> 1) & 3];
	}
	}
	return 0xff;
}

// What the pins show: an input pin is pulled up
static void updWritePort(int port, uint8_t data) {
	switch (port) {
	case UPD_PA:
		U.paOut = data;
		updPortOut(UPD_PA, (uint8_t) (data | U.ma), updEventAt);
		break;
	case UPD_PB:
		U.pbOut = data;
		updPortOut(UPD_PB, (uint8_t) (data | U.mb), updEventAt);
		break;
	case UPD_PC:
		U.pcOut = data;
		updPortOut(UPD_PC, pcPins((uint8_t) (data | U.mc)), updEventAt);
		break;
	case UPD_PD:
		U.pdOut = data;
		if ((U.mm & 7) <= 1) {
			updPortOut(UPD_PD, (U.mm & 7) ? data : 0xff, updEventAt);
		}
		break;
	case UPD_PF:
		U.pfOut = data;
		updPortOut(UPD_PF, (uint8_t) (data | U.mf), updEventAt);
		break;
	}
}

// Timers and the counter's outputs

static void toChange(uint64_t at) {
	U.to ^= 1;
	if (U.mcc & 0x10) {
		updEventAt = at;
		updWritePort(UPD_PC, U.pcOut);
	}
}

static void co0Change(uint64_t at) {
	U.co0 = U.lv0;
	if (U.eom & 0x02) {
		U.lv0 ^= 1;
	}
	if (U.mcc & 0x40) {
		updEventAt = at;
		updWritePort(UPD_PC, U.pcOut);
	}
}

static void co1Change(uint64_t at) {
	U.co1 = U.lv1;
	if (U.eom & 0x20) {
		U.lv1 ^= 1;
	}
	if (U.mcc & 0x80) {
		updEventAt = at;
		updWritePort(UPD_PC, U.pcOut);
	}
}

static void writeEom(uint64_t at) {
	switch (U.eom & 0x0c) {
	case 0x04: U.lv0 = 0; U.eom &= 0xfb; break;
	case 0x08: U.lv0 = 1; U.eom &= 0xf7; break;
	}
	if (U.eom & 0x01) {
		co0Change(at);
		U.eom &= 0xfe;
	}
	switch (U.eom & 0xc0) {
	case 0x40: U.lv1 = 0; U.eom &= 0xbf; break;
	case 0x80: U.lv1 = 1; U.eom &= 0x7f; break;
	}
	if (U.eom & 0x10) {
		co1Change(at);
		U.eom &= 0xef;
	}
}

static void timer1Match(uint64_t at) {
	U.cnt1 = 0;
	U.irr |= IRQ_FT1;
	if ((U.tmm & 0x03) == 0x01) {
		toChange(at);
	}
}

// Runs the timers on over this many states, from the state 'base'
static void updTimers(int states, uint64_t base) {
	static const int timerDivide[4] = { 4, 128, 0, 0 }; // 12 and 384 clocks; TI isn't wired
	if (U.tmm & 0x10) {
		U.cnt0 = 0;
	} else if (timerDivide[(U.tmm >> 2) & 3]) {
		int const divide = timerDivide[(U.tmm >> 2) & 3];
		U.ovc0 += states;
		while (U.ovc0 >= divide) {
			U.ovc0 -= divide;
			if (++U.cnt0 == U.tm0) {
				uint64_t const at = base + (uint64_t) (states - U.ovc0);
				U.cnt0 = 0;
				U.irr |= IRQ_FT0;
				if ((U.tmm & 0x03) == 0x00) {
					toChange(at);
				}
				if ((U.tmm & 0xe0) == 0x60 && ++U.cnt1 == U.tm1) {
					timer1Match(at);
				}
			}
		}
	}
	if (U.tmm & 0x80) {
		U.cnt1 = 0;
	} else if (timerDivide[(U.tmm >> 5) & 3] && (U.tmm & 0x60) != 0x60) {
		int const divide = timerDivide[(U.tmm >> 5) & 3];
		U.ovc1 += states;
		while (U.ovc1 >= divide) {
			U.ovc1 -= divide;
			if (++U.cnt1 == U.tm1) {
				timer1Match(base + (uint64_t) (states - U.ovc1));
			}
		}
	}
	if ((U.tmm & 0x03) == 0x02) { // the flip-flop toggles every state
		for (int i = 1; i <= states; i++) {
			toChange(base + (uint64_t) i);
		}
	}
	// The 16-bit counter
	if ((U.etmm & 0x0c) == 0x00) {
		U.ecnt = 0;
	} else if ((U.etmm & 0x03) == 0x00 || ((U.etmm & 0x03) == 0x01 && U.ci)) {
		U.ovce += states;
		while (U.ovce >= 4) {
			U.ovce -= 4;
			uint64_t const at = base + (uint64_t) (states - U.ovce);
			U.ecnt++;
			bool const m0 = U.ecnt == U.etm0, m1 = U.ecnt == U.etm1;
			if (m0) {
				U.irr |= IRQ_FE0;
			}
			if (m1) {
				U.irr |= IRQ_FE1;
			}
			unsigned const c0 = U.etmm & 0x30, c1 = U.etmm & 0xc0;
			if (((c0 == 0x00 || c0 == 0x20) && m0) || (c0 == 0x30 && (m0 || m1))) {
				co0Change(at);
			}
			if (((c1 == 0x00 || c1 == 0x80) && m1) || (c1 == 0xc0 && (m0 || m1))) {
				co1Change(at);
			}
			if ((U.etmm & 0x0c) == 0x04 && U.ecnt == 0) {
				U.irr |= IRQ_OV;
			}
			if ((U.etmm & 0x0c) == 0x0c && m1) {
				U.ecnt = 0;
			}
		}
	}
	// The A/D converter, timed only: its inputs read 0
	U.adcnt += states;
	if (U.panm != U.anm) {
		U.adcnt = 0;
		U.adtot = (U.anm & 0x10) ? 144 : 192;
		U.adout = 0;
		U.shdone = 0;
		U.adin = (U.anm & 0x01) ? (U.anm >> 1) & 7 : 0;
		U.adrange = (U.anm & 0x01) ? U.adrange : (U.anm >> 1) & 4;
	}
	U.panm = U.anm;
	if (!U.shdone) {
		U.tmpcr = 0;
		U.shdone = 1;
	}
	if (U.adcnt > U.adtot) {
		U.adcnt -= U.adtot;
		U.cr[U.adout] = U.tmpcr;
		if (!(U.anm & 0x01)) {
			U.adin = (U.adin + 1) & 3;
		}
		U.adout = (U.adout + 1) & 3;
		if (U.adout == 0) {
			U.irr |= IRQ_FAD;
		}
		U.shdone = 0;
	}
}

// Interrupts, in their order of priority: the request, the mask bit (in mkl | mkh << 8) and the vector. Two
// requests share each vector after the first; the request is cleared on its acceptance only while its partner
// is masked (else the program tells them apart with SKIT, which clears it).
static void updInterrupt(void) {
	static const struct { uint16_t irq, mask, partner, vector; } sources[] = {
		{ IRQ_FT0, 0x0002, 0x0004, 0x08 }, { IRQ_FT1, 0x0004, 0x0002, 0x08 },
		{ IRQ_F1, 0x0008, 0x0010, 0x10 }, { IRQ_F2, 0x0010, 0x0008, 0x10 },
		{ IRQ_FE0, 0x0020, 0x0040, 0x18 }, { IRQ_FE1, 0x0040, 0x0020, 0x18 },
		{ IRQ_FEIN, 0x0080, 0x0100, 0x20 }, { IRQ_FAD, 0x0100, 0x0080, 0x20 },
		{ IRQ_FSR, 0x0200, 0x0400, 0x28 }, { IRQ_FST, 0x0400, 0x0200, 0x28 },
	};
	uint16_t vector = 0, clear = 0;
	uint16_t const masks = (uint16_t) (U.mkl | U.mkh << 8);
	if (U.irr & IRQ_NMI) {
		vector = 0x04;
		clear = IRQ_NMI;
	} else {
		for (unsigned i = 0; i < sizeof sources / sizeof *sources; i++) {
			if ((U.irr & sources[i].irq) && !(masks & sources[i].mask)) {
				vector = sources[i].vector;
				clear = (masks & sources[i].partner) ? sources[i].irq : 0;
				break;
			}
		}
	}
	if (!vector) {
		return;
	}
	U.halt = 0; // any unmasked request ends a halt, even with interrupts disabled
	if (!U.iff && vector != 0x04) {
		return;
	}
	updWm(--U.sp, U.psw);
	updWm(--U.sp, (uint8_t) (U.pc >> 8));
	updWm(--U.sp, (uint8_t) U.pc);
	U.iff = U.iffPending = 0;
	U.irr &= (uint16_t) ~clear;
	U.psw &= (uint8_t) ~(PSW_SK | PSW_L0 | PSW_L1);
	U.pc = vector;
}

// Operands

// Where a memory operand is, its immediate fetched (and its register stepped) once
static uint16_t updAddress(int operand) {
	uint16_t address;
	switch (operand) {
	case O_ABS: return updFetch16();
	case O_WA: return (uint16_t) (U.va & 0xff00) | updFetch();
	case O_X_BC: return U.bc;
	case O_X_DE: return U.de;
	case O_X_HL: return U.hl;
	case O_X_DEP: address = U.de++; return address;
	case O_X_HLP: address = U.hl++; return address;
	case O_X_DEM: address = U.de--; return address;
	case O_X_HLM: address = U.hl--; return address;
	case O_X_DEI: return (uint16_t) (U.de + updFetch());
	case O_X_HLA: return (uint16_t) (U.hl + UPD_A);
	case O_X_HLB: return (uint16_t) (U.hl + (U.bc >> 8));
	case O_X_HLEA: return (uint16_t) (U.hl + U.ea);
	case O_X_HLI: return (uint16_t) (U.hl + updFetch());
	}
	return 0;
}

// An operand resolved: a register's number, an immediate's value or a memory operand's address
static uint16_t updResolve(int operand) {
	if (operand == O_IMM) {
		return updFetch();
	}
	return operand >= O_ABS && operand <= O_X_HLI ? updAddress(operand) : 0;
}

static uint8_t updGet(int operand, uint16_t at) {
	switch (operand) {
	case O_V: return UPD_V;
	case O_A: return UPD_A;
	case O_B: return (uint8_t) (U.bc >> 8);
	case O_C: return (uint8_t) U.bc;
	case O_D: return (uint8_t) (U.de >> 8);
	case O_E: return (uint8_t) U.de;
	case O_H: return (uint8_t) (U.hl >> 8);
	case O_L: return (uint8_t) U.hl;
	case O_EAH: return (uint8_t) (U.ea >> 8);
	case O_EAL: return (uint8_t) U.ea;
	case O_PA: return updReadPort(UPD_PA);
	case O_PB: return updReadPort(UPD_PB);
	case O_PC: return updReadPort(UPD_PC);
	case O_PD: return updReadPort(UPD_PD);
	case O_PF: return updReadPort(UPD_PF);
	case O_PT: return 0xff;
	case O_MKH: return U.mkh;
	case O_MKL: return U.mkl;
	case O_ANM: return U.anm;
	case O_SMH: return U.smh;
	case O_SML: return U.sml;
	case O_EOM: return U.eom & 0x22; // only the level inversions read back
	case O_ETMM: return U.etmm;
	case O_TMM: return U.tmm;
	case O_TM0: return U.tm0;
	case O_TM1: return U.tm1;
	case O_MA: return U.ma;
	case O_MB: return U.mb;
	case O_MCC: return U.mcc;
	case O_MC: return U.mc;
	case O_MM: return U.mm;
	case O_MF: return U.mf;
	case O_MT: return U.mt;
	case O_TXB: return U.txb;
	case O_RXB: return U.rxb;
	case O_ZCM: return U.zcm;
	case O_CR0: case O_CR1: case O_CR2: case O_CR3: return U.cr[operand - O_CR0];
	case O_IMM: return (uint8_t) at;
	}
	return updRm(at);
}

static void updSet(int operand, uint16_t at, uint8_t v) {
	switch (operand) {
	case O_V: setHigh(&U.va, v); return;
	case O_A: setLow(&U.va, v); return;
	case O_B: setHigh(&U.bc, v); return;
	case O_C: setLow(&U.bc, v); return;
	case O_D: setHigh(&U.de, v); return;
	case O_E: setLow(&U.de, v); return;
	case O_H: setHigh(&U.hl, v); return;
	case O_L: setLow(&U.hl, v); return;
	case O_EAH: setHigh(&U.ea, v); return;
	case O_EAL: setLow(&U.ea, v); return;
	case O_PA: updWritePort(UPD_PA, v); return;
	case O_PB: updWritePort(UPD_PB, v); return;
	case O_PC: updWritePort(UPD_PC, v); return;
	case O_PD: updWritePort(UPD_PD, v); return;
	case O_PF: updWritePort(UPD_PF, v); return;
	case O_PT: return;
	case O_MKH: U.mkh = v; return;
	case O_MKL: U.mkl = v; return;
	case O_ANM: U.anm = v; return;
	case O_SMH:
		if (!(U.smh & 0x04) && (v & 0x04)) {
			U.irr |= IRQ_FST;
		}
		U.smh = v;
		return;
	case O_SML: U.sml = v; return;
	case O_EOM: U.eom = v; writeEom(updEventAt); return;
	case O_ETMM: U.etmm = v; return;
	case O_TMM: U.tmm = v; return;
	case O_TM0: U.tm0 = v; return;
	case O_TM1: U.tm1 = v; return;
	case O_MA: if (U.ma != v) { U.ma = v; updWritePort(UPD_PA, U.paOut); } return;
	case O_MB: if (U.mb != v) { U.mb = v; updWritePort(UPD_PB, U.pbOut); } return;
	case O_MCC: if (U.mcc != v) { U.mcc = v; updWritePort(UPD_PC, U.pcOut); } return;
	case O_MC: if (U.mc != v) { U.mc = v; updWritePort(UPD_PC, U.pcOut); } return;
	case O_MM: U.mm = v; return;
	case O_MF: if (U.mf != v) { U.mf = v; updWritePort(UPD_PF, U.pfOut); } return;
	case O_MT: U.mt = v; return;
	case O_TXB: U.txb = v; return;
	case O_RXB: return;
	case O_ZCM: U.zcm = v; return;
	case O_CR0: case O_CR1: case O_CR2: case O_CR3: case O_IMM: return;
	}
	updWm(at, v);
}

static uint16_t* updWideRegister(int operand) {
	switch (operand) {
	case W_BC: return &U.bc;
	case W_DE: return &U.de;
	case W_HL: return &U.hl;
	case W_EA: return &U.ea;
	case W_VA: return &U.va;
	case W_SP: return &U.sp;
	case W_ECNT: return &U.ecnt;
	case W_ECPT: return &U.ecpt;
	case W_ETM0: return &U.etm0;
	case W_ETM1: return &U.etm1;
	}
	return NULL;
}

static uint16_t updWideAddress(int operand) {
	uint16_t address;
	switch (operand) {
	case W_ABS: return updFetch16();
	case W_X_DE: return U.de;
	case W_X_HL: return U.hl;
	case W_X_DEP: address = U.de; U.de += 2; return address;
	case W_X_HLP: address = U.hl; U.hl += 2; return address;
	case W_X_DEI: return (uint16_t) (U.de + updFetch());
	case W_X_HLA: return (uint16_t) (U.hl + UPD_A);
	case W_X_HLB: return (uint16_t) (U.hl + (U.bc >> 8));
	case W_X_HLEA: return (uint16_t) (U.hl + U.ea);
	case W_X_HLI: return (uint16_t) (U.hl + updFetch());
	}
	return 0;
}

// The ALU: flags as the adder sets them; writes the result unless the operation only compares or tests
static uint32_t updAlu(int op, uint32_t x, uint32_t y, unsigned bits, bool* write) {
	uint32_t const mask = bits == 8 ? 0xffu : 0xffffu;
	uint32_t r, carryIn = 0;
	bool skip = false;
	*write = true;
	switch (op) {
	case A_ADC:
		carryIn = U.psw & PSW_CY;
		// fallthrough
	case A_ADD:
	case A_ADDNC:
		r = x + y + carryIn;
		break;
	case A_SBB:
		carryIn = U.psw & PSW_CY;
		// fallthrough
	case A_SUB:
	case A_SUBNB:
	case A_LTA:
	case A_NEA:
	case A_EQA:
		r = x - y - carryIn;
		break;
	case A_GTA:
		r = x - y - 1;
		break;
	case A_ANA: r = x & y; break;
	case A_ORA: r = x | y; break;
	case A_XRA: r = x ^ y; break;
	default: { // ONA, OFFA: test bits, the result unwritten
		bool const any = (x & y) != 0;
		U.psw = (uint8_t) (any ? U.psw & ~PSW_Z : U.psw | PSW_Z);
		if (any == (op == A_ONA)) {
			U.psw |= PSW_SK;
		}
		*write = false;
		return x;
	}
	}
	U.psw = (uint8_t) ((r & mask) ? U.psw & ~PSW_Z : U.psw | PSW_Z);
	if (op >= A_ANA && op <= A_XRA) {
		return r & mask;
	}
	bool const carry = (r >> bits) & 1; // the carry out, or the borrow
	U.psw = (uint8_t) ((U.psw & ~(PSW_CY | PSW_HC)) | (carry ? PSW_CY : 0) | (((x ^ y ^ r) & 0x10) ? PSW_HC : 0));
	switch (op) {
	case A_ADDNC: case A_SUBNB: case A_GTA: skip = !carry; break;
	case A_LTA: skip = carry; break;
	case A_NEA: skip = (r & mask) != 0; break;
	case A_EQA: skip = (r & mask) == 0; break;
	}
	if (skip) {
		U.psw |= PSW_SK;
	}
	*write = op < A_GTA;
	return r & mask;
}

static void updPush(uint16_t value) {
	updWm(--U.sp, (uint8_t) (value >> 8));
	updWm(--U.sp, (uint8_t) value);
}

static uint16_t updPop(void) {
	uint8_t const low = updRm(U.sp++);
	return (uint16_t) (low | updRm(U.sp++) << 8);
}

static void swap(uint16_t* a, uint16_t* b) {
	uint16_t const t = *a;
	*a = *b;
	*b = t;
}

static bool updTest(int test) {
	static const uint16_t irqs[] = {
		[I_FT0] = IRQ_FT0, [I_FT1] = IRQ_FT1, [I_F1] = IRQ_F1, [I_F2] = IRQ_F2, [I_FE0] = IRQ_FE0,
		[I_FE1] = IRQ_FE1, [I_FEIN] = IRQ_FEIN, [I_FAD] = IRQ_FAD, [I_FSR] = IRQ_FSR, [I_FST] = IRQ_FST,
		[I_ER] = IRQ_ER, [I_OV] = IRQ_OV,
	};
	static const uint8_t tests[] = { [I_AN4] = ITF_AN4, [I_AN5] = ITF_AN5, [I_AN6] = ITF_AN6, [I_AN7] = ITF_AN7,
		[I_SB] = ITF_SB };
	if (test == I_NMI) {
		return !U.nmi; // the pin's level; the request isn't touched
	}
	if (test >= I_AN4) {
		bool const set = U.itf & tests[test];
		U.itf &= (uint16_t) ~tests[test];
		return set;
	}
	bool const set = U.irr & irqs[test];
	U.irr &= (uint16_t) ~irqs[test];
	return set;
}

static void updExecute(const struct UpdOp* op, uint8_t code) {
	bool write;
	switch (op->kind) {
	case K_ILL: case K_NOP: case K_PRE: break;
	case K_ALU: {
		uint16_t const at = updResolve(op->a), from = updResolve(op->b);
		uint8_t const r = (uint8_t) updAlu(op->alu, updGet(op->a, at), updGet(op->b, from), 8, &write);
		if (write) {
			updSet(op->a, at, r);
		}
		break;
	}
	case K_ALU16: {
		uint16_t const y = op->b == O_BC ? U.bc : op->b == O_DE ? U.de : op->b == O_HL ? U.hl : updGet(op->b, 0);
		uint16_t const r = (uint16_t) updAlu(op->alu, U.ea, y, 16, &write);
		if (write) {
			U.ea = r;
		}
		break;
	}
	case K_MOV: {
		uint16_t const at = updResolve(op->a), from = updResolve(op->b);
		updSet(op->a, at, updGet(op->b, from));
		break;
	}
	case K_MOV16: {
		uint16_t value;
		uint16_t* const to = updWideRegister(op->a);
		uint16_t const at = to ? 0 : updWideAddress(op->a);
		uint16_t* const from = updWideRegister(op->b);
		if (from) {
			value = *from;
		} else if (op->b == W_IMM) {
			value = updFetch16();
		} else {
			uint16_t const address = updWideAddress(op->b);
			value = (uint16_t) (updRm(address) | updRm((uint16_t) (address + 1)) << 8);
		}
		if (to) {
			*to = value;
		} else {
			updWm(at, (uint8_t) value);
			updWm((uint16_t) (at + 1), (uint8_t) (value >> 8));
		}
		break;
	}
	case K_MVIA: // the first of a string of MVI A loads; the rest are skipped
		if (U.psw & PSW_L1) {
			U.pc++;
		} else {
			setLow(&U.va, updFetch());
			U.psw |= PSW_L1;
		}
		break;
	case K_MVIL:
		if (U.psw & PSW_L0) {
			U.pc++;
		} else {
			setLow(&U.hl, updFetch());
			U.psw |= PSW_L0;
		}
		break;
	case K_LXIH:
		if (U.psw & PSW_L0) {
			U.pc += 2;
		} else {
			U.hl = updFetch16();
			U.psw |= PSW_L0;
		}
		break;
	case K_INR:
	case K_DCR: {
		uint16_t const at = updResolve(op->a);
		uint8_t const x = updGet(op->a, at), cy = U.psw & PSW_CY;
		uint8_t const r = (uint8_t) updAlu(op->kind == K_INR ? A_ADD : A_SUB, x, 1, 8, &write);
		updSet(op->a, at, r);
		if (U.psw & PSW_CY) {
			U.psw |= PSW_SK;
		}
		U.psw = (uint8_t) ((U.psw & ~PSW_CY) | cy);
		break;
	}
	case K_INX: (*updWideRegister(op->a))++; break;
	case K_DCX: (*updWideRegister(op->a))--; break;
	case K_PUSH: updPush(*updWideRegister(op->a)); break;
	case K_POP: *updWideRegister(op->a) = updPop(); break;
	case K_BIT: {
		uint16_t const at = updAddress(O_WA);
		if (updRm(at) & (1 << op->a)) {
			U.psw |= PSW_SK;
		}
		break;
	}
	case K_SK:
	case K_SKN: {
		static const uint8_t flags[] = { [C_CY] = PSW_CY, [C_HC] = PSW_HC, [C_Z] = PSW_Z, [C_NV] = 0 };
		bool const set = (U.psw & flags[op->a]) != 0;
		if (set == (op->kind == K_SK)) {
			U.psw |= PSW_SK;
		}
		break;
	}
	case K_SKIT:
	case K_SKNIT:
		if (updTest(op->a) == (op->kind == K_SKIT)) {
			U.psw |= PSW_SK;
		}
		break;
	case K_SLL: case K_SLLC: case K_RLL:
	case K_SLR: case K_SLRC: case K_RLR: {
		uint8_t const x = updGet(op->a, 0), cy = U.psw & PSW_CY;
		bool const left = op->kind == K_SLL || op->kind == K_SLLC || op->kind == K_RLL;
		uint8_t r = left ? (uint8_t) (x << 1) : (uint8_t) (x >> 1);
		if (op->kind == K_RLL) {
			r |= cy;
		}
		if (op->kind == K_RLR) {
			r |= (uint8_t) (cy << 7);
		}
		U.psw = (uint8_t) ((U.psw & ~PSW_CY) | (left ? x >> 7 : x & 1));
		if ((op->kind == K_SLLC || op->kind == K_SLRC) && (U.psw & PSW_CY)) {
			U.psw |= PSW_SK;
		}
		updSet(op->a, 0, r);
		break;
	}
	case K_DSLL: case K_DRLL: {
		uint8_t const cy = U.psw & PSW_CY;
		U.psw = (uint8_t) ((U.psw & ~PSW_CY) | (U.ea >> 15));
		U.ea = (uint16_t) (U.ea << 1 | (op->kind == K_DRLL ? cy : 0));
		break;
	}
	case K_DSLR: case K_DRLR: {
		uint8_t const cy = U.psw & PSW_CY;
		U.psw = (uint8_t) ((U.psw & ~PSW_CY) | (U.ea & 1));
		U.ea = (uint16_t) (U.ea >> 1 | (op->kind == K_DRLR ? cy << 15 : 0));
		break;
	}
	case K_MUL: {
		uint8_t const y = updGet(op->a, 0);
		U.ea = (uint16_t) (UPD_A * y);
		break;
	}
	case K_DIV: {
		uint8_t const y = updGet(op->a, 0);
		if (y) {
			uint8_t const remainder = (uint8_t) (U.ea % y);
			U.ea /= y;
			updSet(op->a, 0, remainder);
		} else {
			updSet(op->a, 0, (uint8_t) U.ea);
			U.ea = 0xffff;
		}
		break;
	}
	case K_RLD:
	case K_RRD: {
		uint8_t const m = updRm(U.hl), a = UPD_A;
		if (op->kind == K_RLD) {
			updWm(U.hl, (uint8_t) (m << 4 | (a & 0x0f)));
			setLow(&U.va, (uint8_t) ((a & 0xf0) | m >> 4));
		} else {
			updWm(U.hl, (uint8_t) (a << 4 | m >> 4));
			setLow(&U.va, (uint8_t) ((a & 0xf0) | (m & 0x0f)));
		}
		break;
	}
	case K_DAA: {
		uint8_t const a = UPD_A, low = a & 0x0f, high = a >> 4, cy = U.psw & PSW_CY;
		uint8_t adjust = 0;
		if (!(U.psw & PSW_HC)) {
			if (low < 10) {
				adjust = (high < 10 && !cy) ? 0x00 : 0x60;
			} else {
				adjust = (high < 9 && !cy) ? 0x06 : 0x66;
			}
		} else if (low < 3) {
			adjust = (high < 10 && !cy) ? 0x06 : 0x66;
		}
		setLow(&U.va, (uint8_t) updAlu(A_ADD, a, adjust, 8, &write));
		U.psw |= cy;
		break;
	}
	case K_NEGA: setLow(&U.va, (uint8_t) -UPD_A); break;
	case K_STC: U.psw |= PSW_CY; break;
	case K_CLC: U.psw &= (uint8_t) ~PSW_CY; break;
	case K_EI: U.iffPending = 1; break;
	case K_DI: U.iff = U.iffPending = 0; break;
	case K_HLT: U.halt = 1; break;
	case K_STOP: U.pc -= 2; break; // until reset: the oscillator stops
	case K_EXA: swap(&U.ea, &U.ea2); swap(&U.va, &U.va2); break;
	case K_EXX: swap(&U.bc, &U.bc2); swap(&U.de, &U.de2); swap(&U.hl, &U.hl2); break;
	case K_EXH: swap(&U.hl, &U.hl2); break;
	case K_EXR:
		swap(&U.bc, &U.bc2); swap(&U.de, &U.de2); swap(&U.hl, &U.hl2);
		swap(&U.ea, &U.ea2); swap(&U.va, &U.va2);
		break;
	case K_BLOCK: // one byte of (HL+) to (DE+) each time round, until C counts past zero
		updWm(U.de++, updRm(U.hl++));
		setLow(&U.bc, (uint8_t) (U.bc - 1));
		if ((uint8_t) U.bc == 0xff) {
			U.psw |= PSW_CY;
		} else {
			U.psw &= (uint8_t) ~PSW_CY;
			U.pc--;
		}
		break;
	case K_TABLE: {
		uint16_t const at = (uint16_t) (U.pc + UPD_A + 1);
		U.bc = (uint16_t) (updRm(at) | updRm((uint16_t) (at + 1)) << 8);
		break;
	}
	case K_JB: U.pc = U.bc; break;
	case K_JR: U.pc = (uint16_t) (U.pc + ((int8_t) (code << 2) >> 2)); break;
	case K_JRE: {
		uint8_t const offset = updFetch();
		U.pc = (uint16_t) (U.pc + offset - ((code & 1) ? 256 : 0));
		break;
	}
	case K_JEA: U.pc = U.ea; break;
	case K_JMP: U.pc = updFetch16(); break;
	case K_CALL: {
		uint16_t const to = updFetch16();
		updPush(U.pc);
		U.pc = to;
		break;
	}
	case K_CALB: updPush(U.pc); U.pc = U.bc; break;
	case K_CALF: {
		uint16_t const to = (uint16_t) (0x0800 | (code & 7) << 8 | updFetch());
		updPush(U.pc);
		U.pc = to;
		break;
	}
	case K_CALT: {
		uint16_t const at = (uint16_t) (0x80 + 2 * (code & 0x1f));
		updPush(U.pc);
		U.pc = (uint16_t) (updRm(at) | updRm((uint16_t) (at + 1)) << 8);
		break;
	}
	case K_RET: U.pc = updPop(); break;
	case K_RETS: U.pc = updPop(); U.psw |= PSW_SK; break;
	case K_RETI:
		U.pc = updPop();
		U.psw = updRm(U.sp++);
		break;
	case K_SOFTI:
		updWm(--U.sp, U.psw);
		updPush(U.pc);
		U.pc = 0x0060;
		break;
	}
}

// One instruction (or, halted, one state): the states it took
static int updStep(void) {
	uint64_t const base = U.states;
	if (U.halt) {
		updTimers(1, base);
		U.states++;
		updInterrupt();
		return 1;
	}
	uint8_t const code = updFetch();
	const struct UpdOp* op = &opXX[code];
	U.psw &= (uint8_t) ~op->clears;
	int states;
	if (op->kind == K_PRE) {
		uint8_t const second = updFetch();
		op = &updTables[op->a][second];
		if (U.psw & PSW_SK) {
			states = op->skipStates;
			U.pc = (uint16_t) (U.pc + op->length - 2);
			U.psw &= (uint8_t) ~PSW_SK;
			updTimers(states, base);
		} else {
			states = op->states;
			updTimers(states, base);
			updEventAt = base + (uint64_t) states;
			updExecute(op, second);
		}
	} else if ((U.psw & PSW_SK) && code != 0x72) { // SOFTI isn't skipped
		states = op->skipStates;
		U.pc = (uint16_t) (U.pc + op->length - 1);
		U.psw &= (uint8_t) ~PSW_SK;
		updTimers(states, base);
	} else {
		states = op->states;
		updTimers(states, base);
		updEventAt = base + (uint64_t) states;
		updExecute(op, code);
	}
	U.states += (uint64_t) states;
	updInterrupt();
	U.iff = U.iffPending;
	return states;
}

static void updPower(void) {
	uint8_t ram[256];
	memcpy(ram, U.ram, sizeof ram);
	memset(&U, 0, sizeof U);
	memcpy(U.ram, ram, sizeof ram); // RAM keeps what it held
	U.ma = U.mb = U.mc = U.mf = 0xff;
	U.mm = 0x08; // the internal RAM on
	U.tmm = U.etmm = 0xff;
	U.panm = 0xff;
	U.mkl = U.mkh = 0xff;
	U.int2 = 1;
}
