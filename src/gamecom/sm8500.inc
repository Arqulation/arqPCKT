/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The Sharp SM8500 core of the Game.com's SM8521, included by gc.c, which defines first:
//   S                                    its struct Sm8500
//   GC_RAM                               the internal RAM (0x0000-0x03FF), where the CPU's system registers
//                                        live: IE0/IE1 0x10-0x11, IR0/IR1 0x12-0x13, SYS 0x19, SP 0x1C-0x1D,
//                                        PS0 0x1E (register bank and interrupt level), PS1 0x1F (flags)
//   uint8_t smRead(uint16_t address)     the bus from 0x0010 up (0x0000-0x000F are the register bank)
//   void smWrite(uint16_t address, uint8_t data)
//   SM_UNKNOWN()                         called for an opcode with no known use
// No manual for the core has been found: its instructions, operands and timings are those MAME's sm8500 has
// worked out from the Game.com's code (BSD-3-Clause, read only). Where we differ: the overflow flag of ADC,
// ADDW, ADCW, INC, DEC, INCW and DECW is the arithmetic one (MAME's formulas give it for other results).

enum { SF_C = 0x80, SF_Z = 0x40, SF_S = 0x20, SF_V = 0x10, SF_D = 0x08, SF_H = 0x04, SF_B = 0x02, SF_I = 0x01 };

// The interrupt lines, in priority order (the first is served first)
enum {
	SM_ILL, SM_DMA, SM_TIM0, SM_EXT, SM_UART, SM_LCDC, SM_TIM1, SM_CK, SM_PIO, SM_WDT, SM_NMI, SM_LINES
};

#define PS0 GC_RAM[0x1e]
#define PS1 GC_RAM[0x1f]
#define SYS GC_RAM[0x19]

static const uint8_t pairs[8] = { 0, 8, 2, 10, 4, 12, 6, 14 }; // a 3-bit field naming a register pair

static uint8_t rb(uint16_t address) {
	if (address < 0x10) {
		return S.bank[address + (PS0 & 0xf8)];
	}
	return smRead(address);
}

static void wb(uint16_t address, uint8_t data) {
	if (address < 0x10) {
		S.bank[address + (PS0 & 0xf8)] = data;
		return;
	}
	smWrite(address, data);
}

static uint16_t rw(uint16_t address) {
	return (uint16_t) (rb(address) << 8 | rb((uint16_t) (address + 1)));
}

static void ww(uint16_t address, uint16_t data) {
	wb(address, (uint8_t) (data >> 8));
	wb((uint16_t) (address + 1), (uint8_t) data);
}

static uint8_t fetch(void) {
	return rb(S.pc++);
}

static uint16_t fetch16(void) {
	uint16_t const v = rw(S.pc);
	S.pc += 2;
	return v;
}

static uint16_t getSp(void) {
	return (uint16_t) (GC_RAM[0x1d] | ((SYS & 0x40) ? GC_RAM[0x1c] << 8 : 0));
}

static void setSp(uint16_t sp) {
	GC_RAM[0x1d] = (uint8_t) sp;
	if (SYS & 0x40) {
		GC_RAM[0x1c] = (uint8_t) (sp >> 8);
	}
}

static void push(uint8_t v) {
	uint16_t sp = (uint16_t) (getSp() - 1);
	if (!(SYS & 0x40)) {
		sp &= 0xff;
	}
	setSp(sp);
	wb(sp, v);
}

static uint8_t pop(void) {
	uint16_t sp = getSp();
	uint8_t const v = rb(sp);
	sp++;
	if (!(SYS & 0x40)) {
		sp &= 0xff;
	}
	setSp(sp);
	return v;
}

// Flags: the ALU's results (width 8 or 16 bits)

static void flags(uint8_t keep, uint8_t set) {
	PS1 = (uint8_t) ((PS1 & keep) | set);
}

static uint32_t aluSub(uint32_t x, uint32_t y, uint32_t carry, unsigned bits, bool compare) {
	uint32_t const top = 1u << (bits - 1), mask = (top << 1) - 1;
	uint32_t const r = x - y - carry;
	uint8_t f = (uint8_t) (((r >> bits) & 1 ? SF_C : 0) | ((r & mask) ? 0 : SF_Z) | ((r & top) ? SF_S : 0) |
		(((x ^ y) & (r ^ x) & top) ? SF_V : 0));
	if (compare) {
		flags(SF_B | SF_I | SF_H | SF_D, f);
	} else {
		flags(SF_B | SF_I, (uint8_t) (f | SF_D | (((x ^ y ^ r) & 0x10) ? SF_H : 0)));
	}
	return r & mask;
}

static uint32_t aluAdd(uint32_t x, uint32_t y, uint32_t carry, unsigned bits) {
	uint32_t const top = 1u << (bits - 1), mask = (top << 1) - 1;
	uint32_t const r = x + y + carry;
	flags(SF_B | SF_I, (uint8_t) (((r >> bits) & 1 ? SF_C : 0) | ((r & mask) ? 0 : SF_Z) | ((r & top) ? SF_S : 0) |
		((~(x ^ y) & (r ^ x) & top) ? SF_V : 0) | (((x ^ y ^ r) & 0x10) ? SF_H : 0)));
	return r & mask;
}

static uint32_t aluLogic8(uint32_t r) {
	flags(SF_B | SF_C | SF_I | SF_H | SF_D, (uint8_t) (((r & 0xff) ? 0 : SF_Z) | ((r & 0x80) ? SF_S : 0)));
	return r & 0xff;
}

static uint32_t aluLogic16(uint32_t r) {
	flags(SF_C | SF_S | SF_B | SF_I | SF_H | SF_D, (uint8_t) ((r & 0xffff) ? 0 : SF_Z));
	return r & 0xffff;
}

// The eight two-operand operations (CMP ADD SUB ADC SBC AND OR XOR), then MOV: the result to write, or -1
static int32_t alu(unsigned op, uint32_t x, uint32_t y, unsigned bits) {
	uint32_t const carry = (PS1 & SF_C) ? 1 : 0;
	switch (op) {
	case 0: aluSub(x, y, 0, bits, true); return -1;
	case 1: return (int32_t) aluAdd(x, y, 0, bits);
	case 2: return (int32_t) aluSub(x, y, 0, bits, false);
	case 3: return (int32_t) aluAdd(x, y, carry, bits);
	case 4: return (int32_t) aluSub(x, y, carry, bits, false);
	case 5: return (int32_t) (bits == 8 ? aluLogic8(x & y) : aluLogic16(x & y));
	case 6: return (int32_t) (bits == 8 ? aluLogic8(x | y) : aluLogic16(x | y));
	case 7: return (int32_t) (bits == 8 ? aluLogic8(x ^ y) : aluLogic16(x ^ y));
	default: return (int32_t) y;
	}
}

static uint8_t zs(uint32_t r) {
	return (uint8_t) (((r & 0xff) ? 0 : SF_Z) | ((r & 0x80) ? SF_S : 0));
}

// The one-operand operations: 0-7 CLR NEG COM RR RL RRC RLC SRL, 8-13 INC DEC SRA SLL DA SWAP
static uint8_t unary(unsigned op, uint8_t x) {
	uint32_t r;
	uint8_t const keepShift = SF_D | SF_H | SF_B | SF_I;
	switch (op) {
	case 0: return 0;
	case 1:
		r = (uint8_t) -x;
		flags(keepShift, (uint8_t) ((r ? 0 : SF_C | SF_Z) | ((r & 0x80) ? SF_S : 0) | (r == 0x80 ? SF_V : 0)));
		return (uint8_t) r;
	case 2:
		r = (uint8_t) ~x;
		flags(SF_C | keepShift, zs(r));
		return (uint8_t) r;
	case 3: case 5: // RR, RRC
		r = (uint32_t) (x >> 1) | (op == 3 ? (x & 1u) << 7 : (PS1 & SF_C) ? 0x80u : 0);
		flags(keepShift, (uint8_t) (((x & 1) ? SF_C : 0) | zs(r) | ((((x ^ r) & 0x80) && !(r & 0x80)) ? SF_V : 0)));
		return (uint8_t) r;
	case 4: case 6: // RL, RLC
		r = (uint32_t) (x << 1) | (op == 4 ? x >> 7 : (PS1 & SF_C) ? 1u : 0);
		r &= 0xff;
		flags(keepShift, (uint8_t) (((x & 0x80) ? SF_C : 0) | zs(r) | (((x ^ r) & 0x80) ? SF_V : 0)));
		return (uint8_t) r;
	case 7:
		r = x >> 1;
		flags(keepShift, (uint8_t) (((x & 1) ? SF_C : 0) | (r ? 0 : SF_Z)));
		return (uint8_t) r;
	case 8:
		r = (uint8_t) (x + 1);
		flags(SF_C | keepShift, (uint8_t) (zs(r) | (r == 0x80 ? SF_V : 0)));
		return (uint8_t) r;
	case 9:
		r = (uint8_t) (x - 1);
		flags(SF_C | keepShift, (uint8_t) (zs(r) | (r == 0x7f ? SF_V : 0)));
		return (uint8_t) r;
	case 10:
		r = (uint32_t) (x >> 1) | (x & 0x80u);
		flags(keepShift, (uint8_t) (((x & 1) ? SF_C : 0) | zs(r)));
		return (uint8_t) r;
	case 11:
		r = (uint8_t) (x << 1);
		flags(keepShift, (uint8_t) (((x & 0x80) ? SF_C : 0) | zs(r)));
		return (uint8_t) r;
	case 12: { // DA, after an addition or (D set) a subtraction
		uint32_t a = x;
		bool const c = PS1 & SF_C, h = PS1 & SF_H;
		bool carry = false;
		if (PS1 & SF_D) {
			a += c ? (h ? 0x9a : 0xa0) : (h ? 0xfa : 0);
		} else if (c) {
			a += h ? 0x66 : (a & 0x0f) < 10 ? 0x60 : 0x66;
		} else if (h) {
			if ((a & 0xf0) < 0xa0) {
				a += 0x06;
			} else {
				a += 0x66;
				carry = true;
			}
		} else if ((a & 0x0f) < 10) {
			if ((a & 0xf0) >= 0xa0) {
				a += 0x60;
				carry = true;
			}
		} else if ((a & 0xf0) < 0x90) {
			a += 0x06;
		} else {
			a += 0x66;
			carry = true;
		}
		flags((uint8_t) ~(SF_Z | SF_S), (uint8_t) (zs(a) | (carry ? SF_C : 0)));
		return (uint8_t) a;
	}
	case 13: return (uint8_t) (x << 4 | x >> 4);
	}
	return x;
}

static bool condition(unsigned cc) {
	bool const s = PS1 & SF_S, v = PS1 & SF_V, z = PS1 & SF_Z, c = PS1 & SF_C;
	switch (cc & 7) {
	case 0: return cc & 8;              // F, T
	case 1: return (s != v) != !!(cc & 8);        // LT, GE
	case 2: return ((s != v) || z) != !!(cc & 8); // LE, GT
	case 3: return (c || z) != !!(cc & 8);        // ULE, UGT
	case 4: return v != !!(cc & 8);               // OV, NOV
	case 5: return s != !!(cc & 8);               // MI, PL
	case 6: return z != !!(cc & 8);               // Z, NZ
	default: return c != !!(cc & 8);              // C, NC
	}
}

// Operand modes

// A memory operand through a byte register (r): @r, (r)+, n(r) or @n, -(r); the register to load or store
// is the byte's bits 3-5. Byte addresses: the result is in page 0.
static uint16_t modeByte(uint8_t m, int* states, const int timing[5]) {
	uint16_t address = 0;
	uint8_t const r = m & 7;
	switch (m & 0xc0) {
	case 0x00: address = rb(r); *states += timing[0]; break;
	case 0x40: address = rb(r); wb(r, (uint8_t) (address + 1)); *states += timing[1]; break;
	case 0x80:
		address = fetch();
		if (r) {
			address = (uint16_t) (address + rb(r));
		}
		*states += r ? timing[3] : timing[2];
		break;
	case 0xc0: address = rb(r); wb(r, (uint8_t) (address - 1)); *states += timing[4]; break;
	}
	return address;
}

// The same through a register pair (rr), stepping by 'step'
static uint16_t modeWord(uint8_t m, unsigned step, int* states, const int timing[5]) {
	uint16_t address = 0;
	uint8_t const r = pairs[m & 7];
	switch (m & 0xc0) {
	case 0x00: address = rw(r); *states += timing[0]; break;
	case 0x40: address = rw(r); ww(r, (uint16_t) (address + step)); *states += timing[1]; break;
	case 0x80:
		address = fetch16();
		if (m & 7) {
			address = (uint16_t) (address + rw(r));
		}
		*states += (m & 7) ? timing[3] : timing[2];
		break;
	case 0xc0: address = (uint16_t) (rw(r) - step); ww(r, address); *states += timing[4]; break;
	}
	return address;
}

static void call(uint16_t to) {
	push((uint8_t) S.pc);
	push((uint8_t) (S.pc >> 8));
	S.pc = to;
}

static void takeInterrupt(uint16_t vector) {
	push((uint8_t) S.pc);
	push((uint8_t) (S.pc >> 8));
	push(PS1);
	PS1 &= (uint8_t) ~SF_I;
	S.pc = rw(vector);
}

// The requests raised since the last instruction: each sets its flag in IR0/IR1 and is served if its enable
// bit, the interrupt level (PS0's low bits) and the I flag allow, else dropped (its flag stays set).
static void smInterrupts(void) {
	static const struct { uint8_t reg, bit, level; uint16_t vector; } lines[SM_LINES] = {
		[SM_ILL] = { 0, 0, 8, 0x101e }, [SM_DMA] = { 0x12, 0x80, 8, 0x1000 }, [SM_TIM0] = { 0x12, 0x40, 8, 0x1002 },
		[SM_EXT] = { 0x12, 0x10, 7, 0x1006 }, [SM_UART] = { 0x12, 0x08, 6, 0x1008 },
		[SM_LCDC] = { 0x12, 0x01, 5, 0x100e }, [SM_TIM1] = { 0x13, 0x40, 4, 0x1012 },
		[SM_CK] = { 0x13, 0x10, 3, 0x1016 }, [SM_PIO] = { 0x13, 0x04, 2, 0x101a }, [SM_WDT] = { 0, 0, 8, 0x101c },
		[SM_NMI] = { 0, 0, 8, 0x101e },
	};
	if (!S.requests) {
		return;
	}
	for (unsigned line = 0; line < SM_LINES; line++) {
		if (!(S.requests & (1u << line))) {
			continue;
		}
		S.halted = 0;
		if (!lines[line].reg) {
			takeInterrupt(lines[line].vector);
		} else {
			GC_RAM[lines[line].reg] |= lines[line].bit;
			uint8_t const enable = GC_RAM[lines[line].reg - 2];
			if ((enable & lines[line].bit) && (PS0 & 7) < lines[line].level && (PS1 & SF_I)) {
				takeInterrupt(lines[line].vector);
			}
		}
		S.requests &= ~(1u << line);
	}
}

static void smRaise(unsigned line) {
	static const struct { uint8_t reg, bit; } flagsOf[SM_LINES] = {
		[SM_DMA] = { 0x12, 0x80 }, [SM_TIM0] = { 0x12, 0x40 }, [SM_EXT] = { 0x12, 0x10 }, [SM_UART] = { 0x12, 0x08 },
		[SM_LCDC] = { 0x12, 0x01 }, [SM_TIM1] = { 0x13, 0x40 }, [SM_CK] = { 0x13, 0x10 }, [SM_PIO] = { 0x13, 0x04 },
	};
	S.requests |= 1u << line;
	if (flagsOf[line].reg) {
		GC_RAM[flagsOf[line].reg] |= flagsOf[line].bit;
	}
}

static const int timeRmb[5] = { 7, 8, 10, 8, 9 }, timeMovRmb[5] = { 6, 7, 10, 7, 8 }, timeMovMrb[5] = { 8, 8, 10, 9, 9 };
static const int timeRmw[5] = { 8, 13, 15, 11, 13 }, timeMovw[5] = { 11, 16, 14, 18, 16 };

// One instruction (halted: 4 states of waiting): the states it took
static int smStep(void) {
	smInterrupts();
	if (S.halted) {
		return 4;
	}
	uint8_t const op = fetch();
	bool const wideSp = SYS & 0x40;
	int states = 0;
	uint8_t r1, r2, m;
	uint16_t address, v;
	int32_t r;
	if (op < 0x10) { // unary on R; PUSH, POP
		r1 = fetch();
		if (op == 0x0e) {
			push(rb(r1));
			return wideSp ? 12 : 10;
		}
		if (op == 0x0f) {
			wb(r1, pop());
			return wideSp ? 9 : 8;
		}
		static const int t[14] = { 4, 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 7 };
		wb(r1, unary(op, rb(r1)));
		return t[op];
	}
	switch (op) {
	case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
		m = fetch();
		r1 = m, r2 = 0;
		if (!(m & 0xc0)) {
			r1 = (m >> 3) & 7;
			r2 = m & 7;
		}
		r = alu(op & 7, rb(r1), rb(r2), 8);
		if (r >= 0) {
			wb(r1, (uint8_t) r);
		}
		return 5;
	case 0x18: case 0x19: {
		r1 = fetch();
		uint16_t const x = rw(r1);
		uint16_t const y = (uint16_t) (op == 0x18 ? x + 1 : x - 1);
		flags(SF_C | SF_D | SF_H | SF_B | SF_I, (uint8_t) ((y ? 0 : SF_Z) | ((y & 0x8000) ? SF_S : 0) |
			((op == 0x18 ? y == 0x8000 : y == 0x7fff) ? SF_V : 0)));
		ww(r1, y);
		return 8;
	}
	case 0x1a: case 0x1b: { // unary on @r
		static const int t1a[8] = { 7, 8, 7, 7, 7, 7, 7, 6 }, t1b[8] = { 7, 7, 6, 6, 7, 9, 0, 0 };
		m = fetch();
		r1 = m, r2 = 0;
		if (!(m & 0xc0)) {
			r1 = (m >> 3) & 7;
			r2 = m & 7;
		}
		address = rb(r1);
		if (op == 0x1a) {
			wb(address, unary(r2, rb(address)));
			return t1a[r2];
		}
		if (r2 == 6) {
			push(rb(address));
			return wideSp ? 13 : 8;
		}
		if (r2 == 7) {
			wb(address, pop());
			return wideSp ? 12 : 11;
		}
		wb(address, unary(8 + r2, rb(address)));
		return t1b[r2];
	}
	case 0x1c: case 0x1d: case 0x2a: case 0x2b: { // bits at 0xFFnn or n(r)
		m = fetch();
		uint8_t const bit = (uint8_t) (1 << (m & 7)), d = fetch();
		address = (m & 0x38) ? (uint16_t) (d + rb((m >> 3) & 7)) : (uint16_t) (0xff00 + d);
		if (op == 0x1c || op == 0x1d) {
			wb(address, op == 0x1c ? (uint8_t) (rb(address) & ~bit) : (uint8_t) (rb(address) | bit));
			return (m & 0x38) ? 8 : 12;
		}
		int8_t const offset = (int8_t) fetch();
		bool const set = rb(address) & bit;
		if (set == (op == 0x2b)) {
			S.pc = (uint16_t) (S.pc + offset);
			states = 14;
		} else {
			states = 10;
		}
		return states + ((m & 0x38) ? 0 : 2);
	}
	case 0x1e:
		r1 = fetch();
		push(rb((uint16_t) (r1 + 1)));
		push(rb(r1));
		return wideSp ? 12 : 9;
	case 0x1f:
		r1 = fetch();
		wb(r1, pop());
		wb((uint16_t) (r1 + 1), pop());
		return wideSp ? 12 : 13;
	case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27: case 0x28:
		m = fetch();
		address = modeByte(m, &states, op == 0x28 ? timeMovRmb : timeRmb);
		r1 = (m >> 3) & 7;
		r = alu(op & 0x0f, rb(r1), rb(address), 8);
		if (r >= 0) {
			wb(r1, (uint8_t) r);
		}
		return states;
	case 0x29:
		m = fetch();
		address = modeByte(m, &states, timeMovMrb);
		wb(address, rb((m >> 3) & 7));
		return states;
	case 0x2c:
		r1 = fetch();
		v = rw(r1);
		ww(r1, (v & 0x80) ? (uint16_t) (v | 0xff00) : (uint16_t) (v & 0x00ff));
		return 6;
	case 0x2e:
		PS0 = fetch();
		return 4;
	case 0x2f:
		r1 = fetch(); // the register, then the mask
		r2 = fetch();
		flags((uint8_t) ~(SF_V | SF_Z), (rb(r1) & r2) ? 0 : SF_Z);
		return 6;
	case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0x38:
		m = fetch();
		address = modeWord(m, 1, &states, timeRmw);
		r1 = (m >> 3) & 7;
		r = alu(op & 0x0f, rb(r1), rb(address), 8);
		if (r >= 0) {
			wb(r1, (uint8_t) r);
		}
		return states;
	case 0x39:
		m = fetch();
		address = modeWord(m, 1, &states, timeRmw);
		wb(address, rb((m >> 3) & 7));
		return states;
	case 0x3a: case 0x3b:
		m = fetch();
		address = modeWord(m, 2, &states, timeMovw);
		r1 = pairs[(m >> 3) & 7];
		if (op == 0x3a) {
			ww(r1, rw(address));
		} else {
			ww(address, rw(r1));
		}
		return states;
	case 0x3c:
		m = fetch();
		r1 = m, r2 = 0;
		if (!(m & 0xc0)) {
			r1 = pairs[(m >> 3) & 7];
			r2 = pairs[m & 7];
		}
		ww(r1, rw(r2));
		return 7;
	case 0x3e: case 0x3f: { // JMP, CALL through RR, @ww or ww(r)
		m = fetch();
		uint16_t to = 0;
		if (!(m & 0xc0)) {
			to = rw(pairs[m & 7]);
			states = op == 0x3e ? 7 : (wideSp ? 14 : 11);
		} else if ((m & 0xc0) == 0x40) {
			to = fetch16();
			if (m & 0x38) {
				to = (uint16_t) (to + rb((m >> 3) & 7));
			}
			to = rw(to);
			states = op == 0x3e ? ((m & 0x38) ? 19 : 15) : (m & 0x38) ? (wideSp ? 26 : 23) : (wideSp ? 22 : 19);
		} else {
			states = 4;
		}
		if (op == 0x3e) {
			S.pc = to;
		} else {
			call(to);
		}
		return states;
	}
	case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: case 0x48:
		r2 = fetch();
		r1 = fetch();
		r = alu(op & 0x0f, rb(r1), rb(r2), 8);
		if (r >= 0) {
			wb(r1, (uint8_t) r);
		}
		return 6;
	case 0x49:
		call(fetch16());
		return wideSp ? 12 : 10;
	case 0x4a:
		r2 = fetch();
		r1 = fetch();
		ww(r1, rw(r2));
		return 8;
	case 0x4b:
		r1 = fetch();
		ww(r1, fetch16());
		return 9;
	case 0x4c: case 0x4d: { // MULT: the pair's low byte times the operand
		r2 = fetch();
		r1 = fetch();
		uint16_t const p = (uint16_t) (rb(r1 | 1) * (op == 0x4c ? rb(r2) : r2));
		ww(r1, p);
		flags((uint8_t) ~(SF_Z | SF_V), p ? 0 : SF_Z);
		return 24;
	}
	case 0x4e: { // BMOV between a bit and the B flag
		r2 = fetch();
		r1 = fetch();
		uint8_t const bit = (uint8_t) (1 << (r2 & 7));
		if ((r2 & 0xc0) == 0x40) {
			wb(r1, (PS1 & SF_B) ? (uint8_t) (rb(r1) | bit) : (uint8_t) (rb(r1) & ~bit));
		} else if (!(r2 & 0xc0)) {
			flags(SF_C | SF_S | SF_D | SF_H | SF_I, (rb(r1) & bit) ? SF_B : SF_Z);
		}
		return 6;
	}
	case 0x4f: { // BCMP, BAND, BOR, BXOR with the B flag
		r2 = fetch();
		r1 = fetch();
		uint8_t const x = rb(r1) & (1 << (r2 & 7)), y = (uint8_t) (((PS1 & SF_B) >> 1) << (r2 & 7));
		switch (r2 & 0xc0) {
		case 0x00: flags((uint8_t) ~(SF_Z | SF_V), x == y ? SF_Z : 0); break;
		case 0x40: flags((uint8_t) ~(SF_Z | SF_V | SF_B), (x & y) ? SF_B : SF_Z); break;
		case 0x80: flags((uint8_t) ~(SF_Z | SF_V | SF_B), (x | y) ? SF_B : SF_Z); break;
		default: flags((uint8_t) ~(SF_Z | SF_V | SF_B), (x ^ y) ? SF_B : SF_Z); break;
		}
		return 6;
	}
	case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: case 0x58:
		r2 = fetch();
		r1 = fetch();
		r = alu(op & 0x0f, rb(r1), r2, 8);
		if (r >= 0) {
			wb(r1, (uint8_t) r);
		}
		return 6;
	case 0x5a: case 0x5b: { // CMP or MOV an immediate with memory through a register's register
		r2 = fetch();
		r1 = fetch();
		uint8_t const reg = r2 & 7;
		uint8_t target = 0;
		states = op == 0x5a ? 7 : 6;
		switch (r2 & 0xc0) {
		case 0x00: target = op == 0x5a ? rb(reg) : rb(rb(reg)); break;
		case 0x40: target = rb(reg); wb(reg, (uint8_t) (target + 1)); break;
		case 0x80: {
			uint8_t const offset = r1;
			r1 = fetch();
			uint16_t const at = (uint16_t) (offset + rb(reg));
			target = op == 0x5a ? (uint8_t) at : rb(at);
			states += 4;
			if (op == 0x5a) {
				aluSub(rb(at), r1, 0, 8, true);
				return states;
			}
			break;
		}
		default: target = (uint8_t) (rb(reg) - 1); wb(reg, target); break;
		}
		if (op == 0x5a) {
			aluSub(rb(target), r1, 0, 8, true);
		} else {
			wb(target, r1);
		}
		return states;
	}
	case 0x5c: { // DIV RR by a pair's low byte, the remainder to its high byte
		r2 = fetch();
		r1 = fetch();
		uint8_t const d = rb((uint16_t) (r2 + 1));
		PS1 &= (uint8_t) ~(SF_Z | SF_V);
		if (d) {
			uint16_t const n = rw(r1);
			wb(r2, (uint8_t) (n % d));
			ww(r1, (uint16_t) (n / d));
			PS1 |= (n / d) ? 0 : SF_Z;
		} else {
			PS1 |= SF_V;
		}
		return 47;
	}
	case 0x5d:
		r2 = fetch();
		r1 = fetch();
		PS1 &= (uint8_t) ~(SF_Z | SF_V);
		if (r2) {
			uint16_t const q = (uint16_t) (rw(r1) / r2);
			ww(r1, q);
			PS1 |= q ? 0 : SF_Z;
		} else {
			PS1 |= SF_V;
		}
		return 44;
	case 0x5e: case 0x5f: { // MOVM: keep the masked bits, OR in the rest
		r1 = fetch();
		uint8_t const mask = fetch();
		r2 = fetch();
		wb(r1, (uint8_t) ((rb(r1) & mask) | (op == 0x5e ? rb(r2) : r2)));
		return op == 0x5e ? 9 : 8;
	}
	case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
		r2 = fetch();
		r1 = fetch();
		r = alu(op & 7, rw(r1), rw(r2), 16);
		if (r >= 0) {
			ww(r1, (uint16_t) r);
		}
		return (op & 7) >= 5 ? 14 : (op & 7) ? 10 : 9;
	case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e: case 0x6f:
		r1 = fetch();
		v = fetch16();
		r = alu(op & 7, rw(r1), v, 16);
		if (r >= 0) {
			ww(r1, (uint16_t) r);
		}
		return (op & 7) >= 5 ? 13 : (op & 7) ? 10 : 9;
	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77: { // DBNZ
		int8_t const offset = (int8_t) fetch();
		uint8_t const count = (uint8_t) (rb(op & 7) - 1);
		wb(op & 7, count);
		if (count) {
			S.pc = (uint16_t) (S.pc + offset);
			return 10;
		}
		return 6;
	}
	case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:
		ww(pairs[op & 7], fetch16());
		return 6;
	}
	if (op < 0x90) { // BBC, BBS R,#b
		r1 = fetch();
		int8_t const offset = (int8_t) fetch();
		bool const set = rb(r1) & (1 << (op & 7));
		if (set == (op >= 0x88)) {
			S.pc = (uint16_t) (S.pc + offset);
			return 10;
		}
		return 6;
	}
	if (op < 0xa0) { // JMP cc
		address = fetch16();
		if (condition(op & 0x0f)) {
			S.pc = address;
		}
		return 6;
	}
	if (op < 0xb0) { // BCLR, BSET R,#b
		r1 = fetch();
		uint8_t const bit = (uint8_t) (1 << (op & 7));
		wb(r1, op < 0xa8 ? (uint8_t) (rb(r1) & ~bit) : (uint8_t) (rb(r1) | bit));
		return 4;
	}
	if (op < 0xc0) { // MOV r,R and R,r
		r2 = fetch();
		if (op < 0xb8) {
			wb(op & 7, rb(r2));
		} else {
			wb(r2, rb(op & 7));
		}
		return 4;
	}
	if (op < 0xd0) { // MOV r,#i; MOV IE0..P3,#i
		uint8_t const i = fetch();
		wb(op < 0xc8 ? op & 7 : 0x10 + (op & 7), i);
		return 4;
	}
	if (op < 0xe0) { // BR cc
		int8_t const offset = (int8_t) fetch();
		if (condition(op & 0x0f)) {
			S.pc = (uint16_t) (S.pc + offset);
			return 8;
		}
		return 4;
	}
	if (op < 0xf0) { // CALS 0x1n00 + i
		uint8_t const low = fetch();
		call((uint16_t) (0x1000 + ((op & 0x0f) << 8) + low));
		return wideSp ? 12 : 9;
	}
	switch (op) {
	case 0xf1: S.halted = 1; return 2;
	case 0xf8: {
		uint8_t const high = pop();
		S.pc = (uint16_t) (high << 8 | pop());
		return wideSp ? 10 : 8;
	}
	case 0xf9: {
		uint8_t const ps1 = pop();
		uint8_t const high = pop();
		S.pc = (uint16_t) (high << 8 | pop());
		PS1 = ps1;
		return wideSp ? 12 : 10;
	}
	case 0xfa: PS1 &= (uint8_t) ~SF_C; return 2;
	case 0xfb: PS1 ^= SF_C; return 2;
	case 0xfc: PS1 |= SF_C; return 2;
	case 0xfd: PS1 |= SF_I; return 2;
	case 0xfe: PS1 &= (uint8_t) ~SF_I; return 2;
	}
	// STOP, NOP and the opcodes with no known use (0x2D, 0x3D, 0x59, 0xF2-0xF7)
	if (op != 0xf0 && op != 0xff) {
		SM_UNKNOWN();
	}
	return op == 0x2d || op == 0x3d ? 4 : 2;
}

static void smPower(void) {
	memset(S.bank, 0, sizeof S.bank);
	S.pc = 0x1020;
	S.halted = 0;
	S.requests = 0;
}
