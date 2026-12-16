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
	ngpPrescalerStep(clocks);
	ngpAdcStep(clocks);
	ngpRtcStep(clocks);
	ngpWatchdogStep(clocks);
	ngpStep(clocks);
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

static uint8_t regionRead(unsigned region, uint32_t address) {
	address &= 0xffffff;
	switch (region) {
	case NGP_IO: return ngpReadIO((uint8_t) address);
	case NGP_ROM: return ngp.bios[address & 0xffff];
	case NGP_CRAM: return M.ram[address & 0x3fff];
	case NGP_ARAM: return M.apu.ram[address & 0xfff];
	case NGP_VRAM: return ngpKgeRead(address);
	case NGP_CS0: return ngpFlashRead(0, address & 0x1fffff);
	case NGP_CS1: return ngpFlashRead(1, address & 0x1fffff);
	default: return 0x00;
	}
}

static void regionWrite(unsigned region, uint32_t address, uint8_t data) {
	address &= 0xffffff;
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

static inline unsigned busWidth(uint32_t address) {
	return M.bus[busSelect(address & 0xffffff)].width;
}

static inline unsigned busSpeed(unsigned size, uint32_t address) {
	static const uint8_t waits[4] = { 2 + 2, 2 + 4, 2 + 2, 2 + 0 };
	address &= 0xffffff;
	struct NgpBus const* b = &M.bus[busSelect(address)];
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
	M.cpu.mar = address;
	unsigned const region = busSelect(address);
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
	return data;
}

static void busWrite(unsigned size, uint32_t address, uint32_t data) {
	address &= 0xffffff;
	M.cpu.mar = address;
	M.cpu.mdr = (uint16_t) data;
	unsigned const region = busSelect(address);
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
		// Not ares's, provisionally (OPEN.md 57): the mask one above the accepted interrupt's level, as the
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

// cpu.cpp: CPU::main, one turn of the CPU's loop

void ngpCpuRun(void) {
	// A block instruction a frame's end stopped (TLCS_PAUSE) goes on first: ares's run ends inside it, and
	// its next run goes on with it before anything else
	if (M.cpu.repeat) {
		tlcsInstruction();
		return;
	}
	if (interruptsFire()) {
		M.cpu.halt = 0;
		return;
	}
	if (M.cpu.halt) {
		// The console boots halted once its batteries are in, until its power button is pressed: ares
		// presses it for the player when the halt is in the BIOS
		if (ngpPrivilegedMode() && !M.controls.power) {
			M.controls.power = 1;
			M.pollPowerButtonSkipCounter = 6000; // half a second, about 30 frames of 198 lines
		}
		cpuStep(16);
		return;
	}
	tlcsInstruction();
}

void ngpCpuPower(void) {
	tlcsPower();
	// The reset vector, or VECT_SHUTDOWN if the RAM has been through the boot already (ares tests a byte
	// the BIOS writes on entering or leaving a halt, never 0): it lets the BIOS clean up as if the console
	// had been switched off before the cartridge changed
	uint32_t address = ngp.bios[0xff00] | ngp.bios[0xff01] << 8 | ngp.bios[0xff02] << 16;
	if (M.ram[0x2c7a] != 0) {
		address = ngp.bios[0xfe00] | ngp.bios[0xfe01] << 8 | ngp.bios[0xfe02] << 16;
		M.cpu.x[3] = 0x6c00; // XSP: the system calls need a stack
	}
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
