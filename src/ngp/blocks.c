/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#include "jit-internal.h"

#if NGP_BLOCKS

#include <stdlib.h>

// The recompiler's backend for hosts without one of their own: a block is made into small operations,
// everything about them worked out beforehand, which one C function (run) goes through. Blocks, their keys,
// links and time checks are jit.c's, as for the backends that make machine code. An instruction an
// operation can't do as it finds it (an operand outside the console's RAM, or one an event falls in) is
// run by the interpreter in its place, and the block goes on after it.

#define CPU (&ngp.m.cpu)
#define RAM (ngp.m.ram - 0x4000)

struct Op {
	// Where in run() it is done
	const void* handler;
	union {
		struct {
			// A constant (the source, or an address), and a memory operand's displacement
			uint32_t imm, disp;
		};
		struct Exit* exit;
		struct Interp* interp;
	};
	// Registers (offsets in struct Tlcs900): target, source, the memory operand's
	uint16_t r, s, m;
	// What the memory operand's register steps by, and the clocks an odd address adds
	uint8_t step, extra;
	// Where the interpreter does this instruction, in operations from here
	int32_t slow;
};

// A way out: the CPU's state there, and where it goes
struct Exit {
	const struct Op* to;
	struct Link* link;
	uint32_t pc, mar;
	uint32_t queueKeep, queue;
	uint32_t clocks;
	int reason;
	uint8_t op, pic, head, size;
	bool known;
};

// An instruction for the interpreter
struct Interp {
	struct Exit at;
	const struct Op* hot;
	const struct Op* careful;
	// Clocks in the block before it, and after it when it falls through; the state then
	uint32_t before, after, worst, pc;
	uint8_t head, size, pic;
	bool goesOn;
};

#define SIZES(X, ...) X(1, __VA_ARGS__) X(2, __VA_ARGS__) X(4, __VA_ARGS__)
#define ALUS(X, ...) X(OP_ADD, __VA_ARGS__) X(OP_ADC, __VA_ARGS__) X(OP_SUB, __VA_ARGS__) X(OP_SBC, __VA_ARGS__) \
	X(OP_AND, __VA_ARGS__) X(OP_XOR, __VA_ARGS__) X(OP_OR, __VA_ARGS__) X(OP_CP, __VA_ARGS__)
#define CONDITIONS(X) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(9) X(10) X(11) X(12) X(13) X(14) X(15)

// Operand forms of the ALU's: register and register, constant or memory (flags or none); memory and
// register or constant
enum { ALU_RR, ALU_RI, ALU_RM, ALU_RR_QUIET, ALU_RI_QUIET, ALU_RM_QUIET, ALU_MR, ALU_MI, ALU_FORMS };

// The places in run(), by size (log2) where there is one
static struct {
	const void *head, *check, *interp, *exit, *jumped, *nop, *carry, *lda, *addressAbs, *addressReg, *addressPre, *addressPost;
	const void *mbit, *bit, *setCond, *reti, *ret;
	const void *ldi[3], *ldr[3], *ex[3], *add[3], *inc1, *dec1, *extz[3], *exts[3], *cpl[3], *neg[3], *res[3], *set[3], *chg[3];
	const void *loadAbs[3], *loadReg[3], *loadPost[3], *loadPre[3];
	const void *storeAbs[3], *storeReg[3], *storePost[3], *storePre[3];
	const void *storeImm[3], *minc[3], *mdec[3], *mshift[3], *mpush[3], *mldm[3], *djnz[3];
	const void *branch[16], *skipUnless[16];
	const void *alu[ALU_FORMS][8][3];
} at;

static struct Jit* owner;

#define INLINE static inline __attribute__((always_inline))

INLINE uint32_t get(unsigned size, unsigned offset) {
	const uint8_t* p = (const uint8_t*) CPU + offset;
	if (size == 1) {
		return *p;
	}
	if (size == 2) {
		uint16_t v;
		memcpy(&v, p, 2);
		return v;
	}
	uint32_t v;
	memcpy(&v, p, 4);
	return v;
}

INLINE void put(unsigned size, unsigned offset, uint32_t value) {
	memcpy((uint8_t*) CPU + offset, &value, size);
}

INLINE uint32_t load(unsigned size, uint32_t address) {
	uint32_t v = 0;
	memcpy(&v, RAM + address, size);
	CPU->mar = address;
	return v;
}

// (the changes counted one for each byte, for spin skipping)
INLINE void store(unsigned size, uint32_t address, uint32_t value) {
	memcpy(RAM + address, &value, size);
	CPU->mar = address;
	CPU->mdr = (uint16_t) value;
	ngp.changes += size;
}

INLINE uint32_t maskOf(unsigned size) {
	return size == 4 ? 0xffffffffu : (1u << 8 * size) - 1;
}

INLINE uint8_t parity(unsigned size, uint32_t v) {
	if (size == 4) {
		return 0;
	}
	v ^= v >> 8;
	v ^= v >> 4;
	return ~(0x6996u >> (v & 15)) & 1;
}

INLINE void zeroSign(unsigned size, uint32_t result) {
	CPU->zf = result == 0;
	CPU->sf = (uint8_t) (result >> (8 * size - 1));
}

// As tlcs900.inc's algorithms
INLINE uint32_t alu(unsigned op, unsigned size, uint32_t t, uint32_t s, bool flags) {
	unsigned const top = 8 * size - 1;
	uint32_t result;
	if (op == OP_AND || op == OP_XOR || op == OP_OR) {
		result = op == OP_AND ? t & s : op == OP_XOR ? t ^ s : t | s;
		if (flags) {
			CPU->cf = 0;
			CPU->nf = 0;
			CPU->vf = parity(size, result);
			CPU->hf = op == OP_AND;
			zeroSign(size, result);
		}
		return result;
	}
	bool const adds = op == OP_ADD || op == OP_ADC;
	uint32_t const carry = op == OP_ADC || op == OP_SBC ? CPU->cf : 0;
	result = (adds ? t + s + carry : t - s - carry) & maskOf(size);
	if (flags) {
		uint32_t const carries = t ^ s ^ result;
		uint32_t const overflow = (t ^ result) & (adds ? s ^ result : s ^ t);
		CPU->cf = (carries ^ overflow) >> top & 1;
		CPU->nf = !adds;
		CPU->vf = overflow >> top & 1;
		CPU->hf = size == 4 ? 0 : carries >> 4 & 1;
		zeroSign(size, result);
	}
	return result;
}

INLINE uint32_t incDec(bool dec, unsigned size, uint32_t t, uint32_t s) {
	uint32_t const result = (dec ? t - s : t + s) & maskOf(size);
	CPU->nf = dec;
	CPU->vf = ((dec ? (t ^ s) & (t ^ result) : (t ^ result) & (s ^ result)) >> (8 * size - 1)) & 1;
	CPU->hf = (t ^ s ^ result) >> 4 & 1;
	zeroSign(size, result);
	return result;
}

INLINE uint32_t shift(unsigned kind, unsigned size, uint32_t v) {
	unsigned const top = 8 * size - 1;
	uint32_t const high = v >> top & 1, low = v & 1;
	uint32_t result, out;
	switch (kind) {
	case 0: out = high; result = v << 1 | high; break;
	case 1: out = low; result = v >> 1 | low << top; break;
	case 2: out = high; result = v << 1 | CPU->cf; break;
	case 3: out = low; result = v >> 1 | (uint32_t) CPU->cf << top; break;
	case 4:
	case 6: out = high; result = v << 1; break;
	case 5: out = low; result = v >> 1 | high << top; break;
	default: out = low; result = v >> 1; break;
	}
	result &= maskOf(size);
	CPU->cf = (uint8_t) out;
	CPU->nf = 0;
	CPU->hf = 0;
	CPU->vf = parity(size, result);
	zeroSign(size, result);
	return result;
}

INLINE bool holds(unsigned code) {
	unsigned base;
	switch (code & 7) {
	case 0: base = 0; break;
	case 1: base = CPU->sf ^ CPU->vf; break;
	case 2: base = CPU->zf | (CPU->sf ^ CPU->vf); break;
	case 3: base = CPU->cf | CPU->zf; break;
	case 4: base = CPU->vf; break;
	case 5: base = CPU->sf; break;
	case 6: base = CPU->zf; break;
	default: base = CPU->cf; break;
	}
	return code & 8 ? !base : base;
}

// The CPU's state at a way out (its PC but for a return, whose is the one popped)
INLINE void leaveAt(const struct Exit* x) {
	if (x->mar != ~0u) {
		CPU->mar = x->mar;
	}
	CPU->op = x->op;
	CPU->pic = x->pic;
	CPU->piqHead = x->head;
	CPU->piqSize = x->size;
	uint32_t queue;
	memcpy(&queue, CPU->piq, 4);
	queue = (queue & x->queueKeep) | x->queue;
	memcpy(CPU->piq, &queue, 4);
}

// An operand in the console's RAM (the last byte's address may be its last but for one of size bytes, as
// the other backends have it)
#define IN_RAM(address, size) ((address) - 0x4000u <= 0x3000u - (size))

static int run(void* entry) {
	if (!entry) {
#define PLACE_SIZED(size, name) at.name[size >> 1] = &&L_##name##_##size;
#define PLACE_ALL(name) SIZES(PLACE_SIZED, name)
#define PLACE_ALU(op, form, size) at.alu[form][op][size >> 1] = &&L_##form##_##op##_##size;
#define PLACE_FORM(form) ALUS(PLACE_ALU, form, 1) ALUS(PLACE_ALU, form, 2) ALUS(PLACE_ALU, form, 4)
#define PLACE_CONDITION(cc) at.branch[cc] = &&L_branch_##cc; at.skipUnless[cc] = &&L_skipUnless_##cc;
#define PLACE(name) at.name = &&L_##name;
		PLACE(head) PLACE(check) PLACE(interp) PLACE(exit) PLACE(nop) PLACE(carry) PLACE(addressAbs)
		PLACE(addressReg) PLACE(addressPre) PLACE(addressPost) PLACE(mbit) PLACE(bit) PLACE(setCond) PLACE(reti) PLACE(ret)
		PLACE(inc1) PLACE(dec1) PLACE(lda)
		PLACE_ALL(ldi) PLACE_ALL(ldr) PLACE_ALL(ex) PLACE_ALL(add) PLACE_ALL(extz) PLACE_ALL(exts) PLACE_ALL(cpl)
		PLACE_ALL(neg) PLACE_ALL(res) PLACE_ALL(set) PLACE_ALL(chg) PLACE_ALL(loadAbs) PLACE_ALL(loadReg) PLACE_ALL(loadPost)
		PLACE_ALL(loadPre) PLACE_ALL(storeAbs) PLACE_ALL(storeReg) PLACE_ALL(storePost) PLACE_ALL(storePre)
		PLACE_ALL(storeImm) PLACE_ALL(minc) PLACE_ALL(mdec) PLACE_ALL(mshift) PLACE_ALL(mpush) PLACE_ALL(mldm) PLACE_ALL(djnz)
		PLACE_FORM(ALU_RR) PLACE_FORM(ALU_RI) PLACE_FORM(ALU_RM) PLACE_FORM(ALU_RR_QUIET) PLACE_FORM(ALU_RI_QUIET)
		PLACE_FORM(ALU_RM_QUIET) PLACE_FORM(ALU_MR) PLACE_FORM(ALU_MI)
		CONDITIONS(PLACE_CONDITION)
		return 0;
	}
	const struct Op* op = entry;
	struct JitShared* const shared = &owner->shared;
	int32_t cycles = shared->cycles;
	// The memory operand's address, from the operation that works it out for the one that uses it
	uint32_t address = 0;
	struct Exit* x;

#define GO goto *op->handler
#define NEXT do { ++op; GO; } while (0)
#define SLOW do { op += op->slow; GO; } while (0)
	GO;

	// A block's start: is there time for all of it? If not, its careful copy
L_head:
	if (__builtin_expect(cycles + (int32_t) op->imm > 0, 0)) {
		SLOW;
	}
	NEXT;

	// In the careful copy, before each instruction: is there time for it?
L_check:
	if (cycles + (int32_t) op->imm > 0) {
		SLOW;
	}
	NEXT;

L_interp: {
	// The clocks before it counted, the interpreter's turn, then on in the block where the run loop would
	// do nothing first
	struct Interp* const i = op->interp;
	int32_t const counted = cycles + (int32_t) shared->budget + (int32_t) i->before;
	if (counted > 0) {
		ngpCpuCommit((unsigned) counted);
	}
	if (i->at.known) {
		CPU->pc = i->at.pc;
		leaveAt(&i->at);
	}
	ngpCpuExact();
	if (i->goesOn && CPU->pc == i->pc && CPU->piqHead == i->head && CPU->piqSize == i->size && CPU->pic == i->pic &&
		ngpJitResume(i->after)) {
		cycles = shared->cycles;
		op = cycles + (int32_t) i->worst > 0 ? i->careful : i->hot;
		GO;
	}
	shared->cycles = -(int32_t) shared->budget;
	return EXIT_LOOKUP;
}

L_exit:
	x = op->exit;
leave:
	CPU->pc = x->pc;
	leaveAt(x);
	cycles += (int32_t) x->clocks;
	if (__builtin_expect(x->to != NULL, 1)) {
		op = x->to;
		if (__builtin_expect(cycles + (int32_t) op->imm > 0, 0)) {
			SLOW;
		}
		NEXT;
	}
	shared->cycles = cycles;
	shared->exitLink = x->link;
	return x->reason;

L_ret:
	CPU->pc = load(4, address);
	x = op->exit;
	leaveAt(x);
	shared->cycles = cycles + (int32_t) x->clocks;
	return EXIT_JUMPED;
L_reti: {
	uint32_t const sr = load(2, address);
	uint32_t const pc = load(4, address + 2);
	ngpCpuReti(sr);
	CPU->pc = pc;
	x = op->exit;
	leaveAt(x);
	shared->cycles = cycles + (int32_t) x->clocks;
	return EXIT_JUMPED;
}

#define CONDITION(cc) \
L_branch_##cc: \
	if (holds(cc)) { \
		x = op->exit; \
		goto leave; \
	} \
	NEXT; \
L_skipUnless_##cc: \
	op += holds(cc) ? 1 : op->slow; \
	GO;
	CONDITIONS(CONDITION)

L_nop:
	NEXT;
L_carry:
	CPU->cf = op->imm < 2 ? (uint8_t) op->imm : op->imm == 2 ? !CPU->cf : !CPU->zf;
	CPU->nf = 0;
	CPU->hf = 0;
	NEXT;
L_setCond:
	put(op->step, op->r, holds(op->imm));
	NEXT;
L_inc1:
	put(1, op->r, incDec(false, 1, get(1, op->r), op->imm));
	NEXT;
L_dec1:
	put(1, op->r, incDec(true, 1, get(1, op->r), op->imm));
	NEXT;
L_bit: // (imm: the bit's mask, none where the register is too short)
	CPU->nf = 0;
	CPU->vf = 0;
	CPU->hf = 1;
	CPU->sf = 0;
	CPU->zf = !(get(2, op->r) & op->imm);
	NEXT;

	// Memory operands' addresses, for the operations that need them apart
#define ODD(address) (cycles += (int32_t) (((address) & 1) * op->extra))
L_addressAbs:
	address = op->imm;
	NEXT;
L_addressReg: {
	uint32_t const a = (get(4, op->m) + op->disp) & 0xffffff;
	if (!IN_RAM(a, op->s)) {
		SLOW;
	}
	address = a;
	ODD(a);
	NEXT;
}
L_addressPre: {
	uint32_t const p = get(4, op->m) - op->step;
	if (!IN_RAM(p & 0xffffff, op->s)) {
		SLOW;
	}
	put(4, op->m, p);
	address = p & 0xffffff;
	ODD(address);
	NEXT;
}
L_addressPost: {
	uint32_t const p = get(4, op->m);
	if (!IN_RAM(p & 0xffffff, op->s)) {
		SLOW;
	}
	put(4, op->m, p + op->step);
	address = p & 0xffffff;
	ODD(address);
	NEXT;
}
L_lda: { // (the modes that step the register: imm added before, step after)
	uint32_t const p = get(4, op->m) + op->disp;
	if (op->extra) {
		put(4, op->m, p + (uint32_t) (int8_t) op->step);
	}
	put(op->s, op->r, p);
	NEXT;
}
L_mbit: { // (s: which, imm: the bit's mask)
	uint32_t v = load(1, address);
	if (op->s == BIT_BIT || op->s == BIT_TSET) {
		CPU->nf = 0;
		CPU->vf = 0;
		CPU->hf = 1;
		CPU->sf = 0;
		CPU->zf = !(v & op->imm);
		if (op->s == BIT_BIT) {
			NEXT;
		}
	}
	v = op->s == BIT_RES ? v & ~op->imm : op->s == BIT_CHG ? v ^ op->imm : v | op->imm;
	store(1, address, v);
	NEXT;
}

#define SIZED(size, _) \
L_ldi_##size: \
	put(size, op->r, op->imm); \
	NEXT; \
L_ldr_##size: \
	put(size, op->r, get(size, op->s)); \
	NEXT; \
L_ex_##size: { \
	uint32_t const a = get(size, op->r), b = get(size, op->s); \
	put(size, op->r, b); \
	put(size, op->s, a); \
	NEXT; \
} \
L_add_##size: \
	put(size, op->r, get(size, op->r) + op->imm); \
	NEXT; \
L_extz_##size: \
	put(size, op->r, get(size / 2 ? size / 2 : 1, op->r)); \
	NEXT; \
L_exts_##size: { \
	uint32_t const v = get(size / 2 ? size / 2 : 1, op->r); \
	put(size, op->r, size == 4 ? (uint32_t) (int32_t) (int16_t) v : (uint32_t) (int32_t) (int8_t) v); \
	NEXT; \
} \
L_cpl_##size: \
	put(size, op->r, ~get(size, op->r)); \
	CPU->nf = 1; \
	CPU->hf = 1; \
	NEXT; \
L_neg_##size: \
	put(size, op->r, alu(OP_SUB, size, 0, get(size, op->r), true)); \
	NEXT; \
L_res_##size: \
	put(size, op->r, get(size, op->r) & ~op->imm); \
	NEXT; \
L_set_##size: \
	put(size, op->r, get(size, op->r) | op->imm); \
	NEXT; \
L_chg_##size: \
	put(size, op->r, get(size, op->r) ^ op->imm); \
	NEXT; \
L_loadAbs_##size: \
	put(size, op->r, load(size, op->imm)); \
	NEXT; \
L_loadReg_##size: { \
	uint32_t const a = (get(4, op->m) + op->disp) & 0xffffff; \
	if (__builtin_expect(!IN_RAM(a, size), 0)) { \
		SLOW; \
	} \
	if (size > 1) { \
		ODD(a); \
	} \
	put(size, op->r, load(size, a)); \
	NEXT; \
} \
L_loadPre_##size: \
L_loadPost_##size: { \
	uint32_t const p = get(4, op->m) + op->disp; \
	uint32_t const a = p & 0xffffff; \
	if (__builtin_expect(!IN_RAM(a, size), 0)) { \
		SLOW; \
	} \
	put(4, op->m, p + op->step); \
	if (size > 1) { \
		ODD(a); \
	} \
	put(size, op->r, load(size, a)); \
	NEXT; \
} \
L_storeAbs_##size: \
	store(size, op->imm, get(size, op->s)); \
	NEXT; \
L_storeReg_##size: { \
	uint32_t const a = (get(4, op->m) + op->disp) & 0xffffff; \
	if (__builtin_expect(!IN_RAM(a, size), 0)) { \
		SLOW; \
	} \
	if (size > 1) { \
		ODD(a); \
	} \
	store(size, a, get(size, op->s)); \
	NEXT; \
} \
L_storePre_##size: \
L_storePost_##size: { \
	uint32_t const p = get(4, op->m) + op->disp; \
	uint32_t const a = p & 0xffffff; \
	if (__builtin_expect(!IN_RAM(a, size), 0)) { \
		SLOW; \
	} \
	put(4, op->m, p + op->step); \
	if (size > 1) { \
		ODD(a); \
	} \
	store(size, a, get(size, op->s)); \
	NEXT; \
} \
L_storeImm_##size: \
	store(size, address, op->imm); \
	NEXT; \
L_minc_##size: \
	store(size, address, incDec(false, size, load(size, address), op->imm)); \
	NEXT; \
L_mdec_##size: \
	store(size, address, incDec(true, size, load(size, address), op->imm)); \
	NEXT; \
L_mshift_##size: \
	store(size, address, shift(op->s, size, load(size, address))); \
	NEXT; \
L_mpush_##size: { \
	uint32_t const p = get(4, op->m) - size; \
	uint32_t const a = p & 0xffffff; \
	if (!IN_RAM(a, size)) { \
		SLOW; \
	} \
	uint32_t const v = load(size, op->imm); \
	put(4, op->m, p); \
	ODD(a); \
	store(size, a, v); \
	NEXT; \
} \
L_mldm_##size: \
	store(size, op->imm, load(size, address)); \
	NEXT; \
L_djnz_##size: { \
	uint32_t const v = (get(size, op->r) - 1) & maskOf(size); \
	put(size, op->r, v); \
	if (v) { \
		x = op->exit; \
		goto leave; \
	} \
	NEXT; \
}
	SIZES(SIZED, )

#define ALU_PLACES(kind, size) \
L_ALU_RR_##kind##_##size: { \
	uint32_t const v = alu(kind, size, get(size, op->r), get(size, op->s), true); \
	if (kind != OP_CP) { \
		put(size, op->r, v); \
	} \
	NEXT; \
} \
L_ALU_RI_##kind##_##size: { \
	uint32_t const v = alu(kind, size, get(size, op->r), op->imm, true); \
	if (kind != OP_CP) { \
		put(size, op->r, v); \
	} \
	NEXT; \
} \
L_ALU_RM_##kind##_##size: { \
	uint32_t const s = load(size, address); \
	uint32_t const v = alu(kind, size, get(size, op->r), s, true); \
	if (kind != OP_CP) { \
		put(size, op->r, v); \
	} \
	NEXT; \
} \
L_ALU_RR_QUIET_##kind##_##size: { \
	uint32_t const v = alu(kind, size, get(size, op->r), get(size, op->s), false); \
	if (kind != OP_CP) { \
		put(size, op->r, v); \
	} \
	NEXT; \
} \
L_ALU_RI_QUIET_##kind##_##size: { \
	uint32_t const v = alu(kind, size, get(size, op->r), op->imm, false); \
	if (kind != OP_CP) { \
		put(size, op->r, v); \
	} \
	NEXT; \
} \
L_ALU_RM_QUIET_##kind##_##size: { \
	uint32_t const s = load(size, address); \
	uint32_t const v = alu(kind, size, get(size, op->r), s, false); \
	if (kind != OP_CP) { \
		put(size, op->r, v); \
	} \
	NEXT; \
} \
L_ALU_MR_##kind##_##size: { \
	uint32_t const t = load(size, address); \
	uint32_t const v = alu(kind, size, t, get(size, op->s), true); \
	if (kind != OP_CP) { \
		store(size, address, v); \
	} \
	NEXT; \
} \
L_ALU_MI_##kind##_##size: { \
	uint32_t const t = load(size, address); \
	uint32_t const v = alu(kind, size, t, op->imm, true); \
	if (kind != OP_CP) { \
		store(size, address, v); \
	} \
	NEXT; \
}
	ALUS(ALU_PLACES, 1)
	ALUS(ALU_PLACES, 2)
	ALUS(ALU_PLACES, 4)
}

// Making a block's operations

struct Maker {
	struct Block* block;
	struct Op* op;
	struct Exit* exit;
	unsigned rfp;
	// (slow holds the instruction's number until the operations are placed, for those marked)
	const struct Step* step;
	int index;
	struct Exit* linked[4 * MAX_BLOCK_INSTS + 4];
	uint64_t keys[4 * MAX_BLOCK_INSTS + 4];
	int linkCount;
};

static struct Op* add(struct Maker* m, const void* handler) {
	struct Op* o = m->op++;
	memset(o, 0, sizeof(*o));
	o->handler = handler;
	o->slow = m->index;
	return o;
}

static uint16_t place(const struct Maker* m, unsigned id, unsigned size) {
	return (uint16_t) registerOffset(id, size, m->rfp);
}

static void fillExit(struct Exit* x, const struct Boundary* b, unsigned clocks, int reason) {
	memset(x, 0, sizeof(*x));
	x->pc = b->pc;
	x->mar = b->mar;
	x->op = b->op;
	x->pic = b->pic;
	x->head = b->head;
	x->size = b->size;
	x->known = b->known;
	x->clocks = clocks;
	x->reason = reason;
	uint8_t keep[4], bytes[4];
	for (int n = 0; n < 4; ++n) {
		bool const written = b->written >> n & 1;
		keep[n] = written ? 0 : 0xff;
		bytes[n] = written ? b->piq[n] : 0;
	}
	memcpy(&x->queueKeep, keep, 4);
	memcpy(&x->queue, bytes, 4);
}

// The way out one way of an instruction, on to the block there (by a link) or back with a reason
static struct Exit* makeExit(struct Maker* m, const struct Step* step, int way, int reason) {
	struct Exit* x = m->exit++;
	fillExit(x, &step->after[way], step->before + step->clocks[way], reason < 0 ? EXIT_LINK : reason);
	if (reason < 0) {
		m->linked[m->linkCount] = x;
		m->keys[m->linkCount++] = boundaryKey(&step->after[way], m->rfp);
	}
	return x;
}

static void addExit(struct Maker* m, const struct Step* step, int way, int reason) {
	add(m, at.exit)->exit = makeExit(m, step, way, reason);
}

static unsigned log2Size(unsigned size) {
	return size >> 1;
}

// A memory operand's part of an operation that has it in itself; which of the four modes
static const void* const* withOperand(struct Maker* m, struct Op* o, const struct Inst* in, const void* const* const modes[4]) {
	o->extra = (uint8_t) m->step->extra;
	if (in->mem == MEM_ABS) {
		o->imm = in->memDisp;
		return modes[0];
	}
	o->m = place(m, in->memReg, 4);
	if (in->mem == MEM_PRE) {
		o->disp = 0u - in->memStep;
		return modes[2];
	}
	if (in->mem == MEM_POST) {
		o->step = in->memStep;
		return modes[3];
	}
	o->disp = in->mem == MEM_REGD ? in->memDisp : 0;
	return modes[1];
}

// The operation that works a memory operand's address out for the next
static void addAddress(struct Maker* m, const struct Inst* in) {
	struct Op* o = add(m, NULL);
	o->extra = (uint8_t) m->step->extra;
	if (in->mem == MEM_ABS) {
		o->handler = at.addressAbs;
		o->imm = in->memDisp;
		return;
	}
	o->m = place(m, in->memReg, 4);
	o->s = in->memSize;
	o->step = in->memStep;
	o->disp = in->mem == MEM_REGD ? in->memDisp : 0;
	o->handler = in->mem == MEM_PRE ? at.addressPre : in->mem == MEM_POST ? at.addressPost : at.addressReg;
}

// Whether the flags an instruction leaves are all written again before anything can see them: what comes
// next reads none, and can't leave the block before it has written them
static bool flagsDead(const struct Step* steps, int count, int i) {
	for (int k = i + 1; k < count; ++k) {
		const struct Inst* in = &steps[k].in;
		switch (in->kind) {
		case K_NOP:
		case K_LDI:
		case K_LDR:
		case K_EX:
		case K_LDA:
		case K_EXTZ:
		case K_EXTS:
		case K_RES:
		case K_SET:
		case K_CHG:
			break;
		case K_INC:
		case K_DEC:
			if (in->size == 1) {
				return false;
			}
			break;
		case K_NEG:
			return true;
		case K_ALU:
		case K_MALU:
		case K_MALUW:
			// (one the interpreter does instead writes them too)
			return in->alu != OP_ADC && in->alu != OP_SBC;
		default:
			return false;
		}
	}
	return false;
}

static void makeInst(struct Maker* m, const struct Step* step, bool quiet, bool last, bool endStep) {
	const struct Inst* in = &step->in;
	unsigned const size = in->size, z = log2Size(size);
	struct Op* o;
	switch (in->kind) {
	case K_NOP:
		break;
	case K_CARRY:
		add(m, at.carry)->imm = in->alu;
		break;
	case K_LDI:
		o = add(m, at.ldi[z]);
		o->r = place(m, in->reg, size);
		o->imm = in->imm;
		break;
	case K_LDR:
	case K_EX:
		o = add(m, in->kind == K_LDR ? at.ldr[z] : at.ex[z]);
		o->r = place(m, in->reg, size);
		o->s = place(m, in->src, size);
		break;
	case K_ALU:
		o = add(m, at.alu[in->srcImm ? (quiet ? ALU_RI_QUIET : ALU_RI) : (quiet ? ALU_RR_QUIET : ALU_RR)][in->alu][z]);
		o->r = place(m, in->reg, size);
		if (in->srcImm) {
			o->imm = in->imm;
		} else {
			o->s = place(m, in->src, size);
		}
		break;
	case K_INC:
	case K_DEC:
		o = add(m, size != 1 ? at.add[z] : in->kind == K_INC ? at.inc1 : at.dec1);
		o->r = place(m, in->reg, size);
		o->imm = size != 1 && in->kind == K_DEC ? 0u - in->imm : in->imm;
		break;
	case K_SCC:
		o = add(m, at.setCond);
		o->r = place(m, in->reg, size);
		o->step = (uint8_t) size;
		o->imm = in->cond;
		break;
	case K_EXTZ:
	case K_EXTS:
	case K_CPL:
	case K_NEG:
		o = add(m, in->kind == K_EXTZ ? at.extz[z] : in->kind == K_EXTS ? at.exts[z] : in->kind == K_CPL ? at.cpl[z] : at.neg[z]);
		o->r = place(m, in->reg, size);
		break;
	case K_RES:
	case K_SET:
	case K_CHG:
		o = add(m, in->kind == K_RES ? at.res[z] : in->kind == K_SET ? at.set[z] : at.chg[z]);
		o->r = place(m, in->reg, size);
		o->imm = 1u << (in->imm & (8 * size - 1));
		break;
	case K_BIT:
		o = add(m, at.bit);
		o->r = place(m, in->reg, size);
		o->imm = (in->imm & 15) < 8 * size ? 1u << (in->imm & 15) : 0;
		if (size == 1 && (o->r & 1)) {
			// (it reads a word: the bit is in its high byte)
			--o->r;
			o->imm <<= 8;
		}
		break;
	case K_LDA:
		if (in->mem == MEM_ABS) {
			o = add(m, at.ldi[z]);
			o->imm = in->memDisp;
			o->r = place(m, in->reg, size);
			break;
		}
		o = add(m, at.lda);
		o->m = place(m, in->memReg, 4);
		o->r = place(m, in->reg, size);
		o->s = (uint16_t) size;
		o->disp = in->mem == MEM_REGD ? in->memDisp : in->mem == MEM_PRE ? 0u - in->memStep : 0;
		o->step = in->mem == MEM_POST ? in->memStep : 0;
		o->extra = (in->mem == MEM_PRE || in->mem == MEM_POST) && in->memStep;
		break;
	case K_MLD:
	case K_POP: {
		const void* const* const modes[4] = { at.loadAbs, at.loadReg, at.loadPre, at.loadPost };
		o = add(m, NULL);
		o->handler = withOperand(m, o, in, modes)[z];
		o->r = place(m, in->kind == K_POP ? in->src : in->reg, size);
		break;
	}
	case K_MST:
	case K_PUSH:
		if (in->srcImm) {
			addAddress(m, in);
			add(m, at.storeImm[z])->imm = in->imm;
		} else {
			const void* const* const modes[4] = { at.storeAbs, at.storeReg, at.storePre, at.storePost };
			o = add(m, NULL);
			o->handler = withOperand(m, o, in, modes)[z];
			o->s = place(m, in->src, size);
		}
		break;
	case K_MALU:
		addAddress(m, in);
		add(m, at.alu[quiet ? ALU_RM_QUIET : ALU_RM][in->alu][z])->r = place(m, in->reg, size);
		break;
	case K_MALUW:
		addAddress(m, in);
		o = add(m, at.alu[in->srcImm ? ALU_MI : ALU_MR][in->alu][z]);
		if (in->srcImm) {
			o->imm = in->imm;
		} else {
			o->s = place(m, in->src, size);
		}
		break;
	case K_MINC:
	case K_MDEC:
		addAddress(m, in);
		add(m, in->kind == K_MINC ? at.minc[z] : at.mdec[z])->imm = in->imm;
		break;
	case K_MSHIFT:
		addAddress(m, in);
		add(m, at.mshift[z])->s = in->alu;
		break;
	case K_MBIT:
		addAddress(m, in);
		o = add(m, at.mbit);
		o->s = in->alu;
		o->imm = 1u << (in->imm & 7);
		break;
	case K_MPUSH:
		o = add(m, at.mpush[z]);
		o->m = place(m, 0xfc, 4);
		o->imm = in->memDisp;
		o->extra = (uint8_t) step->extra;
		break;
	case K_MLDM:
		addAddress(m, in);
		add(m, at.mldm[z])->imm = in->target;
		break;
	case K_CALL:
	case K_CALLC:
	case K_RET:
	case K_RETC: {
		struct Op* skip = NULL;
		if ((in->kind == K_CALLC || in->kind == K_RETC) && in->cond != 8) {
			skip = add(m, at.skipUnless[in->cond]);
		}
		addAddress(m, in);
		if (in->kind == K_CALL || in->kind == K_CALLC) {
			add(m, at.storeImm[2])->imm = (in->address + in->length) & 0xffffff;
			addExit(m, step, 1, -1);
		} else {
			add(m, at.ret)->exit = makeExit(m, step, 1, EXIT_JUMPED);
		}
		if (!skip) {
			return;
		}
		skip->slow = (int32_t) (m->op - skip);
		break;
	}
	case K_RETI:
		addAddress(m, in);
		add(m, at.reti)->exit = makeExit(m, step, 1, EXIT_JUMPED);
		return;
	case K_JP:
		addExit(m, step, 1, -1);
		return;
	case K_JR:
	case K_JPC:
		if (in->cond == 0) {
			break;
		}
		if (in->cond == 8) {
			addExit(m, step, 1, -1);
			return;
		}
		add(m, at.branch[in->cond])->exit = makeExit(m, step, 1, -1);
		break;
	case K_DJNZ:
		o = add(m, at.djnz[z]);
		o->r = place(m, in->reg, size);
		o->exit = makeExit(m, step, 1, -1);
		break;
	}
	if (last && step->falls) {
		addExit(m, step, 0, endStep ? EXIT_STEP : -1);
	}
}

static unsigned mostClocks(const struct Step* s) {
	return (s->clocks[0] > s->clocks[1] ? s->clocks[0] : s->clocks[1]) + s->extra + s->slack;
}

// Whether slow is an instruction's number still, to be made the way to where the interpreter does it
static bool usesSlow(const struct Op* o) {
	for (int cc = 0; cc < 16; ++cc) {
		if (at.skipUnless[cc] && o->handler == at.skipUnless[cc]) {
			return false;
		}
	}
	return true;
}

static bool blocksCompile(struct Jit* jit, struct Block* block, const struct Step* steps, int count, bool endStep) {
	// The most any instruction takes: 6 operations and 3 ways out in each copy, and its turn for the
	// interpreter (in each)
	uint8_t* const code = jit->codeNext;
	uint8_t* const cold = jit->coldNext;
	if ((size_t) (jit->codeEnd - code) < (size_t) (16 * count + 4) * sizeof(struct Op) ||
		(size_t) (jit->coldEnd - cold) < (size_t) count * sizeof(struct Interp) + (size_t) (6 * count + 2) * sizeof(struct Exit)) {
		return false;
	}
	struct Interp* const interps = (struct Interp*) (void*) cold;
	static struct Maker maker;
	struct Maker* m = &maker;
	m->block = block;
	m->rfp = keyRfp(block->key);
	m->linkCount = 0;
	m->op = (struct Op*) (void*) code;
	m->exit = (struct Exit*) (void*) (interps + count);
	struct Op* const first = m->op;
	const struct Op* hot[MAX_BLOCK_INSTS + 1];
	const struct Op* careful[MAX_BLOCK_INSTS + 1];
	m->index = 0;
	add(m, at.head)->imm = block->worst;
	for (int i = 0; i < count; ++i) {
		m->step = &steps[i];
		m->index = i;
		hot[i] = m->op;
		bool const last = i == count - 1;
		if (steps[i].in.memSlow) {
			add(m, at.interp)->interp = &interps[i];
			// (the way out where the block goes on elsewhere is the interpreter's own)
			continue;
		}
		makeInst(m, &steps[i], flagsDead(steps, count, i), last, endStep);
	}
	struct Op* const carefulStart = m->op;
	for (int i = 0; i < count; ++i) {
		m->step = &steps[i];
		m->index = i;
		careful[i] = m->op;
		if (steps[i].in.memSlow) {
			add(m, at.interp)->interp = &interps[i];
			continue;
		}
		add(m, at.check)->imm = steps[i].before + mostClocks(&steps[i]);
		makeInst(m, &steps[i], false, i == count - 1, endStep);
	}
	struct Op* const turns = m->op;
	for (int i = 0; i < count; ++i) {
		const struct Step* s = &steps[i];
		add(m, at.interp)->interp = &interps[i];
		struct Interp* t = &interps[i];
		memset(t, 0, sizeof(*t));
		fillExit(&t->at, &s->at, 0, EXIT_LOOKUP);
		t->before = s->before;
		t->after = s->before + s->clocks[0];
		t->worst = block->worst;
		t->goesOn = s->falls && i + 1 < count;
		if (t->goesOn) {
			t->hot = hot[i + 1];
			t->careful = careful[i + 1];
			t->pc = s->after[0].pc;
			t->head = s->after[0].head;
			t->size = s->after[0].size;
			t->pic = s->after[0].pic;
		}
	}
	for (struct Op* o = first; o < turns; ++o) {
		if (o == first) {
			o->slow = (int32_t) (carefulStart - o);
		} else if (usesSlow(o)) {
			o->slow = (int32_t) (turns + o->slow - o);
		}
	}
	block->outCount = m->linkCount;
	block->out = calloc((size_t) (m->linkCount ? m->linkCount : 1), sizeof(*block->out));
	if (!block->out) {
		block->outCount = 0;
		return false;
	}
	for (int i = 0; i < m->linkCount; ++i) {
		block->out[i] = (struct Link) { .site = (uint8_t*) &m->linked[i]->to, .targetKey = m->keys[i], .from = block };
		m->linked[i]->link = &block->out[i];
	}
	block->entry = code;
	jit->codeNext = (uint8_t*) m->op;
	jit->coldNext = (uint8_t*) m->exit;
	return true;
}

static void blocksPatch(uint8_t* site, const void* target) {
	memcpy(site, &target, sizeof(target));
}

static bool blocksInit(struct Jit* jit) {
	owner = jit;
	run(NULL);
	jit->enter = run;
	return true;
}

const struct NgpBackend ngpBlocks = { .init = blocksInit, .compile = blocksCompile, .patch = blocksPatch };

#endif
