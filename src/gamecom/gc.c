/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "gc.h"

#include <stdlib.h>
#include <string.h>

struct Gc gc;

#define S (gc.m.cpu)
#define GC_RAM (gc.m.ram)

static uint8_t smRead(uint16_t address);
static void smWrite(uint16_t address, uint8_t data);
#define SM_UNKNOWN() (gc.unknownOps++)

#include "sm8500.inc"

// The SM8521's registers (in its internal RAM)
enum {
	R_P0 = 0x14, R_P1 = 0x15, R_P2 = 0x16, R_P3 = 0x17,
	R_MMU0 = 0x24, R_MMU1, R_MMU2, R_MMU3, R_MMU4,
	R_LCDC = 0x30, R_LCH = 0x31, R_LCV = 0x32,
	R_DMC = 0x34, R_DMX1, R_DMY1, R_DMDX, R_DMDY, R_DMX2, R_DMY2, R_DMPL, R_DMBR, R_DMVP = 0x3d,
	R_SGC = 0x40, R_SG0L = 0x42, R_SG1L = 0x44, R_SG0TH = 0x46, R_SG0TL, R_SG1TH, R_SG1TL, R_SG2L = 0x4a,
	R_SG2TH = 0x4c, R_SG2TL, R_SGDA = 0x4e,
	R_TM0C = 0x50, R_TM0D, R_TM1C, R_TM1D, R_CLKT = 0x54,
	R_SG0W = 0x60, R_SG1W = 0x70,
};

// The picture: each 40-byte line of the shown screen is a column, its top pixel in the high bits. Pixel
// values 0-3 show as the LCDC's palette picks among five levels, white to black (MAME's).

static void picture(void) {
	static const uint8_t levels[5] = { 0x00, 0x4f, 0x8f, 0xcf, 0xff };
	static const uint8_t palettes[4][4] = { { 4, 3, 2, 0 }, { 4, 3, 1, 0 }, { 4, 3, 1, 0 }, { 4, 2, 1, 0 } };
	uint8_t const lcdc = GC_RAM[R_LCDC];
	if (!(lcdc & 0x80)) {
		memset(gc.picture, 0, sizeof gc.picture);
		return;
	}
	uint32_t colours[4];
	for (unsigned i = 0; i < 4; i++) {
		uint32_t const v = levels[palettes[(lcdc >> 4) & 3][i]];
		colours[i] = v << 16 | v << 8 | v;
	}
	const uint8_t* const screen = &gc.m.vram[(lcdc & 0x40) ? 0x2000 : 0];
	for (unsigned x = 0; x < GC_WIDTH; x++) {
		const uint8_t* const line = &screen[x * 40];
		for (unsigned i = 0; i < 40; i++) {
			uint8_t const p = line[i];
			for (unsigned k = 0; k < 4; k++) {
				gc.picture[(i * 4 + k) * GC_WIDTH + x] = colours[(p >> (6 - 2 * k)) & 3];
			}
		}
	}
}

// The sound: two wavetable generators (32 4-bit samples each, stepped each 2 x SGnT states) and an 8-bit DAC,
// mixed as MAME has them (the DAC at half, the generators at a quarter each), averaged over each sample's span

enum { SAMPLE_FIFTHS = 5 * GC_CLOCK / GC_SOUND_RATE, LEVEL_MAX = 255 * 15 * 31 * 2 + 2 * 15 * 31 * 255 };

static int32_t soundLevel(void) {
	return gc.m.dac * 15 * 31 * 2 + (gc.m.channel[0].level + gc.m.channel[1].level) * 255;
}

static void soundSpan(uint64_t until) { // fifths of a state
	int32_t const level = soundLevel();
	while (gc.m.soundAt < until) {
		uint64_t const end = (gc.m.soundSample + 1) * SAMPLE_FIFTHS;
		uint64_t const to = until < end ? until : end;
		gc.m.soundSum += level * (int64_t) (to - gc.m.soundAt);
		gc.m.soundAt = to;
		if (to == end) {
			int32_t const in = (int32_t) (gc.m.soundSum * 48000 / ((int64_t) LEVEL_MAX * SAMPLE_FIFTHS));
			gc.m.highPassOut = in - gc.m.highPassIn + (int32_t) (gc.m.highPassOut * 0.995);
			gc.m.highPassIn = in;
			int32_t out = gc.m.highPassOut;
			out = out > 32767 ? 32767 : out < -32768 ? -32768 : out;
			if (gc.soundFrames < GC_SOUND_MAX) {
				gc.sound[2 * gc.soundFrames] = gc.sound[2 * gc.soundFrames + 1] = (int16_t) out;
				gc.soundFrames++;
			}
			gc.m.soundSum = 0;
			gc.m.soundSample++;
		}
	}
}

static void channelStep(unsigned c) {
	struct GcChannel* const ch = &gc.m.channel[c];
	uint16_t const t = (uint16_t) (GC_RAM[c ? R_SG1TH : R_SG0TH] << 8 | GC_RAM[c ? R_SG1TL : R_SG0TL]);
	if (ch->count > 0x1f && t) {
		ch->period = 2u * t;
		if ((GC_RAM[R_SGC] & (0x80 | (1 << c))) == (0x80 | (1 << c))) {
			ch->count = 0;
		}
	}
	if (ch->count < 0x20) {
		uint8_t const wave = GC_RAM[(c ? R_SG1W : R_SG0W) + (ch->count >> 1)];
		uint8_t const nibble = (ch->count & 1) ? wave >> 4 : wave & 15;
		uint8_t const volume = GC_RAM[c ? R_SG1L : R_SG0L];
		ch->level = (uint16_t) (nibble * (volume > 31 ? 31 : volume));
		ch->count++;
	}
	ch->next += ch->period;
}

// The sound up to this state, the generators stepping on the way
static void soundTo(uint64_t until) {
	for (;;) {
		unsigned c = gc.m.channel[1].next < gc.m.channel[0].next;
		uint64_t const at = gc.m.channel[c].next;
		if (at > until) {
			break;
		}
		soundSpan(at * 5);
		channelStep(c);
	}
	soundSpan(until * 5);
}

// The keys and the touch screen, read through the matrix P1 and P2 select

static void scanKeys(void) {
	uint16_t const select = (uint16_t) (GC_RAM[R_P1] | GC_RAM[R_P2] << 8);
	uint16_t const keys = gc.m.keys;
	if (select == 0x7fff) {
		GC_RAM[R_P0] = (uint8_t) ~keys;
		GC_RAM[R_P1] = (uint8_t) ((GC_RAM[R_P1] & 0xfc) | (~keys >> 8 & 3));
	} else if (select == 0xffff) {
		GC_RAM[R_P0] = (uint8_t) ((GC_RAM[R_P0] & 0xfc) | ((keys & GC_POWER) ? 0 : 1) | ((keys & GC_D) ? 0 : 2));
		GC_RAM[R_P1] = 0xff;
	} else {
		// The stylus columns: 0xFFFB (column 0) to 0xBFFF (column 12), one cleared bit from bit 2 up
		uint16_t const cleared = (uint16_t) ~select;
		if (!cleared || (cleared & (cleared - 1)) || cleared < 4 || cleared > 0x4000) {
			return;
		}
		unsigned column = 0;
		while (!(cleared & (4u << column))) {
			column++;
		}
		unsigned const pressedColumn = gc.m.stylusX / 16 > 12 ? 12 : gc.m.stylusX / 16;
		if ((keys & GC_STYLUS) && column == pressedColumn) {
			uint16_t const y = (uint16_t) ((1u << (gc.m.stylusY / 16)) ^ 0x3ff);
			GC_RAM[R_P0] = (uint8_t) y;
			GC_RAM[R_P1] = (uint8_t) ((GC_RAM[R_P1] & 0xfc) | (y >> 8));
		} else {
			GC_RAM[R_P0] = 0xff;
			GC_RAM[R_P1] |= 3;
		}
	}
}

// The timers: each counts its prescaled clock up to TMnD's limit, then interrupts (TIM1 only below level 4)

static const uint32_t timerPrescale[8] = { 1, 512, 1024, 2048, 4096, 8192, 16384, 32768 };

static void timers(int states) {
	for (unsigned t = 0; t < 2; t++) {
		if (!gc.m.timerOn[t]) {
			continue;
		}
		uint8_t* const count = &GC_RAM[t ? R_TM1D : R_TM0D];
		gc.m.prescale[t] += (uint32_t) states;
		while (gc.m.prescale[t] >= gc.m.prescaleMax[t]) {
			gc.m.prescale[t] -= gc.m.prescaleMax[t];
			if (++*count >= gc.m.timerMax[t]) {
				*count = 0;
				uint8_t const enable = GC_RAM[t ? 0x11 : 0x10];
				if ((enable & 0x40) && (PS1 & SF_I) && (!t || (PS0 & 7) < 4)) {
					smRaise(t ? SM_TIM1 : SM_TIM0);
				}
			}
		}
	}
}

// The DMA: a block of 2-bit pixels copied, through the palette in DMPL, from the video RAM, a ROM or the
// extended RAM to the video RAM (or back to the extended RAM), source pixels of 0 skipped unless DMC's bit 0
// asks to overwrite. It runs while the CPU waits in HALT, and interrupts when done.

static void dma(void) {
	uint8_t const dmc = GC_RAM[R_DMC];
	if (!(dmc & 0x80)) {
		return;
	}
	bool const overwrite = dmc & 1;
	int const stepX = (dmc & 8) ? -1 : 1;
	bool const upward = dmc & 0x10;
	unsigned sourceWidth = (GC_RAM[R_LCH] & 0x20) ? 50 : 40, destWidth = sourceWidth;
	uint32_t sourceMask = 0x1fff;
	const uint8_t* source = &gc.m.vram[(GC_RAM[R_DMVP] & 1) ? 0x2000 : 0];
	uint8_t* dest = &gc.m.vram[(GC_RAM[R_DMVP] & 2) ? 0x2000 : 0];
	switch (dmc & 6) {
	case 2: {
		uint8_t const bank = GC_RAM[R_DMBR];
		sourceWidth = 64;
		sourceMask = 0x3fff;
		if (bank < 16) {
			source = &gc.kernel[(uint32_t) bank << 14];
		} else if (gc.m.cartSelected) {
			source = &gc.cart[(uint32_t) bank << 14];
		}
		break;
	}
	case 4: sourceWidth = 64; source = gc.m.xram; break;
	case 6: destWidth = 64; dest = gc.m.xram; break;
	}
	unsigned const sx = GC_RAM[R_DMX1], sy = GC_RAM[R_DMY1], dx = GC_RAM[R_DMX2], dy = GC_RAM[R_DMY2];
	uint8_t const palette = GC_RAM[R_DMPL];
	int32_t sourceLine = (int32_t) (sourceWidth * sy + (sx >> 2));
	uint32_t destLine = destWidth * dy + (dx >> 2);
	for (unsigned y = 0; y <= GC_RAM[R_DMDY]; y++) {
		int32_t s = sourceLine;
		uint32_t d = destLine;
		int sxBit = (int) (sx & 3);
		unsigned dxBit = dx & 3;
		for (unsigned x = 0; x <= GC_RAM[R_DMDX]; x++) {
			uint32_t const sa = (uint32_t) s & sourceMask, da = d & 0x1fff;
			unsigned const sShift = (unsigned) (sxBit ^ 3) << 1, dShift = (dxBit ^ 3) << 1;
			unsigned const pixel = (source[sa] >> sShift) & 3;
			if (overwrite || pixel) {
				dest[da] = (uint8_t) ((dest[da] & ~(3u << dShift)) | ((palette >> (pixel << 1)) & 3u) << dShift);
			}
			sxBit += stepX;
			if (sxBit & 4) {
				s += stepX;
				sxBit &= 3;
			}
			if (++dxBit & 4) {
				d++;
				dxBit &= 3;
			}
		}
		sourceLine += upward ? -(int32_t) sourceWidth : (int32_t) sourceWidth;
		destLine += destWidth;
	}
	GC_RAM[R_DMC] &= 0x7f;
	smRaise(SM_DMA);
}

// The bus

static const uint8_t* bankBase(unsigned b) {
	return gc.m.bankCart[b] ? &gc.cart[gc.m.bankOffset[b]] : &gc.kernel[gc.m.bankOffset[b]];
}

static uint8_t smRead(uint16_t address) {
	if (address < 0x400) {
		return GC_RAM[address];
	}
	if (address < 0x1000) {
		return 0;
	}
	if (address < 0x2000) {
		return gc.internalRom[address & 0xfff];
	}
	if (address < 0xa000) {
		unsigned const b = (address - 0x2000u) >> 13;
		return bankBase(b)[address & 0x1fff];
	}
	if (address < 0xe000) {
		return 0; // the video RAM can't be read
	}
	return gc.m.xram[address & 0x1fff];
}

static void setBank(unsigned b, uint8_t data) {
	if (data < 0x20) {
		gc.m.bankCart[b] = 0;
		gc.m.bankOffset[b] = (uint32_t) data << 13;
	} else if (gc.m.cartSelected) {
		gc.m.bankCart[b] = 1;
		gc.m.bankOffset[b] = (uint32_t) data << 13;
	}
}

static void writeRegister(uint8_t address, uint8_t data) {
	switch (address) {
	case R_MMU1: case R_MMU2: case R_MMU3: case R_MMU4:
		setBank(address - R_MMU1, data);
		break;
	case R_DMBR:
		data &= 0x7f;
		break;
	case R_TM0D: case R_TM1D:
		gc.m.timerMax[address == R_TM1D] = data;
		data = 0;
		break;
	case R_TM0C: case R_TM1C: {
		unsigned const t = address == R_TM1C;
		gc.m.timerOn[t] = data >> 7;
		gc.m.prescaleMax[t] = timerPrescale[data & 7];
		gc.m.prescale[t] = 0;
		GC_RAM[t ? R_TM1D : R_TM0D] = 0;
		break;
	}
	case R_CLKT:
		if (data & 0x80) {
			gc.m.clockNext = gc.m.states + ((data & 0x40) ? 60ull : 1ull) * GC_CLOCK;
		} else {
			gc.m.clockNext = 0;
			data &= 0xc0;
		}
		break;
	case R_SG0L: case R_SG1L: case R_SGC:
	case R_SG0TH: case R_SG0TL: case R_SG1TH: case R_SG1TL:
		soundTo(gc.m.states);
		break;
	case R_SGDA:
		if ((GC_RAM[R_SGC] & 0x8f) == 0x88) {
			soundTo(gc.m.states);
			gc.m.dac = data;
		}
		break;
	}
	GC_RAM[address] = data;
}

static void smWrite(uint16_t address, uint8_t data) {
	if (address < 0x400) {
		if (address >= 0x20 && address < 0x80) {
			writeRegister((uint8_t) address, data);
			return;
		}
		GC_RAM[address] = data;
		if (address == R_P1 || address == R_P2) {
			scanKeys();
		} else if (address == R_P3) {
			gc.m.cartSelected = (data & 0xc0) == 0x40; // the first slot (the second is empty)
		}
		return;
	}
	if (address >= 0xa000 && address < 0xe000) {
		gc.m.vram[address - 0xa000] = data;
	} else if (address >= 0xe000) {
		gc.m.xram[address & 0x1fff] = data;
	}
}

// The machine

bool gcLoad(const uint8_t* rom, size_t romSize, const uint8_t* internalRom, size_t internalSize,
	const uint8_t* kernel, size_t kernelSize) {
	gcUnload();
	if (!internalRom || internalSize != sizeof gc.internalRom || !kernel || kernelSize != sizeof gc.kernel || !rom ||
		(romSize != 0x8000 && romSize != 0x40000 && romSize != 0x80000 && romSize != 0x100000 &&
			romSize != 0x1c0000 && romSize != 0x200000)) {
		return false;
	}
	gc.cart = malloc(0x200000);
	if (!gc.cart) {
		return false;
	}
	// MAME's layout: a 1.75 MiB game sits 256 KiB in, the others are mirrored to fill 2 MiB
	size_t const at = romSize == 0x1c0000 ? 0x40000 : 0;
	memset(gc.cart, 0xff, 0x200000);
	memcpy(gc.cart + at, rom, romSize);
	for (size_t size = romSize; size < 0x1c0000; size *= 2) {
		memcpy(gc.cart + size, gc.cart, size < 0x100000 ? size : 0x100000);
	}
	memcpy(gc.internalRom, internalRom, sizeof gc.internalRom);
	memcpy(gc.kernel, kernel, sizeof gc.kernel);
	memset(&gc.m, 0, sizeof gc.m);
	gcPower();
	return true;
}

void gcUnload(void) {
	free(gc.cart);
	gc.cart = NULL;
}

void gcPower(void) {
	memset(&gc.m, 0, sizeof gc.m);
	smPower();
	GC_RAM[R_P0] = GC_RAM[R_P1] = GC_RAM[R_P2] = 0xff;
	GC_RAM[0x2b] = 0xff; // URTT
	GC_RAM[0x2d] = 0x42; // URTS
	GC_RAM[0x5f] = 0x38; // WDTC
	for (unsigned c = 0; c < 2; c++) {
		gc.m.channel[c].count = 0x40;
		gc.m.channel[c].period = GC_CLOCK;
		gc.m.channel[c].next = GC_CLOCK;
	}
	gc.m.prescaleMax[0] = gc.m.prescaleMax[1] = 1;
	gc.m.frameEnd = GC_FRAME_STATES;
	gc.unknownOps = 0;
	picture();
}

void gcRunFrame(uint16_t keys, unsigned x, unsigned y) {
	gc.m.keys = keys;
	if (keys & GC_STYLUS) {
		gc.m.stylusX = (uint8_t) (x < GC_WIDTH ? x : GC_WIDTH - 1);
		gc.m.stylusY = (uint8_t) (y < GC_HEIGHT ? y : GC_HEIGHT - 1);
	}
	gc.soundFrames = 0;
	while (gc.m.states < gc.m.frameEnd) {
		if (S.halted) {
			dma();
		}
		int const states = smStep();
		gc.m.states += (uint64_t) states;
		timers(states);
		if (gc.m.clockNext && gc.m.states >= gc.m.clockNext) {
			uint8_t const clkt = GC_RAM[R_CLKT];
			GC_RAM[R_CLKT] = (uint8_t) ((clkt & 0xc0) | ((clkt + 1) & 0x3f));
			gc.m.clockNext += ((clkt & 0x40) ? 60ull : 1ull) * GC_CLOCK;
			smRaise(SM_CK);
		}
	}
	soundTo(gc.m.frameEnd);
	gc.m.frameEnd += GC_FRAME_STATES;
	// The frame ends with the LCD's vertical blank
	picture();
	smRaise(SM_LCDC);
}

size_t gcStateSize(void) {
	return sizeof gc.m;
}

void gcStateSave(uint8_t* data) {
	memcpy(data, &gc.m, sizeof gc.m);
}

bool gcStateLoad(const uint8_t* data, size_t size) {
	if (size < sizeof gc.m) {
		return false;
	}
	memcpy(&gc.m, data, sizeof gc.m);
	picture();
	return true;
}
