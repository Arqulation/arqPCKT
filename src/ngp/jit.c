/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#include "jit-internal.h"

#if NGP_JIT_BACKEND || NGP_BLOCKS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if NGP_JIT_BACKEND
#include <sys/mman.h>
#include "codemem.h"
#endif

#define M (ngp.m)

// The recompiler's run loop, blocks and links, laid out as arqGB's jit.c (and arqGBA's). Environment
// variables, as arqGB's ARQ_GB_*: ARQ_PCKT_JIT (1: compiled code runs the CPU, 0: the interpreter, 2: blocks
// of prepared operations (blocks.c), whatever ngpJitWanted says), ARQ_PCKT_JIT_STATS
// (counts at the end), ARQ_PCKT_JIT_CHECK (each block run unlinked, then again on the interpreter from
// the same state, and the two compared).

static struct Jit* jitState;

static struct {
	bool on, set, blocks, stats, check;
	bool read;
} debug;

static bool wanted = true;

void ngpJitWanted(bool on) {
	wanted = on;
}

static void readDebugSettings(void) {
	if (debug.read) {
		return;
	}
	debug.read = true;
	const char* on = getenv("ARQ_PCKT_JIT");
	debug.set = on && *on;
	debug.on = debug.set && *on != '0';
	debug.blocks = debug.set && *on == '2';
	debug.stats = getenv("ARQ_PCKT_JIT_STATS") != NULL;
	debug.check = getenv("ARQ_PCKT_JIT_CHECK") != NULL;
}

// Blocks

static uint32_t hashBlock(uint64_t key) {
	return (uint32_t) ((key * 0xC2B2AE3D27D4EB4Full) >> 48) & (BLOCK_HASH_SIZE - 1);
}

static struct Block* findBlock(struct Jit* jit, uint64_t key) {
	for (struct Block* b = jit->hash[hashBlock(key)]; b; b = b->hashNext) {
		if (b->key == key) {
			return b;
		}
	}
	return NULL;
}

static void registerBlock(struct Jit* jit, struct Block* block) {
	uint32_t const h = hashBlock(block->key);
	block->hashNext = jit->hash[h];
	jit->hash[h] = block;
	block->allNext = jit->all;
	jit->all = block;
	++jit->blocks;
	if (block->entry) {
		struct LookupEntry* slot = &jit->lookup[lookupHash(block->key)];
		slot->key = block->key;
		slot->entry = block->entry;
	}
}

static void freeAll(struct Jit* jit) {
	// Each block's places in the tables: a game that writes its flash or moves a bus often empties them
	// with few blocks in, where clearing them whole would take longer than all else
	for (struct Block* b = jit->all; b;) {
		struct Block* next = b->allNext;
		jit->hash[hashBlock(b->key)] = NULL;
		jit->lookup[lookupHash(b->key)] = (struct LookupEntry) { .key = ~0ull };
		free(b->out);
		free(b);
		b = next;
	}
	jit->all = NULL;
	if (jit->seenKeys <= MAX_SEEN_KEYS) {
		for (unsigned i = 0; i < jit->seenKeys; ++i) {
			jit->seenCount[jit->seen[i]] = 0;
		}
	} else {
		memset(jit->seenCount, 0, LOOKUP_SIZE);
	}
	jit->seenKeys = 0;
	jit->codeNext = jit->bodyStart;
	jit->coldNext = jit->coldStart;
	jit->blocks = 0;
}

void ngpJitFlush(void) {
	struct Jit* jit = jitState;
	if (!jit) {
		return;
	}
	++jit->flushes;
	freeAll(jit);
	memcpy(jit->bus, M.bus, sizeof(jit->bus));
	jit->flashChanges = ngp.flashRewrites;
	jit->steps = 0;
	jit->need = 0;
	jit->flushRequested = false;
}

// Compiling

// The condition codes, as tlcsCondition_, on flags given.
static bool conditionHolds(unsigned code, unsigned s, unsigned z, unsigned v, unsigned c) {
	switch (code & 15) {
	case 0: return false;
	case 1: return (s ^ v) == 1;
	case 2: return (z | (s ^ v)) == 1;
	case 3: return (c | z) == 1;
	case 4: return v == 1;
	case 5: return s == 1;
	case 6: return z == 1;
	case 7: return c == 1;
	case 8: return true;
	case 9: return (s ^ v) == 0;
	case 10: return (z | (s ^ v)) == 0;
	case 11: return (c | z) == 0;
	case 12: return v == 0;
	case 13: return s == 0;
	case 14: return z == 0;
	default: return c == 0;
	}
}

// Flags under which a condition holds (or doesn't).
static void forceCondition(struct Tlcs900* cpu, unsigned code, bool holds) {
	for (unsigned f = 0; f < 16; ++f) {
		unsigned const s = f & 1, z = f >> 1 & 1, v = f >> 2 & 1, c = f >> 3 & 1;
		if (conditionHolds(code, s, z, v, c) == holds) {
			cpu->sf = (uint8_t) s;
			cpu->zf = (uint8_t) z;
			cpu->vf = (uint8_t) v;
			cpu->cf = (uint8_t) c;
			return;
		}
	}
}

static void setRegister(struct Tlcs900* cpu, unsigned id, unsigned size, uint32_t value) {
	int const offset = registerOffset(id, size, cpu->rfp);
	memcpy((uint8_t*) cpu + offset, &value, size);
}

// The probe from a boundary, for one way of an instruction: false if it reached anything but its code.
static bool probeWay(const struct NgpProbe* fromA, const struct NgpProbe* fromB, const struct Inst* in, int way,
	struct NgpProbe* a, struct NgpProbe* b) {
	// A branch out of the code's region (into the console's RAM, say, which the probe takes for data) is
	// the interpreter's
	bool const returns = in->kind == K_RET || in->kind == K_RETC || in->kind == K_RETI;
	if (way == 1 && !returns && ngpCodeRegion(in->target) != fromA->region) {
		return false;
	}
	*a = *fromA;
	*b = *fromB;
	a->dataValue = b->dataValue = returns ? in->target : 0;
	a->slowFrom = b->slowFrom = in->memSlow ? in->memDisp & 0xffffff : 0;
	a->slowSize = b->slowSize = in->memSlow ? in->memSize : 0;
	if (in->kind == K_JR || in->kind == K_JPC || in->kind == K_CALLC || in->kind == K_RETC) {
		forceCondition(&a->cpu, in->cond, way == 1);
		forceCondition(&b->cpu, in->cond, way == 1);
	} else if (in->kind == K_DJNZ) {
		setRegister(&a->cpu, in->reg, in->size, way == 1 ? 2 : 1);
		setRegister(&b->cpu, in->reg, in->size, way == 1 ? 2 : 1);
	}
	// A memory operand's register points it at the console's RAM, at an even address (an odd one costs
	// what the compiled code adds as it runs)
	if (in->mem != MEM_NONE && in->mem != MEM_ABS) {
		uint32_t const value = in->mem == MEM_REGD ? PROBE_AT - in->memDisp : in->mem == MEM_PRE ? PROBE_AT + in->memStep : PROBE_AT;
		setRegister(&a->cpu, in->memReg, 4, value);
		setRegister(&b->cpu, in->memReg, 4, value);
	}
	if (in->kind == K_MPUSH) {
		setRegister(&a->cpu, 0xfc, 4, PROBE_AT + in->size);
		setRegister(&b->cpu, 0xfc, 4, PROBE_AT + in->size);
	}
	ngpJitProbe(a);
	ngpJitProbe(b);
	if (a->wrote || a->outside || b->wrote || b->outside || a->cpu.halt || a->clocks != b->clocks) {
		return false;
	}
	uint32_t const expected = way == 1 ? in->target : (in->address + in->length) & 0xffffff;
	return a->cpu.pc == expected && b->cpu.pc == expected;
}

static void boundaryOf(struct Boundary* out, const struct Boundary* before, const struct NgpProbe* a, const struct NgpProbe* b,
	const struct Inst* in) {
	out->pc = a->cpu.pc;
	out->head = a->cpu.piqHead;
	out->size = a->cpu.piqSize;
	out->pic = a->cpu.pic;
	out->op = in->op;
	out->mar = a->lastData ? ~0u : a->reads ? a->mar : before->mar;
	out->known = true;
	out->written = before->written;
	memcpy(out->piq, a->cpu.piq, 4);
	for (int n = 0; n < 4; ++n) {
		if (a->cpu.piq[n] == b->cpu.piq[n]) {
			out->written |= (uint8_t) (1 << n);
		}
	}
	// (mar: ~0 while nothing in the block has been on the bus, as then it is the block's start's, and
	// after a memory operand's access, which compiled code stores as it runs)
	if (!a->reads && !a->data && before->mar == ~0u) {
		out->mar = ~0u;
	}
}

// The most a return's prefetch at its target can take: it spends 2 clocks of pic, at most two accesses
#define RETURN_SLACK 16

static void returnBoundary(struct Boundary* out, const struct Boundary* before, const struct NgpProbe* a, const struct NgpProbe* b) {
	out->pc = ~0u;
	out->head = 0;
	out->size = 0;
	out->pic = 0;
	out->mar = ~0u;
	out->written = before->written;
	memcpy(out->piq, a->dataEnd.piq, 4);
	for (int n = 0; n < 4; ++n) {
		if (a->dataEnd.piq[n] == b->dataEnd.piq[n]) {
			out->written |= (uint8_t) (1 << n);
		}
	}
}

static struct Block* compileBlock(struct Jit* jit, uint64_t key) {
	uint32_t const pc = keyPc(key);
	unsigned const rfp = keyRfp(key);
	struct Block* block = calloc(1, sizeof(*block));
	block->key = key;
	block->pc = pc;
	unsigned const region = ngpCodeRegion(pc);
	static struct Step steps[MAX_BLOCK_INSTS];
	int count = 0;
	bool endStep = true;
	if (region != NGP_IO) {
		struct NgpProbe a, b;
		memset(&a, 0, sizeof(a));
		a.cpu = M.cpu;
		a.cpu.pc = pc;
		a.cpu.rfp = (uint8_t) rfp;
		a.cpu.piqHead = (uint8_t) (key >> 26 & 3);
		a.cpu.piqSize = (uint8_t) (key >> 28 & 7);
		a.cpu.pic = (uint8_t) (key >> 32);
		a.cpu.repeat = 0;
		a.cpu.halt = 0;
		a.region = region;
		b = a;
		for (int n = 0; n < 4; ++n) {
			a.cpu.piq[n] = 0x00;
			b.cpu.piq[n] = 0xff;
		}
		for (unsigned k = 0; k < a.cpu.piqSize; ++k) {
			unsigned const slot = (a.cpu.piqHead + k) & 3;
			a.cpu.piq[slot] = b.cpu.piq[slot] = ngpCodePeek(pc + k);
		}
		struct Boundary at = { .pc = pc, .mar = ~0u, .head = a.cpu.piqHead, .size = a.cpu.piqSize, .pic = a.cpu.pic };
		unsigned clocks = 0, extra = 0;
		unsigned const wait = ngpCodeSpeed(1, 0x4000);
		while (count < MAX_BLOCK_INSTS) {
			struct Step* step = &steps[count];
			memset(step, 0, sizeof(*step));
			if (!decodeInst(&step->in, a.cpu.pc, rfp)) {
				break;
			}
			const struct Inst* in = &step->in;
			bool const returns = in->kind == K_RET || in->kind == K_RETC || in->kind == K_RETI;
			bool const branches = in->kind == K_JP || in->kind == K_CALL || returns || in->kind == K_DJNZ || in->kind == K_JPC ||
				in->kind == K_CALLC || (in->kind == K_JR && in->cond != 0);
			step->falls = !instEnds(in);
			step->taken = branches;
			struct NgpProbe ways[2][2];
			bool ok = true;
			unsigned most = 0;
			for (int way = 0; way < 2 && ok; ++way) {
				if ((way == 0 && !step->falls) || (way == 1 && !step->taken)) {
					continue;
				}
				ok = probeWay(&a, &b, in, way, &ways[way][0], &ways[way][1]);
				if (ok) {
					boundaryOf(&step->after[way], &at, &ways[way][0], &ways[way][1], in);
					step->clocks[way] = ways[way][0].clocks;
					unsigned const pieces = ways[way][0].pieceCount;
					step->pieceCount[way] = (uint8_t) (pieces <= MAX_PIECES ? pieces : 0xff);
					memcpy(step->pieces[way], ways[way][0].pieces, sizeof(step->pieces[way]));
					if (returns && way == 1) {
						// A return: the state as its jump left it, before the prefetch at its target (the run
						// loop's), with its clocks then (the jump counted what pic held), PC from the stack
						returnBoundary(&step->after[way], &at, &ways[way][0], &ways[way][1]);
						step->clocks[way] = ways[way][0].dataEnd.clocks + ways[way][0].dataEnd.pic;
						// (its steps to the jump's: the prefetch at the target is the run loop's)
						if (step->pieceCount[way] != 0xff) {
							step->pieceCount[way] = (uint8_t) (ways[way][0].dataEnd.pieces + (ways[way][0].dataEnd.pic != 0));
						}
					}
					most = step->clocks[way] > most ? step->clocks[way] : most;
				}
			}
			if (ok && in->kind != K_LDA) {
				unsigned sized = 0;
				for (int way = 0; way < 2; ++way) {
					if ((way == 0 && step->falls) || (way == 1 && step->taken)) {
						sized = ways[way][0].sized > sized ? ways[way][0].sized : sized;
					}
				}
				step->extra = wait * sized;
			}
			step->slack = returns ? RETURN_SLACK : 0;
			if (!ok || clocks + extra + most + step->extra + step->slack > MAX_BLOCK_CLOCKS) {
				// A block too long in clocks goes on in the next (an instruction the probe couldn't follow is
				// the interpreter's)
				endStep = !ok;
				break;
			}
			step->before = clocks;
			step->extraBefore = extra;
			step->at = at;
			++count;
			if (!step->falls) {
				endStep = false;
				break;
			}
			a = ways[0][0];
			b = ways[0][1];
			at = step->after[0];
			clocks += step->clocks[0];
			extra += step->extra;
			if (count == MAX_BLOCK_INSTS) {
				endStep = false;
			}
		}
	}
	block->count = count;
	if (count) {
		unsigned worst = 0;
		for (int i = 0; i < count; ++i) {
			for (int way = 0; way < 2; ++way) {
				if ((way == 0 && steps[i].falls) || (way == 1 && steps[i].taken)) {
					unsigned const total = steps[i].before + steps[i].clocks[way] + steps[i].extraBefore + steps[i].extra + steps[i].slack;
					worst = total > worst ? total : worst;
				}
			}
		}
		block->worst = worst;
		if (!jit->backend->compile(jit, block, steps, count, endStep)) {
			free(block);
			return NULL;
		}
		++jit->compiles;
	} else {
		++jit->failed;
	}
	block->valid = true;
	registerBlock(jit, block);
	return block;
}

// The block for a key, compiled once the run loop has met it often enough; NULL while it hasn't, or if
// the code memory is full (it is emptied, and compiling starts again).
static struct Block* getBlock(struct Jit* jit, uint64_t key) {
	struct Block* block = findBlock(jit, key);
	if (block) {
		return block;
	}
	uint8_t* seen = &jit->seenCount[lookupHash(key)];
	if (*seen < COMPILE_AFTER) {
		if (jit->seenKeys < MAX_SEEN_KEYS) {
			jit->seen[jit->seenKeys] = (uint16_t) lookupHash(key);
		}
		jit->seenKeys += jit->seenKeys <= MAX_SEEN_KEYS;
		++*seen;
		return NULL;
	}
	block = compileBlock(jit, key);
	if (!block) {
		ngpJitFlush();
	}
	return block;
}

static void linkExit(struct Jit* jit, struct Link* link, struct Block* target) {
	if (link->to || !target->entry) {
		return;
	}
	link->to = target;
	link->nextIncoming = target->incoming;
	target->incoming = link;
	jit->backend->patch(link->site, target->entry);
}

// The check: a block's run against the interpreter's from the same state.

// Check mode: the whole console saved before a block, then put back and run by the interpreter to where
// the block left it, and the two compared (but the Z80's jump buffer, which only its runs use)
static struct Ngp checkBefore, checkAfter;
static uint8_t aheadBefore[65536], aheadAfter[65536];

void* ngpApuAheadState(size_t* size);

static void checkStart(void) {
	size_t size;
	void* ahead = ngpApuAheadState(&size);
	checkBefore = ngp;
	memcpy(aheadBefore, ahead, size);
}

static void checkAgainst(uint64_t key) {
	size_t size;
	void* ahead = ngpApuAheadState(&size);
	checkAfter = ngp;
	memcpy(aheadAfter, ahead, size);
	ngp = checkBefore;
	memcpy(ahead, aheadBefore, size);
	struct Tlcs900 const* want = &checkAfter.m.cpu;
	int n = 0;
	while (n < 4 * MAX_BLOCK_INSTS && (M.cpu.pc != want->pc || M.cpu.piqHead != want->piqHead || M.cpu.piqSize != want->piqSize ||
		M.cpu.pic != want->pic || ngp.cpuClocks < checkAfter.cpuClocks)) {
		ngpCpuExact();
		++n;
	}
	memset(&checkAfter.apuYield, 0, sizeof(checkAfter.apuYield));
	NgpJumpBuffer yield;
	memcpy(&yield, &ngp.apuYield, sizeof(yield));
	memset(&ngp.apuYield, 0, sizeof(ngp.apuYield));
	bool const same = !memcmp(&ngp, &checkAfter, sizeof(ngp)) && !memcmp(ahead, aheadAfter, size);
	memcpy(&ngp.apuYield, &yield, sizeof(yield));
	if (!same) {
		fprintf(stderr, "pckt jit: block %06x (key %012llx) differs after %d instructions:", keyPc(key), (unsigned long long) key, n);
		const uint8_t* x = (const uint8_t*) &ngp;
		const uint8_t* y = (const uint8_t*) &checkAfter;
		int shown = 0;
		for (size_t i = 0; i < sizeof(ngp) && shown < 40; ++i) {
			if (x[i] != y[i] && (i < offsetof(struct Ngp, apuYield) || i >= offsetof(struct Ngp, apuYield) + sizeof(ngp.apuYield))) {
				fprintf(stderr, " %zu:%02x/%02x", i, x[i], y[i]);
				++shown;
			}
		}
		fprintf(stderr, "%s clocks %llu/%llu\n", memcmp(ahead, aheadAfter, size) ? " (run-ahead)" : "",
			(unsigned long long) ngp.cpuClocks, (unsigned long long) checkAfter.cpuClocks);
	}
}

// The run loop

// Compiled code making an instruction's clock steps one by one: first all it counted before it
void ngpJitSettle(unsigned before) {
	struct Jit* jit = jitState;
	int32_t const counted = jit->shared.cycles + (int32_t) jit->shared.budget + (int32_t) before;
	if (counted > 0) {
		ngpCpuCommit((unsigned) counted);
	}
	jit->shared.cycles = -(int32_t) jit->shared.budget - (int32_t) before;
}

// ... and after it, on in the block when the run loop would do nothing first (no interrupt to take, the
// frame not at its end, and the buses and flash as the block was compiled for), with a new budget
unsigned ngpJitResume(unsigned before) {
	struct Jit* jit = jitState;
	if (ngp.runEnd || ngpCpuWouldInterrupt() || jit->flashChanges != ngp.flashRewrites || memcmp(jit->bus, M.bus, sizeof(jit->bus)) ||
		M.flash[0].mode != NGP_FLASH_READ || M.flash[1].mode != NGP_FLASH_READ) {
		return 0;
	}
	uint32_t const budget = ngpCpuBudget();
	jit->shared.budget = budget;
	jit->shared.cycles = -(int32_t) budget - (int32_t) before;
	++jit->resumes;
	return 1;
}

void ngpJitPiece(unsigned clocks) {
	ngpCpuCommit(clocks);
}

void ngpJitPieceAt(unsigned clocks, uint32_t mar) {
	M.cpu.mar = mar;
	ngpCpuCommit(clocks);
}

// Why an instruction went to the interpreter (for the statistics)
enum Cause { C_STEP, C_FLASH, C_NEED, C_UNSEEN, C_EMPTY, C_QUEUE, C_RAM, C_CAUSES };
static char const* const causeNames[C_CAUSES] = { "step", "flash", "time", "unseen", "uncompilable", "queue", "outside" };
static uint64_t ldirTo[4096], ldirFrom[4096];
static uint64_t opCounts[65536], absCounts[4096], causeClocks[C_CAUSES], compiledClocks, boundaryClocks;
// For time: which limit the budget had (timers, Z80 in step, Z80 ahead, the display), and its size
static uint64_t limitCounts[4], budgetLog[16], needLog[16];

static unsigned log2of(uint32_t n) {
	unsigned k = 0;
	while (n > 1 && k < 15) {
		n >>= 1;
		++k;
	}
	return k;
}

static void noteLimit(uint32_t budget, uint32_t need) {
	unsigned const rate = M.clockRate & 7;
	uint64_t const flush = ngp.pending < ngp.pendingBound ? (uint64_t) (ngp.pendingBound - ngp.pending - 1) >> rate : 0;
	unsigned which = 0;
	if (flush > budget) {
		which = M.clock[NGP_APU] <= M.clock[NGP_KGE] ? (M.clock[NGP_APU] > M.clock[NGP_CPU] + 64 * ngp.scalar[NGP_CPU] ? 2 : 1) : 3;
	}
	++limitCounts[which];
	++budgetLog[log2of(budget)];
	++needLog[log2of(need)];
}

static void interpret(struct Jit* jit, enum Cause cause) {
	if (!debug.stats) {
		ngpCpuExact();
		++jit->interpreted;
		return;
	}
	uint64_t const start = ngp.cpuClocks;
	uint32_t const at = M.cpu.pc;
	unsigned index = 0;
	if (ngpCodeRegion(M.cpu.pc) == NGP_IO) {
		++jit->interpretedElsewhere;
		cause = C_RAM;
	} else {
		uint32_t const pc = M.cpu.pc;
		unsigned const op = ngpCodePeek(pc);
		unsigned second = 0;
		if ((op >= 0x80 && op <= 0xbf) || (op >= 0xc0 && (op & 15) <= 5 && (op & 15) != 3 && op < 0xf6)) {
			struct Inst in;
			memset(&in, 0, sizeof(in));
			in.address = pc;
			uint32_t at;
			second = decodeMemory(&in, op, &at, M.cpu.rfp) ? ngpCodePeek(at) : 0xff;
			if (in.mem == MEM_ABS) {
				++absCounts[in.memDisp >> 12 & 0xfff];
			}
		} else if (op == 0xc7 || op == 0xd7 || op == 0xe7) {
			second = ngpCodePeek(pc + 2);
		} else if (op >= 0xc8) {
			second = ngpCodePeek(pc + 1);
		}
		index = op << 8 | second;
		if (op >= 0x80 && op < 0xa0 && second == 0x11) {
			// LDIR: where to (XDE, or XIX after 0x85 or 0x95), and from (XHL or XIY)
			uint32_t const to = (op & 7) == 5 ? M.cpu.x[0] : *(uint32_t*) ((uint8_t*) &M.cpu + registerOffset(0xe8, 4, M.cpu.rfp));
			uint32_t const from = (op & 7) == 5 ? M.cpu.x[1] : *(uint32_t*) ((uint8_t*) &M.cpu + registerOffset(0xec, 4, M.cpu.rfp));
			++ldirTo[to >> 12 & 0xfff];
			++ldirFrom[from >> 12 & 0xfff];
		}
	}
	ngpCpuExact();
	++jit->interpreted;
	uint64_t const clocks = ngp.cpuClocks - start;
	causeClocks[cause] += clocks;
	if (cause != C_RAM) {
		opCounts[index] += clocks;
	}
	(void) at;
}

bool ngpJitActive(void) {
	return jitState != NULL;
}

// The live bytes of the queue are the code's (a block is compiled from the code)
static bool queueIsCode(void) {
	for (unsigned k = 0; k < M.cpu.piqSize; ++k) {
		if (M.cpu.piq[(M.cpu.piqHead + k) & 3] != ngpCodePeek(M.cpu.pc + k)) {
			return false;
		}
	}
	return true;
}

void ngpJitRunLoop(void) {
	struct Jit* jit = jitState;
	while (!ngp.runEnd) {
		uint64_t const before = ngp.cpuClocks;
		if (!ngpCpuBoundary()) {
			boundaryClocks += ngp.cpuClocks - before;
			continue;
		}
		boundaryClocks += ngp.cpuClocks - before;
		if (jit->steps) {
			--jit->steps;
			interpret(jit, C_STEP);
			continue;
		}
		if (jit->flashChanges != ngp.flashRewrites || memcmp(jit->bus, M.bus, sizeof(jit->bus)) || jit->flushRequested) {
			if (debug.stats) {
				for (unsigned i = 0; i < NGP_BUSES; ++i) {
					if (memcmp(&jit->bus[i], &M.bus[i], sizeof(M.bus[i]))) {
						++jit->busFlushes[i];
					}
				}
				jit->flashFlushes += jit->flashChanges != ngp.flashRewrites;
			}
			ngpJitFlush();
		}
		if (M.flash[0].mode != NGP_FLASH_READ || M.flash[1].mode != NGP_FLASH_READ) {
			interpret(jit, C_FLASH);
			continue;
		}
		uint32_t const budget = ngpCpuBudget();
		if (jit->need) {
			if (budget < jit->need) {
				if (debug.stats) {
					noteLimit(budget, jit->need);
				}
				interpret(jit, C_NEED);
				continue;
			}
			jit->need = 0;
		}
		uint64_t const key = blockKey(M.cpu.pc, M.cpu.rfp, M.cpu.piqHead, M.cpu.piqSize, M.cpu.pic);
		struct LookupEntry* cached = &jit->lookup[lookupHash(key)];
		void* entry = cached->key == key ? cached->entry : NULL;
		enum Cause cause = C_QUEUE;
		if (!entry) {
			struct Block* block = getBlock(jit, key);
			entry = block ? block->entry : NULL;
			cause = !block ? C_UNSEEN : C_EMPTY;
			if (entry) {
				cached->key = key;
				cached->entry = entry;
				cause = C_QUEUE;
			}
		}
		if (!entry || !queueIsCode()) {
			interpret(jit, cause);
			continue;
		}
		if (debug.check) {
			checkStart();
		}
		uint64_t const enteredAt = ngp.cpuClocks;
		jit->shared.cycles = -(int32_t) budget;
		jit->shared.budget = budget;
		++jit->entries;
		int const reason = jit->enter(entry);
		++jit->exits[reason];
		// (the budget is the block's last: it goes on with a new one after an event within it)
		uint32_t const counted = (uint32_t) (jit->shared.cycles + (int32_t) jit->shared.budget);
		if (counted) {
			bool const endedBefore = ngp.runEnd;
			ngpCpuCommit(counted);
			if (debug.stats && !endedBefore && ngp.runEnd) {
				static int shown;
				if (shown++ < 10) {
					fprintf(stderr, "pckt jit: overshoot: block %06x reason %d budget %u counted %u entered at %llu pc now %06x\n", keyPc(key), reason,
						jit->shared.budget, counted, (unsigned long long) enteredAt, (unsigned) M.cpu.pc);
				}
			}
		}
		if (reason == EXIT_JUMPED) {
			ngpCpuFinishJump();
		}
		compiledClocks += ngp.cpuClocks - enteredAt;
		if (debug.check) {
			checkAgainst(key);
		}
		switch (reason) {
		case EXIT_CHECK:
			jit->need = jit->shared.need;
			break;
		case EXIT_STEP:
			jit->steps = 1;
			break;
		case EXIT_LINK: {
			struct Link* link = jit->shared.exitLink;
			if (debug.check) {
				break;
			}
			uint64_t const target = link->targetKey;
			struct Block* block = getBlock(jit, target);
			if (block && block->valid && link->from->valid) {
				linkExit(jit, link, block);
			}
			break;
		}
		default:
			break;
		}
	}
}

static void printStats(const struct Jit* jit) {
	fprintf(stderr, "pckt jit: %llu resumes\n", (unsigned long long) jit->resumes);
	fprintf(stderr, "pckt jit: %llu entries, exits check %llu lookup %llu link %llu step %llu; %llu compiles, %llu not compilable, "
		"%llu interpreted, %llu flushes, %zu KiB code\n",
		(unsigned long long) jit->entries, (unsigned long long) jit->exits[EXIT_CHECK], (unsigned long long) jit->exits[EXIT_LOOKUP],
		(unsigned long long) jit->exits[EXIT_LINK], (unsigned long long) jit->exits[EXIT_STEP], (unsigned long long) jit->compiles,
		(unsigned long long) jit->failed, (unsigned long long) jit->interpreted, (unsigned long long) jit->flushes,
		(size_t) ((jit->codeNext - jit->bodyStart) + (jit->coldNext - jit->coldStart)) >> 10);
	uint64_t interpreted = 0;
	for (int i = 0; i < C_CAUSES; ++i) {
		interpreted += causeClocks[i];
	}
	uint64_t const total = compiledClocks + interpreted + boundaryClocks;
	fprintf(stderr, "pckt jit: clocks compiled %.2f%%, interpreted %.2f%%, halted, spin skips or interrupts %.2f%%; interpreted by cause:",
		100.0 * compiledClocks / (total ? total : 1), 100.0 * interpreted / (total ? total : 1), 100.0 * boundaryClocks / (total ? total : 1));
	for (int i = 0; i < C_CAUSES; ++i) {
		fprintf(stderr, " %s %.2f%%", causeNames[i], 100.0 * causeClocks[i] / (total ? total : 1));
	}
	fprintf(stderr, "\n");
	fprintf(stderr, "pckt jit: time limits: timers %llu, Z80 in step %llu, Z80 ahead %llu, display %llu; budget log2",
		(unsigned long long) limitCounts[0], (unsigned long long) limitCounts[1], (unsigned long long) limitCounts[2], (unsigned long long) limitCounts[3]);
	for (int i = 0; i < 16; ++i) {
		fprintf(stderr, " %llu", (unsigned long long) budgetLog[i]);
	}
	fprintf(stderr, "; need log2");
	for (int i = 0; i < 16; ++i) {
		fprintf(stderr, " %llu", (unsigned long long) needLog[i]);
	}
	fprintf(stderr, "\n");
	for (int k = 0; k < 24; ++k) {
		unsigned best = 0;
		for (unsigned i = 1; i < 65536; ++i) {
			best = opCounts[i] > opCounts[best] ? i : best;
		}
		if (!opCounts[best]) {
			break;
		}
		fprintf(stderr, "pckt jit: interpreted %02x.%02x %.2f%%\n", best >> 8, best & 0xff, 100.0 * opCounts[best] / (total ? total : 1));
		opCounts[best] = 0;
	}
	fprintf(stderr, "pckt jit: LDIR to (4 KiB pages):");
	for (unsigned i = 0; i < 4096; ++i) {
		if (ldirTo[i] > 100) {
			fprintf(stderr, " %03x:%llu", i, (unsigned long long) ldirTo[i]);
		}
	}
	fprintf(stderr, "; from:");
	for (unsigned i = 0; i < 4096; ++i) {
		if (ldirFrom[i] > 100) {
			fprintf(stderr, " %03x:%llu", i, (unsigned long long) ldirFrom[i]);
		}
	}
	fprintf(stderr, "\n");
	fprintf(stderr, "pckt jit: interpreted outside the cartridge (RAM, or flash not in its read mode) %llu\n",
		(unsigned long long) jit->interpretedElsewhere);
	fprintf(stderr, "pckt jit: interpreted absolute operands by 4 KiB:");
	for (unsigned i = 0; i < 4096; ++i) {
		if (absCounts[i] > 1000) {
			fprintf(stderr, " %03x:%llu", i, (unsigned long long) absCounts[i]);
		}
	}
	fprintf(stderr, "\n");
	fprintf(stderr, "pckt jit: flushes for the flash %llu, buses", (unsigned long long) jit->flashFlushes);
	for (unsigned i = 0; i < NGP_BUSES; ++i) {
		fprintf(stderr, " %llu", (unsigned long long) jit->busFlushes[i]);
	}
	fprintf(stderr, "\n");
}

static void statsAtExit(void) {
	if (jitState) {
		printStats(jitState);
	}
}

static void freeCode(struct Jit* jit) {
#if NGP_JIT_BACKEND
	if (jit->mapped) {
		munmap(jit->codeStart, CODE_SIZE + COLD_SIZE);
		return;
	}
#endif
	free(jit->codeStart);
}

// The code memory and the backend that fills it: the host's machine code where there is a backend for it
// and it may be run, else blocks of prepared operations
static bool chooseBackend(struct Jit* jit) {
	size_t const total = CODE_SIZE + COLD_SIZE;
#if NGP_JIT_BACKEND
	if (!debug.blocks) {
		void* code = mmap(NULL, total, PROT_READ | PROT_WRITE | PROT_EXEC, CODEMEM_FLAGS, -1, 0);
		if (code != MAP_FAILED) {
			jit->codeStart = code;
			jit->mapped = true;
			jit->backend = &ngpBackend;
			return true;
		}
	}
#endif
#if NGP_BLOCKS
	jit->codeStart = malloc(total);
	jit->backend = &ngpBlocks;
	return jit->codeStart != NULL;
#else
	return false;
#endif
}

bool ngpJitInit(void) {
	readDebugSettings();
	if (!(debug.set ? debug.on : wanted)) {
		ngpJitDeinit();
		return false;
	}
	if (jitState) {
		ngpJitFlush();
		return true;
	}
	struct Jit* jit = calloc(1, sizeof(*jit));
	if (!jit) {
		return false;
	}
	if (!chooseBackend(jit)) {
		free(jit);
		return false;
	}
	jit->codeNext = jit->codeStart;
	jit->codeEnd = jit->codeStart + CODE_SIZE;
	jit->coldNext = jit->codeEnd;
	jit->coldEnd = jit->codeEnd + COLD_SIZE;
	jit->lookup = malloc(LOOKUP_SIZE * sizeof(*jit->lookup));
	jit->seenCount = calloc(LOOKUP_SIZE, 1);
	if (!jit->lookup || !jit->seenCount || !jit->backend->init(jit)) {
		freeCode(jit);
		free(jit->lookup);
		free(jit->seenCount);
		free(jit);
		return false;
	}
	for (uint32_t i = 0; i < LOOKUP_SIZE; ++i) {
		jit->lookup[i] = (struct LookupEntry) { .key = ~0ull };
	}
	jit->bodyStart = jit->codeNext;
	jit->coldStart = jit->coldNext;
	jitState = jit;
	if (debug.stats) {
		atexit(statsAtExit);
	}
	ngpJitFlush();
	jit->flushes = 0;
	return true;
}

void ngpJitDeinit(void) {
	struct Jit* jit = jitState;
	if (!jit) {
		return;
	}
	freeAll(jit);
	freeCode(jit);
	free(jit->lookup);
	free(jit->seenCount);
	free(jit);
	jitState = NULL;
}

#endif
