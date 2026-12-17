/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQPCKT_GC_H
#define ARQPCKT_GC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Tiger's Game.com, from MAME's driver's behaviour (read only; no manual for the SM8521 has been found): a
// Sharp SM8521 at 5.5296 MHz (its SM8500 core, timers, LCD controller, DMA and sound generators), its 4 KiB
// internal ROM, a 256 KiB kernel ROM, 8 KiB of extended RAM, 16 KiB of video RAM holding two 200 by 160
// screens of 2-bit pixels, and the cartridge, all reached through four 8 KiB banks.
//
// One machine at a time: gc is its state.

// The keys, as bits of gcRunFrame's argument
enum {
	GC_UP = 1 << 0, GC_DOWN = 1 << 1, GC_LEFT = 1 << 2, GC_RIGHT = 1 << 3, GC_MENU = 1 << 4, GC_PAUSE = 1 << 5,
	GC_SOUND = 1 << 6, GC_A = 1 << 7, GC_B = 1 << 8, GC_C = 1 << 9, GC_D = 1 << 10, GC_POWER = 1 << 11,
	GC_STYLUS = 1 << 12, // the touch screen pressed at gcRunFrame's x and y
};

#define GC_WIDTH 200
#define GC_HEIGHT 160
#define GC_CLOCK 5529600u
#define GC_FRAME_STATES 92574u // 59.73 frames a second
#define GC_SOUND_RATE 48000
#define GC_SOUND_MAX 1024 // a frame makes 804 samples

struct Sm8500 {
	uint8_t bank[0x108]; // the register banks 0x00-0x0F show, chosen by PS0
	uint16_t pc;
	uint8_t halted;
	uint8_t spare;
	uint32_t requests;   // interrupt lines raised since the last instruction
};

struct GcChannel {
	uint64_t next;       // when it next steps, in states
	uint32_t period;     // states between steps
	uint16_t level;      // the nibble last played times the volume
	uint8_t count;       // the nibble it plays next (32 or more: stopped)
	uint8_t spare;
};

// Everything a save state holds
struct GcMachine {
	struct Sm8500 cpu;
	uint64_t states;     // since power on
	uint64_t frameEnd;
	uint64_t clockNext;  // the clock tick's next interrupt (0: stopped)
	uint64_t soundAt;    // how far the sample being made has got, in fifths of a state
	uint64_t soundSample;
	int64_t soundSum;
	int32_t highPassIn, highPassOut;
	struct GcChannel channel[2];
	uint32_t prescale[2], prescaleMax[2];
	uint8_t timerOn[2], timerMax[2];
	uint8_t ram[0x400];  // the internal RAM and registers
	uint8_t vram[0x4000];
	uint8_t xram[0x2000]; // the extended RAM at 0xE000
	uint8_t bankCart[4]; // where each 8 KiB bank at 0x2000-0x9FFF points: the kernel (0) or the cartridge
	uint32_t bankOffset[4];
	uint8_t cartSelected;
	uint8_t dac;
	uint8_t stylusX, stylusY; // the touch screen's last press
	uint16_t keys;
	uint8_t spare[2];
};

struct Gc {
	struct GcMachine m;
	// Not in a state
	uint8_t internalRom[0x1000];
	uint8_t kernel[0x40000];
	uint8_t* cart; // 2 MiB, the game mirrored to fill it
	uint32_t picture[GC_WIDTH * GC_HEIGHT];
	int16_t sound[2 * GC_SOUND_MAX];
	size_t soundFrames;
	uint32_t unknownOps; // opcodes with no known use met (a check for the tests)
};

extern struct Gc gc;

// The game and the ROMs are copied. False for ROMs of the wrong size or a game of a size no cartridge has.
bool gcLoad(const uint8_t* rom, size_t romSize, const uint8_t* internalRom, size_t internalSize,
	const uint8_t* kernel, size_t kernelSize);
void gcUnload(void);
void gcPower(void);
// A frame with these keys held, the stylus (GC_STYLUS) at x, y of the picture: the picture is in gc.picture
// and the sound in gc.sound
void gcRunFrame(uint16_t keys, unsigned x, unsigned y);

size_t gcStateSize(void);
void gcStateSave(uint8_t* data);
bool gcStateLoad(const uint8_t* data, size_t size);

#endif
