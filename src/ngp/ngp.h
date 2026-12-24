/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#ifndef PCKT_NGP_H
#define PCKT_NGP_H

#include "link.h"
#include "tlcs900.h"
#include "z80.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The Neo Geo Pocket and Neo Geo Pocket Color: ares's (ares/ngp, with its T6W28 from component/audio)
// ported to C, with the Toshiba TLCS-900/H from Arqulators' cpu/tlcs900 and the Zilog Z80 from its
// cpu/z80. The console runs its BIOS, which the frontend gives. ares's threads become clocks kept the
// way its scheduler keeps them (ngp.c), so the parts take turns in the same order: the display a pixel
// at a time, the sound chip a sample at a time, and the Z80 an instruction at a time, abandoned part
// way where ares would leave it and run again from its start (ngpapu.c).
//
// One machine at a time: ngp is its state, as ares's parts are globals.

enum NgpModel { NGP_MONO, NGP_COLOR };

// The buttons, as bits of ngpRunFrame's argument
enum {
	NGP_UP = 1 << 0, NGP_DOWN = 1 << 1, NGP_LEFT = 1 << 2, NGP_RIGHT = 1 << 3,
	NGP_A = 1 << 4, NGP_B = 1 << 5, NGP_OPTION = 1 << 6, NGP_POWER = 1 << 7,
};

#define NGP_WIDTH 160
#define NGP_HEIGHT 152
#define NGP_PSG_RATE 192000  // ares's sound stream: a sample each 32 clocks of 6.144 MHz
#define NGP_SOUND_RATE 48000 // what the frontend gets: each 4 of those averaged
#define NGP_SOUND_MAX 2048   // room for a frame's samples at NGP_SOUND_RATE (800 in 199 lines, 1030 in 256)

// The parts that take turns, in the order ares's scheduler first holds them. Turning the Z80 on (port
// 0xb9) puts it at the end, where it stays.
enum { NGP_CPU, NGP_APU, NGP_KGE, NGP_PSG, NGP_THREADS };

// One of the interrupt controller's sources (ares's CPU::Interrupt)
struct NgpInterrupt {
	uint8_t vector, dmaAllowed, enable, maskable, priority, line, pending;
	uint8_t levelHigh, levelLow, edgeRising, edgeFalling;
};

// In ares's declaration order: polled from the last to the first, so the first wins a tie
enum {
	NGP_NMI, NGP_INTWD,
	NGP_INT0, NGP_INT4, NGP_INT5, NGP_INT6, NGP_INT7,
	NGP_INTT0, NGP_INTT1, NGP_INTT2, NGP_INTT3,
	NGP_INTTR4, NGP_INTTR5, NGP_INTTR6, NGP_INTTR7,
	NGP_INTRX0, NGP_INTTX0, NGP_INTRX1, NGP_INTTX1, NGP_INTAD,
	NGP_INTTC0, NGP_INTTC1, NGP_INTTC2, NGP_INTTC3,
	NGP_INTERRUPTS
};

// A port pin: its latch, direction (flow: 0 in, 1 out), function (mode: 0 port, 1 the timer's or bus's
// pin) and, for P80 and P83, open drain
struct NgpPin {
	uint8_t latch, flow, mode, drain;
};

struct NgpTimer8 {
	uint8_t enable, mode, counter, compare;
};

// Timers 0 and 1 together, and 2 and 3
struct NgpTimerPair {
	uint8_t mode, pwm, bufferEnable, bufferCompare;
};

struct NgpFlipFlop {
	uint8_t source, invert, output;
	// The 16-bit timers' (ares's FlipFlop4/5/6): which events flip it
	uint8_t flipOnCompareA, flipOnCompareB, flipOnCaptureA, flipOnCaptureB;
};

// Timers 4 and 5: compare A and B are TREG4/5 (TREG6/7), captures A and B CAP1/2 (CAP3/4)
struct NgpTimer16 {
	uint8_t enable, mode, captureMode, clearOnCompareB, bufferEnable;
	uint16_t counter, compareA, compareB, captureA, captureB, bufferCompare;
};

struct NgpPatternGenerator {
	uint8_t shiftTrigger, shiftAlternateRegister, patternGenerationOutput;
	uint8_t triggerInputEnable, excitationMode, rotatingDirection, writeMode;
};

struct NgpSerial {
	uint8_t buffer, baudRateDividend, baudRateDivider, inputClock, clockEdge, framingError, parityError;
	uint8_t overrunError, parityAddition, parity, receiveBit8, clock, mode, wakeUp, receiving, handshake;
	uint8_t transferBit8;
};

// A region of the CPU's bus: its width (1 or 2 bytes), its waits, and for the chip selects where it is
enum { NGP_IO, NGP_ROM, NGP_CRAM, NGP_ARAM, NGP_VRAM, NGP_CS0, NGP_CS1, NGP_CS2, NGP_CS3, NGP_CSX, NGP_BUSES };
struct NgpBus {
	uint8_t width, timing, enable, mode; // mode: CS2's fixed/address-and-mask, CS3's /CAS
	uint32_t address, mask;              // 24 bits
};

// One of the cartridge's two flash chips (ares's Flash): its contents are ngp.flash[id]
struct NgpFlashBlock {
	uint32_t offset, length;
	uint8_t writable;
	uint8_t spare[3];
};

enum { NGP_FLASH_READ, NGP_FLASH_INDEX, NGP_FLASH_READ_ID, NGP_FLASH_WRITE, NGP_FLASH_ACKNOWLEDGE };

struct NgpFlash {
	uint32_t size; // 0: no chip
	uint8_t vendorID, deviceID, mode, index, modified;
	uint8_t blockCount;
	uint8_t spare[2];
	struct NgpFlashBlock blocks[40];
};

struct NgpTone {
	uint16_t counter, pitch; // 10 bits each
	uint8_t output, volumeLeft, volumeRight;
};

// The display chip's sprite as the line's list holds it (ares's Sprite::Tile)
struct NgpTile {
	uint8_t x, y, priority, palette, hflip, code;
	uint16_t character;
};

struct NgpObject {
	uint16_t character;
	uint8_t vchain, hchain, priority, palette, vflip, hflip, hoffset, voffset, code;
};

struct NgpAttribute {
	uint16_t character;
	uint8_t code, palette, vflip, hflip;
};

// Everything a save state holds
struct NgpMachine {
	struct Tlcs900 cpu;
	struct Z80 z80;
	uint64_t clock[NGP_THREADS]; // each part's time, ares's way (ngp.c)
	uint8_t order[NGP_THREADS];  // the parts in ares's scheduler's order
	uint8_t model;               // NGP_MONO or NGP_COLOR
	uint8_t spare[3];
	uint32_t pollPowerButtonSkipCounter; // ares's: the power button held for the player

	// The CPU's chip: ares's CPU (ngp/cpu)
	uint8_t ram[16 * 1024]; // 12 KiB, which ares's memory rounds up to 16: the top 4 only an access running
	                        // past 0x6fff reaches
	struct NgpInterrupt interrupts[NGP_INTERRUPTS];
	uint8_t pendingVector, pendingPriority; // ares's Interrupts: the one to take, and its level
	uint8_t dmaVector[4];
	struct NgpPin p1[8], p2[8], p5[8], p6[8], p7[8], p8[8], p9[4], pa[4], pb[8];
	uint8_t ti0, ti4, ti5, ti6, ti7, to1, to3, to4, to5, to6, to7;
	uint8_t prescalerEnable;
	uint32_t prescalerCounter;
	struct NgpTimer8 t0, t1, t2, t3;
	struct NgpTimerPair t01, t23;
	struct NgpFlipFlop ff1, ff3, ff4, ff5, ff6;
	struct NgpTimer16 t4, t5;
	struct NgpPatternGenerator pg0, pg1;
	struct NgpSerial sc0, sc1;
	// Not ares's: SIO0 on the link port, with a cable plugged in (ngpio.c)
	struct {
		uint64_t tick;    // the CPU chip's clocks since power on, as the peripherals count them
		uint64_t checkAt; // when the cable is next looked at
		uint64_t txInterruptAt, txEnd;
		uint8_t txBusy, txWaiting, rxBuffer, rxFull, rxPending, rxNext, cts, queued;
		struct ArqCableEvent queue[8]; // what's coming, by when it arrives
	} sio;
	struct {
		uint32_t counter;
		uint8_t channel, speed, scan, repeat, busy, end;
		uint16_t result[4];
	} adc;
	struct {
		uint32_t counter;
		uint8_t enable, second, minute, hour, weekday, day, month, year;
	} rtc;
	struct {
		uint32_t counter;
		uint8_t enable, drive, reset, standby, warmup, frequency;
	} watchdog;
	struct {
		uint8_t refreshCycle, refreshCycleWidth, refreshCycleInsertion, dummyCycle, memoryAccessEnable;
		uint8_t multiplexAddressLength, multiplexAddressEnable, memoryAccessSpeed, busReleaseMode, selfRefresh;
	} dram;
	struct NgpBus bus[NGP_BUSES];
	uint8_t clockRate; // the CPU's clock is 6.144 MHz >> this
	uint8_t miscP5, rtsDisable;
	uint8_t unknown[4]; // 0xb4-0xb7
	struct {
		uint8_t yHold, upLatch, downLatch, xHold, leftLatch, rightLatch, power;
	} controls;

	// The Z80: ares's APU (ngp/apu)
	struct {
		uint8_t ram[4096];
		uint8_t nmiLine, irqLine, portData, enable;
		// An instruction stopped part way is run again from its start when the Z80 is next run: start is
		// the Z80 as it was, and the first "done" things it does are skipped, its reads answered from the
		// log (ngpapu.c).
		struct Z80 start;
		uint8_t running;    // an instruction is under way
		uint8_t stage;      // where the event under way stopped (0: not started)
		uint8_t logged, logAt;
		uint32_t done, at;  // bus events finished in it; the one this run is at
		uint8_t log[64];
	} apu;

	// The T6W28 and the DACs: ares's PSG (ngp/psg, component/audio/t6w28)
	struct {
		struct NgpTone tone[3];
		struct {
			uint16_t counter, pitch, lfsr; // 10, 10 and 15 bits
			uint8_t enable, rate, flip, output, volumeLeft, volumeRight;
		} noise;
		uint8_t latchType, latchChannel;
		uint8_t enable;               // the T6W28 (1) or the DACs (0)
		uint8_t dacLeft, dacRight;
		uint8_t stage;                // 1: in its step's wait for the Z80 (ngpapu.c)
		uint8_t spare[2];
		double filter[2];             // ares's high-pass filter's two channels
		double sum[2];                // the samples since the last one the frontend got
		uint32_t summed;
	} psg;

	// The display: ares's KGE (ngp/kge)
	struct {
		struct {
			uint8_t hoffset, voffset, hlength, vlength, color;
		} window;
		struct {
			uint8_t hscroll, vscroll;
			uint8_t palette[2][4];
		} plane[2];
		struct {
			struct NgpObject objects[64];
			struct NgpTile tiles[64];
			uint8_t hscroll, vscroll;
			uint8_t palette[2][4];
		} sprite;
		uint16_t colors[256]; // the Color's palette (12 bits each)
		uint8_t colorMode;    // 0: the Color's, 1: like the mono console's
		uint8_t negate;
		struct NgpAttribute attributes[2048];
		uint8_t characters[512][8][8];
		uint8_t backgroundColor, backgroundUnused, backgroundMode;
		uint8_t ledControl, ledFrequency;
		uint8_t vlines, vcounter;
		uint16_t hcounter; // 10 bits
		uint8_t hblankEnableIRQ, vblankEnableIRQ, hblankActive, vblankActive, characterOver, planePriority;
		uint8_t stage, x, y; // where its loop is (ngpkge.c)
		uint8_t drawn;       // the pixels of line y drawn so far (ngpkge.c draws them when they're needed)
	} kge;

	// The cartridge
	struct NgpFlash flash[2];
};

// The Z80's hand-over (ngpapu.c): GCC's __builtin_setjmp, which saves only what a jump back needs, where
// GCC builds it; elsewhere (clang has it on few targets) the C library's, without the signal mask
#if defined(__GNUC__) && !defined(__clang__) && !defined(NGP_LIBC_SETJMP)
typedef void* NgpJumpBuffer[5];
#define NGP_SETJMP(b) __builtin_setjmp(b)
#define NGP_LONGJMP(b) __builtin_longjmp((b), 1)
#else
#include <setjmp.h>
typedef jmp_buf NgpJumpBuffer;
#if defined(_WIN32)
#define NGP_SETJMP(b) setjmp(b)
#define NGP_LONGJMP(b) longjmp((b), 1)
#else
#define NGP_SETJMP(b) _setjmp(b)
#define NGP_LONGJMP(b) _longjmp((b), 1)
#endif
#endif

struct Ngp {
	struct NgpMachine m;

	// Not in a state
	uint8_t* bios;          // 64 KiB, the BIOS (writable, as ares's: the fast boot patches it)
	bool openBios;          // it's arqPCKT's own
	bool consoleLoaded;     // the console's memory has just been loaded: the next power on is a console switched back on
	uint8_t* flash[2];      // the cartridge's chips' contents (in a state too, after the machine)
	uint8_t* rom;           // the cartridge's flash, both chips' contents back to back, as the game left it
	size_t romSize;
	uint8_t* dump;          // the cartridge as loaded (the file, erased to the chips' size)
	uint8_t* touched;       // a bit for each page of 256 bytes written or erased since: elsewhere rom is dump
	uint32_t flashChanges;  // counts the game's programs, erases and protects
	uint32_t flashRewrites; // counts the programs that changed a byte, and the erases (code compiled from it is old)
	bool fastBoot;          // ares's Fast Boot (off by default): the BIOS's animation skipped
	uint64_t scalar[NGP_THREADS];
	uint64_t next;          // the earliest clock among the parts other than the CPU
	uint16_t buttons;       // held this frame
	bool runEnd;            // the display reached the frame's end
	bool apuActive;         // running now, above the CPU in the C stack (ngpapu.c)
	uint8_t yieldTo;        // the part the last one to return handed over to
	NgpJumpBuffer apuYield; // where the Z80 jumps back to when it hands over (ngpapu.c)
	uint32_t colors[4096];  // the colours as the frontend shows them (0RGB8888)
	uint32_t picture[NGP_WIDTH * NGP_HEIGHT];
	int16_t sound[2 * NGP_SOUND_MAX];
	size_t soundFrames;
	double filterA0, filterB1;
	double volume[16];      // the T6W28's levels
	// Spin skipping (ngpcpu.c): what changes anything the CPU's loop depends on (writes by it or DMA,
	// interrupts) is counted; a read of something that changes on its own (I/O, the display's counters
	// and status, the Z80's RAM) marks the loop unfit.
	uint64_t changes;
	bool volatileRead;
	uint64_t cpuClocks;     // the CPU chip's clocks (after its clock rate) since power
	// The CPU chip's clocks the timers, RTC, watchdog and A/D converter have still to count: they count them
	// at once (all add up) when anything looks at them or by the step that takes them to pendingBound, the
	// first where one of them could do anything (ngpio.c)
	uint32_t pending, pendingBound;
	struct {
		struct Tlcs900 cpu; // as it was at the loop's head
		uint64_t changes, clocks;
		uint32_t pc, period; // the head; its iteration's clocks, once two were alike
		uint8_t since;      // instructions since the head was last there
		bool confirmed;
	} spinCpu;
	struct {
		struct Z80 z80;     // as it was at the loop's head (but its R, which counts instructions)
		uint8_t nmiLine, irqLine, portData, enable;
		uint64_t changes, clock, period; // the period in the scheduler's clocks
		uint8_t r, rStep;   // R at the head; what an iteration adds to it
		uint8_t since;      // instructions since the head was last there
		bool valid, confirmed;
	} spinZ80;
	uint64_t z80Changes;    // the same for what the Z80's loop depends on (its RAM, port, lines, its writes)
	uint64_t spinSkips;     // iterations skipped (a check build counts them)
	// The Z80 run ahead of the CPU (ngpapu.c): up to apuTarget, its own loop taken in whole times round,
	// stopping (apuStopped) before anything the CPU would see while past apuRealCpu, the CPU's clock
	uint64_t apuTarget, apuRealCpu;
	bool apuAhead, apuStopped;
	// A check build's hook: each sample of ares's stream (192 kHz, after its filter) as it is made
	void (*streamHook)(double left, double right);
};

extern struct Ngp ngp;

// The game (both chips' contents back to back) and the BIOS are copied, the game onto the smallest
// cartridge that holds it (ares's loader: 4, 8 or 16 Mbit, or 16 and 4, 8 or 16), or a dump known to be
// shorter than its cartridge onto that cartridge's size, the rest erased. False
// for a BIOS that isn't 64 KiB or a game that is empty or larger than 32 Mbit. openBios: the BIOS is
// arqPCKT's own (bios/ngp.s), not the console's.
bool ngpLoad(enum NgpModel model, const uint8_t* rom, size_t romSize, const uint8_t* bios, size_t biosSize,
	bool openBios);
void ngpUnload(void);
void ngpPower(void);
// A frame with these buttons held: the picture is in ngp.picture and the sound in ngp.sound
void ngpRunFrame(uint16_t buttons);

// Saves: what the game wrote to its flash, as NeoPop's flash file (RACE's .ngf and Mednafen's .flash): a
// header (0x0053, the blocks, the file's length), then each block's bus address (chip 0 at 0x200000, chip
// 1 at 0x800000), its length (to 32 KiB) and its bytes. Only what differs from the game as loaded, in at
// most 32 blocks; none when the game wrote nothing. ngpSaveWrite gives the file's length, and writes it
// when room holds it.
size_t ngpSaveWrite(uint8_t* data, size_t room);
// The file's blocks put on the flash. False, and nothing changed, for a spoilt file or one for a larger
// cartridge.
bool ngpSaveRead(const uint8_t* data, size_t size);
// Marks pages of the flash written or erased (ngpcart.c)
void ngpFlashTouched(size_t offset, size_t length);
// The console's own memory, which its battery keeps between games: the CPU's RAM and the Z80's (as ares
// keeps them) and the clock, with the time it was saved at. A file for each model. Load it before
// ngpPower, which then starts the BIOS as a console switched back on (it skips its setup); the clock runs
// on by the seconds since. Load fails, leaving the console as it was, for another model's or a spoilt one.
enum { NGP_CONSOLE_SIZE = 4 + 1 + 3 + 12 * 1024 + 4 * 1024 + 12 + 8 };
void ngpConsoleSave(uint8_t* data, int64_t now);
bool ngpConsoleLoad(const uint8_t* data, size_t size, int64_t now);
// The console as one whose battery ran out: its RAMs and clock cleared
void ngpConsoleClear(void);
// States: the machine, then what the flash holds that differs from the game as loaded, as runs (offset,
// length, the bytes or, for erased ones, none), in a fixed room of NGP_STATE_FLASH bytes. A save fails if
// the game has written more than that.
enum { NGP_STATE_FLASH = 256 * 1024 };
size_t ngpStateSize(void);
bool ngpStateSave(uint8_t* data);
bool ngpStateLoad(const uint8_t* data, size_t size);

// Between the files (ngp.c)
void ngpCpuPower(void);
void ngpCpuLoaded(void);
void ngpCpuRun(void);         // one turn of the CPU's loop: an interrupt or an instruction (ngpcpu.c)
void ngpStep(unsigned clocks); // the CPU's clock moved on, the rest caught up
void ngpCatchUp(void);
void ngpUpdateNext(void);
void ngpThreadRecreate(unsigned thread); // ares's Thread::destroy and create: put at the end, ahead of all
void ngpApuRun(void);           // (ngpapu.c)
void ngpApuPower(void);
void ngpApuEnable(void);
void ngpApuLoaded(void);
void ngpSoundSetup(void);
void ngpPsgCatchUp(uint64_t until); // its samples whose clocks are before until (ngpapu.c)
void ngpPsgPower(void);
void ngpPsgWriteLeft(uint8_t data);
void ngpPsgWriteRight(uint8_t data);
void ngpKgeRun(void);         // (ngpkge.c)
void ngpKgePower(void);
uint8_t ngpKgeRead(uint32_t address);
void ngpKgeWrite(uint32_t address, uint8_t data);
void ngpKgeColors(void);
uint64_t ngpKgeClock(void);
uint64_t ngpKgeVisibleClock(void); // its next that a spin loop could see (ngpkge.c)
void ngpPeripheralsFlush(void); // the clocks pending counted (ngpio.c)
uint32_t ngpClocksToEvent(void); // the CPU chip's clocks before a timer, the RTC, the watchdog or the A/D converter could change anything (ngpio.c)
void ngpSpinZ80Head(void);       // the Z80 starting an instruction (ngpcpu.c)
void ngpApuCatchUp(void);        // the Z80 caught up to the CPU, or run ahead of it (ngpapu.c)
void ngpApuSettle(void);         // the Z80 as it would be had it kept in step with the CPU, before the CPU changes anything it sees
void ngpApuAheadReset(void);
void ngpApuAheadLog(uint16_t address); // the Z80 writing its RAM
bool ngpZ80Direct(void);         // (ngpz80.c)
void ngpSpinReset(void);    // the display's clock as ares's would be (its own runs ahead in a line's pixels)
uint8_t ngpReadIO(uint8_t address);  // (ngpio.c)
void ngpWriteIO(uint8_t address, uint8_t data);
void ngpPrescalerStep(uint32_t clocks);
void ngpAdcStep(uint32_t clocks);
void ngpRtcStep(uint32_t clocks);
void ngpRtcRunOn(uint64_t seconds);
void ngpWatchdogStep(uint32_t clocks);
void ngpIoPower(void);
void ngpInterruptsPoll(void);  // (ngpcpu.c)
void ngpInterruptSet(unsigned which, bool line);
void ngpInterruptRaise(unsigned which);
void ngpInterruptLower(unsigned which);
void ngpInterruptTrigger(unsigned which);
void ngpInterruptClear(unsigned which);
void ngpInterruptSetEnable(unsigned which, bool enable);
void ngpInterruptSetPriority(unsigned which, unsigned priority);
bool ngpPrivilegedMode(void);
uint32_t ngpCpuMar(void);
void ngpSetTi0(bool value);    // the timers' inputs (ngpio.c)
void ngpPollPowerButton(void);
uint8_t ngpFlashRead(unsigned chip, uint32_t address); // (ngpcart.c)
void ngpFlashWrite(unsigned chip, uint32_t address, uint8_t data);
void ngpFlashReset(unsigned chip, uint32_t size);
void ngpFlashPower(void);

#endif
