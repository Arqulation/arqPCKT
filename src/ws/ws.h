/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#ifndef PCKT_WS_H
#define PCKT_WS_H

#include "v30.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The WonderSwan, WonderSwan Color, SwanCrystal and Pocket Challenge V2: ares's (ares/ws, with mia's
// reading of the cartridge's footer and component/eeprom/m93lcx6) ported to C, with the NEC V30MZ from
// Arqulators' cpu/v30. It runs ares's default mode (Pixel Accuracy off): the display draws a line at a
// time and the sound runs 128 clocks at a time. ares's threads become clocks kept the way its scheduler
// keeps them (ws.c), so the parts take turns in the same order. The LCD's icons, which ares draws beside
// the picture, aren't drawn; the frontend can show them from ws.ppu.icons.
//
// One machine at a time: ws is its state, as ares's parts are globals.

enum WsModel { WS_WONDERSWAN, WS_WONDERSWAN_COLOR, WS_SWANCRYSTAL, WS_POCKET_CHALLENGE_V2 };
enum WsSoc { WS_ASWAN, WS_SPHINX, WS_SPHINX2 };

// The buttons, as bits of wsRunFrame's argument. The WonderSwan's: X1-X4 are the pad on the left (up,
// right, down, left as the console is held for a horizontal game), Y1-Y4 the one above it. When a game
// turns the picture upright (its LCD icon), the Y buttons read as X and the X as Y, so the same pad steers
// (ares's keypad.cpp). The Pocket Challenge V2's are its own.
enum {
	WS_Y1 = 1 << 0, WS_Y2 = 1 << 1, WS_Y3 = 1 << 2, WS_Y4 = 1 << 3,
	WS_X1 = 1 << 4, WS_X2 = 1 << 5, WS_X3 = 1 << 6, WS_X4 = 1 << 7,
	WS_B = 1 << 8, WS_A = 1 << 9, WS_START = 1 << 10, WS_VOLUME = 1 << 11,
	PC2_UP = 1 << 0, PC2_DOWN = 1 << 1, PC2_LEFT = 1 << 2, PC2_RIGHT = 1 << 3,
	PC2_PASS = 1 << 4, PC2_CIRCLE = 1 << 5, PC2_CLEAR = 1 << 6, PC2_VIEW = 1 << 7, PC2_ESCAPE = 1 << 8,
};

#define WS_WIDTH 224
#define WS_HEIGHT 144
#define WS_SOUND_RATE 24000 // a sample each 128 clocks of 3.072 MHz
#define WS_SOUND_MAX 1024   // the most samples a frame gives (a frame of 256 lines is 512)

// The parts that take turns, in the order ares's scheduler holds them: the cartridge's clock and the
// Pocket Challenge V2's Karnak are added when the cartridge connects, before the console powers on.
enum { WS_RTC, WS_KARNAK, WS_CPU, WS_PPU, WS_APU, WS_SERIAL, WS_THREADS };

// The 93LCx6 serial EEPROM (ares's component/eeprom/m93lcx6), with the WonderSwan's ports on it
struct WsEeprom {
	uint8_t data[2048];
	uint32_t size, width; // in bytes (0: none), and 16 (all the WonderSwan's are)
	uint8_t endian, writable;
	uint32_t busy;
	uint32_t inValue, inCount, addressLength, dataLength; // the input shift register
	uint32_t outValue, outCount;                          // the output one
	uint16_t read, write, command;                        // the ports
	uint8_t ready, readComplete, control, protect;
};

struct WsOutput {
	uint8_t valid;
	uint16_t color; // 12 bits
};

struct WsWindow {
	uint8_t enable[2], invert[2], x0[2], x1[2], y0[2], y1[2]; // [1] as written, [0] as the line latched
};

struct WsScreen {
	uint8_t enable[2], mapBase[2], hscroll[2], vscroll[2];
	struct WsOutput output;
};

struct WsTimer {
	uint8_t enable, repeat;
	uint16_t frequency, counter;
};

struct WsPpu {
	struct WsScreen screen1, screen2;
	struct WsWindow window2; // screen 2's
	struct {
		uint8_t enable[2], oamBase, first, count, valid;
		struct WsOutput output;
		struct WsWindow window;
		uint32_t oam[2][128]; // the sprites latched in vblank, a list for each field
		uint8_t oamCount[2];
		uint32_t objects[32]; // those on this line
		uint8_t objectCount;
	} sprite;
	struct {
		uint8_t enable[2], contrast[2], unknown, backdrop[2];
	} dac;
	uint8_t pool[8];        // the mono shades
	uint8_t palette[16][4]; // the mono palettes' entries
	uint8_t icons;          // LCD_ICON: sleeping, vertical, horizontal, auxiliary 0-2
	struct WsTimer htimer, vtimer;
	uint8_t hcounter, vcounter, vsync, vtotal, vcompare, field;
	uint8_t orientation; // 0 as the game started, 1 upright, 2 on its side by its icon
	uint8_t rotation; // ares's screen rotation (90 when upright), which the keypad follows
	uint8_t started;  // the display's loop has begun since power on
};

struct WsChannel {
	uint16_t pitch;   // 11 bits
	uint8_t volumeLeft, volumeRight, enable;
	uint16_t period;  // 11 bits
	uint8_t sampleOffset; // 5 bits
};

struct WsApu {
	struct {
		uint32_t source, length; // 20 bits
		uint8_t rate, hold, loop, target, direction, enable;
		uint32_t clock, stateSource, stateLength;
	} dma;
	struct WsChannel ch1, ch2, ch3, ch4;
	uint8_t voice, voiceEnableLeftHalf, voiceEnableLeftFull, voiceEnableRightHalf, voiceEnableRightFull;
	int8_t sweepValue;
	uint8_t sweepTime, sweep;
	int32_t sweepCounter;
	uint8_t noiseMode, noiseUpdate, noise, noiseOutput;
	uint16_t noiseLfsr; // 15 bits
	struct {
		uint8_t volume, scale, speed, enable, unknown, mode;
		uint32_t clock;
		uint8_t channel, left, right, leftChanged, rightChanged;
		int16_t outLeft, outRight;
	} hyper; // Hyper Voice, the Color's fifth channel
	uint8_t waveBase, speakerEnable, speakerShift, headphonesEnable, headphonesConnected, masterVolume;
	uint8_t seqDbgHold, seqDbgOutputForce55, seqDbgChForce4, seqDbgChForce2, seqDbgSweepClock;
	uint8_t seqDbgNoise, seqDbgUnknown;
	uint16_t outputLeft, outputRight; // 10 bits: channels 1-4 summed
	uint16_t sweepClock;              // 13 bits
	uint8_t apuClock;                 // 7 bits
};

struct WsCart {
	uint16_t romBank2, sramBank, romBank0, romBank1;
	uint8_t gpoEnable, gpoData, flashEnable;
	uint16_t openbus;
	struct {
		uint8_t command, active, ready, index, fetchedData;
		uint16_t counter; // 15 bits
	} rtc;
	struct {
		uint8_t unlock, idmode, programmode, fastmode, erasemode;
	} flash;
	struct {
		uint8_t enable, timerPeriod;
		uint16_t timerCounter, adpcmAccumulator; // 9 and 10 bits
		int8_t adpcmStepIndex;
		uint8_t adpcmInputShift;
	} karnak;
};

// What a save state holds, beside the cartridge's own memory
struct WsMachine {
	uint64_t clock[WS_THREADS]; // each part's time, ares's way (ws.c)
	struct V30 cpu;
	struct {
		uint8_t cartridgeEnable, cartridgeRomWidth, cartridgeRomWait, cartridgeClock, cartridgeSramWait;
		uint8_t cartridgeIoWait, interruptBase, interruptEnable, interruptStatus, interruptLevel;
		uint8_t nmiOnLowBattery;
	} io;
	struct {
		uint32_t source; // 20 bits
		uint16_t target, length;
		uint8_t enable, direction;
	} dma;
	uint8_t keypadMatrix, keypadLastPolled;
	uint16_t buttons; // as last polled
	uint8_t xHold, leftLatch, rightLatch;
	uint8_t ran;    // a frame has run since power on
	uint8_t polled; // the last run ended while an interrupt was taken: the next starts with the instruction
	uint8_t framed; // a frame has begun since the picture was last shown
	uint8_t mode; // DISP_MODE's top 3 bits
	struct WsPpu ppu;
	struct WsApu apu;
	struct WsCart cart;
	struct {
		uint8_t dataTx, dataRx, baudRate, enable, rxOverrun, txFull, rxFull, baudClock, txBitClock;
		uint8_t rxBitClock, started;
		uint64_t tick;      // the port's 80-clock ticks since power on: the link's time (src/link.h)
		uint64_t enabledAt; // the tick it was last turned on: what arrived before is lost
	} serial;
	struct WsEeprom eeprom;     // the console's own
	struct WsEeprom cartEeprom; // the cartridge's, if it has one
	uint8_t rtcRam[18];         // the cartridge clock's: date, time, status, the time saved, the alarm
	double filter[2];           // ares's one-pole filter on the sound, left and right
	uint8_t iram[65536];
	uint16_t lines[WS_WIDTH * WS_HEIGHT]; // the picture being drawn, 12-bit colours
};

struct Ws {
	struct WsMachine m;
	enum WsModel model;
	enum WsSoc soc;
	// The cartridge: its ROM (a power of 2, the game at the top, 0xff below), what the footer says it has,
	// its SRAM, and the console's boot ROM if one was given (none: the game starts at once)
	uint8_t* rom;
	uint8_t* flashLoaded;   // a WonderWitch's flash as loaded: a state holds only what differs from it
	uint32_t romMask;
	uint8_t* sram;
	uint32_t sramSize, sramMask;
	uint8_t* boot;
	uint32_t bootSize;
	// It's arqPCKT's own, and has just finished (never so between frames, so not the machine's state)
	bool bootOpen, bootDone;
	bool bootSkip; // power on goes straight to the game; the boot ROM stays for a state made while it ran
	bool hasSram, hasEeprom, hasRtc, hasFlash, hasKarnak, wordWidth, vertical;
	uint32_t iramSize; // 16K on the mono SoC, 64K on the Color's
	// The parts this cartridge has, in ares's order, each one's clock scale, and the earliest time
	// among the parts other than the CPU (when the CPU passes it, one of them has a turn due)
	uint8_t order[WS_THREADS], threads;
	uint64_t scalar[WS_THREADS];
	uint64_t next;
	double filterA0, filterB1; // ares's one-pole "high-pass" on the sound (15.915 Hz at 24 kHz)
	int64_t now;               // the clock's time, for the cartridge's clock (wsSetTime)
	// The last frame, as ares's colour emulation gives it (0RGB8888), and its sound at WS_SOUND_RATE
	uint32_t picture[WS_WIDTH * WS_HEIGHT];
	int16_t sound[2 * WS_SOUND_MAX];
	unsigned soundFrames;
	bool runEnd;     // the run ends after this instruction: the picture's lines drawn, or the power-off port
	bool newPicture; // ws.picture is new in this run
	uint32_t colors[4096];
};

extern struct Ws ws;

// Loads a game for a model (the ROM copied); false if it's too small (under 64K). The boot ROM (4K for
// the mono models, 8K for the Color and SwanCrystal) may be NULL.
// boot: a boot ROM to run first, or NULL; open that it's arqPCKT's own, which leaves starting the game to the core;
// skip that power on doesn't run it (a state made in it still goes on)
bool wsLoad(enum WsModel model, const uint8_t* rom, size_t size, const uint8_t* boot, size_t bootSize, bool open, bool skip);
// The boot ROM the console is running now, if it hasn't handed over to the game
enum WsBoot { WS_BOOT_NONE, WS_BOOT_OPEN, WS_BOOT_CONSOLE };
enum WsBoot wsInBoot(void);
// Whether a state made in this boot ROM can go on here
bool wsHasBoot(enum WsBoot boot);
void wsUnload(void);
void wsPower(void);
// Runs until the display has drawn the picture's 144 lines (at line 144, where vblank begins), the
// buttons polled first (not before the first run). True when ws.picture is new; false when the run ended
// early (the Color's power-off port: ares's run ends there, and its frontend goes on) or no frame has
// begun since the last picture (a frame that never ends: line counts past 255).
bool wsRunFrame(uint16_t buttons);

// The cartridge's save memory, as a save file holds it: its SRAM or EEPROM, then its clock's 18 bytes
size_t wsSaveSize(void);
void wsSaveWrite(uint8_t* data);
void wsSaveRead(const uint8_t* data, size_t size);
// The clock's time as the save keeps it: wsSaveWrite stores now, and the clock runs on by the seconds
// since when a save is read
void wsSetTime(int64_t now);
// The console's own EEPROM (owner, settings), which ares keeps with the console rather than the game:
// NULL and 0 for the Pocket Challenge V2, which has none
uint8_t* wsConsoleEeprom(size_t* size);
// The console's EEPROM as the factory leaves it (its owner's name and settings cleared)
void wsConsoleFactory(void);

size_t wsStateSize(void);
void wsStateSave(uint8_t* data);
bool wsStateLoad(const uint8_t* data, size_t size);

// The parts, between ws.c and the files beside it
void wsRaise(unsigned irq);
void wsIrqLevel(unsigned irq, bool value);
uint8_t wsBusRead(uint32_t address);
uint8_t wsIramRead(uint16_t address);
bool wsColor(void);
void wsLinesDone(void);
void wsFrame(void);

void wsPpuPower(void);
// The way up the game starts, before it sets an LCD icon
void wsPpuStartUpright(bool upright);
void wsPpuRun(void);
uint8_t wsPpuReadIO(uint8_t port);
void wsPpuWriteIO(uint8_t port, uint8_t data);
void wsPpuColors(void);

void wsApuPower(void);
void wsApuRun(void);
uint8_t wsApuReadIO(uint8_t port);
void wsApuWriteIO(uint8_t port, uint8_t data);

void wsCartPower(void);
uint8_t wsCartReadRom(uint32_t address);
uint8_t wsCartReadRam(uint32_t address);
void wsCartWriteRam(uint32_t address, uint8_t data);
uint8_t wsCartReadIO(uint8_t port);
void wsCartWriteIO(uint8_t port, uint8_t data);
void wsRtcRun(void);
void wsRtcLoad(int64_t now);
void wsRtcSave(int64_t now);
void wsKarnakRun(void);

enum { WS_EEPROM_DATA_LO, WS_EEPROM_DATA_HI, WS_EEPROM_COMMAND_LO, WS_EEPROM_COMMAND_HI, WS_EEPROM_STATUS };
void wsEepromAllocate(struct WsEeprom*, uint32_t size, uint32_t width, bool endian, uint8_t fill);
void wsEepromPower(struct WsEeprom*);
uint8_t wsEepromRead(struct WsEeprom*, unsigned port, bool internal);
void wsEepromWrite(struct WsEeprom*, unsigned port, uint8_t data, bool internal);

// The interrupts, by their bit in INT_STATUS
enum {
	WS_IRQ_SERIAL_SEND, WS_IRQ_INPUT, WS_IRQ_CARTRIDGE, WS_IRQ_SERIAL_RECEIVE, WS_IRQ_LINE_COMPARE,
	WS_IRQ_VBLANK_TIMER, WS_IRQ_VBLANK, WS_IRQ_HBLANK_TIMER,
};

#endif
