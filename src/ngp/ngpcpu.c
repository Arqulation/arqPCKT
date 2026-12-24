/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"

#include <string.h>

// ares's ngp/cpu: the TLCS-900/H's loop, its bus (memory.cpp) and its interrupt controller
// (interrupts.cpp). The chip's other parts are in ngpio.c.

#define M (ngp.m)

// cpu.cpp: the CPU's clock moved on at its rate (6.144 MHz >> clockRate), the chip's counters with it,
// and the other parts caught up
static inline void cpuStep(unsigned clocks) {
	clocks <<= M.clockRate & 7;
	ngp.cpuClocks += clocks;
	ngp.pending += clocks;
	if (ngp.pending >= ngp.pendingBound) {
		ngpPeripheralsFlush();
	}
	// (ngpStep, here so as not to be a call)
	M.clock[NGP_CPU] += (uint64_t) clocks * ngp.scalar[NGP_CPU];
	if (M.clock[NGP_CPU] > ngp.next) {
		ngpCatchUp();
	}
}

// memory.cpp

enum { BYTE = 1, WORD = 2 };

static inline unsigned csSelected(unsigned bus, uint32_t address) {
	struct NgpBus const* b = &M.bus[bus];
	return b->enable && !((address ^ b->address) & ~b->mask & 0xffffff);
}

// The region an access at a 24-bit address goes to, in ares's order
static inline unsigned busSelect(uint32_t address) {
	if (address <= 0x0000ff) {
		return NGP_IO;
	}
	if (address >= 0xff0000) {
		return NGP_ROM;
	}
	if (address >= 0x004000 && address <= 0x006fff) {
		return NGP_CRAM;
	}
	if (address >= 0x007000 && address <= 0x007fff) {
		return NGP_ARAM;
	}
	if (address >= 0x008000 && address <= 0x00bfff) {
		return NGP_VRAM;
	}
	if (csSelected(NGP_CS0, address)) {
		return NGP_CS0;
	}
	if (csSelected(NGP_CS1, address)) {
		return NGP_CS1;
	}
	if (M.bus[NGP_CS2].enable) {
		// The TMP95C061's CS2 covers 000080-ffffff, but the Neo Geo Pocket's I/O is at 000000-0000ff: ares
		// guesses the fixed range starts above it
		if (!M.bus[NGP_CS2].mode ? address >= 0x000100 : csSelected(NGP_CS2, address)) {
			return NGP_CS2;
		}
	}
	if (csSelected(NGP_CS3, address)) {
		return NGP_CS3;
	}
	return NGP_CSX;
}

// PCKT_BIOS_TRACE (tests/trace.c): a build that logs the BIOS calls, for checking an open BIOS against the console's
#ifdef PCKT_BIOS_TRACE
void traceRead(unsigned, uint32_t, uint32_t); void traceWrite(unsigned, uint32_t, uint32_t); void traceIrq(void); void traceBoundary(void);
#define TRACE(x) x
#else
#define TRACE(x)
#endif
static uint8_t regionRead(unsigned region, uint32_t address) {
	address &= 0xffffff;
	switch (region) {
	case NGP_IO: ngp.volatileRead = true; return ngpReadIO((uint8_t) address);
	case NGP_ROM: return ngp.bios[address & 0xffff];
	case NGP_CRAM: return M.ram[address & 0x3fff];
	case NGP_ARAM:
		ngp.volatileRead = true;
		ngp.z80Changes++; // the Z80 waits while the CPU is there
		return M.apu.ram[address & 0xfff];
	case NGP_VRAM:
		// The display's counters and status, which its events change (its others reach the CPU as
		// interrupts, which are changes)
		ngp.volatileRead |= (address & 0x3fff) == 0x0008 || (address & 0x3fff) == 0x0009 || (address & 0x3fff) == 0x0010;
		return ngpKgeRead(address);
	case NGP_CS0: return ngpFlashRead(0, address & 0x1fffff);
	case NGP_CS1: return ngpFlashRead(1, address & 0x1fffff);
	default: return 0x00;
	}
}

static void regionWrite(unsigned region, uint32_t address, uint8_t data) {
	address &= 0xffffff;
	ngp.changes++;
	if (region == NGP_IO || region == NGP_ARAM) {
		ngp.z80Changes++; // its RAM, port, lines or power
	}
	switch (region) {
	case NGP_IO: ngpWriteIO((uint8_t) address, data); break;
	case NGP_ROM: break; // ares's Readable ignores writes
	case NGP_CRAM: M.ram[address & 0x3fff] = data; break;
	case NGP_ARAM: M.apu.ram[address & 0xfff] = data; break;
	case NGP_VRAM: ngpKgeWrite(address, data); break;
	case NGP_CS0: ngpFlashWrite(0, address & 0x1fffff, data); break;
	case NGP_CS1: ngpFlashWrite(1, address & 0x1fffff, data); break;
	default: break;
	}
}

// Bus::wait: an access's clocks, 2 and its waits
static inline void busWait(unsigned region) {
	static const uint8_t waits[4] = { 2 + 2, 2 + 4, 2 + 2, 2 + 0 };
	cpuStep(waits[M.bus[region].timing & 3]);
}

// The region the prefetch's last access looked up, which its next steps look up again (tlcsPrefetch_
// asks its width, then its speed, then reads it). Nothing between them changes the chip selects.
static uint32_t lastAddress = 0xffffffff;
static unsigned lastRegion;

static inline unsigned busRegion(uint32_t address) {
	if (address != lastAddress) {
		lastAddress = address;
		lastRegion = busSelect(address);
	}
	return lastRegion;
}

static inline unsigned busWidth(uint32_t address) {
	return M.bus[busRegion(address & 0xffffff)].width;
}

static inline unsigned busSpeed(unsigned size, uint32_t address) {
	static const uint8_t waits[4] = { 2 + 2, 2 + 4, 2 + 2, 2 + 0 };
	address &= 0xffffff;
	struct NgpBus const* b = &M.bus[busRegion(address)];
	unsigned const w = waits[b->timing & 3];
	if (b->width == BYTE) {
		return w * size;
	}
	if (size == 1) {
		return w;
	}
	if (size == 2) {
		return address & 1 ? w * 2 : w;
	}
	return address & 1 ? w * 3 : w * 2;
}

// Bus::read: on a byte-wide bus each byte is an access; on a word-wide one each aligned pair is
static uint32_t busRead(unsigned size, uint32_t address) {
	address &= 0xffffff;
	unsigned const region = busRegion(address);
	lastAddress = 0xffffffff; // (an access may change them)
	if (region == NGP_ARAM) {
		ngpApuSettle(); // (before its MAR: the Z80 waits while it's there)
	}
	M.cpu.mar = address;
	uint32_t data = 0;
	if (M.bus[region].width == BYTE) {
		for (unsigned n = 0; n < size; n++) {
			busWait(region);
			data |= (uint32_t) regionRead(region, address + n) << 8 * n;
		}
	} else if (size == 1) {
		busWait(region);
		data = regionRead(region, address);
	} else if (!(address & 1)) {
		for (unsigned n = 0; n < size; n += 2) {
			busWait(region);
			data |= (uint32_t) regionRead(region, address + n) << 8 * n;
			data |= (uint32_t) regionRead(region, address + n + 1) << 8 * (n + 1);
		}
	} else if (size == 2) {
		busWait(region);
		data = regionRead(region, address);
		busWait(region);
		data |= (uint32_t) regionRead(region, address + 1) << 8;
	} else {
		busWait(region);
		data = regionRead(region, address);
		busWait(region);
		data |= (uint32_t) regionRead(region, address + 1) << 8;
		data |= (uint32_t) regionRead(region, address + 2) << 16;
		busWait(region);
		data |= (uint32_t) regionRead(region, address + 3) << 24;
	}
	TRACE(traceRead(size, address, data));
	return data;
}

static void busWrite(unsigned size, uint32_t address, uint32_t data) {
	address &= 0xffffff;
	TRACE(traceWrite(size, address, data));
	unsigned const region = busRegion(address);
	lastAddress = 0xffffffff; // (an access may change them)
	if (region == NGP_ARAM) {
		ngpApuSettle();
	}
	M.cpu.mar = address;
	M.cpu.mdr = (uint16_t) data;
	if (M.bus[region].width == BYTE) {
		for (unsigned n = 0; n < size; n++) {
			busWait(region);
			regionWrite(region, address + n, (uint8_t) (data >> 8 * n));
		}
	} else if (size == 1) {
		busWait(region);
		regionWrite(region, address, (uint8_t) data);
	} else if (!(address & 1)) {
		for (unsigned n = 0; n < size; n += 2) {
			busWait(region);
			regionWrite(region, address + n, (uint8_t) (data >> 8 * n));
			regionWrite(region, address + n + 1, (uint8_t) (data >> 8 * (n + 1)));
		}
	} else if (size == 2) {
		busWait(region);
		regionWrite(region, address, (uint8_t) data);
		busWait(region);
		regionWrite(region, address + 1, (uint8_t) (data >> 8));
	} else {
		busWait(region);
		regionWrite(region, address, (uint8_t) data);
		busWait(region);
		regionWrite(region, address + 1, (uint8_t) (data >> 8));
		regionWrite(region, address + 2, (uint8_t) (data >> 16));
		busWait(region);
		regionWrite(region, address + 3, (uint8_t) (data >> 24));
	}
}

#define tlcs (ngp.m.cpu)
#define TLCS_STEP(clocks) cpuStep(clocks)
// A block instruction stops between steps at the frame's end, so a run never passes two (ngpCpuRun)
#define TLCS_PAUSE() ngp.runEnd
#define TLCS_WIDTH(address) busWidth(address)
#define TLCS_SPEED(size, address) busSpeed((size), (address))
#define TLCS_READ(size, address) busRead((size), (address))
#define TLCS_WRITE(size, address, data) busWrite((size), (address), (data))
#include "tlcs900.inc"

uint32_t ngpCpuMar(void) {
	return M.cpu.mar;
}

// The Neo Geo Pocket Color's 0x87e2 (the display's mode) can only be written by the BIOS: ares takes the
// BIOS's code as privileged
bool ngpPrivilegedMode(void) {
	return M.cpu.pc >= 0xff0000;
}

// interrupts.cpp

static void interruptPoll(struct NgpInterrupt* i, uint8_t* vector, uint8_t* priority) {
	if (!i->enable || !i->pending) {
		return;
	}
	if (!i->maskable) {
		*priority = i->priority;
		*vector = i->vector;
		return;
	}
	if (i->dmaAllowed && M.cpu.iff <= 6) {
		if (i->vector == M.dmaVector[0] || i->vector == M.dmaVector[1] || i->vector == M.dmaVector[2] ||
			i->vector == M.dmaVector[3]) {
			*priority = 6;
			*vector = i->vector;
			return;
		}
	}
	if (i->priority == 0 || i->priority == 7) {
		return;
	}
	if (i->priority >= *priority) {
		*priority = i->priority;
		*vector = i->vector;
	}
}

void ngpInterruptsPoll(void) {
	ngp.changes++;
	M.pendingPriority = 0;
	for (int n = NGP_INTERRUPTS - 1; n >= 0; n--) {
		interruptPoll(&M.interrupts[n], &M.pendingVector, &M.pendingPriority);
	}
}

static bool interruptsFire(void) {
	unsigned const priority = M.pendingPriority & 7;
	if (!priority || priority < M.cpu.iff) {
		return false;
	}
	uint8_t const vector = M.pendingVector;
	for (int n = NGP_INTERRUPTS - 1; n >= 0; n--) {
		struct NgpInterrupt* i = &M.interrupts[n];
		if (i->vector != vector) {
			continue;
		}
		if (i->line == 0 && !i->levelLow) {
			i->pending = 0;
		}
		if (i->line == 1 && !i->levelHigh) {
			i->pending = 0;
		}
	}
	unsigned channel = 4;
	for (unsigned c = 0; c < 4; c++) {
		if (vector == M.dmaVector[c]) {
			channel = c;
			break;
		}
	}
	if (channel < 4) {
		if (tlcsDma(channel)) {
			M.dmaVector[channel] = 0;
			M.interrupts[NGP_INTTC0 + channel].pending = 1;
		}
	} else {
		tlcsInterrupt(vector);
		// Not ares's (OPEN.md 57): the mask one above the accepted interrupt's level, as the
		// TMP95C061 data book has it (3.3); ares took the level of whichever was pending once the entry was done
		M.cpu.iff = (uint8_t) priority;
		if (M.cpu.iff != 7) {
			M.cpu.iff++;
		}
	}
	ngpInterruptsPoll();
	return true;
}

void ngpInterruptRaise(unsigned which) {
	struct NgpInterrupt* i = &M.interrupts[which];
	if (!i->enable || i->line == 1) {
		return;
	}
	i->line = 1;
	if (i->pending || !(i->levelHigh || i->edgeRising)) {
		return;
	}
	i->pending = 1;
	ngpInterruptsPoll();
}

void ngpInterruptLower(unsigned which) {
	struct NgpInterrupt* i = &M.interrupts[which];
	if (!i->enable || i->line == 0) {
		return;
	}
	i->line = 0;
	if (i->pending || !(i->levelLow || i->edgeFalling)) {
		return;
	}
	i->pending = 1;
	ngpInterruptsPoll();
}

void ngpInterruptSet(unsigned which, bool line) {
	if (line) {
		ngpInterruptRaise(which);
	} else {
		ngpInterruptLower(which);
	}
}

void ngpInterruptTrigger(unsigned which) {
	if (M.interrupts[which].pending) {
		return;
	}
	M.interrupts[which].pending = 1;
	ngpInterruptsPoll();
}

void ngpInterruptClear(unsigned which) {
	if (!M.interrupts[which].pending) {
		return;
	}
	M.interrupts[which].pending = 0;
	ngpInterruptsPoll();
}

void ngpInterruptSetEnable(unsigned which, bool enable) {
	if (M.interrupts[which].enable == enable) {
		return;
	}
	M.interrupts[which].enable = enable;
	ngpInterruptsPoll();
}

void ngpInterruptSetPriority(unsigned which, unsigned priority) {
	priority &= 7;
	if (M.interrupts[which].priority == priority) {
		return;
	}
	M.interrupts[which].priority = (uint8_t) priority;
	ngpInterruptsPoll();
}

static void interruptPower(unsigned which, uint8_t vector) {
	struct NgpInterrupt* i = &M.interrupts[which];
	memset(i, 0, sizeof *i);
	i->vector = vector;
	// The defaults most vectors have: CPU::power specializes the rest
	i->dmaAllowed = 1;
	i->enable = 1;
	i->maskable = 1;
	i->edgeRising = 1;
}

// ---- not ares's: spin skipping
//
// Games and the BIOS wait in short loops for an interrupt, and the Z80's sound driver in one of its own.
// Once a loop's head finds the CPU as it was there last time, with nothing it depends on changed since
// and nothing read that changes by itself, each further time round is the same, a period of clocks
// apart, until something changes. So the CPU's whole times round up to before the first thing that could
// change anything (spinJump) are taken at once: the chip's counters moved on by their clocks, the CPU's
// clock by them, and the Z80 run up to there first, its own loop taken the same way. The pictures and
// sound are ares's.

void ngpSpinReset(void) {
	lastAddress = 0xffffffff; // (the chip selects may be new)
	ngpApuAheadReset();
	ngp.pending = 0;
	ngp.pendingBound = 0;
	memset(&ngp.spinCpu, 0, sizeof ngp.spinCpu);
	memset(&ngp.spinZ80, 0, sizeof ngp.spinZ80);
	ngp.spinCpu.pc = 0xffffffffu;
}

static uint8_t addR(uint8_t r, uint8_t step) {
	return (uint8_t) ((r & 0x80) | ((r + step) & 0x7f));
}

static inline bool cpuOnZ80Ram(void) {
	return M.cpu.mar >= 0x7000 && M.cpu.mar <= 0x7fff; // the Z80 waits while it is
}

// The Z80 about to start an instruction. Its loop's head is where it was 32 instructions ago or since;
// once that finds it as it was, with nothing it depends on changed and the CPU off its RAM all the while
// (an access there is a change), each time round is the same. While it is run up to a skip's end, its
// whole times round that fit are taken at once (and R moved on by what each adds).
void ngpSpinZ80Head(void) {
	__typeof__(ngp.spinZ80)* const z = &ngp.spinZ80;
	bool const same = z->valid && M.z80.pc == z->z80.pc;
	if (z->valid && !same && ++z->since < 32) {
		return;
	}
	struct Z80 now;
	memcpy(&now, &M.z80, sizeof now);
	uint8_t const r = now.ir.byte.lo;
	now.ir.byte.lo = 0;
	if (same && !cpuOnZ80Ram() && z->changes == ngp.z80Changes && z->nmiLine == M.apu.nmiLine &&
		z->irqLine == M.apu.irqLine && z->portData == M.apu.portData && z->enable == M.apu.enable &&
		!memcmp(&now, &z->z80, sizeof now)) {
		uint64_t const period = M.clock[NGP_APU] - z->clock;
		if (period) {
			z->period = period;
			z->rStep = (uint8_t) ((r - z->r) & 0x7f);
			z->confirmed = true;
		}
		z->clock = M.clock[NGP_APU];
		z->r = r;
		z->since = 0;
		if (ngp.apuAhead && z->confirmed && M.clock[NGP_APU] < ngp.apuTarget) {
			uint64_t const times = (ngp.apuTarget - M.clock[NGP_APU] - 1) / z->period;
			if (times) {
				uint8_t const step = (uint8_t) ((times % 128) * z->rStep);
				M.clock[NGP_APU] += times * z->period;
				M.z80.ir.byte.lo = addR(M.z80.ir.byte.lo, step);
				z->clock = M.clock[NGP_APU];
				z->r = addR(r, step);
			}
		}
		return;
	}
	memcpy(&z->z80, &now, sizeof now);
	z->r = r;
	z->nmiLine = M.apu.nmiLine;
	z->irqLine = M.apu.irqLine;
	z->portData = M.apu.portData;
	z->enable = M.apu.enable;
	z->changes = ngp.z80Changes;
	z->clock = M.clock[NGP_APU];
	z->since = 0;
	z->valid = !cpuOnZ80Ram();
	z->confirmed = false;
}

// Whole times round the CPU's loop, up to before the first thing that could change anything it depends
// on: the display's next event, a timer's, the RTC's, the watchdog's or the A/D converter's. The Z80 is
// run up to there first (the loop changes nothing it sees), but stopped before it would raise or lower
// the CPU's interrupt: then only the times round that end by its clock there are taken, and the Z80 does
// that once the CPU has passed it, as it would have.
static bool spinJump(void) {
	__typeof__(ngp.spinCpu)* const c = &ngp.spinCpu;
	if (cpuOnZ80Ram()) {
		return false;
	}
	uint64_t const cpu = M.clock[NGP_CPU], scalar = ngp.scalar[NGP_CPU], kge = ngpKgeVisibleClock();
	if (kge <= cpu) {
		return false;
	}
	ngpPeripheralsFlush();
	uint64_t most = ngpClocksToEvent() - 1;
	uint64_t const toKge = (kge - cpu - 1) / scalar; // the display runs once the CPU's clock passes its
	most = toKge < most ? toKge : most;
	uint64_t times = most / c->period;
	if (!times) {
		return false;
	}
	uint64_t const span = (uint64_t) c->period * scalar;
	uint64_t const target = cpu + times * span;
	if (!ngp.apuStopped && M.clock[NGP_APU] < target) {
		ngp.apuRealCpu = cpu;
		ngp.apuTarget = target;
		M.clock[NGP_CPU] = target;
		ngp.apuAhead = true;
		while (M.clock[NGP_APU] < target && !ngp.apuStopped) {
			ngpApuRun();
		}
		ngp.apuAhead = false;
		M.clock[NGP_CPU] = cpu;
	}
	if (ngp.apuStopped) {
		// (it does that once the CPU has passed its clock: the times round that end by then)
		uint64_t const before = (M.clock[NGP_APU] - cpu) / span;
		times = before < times ? before : times;
	}
	ngpUpdateNext();
	if (!times) {
		return false;
	}
	uint32_t const clocks = (uint32_t) (times * c->period);
	ngp.pending += clocks;
	ngpPeripheralsFlush();
	ngp.cpuClocks += clocks;
	ngp.spinSkips += times;
	ngpStep(clocks);
	return true;
}

// At an instruction's start: true when whole times round the loop were taken instead
static bool spinSkip(void) {
	__typeof__(ngp.spinCpu)* const c = &ngp.spinCpu;
	uint32_t const pc = M.cpu.pc;
	if (pc != c->pc) {
		if (++c->since < 24) {
			return false;
		}
	} else if (c->changes == ngp.changes && !ngp.volatileRead && !memcmp(&c->cpu, &M.cpu, sizeof M.cpu)) {
		uint64_t const period = ngp.cpuClocks - c->clocks;
		if (period) {
			c->period = period < 0xffffffffu ? (uint32_t) period : 0;
			c->confirmed = c->period != 0;
		}
		bool const jumped = c->confirmed && spinJump();
		c->clocks = ngp.cpuClocks;
		c->changes = ngp.changes;
		c->since = 0;
		return jumped;
	}
	c->pc = pc;
	c->cpu = M.cpu;
	c->changes = ngp.changes;
	c->clocks = ngp.cpuClocks;
	c->since = 0;
	c->confirmed = false;
	ngp.volatileRead = false;
	return false;
}

// cpu.cpp: CPU::main, one turn of the CPU's loop

// What comes before an instruction: false when the turn went to something else (a block instruction going
// on, an interrupt, the halt, or a spin loop's times round), true when the instruction at PC is to run
static inline bool cpuBoundary(void) {
	// A block instruction a frame's end stopped (TLCS_PAUSE) goes on first: ares's run ends inside it, and
	// its next run goes on with it before anything else
	if (M.cpu.repeat) {
		tlcsInstruction();
		return false;
	}
	if (interruptsFire()) {
		TRACE(traceIrq());
		M.cpu.halt = 0;
		return false;
	}
	if (M.cpu.halt) {
		// The console boots halted once its batteries are in, until its power button is pressed: ares
		// presses it for the player when the halt is in the BIOS
		if (ngpPrivilegedMode() && !M.controls.power) {
			M.controls.power = 1;
			// Half a second, about 30 frames of 198 lines. The open BIOS starts a game sooner than that, and
			// the game would find the button still held: two frames are enough to wake it
			M.pollPowerButtonSkipCounter = ngp.openBios ? 400 : 6000;
		}
		cpuStep(16);
		return false;
	}
	return !spinSkip();
}

void ngpCpuRun(void) {
	if (cpuBoundary()) {
		TRACE(traceBoundary());
		tlcsInstruction();
	}
}

// For the recompiler (jit.c): the turn split where compiled code takes the instruction's place

bool ngpCpuBoundary(void) {
	bool const b = cpuBoundary();
	TRACE(if (b) traceBoundary());
	return b;
}

void ngpCpuExact(void) {
	tlcsInstruction();
}

// Whether the next boundary takes an interrupt (interruptsFire's test, with nothing done)
bool ngpCpuWouldInterrupt(void) {
	unsigned const priority = M.pendingPriority & 7;
	return priority && priority >= M.cpu.iff;
}

// The prefetch after a return compiled code made, as the interpreter makes it
void ngpCpuFinishJump(void) {
	tlcsPrefetch_(2);
}

// A data access's clock steps as busRead and busWrite make them, with no access (compiled code made it)
void ngpCpuDataSteps(unsigned size, uint32_t address) {
	address &= 0xffffff;
	unsigned const region = busRegion(address);
	lastAddress = 0xffffffff;
	M.cpu.mar = address;
	unsigned accesses;
	if (M.bus[region].width == BYTE) {
		accesses = size;
	} else if (size == 1) {
		accesses = 1;
	} else if (!(address & 1)) {
		accesses = size / 2;
	} else {
		accesses = size == 2 ? 2 : 3;
	}
	while (accesses--) {
		busWait(region);
	}
}

// An access through the bus, for compiled code (one outside the console's RAM)
uint32_t ngpCpuBusRead(unsigned size, uint32_t address) {
	return busRead(size, address) & (size == 4 ? 0xffffffffu : (1u << 8 * size) - 1);
}

void ngpCpuBusWrite(unsigned size, uint32_t address, uint32_t data) {
	busWrite(size, address, data & (size == 4 ? 0xffffffffu : (1u << 8 * size) - 1));
}

// RETI's SR and INTNEST, for compiled code (its pops are the code's)
void ngpCpuReti(uint32_t sr) {
	tlcsSetSr_(sr);
	tlcsStoreC_(2, TLCS_INTNEST, tlcsLoadC_(2, TLCS_INTNEST) - 1);
}

// Clocks compiled code counted, all at once: it ran only where none of its steps would have flushed the
// peripherals or caught the others up (ngpCpuBudget), so this is the same as its steps one by one
void ngpCpuCommit(unsigned clocks) {
	cpuStep(clocks);
}

// The most CPU clocks (before the clock rate) the CPU can count from now with no step flushing the
// peripherals or catching the others up
uint32_t ngpCpuBudget(void) {
	unsigned const rate = M.clockRate & 7;
	uint64_t const flush = ngp.pending < ngp.pendingBound ? (uint64_t) (ngp.pendingBound - ngp.pending - 1) >> rate : 0;
	uint64_t const event = M.clock[NGP_CPU] < ngp.next ? (ngp.next - M.clock[NGP_CPU]) / ngp.scalar[NGP_CPU] >> rate : 0;
	uint64_t const budget = flush < event ? flush : event;
	return budget < (1u << 24) ? (uint32_t) budget : 1u << 24;
}

// Code as the CPU fetches it, with nothing else done: the region at an address (NGP_ROM, or NGP_CS0 and
// NGP_CS1 for the flash chips when in their read mode; any other is code compiled code doesn't run),
// its bus's width and an access's clocks there, and its bytes
unsigned ngpCodeRegion(uint32_t address) {
	address &= 0xffffff;
	unsigned const region = busSelect(address);
	if (region == NGP_ROM) {
		return region;
	}
	if (region == NGP_CS0 || region == NGP_CS1) {
		struct NgpFlash const* f = &M.flash[region - NGP_CS0];
		return f->size && f->mode == NGP_FLASH_READ ? region : NGP_IO;
	}
	return NGP_IO;
}

unsigned ngpCodeWidth(uint32_t address) {
	return M.bus[busSelect(address & 0xffffff)].width;
}

unsigned ngpCodeSpeed(unsigned size, uint32_t address) {
	lastAddress = 0xffffffff;
	unsigned const speed = busSpeed(size, address);
	lastAddress = 0xffffffff;
	return speed;
}

uint8_t ngpCodePeek(uint32_t address) {
	address &= 0xffffff;
	unsigned const region = busSelect(address);
	if (region == NGP_ROM) {
		return ngp.bios[address & 0xffff];
	}
	struct NgpFlash const* f = &M.flash[region - NGP_CS0];
	return ngp.flash[region - NGP_CS0][address & 0x1fffff & (f->size - 1)];
}

void ngpCpuPower(void) {
	tlcsPower();
	// The reset vector, or VECT_SHUTDOWN if the RAM has been through the boot already (ares tests a byte
	// the BIOS writes on entering or leaving a halt, never 0): it lets the BIOS clean up as if the console
	// had been switched off before the cartridge changed. The open BIOS needs no cleaning up, and a program that
	// asked to be resumed would be, rather than reset: so only for a console's memory loaded from a file
	uint32_t address = ngp.bios[0xff00] | ngp.bios[0xff01] << 8 | ngp.bios[0xff02] << 16;
	if (M.ram[0x2c7a] != 0 && (!ngp.openBios || ngp.consoleLoaded)) {
		address = ngp.bios[0xfe00] | ngp.bios[0xfe01] << 8 | ngp.bios[0xfe02] << 16;
		M.cpu.x[3] = 0x6c00; // XSP: the system calls need a stack
	}
	ngp.consoleLoaded = false;
	tlcsJump(address);

	M.pendingVector = 0;
	M.pendingPriority = 0;

	interruptPower(NGP_NMI, 0x20);
	M.interrupts[NGP_NMI].enable = 0;
	M.interrupts[NGP_NMI].maskable = 0;
	M.interrupts[NGP_NMI].priority = 7;
	M.interrupts[NGP_NMI].line = 1;
	M.interrupts[NGP_NMI].edgeRising = 0;
	M.interrupts[NGP_NMI].edgeFalling = 1;

	interruptPower(NGP_INTWD, 0x24);
	M.interrupts[NGP_INTWD].dmaAllowed = 0;
	M.interrupts[NGP_INTWD].enable = 1;
	M.interrupts[NGP_INTWD].maskable = 0;
	M.interrupts[NGP_INTWD].priority = 7;
	M.interrupts[NGP_INTWD].line = 1;
	M.interrupts[NGP_INTWD].edgeFalling = 1;

	interruptPower(NGP_INT0, 0x28);
	interruptPower(NGP_INT4, 0x2c);
	interruptPower(NGP_INT5, 0x30);
	interruptPower(NGP_INT6, 0x34);
	interruptPower(NGP_INT7, 0x38);
	interruptPower(NGP_INTT0, 0x40);
	interruptPower(NGP_INTT1, 0x44);
	interruptPower(NGP_INTT2, 0x48);
	interruptPower(NGP_INTT3, 0x4c);
	interruptPower(NGP_INTTR4, 0x50);
	interruptPower(NGP_INTTR5, 0x54);
	interruptPower(NGP_INTTR6, 0x58);
	interruptPower(NGP_INTTR7, 0x5c);
	interruptPower(NGP_INTRX0, 0x60);
	interruptPower(NGP_INTTX0, 0x64);
	interruptPower(NGP_INTRX1, 0x68);
	interruptPower(NGP_INTTX1, 0x6c);
	interruptPower(NGP_INTAD, 0x70);
	for (unsigned c = 0; c < 4; c++) {
		interruptPower(NGP_INTTC0 + c, (uint8_t) (0x74 + 4 * c));
		M.interrupts[NGP_INTTC0 + c].dmaAllowed = 0;
	}
	memset(M.dmaVector, 0, sizeof M.dmaVector);

	ngpIoPower();

	// The bus: the BIOS's ROM, the RAMs and the display's memory are always there, the cartridge's chips
	// once the BIOS turns on their chip selects
	memset(M.bus, 0, sizeof M.bus);
	M.bus[NGP_IO].width = BYTE;
	M.bus[NGP_IO].timing = 3;
	M.bus[NGP_ROM].width = M.bus[NGP_CRAM].width = M.bus[NGP_ARAM].width = M.bus[NGP_VRAM].width = WORD;
	M.bus[NGP_ROM].timing = M.bus[NGP_CRAM].timing = M.bus[NGP_ARAM].timing = M.bus[NGP_VRAM].timing = 3;
	static const uint32_t masks[4] = { 0x1fffff, 0x3fffff, 0x7fffff, 0x7fffff };
	for (unsigned c = 0; c < 4; c++) {
		M.bus[NGP_CS0 + c].width = WORD;
		M.bus[NGP_CS0 + c].address = 0xff0000;
		M.bus[NGP_CS0 + c].mask = masks[c];
	}
	M.bus[NGP_CSX].width = WORD;

	M.clockRate = 4; // ares: not confirmed
	M.miscP5 = 0;
	M.rtsDisable = 0;
	M.pollPowerButtonSkipCounter = 0;
}

// After a state is loaded
void ngpCpuLoaded(void) {
	tlcsLoaded();
}

#ifdef PCKT_BIOS_TRACE
uint8_t tracePeek(uint32_t a) { unsigned r = busSelect(a & 0xffffff); lastAddress = 0xffffffff; return r == NGP_IO ? 0 : regionRead(r, a); }
#endif
