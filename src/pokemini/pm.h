/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PCKT_PM_H
#define PCKT_PM_H

#include "s1c88.h"
#include "link.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The Pokemon mini, written from the community's hardware documents (pm-dev-docs), with MAME's driver read
// where they are silent: the Epson S1C88 (s1c88.inc), its 4 KiB BIOS, 4 KiB of RAM, the registers at
// 0x2000-0x20FF (interrupt controller, three timers, the 256 Hz timer, the second counter, the keys, the I/O
// port with its I2C EEPROM, the sound), the PRC that draws the map and sprites into RAM and copies them to the
// LCD controller, and the LCD controller itself (pmprc.c).
//
// Clocks: the machine counts ticks of 1/128 of a CPU state (the CPU's oscillator is 4 MHz, a bus cycle 4
// states), so the 32768 Hz oscillator's ticks (15625 of them) fall on whole ticks too. Everything else is
// caught up to the CPU after each of its instructions (pmAdvance).
//
// One machine at a time: pm is its state.

// The keys, as bits of pmRunFrame's argument: the order of the key register (0x2052), active high here, then
// the shock sensor, which has no bit in a register and only interrupts when it closes
enum {
	PM_A = 1 << 0, PM_B = 1 << 1, PM_C = 1 << 2, PM_UP = 1 << 3,
	PM_DOWN = 1 << 4, PM_LEFT = 1 << 5, PM_RIGHT = 1 << 6, PM_POWER = 1 << 7,
	PM_SHAKE = 1 << 8,
};

#define PM_WIDTH 96
#define PM_HEIGHT 64
#define PM_SOUND_RATE 48000
#define PM_SOUND_MAX 1024 // a frame makes 668 samples
#define PM_EEPROM_SIZE 8192
#define PM_VIEW_SIZE 8192 // pm.view: RAM, then the registers, then 0xFF

// Ticks of the machine's clock
#define PM_TICKS_PER_STATE 128u
#define PM_OSC2_TICKS 15625u // one period of the 32768 Hz oscillator
#define PM_PRC_STATES 856u   // one step of the PRC's counter; 65 make a frame
#define PM_FRAME_STATES (65u * PM_PRC_STATES)
// The infrared link: what one console's LED does reaches the other this many CPU states on (light is
// faster, but the consoles look at the link this often), so it's pcktLinkLookahead's
#define PM_IR_STATES 256u

struct PmTimer {
	uint8_t scale;  // 0x18/0x1A/0x1C: the enables and prescalers of the high and low halves
	uint8_t osc;    // the halves' oscillator selects (bit 0 low, bit 1 high): 0x19, 0x1B or 0x1D's low bits
	uint8_t ctrlLo; // 0x30/0x38/0x48: 16-bit mode, enable (the reset strobe isn't kept)
	uint8_t ctrlHi; // 0x31/0x39/0x49
	uint16_t preset, pivot, count;
	uint8_t spare[2];
};

struct PmLcd {
	uint8_t ram[9][132]; // the controller's display RAM: 8 pages of 8 lines and the icon line
	uint8_t column, page, startLine, contrast;
	uint8_t reverseColumns; // ADC: column addresses counted from 131 down
	uint8_t bias, allOn, invert, on, reverseRows;
	uint8_t readModifyWrite, savedColumn, contrastNext;
	uint8_t spare[3];
};

struct PmEeprom {
	uint8_t data[PM_EEPROM_SIZE];
	uint16_t address;
	uint8_t state, bit, shift, current, out, acked;
	uint8_t scl, sda; // the lines as the master drives them (1: released, pulled up)
	uint8_t spare[4];
};

// Everything a save state holds
struct PmMachine {
	struct S1c88 cpu;
	uint64_t time;     // ticks since power on
	uint64_t prcNext;  // the next step of the PRC's counter
	uint64_t stallUntil; // the CPU waits for the PRC until then
	uint64_t soundSample; // the sound's samples made since power on
	uint64_t soundAt;     // how far the one being made has got
	int64_t soundSum;     // its level times ticks so far
	uint8_t ram[4096];
	uint8_t reg[256];     // the registers without their own fields below, as last written (or set)
	struct PmTimer timers[3];
	uint32_t seconds;     // the second counter (24 bits)
	uint8_t hz256;        // the 256 Hz timer's counter
	uint8_t bus;          // the last byte on the data bus: what open bus reads
	uint8_t keys;         // the keys held (active high)
	uint8_t rumble;
	// The PRC
	uint32_t mapBase, spriteBase;
	uint8_t prcCount, prcDivider, prcActive, prcCopied;
	uint8_t scrollX, scrollY; // where the map is drawn from, as last accepted
	uint8_t shake;        // the shock sensor is closed
	uint8_t spare;
	int16_t soundLevel;
	uint8_t spare2[2];
	int32_t highPassIn, highPassOut; // the DC blocker's last input and output
	struct PmLcd lcd;
	struct PmEeprom eeprom;
	// What the console keeps while it sleeps, put back when the BIOS hands over to the game (pmConsoleLoad)
	struct PmConsole {
		uint32_t seconds;   // the second counter
		uint8_t control;    // and its control (0x2008)
		uint8_t pending;    // to be put back at the hand-over
		uint8_t record[10]; // the EEPROM's last ten bytes: the time the games were set to
	} console;
	// How dark each pixel of the panel is, 0-255: its liquid crystal turns slowly (pmLcdPicture)
	uint8_t shade[PM_WIDTH * PM_HEIGHT];
	// The infrared link (pm.c), with a console at the other end
	struct PmIr {
		uint64_t checkAt;   // the next look at the link, in CPU states
		uint8_t led;        // this console's LED is lit
		uint8_t light;      // the other's is, as it reaches this one
		uint8_t rx;         // the receiver's output
		uint8_t on;         // the receiver is on (its disable isn't driven high)
		uint8_t queued;
		uint8_t spare[3];
		struct PcktLinkEvent queue[8]; // what arrives before the next look
	} ir;
};

struct Pm {
	struct PmMachine m;
	// Not in a state
	uint8_t bios[4096];
	uint8_t* rom;
	size_t romSize;
	uint32_t romMask;  // the cartridge's 2 MiB folded onto the ROM, a power of two
	bool frameDone;    // the PRC's counter wrapped
	uint32_t picture[PM_WIDTH * PM_HEIGHT];
	int16_t sound[2 * PM_SOUND_MAX];
	size_t soundFrames;
	bool rumbled;      // the rumble motor ran during the last frame
	uint32_t eepromWrites; // counts the bytes the game wrote to the EEPROM
	bool rawFrames;    // show each frame as drawn, not as the slow panel shows it
	// What a frontend sees as the console's RAM, as other Pokemon mini emulators lay it out (achievement sets
	// count on it): RAM at 0, the registers as read at 0x1000, then 0xFF. Brought up to date after each frame,
	// power on and state load; what a frontend writes to its RAM goes to the machine before the next frame.
	uint8_t view[PM_VIEW_SIZE];
};

extern struct Pm pm;

// The game and the BIOS are copied. False for a BIOS that isn't 4 KiB or a game that is empty or over 2 MiB.
bool pmLoad(const uint8_t* rom, size_t romSize, const uint8_t* bios, size_t biosSize);
void pmUnload(void);
// Power on: everything but the EEPROM and the console's memory (pmConsoleLoad) starts again, and the BIOS
// runs from its reset vector
void pmPower(void);
// A frame (one wrap of the PRC's counter, about 71.9 a second) with these keys held: the picture is in
// pm.picture and the sound in pm.sound
void pmRunFrame(uint16_t keys);

// The console's own memory, what it keeps while it sleeps between games: the second counter and its control,
// whether the clock was set (0x2002 bit 1, which games set), and the EEPROM's last ten bytes, where games keep
// the time they were set to and the counter's value then. The BIOS clears the counter and 0x2002 when it
// starts, so they are put back when it hands over to the game (0x2102), as a console woken from sleep has
// them. Load it before pmPower; the counter runs on by the seconds since, if it was running.
enum { PM_CONSOLE_SIZE = 4 + 4 + 4 + 8 + 10 + 2 };
void pmConsoleSave(uint8_t* data, int64_t now);
bool pmConsoleLoad(const uint8_t* data, size_t size, int64_t now);
void pmConsoleClear(void);

size_t pmStateSize(void);
void pmStateSave(uint8_t* data);
bool pmStateLoad(const uint8_t* data, size_t size);

// Between the files: the PRC and the LCD controller (pmprc.c)
void pmPrcPower(void);
void pmPrcStep(void);        // the PRC's counter moved on one
uint8_t pmPrcRead(unsigned reg);
void pmPrcWrite(unsigned reg, uint8_t data);
uint8_t pmLcdRead(unsigned reg);
void pmLcdWrite(unsigned reg, uint8_t data);
void pmLcdPicture(void);     // pm.picture from the LCD
uint8_t pmPeek(uint32_t address); // a byte as the PRC reads it
void pmIrqRaise(unsigned reg, uint8_t bits); // flags set in an IRQ active register (0x27-0x2A)

#endif
