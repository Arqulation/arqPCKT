/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// ares's ngp/apu (the Z80 and its 4 KiB of RAM, which the CPU shares at 0x7000) and ngp/psg (the T6W28,
// component/audio/t6w28, or two 8-bit DACs, at 192 kHz).
//
// In ares each is a thread: the Z80 hands over to the CPU when its clock passes the CPU's and then to the
// sound chip if that is behind it; the sound chip, after each sample, to the CPU and then to the Z80. A
// part hands over to one below it in the C stack by returning to it, and calls one that isn't. The Z80,
// which can stop anywhere in an instruction, does so by abandoning the instruction (a jump out) and
// running it again from its start the next time: its registers are put back as they were, what it had
// already done on the bus is skipped (reads give what they gave before, writes and clocks do nothing),
// and the event it stopped in goes on from where it stopped. What it decides on from outside (its lines,
// whether it is on) it looks at once, the first time it gets there. (arqGEN's Mega Drive Z80 is run the
// same way.)

#define APU (ngp.m.apu)
#define PSG (ngp.m.psg)
#define CLOCK (ngp.m.clock)

// ---- the T6W28 (component/audio/t6w28)

static void toneClock(struct NgpTone* t) {
	uint16_t const counter = t->counter;
	t->counter = (counter - 1) & 0x3ff;
	if (!counter) {
		t->counter = t->pitch;
		t->output ^= 1;
	}
}

static void noiseClock(void) {
	uint16_t const counter = PSG.noise.counter;
	PSG.noise.counter = (counter - 1) & 0x3ff;
	if (!counter) {
		static uint16_t const rates[3] = { 0x10, 0x20, 0x40 };
		PSG.noise.counter = PSG.noise.rate < 3 ? rates[PSG.noise.rate] : PSG.noise.pitch;
		PSG.noise.flip ^= 1;
		if (PSG.noise.flip) { // 0 to 1
			uint16_t const lfsr = PSG.noise.lfsr;
			PSG.noise.output = !(lfsr & 1);
			PSG.noise.lfsr = (uint16_t) ((((lfsr & 1) ^ ((lfsr >> 2) & PSG.noise.enable)) << 14 | lfsr >> 1) & 0x7fff);
		}
	}
}

// The four channels' levels averaged on each side (each 15, silent, unless its output is high)
static void t6w28Levels(double* left, double* right) {
	double l = 0.0, r = 0.0;
	for (unsigned n = 0; n < 3; n++) {
		l += ngp.volume[PSG.tone[n].output ? PSG.tone[n].volumeLeft : 15];
	}
	l += ngp.volume[PSG.noise.output ? PSG.noise.volumeLeft : 15];
	for (unsigned n = 0; n < 3; n++) {
		r += ngp.volume[PSG.tone[n].output ? PSG.tone[n].volumeRight : 15];
	}
	r += ngp.volume[PSG.noise.output ? PSG.noise.volumeRight : 15];
	*left = l / 4.0;
	*right = r / 4.0;
}

// The left side has the tones' pitches; the right the noise's
void ngpPsgWriteLeft(uint8_t data) {
	if (data & 0x80) {
		PSG.latchType = data >> 4 & 1;
		PSG.latchChannel = data >> 5 & 3;
		if (PSG.latchType) {
			if (PSG.latchChannel < 3) {
				PSG.tone[PSG.latchChannel].volumeLeft = data & 15;
			} else {
				PSG.noise.volumeLeft = data & 15;
			}
		} else if (PSG.latchChannel < 3) {
			struct NgpTone* t = &PSG.tone[PSG.latchChannel];
			t->pitch = (uint16_t) ((t->pitch & 0x3f0) | (data & 15));
		}
	} else if (!PSG.latchType && PSG.latchChannel < 3) {
		struct NgpTone* t = &PSG.tone[PSG.latchChannel];
		t->pitch = (uint16_t) ((t->pitch & 0x00f) | (data & 0x3f) << 4);
	}
}

void ngpPsgWriteRight(uint8_t data) {
	if (data & 0x80) {
		PSG.latchType = data >> 4 & 1;
		PSG.latchChannel = data >> 5 & 3;
		if (PSG.latchType) {
			if (PSG.latchChannel < 3) {
				PSG.tone[PSG.latchChannel].volumeRight = data & 15;
			} else {
				PSG.noise.volumeRight = data & 15;
			}
		} else if (PSG.latchChannel == 2) {
			PSG.noise.pitch = (uint16_t) ((PSG.noise.pitch & 0x3f0) | (data & 15));
		} else if (PSG.latchChannel == 3) {
			PSG.noise.rate = data & 3;
			PSG.noise.enable = data >> 2 & 1;
			PSG.noise.lfsr = 0x4000;
		}
	} else if (!PSG.latchType && PSG.latchChannel == 2) {
		PSG.noise.pitch = (uint16_t) ((PSG.noise.pitch & 0x00f) | (data & 0x3f) << 4);
	}
}

// As ares constructs it: ares's power on leaves it as it was (docs/OPEN.md)
static void t6w28Construct(void) {
	memset(PSG.tone, 0, sizeof PSG.tone);
	memset(&PSG.noise, 0, sizeof PSG.noise);
	for (unsigned n = 0; n < 3; n++) {
		PSG.tone[n].volumeLeft = PSG.tone[n].volumeRight = 15;
	}
	PSG.noise.volumeLeft = PSG.noise.volumeRight = 15;
	PSG.noise.lfsr = 0x4000;
	PSG.latchType = PSG.latchChannel = 0;
}

// ---- the sound chip's thread (ngp/psg)

// A sample of these levels: ares's stream's high-pass (20 Hz, first order), and each 4 averaged for the
// frontend's 48 kHz
static inline void psgEmit(double left, double right) {
	double* const z = PSG.filter;
	z[0] = (left + 1e-25) * ngp.filterA0 + z[0] * ngp.filterB1;
	z[1] = (right + 1e-25) * ngp.filterA0 + z[1] * ngp.filterB1;
	if (ngp.streamHook) {
		ngp.streamHook(z[0], z[1]);
	}
	PSG.sum[0] += z[0];
	PSG.sum[1] += z[1];
	if (++PSG.summed < NGP_PSG_RATE / NGP_SOUND_RATE) {
		return;
	}
	if (ngp.soundFrames < NGP_SOUND_MAX) {
		for (int c = 0; c < 2; c++) {
			double const v = PSG.sum[c] / (NGP_PSG_RATE / NGP_SOUND_RATE) * 32768.0;
			ngp.sound[2 * ngp.soundFrames + c] = (int16_t) (v >= 32767.0 ? 32767 : v <= -32768.0 ? -32768 : v);
		}
		ngp.soundFrames++;
	}
	PSG.sum[0] = PSG.sum[1] = 0.0;
	PSG.summed = 0;
}

// A sample: the T6W28 clocked, or the DACs
static void psgSample(void) {
	double left, right;
	if (PSG.enable) {
		for (unsigned n = 0; n < 3; n++) {
			toneClock(&PSG.tone[n]);
		}
		noiseClock();
		t6w28Levels(&left, &right);
	} else {
		left = PSG.dacLeft / 255.0;
		right = PSG.dacRight / 255.0;
	}
	psgEmit(left, right);
}

// PSG::main and step. Not ares's way, with ares's result: in ares the sound chip is a thread that makes a
// sample, moves its clock on, and waits until the CPU and the Z80 have both passed it. What it makes
// changes nothing else, so here it makes its samples only when something is about to change them (a
// write to it, its DACs or its enable, ngpPsgCatchUp's callers) or the frame ends: all those ares's would
// have made by then, each whose clock the part looking (the CPU, or the Z80 writing to it) has passed.
// As both always run on past it in ares, that is the same as it being run whenever they pass it.
//
// Not ares's way, with its result: between the T6W28's events (a counter at 0, where its output may
// change) its samples are the same levels, so they are made a run at a time, the counters counted down
// by the run; the DACs' all are.
void ngpPsgCatchUp(uint64_t until) {
	uint64_t const scalar = ngp.scalar[NGP_PSG];
	while (CLOCK[NGP_PSG] < until) {
		uint64_t const n = (until - CLOCK[NGP_PSG] - 1) / scalar + 1; // samples to make
		uint64_t quiet = n;
		if (PSG.enable) {
			// (a counter over 10 bits, from a state, takes the slow way)
			for (unsigned t = 0; t < 3; t++) {
				uint16_t const c = PSG.tone[t].counter <= 0x3ff ? PSG.tone[t].counter : 0;
				quiet = c < quiet ? c : quiet;
			}
			uint16_t const c = PSG.noise.counter <= 0x3ff ? PSG.noise.counter : 0;
			quiet = c < quiet ? c : quiet;
		}
		if (!quiet) {
			psgSample();
			CLOCK[NGP_PSG] += scalar;
			continue;
		}
		double left, right;
		if (PSG.enable) {
			for (unsigned t = 0; t < 3; t++) {
				PSG.tone[t].counter = (uint16_t) (PSG.tone[t].counter - quiet);
			}
			PSG.noise.counter = (uint16_t) (PSG.noise.counter - quiet);
			t6w28Levels(&left, &right);
		} else {
			left = PSG.dacLeft / 255.0;
			right = PSG.dacRight / 255.0;
		}
		for (uint64_t k = 0; k < quiet; k++) {
			psgEmit(left, right);
		}
		CLOCK[NGP_PSG] += quiet * scalar;
	}
}

void ngpPsgPower(void) {
	PSG.enable = 0;
	PSG.dacLeft = PSG.dacRight = 0;
	PSG.stage = 0;
	PSG.filter[0] = PSG.filter[1] = 0.0;
	PSG.sum[0] = PSG.sum[1] = 0.0;
	PSG.summed = 0;
}

// ---- the Z80's thread (ngp/apu)

// The Z80's step: its clock moves on, then the CPU and the sound chip are caught up to it (ares's
// synchronize(cpu, psg)). "id" is where the event goes on from when it is run again; id + 1 was its wait
// for the sound chip, which now makes its samples when needed.
#define SYNC(id) \
	/* fall through */ \
case (id): \
	if (CLOCK[NGP_CPU] < CLOCK[NGP_APU]) { \
		yield((id), NGP_CPU); \
	} \
	/* fall through */ \
case (id) + 1: /* (the sound chip's wait, ngpPsgCatchUp) */

#define STEP(clocks, id) \
	CLOCK[NGP_APU] += ngp.scalar[NGP_APU] * (clocks); \
	SYNC(id)

static __attribute__((noreturn)) void yield(unsigned stage, unsigned to) {
	APU.stage = (uint8_t) stage;
	ngp.yieldTo = (uint8_t) to;
	NGP_LONGJMP(ngp.apuYield);
}

static inline bool replaying(void) {
	return APU.at < APU.done;
}

static inline void finish(void) {
	APU.stage = 0;
	APU.done++;
	APU.at++;
}

static inline void logValue(uint8_t value) {
	if (APU.logged >= sizeof APU.log) {
		abort();
	}
	APU.log[APU.logged++] = value;
	APU.logAt++;
}

// Something outside the Z80 it decides on: seen when first reached, and the same when run again
static inline bool observe(bool value, bool* fresh) {
	if (APU.logAt < APU.logged) {
		*fresh = false;
		return APU.log[APU.logAt++];
	}
	*fresh = true;
	logValue(value);
	return value;
}

static void eventStep(uint32_t clocks) {
	if (replaying()) {
		APU.at++;
		return;
	}
	switch (APU.stage) {
	case 0:
		STEP(clocks, 1);
	}
	finish();
}

// The Z80 waits a clock at a time while the CPU's last access was to the Z80's RAM. Nothing ends that
// before the CPU runs again, so it takes all the clocks at once up to the first where a sync would act.
static uint32_t stalledClocks(void) {
	uint64_t const apu = CLOCK[NGP_APU], scalar = ngp.scalar[NGP_APU];
	uint64_t const n = CLOCK[NGP_CPU] >= apu ? (CLOCK[NGP_CPU] - apu) / scalar + 1 : 1;
	return n > 0xffffffu ? 0xffffffu : (uint32_t) n;
}

static inline bool stalled(void) {
	uint32_t const mar = ngpCpuMar();
	return mar >= 0x7000 && mar <= 0x7fff;
}

// Run ahead of the CPU (ngpApuCatchUp, spin skipping), the Z80 stops before anything the CPU would see
// while it is past the CPU's clock, and goes on with it once the CPU has passed (all before is then
// final: ngpApuCommit)
static void ngpApuCommit(void);
#define STOP() \
	switch (APU.stage) { \
	case 0: \
		if (ngp.apuAhead && CLOCK[NGP_APU] > ngp.apuRealCpu) { \
			ngp.apuStopped = true; \
			yield(3, NGP_CPU); \
		} \
		break; \
	case 3: \
		ngp.apuStopped = false; \
		ngpApuCommit(); \
		break; \
	}

#define aheadLog ngpApuAheadLog

#ifdef PCKT_BIOS_TRACE // tests/trace.c: the Z80's writes outside its RAM
void traceZ80(uint16_t, uint8_t);
#define APU_TRACE(x) x
#else
#define APU_TRACE(x)
#endif

static uint8_t eventRead(uint16_t address) {
	if (replaying()) {
		APU.at++;
		return APU.logAt < APU.logged ? APU.log[APU.logAt++] : 0x00;
	}
	uint8_t data = 0x00;
	if (address <= 0x0fff) {
		switch (APU.stage) {
		case 0:
			while (stalled()) {
				STEP(stalledClocks(), 1);
			}
		}
		data = APU.ram[address];
	} else if (address == 0x8000) {
		data = APU.portData;
	}
	finish();
	logValue(data);
	return data;
}

static void eventWrite(uint16_t address, uint8_t data) {
	if (replaying()) {
		APU.at++;
		return;
	}
	APU_TRACE(if (address >= 0x1000) traceZ80(address, data));
	ngp.z80Changes++;
	if (address <= 0x0fff) {
		switch (APU.stage) {
		case 0:
			while (stalled()) {
				STEP(stalledClocks(), 1);
			}
		}
		aheadLog(address);
		APU.ram[address] = data;
	} else if (address == 0x4000) {
		STOP();
		ngpPsgCatchUp(CLOCK[NGP_APU]);
		ngpPsgWriteRight(data);
	} else if (address == 0x4001) {
		STOP();
		ngpPsgCatchUp(CLOCK[NGP_APU]);
		ngpPsgWriteLeft(data);
	} else if (address == 0x8000) {
		STOP();
		APU.portData = data;
	} else if (address == 0xc000) {
		STOP();
		ngpInterruptRaise(NGP_INT5);
	}
	finish();
}

// Port 0xff (any high byte) acknowledges the CPU's interrupt and lowers the Z80's to the CPU
static void eventOut(uint16_t address) {
	if (replaying()) {
		APU.at++;
		return;
	}
	ngp.z80Changes++;
	if ((address & 0xff) == 0xff) {
		STOP();
		APU.irqLine = 0;
		ngpInterruptLower(NGP_INT5);
	}
	finish();
}

// Everything below this is the Z80 itself, whose short names (A, B, C ...) would get in the way above
#define z80 ngp.m.z80
#define Z80_STEP(clocks) eventStep(clocks)
#define Z80_READ(address) eventRead(address)
#define Z80_FETCH(address) eventRead(address)
#define Z80_WRITE(address, data) eventWrite((address), (data))
#define Z80_IN(address) ((void) (address), 0x00)
#define Z80_OUT(address, data) ((void) (data), eventOut(address))
#include "z80.inc"
#undef z80

// APU::main: off, it waits 16 clocks; on, it takes the NMI (edge-sensitive), the IRQ (level-sensitive)
// and an instruction
static void apuMain(void) {
	bool fresh;
	if (!observe(APU.enable, &fresh)) {
		eventStep(16);
		return;
	}
	if (observe(APU.nmiLine, &fresh)) {
		if (fresh) {
			APU.nmiLine = 0;
		}
		z80Nmi();
	}
	if (observe(APU.irqLine, &fresh)) {
		z80Irq(0xff);
	}
	z80Instruction();
}

// Until it hands over to a part below it in the C stack, by a jump back to ngpApuRun
static __attribute__((noinline, noreturn)) void apuLoop(void) {
	for (;;) {
		if (APU.running) {
			ngp.m.z80 = APU.start;
		} else {
			ngpSpinZ80Head();
			if (!stalled() && ngpZ80Direct()) {
				continue;
			}
			APU.start = ngp.m.z80;
			APU.running = 1;
			APU.done = 0;
			APU.stage = 0;
			APU.logged = 0;
		}
		APU.at = 0;
		APU.logAt = 0;
		apuMain();
		APU.running = 0;
	}
}

void ngpApuRun(void) {
	ngp.apuActive = true;
	if (!NGP_SETJMP(ngp.apuYield)) {
		apuLoop();
	}
	ngp.apuActive = false;
}

// ---- not ares's: the Z80 run ahead of the CPU
//
// In ares the Z80 keeps in step with the CPU: it runs until its clock passes the CPU's, every time the
// CPU's passes its. Here, at such a time, it may instead run on up to a window ahead, saved as it was
// first. It stops before anything the CPU would see (STOP: its interrupt, its port, the sound chip) and
// goes on once the CPU has passed; what the CPU does to what the Z80 sees (its RAM, its ports and power,
// the timer that interrupts it: ngpApuSettle's callers) puts it back as saved, its RAM through a log of
// what it wrote, and runs it in step to the CPU's clock first. Either way it does what it would have.

#ifndef AHEAD_MARGIN
#define AHEAD_MARGIN 64u // the CPU chip's clocks
#endif
#ifndef AHEAD_WINDOW
#define AHEAD_WINDOW 2048u // the CPU chip's clocks
#endif

static struct {
	bool active;
	uint64_t clock, z80Changes;
	struct Z80 z80;
	uint8_t apu[sizeof ngp.m.apu - offsetof(__typeof__(ngp.m.apu), nmiLine)];
	__typeof__(ngp.spinZ80) spin;
	uint32_t generation, logged;
	uint32_t written[4096]; // the generation each byte was last logged in
	uint16_t address[4096];
	uint8_t data[4096];
} ahead;

// The run-ahead's saved state, for the recompiler's check mode (jit.c) to save and put back
void* ngpApuAheadState(size_t* size) {
	*size = sizeof ahead;
	return &ahead;
}

void ngpApuAheadReset(void) {
	ahead.active = false;
	ngp.apuAhead = false;
	ngp.apuStopped = false;
}

void ngpApuAheadLog(uint16_t address) {
	if (ahead.active && ahead.written[address] != ahead.generation) {
		ahead.written[address] = ahead.generation;
		ahead.address[ahead.logged] = address;
		ahead.data[ahead.logged++] = APU.ram[address];
	}
}

// What it has done is final: the CPU has passed it, or it was stopped until the CPU had
static void ngpApuCommit(void) {
	ahead.active = false;
}

void ngpApuSettle(void) {
	if (!ahead.active) {
		return;
	}
	ahead.active = false;
	if (CLOCK[NGP_APU] <= CLOCK[NGP_CPU] && !ngp.apuStopped) {
		return;
	}
	for (uint32_t n = ahead.logged; n--;) {
		APU.ram[ahead.address[n]] = ahead.data[n];
	}
	memcpy(&APU.nmiLine, ahead.apu, sizeof ahead.apu);
	ngp.m.z80 = ahead.z80;
	CLOCK[NGP_APU] = ahead.clock;
	ngp.z80Changes = ahead.z80Changes;
	ngp.spinZ80 = ahead.spin;
	ngp.apuStopped = false;
	while (CLOCK[NGP_APU] < CLOCK[NGP_CPU]) {
		ngpApuRun();
	}
	ngpUpdateNext();
}

// The CPU's clock has passed the Z80's (ngpCatchUp)
void ngpApuCatchUp(void) {
	uint64_t const cpu = CLOCK[NGP_CPU];
	if (CLOCK[NGP_APU] >= cpu) {
		return;
	}
	ahead.active = false; // (the CPU has passed all it did)
	// Ahead, by the window, short of a margin before the timers' next event (which may raise its
	// interrupt: then it would be put back)
	uint32_t const margin = AHEAD_MARGIN << (ngp.m.clockRate & 7);
	uint32_t const toEvent = ngp.pendingBound > ngp.pending ? ngp.pendingBound - ngp.pending : 0;
	uint32_t clocks = toEvent > margin ? toEvent - margin : 0;
	clocks = clocks < AHEAD_WINDOW ? clocks : AHEAD_WINDOW;
	uint32_t const mar = ngpCpuMar();
	if (ngp.apuStopped || !clocks || (mar >= 0x7000 && mar <= 0x7fff)) {
		while (CLOCK[NGP_APU] < cpu) {
			ngpApuRun();
		}
		return;
	}
	ahead.active = true;
	ahead.generation++;
	ahead.logged = 0;
	ahead.clock = CLOCK[NGP_APU];
	ahead.z80Changes = ngp.z80Changes;
	ahead.z80 = ngp.m.z80;
	memcpy(ahead.apu, &APU.nmiLine, sizeof ahead.apu);
	ahead.spin = ngp.spinZ80;
	uint64_t const target = cpu + (uint64_t) clocks * ngp.scalar[NGP_CPU];
	ngp.apuRealCpu = cpu;
	ngp.apuTarget = target;
	CLOCK[NGP_CPU] = target;
	ngp.apuAhead = true;
	while (CLOCK[NGP_APU] < target && !ngp.apuStopped) {
		ngpApuRun();
	}
	ngp.apuAhead = false;
	CLOCK[NGP_CPU] = cpu;
}

// APU::power and APU::enable (port 0xb9): ares's enable destroys the Z80's thread and makes it again, at
// the scheduler's end, its clock one past the furthest ahead part's (see ngp.c)
static void apuReset(void) {
	z80Power(MOSFET_NMOS);
	APU.running = 0;
	APU.stage = 0;
	APU.nmiLine = 0;
	APU.irqLine = 0;
}

void ngpApuPower(void) {
	apuReset();
	APU.enable = 0;
}

void ngpApuEnable(void) {
	ngpThreadRecreate(NGP_APU);
	apuReset();
	APU.enable = 1;
}

void ngpApuLoaded(void) {
	z80Loaded();
	APU.stage = APU.stage <= 3 ? APU.stage : 0; // (3: past spin skipping's stop, ngpcpu.c)
	if (APU.logged > sizeof APU.log || APU.logAt > APU.logged) {
		APU.running = 0;
	}
	APU.start.prefix = APU.start.prefix <= PREFIX_IY ? APU.start.prefix : PREFIX_HL;
	APU.start.im = APU.start.im <= 2 ? APU.start.im : 0;
}

// The T6W28's levels, the filter's coefficients (nall's one-pole high-pass at 20 Hz at 192 kHz; its pi
// is a long double holding this double, as in the WonderSwan's), and the chip as ares constructs it
void ngpSoundSetup(void) {
	for (unsigned level = 0; level < 15; level++) {
		ngp.volume[level] = pow(2, level * -2.0 / 6.0);
	}
	ngp.volume[15] = 0;
	double const pi = 3.14159265358979323846;
	double const x = cos(2.0 * pi * 20.0 / NGP_PSG_RATE);
	ngp.filterB1 = -2.0 - x + sqrt((-2.0 - x) * (-2.0 - x) - 1);
	ngp.filterA0 = 1.0 + ngp.filterB1;
	t6w28Construct();
}
