/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#ifndef ARQPCKT_NGP_JIT_INTERNAL_H
#define ARQPCKT_NGP_JIT_INTERNAL_H

#include "jit.h"

#include <stddef.h>
#include <string.h>

// The recompiler's own structures (blocks, links) and what jit.c and the backends share, laid out as
// arqGBA's and arqGB's. Code is compiled from the BIOS and the cartridge's flash while it reads as itself.
//
// The TLCS-900/H fetches through a queue that its instructions' clocks fill (tlcs900.inc's prefetch), so
// what an instruction costs, and what the queue holds after it, depend on the queue before it. A block is
// compiled for one state of the queue at its start, which is part of its key, and the state at each of
// its ends is worked out by the probe (jitprobe.c), which runs the interpreter's own instructions over
// the code. Compiled code runs only where all of its clocks end before the next thing the CPU's steps
// would run (ngpCpuBudget): none of its steps then does anything but count, so it counts them at once.

enum {
	MAX_BLOCK_INSTS = 48,
	// The most clocks a block may count, to fit the check at its head
	MAX_BLOCK_CLOCKS = 4000,
	LOOKUP_BITS = 16,
	LOOKUP_SIZE = 1 << LOOKUP_BITS,
	// The code memory. A full one is emptied (ngpJitFlush).
	CODE_SIZE = 16 << 20,
	COLD_SIZE = 4 << 20,
	BLOCK_HASH_SIZE = 1 << 16,
	// Times the run loop meets a key before compiling a block there
	COMPILE_AFTER = 1,
	// Keys met since the last flush that are kept to be cleared one by one
	MAX_SEEN_KEYS = 4096,
};

enum ExitReason {
	// The time ran out at a block's head; the state is its start's.
	EXIT_CHECK,
	// A branch whose target the lookup table didn't have.
	EXIT_LOOKUP,
	// A direct branch that isn't linked yet; exitLink is the link to patch.
	EXIT_LINK,
	// Stopped before an instruction compiled code leaves to the interpreter.
	EXIT_STEP,
	// A return: PC is its target, and the queue as the jump left it, before the prefetch after it
	// (ngpCpuFinishJump), which depends on where the target is.
	EXIT_JUMPED,
	EXIT_REASONS,
};

// A key: the PC, the register bank, and the queue (the slot it reads next, the bytes it holds, the
// clocks it has counted). The other registers don't change what the code there does or costs.
static inline uint64_t blockKey(uint32_t pc, unsigned rfp, unsigned head, unsigned size, unsigned pic) {
	return (uint64_t) (pc & 0xffffff) | (uint64_t) (rfp & 3) << 24 | (uint64_t) (head & 3) << 26 | (uint64_t) (size & 7) << 28 |
		(uint64_t) (pic & 0xff) << 32;
}

static inline uint32_t keyPc(uint64_t key) {
	return (uint32_t) key & 0xffffff;
}

static inline unsigned keyRfp(uint64_t key) {
	return (unsigned) (key >> 24) & 3;
}

static inline uint32_t lookupHash(uint64_t key) {
	uint64_t h = key * 0x9E3779B97F4A7C15ull;
	return (uint32_t) (h >> (64 - LOOKUP_BITS));
}

struct LookupEntry {
	uint64_t key;
	void* entry;
};

// The probe: the CPU's registers, which it runs one instruction on, the region its code is in (and
// whether a fetch left it), what the bus did and the clocks counted.
// One of an instruction's clock steps, as the interpreter makes them (cpuStep's): one with the bus's
// last address as it was, a fetch's access (MAR its address), or a data access (MAR its address, its
// accesses as many as its size and address take; the address PROBE_AT's offset from a register's, else
// a constant)
enum { PIECE_STEP, PIECE_FETCH, PIECE_DATA };
#define MAX_PIECES 24
struct Piece {
	uint16_t clocks;
	uint8_t kind, size;
	uint32_t address;
};

struct NgpProbe {
	struct Tlcs900 cpu;
	struct Piece pieces[MAX_PIECES];
	unsigned pieceCount; // (past MAX_PIECES: too many to make one by one)
	unsigned region;
	unsigned clocks;
	// Fetches, and the console's RAM read or written (data, sized accesses: words and longs)
	unsigned reads;
	unsigned data, sized;
	uint32_t mar;
	bool lastData;
	bool wrote;
	bool outside;
	// What a data read gives (a return's target: the code's own address, so the fetches after it stay in
	// the code's region), and the clocks, pic and queue as the last data access left them
	uint32_t dataValue;
	// A constant operand outside the console's RAM, taken for data
	uint32_t slowFrom, slowSize;
	struct {
		unsigned clocks, pieces;
		uint8_t pic, piq[4];
	} dataEnd;
};
void ngpJitProbe(struct NgpProbe* probe);

// Exports of ngpcpu.c's for the recompiler
bool ngpCpuBoundary(void);
void ngpCpuExact(void);
void ngpCpuCommit(unsigned clocks);
void ngpCpuFinishJump(void);
bool ngpCpuWouldInterrupt(void);
void ngpCpuReti(uint32_t sr);
void ngpCpuDataSteps(unsigned size, uint32_t address);
uint32_t ngpCpuBusRead(unsigned size, uint32_t address);
void ngpCpuBusWrite(unsigned size, uint32_t address, uint32_t data);
// For compiled code making an instruction's clock steps one by one (jit.c)
unsigned ngpJitResume(unsigned before);
void ngpJitSettle(unsigned before);
void ngpJitPiece(unsigned clocks);
void ngpJitPieceAt(unsigned clocks, uint32_t mar);
uint32_t ngpCpuBudget(void);
unsigned ngpCodeRegion(uint32_t address);
unsigned ngpCodeWidth(uint32_t address);
unsigned ngpCodeSpeed(unsigned size, uint32_t address);
uint8_t ngpCodePeek(uint32_t address);

#include "jit-decode.h"

// The CPU at an instruction's boundary as compiled code leaves it: the PC, the queue (its counted clocks
// and the slots written since the block's start, with their bytes), the last instruction's first byte,
// and the last address the bus carried.
struct Boundary {
	uint32_t pc;
	uint32_t mar;
	uint8_t head, size, pic, op;
	uint8_t piq[4];
	// The slots written since the block's start
	uint8_t written;
	// Whether op and the queue are the block's own (not the state it was entered with)
	bool known;
};

static inline uint64_t boundaryKey(const struct Boundary* b, unsigned rfp) {
	return blockKey(b->pc, rfp, b->head, b->size, b->pic);
}

// An instruction as compiled: what it is, and where it leaves the CPU. A branch's taken way is way 1;
// way 0 is the next instruction's (none for one that always branches).
struct Step {
	struct Inst in;
	struct Boundary after[2];
	unsigned clocks[2];
	// Clocks counted in the block before it; the most an odd address could add to it, and to the
	// instruction (one access for each word or long at an odd address)
	unsigned before;
	unsigned extraBefore, extra;
	// Clocks the time check allows beyond it: a return's, for the prefetch at its target the run loop
	// makes (so that, too, comes before the next event)
	unsigned slack;
	// The boundary before it, for a guard that leaves to the interpreter there
	struct Boundary at;
	bool taken, falls;
	// Its clock steps each way, for the copy that makes them one by one where an event falls in it
	struct Piece pieces[2][MAX_PIECES];
	uint8_t pieceCount[2];
};

struct Block;

struct Link {
	uint8_t* site;
	uint8_t* stub;
	uint64_t targetKey;
	struct Block* from;
	struct Block* to;
	struct Link* nextIncoming;
};

// A compiled run of instructions, entered at its first.
struct Block {
	uint64_t key;
	uint32_t pc;
	// The most clocks any way through it counts
	unsigned worst;
	int count;
	bool valid;
	uint8_t* entry;
	struct Link* incoming;
	struct Link* out;
	int outCount;
	struct Block* hashNext;
	struct Block* allNext;
};

// What compiled code and the run loop share: compiled code counts clocks in cycles up from minus the
// clocks it may count, and leaves why it left, and the link to patch.
struct JitShared {
	int32_t cycles;
	uint32_t reason;
	struct Link* exitLink;
	// The clocks the block whose check stopped it needs
	uint32_t need;
	// The clocks the run loop let the block count (cycles started at minus this)
	uint32_t budget;
};

struct Jit {
	const struct NgpBackend* backend;
	// Whether the code memory was mapped (for machine code), not allocated
	bool mapped;
	uint8_t* codeStart;
	uint8_t* codeNext;
	uint8_t* codeEnd;
	uint8_t* coldNext;
	uint8_t* coldEnd;
	int (*enter)(void* entry);
	uint8_t* exitRoutine;
	uint8_t* exitLinkRoutine;
	uint8_t* bodyStart;
	uint8_t* coldStart;
	struct LookupEntry* lookup;
	uint8_t* seenCount;
	uint16_t seen[MAX_SEEN_KEYS];
	unsigned seenKeys;
	struct Block* hash[BLOCK_HASH_SIZE];
	struct Block* all;
	struct JitShared shared;
	// The bus as blocks were compiled for it, and the flash's changes then
	struct NgpBus bus[NGP_BUSES];
	uint32_t flashChanges;
	// Instructions the interpreter still owes (EXIT_STEP), and the clocks a block stopped at its head needs
	unsigned steps;
	uint32_t need;
	bool flushRequested;
	// Counts for ARQ_PCKT_JIT_STATS
	uint64_t entries, resumes, exits[EXIT_REASONS], compiles, failed, interpreted, flushes, blocks;
	uint64_t flashFlushes, busFlushes[NGP_BUSES], interpretedElsewhere;
};

// A backend: a64/backend.c's makes machine code, blocks.c's operations for its own C function
struct NgpBackend {
	bool (*init)(struct Jit* jit);
	bool (*compile)(struct Jit* jit, struct Block* block, const struct Step* steps, int count, bool endStep);
	// A link's site made to go to a block
	void (*patch)(uint8_t* site, const void* target);
};
extern const struct NgpBackend ngpBackend, ngpBlocks;

#endif
