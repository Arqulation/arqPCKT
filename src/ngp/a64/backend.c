/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#include "../jit-internal.h"

#if NGP_JIT_BACKEND && defined(__aarch64__)

#include "a64/emit.h"

// The AArch64 backend, as arqGB's a64/backend.c: x19 holds the CPU's registers (struct Tlcs900), w20 the
// clocks counted, up from minus those the block may count, x21 what compiled code shares with the run
// loop. The CPU's registers and flags stay in memory: a block's bank is fixed by its key, so each is a
// load or store at a constant offset. w0-w7 are scratch.

enum {
	R_CPU = 19,
	R_CYC = 20,
	R_SHARED = 21,
	// The console's RAM, less 0x4000 (so a CPU address is its offset), and ngp.changes
	R_RAM = 22,
	R_CHANGES = 23,
	LR = 30,
};

#define OFF(field) ((unsigned) offsetof(struct Tlcs900, field))
#define SHARED(field) ((unsigned) offsetof(struct JitShared, field))

void ngpBackendFlushCode(void* start, void* end) {
	__builtin___clear_cache((char*) start, (char*) end);
}

void ngpBackendPatch(uint8_t* site, const void* target) {
	patchBranch(site, target);
}

// The way in: the host's registers kept, the block's entered with the clocks it may count.
static void emitEnter(struct Jit* jit, struct Emitter* e) {
	aPush(e, 29, LR, 64);
	aStp(e, R_CPU, R_CYC, 16);
	aStp(e, R_SHARED, R_RAM, 32);
	aStp(e, R_CHANGES, 24, 48);
	aMovImm64(e, R_CPU, (uint64_t) (uintptr_t) &ngp.m.cpu);
	aMovImm64(e, R_SHARED, (uint64_t) (uintptr_t) &jit->shared);
	aMovImm64(e, R_RAM, (uint64_t) (uintptr_t) ngp.m.ram - 0x4000);
	aMovImm64(e, R_CHANGES, (uint64_t) (uintptr_t) &ngp.changes);
	aLdr(e, R_CYC, R_SHARED, SHARED(cycles));
	aBr(e, 0);
}

// The way out: the clocks counted stored, the host's registers back, the reason returned.
static void emitExit(struct Emitter* e) {
	aStr(e, R_CYC, R_SHARED, SHARED(cycles));
	aLdr(e, 0, R_SHARED, SHARED(reason));
	aLdp(e, R_CHANGES, 24, 48);
	aLdp(e, R_SHARED, R_RAM, 32);
	aLdp(e, R_CPU, R_CYC, 16);
	aPop(e, 29, LR, 64);
	aRet(e);
}

// The shared tail of unlinked branches' stubs; x0 holds the link.
static void emitExitLink(struct Jit* jit, struct Emitter* e) {
	aStrX(e, 0, R_SHARED, SHARED(exitLink));
	aMovImm(e, 1, EXIT_LINK);
	aStr(e, 1, R_SHARED, SHARED(reason));
	aB(e, jit->exitRoutine);
}

bool ngpBackendInit(struct Jit* jit) {
	struct Emitter e = { .start = jit->codeNext, .p = jit->codeNext, .end = jit->codeEnd };
	jit->enter = (int (*)(void*)) (void*) e.p;
	emitEnter(jit, &e);
	jit->exitRoutine = e.p;
	emitExit(&e);
	jit->exitLinkRoutine = e.p;
	emitExitLink(jit, &e);
	ngpBackendFlushCode(jit->codeNext, e.p);
	jit->codeNext = e.p;
	return true;
}

// Block compiler

struct Compiler {
	struct Jit* jit;
	struct Block* block;
	struct Emitter e;
	struct Emitter cold;
	unsigned rfp;
	struct Link links[4 * MAX_BLOCK_INSTS + 4];
	uint8_t* linkSites[4 * MAX_BLOCK_INSTS + 4];
	int linkCount;
	bool link;
	// Guards that leave before their instruction, and its step
	uint8_t* guardSites[MAX_BLOCK_INSTS];
	const struct Step* guardSteps[MAX_BLOCK_INSTS];
	int guardCount;
};

static int reg(const struct Compiler* c, unsigned id, unsigned size) {
	return registerOffset(id, size, c->rfp);
}

static void loadReg(struct Compiler* c, int rt, unsigned id, unsigned size) {
	int const offset = reg(c, id, size);
	if (size == 1) {
		aLdrb(&c->e, rt, R_CPU, (unsigned) offset);
	} else if (size == 2) {
		aLdrh(&c->e, rt, R_CPU, (unsigned) offset);
	} else {
		aLdr(&c->e, rt, R_CPU, (unsigned) offset);
	}
}

static void storeReg(struct Compiler* c, int rt, unsigned id, unsigned size) {
	int const offset = reg(c, id, size);
	if (size == 1) {
		aStrb(&c->e, rt, R_CPU, (unsigned) offset);
	} else if (size == 2) {
		aStrh(&c->e, rt, R_CPU, (unsigned) offset);
	} else {
		aStr(&c->e, rt, R_CPU, (unsigned) offset);
	}
}

static void setFlag(struct Compiler* c, unsigned offset, int rt) {
	aStrb(&c->e, rt, R_CPU, offset);
}

// A flag set to a constant (w7 holds 1 where needed).
static void setFlagTo(struct Compiler* c, unsigned offset, unsigned value) {
	if (value) {
		aMovImm(&c->e, 7, 1);
		aStrb(&c->e, 7, R_CPU, offset);
	} else {
		aStrb(&c->e, ZR, R_CPU, offset);
	}
}

// Z and S of w3's low size bytes, which hold the result and nothing above it.
static void setZeroSign(struct Compiler* c, unsigned size) {
	struct Emitter* e = &c->e;
	aDpImm(e, A_SUBS_IMM, ZR, 3, 0);
	aCset(e, 4, C_EQ);
	setFlag(c, OFF(zf), 4);
	aUbfx(e, 4, 3, 8 * size - 1, 1);
	setFlag(c, OFF(sf), 4);
}

// V as the parity of w3 (a byte's or word's; 0 for a long's).
static void setParity(struct Compiler* c, unsigned size) {
	struct Emitter* e = &c->e;
	if (size == 4) {
		setFlagTo(c, OFF(vf), 0);
		return;
	}
	if (size == 2) {
		aDp(e, A_EOR, 4, 3, 3, S_LSR, 8);
		aDp(e, A_EOR, 4, 4, 4, S_LSR, 4);
	} else {
		aDp(e, A_EOR, 4, 3, 3, S_LSR, 4);
	}
	aDp(e, A_EOR, 4, 4, 4, S_LSR, 2);
	aDp(e, A_EOR, 4, 4, 4, S_LSR, 1);
	aMvn(e, 4, 4);
	aLogicImm(e, A_AND_IMM, 4, 4, 1);
	setFlag(c, OFF(vf), 4);
}

static void maskTo(struct Compiler* c, int rd, unsigned size) {
	if (size < 4) {
		aAndBits(&c->e, rd, rd, 0, 8 * size);
	}
}

// The ALU's operations, as tlcs900.inc's algorithms: w0 the target, w1 the source; the result in w3.
static void emitAlu(struct Compiler* c, unsigned op, unsigned size, unsigned target, bool store) {
	struct Emitter* e = &c->e;
	unsigned const n = 8 * size;
	switch (op) {
	case OP_ADD:
	case OP_ADC:
		if (size == 4) {
			if (op == OP_ADC) {
				aLdrb(e, 2, R_CPU, OFF(cf));
				aDpImm(e, A_SUBS_IMM, ZR, 2, 1);
				aDp(e, A_ADCS, 3, 0, 1, S_LSL, 0);
			} else {
				aDp(e, A_ADDS, 3, 0, 1, S_LSL, 0);
			}
			aCset(e, 4, C_HS);
			setFlag(c, OFF(cf), 4);
			aCset(e, 4, C_VS);
			setFlag(c, OFF(vf), 4);
			aCset(e, 4, C_EQ);
			setFlag(c, OFF(zf), 4);
			aCset(e, 4, C_MI);
			setFlag(c, OFF(sf), 4);
			setFlagTo(c, OFF(nf), 0);
			setFlagTo(c, OFF(hf), 0);
			break;
		}
		aDp(e, A_ADD, 3, 0, 1, S_LSL, 0);
		if (op == OP_ADC) {
			aLdrb(e, 2, R_CPU, OFF(cf));
			aDp(e, A_ADD, 3, 3, 2, S_LSL, 0);
		}
		aUbfx(e, 4, 3, n, 1);
		setFlag(c, OFF(cf), 4);
		aDp(e, A_EOR, 4, 0, 3, S_LSL, 0);
		aDp(e, A_EOR, 5, 1, 3, S_LSL, 0);
		aDp(e, A_AND, 4, 4, 5, S_LSL, 0);
		aUbfx(e, 4, 4, n - 1, 1);
		setFlag(c, OFF(vf), 4);
		aDp(e, A_EOR, 4, 0, 1, S_LSL, 0);
		aDp(e, A_EOR, 4, 4, 3, S_LSL, 0);
		aUbfx(e, 4, 4, 4, 1);
		setFlag(c, OFF(hf), 4);
		setFlagTo(c, OFF(nf), 0);
		maskTo(c, 3, size);
		setZeroSign(c, size);
		break;
	case OP_SUB:
	case OP_SBC:
	case OP_CP:
		if (size == 4) {
			if (op == OP_SBC) {
				aLdrb(e, 2, R_CPU, OFF(cf));
				aDp(e, A_SUBS, ZR, ZR, 2, S_LSL, 0);
				aDp(e, A_SBCS, 3, 0, 1, S_LSL, 0);
			} else {
				aDp(e, A_SUBS, 3, 0, 1, S_LSL, 0);
			}
			aCset(e, 4, C_LO);
			setFlag(c, OFF(cf), 4);
			aCset(e, 4, C_VS);
			setFlag(c, OFF(vf), 4);
			aCset(e, 4, C_EQ);
			setFlag(c, OFF(zf), 4);
			aCset(e, 4, C_MI);
			setFlag(c, OFF(sf), 4);
			setFlagTo(c, OFF(nf), 1);
			setFlagTo(c, OFF(hf), 0);
			break;
		}
		aDp(e, A_SUB, 3, 0, 1, S_LSL, 0);
		if (op == OP_SBC) {
			aLdrb(e, 2, R_CPU, OFF(cf));
			aDp(e, A_SUB, 3, 3, 2, S_LSL, 0);
		}
		aUbfx(e, 4, 3, n, 1);
		setFlag(c, OFF(cf), 4);
		aDp(e, A_EOR, 4, 0, 3, S_LSL, 0);
		aDp(e, A_EOR, 5, 1, 0, S_LSL, 0);
		aDp(e, A_AND, 4, 4, 5, S_LSL, 0);
		aUbfx(e, 4, 4, n - 1, 1);
		setFlag(c, OFF(vf), 4);
		aDp(e, A_EOR, 4, 0, 1, S_LSL, 0);
		aDp(e, A_EOR, 4, 4, 3, S_LSL, 0);
		aUbfx(e, 4, 4, 4, 1);
		setFlag(c, OFF(hf), 4);
		setFlagTo(c, OFF(nf), 1);
		maskTo(c, 3, size);
		setZeroSign(c, size);
		break;
	default: // AND XOR OR
		aDp(e, op == OP_AND ? A_AND : op == OP_XOR ? A_EOR : A_ORR, 3, 0, 1, S_LSL, 0);
		setFlagTo(c, OFF(cf), 0);
		setFlagTo(c, OFF(nf), 0);
		setFlagTo(c, OFF(hf), op == OP_AND);
		setParity(c, size);
		setZeroSign(c, size);
		break;
	}
	if (store && op != OP_CP) {
		storeReg(c, 3, target, size);
	}
}

// w0 as a condition's base (codes 1-7; 9-15 are their opposites): nonzero when it holds.
static void emitConditionBase(struct Compiler* c, unsigned code) {
	struct Emitter* e = &c->e;
	switch (code & 7) {
	case 1:
		aLdrb(e, 0, R_CPU, OFF(sf));
		aLdrb(e, 1, R_CPU, OFF(vf));
		aDp(e, A_EOR, 0, 0, 1, S_LSL, 0);
		break;
	case 2:
		aLdrb(e, 0, R_CPU, OFF(sf));
		aLdrb(e, 1, R_CPU, OFF(vf));
		aDp(e, A_EOR, 0, 0, 1, S_LSL, 0);
		aLdrb(e, 1, R_CPU, OFF(zf));
		aDp(e, A_ORR, 0, 0, 1, S_LSL, 0);
		break;
	case 3:
		aLdrb(e, 0, R_CPU, OFF(cf));
		aLdrb(e, 1, R_CPU, OFF(zf));
		aDp(e, A_ORR, 0, 0, 1, S_LSL, 0);
		break;
	case 4: aLdrb(e, 0, R_CPU, OFF(vf)); break;
	case 5: aLdrb(e, 0, R_CPU, OFF(sf)); break;
	case 6: aLdrb(e, 0, R_CPU, OFF(zf)); break;
	default: aLdrb(e, 0, R_CPU, OFF(cf)); break;
	}
}

// Leaves the block at a boundary: the CPU's state there stored, the clocks counted, then on to the block
// there (linked once it exists) or, for an instruction the interpreter runs, back to the run loop.
static void emitExitAs(struct Compiler* c, const struct Boundary* b, unsigned clocks, int reason, unsigned need);

static void emitExitAt(struct Compiler* c, const struct Boundary* b, unsigned clocks, bool step) {
	emitExitAs(c, b, clocks, step ? EXIT_STEP : -1, 0);
}

// The way out with a reason (-1: on to the block there, by a link)
static void emitExitAs(struct Compiler* c, const struct Boundary* b, unsigned clocks, int reason, unsigned need) {
	struct Emitter* e = &c->e;
	if (reason == EXIT_CHECK) {
		aMovImm(e, 0, need);
		aStr(e, 0, R_SHARED, SHARED(need));
	}
	if (!b->known) {
		// The block's start: the state is as it was entered
		aMovImm(e, 0, (unsigned) reason);
		aStr(e, 0, R_SHARED, SHARED(reason));
		aB(e, c->jit->exitRoutine);
		return;
	}
	if (b->pc == ~0u) {
		// (a return's target, in w7)
		aStr(e, 7, R_CPU, OFF(pc));
	} else {
		aMovImm(e, 0, b->pc);
		aStr(e, 0, R_CPU, OFF(pc));
	}
	if (b->mar != ~0u) {
		aMovImm(e, 0, b->mar);
		aStr(e, 0, R_CPU, OFF(mar));
	}
	unsigned const bytes[3][2] = { { OFF(op), b->op }, { OFF(pic), b->pic }, { OFF(piqHead), b->head } };
	for (int i = 0; i < 3; ++i) {
		if (bytes[i][1]) {
			aMovImm(e, 0, bytes[i][1]);
			aStrb(e, 0, R_CPU, bytes[i][0]);
		} else {
			aStrb(e, ZR, R_CPU, bytes[i][0]);
		}
	}
	if (b->size) {
		aMovImm(e, 0, b->size);
		aStrb(e, 0, R_CPU, OFF(piqSize));
	} else {
		aStrb(e, ZR, R_CPU, OFF(piqSize));
	}
	for (int n = 0; n < 4; ++n) {
		if (b->written >> n & 1) {
			aMovImm(e, 0, b->piq[n]);
			aStrb(e, 0, R_CPU, OFF(piq) + (unsigned) n);
		}
	}
	if (clocks) {
		aAddImm(e, R_CYC, R_CYC, (int32_t) clocks, 0);
	}
	if (reason >= 0) {
		aMovImm(e, 0, (unsigned) reason);
		aStr(e, 0, R_SHARED, SHARED(reason));
		aB(e, c->jit->exitRoutine);
		return;
	}
	struct Link* link = &c->links[c->linkCount];
	c->linkSites[c->linkCount++] = aB(e, NULL);
	*link = (struct Link) { .targetKey = boundaryKey(b, c->rfp), .from = c->block };
}

// INC and DEC with flags (a byte register's, or memory's): w0 the target, w1 the amount; the result in w3.
static void emitIncDec(struct Compiler* c, bool dec, unsigned size) {
	struct Emitter* e = &c->e;
	unsigned const n = 8 * size;
	aDp(e, dec ? A_SUB : A_ADD, 3, 0, 1, S_LSL, 0);
	if (!dec) {
		aDp(e, A_EOR, 4, 0, 3, S_LSL, 0);
		aDp(e, A_EOR, 5, 1, 3, S_LSL, 0);
	} else {
		aDp(e, A_EOR, 4, 0, 1, S_LSL, 0);
		aDp(e, A_EOR, 5, 0, 3, S_LSL, 0);
	}
	aDp(e, A_AND, 4, 4, 5, S_LSL, 0);
	aUbfx(e, 4, 4, n - 1, 1);
	setFlag(c, OFF(vf), 4);
	aDp(e, A_EOR, 4, 0, 1, S_LSL, 0);
	aDp(e, A_EOR, 4, 4, 3, S_LSL, 0);
	aUbfx(e, 4, 4, 4, 1);
	setFlag(c, OFF(hf), 4);
	setFlagTo(c, OFF(nf), dec);
	maskTo(c, 3, size);
	setZeroSign(c, size);
}

// A memory operand's address in w6 (for LDA as it is, else its 24 bits), the register stepped for -XRR
// and XRR+; for an access, a guard first that leaves to the interpreter before the instruction unless the
// operand is in the console's RAM, and the clock an odd address adds.
static void emitAddress(struct Compiler* c, const struct Step* step) {
	struct Emitter* e = &c->e;
	const struct Inst* in = &step->in;
	bool const access = in->kind != K_LDA;
	if (in->mem == MEM_ABS) {
		aMovImm(e, 6, in->memDisp);
		return;
	}
	aLdr(e, 5, R_CPU, (unsigned) reg(c, in->memReg, 4));
	if (in->mem == MEM_REGD) {
		aAddImm(e, 6, 5, (int32_t) in->memDisp, 7);
	} else if (in->mem == MEM_PRE && in->memStep) {
		aDpImm(e, A_SUB_IMM, 6, 5, in->memStep);
	} else {
		aMov(e, 6, 5);
	}
	if (access) {
		aAndBits(e, 6, 6, 0, 24);
		aDpImm(e, A_SUB_IMM, 3, 6, 0x4000);
		aMovImm(e, 4, 0x3000 - in->memSize);
		aDp(e, A_SUBS, ZR, 3, 4, S_LSL, 0);
		c->guardSites[c->guardCount] = aBcond(e, C_HI, NULL);
		c->guardSteps[c->guardCount++] = step;
	}
	if (in->mem == MEM_PRE && in->memStep) {
		aDpImm(e, A_SUB_IMM, 5, 5, in->memStep);
		aStr(e, 5, R_CPU, (unsigned) reg(c, in->memReg, 4));
	} else if (in->mem == MEM_POST && in->memStep) {
		aDpImm(e, A_ADD_IMM, 5, 5, in->memStep);
		aStr(e, 5, R_CPU, (unsigned) reg(c, in->memReg, 4));
	}
	if (access && step->extra) {
		aUbfx(e, 3, 6, 0, 1);
		if (!(step->extra & (step->extra - 1))) {
			aDp(e, A_ADD, R_CYC, R_CYC, 3, S_LSL, (unsigned) __builtin_ctz(step->extra));
		} else {
			aMovImm(e, 4, step->extra);
			aMadd(e, R_CYC, 3, 4, R_CYC);
		}
	}
}

static void memLoad(struct Compiler* c, int rt, unsigned size) {
	struct Emitter* e = &c->e;
	aLdst(e, size == 1 ? L_LDRB : size == 2 ? L_LDRH : L_LDR, rt, R_RAM, 6, L_UXTW);
	aStr(e, 6, R_CPU, OFF(mar));
}

// A store: the bytes, the bus's address and data, and the changes counted (one for each byte).
static void memStore(struct Compiler* c, int rt, unsigned size) {
	struct Emitter* e = &c->e;
	aLdst(e, size == 1 ? L_STRB : size == 2 ? L_STRH : L_STR, rt, R_RAM, 6, L_UXTW);
	aStr(e, 6, R_CPU, OFF(mar));
	aStrh(e, rt, R_CPU, OFF(mdr));
	aLdrX(e, 4, R_CHANGES, 0);
	aDpImm(e, A_ADD_IMM | W64, 4, 4, size);
	aStrX(e, 4, R_CHANGES, 0);
}

static void emitMemory(struct Compiler* c, const struct Step* step) {
	struct Emitter* e = &c->e;
	const struct Inst* in = &step->in;
	unsigned const size = in->size;
	emitAddress(c, step);
	switch (in->kind) {
	case K_LDA:
		storeReg(c, 6, in->reg, size);
		break;
	case K_MLD:
		memLoad(c, 0, size);
		storeReg(c, 0, in->reg, size);
		break;
	case K_MALU:
		loadReg(c, 0, in->reg, size);
		memLoad(c, 1, size);
		emitAlu(c, in->alu, size, in->reg, true);
		break;
	case K_MALUW:
		memLoad(c, 0, size);
		if (in->srcImm) {
			aMovImm(e, 1, in->imm);
		} else {
			loadReg(c, 1, in->src, size);
		}
		emitAlu(c, in->alu, size, 0, false);
		if (in->alu != OP_CP) {
			memStore(c, 3, size);
		}
		break;
	case K_MINC:
	case K_MDEC:
		memLoad(c, 0, size);
		aMovImm(e, 1, in->imm);
		emitIncDec(c, in->kind == K_MDEC, size);
		memStore(c, 3, size);
		break;
	case K_PUSH:
		loadReg(c, 0, in->src, size);
		memStore(c, 0, size);
		break;
	case K_POP:
		memLoad(c, 0, size);
		storeReg(c, 0, in->src, size);
		break;
	case K_CALL:
		aMovImm(e, 0, (in->address + in->length) & 0xffffff);
		memStore(c, 0, 4);
		emitExitAt(c, &step->after[1], step->before + step->clocks[1], false);
		break;
	case K_RET:
		memLoad(c, 7, 4);
		emitExitAs(c, &step->after[1], step->before + step->clocks[1], EXIT_JUMPED, 0);
		break;
	case K_MST:
		if (in->srcImm) {
			aMovImm(e, 0, in->imm);
		} else {
			loadReg(c, 0, in->src, size);
		}
		memStore(c, 0, size);
		break;
	}
}

static void emitBitOp(struct Compiler* c, const struct Inst* in) {
	struct Emitter* e = &c->e;
	unsigned const index = in->imm & (8u * in->size - 1);
	loadReg(c, 0, in->reg, in->size);
	if (in->kind == K_BIT) {
		unsigned const bit = in->imm & 15;
		setFlagTo(c, OFF(nf), 0);
		setFlagTo(c, OFF(vf), 0);
		setFlagTo(c, OFF(hf), 1);
		setFlagTo(c, OFF(sf), 0);
		if (bit >= 8u * in->size) {
			setFlagTo(c, OFF(zf), 1);
			return;
		}
		aUbfx(e, 1, 0, bit, 1);
		aLogicImm(e, A_EOR_IMM, 1, 1, 1);
		setFlag(c, OFF(zf), 1);
		return;
	}
	uint32_t const mask = 1u << index;
	if (in->kind == K_RES) {
		aLogicImm(e, A_AND_IMM, 0, 0, ~mask);
	} else {
		aLogicImm(e, in->kind == K_SET ? A_ORR_IMM : A_EOR_IMM, 0, 0, mask);
	}
	storeReg(c, 0, in->reg, in->size);
}

static void emitInst(struct Compiler* c, const struct Step* step, bool last, bool endStep) {
	struct Emitter* e = &c->e;
	const struct Inst* in = &step->in;
	switch (in->kind) {
	case K_NOP:
		break;
	case K_CARRY:
		if (in->alu == 0 || in->alu == 1) {
			setFlagTo(c, OFF(cf), in->alu);
		} else {
			aLdrb(e, 0, R_CPU, in->alu == 2 ? OFF(cf) : OFF(zf));
			aLogicImm(e, A_EOR_IMM, 0, 0, 1);
			setFlag(c, OFF(cf), 0);
		}
		setFlagTo(c, OFF(nf), 0);
		setFlagTo(c, OFF(hf), 0);
		break;
	case K_LDI:
		aMovImm(e, 0, in->imm);
		storeReg(c, 0, in->reg, in->size);
		break;
	case K_LDR:
		loadReg(c, 0, in->src, in->size);
		storeReg(c, 0, in->reg, in->size);
		break;
	case K_EX:
		loadReg(c, 0, in->reg, in->size);
		loadReg(c, 1, in->src, in->size);
		storeReg(c, 1, in->reg, in->size);
		storeReg(c, 0, in->src, in->size);
		break;
	case K_ALU:
		loadReg(c, 0, in->reg, in->size);
		if (in->srcImm) {
			aMovImm(e, 1, in->imm);
		} else {
			loadReg(c, 1, in->src, in->size);
		}
		emitAlu(c, in->alu, in->size, in->reg, true);
		break;
	case K_INC:
	case K_DEC:
		loadReg(c, 0, in->reg, in->size);
		if (in->size != 1) {
			aDpImm(e, in->kind == K_INC ? A_ADD_IMM : A_SUB_IMM, 0, 0, in->imm);
			storeReg(c, 0, in->reg, in->size);
			break;
		}
		aMovImm(e, 1, in->imm);
		emitIncDec(c, in->kind == K_DEC, 1);
		storeReg(c, 3, in->reg, 1);
		break;
	case K_SCC:
		if ((in->cond & 7) == 0) {
			aMovImm(e, 0, in->cond == 8);
		} else {
			emitConditionBase(c, in->cond);
			aDpImm(e, A_SUBS_IMM, ZR, 0, 0);
			aCset(e, 0, in->cond & 8 ? C_EQ : C_NE);
		}
		storeReg(c, 0, in->reg, in->size);
		break;
	case K_EXTZ:
	case K_EXTS: {
		unsigned const half = in->size / 2;
		int const offset = reg(c, in->reg, half);
		if (half == 1) {
			aLdrb(e, 0, R_CPU, (unsigned) offset);
			if (in->kind == K_EXTS) {
				aSxtb(e, 0, 0);
			}
		} else {
			aLdrh(e, 0, R_CPU, (unsigned) offset);
			if (in->kind == K_EXTS) {
				aSxth(e, 0, 0);
			}
		}
		storeReg(c, 0, in->reg, in->size);
		break;
	}
	case K_CPL:
		loadReg(c, 0, in->reg, in->size);
		aMvn(e, 0, 0);
		storeReg(c, 0, in->reg, in->size);
		setFlagTo(c, OFF(nf), 1);
		setFlagTo(c, OFF(hf), 1);
		break;
	case K_NEG:
		loadReg(c, 1, in->reg, in->size);
		aMovImm(e, 0, 0);
		emitAlu(c, OP_SUB, in->size, in->reg, true);
		break;
	case K_RES:
	case K_SET:
	case K_CHG:
	case K_BIT:
		emitBitOp(c, in);
		break;
	case K_MLD:
	case K_MALU:
	case K_MALUW:
	case K_MINC:
	case K_MDEC:
	case K_MST:
	case K_LDA:
	case K_PUSH:
	case K_POP:
		emitMemory(c, step);
		break;
	case K_CALL:
	case K_RET:
		emitMemory(c, step);
		return;
	case K_JP:
		emitExitAt(c, &step->after[1], step->before + step->clocks[1], false);
		return;
	case K_JR: {
		if (in->cond == 0) {
			break;
		}
		if (in->cond == 8) {
			emitExitAt(c, &step->after[1], step->before + step->clocks[1], false);
			return;
		}
		emitConditionBase(c, in->cond);
		uint8_t* skip = in->cond & 8 ? aCbnz(e, 0, NULL) : aCbz(e, 0, NULL);
		emitExitAt(c, &step->after[1], step->before + step->clocks[1], false);
		patchHere(e, skip);
		break;
	}
	case K_DJNZ: {
		loadReg(c, 0, in->reg, in->size);
		aDpImm(e, A_SUB_IMM, 0, 0, 1);
		maskTo(c, 0, in->size);
		storeReg(c, 0, in->reg, in->size);
		uint8_t* skip = aCbz(e, 0, NULL);
		emitExitAt(c, &step->after[1], step->before + step->clocks[1], false);
		patchHere(e, skip);
		break;
	}
	}
	if (last && step->falls) {
		emitExitAt(c, &step->after[0], step->before + step->clocks[0], endStep);
	}
}

bool ngpBackendCompile(struct Jit* jit, struct Block* block, const struct Step* steps, int count, bool endStep) {
	struct Compiler* c = calloc(1, sizeof(*c));
	if (!c) {
		return false;
	}
	c->jit = jit;
	c->block = block;
	c->rfp = keyRfp(block->key);
	c->e = (struct Emitter) { .start = jit->codeNext, .p = jit->codeNext, .end = jit->codeEnd };
	c->cold = (struct Emitter) { .start = jit->coldNext, .p = jit->coldNext, .end = jit->coldEnd };
	struct Emitter* e = &c->e;
	block->entry = e->p;
	aDpImm(e, A_ADDS_IMM, 16, R_CYC, block->worst);
	uint8_t* check = aBcond(e, C_GT, NULL);
	for (int i = 0; i < count; ++i) {
		emitInst(c, &steps[i], i == count - 1, endStep);
	}
	// Guards that found an operand outside the console's RAM: the interpreter runs that instruction
	for (int i = 0; i < c->guardCount; ++i) {
		patchHere(e, c->guardSites[i]);
		const struct Step* g = c->guardSteps[i];
		emitExitAt(c, &g->at, g->before, true);
	}
	c->guardCount = 0;
	// Where the time runs out within the block, its careful copy (in cold code), as arqGB's: a check
	// before each instruction, which leaves there for the interpreter to run the instruction an event
	// falls in
	patchHere(e, check);
	uint8_t* toCareful = aB(e, NULL);
	struct Emitter const hot = c->e;
	c->e = c->cold;
	if (toCareful + 4 <= hot.end && c->e.p + 4 <= c->e.end) {
		patchBranch(toCareful, c->e.p);
	}
	uint8_t* mids[MAX_BLOCK_INSTS];
	for (int i = 0; i < count; ++i) {
		const struct Step* st = &steps[i];
		unsigned most = st->clocks[0] > st->clocks[1] ? st->clocks[0] : st->clocks[1];
		aDpImm(&c->e, A_ADDS_IMM, 16, R_CYC, st->before + most + st->extra + st->slack);
		mids[i] = aBcond(&c->e, C_GT, NULL);
		emitInst(c, st, i == count - 1, endStep);
	}
	for (int i = 0; i < count; ++i) {
		const struct Step* st = &steps[i];
		unsigned most = st->clocks[0] > st->clocks[1] ? st->clocks[0] : st->clocks[1];
		patchHere(&c->e, mids[i]);
		emitExitAs(c, &st->at, st->before, EXIT_CHECK, most + st->extra + st->slack);
	}
	for (int i = 0; i < c->guardCount; ++i) {
		patchHere(&c->e, c->guardSites[i]);
		const struct Step* g = c->guardSteps[i];
		emitExitAt(c, &g->at, g->before, true);
	}
	c->cold = c->e;
	c->e = hot;
	e = &c->e;
	struct Emitter* k = &c->cold;
	block->outCount = c->linkCount;
	block->out = malloc((size_t) (c->linkCount ? c->linkCount : 1) * sizeof(*block->out));
	for (int i = 0; i < c->linkCount; ++i) {
		struct Link* link = &block->out[i];
		*link = c->links[i];
		link->site = c->linkSites[i];
		link->stub = k->p;
		aMovImm64(k, 0, (uint64_t) (uintptr_t) link);
		aB(k, jit->exitLinkRoutine);
	}
	if (e->p > e->end || k->p > k->end) {
		free(block->out);
		block->out = NULL;
		block->outCount = 0;
		free(c);
		return false;
	}
	for (int i = 0; i < block->outCount; ++i) {
		patchBranch(block->out[i].site, block->out[i].stub);
	}
	ngpBackendFlushCode(block->entry, e->p);
	ngpBackendFlushCode(c->cold.start, k->p);
	jit->codeNext = e->p;
	jit->coldNext = k->p;
	free(c);
	return true;
}

#endif
