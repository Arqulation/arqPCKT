/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQPCKT_GM_H
#define ARQPCKT_GM_H

#include "upd7810.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The Game Master (Hartung and its many other names), written from what the board shows and from MAME's
// driver's behaviour (read only): a uPD78C11 at 12 MHz with its 4 KiB ROM, 2 KiB of RAM and two SED1520 LCD
// controllers behind port C's chip selects at 0x4000-0x7FFF, the cartridge at 0x8000, keys on port A and a
// 1-bit speaker on port C's bit 4. The screen is 61 by 64: the top half the first controller's, the bottom
// half the second's.
//
// One machine at a time: gm is its state.

// The keys, as bits of gmRunFrame's argument: port A's order, active high here
enum {
	GM_RIGHT = 1 << 0, GM_LEFT = 1 << 1, GM_DOWN = 1 << 2, GM_UP = 1 << 3,
	GM_B = 1 << 4, GM_A = 1 << 5, GM_SELECT = 1 << 6, GM_START = 1 << 7,
};

#define GM_WIDTH 61
#define GM_HEIGHT 64
#define GM_SOUND_RATE 48000
#define GM_SOUND_MAX 1024 // a frame makes 800 samples
#define GM_THIRDS_PER_FRAME 200000u // a frame in thirds of a CPU state: 60 a second, 4 million states

struct GmLcd {
	uint8_t ram[320]; // four pages of 80 columns
	uint8_t on, page, column, savedColumn, startLine, adc, readModifyWrite, data, duty, staticDrive;
	uint8_t spare[2];
};

// Everything a save state holds
struct GmMachine {
	struct Upd7810 cpu;
	uint64_t frameEnd;    // where this frame ends, in thirds of a state
	uint64_t soundAt;     // how far the sample being made has got, in thirds
	uint64_t soundSample; // the samples made since power on
	int64_t soundSum;     // the level times thirds so far
	int32_t highPassIn, highPassOut;
	uint8_t ram[2048];
	struct GmLcd lcd[2];
	uint8_t chipSelect;   // port C's bits 0-2: the RAM, then the two LCD controllers
	uint8_t speaker;      // port C's bit 4
	uint8_t keys;
	uint8_t spare[5];
};

struct Gm {
	struct GmMachine m;
	// Not in a state
	uint8_t bios[4096];
	uint8_t* rom;
	size_t romSize;
	uint32_t picture[GM_WIDTH * GM_HEIGHT];
	int16_t sound[2 * GM_SOUND_MAX];
	size_t soundFrames;
};

extern struct Gm gm;

// The game and the BIOS are copied. False for a BIOS that isn't 4 KiB or a game that is empty or over 32 KiB.
bool gmLoad(const uint8_t* rom, size_t romSize, const uint8_t* bios, size_t biosSize);
void gmUnload(void);
void gmPower(void);
// A frame (a sixtieth of a second) with these keys held: the picture is in gm.picture and the sound in gm.sound
void gmRunFrame(uint8_t keys);

size_t gmStateSize(void);
void gmStateSave(uint8_t* data);
bool gmStateLoad(const uint8_t* data, size_t size);

#endif
