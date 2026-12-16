/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"

#include <stdlib.h>
#include <string.h>

// ares's ngp/system and its scheduler (ares/scheduler), for the Neo Geo Pocket.
//
// ares runs each part as a thread with a 64-bit clock: a step adds the clocks times the part's scalar
// (2^63 - 1 over its frequency), and a part that got ahead hands over to one behind. Each part starts at
// its place in the scheduler's list (its uniqueID), so no two are ever level. The CPU, after each step,
// runs every other part, in the list's order, that is behind it; a part, once running, goes on until it
// hands over. Here each part is a function that runs from where it stopped until it hands over (ngpkge.c,
// ngpapu.c), and the clocks, scalars and list are ares's, so every part sees the others as it would in
// ares. A frame ends where the display reaches line 152, in the middle of its turn and of the CPU's
// instruction, as in ares; here the rest of that instruction runs before the run returns, so buttons
// changed for the next frame are seen from the next instruction on (ares sees them from the same point).

struct Ngp ngp;

#define M (ngp.m)

enum { MIBIT = 0x20000 };

// The scheduler

void ngpUpdateNext(void) {
	uint64_t next = UINT64_MAX;
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		if (t != NGP_CPU && M.clock[t] < next) {
			next = M.clock[t];
		}
	}
	ngp.next = next;
}

// Scheduler::exit: every clock less the least (each less its uniqueID), so none overflows
static void reduce(void) {
	uint64_t least = UINT64_MAX;
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		if (M.clock[t] - t < least) {
			least = M.clock[t] - t;
		}
	}
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] -= least;
	}
	ngpUpdateNext();
}

void ngpThreadRecreate(unsigned thread) {
	unsigned n = 0;
	for (unsigned i = 0; i < NGP_THREADS; i++) {
		if (M.order[i] != thread) {
			M.order[n++] = M.order[i];
		}
	}
	M.order[n] = (uint8_t) thread;
	// Its uniqueID is its number (ares gives the first unused, and only the Z80 is ever made again), and
	// its clock that past the furthest ahead of the rest
	uint64_t most = 0;
	for (unsigned i = 0; i < n; i++) {
		unsigned const t = M.order[i];
		if (M.clock[t] - t > most) {
			most = M.clock[t] - t;
		}
	}
	M.clock[thread] = most + thread;
	ngpUpdateNext();
}

// Thread::synchronize(): each part behind the CPU, in the list's order, run until it isn't
void ngpCatchUp(void) {
	for (unsigned i = 0; i < NGP_THREADS; i++) {
		unsigned const t = M.order[i];
		while (t != NGP_CPU && M.clock[t] < M.clock[NGP_CPU]) {
			switch (t) {
			case NGP_APU: ngpApuRun(); break;
			case NGP_KGE: ngpKgeRun(); break;
			default: ngpPsgRun(); break;
			}
		}
	}
	ngpUpdateNext();
}

void ngpStep(unsigned clocks) {
	M.clock[NGP_CPU] += (uint64_t) clocks * ngp.scalar[NGP_CPU];
	if (M.clock[NGP_CPU] > ngp.next) {
		ngpCatchUp();
	}
}

// Running

void ngpRunFrame(uint16_t buttons) {
	if (!ngp.rom) {
		return;
	}
	ngp.buttons = buttons;
	ngp.runEnd = false;
	ngp.soundFrames = 0;
	while (!ngp.runEnd) {
		ngpCpuRun();
	}
	reduce();
}

// Loading and power

static bool chipSize(size_t size) {
	return size == 4 * MIBIT || size == 8 * MIBIT || size == 16 * MIBIT;
}

bool ngpLoad(enum NgpModel model, const uint8_t* rom, size_t romSize, const uint8_t* bios, size_t biosSize) {
	ngpUnload();
	size_t const first = romSize < 16 * MIBIT ? romSize : 16 * MIBIT;
	if (biosSize != 0x10000 || !chipSize(first)) {
		return false;
	}
	ngp.rom = malloc(romSize);
	ngp.bios = malloc(0x10000);
	if (!ngp.rom || !ngp.bios) {
		ngpUnload();
		return false;
	}
	memcpy(ngp.rom, rom, romSize);
	memcpy(ngp.bios, bios, 0x10000);
	ngp.romSize = romSize;

	memset(&M, 0, sizeof M);
	M.model = (uint8_t) model;
	// Cartridge::connect: the first 16 Mbit on chip 0, the rest on chip 1 (if ares knows its size)
	ngpFlashReset(0, (uint32_t) first);
	ngpFlashReset(1, chipSize(romSize - first) ? (uint32_t) (romSize - first) : 0);
	ngp.flash[0] = ngp.rom;
	ngp.flash[1] = ngp.rom + first;

	// System::load: the parts in the scheduler's list in the order ares makes them, with their scalars
	M.order[0] = NGP_CPU;
	M.order[1] = NGP_APU;
	M.order[2] = NGP_KGE;
	M.order[3] = NGP_PSG;
	uint64_t const second = UINT64_MAX >> 1;
	ngp.scalar[NGP_CPU] = ngp.scalar[NGP_KGE] = second / 6144000;
	ngp.scalar[NGP_APU] = second / 3072000;
	ngp.scalar[NGP_PSG] = second / 192000;

	ngpKgeColors();
	ngpSoundSetup();
	ngpPower();
	return true;
}

void ngpUnload(void) {
	free(ngp.rom);
	free(ngp.bios);
	ngp.rom = ngp.bios = NULL;
	ngp.flash[0] = ngp.flash[1] = NULL;
	ngp.romSize = 0;
}

// System::power. What ares leaves as it was: the RAMs (the CPU's and the Z80's), the T6W28, the buttons'
// latches and the parts' order in the scheduler's list.
void ngpPower(void) {
	// The BIOS's boot animation: a return in its place with Fast Boot, else the BIOS's own "ld"
	ngp.bios[M.model == NGP_COLOR ? 0x530c : 0x4618] = ngp.fastBoot ? 0x0e : 0xf1;
	ngpFlashPower();
	ngpCpuPower();
	ngpApuPower();
	ngpKgePower();
	ngpPsgPower();
	memset(ngp.screen, 0, sizeof ngp.screen);
	// scheduler.power(cpu): each clock at its uniqueID
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] = t;
	}
	ngpUpdateNext();
	ngp.yieldTo = NGP_CPU;
	ngp.runEnd = false;
}

// Saves: the flash as the game left it

size_t ngpSaveSize(void) {
	return ngp.romSize;
}

bool ngpSaveModified(void) {
	return M.flash[0].modified || M.flash[1].modified;
}

// States: the machine, then the flash

size_t ngpStateSize(void) {
	return sizeof M + ngp.romSize;
}

void ngpStateSave(uint8_t* data) {
	memcpy(data, &M, sizeof M);
	memcpy(data + sizeof M, ngp.rom, ngp.romSize);
}

// A crafted state brought into range wherever a field indexes an array or counts a shift; a saved one is
// left as it was. The flash chips' shapes come from the game, not the state.
bool ngpStateLoad(const uint8_t* data, size_t size) {
	if (!ngp.rom || size < ngpStateSize()) {
		return false;
	}
	struct NgpFlash const flash[2] = { M.flash[0], M.flash[1] };
	uint8_t const model = M.model;
	memcpy(&M, data, sizeof M);
	memcpy(ngp.rom, data + sizeof M, ngp.romSize);
	M.model = model;
	for (unsigned c = 0; c < 2; c++) {
		struct NgpFlash* f = &M.flash[c];
		f->size = flash[c].size;
		f->vendorID = flash[c].vendorID;
		f->deviceID = flash[c].deviceID;
		f->blockCount = flash[c].blockCount;
		for (unsigned b = 0; b < flash[c].blockCount; b++) {
			f->blocks[b].offset = flash[c].blocks[b].offset;
			f->blocks[b].length = flash[c].blocks[b].length;
			f->blocks[b].writable = f->blocks[b].writable != 0;
		}
		f->mode = f->mode <= NGP_FLASH_ACKNOWLEDGE ? f->mode : NGP_FLASH_READ;
	}
	// The scheduler's list: each part once
	unsigned seen = 0;
	for (unsigned i = 0; i < NGP_THREADS; i++) {
		seen |= M.order[i] < NGP_THREADS ? 1u << M.order[i] : 0;
	}
	if (seen != (1u << NGP_THREADS) - 1) {
		M.order[0] = NGP_CPU, M.order[1] = NGP_APU, M.order[2] = NGP_KGE, M.order[3] = NGP_PSG;
	}
	ngpCpuLoaded();
	ngpApuLoaded();
	M.clockRate &= 7;
	M.psg.stage = M.psg.stage <= 2 ? M.psg.stage : 0;
	M.psg.latchChannel &= 3;
	M.psg.noise.rate &= 3;
	for (unsigned n = 0; n < 3; n++) {
		M.psg.tone[n].volumeLeft &= 15;
		M.psg.tone[n].volumeRight &= 15;
	}
	M.psg.noise.volumeLeft &= 15;
	M.psg.noise.volumeRight &= 15;
	M.kge.stage = M.kge.stage <= 2 ? M.kge.stage : 0;
	M.kge.vlines = M.kge.vlines < 152 ? 152 : M.kge.vlines; // as a write leaves it: else no frame would end
	M.kge.x = M.kge.x <= NGP_WIDTH ? M.kge.x : 0; // NGP_WIDTH once a line's pixels are done
	M.kge.y = M.kge.y < NGP_HEIGHT ? M.kge.y : 0;
	M.kge.window.color &= 7;
	M.kge.backgroundColor &= 7;
	M.kge.planePriority &= 1;
	M.kge.colorMode &= 1;
	for (unsigned n = 0; n < 64; n++) {
		M.kge.sprite.objects[n].character &= 0x1ff;
		M.kge.sprite.objects[n].code &= 15;
		M.kge.sprite.objects[n].palette &= 1;
		M.kge.sprite.tiles[n].character &= 0x1ff;
		M.kge.sprite.tiles[n].code &= 15;
		M.kge.sprite.tiles[n].palette &= 1;
		M.kge.sprite.tiles[n].y &= 7;
	}
	for (unsigned n = 0; n < 2048; n++) {
		M.kge.attributes[n].character &= 0x1ff;
		M.kge.attributes[n].code &= 15;
		M.kge.attributes[n].palette &= 1;
	}
	for (unsigned p = 0; p < 2; p++) {
		for (unsigned q = 0; q < 2; q++) {
			for (unsigned i = 0; i < 4; i++) {
				M.kge.plane[p].palette[q][i] &= 7;
				M.kge.sprite.palette[q][i] &= 7;
			}
		}
	}
	for (unsigned c = 0; c < 256; c++) {
		M.kge.colors[c] &= 0xfff;
	}
	for (unsigned c = 0; c < 512; c++) {
		for (unsigned y = 0; y < 8; y++) {
			for (unsigned x = 0; x < 8; x++) {
				M.kge.characters[c][y][x] &= 3;
			}
		}
	}
	M.adc.channel &= 3;
	// The parts' clocks as reduce leaves them (the least, less its uniqueID, 0), none more than four frames
	// of 256 lines ahead: else one could wait 2^63 clocks for another. A saved state is already so.
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] = M.clock[t] < t ? t : M.clock[t];
	}
	reduce();
	uint64_t const ahead = 4 * 256 * 515 * ngp.scalar[NGP_KGE];
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] = M.clock[t] - t > ahead ? t + ahead : M.clock[t];
	}
	ngp.runEnd = false;
	ngp.yieldTo = NGP_CPU;
	ngpUpdateNext();
	return true;
}
