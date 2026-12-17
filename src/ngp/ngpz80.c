/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "ngp.h"

#include <string.h>

// Not ares's: the Z80 (ngpapu.c) run an instruction at a time on its bus directly, without its log, for
// an instruction that never hands over to the CPU partway (ngpapu.c's apuLoop). Whether one would is
// known only once it is done: one that would (its clock passing the CPU's, or a write the CPU or the
// sound chip sees) is put back as it was, and run the usual way. One that doesn't does just as it would
// there.

#define APU (ngp.m.apu)
#define CLOCK (ngp.m.clock)

static bool abandoned;
static uint32_t undone;
static uint16_t undoAddress[8];
static uint8_t undoData[8];

static void directStep(uint32_t clocks) {
	CLOCK[NGP_APU] += ngp.scalar[NGP_APU] * clocks;
	abandoned |= CLOCK[NGP_CPU] < CLOCK[NGP_APU];
}

static uint8_t directRead(uint16_t address) {
	if (address <= 0x0fff) {
		return APU.ram[address];
	}
	return address == 0x8000 ? APU.portData : 0x00;
}

static void directWrite(uint16_t address, uint8_t data) {
	if (abandoned) {
		return;
	}
	ngp.z80Changes++;
	if (address <= 0x0fff) {
		if (undone == sizeof undoData) {
			abandoned = true;
			return;
		}
		ngpApuAheadLog(address);
		undoAddress[undone] = address;
		undoData[undone++] = APU.ram[address];
		APU.ram[address] = data;
	} else if (address == 0x4000 || address == 0x4001 || address == 0x8000 || address == 0xc000) {
		abandoned = true;
	}
}

static void directOut(uint16_t address) {
	if (abandoned) {
		return;
	}
	ngp.z80Changes++;
	abandoned |= (address & 0xff) == 0xff;
}

#define z80 ngp.m.z80
#define Z80_STEP(clocks) directStep(clocks)
#define Z80_READ(address) directRead(address)
#define Z80_FETCH(address) directRead(address)
#define Z80_WRITE(address, data) directWrite((address), (data))
#define Z80_IN(address) ((void) (address), 0x00)
#define Z80_OUT(address, data) ((void) (data), directOut(address))
static void z80Power(int chip) __attribute__((unused)); // (ngpapu.c powers it)
#include "z80.inc"
#undef z80

// APU::main as ngpapu.c's apuMain; false if it was put back. (While the CPU's last access is to the
// Z80's RAM, the Z80's first access to it waits past the CPU's clock: not here.)
bool ngpZ80Direct(void) {
	struct Z80 const before = ngp.m.z80;
	uint64_t const clock = CLOCK[NGP_APU], changes = ngp.z80Changes;
	uint8_t const nmiLine = APU.nmiLine;
	abandoned = false;
	undone = 0;
	if (!APU.enable) {
		directStep(16);
	} else {
		if (APU.nmiLine) {
			APU.nmiLine = 0;
			z80Nmi();
		}
		if (APU.irqLine) {
			z80Irq(0xff);
		}
		z80Instruction();
	}
	if (!abandoned) {
		return true;
	}
	while (undone--) {
		APU.ram[undoAddress[undone]] = undoData[undone];
	}
	ngp.m.z80 = before;
	CLOCK[NGP_APU] = clock;
	ngp.z80Changes = changes;
	APU.nmiLine = nmiLine;
	return false;
}
