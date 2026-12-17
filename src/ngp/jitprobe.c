/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#include "jit-internal.h"

#if NGP_JIT_BACKEND

// The recompiler's probe: the CPU's own instructions (tlcs900.inc again) on a copy of its registers, with a
// bus that only fetches code and counts clocks. Compiling a block runs each instruction here from the
// queue as it will be, so the queue's bytes, its counted clocks (pic), the fetches' clocks and the last
// address the bus carried come from the interpreter itself, as they would for the CPU. Compiled code is
// made only of instructions that reach no memory but their code, so whatever they read is a fetch.

static struct NgpProbe* probe;

static uint32_t probeRead(unsigned size, uint32_t address) {
	address &= 0xffffff;
	if (ngpCodeRegion(address) != probe->region) {
		probe->outside = true;
	}
	probe->clocks += ngpCodeSpeed(size, address);
	probe->mar = address;
	++probe->reads;
	uint32_t data = 0;
	for (unsigned n = 0; n < size; ++n) {
		data |= (uint32_t) ngpCodePeek(address + n) << 8 * n;
	}
	return data;
}

static inline void probeStep(unsigned n) {
	probe->clocks += n;
}

#define tlcs (probe->cpu)
#define TLCS_STEP(n) probeStep(n)
#define TLCS_WIDTH(address) ngpCodeWidth(address)
#define TLCS_SPEED(size, address) ngpCodeSpeed((size), (address))
#define TLCS_READ(size, address) probeRead((size), (address))
#define TLCS_WRITE(size, address, data) ((void) (address), (void) (data), probe->wrote = true)
#include "tlcs900.inc"

void ngpJitProbe(struct NgpProbe* p) {
	probe = p;
	p->clocks = 0;
	p->reads = 0;
	p->wrote = false;
	p->outside = false;
	tlcsInstruction();
	probe = NULL;
}

#endif
