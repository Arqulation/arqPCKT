/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "pm.h"

#include <stdlib.h>
#include <string.h>

// The Pokemon mini's bus, interrupt controller, timers, sound, keys, I/O port and EEPROM, and its frame. The
// facts are pm-dev-docs' (PM_Memory, PM_Registers, PM_IRQs, Timers, 256Hz_Timer, PM_Second_Counter, PM_Audio,
// PM_I_O_Port, Open-Bus); where they say nothing, MAME's pokemini.cpp's behaviour, noted where it's used.

struct Pm pm;

#define M (pm.m)

static void pmAdvance(uint64_t until);

// ---- The CPU

#define s1c88 (M.cpu)
#define S1C88_STEP(cycles) pmAdvance(M.time + (uint64_t) (cycles) * 4u * PM_TICKS_PER_STATE)
#define S1C88_READ(address) pmRead(address)
#define S1C88_WRITE(address, data) pmWrite(address, data)

static uint8_t pmRead(uint32_t address);
#ifdef PCKT_BIOS_TRACE // tests/pmtrace.c
void pmTraceWrite(uint32_t, uint8_t); void pmTraceBoundary(void);
#define PM_TRACE(x) x
#else
#define PM_TRACE(x)
#endif
static void pmWrite(uint32_t address, uint8_t data);

#include "s1c88.inc"

// ---- Interrupts (PM_IRQs, PM_Bios's table). Each source has a flag in an active register (0x27-0x2A), an
// enable in the register four below, and a 2-bit priority shared by its group (0x20-0x22); priority 0 turns
// the group off. The highest priority wins, then the lowest number. Its vector is at twice its number.

struct PmSource {
	uint8_t number, active, bit, priority, shift;
};

static const struct PmSource sources[] = {
	{ 0x03, 0x27, 7, 0x20, 6 }, { 0x04, 0x27, 6, 0x20, 6 }, // PRC copy complete, frame divider
	{ 0x05, 0x27, 5, 0x20, 4 }, { 0x06, 0x27, 4, 0x20, 4 }, // timer 2 high, low
	{ 0x07, 0x27, 3, 0x20, 2 }, { 0x08, 0x27, 2, 0x20, 2 }, // timer 1 high, low
	{ 0x09, 0x27, 1, 0x20, 0 }, { 0x0a, 0x27, 0, 0x20, 0 }, // timer 3 high, pivot
	{ 0x0b, 0x28, 5, 0x21, 6 }, { 0x0c, 0x28, 4, 0x21, 6 }, // 32 Hz, 8 Hz
	{ 0x0d, 0x28, 3, 0x21, 6 }, { 0x0e, 0x28, 2, 0x21, 6 }, // 2 Hz, 1 Hz
	{ 0x0f, 0x2a, 7, 0x22, 0 }, { 0x10, 0x2a, 6, 0x22, 0 }, // IR receiver, shock sensor
	{ 0x13, 0x28, 1, 0x21, 4 }, { 0x14, 0x28, 0, 0x21, 4 }, // cartridge ejected, cartridge IRQ
	{ 0x15, 0x29, 7, 0x21, 2 }, { 0x16, 0x29, 6, 0x21, 2 }, // power, right
	{ 0x17, 0x29, 5, 0x21, 2 }, { 0x18, 0x29, 4, 0x21, 2 }, // left, down
	{ 0x19, 0x29, 3, 0x21, 2 }, { 0x1a, 0x29, 2, 0x21, 2 }, // up, C
	{ 0x1b, 0x29, 1, 0x21, 2 }, { 0x1c, 0x29, 0, 0x21, 2 }, // B, A
	{ 0x1d, 0x2a, 2, 0x21, 0 }, { 0x1e, 0x2a, 1, 0x21, 0 }, // unknown
	{ 0x1f, 0x2a, 0, 0x21, 0 },
};

static void pmIrqUpdate(void) {
	unsigned level = 0, vector = 0;
	for (size_t i = 0; i < sizeof sources / sizeof *sources; i++) {
		struct PmSource const s = sources[i];
		if (!(M.reg[s.active] & M.reg[s.active - 4] & 1u << s.bit)) {
			continue;
		}
		unsigned const priority = M.reg[s.priority] >> s.shift & 3;
		if (priority > level) {
			level = priority;
			vector = 2u * s.number;
		}
	}
	s1c88Irq(level, vector);
}

void pmIrqRaise(unsigned reg, uint8_t bits) {
	M.reg[reg] |= bits;
	pmIrqUpdate();
}

// ---- Timers 1-3 (Timers). Each is two 8-bit down-counters, or one 16-bit one when its low control's bit 7 is
// set (the low half's settings then rule it all). A half counts when its prescaler enable, its control's
// enable and its oscillator's group enable (0x19 bit 5 for the CPU's, bit 4 for the 32768 Hz one) are all set.
// Its clock is the CPU's divided by 2-4096 or the 32768 Hz one's by 1-128, from free-running prescalers. On
// underflow it reloads from its preset. Interrupts: the high half's (or the 16-bit one's) underflow; the low
// half's in 8-bit mode for timers 1 and 2; for timer 3 the counter reaching its pivot (the high byte alone in
// 8-bit mode). Timer 3 also makes the sound: high while its count is below the pivot.

static const uint16_t osc1Divide[8] = { 2, 8, 32, 64, 128, 256, 1024, 4096 };
static const struct { uint8_t high, low; } timerIrq[3] = { { 0x08, 0x04 }, { 0x20, 0x10 }, { 0x02, 0x00 } };
#define PIVOT_IRQ 0x01
#define NEVER UINT64_MAX

static uint8_t timerOsc(unsigned t) {
	return t == 0 ? M.reg[0x19] & 3 : M.timers[t].osc;
}

static bool sixteen(const struct PmTimer* timer) {
	return timer->ctrlLo & 0x80;
}

// Half h (0 low or the 16-bit counter, 1 high) of timer t: whether it counts, and its period in ticks
static uint64_t timerPeriod(unsigned t, unsigned h) {
	const struct PmTimer* const timer = &M.timers[t];
	if (h && sixteen(timer)) {
		return 0;
	}
	bool const enabled = h ? (timer->scale & 0x80) && (timer->ctrlHi & 4) : (timer->scale & 8) && (timer->ctrlLo & 4);
	bool const slow = timerOsc(t) >> h & 1;
	if (!enabled || !(M.reg[0x19] & (slow ? 0x10 : 0x20))) {
		return 0;
	}
	unsigned const prescale = timer->scale >> (h ? 4 : 0) & 7;
	return slow ? (uint64_t) PM_OSC2_TICKS << prescale : (uint64_t) osc1Divide[prescale] * PM_TICKS_PER_STATE;
}

// The ticks a down-counter at c reloading with p takes to show v
static uint64_t ticksTo(unsigned c, unsigned p, unsigned v) {
	if (c > v) {
		return c - v;
	}
	return p >= v ? (uint64_t) c + 1 + (p - v) : NEVER;
}

// The sound's half: timer 3's 16-bit counter or its high half. The speaker gets the pulses while timer 3 runs,
// the volume (0x2071) isn't 0 and 0x2070's low bits are clear (MAME's mute; the documents call some bit of
// 0x2070 a mute)
static bool soundRunning(void) {
	return timerPeriod(2, sixteen(&M.timers[2]) ? 0 : 1) != 0;
}

static void soundLevel(void) {
	const struct PmTimer* const timer = &M.timers[2];
	unsigned const volume = M.reg[0x71] & 3;
	int level = 0;
	if (volume && !(M.reg[0x70] & 3) && soundRunning()) {
		bool const high = sixteen(timer) ? timer->count < timer->pivot : timer->count >> 8 < timer->pivot >> 8;
		level = high ? (volume == 3 ? 16000 : 8000) : 0;
	}
	M.soundLevel = (int16_t) level;
}

// The sound up to a tick: each sample is the level's average over its time
static uint64_t sampleEnd(uint64_t n) {
	return n * (512000u * PM_TICKS_PER_STATE / 128u) / (PM_SOUND_RATE / 1000u); // 10666.67 ticks each
}

static void soundTo(uint64_t until) {
	for (;;) {
		uint64_t const end = sampleEnd(M.soundSample + 1);
		if (end > until) {
			break;
		}
		M.soundSum += (int64_t) M.soundLevel * (int64_t) (end - M.soundAt);
		int64_t const length = (int64_t) (end - sampleEnd(M.soundSample));
		// The speaker's pulses less their DC: a one-pole high-pass filter (about 17 Hz)
		int32_t const in = (int32_t) (M.soundSum / length);
		int32_t out = in - M.highPassIn + (int32_t) ((int64_t) M.highPassOut * 4087 / 4096);
		out = out > 32767 ? 32767 : out < -32768 ? -32768 : out;
		M.highPassIn = in, M.highPassOut = out;
		if (pm.soundFrames < PM_SOUND_MAX) {
			int16_t const sample = (int16_t) out;
			pm.sound[2 * pm.soundFrames] = pm.sound[2 * pm.soundFrames + 1] = sample;
			pm.soundFrames++;
		}
		M.soundSum = 0;
		M.soundAt = end;
		M.soundSample++;
	}
	M.soundSum += (int64_t) M.soundLevel * (int64_t) (until - M.soundAt);
	M.soundAt = until;
}

// Half h of timer t run over the ticks from a to b
static void timerRun(unsigned t, unsigned h, uint64_t a, uint64_t b) {
	uint64_t const period = timerPeriod(t, h);
	if (!period) {
		return;
	}
	uint64_t ticks = b / period - a / period;
	if (!ticks) {
		return;
	}
	uint64_t const first = (a / period + 1) * period;
	struct PmTimer* const timer = &M.timers[t];
	bool const wide = sixteen(timer);
	bool const main = wide || h;
	unsigned c, p, v;
	if (wide) {
		c = timer->count, p = timer->preset, v = timer->pivot;
	} else if (h) {
		c = timer->count >> 8, p = timer->preset >> 8, v = timer->pivot >> 8;
	} else {
		c = timer->count & 0xff, p = timer->preset & 0xff, v = timer->pivot & 0xff;
	}
	bool const sound = t == 2 && main;
	uint64_t done = 0;
	while (ticks) {
		uint64_t const underflow = (uint64_t) c + 1;
		uint64_t step = ticks < underflow ? ticks : underflow;
		uint64_t pivot = NEVER, edge = NEVER;
		if (sound) {
			pivot = ticksTo(c, p, v);
			edge = v ? ticksTo(c, p, v - 1) : NEVER;
			step = step < pivot ? step : pivot;
			step = step < edge ? step : edge;
		}
		if (step == underflow) {
			c = p;
			uint8_t const irq = main ? timerIrq[t].high : timerIrq[t].low;
			if (irq) {
				pmIrqRaise(0x27, irq);
			}
		} else {
			c -= (unsigned) step;
		}
		ticks -= step;
		done += step;
		if (wide) {
			timer->count = (uint16_t) c;
		} else if (h) {
			timer->count = (uint16_t) ((timer->count & 0xff) | c << 8);
		} else {
			timer->count = (uint16_t) ((timer->count & 0xff00) | c);
		}
		if (sound) {
			if (c == v && step == pivot) {
				pmIrqRaise(0x27, PIVOT_IRQ);
			}
			soundTo(first + (done - 1) * period);
			soundLevel();
		}
	}
}

static void timersRun(uint64_t a, uint64_t b) {
	for (unsigned t = 0; t < 3; t++) {
		timerRun(t, 0, a, b);
		timerRun(t, 1, a, b);
	}
}

static uint8_t timerRead(unsigned reg) {
	unsigned const t = reg < 0x40 ? (reg - 0x30) >> 3 : 2;
	const struct PmTimer* const timer = &M.timers[t];
	switch (reg & 7) {
	case 0:
		return timer->ctrlLo;
	case 1:
		return timer->ctrlHi;
	case 2:
		return (uint8_t) timer->preset;
	case 3:
		return (uint8_t) (timer->preset >> 8);
	case 4:
		return (uint8_t) timer->pivot;
	case 5:
		return (uint8_t) (timer->pivot >> 8);
	case 6:
		return (uint8_t) timer->count;
	default:
		return (uint8_t) (timer->count >> 8);
	}
}

// Writing 1 to a control's bit 1 loads its half from the preset (the whole counter in 16-bit mode: MAME loads
// only the low byte, but the documents say the low half's settings rule the 16-bit counter)
static void timerWrite(unsigned reg, uint8_t data) {
	unsigned const t = reg < 0x40 ? (reg - 0x30) >> 3 : 2;
	struct PmTimer* const timer = &M.timers[t];
	switch (reg & 7) {
	case 0:
		timer->ctrlLo = data & 0x8d;
		if (data & 2) {
			timer->count = sixteen(timer) ? timer->preset : (uint16_t) ((timer->count & 0xff00) | (timer->preset & 0xff));
		}
		break;
	case 1:
		timer->ctrlHi = data & 0x0d;
		if (data & 2) {
			timer->count = (uint16_t) ((timer->count & 0xff) | (timer->preset & 0xff00));
		}
		break;
	case 2:
		timer->preset = (uint16_t) ((timer->preset & 0xff00) | data);
		break;
	case 3:
		timer->preset = (uint16_t) ((timer->preset & 0xff) | data << 8);
		break;
	case 4:
		timer->pivot = (uint16_t) ((timer->pivot & 0xff00) | data);
		break;
	case 5:
		timer->pivot = (uint16_t) ((timer->pivot & 0xff) | data << 8);
		break;
	default:
		break; // the counters are read only
	}
}

// ---- The EEPROM: a 24C64-like 8 KiB I2C memory on the I/O port's bits 2 (data) and 3 (clock), both lines
// pulled up. Its device byte is 1010xxx and a read/write bit; two address bytes (13 bits) follow; writes wrap in
// 32-byte pages, reads run on through the whole memory. A write completes at once.

// EE_READING: the device byte asked for a read, and its acknowledge is under way
enum { EE_IDLE, EE_DEVICE, EE_ADDRESS_HIGH, EE_ADDRESS_LOW, EE_WRITE, EE_READING, EE_READ };

static void eepromLines(uint8_t scl, uint8_t sda) {
	struct PmEeprom* const e = &M.eeprom;
	uint8_t const oldScl = e->scl, oldSda = e->sda;
	e->scl = scl, e->sda = sda;
	if (oldScl && scl) {
		if (oldSda && !sda) { // start
			e->state = EE_DEVICE, e->bit = 0, e->shift = 0, e->out = 1;
		} else if (!oldSda && sda) { // stop
			e->state = EE_IDLE, e->out = 1;
		}
		return;
	}
	if (e->state == EE_IDLE) {
		return;
	}
	uint8_t const line = sda & e->out;
	if (!oldScl && scl) { // rising: the bit is read
		e->bit++;
		if (e->state == EE_READ) {
			if (e->bit == 9) {
				e->acked = !line;
			}
		} else if (e->bit <= 8) {
			e->shift = (uint8_t) (e->shift << 1 | line);
		}
		return;
	}
	if (oldScl && !scl) { // falling: the slave changes its output
		if (e->state == EE_READ) {
			if (e->bit < 8) {
				e->out = e->current >> (7 - e->bit) & 1;
			} else if (e->bit == 8) {
				e->out = 1;
			} else if (e->acked) {
				e->address = (e->address + 1) & (PM_EEPROM_SIZE - 1);
				e->current = e->data[e->address];
				e->out = e->current >> 7;
				e->bit = 0;
			} else {
				e->state = EE_IDLE, e->out = 1;
			}
			return;
		}
		if (e->bit == 8) {
			bool ack = true;
			switch (e->state) {
			case EE_DEVICE:
				if ((e->shift & 0xf0) != 0xa0) {
					ack = false;
					e->state = EE_IDLE;
				} else {
					e->state = e->shift & 1 ? EE_READING : EE_ADDRESS_HIGH;
				}
				break;
			case EE_ADDRESS_HIGH:
				e->address = (uint16_t) ((e->shift & 0x1f) << 8 | (e->address & 0xff));
				e->state = EE_ADDRESS_LOW;
				break;
			case EE_ADDRESS_LOW:
				e->address = (uint16_t) ((e->address & 0x1f00) | e->shift);
				e->state = EE_WRITE;
				break;
			default:
				e->data[e->address] = e->shift;
				e->address = (uint16_t) ((e->address & 0x1fe0) | ((e->address + 1) & 0x1f));
				pm.eepromWrites++;
				break;
			}
			e->out = ack ? 0 : 1;
		} else if (e->bit >= 9) {
			e->out = 1;
			e->bit = 0;
			e->shift = 0;
			if (e->state == EE_READING) {
				e->state = EE_READ;
				e->current = e->data[e->address];
				e->out = e->current >> 7;
			}
		}
	}
}

// ---- The infrared link (PM_I_O_Port: an unmodulated diode transceiver). With another console at the other
// end (src/link.h), this one's LED (the port's bit 1 driven high) lights the other's receiver, which reads 1
// on bit 0 while the light is on and its disable (bit 5 driven high) is off; it interrupts (0x0F) as its
// output rises (PM_Bios: latched on the rising edge). Whether a console's receiver sees its own LED, and the
// receiver's polarity, are unmeasured (docs/OPEN.md). The link is looked at every IR_LOOK states (less than
// the light's delay, so two consoles never wait on each other) for all that changes before the next look, which then comes in at the state it arrives, so it's the same every time.
// With nothing at the other end the receiver reads 0, as MAME's does.

enum { IR_LOOK = PM_IR_STATES / 2 };

static uint64_t irNow(void) {
	return M.time / PM_TICKS_PER_STATE;
}

static bool irEnabled(void) {
	return !(M.reg[0x60] & M.reg[0x61] & 0x20);
}

static void irOutput(void) {
	uint8_t const rx = M.ir.light && irEnabled();
	if (rx && !M.ir.rx) {
		pmIrqRaise(0x2a, 0x80);
	}
	M.ir.rx = rx;
}

static void irLook(bool listening) {
	uint64_t const now = irNow();
	pcktLink->progress(pcktLink->context, now);
	if (now >= M.ir.checkAt) {
		M.ir.checkAt = (now / IR_LOOK + 1) * IR_LOOK;
		struct ArqCableEvent e;
		while (pcktLink->receive(pcktLink->context, M.ir.checkAt, listening, &e)) {
			if (e.kind != ARQ_CABLE_LINE) {
				continue;
			}
			if (M.ir.queued == sizeof M.ir.queue / sizeof *M.ir.queue) {
				M.ir.light = M.ir.queue[0].value; // more changes than a look can hold: the oldest goes now
				memmove(M.ir.queue, M.ir.queue + 1, --M.ir.queued * sizeof *M.ir.queue);
			}
			M.ir.queue[M.ir.queued++] = e;
		}
	}
	unsigned taken = 0;
	while (taken < M.ir.queued && M.ir.queue[taken].arrive <= now) {
		M.ir.light = M.ir.queue[taken++].value;
		irOutput();
	}
	if (taken) {
		M.ir.queued = (uint8_t) (M.ir.queued - taken);
		memmove(M.ir.queue, M.ir.queue + taken, M.ir.queued * sizeof *M.ir.queue);
	}
}

// Before each instruction, with a console at the other end. A receiver that's off only takes what's already
// come (its output is 0 whatever the light); turned on, it first looks for all that came by then.
static void irStep(void) {
	if (irNow() >= M.ir.checkAt || (M.ir.queued && M.ir.queue[0].arrive <= irNow())) {
		irLook(irEnabled());
	}
}

static void irLed(void) {
	uint8_t const led = (M.reg[0x60] & M.reg[0x61] & 0x02) != 0;
	if (pcktLink && led != M.ir.led) {
		struct ArqCableEvent const e = { irNow() + PM_IR_STATES, ARQ_CABLE_LINE, led, 0 };
		pcktLink->send(pcktLink->context, irNow(), &e);
	}
	M.ir.led = led;
}

// The I/O port (PM_I_O_Port): 0x60 picks each bit's direction (1 out), 0x61 is the latch and what's read. Bit
// 0 the IR receiver, 1 the IR transmitter, 2 and 3 the EEPROM, 4 the rumble motor, 5 the IR receiver's disable,
// 6 reads 1.
static void ioUpdate(void) {
	uint8_t const dir = M.reg[0x60], data = M.reg[0x61];
	uint8_t const scl = dir & 8 ? data >> 3 & 1 : 1;
	uint8_t const sda = dir & 4 ? data >> 2 & 1 : 1;
	eepromLines(scl, sda);
	M.rumble = (dir & data & 0x10) != 0;
	pm.rumbled |= M.rumble;
	irLed();
	if (pcktLink) {
		if (irEnabled() && !M.ir.on) {
			M.ir.checkAt = 0; // just turned on: look now for all that came by this state
			irLook(true);
		}
		M.ir.on = irEnabled();
		irOutput();
	}
}

static uint8_t ioRead(void) {
	uint8_t const dir = M.reg[0x60];
	uint8_t const sda = M.eeprom.sda & M.eeprom.out;
	uint8_t const input = (uint8_t) (0x20 | sda << 2 | M.eeprom.scl << 3 | M.ir.rx);
	return (uint8_t) ((M.reg[0x61] & dir) | (input & ~dir) | 0x40);
}

// ---- The registers (PM_Registers). Those it lists and doesn't give a use are kept as written; the others
// read open bus.

static bool registerExists(unsigned reg) {
	return reg <= 0x02 || (reg >= 0x08 && reg <= 0x0b) || reg == 0x10 || (reg >= 0x18 && reg <= 0x1d) ||
		(reg >= 0x20 && reg <= 0x2a) || (reg >= 0x30 && reg <= 0x41) || (reg >= 0x44 && reg <= 0x55) ||
		(reg >= 0x60 && reg <= 0x62) || reg == 0x70 || reg == 0x71 || (reg >= 0x80 && reg <= 0x8f) ||
		(reg >= 0xf0 && reg <= 0xf7) || reg >= 0xfe;
}

static uint8_t registerRead(unsigned reg) {
	if (!registerExists(reg)) {
		return M.bus;
	}
	switch (reg) {
	case 0x09:
		return (uint8_t) M.seconds;
	case 0x0a:
		return (uint8_t) (M.seconds >> 8);
	case 0x0b:
		return (uint8_t) (M.seconds >> 16);
	case 0x10:
		return M.reg[reg] & 0x1f; // bit 5 set: the battery is low
	case 0x1b:
	case 0x1d:
		return M.timers[reg == 0x1b ? 1 : 2].osc;
	case 0x30 ... 0x3f:
	case 0x48 ... 0x4f:
		return timerRead(reg);
	case 0x41:
		return M.hz256;
	case 0x52:
		return (uint8_t) ~M.keys;
	case 0x53:
		return 0; // CARD_N low: a cartridge is in
	case 0x61:
		return ioRead();
	case 0x80 ... 0x8f:
		return pmPrcRead(reg);
	case 0xfe:
	case 0xff:
		return pmLcdRead(reg);
	default:
		return M.reg[reg];
	}
}

static void registerWrite(unsigned reg, uint8_t data) {
	if (!registerExists(reg)) {
		return;
	}
	switch (reg) {
	case 0x08: // the second counter: bit 0 enable, bit 1 reset
		if (data & 2) {
			M.seconds = 0;
		}
		M.reg[reg] = data & 1;
		break;
	case 0x09 ... 0x0b:
	case 0x41:
	case 0x52:
	case 0x53:
		break;
	case 0x18:
	case 0x19:
	case 0x1a:
	case 0x1c:
		M.reg[reg] = data;
		if (reg != 0x19) {
			M.timers[(reg - 0x18) >> 1].scale = data;
		}
		soundLevel();
		break;
	case 0x1b:
	case 0x1d:
		M.timers[reg == 0x1b ? 1 : 2].osc = data & 3;
		soundLevel();
		break;
	case 0x20 ... 0x22:
	case 0x23 ... 0x26:
		M.reg[reg] = data & (reg == 0x22 ? 0x03 : reg == 0x24 ? 0x3f : reg == 0x26 ? 0xf7 : 0xff);
		pmIrqUpdate();
		break;
	case 0x27 ... 0x2a:
		M.reg[reg] &= (uint8_t) ~data;
		pmIrqUpdate();
		break;
	case 0x30 ... 0x3f:
	case 0x48 ... 0x4f:
		timerWrite(reg, data);
		soundLevel();
		break;
	case 0x40: // the 256 Hz timer: bit 0 enable, bit 1 reset
		if (data & 2) {
			M.hz256 = 0;
		}
		M.reg[reg] = data & 1;
		break;
	case 0x60:
	case 0x61:
		M.reg[reg] = data;
		ioUpdate();
		break;
	case 0x70:
	case 0x71:
		M.reg[reg] = data;
		soundLevel();
		break;
	case 0x80 ... 0x8f:
		pmPrcWrite(reg, data);
		break;
	case 0xfe:
	case 0xff:
		pmLcdWrite(reg, data);
		break;
	default:
		M.reg[reg] = data;
		break;
	}
}

// ---- The bus (PM_Memory): the BIOS, RAM, the registers, then the cartridge, whose 21-bit bus mirrors it
// through the rest of the 24-bit space. Past the end of a ROM that isn't a power of two, open bus.

static uint8_t cartridge(uint32_t address) {
	uint32_t const offset = address & 0x1fffff & pm.romMask;
	return offset < pm.romSize ? pm.rom[offset] : M.bus;
}

static uint8_t pmRead(uint32_t address) {
	uint8_t data;
	if (address < 0x1000) {
		data = pm.bios[address];
	} else if (address < 0x2000) {
		data = M.ram[address - 0x1000];
	} else if (address < 0x2100) {
		data = registerRead(address & 0xff);
	} else {
		data = cartridge(address);
	}
	M.bus = data;
	return data;
}

static void pmWrite(uint32_t address, uint8_t data) {
	PM_TRACE(pmTraceWrite(address, data));
	M.bus = data;
	if (address >= 0x1000 && address < 0x2000) {
		M.ram[address - 0x1000] = data;
	} else if (address >= 0x2000 && address < 0x2100) {
		registerWrite(address & 0xff, data);
	}
}

uint8_t pmPeek(uint32_t address) {
	address &= 0xffffff;
	if (address < 0x1000) {
		return pm.bios[address];
	}
	if (address < 0x2000) {
		return M.ram[address - 0x1000];
	}
	if (address < 0x2100) {
		return 0;
	}
	return cartridge(address);
}

// ---- Time. The 256 Hz timer and the second counter count the 32768 Hz oscillator's 128 and 32768 periods
// (15625 and 4000000 states); the PRC's counter steps each PM_PRC_STATES.

#define HZ256_TICKS (128u * PM_OSC2_TICKS)
#define SECOND_TICKS (32768ull * PM_OSC2_TICKS)

static void hz256Tick(void) {
	if (!(M.reg[0x40] & 1)) {
		return;
	}
	uint8_t const count = ++M.hz256;
	uint8_t flags = 0;
	if (!(count & 7)) {
		flags |= 0x20; // 32 Hz
	}
	if (!(count & 0x1f)) {
		flags |= 0x10; // 8 Hz
	}
	if (!(count & 0x7f)) {
		flags |= 0x08; // 2 Hz
	}
	if (!count) {
		flags |= 0x04; // 1 Hz
	}
	if (flags) {
		pmIrqRaise(0x28, flags);
	}
}

static uint64_t nextMultiple(uint64_t time, uint64_t period) {
	return (time / period + 1) * period;
}

static void pmAdvance(uint64_t until) {
	while (M.time < until) {
		uint64_t const hz256 = nextMultiple(M.time, HZ256_TICKS);
		uint64_t const second = nextMultiple(M.time, SECOND_TICKS);
		uint64_t next = until;
		next = next < M.prcNext ? next : M.prcNext;
		next = next < hz256 ? next : hz256;
		next = next < second ? next : second;
		timersRun(M.time, next);
		soundTo(next);
		M.time = next;
		if (next == hz256) {
			hz256Tick();
		}
		if (next == second && (M.reg[0x08] & 1)) {
			M.seconds = (M.seconds + 1) & 0xffffff;
		}
		if (next == M.prcNext) {
			M.prcNext += (uint64_t) PM_PRC_STATES * PM_TICKS_PER_STATE;
			pmPrcStep();
		}
	}
}

// ---- The machine

bool pmLoad(const uint8_t* rom, size_t romSize, const uint8_t* bios, size_t biosSize) {
	if (!rom || !romSize || romSize > 0x200000 || !bios || biosSize != sizeof pm.bios) {
		return false;
	}
	pmUnload();
	memset(&pm, 0, sizeof pm);
	pm.rom = malloc(romSize);
	if (!pm.rom) {
		return false;
	}
	memcpy(pm.rom, rom, romSize);
	pm.romSize = romSize;
	pm.romMask = 1;
	while (pm.romMask < romSize) {
		pm.romMask <<= 1;
	}
	pm.romMask--;
	memcpy(pm.bios, bios, sizeof pm.bios);
	memset(M.eeprom.data, 0xff, sizeof M.eeprom.data);
	return true;
}

void pmUnload(void) {
	free(pm.rom);
	pm.rom = NULL;
	pm.romSize = 0;
}

// ---- The view a frontend reads as the console's RAM (pm.view)

static void viewRefresh(void) {
	memcpy(pm.view, M.ram, sizeof M.ram);
	for (unsigned reg = 0; reg < 0x100; reg++) {
		// The LCD controller's data port moves its column when read, so it shows what was last written
		pm.view[0x1000 + reg] = reg == 0xff ? M.reg[reg] : registerRead(reg);
	}
	memset(pm.view + 0x1100, 0xff, sizeof pm.view - 0x1100);
}

// What the console keeps, from the machine as it runs: nothing until a game has set the clock
static void consoleKeep(void) {
	if (M.reg[0x02] & 2) {
		M.console.seconds = M.seconds;
		M.console.control = M.reg[0x08];
		memcpy(M.console.record, M.eeprom.data + PM_EEPROM_SIZE - 10, 10);
		M.console.pending = 1;
	}
}

// The BIOS hands over to the game: the console's memory as it was when it went to sleep
static void consoleWake(void) {
	M.seconds = M.console.seconds & 0xffffff;
	M.reg[0x08] = M.console.control & 1;
	M.reg[0x02] |= 2;
	memcpy(M.eeprom.data + PM_EEPROM_SIZE - 10, M.console.record, 10);
	M.console.pending = 0;
}

void pmPower(void) {
	// What the console keeps
	consoleKeep();
	struct PmConsole const console = M.console;
	struct PmEeprom const eeprom = M.eeprom;
	memset(&M, 0, sizeof M);
	M.console = console;
	M.eeprom = eeprom;
	M.eeprom.state = EE_IDLE, M.eeprom.out = 1, M.eeprom.scl = 1, M.eeprom.sda = 1;
	M.prcNext = (uint64_t) PM_PRC_STATES * PM_TICKS_PER_STATE;
	M.reg[0x60] = 0, M.reg[0x61] = 0;
	pmPrcPower();
	pm.soundFrames = 0;
	s1c88Power();
	viewRefresh();
}

void pmRunFrame(uint16_t keys) {
	// A frontend's writes to the RAM it sees (cheats)
	memcpy(M.ram, pm.view, sizeof M.ram);
	// Keys interrupt when pressed (PM_Bios: latched on the rising edge), and so does the shock sensor when it
	// closes (PM_IRQs: 0x202A bit 6)
	uint8_t const pressed = (uint8_t) keys & (uint8_t) ~M.keys;
	M.keys = (uint8_t) keys;
	if (pressed) {
		pmIrqRaise(0x29, pressed);
	}
	uint8_t const shake = (keys & PM_SHAKE) != 0;
	if (shake && !M.shake) {
		pmIrqRaise(0x2a, 0x40);
	}
	M.shake = shake;
	pm.frameDone = false;
	pm.soundFrames = 0;
	pm.rumbled = M.rumble;
	while (!pm.frameDone) {
		if (M.time < M.stallUntil) {
			// The PRC has the bus
			uint64_t const until = M.stallUntil < M.prcNext ? M.stallUntil : M.prcNext;
			pmAdvance(until);
			continue;
		}
		if (M.console.pending && M.cpu.pc == 0x2102) {
			consoleWake();
		}
		if (pcktLink) {
			irStep();
		}
		PM_TRACE(pmTraceBoundary());
		s1c88Instruction();
	}
	pmLcdPicture();
	viewRefresh();
}

// ---- The console's memory: "PMCN", the second counter (4 bytes), its control, whether the clock was set,
// two spare bytes, the time it was saved (8), the EEPROM's last ten bytes and two spare, little-endian

static const uint8_t consoleTag[4] = { 'P', 'M', 'C', 'N' };

static void put(uint8_t* at, uint64_t v, unsigned bytes) {
	for (unsigned i = 0; i < bytes; i++) {
		at[i] = (uint8_t) (v >> 8 * i);
	}
}

static uint64_t get(const uint8_t* at, unsigned bytes) {
	uint64_t v = 0;
	for (unsigned i = 0; i < bytes; i++) {
		v |= (uint64_t) at[i] << 8 * i;
	}
	return v;
}

void pmConsoleSave(uint8_t* data, int64_t now) {
	// From the machine if a game has set the clock, else what is still to be put back
	struct PmConsole const kept = M.console;
	consoleKeep();
	struct PmConsole const c = M.console;
	M.console = kept;
	memset(data, 0, PM_CONSOLE_SIZE);
	memcpy(data, consoleTag, 4);
	if (c.pending) {
		put(data + 4, c.seconds, 4);
		data[8] = c.control;
		data[9] = 1;
		memcpy(data + 20, c.record, 10);
	}
	put(data + 12, (uint64_t) now, 8);
}

bool pmConsoleLoad(const uint8_t* data, size_t size, int64_t now) {
	if (size != PM_CONSOLE_SIZE || memcmp(data, consoleTag, 4)) {
		return false;
	}
	memset(&M.console, 0, sizeof M.console);
	if (data[9]) {
		M.console.seconds = (uint32_t) get(data + 4, 4) & 0xffffff;
		M.console.control = data[8] & 1;
		memcpy(M.console.record, data + 20, 10);
		M.console.pending = 1;
		int64_t const saved = (int64_t) get(data + 12, 8);
		if (M.console.control && now > saved) {
			M.console.seconds = (uint32_t) ((M.console.seconds + (uint64_t) (now - saved)) & 0xffffff);
		}
	}
	return true;
}

void pmConsoleClear(void) {
	memset(&M.console, 0, sizeof M.console);
	M.reg[0x02] &= (uint8_t) ~2;
}

// ---- States: the machine as it is

size_t pmStateSize(void) {
	return sizeof M;
}

void pmStateSave(uint8_t* data) {
	memcpy(data, &M, sizeof M);
}

bool pmStateLoad(const uint8_t* data, size_t size) {
	if (size < sizeof M) {
		return false;
	}
	memcpy(&M, data, sizeof M);
	s1c88Loaded();
	// A crafted state's fields that index or shift brought into range
	M.lcd.page %= 9;
	M.lcd.savedColumn = M.lcd.savedColumn > 131 ? 131 : M.lcd.savedColumn;
	M.lcd.column = M.lcd.column > 132 ? 132 : M.lcd.column;
	M.eeprom.address &= PM_EEPROM_SIZE - 1;
	if (M.eeprom.state > EE_READ) {
		M.eeprom.state = EE_IDLE;
	}
	if (M.prcCount < 1 || M.prcCount > 0x41) {
		M.prcCount = 1;
	}
	if (M.soundAt < sampleEnd(M.soundSample) || M.soundAt > sampleEnd(M.soundSample + 1)) {
		M.soundAt = sampleEnd(M.soundSample);
		M.soundSum = 0;
	}
	pm.soundFrames = 0;
	pmIrqUpdate();
	viewRefresh();
	return true;
}
