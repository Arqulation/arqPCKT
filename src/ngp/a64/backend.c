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
	aPush(e, 29, LR, 48);
	aStp(e, R_CPU, R_CYC, 16);
	aStp(e, R_SHARED, 22, 32);
	aMovImm64(e, R_CPU, (uint64_t) (uintptr_t) &ngp.m.cpu);
	aMovImm64(e, R_SHARED, (uint64_t) (uintptr_t) &jit->shared);
	aLdr(e, R_CYC, R_SHARED, SHARED(cycles));
	aBr(e, 0);
}

// The way out: the clocks counted stored, the host's registers back, the reason returned.
static void emitExit(struct Emitter* e) {
	aStr(e, R_CYC, R_SHARED, SHARED(cycles));
	aLdr(e, 0, R_SHARED, SHARED(reason));
	aLdp(e, R_SHARED, 22, 32);
	aLdp(e, R_CPU, R_CYC, 16);
	aPop(e, 29, LR, 48);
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
	struct Link links[2 * MAX_BLOCK_INSTS + 2];
	uint8_t* linkSites[2 * MAX_BLOCK_INSTS + 2];
	int linkCount;
	bool link;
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
static void emitExitAt(struct Compiler* c, const struct Boundary* b, unsigned clocks, bool step) {
	struct Emitter* e = &c->e;
	aMovImm(e, 0, b->pc);
	aStr(e, 0, R_CPU, OFF(pc));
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
	if (step) {
		aMovImm(e, 0, EXIT_STEP);
		aStr(e, 0, R_SHARED, SHARED(reason));
		aB(e, c->jit->exitRoutine);
		return;
	}
	struct Link* link = &c->links[c->linkCount];
	c->linkSites[c->linkCount++] = aB(e, NULL);
	*link = (struct Link) { .targetKey = boundaryKey(b, c->rfp), .from = c->block };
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
		aDp(e, in->kind == K_INC ? A_ADD : A_SUB, 3, 0, 1, S_LSL, 0);
		if (in->kind == K_INC) {
			aDp(e, A_EOR, 4, 0, 3, S_LSL, 0);
			aDp(e, A_EOR, 5, 1, 3, S_LSL, 0);
		} else {
			aDp(e, A_EOR, 4, 0, 1, S_LSL, 0);
			aDp(e, A_EOR, 5, 0, 3, S_LSL, 0);
		}
		aDp(e, A_AND, 4, 4, 5, S_LSL, 0);
		aUbfx(e, 4, 4, 7, 1);
		setFlag(c, OFF(vf), 4);
		aDp(e, A_EOR, 4, 0, 1, S_LSL, 0);
		aDp(e, A_EOR, 4, 4, 3, S_LSL, 0);
		aUbfx(e, 4, 4, 4, 1);
		setFlag(c, OFF(hf), 4);
		setFlagTo(c, OFF(nf), in->kind == K_DEC);
		maskTo(c, 3, 1);
		setZeroSign(c, 1);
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
	// The check's way out, after the body (within a conditional branch's reach), and in cold code the stubs
	// of unlinked branches
	patchHere(e, check);
	aMovImm(e, 0, EXIT_CHECK);
	aStr(e, 0, R_SHARED, SHARED(reason));
	aMovImm(e, 0, block->worst);
	aStr(e, 0, R_SHARED, SHARED(need));
	aB(e, jit->exitRoutine);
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
