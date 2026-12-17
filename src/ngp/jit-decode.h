/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#ifndef ARQPCKT_NGP_JIT_DECODE_H
#define ARQPCKT_NGP_JIT_DECODE_H

// The instructions compiled code runs itself, decoded as tlcs900.inc decodes them: those that reach
// nothing but registers, and the branches whose targets are in their code. Anything else ends a block and
// is the interpreter's. What each costs and how long it is come from the probe, which checks the length.

enum InstKind {
	K_NOP,
	K_CARRY,  // RCF SCF CCF ZCF: alu 0-3
	K_JP,     // to target
	K_JR,     // JR and JRL cc, to target
	K_DJNZ,   // reg of size counted down, to target while not 0
	K_LDI,    // reg = imm
	K_LDR,    // reg = src
	K_ALU,    // reg op= src or imm
	K_INC,    // reg += imm (flags for a byte)
	K_DEC,
	K_SCC,    // reg = cond
	K_EXTZ,
	K_EXTS,
	K_CPL,
	K_NEG,
	K_RES,    // reg's bit imm
	K_SET,
	K_CHG,
	K_BIT,
	K_EX,     // reg and src swapped
	// With a memory operand in the console's RAM (mem: its mode below)
	K_MLD,    // reg = mem
	K_MALU,   // reg op= mem
	K_MALUW,  // mem op= src or imm
	K_MINC,   // mem += imm, with flags
	K_MDEC,
	K_MST,    // mem = src or imm
	K_LDA,    // reg = the address (no access)
	// The stack (mem: XSP stepped down before a push, up after a pop)
	K_PUSH,   // src pushed
	K_POP,    // reg popped
	K_CALL,   // the next instruction's address pushed, to target
	K_RET,    // to the address popped
	K_MSHIFT, // mem shifted by 1 (alu: RLC RRC RL RR SLA SRA SLL SRL), with flags
	K_MBIT,   // RES SET CHG BIT TSET (alu 0-4) of mem's bit imm
	K_JPC,    // to target if cond holds (target a constant)
	K_CALLC,  // as CALL, if cond holds
	K_RETC,   // as RET, if cond holds
	K_RETI,   // SR and the address popped, INTNEST counted down
	K_MPUSH,  // mem (a constant address) pushed
	K_MLDM,   // (target) = mem
};

enum { BIT_RES, BIT_SET, BIT_CHG, BIT_BIT, BIT_TSET };

// A memory operand's address: a long register's (XRR), with a displacement (XRR+d), a constant, or a
// register's stepped down before (-XRR) or up after (XRR+)
enum { MEM_NONE, MEM_REG, MEM_REGD, MEM_ABS, MEM_PRE, MEM_POST };

enum { OP_ADD, OP_ADC, OP_SUB, OP_SBC, OP_AND, OP_XOR, OP_OR, OP_CP };

struct Inst {
	uint32_t address;
	uint32_t target;
	uint32_t imm;
	uint8_t length;
	uint8_t op;
	uint8_t kind;
	uint8_t size;
	uint8_t alu;
	uint8_t cond;
	// Register ids (tlcs900.inc's): the target, and a register source
	uint8_t reg, src;
	bool srcImm;
	// The memory operand
	uint8_t mem, memReg, memSize, memStep;
	uint32_t memDisp;
	// A constant address outside the console's RAM: the access is the bus's (compiled code makes the
	// instruction's clock steps one by one, and the block ends after it)
	bool memSlow;
};

// Instructions whose one operand's access (a read, a write, or a read then a write) may go through the
// bus: those outside the console's RAM
static inline bool slowCapable(const struct Inst* in) {
	switch (in->kind) {
	case K_MLD:
	case K_MALU:
	case K_MALUW:
	case K_MINC:
	case K_MDEC:
	case K_MST:
	case K_MSHIFT:
	case K_MBIT:
	case K_MLDM:
		return true;
	default:
		return false;
	}
}

static inline bool memInRam(uint32_t address, unsigned size) {
	return address >= 0x4000 && address + size - 1 <= 0x6fff;
}

// Where the probe puts a register-based operand (jit.c), whose odd address compiled code counts as it
// runs: a constant address there is left to the interpreter, so as not to be taken for one
#define PROBE_AT 0x5000u
static inline bool nearProbe(uint32_t address) {
	return address + 16 >= PROBE_AT && address < PROBE_AT + 16;
}

// A register of size bytes by its 3-bit code, as tlcsR3_.
static inline unsigned decodeR3(unsigned size, unsigned code) {
	static const uint8_t bytes[8] = { 0xe1, 0xe0, 0xe5, 0xe4, 0xe9, 0xe8, 0xed, 0xec };
	return size == 1 ? bytes[code & 7] : 0xe0 + 4 * (code & 7);
}

// A register's place in struct Tlcs900 for a block's bank, or -1 for an id that is no register (which the
// interpreter reads as 0). A word's id is taken without its low bit, a long's without its low two.
static inline int registerOffset(unsigned id, unsigned size, unsigned rfp) {
	id = size == 1 ? id : size == 2 ? id & ~1u : id & ~3u;
	if (id < 0x40) {
		return (int) (offsetof(struct Tlcs900, bank) + (id >> 4) * 16 + (id & 15));
	}
	if (id >= 0xf0) {
		return (int) (offsetof(struct Tlcs900, x) + (id & 15));
	}
	if (id >= 0xe0) {
		return (int) (offsetof(struct Tlcs900, bank) + (rfp & 3) * 16 + (id & 15));
	}
	if (id >= 0xd0) {
		return (int) (offsetof(struct Tlcs900, bank) + ((rfp - 1) & 3) * 16 + (id & 15));
	}
	return -1;
}

static inline uint32_t decodeSigned(unsigned size, uint32_t value) {
	return size == 1 ? (uint32_t) (int32_t) (int8_t) value : size == 2 ? (uint32_t) (int32_t) (int16_t) value : value;
}

// A stack access of size bytes: a push steps XSP down first, a pop up after.
static __attribute__((unused)) void decodeStack(struct Inst* in, bool push, unsigned size) {
	in->mem = push ? MEM_PRE : MEM_POST;
	in->memReg = 0xfc;
	in->memStep = (uint8_t) size;
	in->memSize = (uint8_t) size;
}

// The operations after a register prefix (tlcsRegisterOps_), the register's id given; at holds the
// address of the operation's byte. False for one compiled code doesn't run.
static __attribute__((unused)) bool decodeRegisterOps(struct Inst* in, unsigned size, unsigned id, uint32_t at, unsigned rfp) {
	unsigned const data = ngpCodePeek(at);
	unsigned const r3 = decodeR3(size, data);
	unsigned length = at + 1 - in->address;
	in->size = (uint8_t) size;
	in->reg = (uint8_t) id;
	if (registerOffset(id, size, rfp) < 0) {
		return false;
	}
	uint32_t imm = 0;
	for (unsigned n = 0; n < size; ++n) {
		imm |= (uint32_t) ngpCodePeek(at + 1 + n) << 8 * n;
	}
	switch (data) {
	case 0x04:
	case 0x05:
		// PUSH r and POP r (not POP of XSP, which leaves what it popped plus its size)
		if (data == 0x05 && registerOffset(id, size, rfp) >= registerOffset(0xfc, 4, rfp)) {
			return false;
		}
		in->kind = data == 0x04 ? K_PUSH : K_POP;
		in->src = (uint8_t) id;
		decodeStack(in, data == 0x04, size);
		break;
	case 0x03:
		in->kind = K_LDI;
		in->imm = imm;
		length += size;
		break;
	case 0x06:
	case 0x07:
		if (size == 4) {
			return false;
		}
		in->kind = data == 0x06 ? K_CPL : K_NEG;
		break;
	case 0x12:
	case 0x13:
		if (size == 1) {
			return false;
		}
		in->kind = data == 0x12 ? K_EXTZ : K_EXTS;
		break;
	case 0x1c:
		if (size == 4) {
			return false;
		}
		in->kind = K_DJNZ;
		length += 1;
		in->target = (in->address + length + decodeSigned(1, ngpCodePeek(at + 1))) & 0xffffff;
		break;
	case 0x30:
	case 0x31:
	case 0x32:
	case 0x33:
		if (size == 4) {
			return false;
		}
		in->kind = data == 0x30 ? K_RES : data == 0x31 ? K_SET : data == 0x32 ? K_CHG : K_BIT;
		in->imm = ngpCodePeek(at + 1);
		length += 1;
		break;
	default:
		if (data >= 0x60 && data <= 0x6f) {
			in->kind = data < 0x68 ? K_INC : K_DEC;
			in->imm = data & 7 ? data & 7 : 8;
			break;
		}
		if (data >= 0x70 && data <= 0x7f) {
			if (size == 4) {
				return false;
			}
			in->kind = K_SCC;
			in->cond = data & 15;
			break;
		}
		if (data >= 0xc8 && data <= 0xcf) {
			in->kind = K_ALU;
			in->alu = data & 7;
			in->srcImm = true;
			in->imm = imm;
			length += size;
			break;
		}
		if (data >= 0x80 && data < 0xf8) {
			unsigned const group = data & 0xf8;
			// The register forms: R (r3) op= r, but for LD r,R and the immediates
			switch (group) {
			case 0x80: in->alu = OP_ADD; break;
			case 0x90: in->alu = OP_ADC; break;
			case 0xa0: in->alu = OP_SUB; break;
			case 0xb0: in->alu = OP_SBC; break;
			case 0xc0: in->alu = OP_AND; break;
			case 0xd0: in->alu = OP_XOR; break;
			case 0xe0: in->alu = OP_OR; break;
			case 0xf0: in->alu = OP_CP; break;
			case 0x88: // LD R,r
				in->kind = K_LDR;
				in->reg = (uint8_t) r3;
				in->src = (uint8_t) id;
				in->length = (uint8_t) length;
				return true;
			case 0x98: // LD r,R
				in->kind = K_LDR;
				in->src = (uint8_t) r3;
				in->length = (uint8_t) length;
				return true;
			case 0xa8: // LD r,#3
				in->kind = K_LDI;
				in->imm = data & 7;
				in->length = (uint8_t) length;
				return true;
			case 0xb8: // EX R,r
				if (size == 4) {
					return false;
				}
				in->kind = K_EX;
				in->reg = (uint8_t) r3;
				in->src = (uint8_t) id;
				in->length = (uint8_t) length;
				return true;
			case 0xd8: // CP r,#3
				if (size == 4) {
					return false;
				}
				in->kind = K_ALU;
				in->alu = OP_CP;
				in->srcImm = true;
				in->imm = data & 7;
				in->length = (uint8_t) length;
				return true;
			default:
				return false;
			}
			in->kind = K_ALU;
			in->reg = (uint8_t) r3;
			in->src = (uint8_t) id;
			break;
		}
		return false;
	}
	in->length = (uint8_t) length;
	return true;
}

// The operation after a source-memory prefix (tlcsSourceMemoryOps_); at holds its byte's address.
static __attribute__((unused)) bool decodeSourceOps(struct Inst* in, unsigned size, uint32_t at, unsigned rfp) {
	unsigned const data = ngpCodePeek(at);
	unsigned length = at + 1 - in->address;
	in->size = (uint8_t) size;
	in->memSize = (uint8_t) size;
	in->reg = (uint8_t) decodeR3(size, data);
	uint32_t imm = 0;
	for (unsigned n = 0; n < size; ++n) {
		imm |= (uint32_t) ngpCodePeek(at + 1 + n) << 8 * n;
	}
	unsigned const group = data & 0xf8;
	static const uint8_t alus[8] = { OP_ADD, OP_ADC, OP_SUB, OP_SBC, OP_AND, OP_XOR, OP_OR, OP_CP };
	if (group == 0x20) {
		in->kind = K_MLD;
	} else if (data >= 0x38 && data <= 0x3f) {
		if (size == 4) {
			return false;
		}
		in->kind = K_MALUW;
		in->alu = data & 7;
		in->srcImm = true;
		in->imm = imm;
		length += size;
	} else if (group == 0x60 || group == 0x68) {
		if (size == 4) {
			return false;
		}
		in->kind = group == 0x60 ? K_MINC : K_MDEC;
		in->imm = data & 7 ? data & 7 : 8;
	} else if (group == 0x78) {
		if (size == 4) {
			return false;
		}
		in->kind = K_MSHIFT;
		in->alu = data & 7;
	} else if (data == 0x04) {
		// PUSH (mem), of a constant address (the stack's is the access compiled code checks as it runs)
		if (size == 4 || in->mem != MEM_ABS) {
			return false;
		}
		in->kind = K_MPUSH;
		in->reg = 0;
	} else if (data == 0x19) {
		// LD (nn),(mem)
		if (size == 4) {
			return false;
		}
		in->kind = K_MLDM;
		in->target = ngpCodePeek(at + 1) | ngpCodePeek(at + 2) << 8;
		in->reg = 0;
		length += 2;
		if (!memInRam(in->target, size) || nearProbe(in->target)) {
			return false;
		}
	} else if (data >= 0x80) {
		in->alu = alus[(data - 0x80) >> 4];
		if (data & 8) {
			in->kind = K_MALUW;
			in->src = in->reg;
		} else {
			in->kind = K_MALU;
		}
	} else {
		return false;
	}
	if (registerOffset(in->reg, size, rfp) < 0) {
		return false;
	}
	in->length = (uint8_t) length;
	return true;
}

// The operation after a target-memory prefix (tlcsTargetMemory_).
static __attribute__((unused)) bool decodeTargetOps(struct Inst* in, uint32_t at, unsigned rfp) {
	unsigned const data = ngpCodePeek(at);
	unsigned length = at + 1 - in->address;
	if (data == 0x00 || data == 0x02) {
		in->kind = K_MST;
		in->size = in->memSize = data == 0 ? 1 : 2;
		in->srcImm = true;
		in->imm = ngpCodePeek(at + 1) | (data ? ngpCodePeek(at + 2) << 8 : 0);
		length += in->size;
	} else if ((data & 0xf0) == 0x20 || (data & 0xf8) == 0x30) {
		in->kind = K_LDA;
		in->size = data < 0x30 ? 2 : 4;
		in->reg = (uint8_t) decodeR3(in->size, data);
		in->memSize = 0;
		if (data >= 0x28 && data < 0x30) {
			return false;
		}
	} else if (data >= 0x40 && data < 0x68 && (data & 0xf8) != 0x48 && (data & 0xf8) != 0x58) {
		in->kind = K_MST;
		in->size = in->memSize = data < 0x50 ? 1 : data < 0x60 ? 2 : 4;
		in->src = (uint8_t) decodeR3(in->size, data);
	} else if (data >= 0xa8 && data < 0xd0) {
		static const uint8_t ops[5] = { BIT_TSET, BIT_RES, BIT_SET, BIT_CHG, BIT_BIT };
		in->kind = K_MBIT;
		in->alu = ops[(data - 0xa8) >> 3];
		in->imm = data & 7;
		in->size = in->memSize = 1;
	} else if (data >= 0xd0 && data < 0xf0 && in->mem == MEM_ABS) {
		// JP cc and CALL cc to a constant address (T: always)
		in->kind = data < 0xe0 ? K_JPC : K_CALLC;
		in->cond = data & 15;
		in->target = in->memDisp & 0xffffff;
		in->mem = MEM_NONE;
		if (in->kind == K_CALLC) {
			decodeStack(in, true, 4);
		}
		if (in->cond == 0) {
			return false;
		}
	} else if (data >= 0xf0 && in->op == 0xb0) {
		// RET cc (its first byte 0xb0)
		in->kind = K_RETC;
		in->cond = data & 15;
		in->target = in->address;
		decodeStack(in, false, 4);
		if (in->cond == 0) {
			return false;
		}
	} else {
		return false;
	}
	if ((in->kind == K_MST && !in->srcImm) || in->kind == K_LDA) {
		if (registerOffset(in->kind == K_LDA ? in->reg : in->src, in->size, rfp) < 0) {
			return false;
		}
	}
	in->length = (uint8_t) length;
	return true;
}

// A memory prefix's address (first byte op, at its address): false for the indexed modes and the like.
// at is left at the operation's byte.
static __attribute__((unused)) bool decodeMemory(struct Inst* in, unsigned op, uint32_t* at, unsigned rfp) {
	uint32_t const address = in->address;
	unsigned const low = op & 0x0f;
	if (op < 0xc0 || (op >= 0xb0 && op < 0xc0)) {
		// (XRR) and (XRR+d)
		in->memReg = (uint8_t) decodeR3(4, op);
		if (low & 8) {
			in->mem = MEM_REGD;
			in->memDisp = decodeSigned(1, ngpCodePeek(address + 1));
			*at = address + 2;
		} else {
			in->mem = MEM_REG;
			*at = address + 1;
		}
		return registerOffset(in->memReg, 4, rfp) >= 0;
	}
	switch (low) {
	case 0:
		in->mem = MEM_ABS;
		in->memDisp = ngpCodePeek(address + 1);
		*at = address + 2;
		return true;
	case 1:
		in->mem = MEM_ABS;
		in->memDisp = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8;
		*at = address + 3;
		return true;
	case 2:
		in->mem = MEM_ABS;
		in->memDisp = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8 | (uint32_t) ngpCodePeek(address + 3) << 16;
		*at = address + 4;
		return true;
	case 4:
	case 5: {
		unsigned const id = ngpCodePeek(address + 1);
		in->mem = low == 4 ? MEM_PRE : MEM_POST;
		in->memReg = (uint8_t) (id & ~3u);
		in->memStep = (uint8_t) ((id & 3) == 3 ? 0 : 1u << (id & 3));
		*at = address + 2;
		return registerOffset(in->memReg, 4, rfp) >= 0;
	}
	default:
		return false;
	}
}

// The instruction at an address for a block's bank; false for one compiled code doesn't run.
static __attribute__((unused)) bool decodeInst(struct Inst* in, uint32_t address, unsigned rfp) {
	memset(in, 0, sizeof(*in));
	in->address = address;
	unsigned const op = ngpCodePeek(address);
	in->op = (uint8_t) op;
	switch (op) {
	case 0x00:
		in->kind = K_NOP;
		in->length = 1;
		return true;
	case 0x10:
	case 0x11:
	case 0x12:
	case 0x13:
		in->kind = K_CARRY;
		in->alu = op & 3;
		in->length = 1;
		return true;
	case 0x1a:
		in->kind = K_JP;
		in->length = 3;
		in->target = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8;
		return true;
	case 0x1b:
		in->kind = K_JP;
		in->length = 4;
		in->target = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8 | (uint32_t) ngpCodePeek(address + 3) << 16;
		return true;
	case 0x0e:
		// (its target is where the probe makes the return go: its own address, in the code's region)
		in->kind = K_RET;
		in->length = 1;
		in->target = address;
		decodeStack(in, false, 4);
		return true;
	case 0x07:
		in->kind = K_RETI;
		in->length = 1;
		in->target = address;
		decodeStack(in, false, 6);
		return true;
	case 0x1c:
	case 0x1d:
		in->kind = K_CALL;
		in->length = op == 0x1c ? 3 : 4;
		in->target = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8 | (op == 0x1d ? (uint32_t) ngpCodePeek(address + 3) << 16 : 0);
		decodeStack(in, true, 4);
		return true;
	case 0x1e:
		in->kind = K_CALL;
		in->length = 3;
		in->target = (address + 3 + decodeSigned(2, ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8)) & 0xffffff;
		decodeStack(in, true, 4);
		return true;
	case 0xc7:
		return decodeRegisterOps(in, 1, ngpCodePeek(address + 1), address + 2, rfp);
	case 0xd7:
		return decodeRegisterOps(in, 2, ngpCodePeek(address + 1), address + 2, rfp);
	case 0xe7:
		return decodeRegisterOps(in, 4, ngpCodePeek(address + 1), address + 2, rfp);
	default:
		break;
	}
	if (op >= 0x20 && op <= 0x27) {
		in->kind = K_LDI;
		in->size = 1;
		in->reg = (uint8_t) decodeR3(1, op);
		in->imm = ngpCodePeek(address + 1);
		in->length = 2;
		return true;
	}
	if (op >= 0x30 && op <= 0x37) {
		in->kind = K_LDI;
		in->size = 2;
		in->reg = (uint8_t) decodeR3(2, op);
		in->imm = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8;
		in->length = 3;
		return true;
	}
	if ((op >= 0x28 && op <= 0x2f) || (op >= 0x38 && op <= 0x3f) || (op >= 0x48 && op <= 0x4f) || (op >= 0x58 && op <= 0x5f)) {
		// PUSH.W rr, PUSH.L XRR, POP.W RR, POP.L XRR (not a pop of SP or XSP, which leaves what it popped
		// plus its size)
		bool const push = op < 0x40;
		unsigned const size = (op & 0xf0) == 0x20 || (op & 0xf0) == 0x40 ? 2 : 4;
		if (!push && (op & 7) == 7) {
			return false;
		}
		in->kind = push ? K_PUSH : K_POP;
		in->size = (uint8_t) size;
		in->reg = in->src = (uint8_t) decodeR3(size, op);
		in->length = 1;
		decodeStack(in, push, size);
		return true;
	}
	if (op >= 0x40 && op <= 0x47) {
		in->kind = K_LDI;
		in->size = 4;
		in->reg = (uint8_t) decodeR3(4, op);
		in->imm = ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8 | (uint32_t) ngpCodePeek(address + 3) << 16 |
			(uint32_t) ngpCodePeek(address + 4) << 24;
		in->length = 5;
		return true;
	}
	if (op >= 0x60 && op <= 0x7f) {
		in->kind = K_JR;
		in->cond = op & 15;
		if (op < 0x70) {
			in->length = 2;
			in->target = (address + 2 + decodeSigned(1, ngpCodePeek(address + 1))) & 0xffffff;
		} else {
			in->length = 3;
			in->target = (address + 3 + decodeSigned(2, ngpCodePeek(address + 1) | ngpCodePeek(address + 2) << 8)) & 0xffffff;
		}
		return true;
	}
	if ((op >= 0x80 && op <= 0xbf) || ((op & 0xcf) >= 0xc0 && (op & 0x0f) <= 5 && (op & 0x0f) != 3 && op < 0xf6)) {
		// src (mem) for 0x80-0xaf and 0xc0-0xe5, dst (mem) for 0xb0-0xbf and 0xf0-0xf5
		bool const target = (op >= 0xb0 && op <= 0xbf) || op >= 0xf0;
		uint32_t at;
		if (!decodeMemory(in, op, &at, rfp)) {
			return false;
		}
		bool ok;
		if (target) {
			ok = decodeTargetOps(in, at, rfp);
		} else {
			unsigned const size = op < 0xc0 ? 1u << (op >> 4 & 3) : 1u << ((op >> 4) - 0xc);
			ok = decodeSourceOps(in, size, at, rfp);
		}
		if (!ok) {
			return false;
		}
		if (in->mem == MEM_ABS && in->kind != K_LDA && (!memInRam(in->memDisp, in->memSize) || nearProbe(in->memDisp))) {
			if (!slowCapable(in) || memInRam(in->memDisp, in->memSize) || (in->memDisp & 0xffffff) + in->memSize > 0x1000000) {
				return false;
			}
			in->memSlow = true;
		}
		return true;
	}
	if ((op >= 0xc8 && op <= 0xcf) || (op >= 0xd8 && op <= 0xdf) || (op >= 0xe8 && op <= 0xef)) {
		unsigned const size = op < 0xd0 ? 1 : op < 0xe0 ? 2 : 4;
		return decodeRegisterOps(in, size, decodeR3(size, op), address + 1, rfp);
	}
	return false;
}

// Instructions after which the block can't go on: those that always branch.
static inline bool instEnds(const struct Inst* in) {
	return in->kind == K_JP || in->kind == K_CALL || in->kind == K_RET || in->kind == K_RETI || (in->kind == K_JR && in->cond == 8) ||
		((in->kind == K_JPC || in->kind == K_CALLC || in->kind == K_RETC) && in->cond == 8);
}

#endif
