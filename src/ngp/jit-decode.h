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
};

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
};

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
	if ((op >= 0xc8 && op <= 0xcf) || (op >= 0xd8 && op <= 0xdf) || (op >= 0xe8 && op <= 0xef)) {
		unsigned const size = op < 0xd0 ? 1 : op < 0xe0 ? 2 : 4;
		return decodeRegisterOps(in, size, decodeR3(size, op), address + 1, rfp);
	}
	return false;
}

// Instructions after which the block can't go on: those that always branch.
static inline bool instEnds(const struct Inst* in) {
	return in->kind == K_JP || (in->kind == K_JR && in->cond == 8);
}

#endif
