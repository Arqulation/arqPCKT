/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#include "jit-internal.h"

#if NGP_JIT_BACKEND || NGP_BLOCKS

// The recompiler's probe: the CPU's own instructions (tlcs900.inc again) on a copy of its registers, with a
// bus that only fetches code and counts clocks. Compiling a block runs each instruction here from the
// queue as it will be, so the queue's bytes, its counted clocks (pic), the fetches' clocks and the last
// address the bus carried come from the interpreter itself, as they would for the CPU. Compiled code is
// made only of instructions that reach no memory but their code, so whatever they read is a fetch.

static struct NgpProbe* probe;

static void piece(unsigned clocks, unsigned kind, unsigned size, uint32_t address) {
	if (probe->pieceCount < MAX_PIECES) {
		probe->pieces[probe->pieceCount] = (struct Piece) { .clocks = (uint16_t) clocks, .kind = (uint8_t) kind,
			.size = (uint8_t) size, .address = address };
	}
	++probe->pieceCount;
}

static void dataAccess(unsigned size, uint32_t address) {
	piece(0, PIECE_DATA, size, address);
	probe->clocks += ngpCodeSpeed(size, address);
	++probe->data;
	// (only a register-based operand's, at PROBE_AT, can be at an odd address)
	probe->sized += size > 1 && nearProbe(address);
	probe->lastData = true;
	probe->dataEnd.clocks = probe->clocks;
	probe->dataEnd.pieces = probe->pieceCount;
	probe->dataEnd.pic = probe->cpu.pic;
	memcpy(probe->dataEnd.piq, probe->cpu.piq, 4);
}

static bool isData(uint32_t address) {
	return (address >= 0x4000 && address <= 0x6fff) || address - probe->slowFrom < probe->slowSize;
}

static uint32_t probeRead(unsigned size, uint32_t address) {
	address &= 0xffffff;
	if (isData(address)) {
		// The console's RAM: a memory operand's (the compiler gave it an address there)
		dataAccess(size, address);
		return probe->dataValue & (size == 4 ? 0xffffffffu : (1u << 8 * size) - 1);
	}
	probe->lastData = false;
	if (ngpCodeRegion(address) != probe->region) {
		probe->outside = true;
	}
	probe->clocks += ngpCodeSpeed(size, address);
	probe->mar = address;
	++probe->reads;
	// (busRead's accesses: a byte, or a word at an even address on a word-wide bus, is one)
	unsigned const wait = ngpCodeSpeed(1, address);
	for (unsigned n = ngpCodeSpeed(size, address) / wait; n--;) {
		piece(wait, PIECE_FETCH, 0, address);
	}
	uint32_t data = 0;
	for (unsigned n = 0; n < size; ++n) {
		data |= (uint32_t) ngpCodePeek(address + n) << 8 * n;
	}
	return data;
}

static void probeWrite(unsigned size, uint32_t address, uint32_t data) {
	(void) data;
	address &= 0xffffff;
	if (isData(address)) {
		dataAccess(size, address);
		return;
	}
	probe->wrote = true;
}

static inline void probeStep(unsigned n) {
	probe->clocks += n;
	if (n) {
		piece(n, PIECE_STEP, 0, 0);
	}
}

#define tlcs (probe->cpu)
#define TLCS_STEP(n) probeStep(n)
#define TLCS_WIDTH(address) ngpCodeWidth(address)
#define TLCS_SPEED(size, address) ngpCodeSpeed((size), (address))
#define TLCS_READ(size, address) probeRead((size), (address))
#define TLCS_WRITE(size, address, data) probeWrite((size), (address), (data))
#include "tlcs900.inc"

void ngpJitProbe(struct NgpProbe* p) {
	probe = p;
	p->clocks = 0;
	p->pieceCount = 0;
	p->reads = 0;
	p->data = 0;
	p->sized = 0;
	p->lastData = false;
	p->wrote = false;
	p->outside = false;
	tlcsInstruction();
	probe = NULL;
}

#endif
