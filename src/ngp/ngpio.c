/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"

#include <string.h>

// ares's ngp/cpu: the CPU chip's registers (io.cpp), its ports' pins (ports.cpp), timers (timers.cpp),
// serial channels (serial.cpp), A/D converter (adc.cpp), clock (rtc.cpp) and watchdog (watchdog.cpp).
// ares models the TMP95C061's, which the console's custom chip is closest to.

#define M (ngp.m)
#define BIT(x, n) ((unsigned) ((x) >> (n)) & 1u)

#define CPU_FREQUENCY 6144000

// ---- timers.cpp

static void t4CaptureA(void);
static void t4CaptureB(void);
static void t5CaptureA(void);
static void t5CaptureB(void);
static void t4Clock(void);
static void t5Clock(void);
static void t01ClockT0(void);
static void t01ClockT1(void);
static void t23ClockT2(void);
static void t23ClockT3(void);

static void setTo1(bool value) {
	M.to1 = value;
}

static void setTo3(bool value) {
	if (M.to3 == value) {
		return;
	}
	M.to3 = value;
	if (value) {
		ngpApuSettle();
		M.apu.irqLine = 1;
		ngp.z80Changes++;
	}
}

static void setFf1(bool value) {
	if (M.t4.captureMode == 3 && M.ff1.output == 0 && value == 1) {
		t4CaptureA();
	}
	if (M.t4.captureMode == 3 && M.ff1.output == 1 && value == 0) {
		t4CaptureB();
	}
	M.ff1.output = value;
	setTo1(value);
}

static void setFf3(bool value) {
	M.ff3.output = value;
	setTo3(value);
}

static void setFf4(bool value) {
	M.ff4.output = value;
	M.to4 = value;
}

static void setFf5(bool value) {
	M.ff5.output = value;
	M.to5 = value;
}

static void setFf6(bool value) {
	M.ff6.output = value;
	M.to6 = value;
}

void ngpSetTi0(bool value) {
	if (M.ti0 == value) {
		return;
	}
	M.ti0 = value;
	if (M.t0.mode == 0 && value) {
		ngpPeripheralsFlush();
		t01ClockT0();
		ngp.pendingBound = ngpClocksToEvent();
	}
}

static void setTi4(bool value) {
	if (M.ti4 == value) {
		return;
	}
	M.ti4 = value;
	if (M.t4.captureMode == 1 && value) {
		t4CaptureA();
	}
	if (M.t4.captureMode == 2 && value) {
		t4CaptureA();
	}
	if (M.t4.captureMode == 2 && !value) {
		t4CaptureB();
	}
	if (M.t4.mode == 0 && value) {
		t4Clock();
	}
}

static void setTi5(bool value) {
	if (M.ti5 == value) {
		return;
	}
	M.ti5 = value;
	if (M.t4.captureMode == 1 && value) {
		t4CaptureA();
	}
}

// TI6 and TI7: ares's, though no pin it models drives them (PB4 and PB5 are never written)
static __attribute__((unused)) void setTi6(bool value) {
	if (M.ti6 == value) {
		return;
	}
	M.ti6 = value;
	if (M.t5.captureMode == 1 && value) {
		t5CaptureA();
	}
	if (M.t5.captureMode == 2 && value) {
		t5CaptureA();
	}
	if (M.t5.captureMode == 2 && !value) {
		t5CaptureB();
	}
	if (M.t5.mode == 0 && value) {
		t5Clock();
	}
}

static __attribute__((unused)) void setTi7(bool value) {
	if (M.ti7 == value) {
		return;
	}
	M.ti7 = value;
	if (M.t5.captureMode == 1 && value) {
		t5CaptureB();
	}
}

// The prescaler counts the CPU chip's clock and clocks the timers where its bits 6, 8, 10 and 14 fall
// (T1, T4, T16, T256). ares counts clock by clock; here it goes from fall to fall, which is the same.
void ngpPrescalerStep(uint32_t clocks) {
	if (!M.prescalerEnable) {
		return;
	}
	while (clocks) {
		uint32_t const toFall = 128 - (M.prescalerCounter & 127);
		if (clocks < toFall) {
			M.prescalerCounter += clocks;
			return;
		}
		M.prescalerCounter += toFall;
		clocks -= toFall;
		uint32_t const counter = M.prescalerCounter;
		// T1 (64)
		if (M.t0.mode == 1) t01ClockT0();
		if (M.t1.mode == 1) t01ClockT1();
		if (M.t2.mode == 1) t23ClockT2();
		if (M.t3.mode == 1) t23ClockT3();
		if (M.t4.mode == 1) t4Clock();
		if (M.t5.mode == 1) t5Clock();
		// T4 (256)
		if (counter & 0x1ff) {
			continue;
		}
		if (M.t0.mode == 2) t01ClockT0();
		if (M.t2.mode == 2) t23ClockT2();
		if (M.t4.mode == 2) t4Clock();
		if (M.t5.mode == 2) t5Clock();
		// T16 (1024)
		if (counter & 0x7ff) {
			continue;
		}
		if (M.t0.mode == 3) t01ClockT0();
		if (M.t1.mode == 2) t01ClockT1();
		if (M.t2.mode == 3) t23ClockT2();
		if (M.t3.mode == 2) t23ClockT3();
		if (M.t4.mode == 3) t4Clock();
		if (M.t5.mode == 3) t5Clock();
		// T256 (16384)
		if (counter & 0x7fff) {
			continue;
		}
		if (M.t1.mode == 3) t01ClockT1();
		if (M.t3.mode == 3) t23ClockT3();
	}
}

static void t0Disable(void) {
	M.t0.counter = 0;
	ngpInterruptLower(NGP_INTT0);
}

static void t1Disable(void) {
	M.t1.counter = 0;
	ngpInterruptLower(NGP_INTT1);
}

static void t2Disable(void) {
	M.t2.counter = 0;
	ngpInterruptLower(NGP_INTT2);
}

static void t3Disable(void) {
	M.t3.counter = 0;
	ngpInterruptLower(NGP_INTT3);
}

static void t01ClockT0(void) {
	if (!M.t0.enable) {
		return;
	}
	switch (M.t01.mode & 3) {
	case 0:
		++M.t0.counter;
		if (M.t0.counter == M.t0.compare) {
			ngpInterruptTrigger(NGP_INTT0);
			M.t0.counter = 0;
			if (M.ff1.source == 0 && M.ff1.invert) {
				setFf1(!M.ff1.output);
			}
			if (M.t1.mode == 0) {
				t01ClockT1();
			}
		}
		break;
	case 1: {
		if (!++M.t0.counter) {
			++M.t1.counter;
		}
		bool const matchT0 = M.t0.counter == M.t0.compare;
		bool const matchT1 = M.t1.counter == M.t1.compare;
		if (matchT0 && matchT1) {
			ngpInterruptTrigger(NGP_INTT1);
			M.t0.counter = 0;
			M.t1.counter = 0;
			if (M.ff1.invert) {
				setFf1(!M.ff1.output);
			}
		}
		break;
	}
	case 2: {
		++M.t0.counter;
		bool const matchT0 = M.t0.counter == M.t0.compare;
		bool const matchT1 = M.t0.counter == M.t1.compare;
		if (matchT0 || matchT1) {
			if (M.ff1.invert) {
				setFf1(!M.ff1.output);
			}
		}
		if (matchT0) {
			ngpInterruptTrigger(NGP_INTT0);
		}
		if (matchT1) {
			ngpInterruptTrigger(NGP_INTT1);
			M.t0.counter = 0;
			if (M.t01.bufferEnable) {
				M.t0.compare = M.t01.bufferCompare;
			}
		}
		break;
	}
	case 3: {
		++M.t0.counter;
		if (M.t01.pwm == 1) M.t0.counter &= 0x3f;
		if (M.t01.pwm == 2) M.t0.counter &= 0x7f;
		bool const matchT0 = M.t0.counter == M.t0.compare;
		bool const matchPwm = M.t0.counter == 0;
		if (matchT0 || matchPwm) {
			ngpInterruptTrigger(NGP_INTT0);
			M.t0.counter = 0;
			if (M.t01.bufferEnable) {
				M.t0.compare = M.t01.bufferCompare;
			}
			if (M.ff1.invert) {
				setFf1(!M.ff1.output);
			}
		}
		break;
	}
	}
}

static void t01ClockT1(void) {
	if (!M.t1.enable) {
		return;
	}
	if (M.t01.mode == 0 || M.t01.mode == 3) {
		++M.t1.counter;
		if (M.t1.counter == M.t1.compare) {
			ngpInterruptTrigger(NGP_INTT1);
			M.t1.counter = 0;
			if (M.ff1.source == 1 && M.ff1.invert) {
				setFf1(!M.ff1.output);
			}
		}
	}
}

static void t23ClockT2(void) {
	if (!M.t2.enable) {
		return;
	}
	switch (M.t23.mode & 3) {
	case 0:
		++M.t2.counter;
		if (M.t2.counter == M.t2.compare) {
			ngpInterruptTrigger(NGP_INTT2);
			M.t2.counter = 0;
			if (M.ff3.source == 0 && M.ff3.invert) {
				setFf3(!M.ff3.output);
			}
			if (M.t3.mode == 0) {
				t23ClockT3();
			}
		}
		break;
	case 1: {
		if (!++M.t2.counter) {
			++M.t3.counter;
		}
		bool const matchT2 = M.t2.counter == M.t2.compare;
		bool const matchT3 = M.t3.counter == M.t3.compare;
		if (matchT2 && matchT3) {
			ngpInterruptTrigger(NGP_INTT3);
			M.t2.counter = 0;
			M.t3.counter = 0;
			if (M.ff3.invert) {
				setFf3(!M.ff3.output);
			}
		}
		break;
	}
	case 2: {
		++M.t2.counter;
		bool const matchT2 = M.t2.counter == M.t2.compare;
		bool const matchT3 = M.t2.counter == M.t3.compare;
		if (matchT2 || matchT3) {
			if (M.ff3.invert) {
				setFf3(!M.ff3.output);
			}
		}
		if (matchT2) {
			ngpInterruptTrigger(NGP_INTT2);
		}
		if (matchT3) {
			ngpInterruptTrigger(NGP_INTT3);
			M.t3.counter = 0; // ares's (timer 0 and 1's mode 2 clears timer 0's here)
			if (M.t23.bufferEnable) {
				M.t2.compare = M.t23.bufferCompare;
			}
		}
		break;
	}
	case 3: {
		++M.t2.counter;
		if (M.t23.pwm == 1) M.t2.counter &= 0x3f;
		if (M.t23.pwm == 2) M.t2.counter &= 0x7f;
		bool const matchT2 = M.t2.counter == M.t2.compare;
		bool const matchPwm = M.t2.counter == 0;
		if (matchT2 || matchPwm) {
			ngpInterruptTrigger(NGP_INTT2);
			M.t2.counter = 0;
			if (M.t23.bufferEnable) {
				M.t2.compare = M.t23.bufferCompare;
			}
			if (M.ff3.invert) {
				setFf3(!M.ff3.output);
			}
		}
		break;
	}
	}
}

static void t23ClockT3(void) {
	if (!M.t3.enable) {
		return;
	}
	if (M.t23.mode == 0 || M.t23.mode == 3) {
		++M.t3.counter;
		if (M.t3.counter == M.t3.compare) {
			ngpInterruptTrigger(NGP_INTT3);
			M.t3.counter = 0;
			if (M.ff3.source == 1 && M.ff3.invert) {
				setFf3(!M.ff3.output);
			}
		}
	}
}

static void t4Disable(void) {
	M.t4.counter = 0;
	ngpInterruptLower(NGP_INTTR4);
	ngpInterruptLower(NGP_INTTR5);
}

static void t4CaptureA(void) {
	M.t4.captureA = M.t4.counter;
	if (M.ff4.flipOnCaptureA) {
		setFf4(!M.ff4.output);
	}
}

static void t4CaptureB(void) {
	M.t4.captureB = M.t4.counter;
	if (M.ff4.flipOnCaptureB) {
		setFf4(!M.ff4.output);
	}
	if (M.ff5.flipOnCaptureB) {
		setFf5(!M.ff5.output);
	}
}

static void t4Clock(void) {
	if (!M.t4.enable) {
		return;
	}
	++M.t4.counter;
	if (M.t4.counter == M.t4.compareA) {
		ngpInterruptTrigger(NGP_INTTR4);
		if (M.ff4.flipOnCompareA) {
			setFf4(!M.ff4.output);
		}
	}
	if (M.t4.counter == M.t4.compareB) {
		ngpInterruptTrigger(NGP_INTTR5);
		if (M.ff4.flipOnCompareB) {
			setFf4(!M.ff4.output);
		}
		if (M.ff5.flipOnCompareB) {
			setFf5(!M.ff5.output);
		}
		if (M.t4.bufferEnable) {
			M.t4.compareA = M.t4.bufferCompare;
		}
		if (M.t4.clearOnCompareB) {
			M.t4.counter = 0;
		}
	}
}

static void t5Disable(void) {
	M.t5.counter = 0;
	ngpInterruptLower(NGP_INTTR6);
	ngpInterruptLower(NGP_INTTR7);
}

static void t5CaptureA(void) {
	M.t5.captureA = M.t5.counter;
	if (M.ff6.flipOnCaptureA) {
		setFf6(!M.ff6.output);
	}
}

static void t5CaptureB(void) {
	M.t5.captureB = M.t5.counter;
	if (M.ff6.flipOnCaptureB) {
		setFf6(!M.ff6.output);
	}
}

static void t5Clock(void) {
	if (!M.t5.enable) {
		return;
	}
	++M.t5.counter;
	if (M.t5.counter == M.t5.compareA) {
		ngpInterruptTrigger(NGP_INTTR6);
		if (M.ff6.flipOnCompareA) {
			setFf6(!M.ff6.output);
		}
	}
	if (M.t5.counter == M.t5.compareB) {
		ngpInterruptTrigger(NGP_INTTR7);
		if (M.ff6.flipOnCompareB) {
			setFf6(!M.ff6.output);
		}
		if (M.t5.bufferEnable) {
			M.t5.compareA = M.t5.bufferCompare;
		}
		if (M.t5.clearOnCompareB) {
			M.t5.counter = 0;
		}
	}
}

// ---- ports.cpp: writing a pin set as an output drives what it's wired to

static bool pinRead(struct NgpPin const* p) {
	return p->latch;
}

static bool pa1Read(void) {
	return M.pa[1].flow != 0 ? M.ti0 : M.pa[1].latch;
}

static void pa1Write(bool value) {
	M.pa[1].latch = value;
	if (M.pa[1].flow == 1) {
		ngpSetTi0(value);
	}
}

static void pa2Write(bool value) {
	M.pa[2].latch = value;
	if (M.pa[2].flow == 1) {
		setTo1(value);
	}
}

static void pa3Write(bool value) {
	M.pa[3].latch = value;
	if (M.pa[3].flow == 1) {
		setTo3(value);
	}
}

static void pb0Write(bool value) {
	M.pb[0].latch = value;
	if (M.pb[0].flow == 1) {
		ngpInterruptSet(NGP_INT4, value);
		setTi4(value);
	}
}

static void pb1Write(bool value) {
	M.pb[1].latch = value;
	if (M.pb[1].flow == 1) {
		ngpInterruptSet(NGP_INT5, value);
		setTi5(value);
	}
}

// ---- adc.cpp, rtc.cpp, watchdog.cpp

// The A/D converter's channels all read 1023: channel 0 is the battery (below 528 the console won't boot)
void ngpAdcStep(uint32_t clocks) {
	if (!M.adc.busy) {
		return;
	}
	M.adc.counter += clocks;
	uint32_t const period = !M.adc.speed ? 160 : 320;
	if (M.adc.counter >= period) {
		M.adc.result[M.adc.channel & 3] = 1023;
		if (!M.adc.repeat) {
			M.adc.busy = 0;
		} else {
			M.adc.counter -= period;
		}
		M.adc.end = 1;
		ngpInterruptTrigger(NGP_INTAD);
	}
}

// ares's: the days of the month looked up by the day, and a year's ones digit never carries past 99
static uint8_t daysInMonth(void) {
	switch (M.rtc.day) {
	case 0x01: return 0x31;
	case 0x02: return (M.rtc.year & 3) == 0 ? 0x29 : 0x28;
	case 0x03: return 0x31;
	case 0x04: return 0x30;
	case 0x05: return 0x31;
	case 0x06: return 0x30;
	case 0x07: return 0x31;
	case 0x08: return 0x31;
	case 0x09: return 0x30;
	case 0x10: return 0x31;
	case 0x11: return 0x30;
	case 0x12: return 0x31;
	}
	return 0x31;
}

// A day on: the weekday, the day and what it carries into
static void rtcDay(void) {
	M.rtc.weekday++;
	if (M.rtc.weekday >= 7) M.rtc.weekday = 0;
	M.rtc.day++;
	if ((M.rtc.day & 15) >= 0x0a) M.rtc.day += 6;
	if (M.rtc.day <= daysInMonth()) return;
	M.rtc.day = 1;
	M.rtc.month++;
	if ((M.rtc.month & 15) >= 0x0a) M.rtc.month += 6;
	if (M.rtc.month <= 0x12) return;
	M.rtc.month = 1;
	M.rtc.year++;
	if ((M.rtc.year & 15) >= 0x0a) M.rtc.year += 6;
	// (ares tests the ones digit against 0x99, so the year never goes back to 0)
}

// A second on, and what it carries into
static void rtcSecond(void) {
	M.rtc.second++;
	if ((M.rtc.second & 15) <= 0x09) return;
	M.rtc.second += 6;
	if (M.rtc.second <= 0x59) return;
	M.rtc.second = 0;
	M.rtc.minute++;
	if ((M.rtc.minute & 15) <= 0x09) return;
	M.rtc.minute += 6;
	if (M.rtc.minute <= 0x59) return;
	M.rtc.minute = 0;
	M.rtc.hour++;
	if ((M.rtc.hour & 15) >= 0x0a) M.rtc.hour += 6;
	if (M.rtc.hour <= 0x23) return;
	M.rtc.hour = 0;
	rtcDay();
}

void ngpRtcStep(uint32_t clocks) {
	M.rtc.counter += clocks;
	while (M.rtc.counter >= CPU_FREQUENCY) {
		M.rtc.counter -= CPU_FREQUENCY;
		if (M.rtc.enable) {
			rtcSecond();
		}
	}
}

// Not ares's: the clock runs on, on the console's battery, for the seconds it was switched off (whole
// days a day at a time, up to a century)
void ngpRtcRunOn(uint64_t seconds) {
	if (!M.rtc.enable) {
		return;
	}
	uint64_t days = seconds / 86400;
	for (uint64_t d = 0; d < days && d < 36525; d++) {
		rtcDay();
	}
	for (uint64_t s = 0; s < seconds % 86400; s++) {
		rtcSecond();
	}
}

void ngpWatchdogStep(uint32_t clocks) {
	if (!M.watchdog.enable) {
		return;
	}
	M.watchdog.counter += clocks;
	if (M.watchdog.counter < CPU_FREQUENCY) {
		return;
	}
	M.watchdog.counter -= CPU_FREQUENCY;
	ngpInterruptTrigger(NGP_INTWD);
}

// ---- Not ares's (a stub there): SIO0 as the link port's UART, with a cable plugged in (src/link.h).
// The BIOS's link calls set it as an 8-bit UART on the baud rate generator, 19200 baud (BR0CR 05h: the
// generator's input fc/4, divided by 5, 16 clocks a bit), with CTS0 handshaking: the transmitter starts a
// byte only while CTS0 is low, and the other console's RTS (0xB2 bit 0, 1 to halt) is crossed to it.
// A byte reaches the other console at the middle of its stop bit (where the TMP95C061 data book has the
// receiver take it); INTTX0 comes as its last bit starts. The receiver has a buffer and its shift
// register: a byte that comes with both full is lost, with the overrun flag (docs/OPEN.md). With
// nothing plugged in it stays as ares has it: what's written goes nowhere and nothing comes in.
//
// The cable is looked at every SIO_PERIOD clocks, at fixed ticks, for all that arrives before the next
// look, which then comes in at the tick it arrives; so the same thing happens at the same tick whatever
// the CPU runs in (recompiler or interpreter) and however the clocks are counted out.
enum { SIO_PERIOD = 512 };

static uint32_t sioBitClocks(void) {
	static const uint32_t inputs[4] = { 4, 16, 64, 256 }; // fc/4, /16, /64, /256
	uint32_t const divisor = M.sc0.baudRateDividend ? M.sc0.baudRateDividend : 16;
	return inputs[M.sc0.baudRateDivider & 3] * divisor * 16;
}

static uint32_t sioFrameBits(void) {
	// start, 7, 8 or 9 data bits, parity (8-bit only), stop
	return M.sc0.mode == 1 ? 9 : M.sc0.mode == 3 ? 11 : M.sc0.parityAddition ? 11 : 10;
}

// A setting the other end must share for a byte to come in whole
static uint8_t sioSpeed(void) {
	return (uint8_t) (M.sc0.mode << 6 | (M.sc0.baudRateDivider & 3) << 4 | M.sc0.baudRateDividend);
}

static void sioStart(uint64_t now) {
	M.sio.txWaiting = 1;
	if (M.sio.txBusy || (M.sc0.handshake && M.sio.cts)) {
		return; // after this byte, or once CTS0 falls
	}
	M.sio.txWaiting = 0;
	M.sio.txBusy = 1;
	uint64_t const bit = sioBitClocks(), bits = sioFrameBits();
	M.sio.txInterruptAt = now + (bits - 1) * bit;
	M.sio.txEnd = now + bits * bit;
	uint64_t arrive = now + bits * bit - bit / 2;
	uint64_t const soonest = now + pcktLink->lookahead(pcktLink->context);
	struct ArqCableEvent const e = { arrive > soonest ? arrive : soonest, ARQ_CABLE_BYTE, M.sc0.buffer, sioSpeed() };
	pcktLink->send(pcktLink->context, now, &e);
}

static void sioArrive(const struct ArqCableEvent* e, uint64_t now) {
	if (e->kind == ARQ_CABLE_LINE) {
		M.sio.cts = e->value;
		if (!M.sio.cts && M.sio.txWaiting) {
			sioStart(now);
		}
		return;
	}
	if (!M.sc0.receiving || e->extra != sioSpeed()) {
		return; // not listening, or at another rate: nothing whole comes in
	}
	if (!M.sio.rxFull) {
		M.sio.rxBuffer = e->value;
		M.sio.rxFull = 1;
		ngpInterruptTrigger(NGP_INTRX0);
	} else if (!M.sio.rxPending) {
		M.sio.rxNext = e->value;
		M.sio.rxPending = 1;
	} else {
		M.sc0.overrunError = 1;
	}
}

static uint8_t sioReadBuffer(void) {
	uint8_t const data = M.sio.rxBuffer;
	M.sio.rxFull = 0;
	if (M.sio.rxPending) {
		M.sio.rxPending = 0;
		M.sio.rxBuffer = M.sio.rxNext;
		M.sio.rxFull = 1;
		ngpInterruptTrigger(NGP_INTRX0);
	}
	return data;
}

static void sioDue(uint64_t now) {
	if (M.sio.txBusy && M.sio.txInterruptAt && now >= M.sio.txInterruptAt) {
		M.sio.txInterruptAt = 0;
		ngpInterruptTrigger(NGP_INTTX0);
	}
	if (M.sio.txBusy && now >= M.sio.txEnd) {
		M.sio.txBusy = 0;
		if (M.sio.txWaiting) {
			sioStart(now);
		}
	}
	unsigned taken = 0;
	while (taken < M.sio.queued && M.sio.queue[taken].arrive <= now) {
		sioArrive(&M.sio.queue[taken++], now);
	}
	if (taken) {
		M.sio.queued = (uint8_t) (M.sio.queued - taken);
		memmove(M.sio.queue, M.sio.queue + taken, M.sio.queued * sizeof *M.sio.queue);
	}
}

static void sioStep(uint32_t clocks) {
	uint64_t const now = M.sio.tick += clocks;
	pcktLink->progress(pcktLink->context, now);
	sioDue(now);
	if (now >= M.sio.checkAt) {
		M.sio.checkAt = (now / SIO_PERIOD + 1) * SIO_PERIOD;
		struct ArqCableEvent e;
		while (M.sio.queued < sizeof M.sio.queue / sizeof *M.sio.queue &&
			pcktLink->receive(pcktLink->context, M.sio.checkAt, true, &e)) {
			M.sio.queue[M.sio.queued++] = e;
		}
		if (M.sio.queued == sizeof M.sio.queue / sizeof *M.sio.queue) { // full: look for the rest as the last comes in
			uint64_t const last = M.sio.queue[M.sio.queued - 1].arrive;
			M.sio.checkAt = last <= now ? now + 1 : last < M.sio.checkAt ? last : M.sio.checkAt;
		}
		sioDue(now);
	}
}

// The next tick anything happens on the link
static uint64_t sioNext(void) {
	uint64_t next = M.sio.checkAt;
	if (M.sio.txBusy) {
		if (M.sio.txInterruptAt && M.sio.txInterruptAt < next) next = M.sio.txInterruptAt;
		if (M.sio.txEnd < next) next = M.sio.txEnd;
	}
	if (M.sio.queued && M.sio.queue[0].arrive < next) {
		next = M.sio.queue[0].arrive;
	}
	return next;
}

// ---- not ares's: counting the CPU chip's clocks a run at a time, and how far spin skipping may go

void ngpPeripheralsFlush(void) {
	uint32_t const clocks = ngp.pending;
	if (clocks) {
		ngp.pending = 0;
		ngpPrescalerStep(clocks);
		ngpAdcStep(clocks);
		ngpRtcStep(clocks);
		ngpWatchdogStep(clocks);
		if (pcktLink) {
			sioStep(clocks);
		}
	}
	ngp.pendingBound = ngpClocksToEvent();
}


// The clocks to the prescaler's nth fall of a timer's clock of this period (a power of two)
static uint64_t toTicks(uint32_t period, uint32_t ticks) {
	return (uint64_t) (period - (M.prescalerCounter & (period - 1))) + (uint64_t) (ticks - 1) * period;
}

// The ticks until an 8-bit counter matches, 256 if it is there already
static uint32_t ticks8(uint8_t counter, uint8_t compare) {
	uint32_t const n = (uint8_t) (compare - counter);
	return n ? n : 256;
}

static uint32_t ticks16(uint16_t counter, uint16_t compare) {
	uint32_t const n = (uint16_t) (compare - counter);
	return n ? n : 65536;
}

static void least(uint64_t* bound, uint64_t clocks) {
	if (clocks < *bound) {
		*bound = clocks;
	}
}

// The CPU chip's clocks (after its clock rate) up to the first that could change anything (from those
// counted; ngpPeripheralsFlush first): a timer's
// match (its interrupt, flip-flop, cascade), a timer in a mode not worked out here at its next tick, an
// A/D conversion's end, the RTC's second, the watchdog's interrupt. Timers clocked by TI0 (the display's
// hblank) or from another's match are left to their sources.
uint32_t ngpClocksToEvent(void) {
	static const uint32_t periods02[4] = { 0, 128, 512, 2048 }; // T0, T2, T4, T5: TI, T1, T4, T16
	static const uint32_t periods13[4] = { 0, 128, 2048, 32768 }; // T1, T3: cascade, T1, T16, T256
	uint64_t bound = CPU_FREQUENCY - (M.rtc.counter < CPU_FREQUENCY ? M.rtc.counter : CPU_FREQUENCY - 1);
	if (M.watchdog.enable) {
		least(&bound, M.watchdog.counter < CPU_FREQUENCY ? CPU_FREQUENCY - M.watchdog.counter : 1);
	}
	if (M.adc.busy) {
		uint32_t const period = !M.adc.speed ? 160 : 320;
		least(&bound, M.adc.counter < period ? period - M.adc.counter : 1);
	}
	if (M.prescalerEnable) {
		if (M.t0.enable && (M.t0.mode & 3)) {
			least(&bound, toTicks(periods02[M.t0.mode & 3], (M.t01.mode & 3) == 0 ? ticks8(M.t0.counter, M.t0.compare) : 1));
		}
		if (M.t1.enable && (M.t1.mode & 3) && ((M.t01.mode & 3) == 0 || (M.t01.mode & 3) == 3)) {
			least(&bound, toTicks(periods13[M.t1.mode & 3], ticks8(M.t1.counter, M.t1.compare)));
		}
		if (M.t2.enable && (M.t2.mode & 3)) {
			least(&bound, toTicks(periods02[M.t2.mode & 3], (M.t23.mode & 3) == 0 ? ticks8(M.t2.counter, M.t2.compare) : 1));
		}
		if (M.t3.enable && (M.t3.mode & 3) && ((M.t23.mode & 3) == 0 || (M.t23.mode & 3) == 3)) {
			least(&bound, toTicks(periods13[M.t3.mode & 3], ticks8(M.t3.counter, M.t3.compare)));
		}
		if (M.t4.enable && (M.t4.mode & 3)) {
			uint32_t const a = ticks16(M.t4.counter, M.t4.compareA), b = ticks16(M.t4.counter, M.t4.compareB);
			least(&bound, toTicks(periods02[M.t4.mode & 3], a < b ? a : b));
		}
		if (M.t5.enable && (M.t5.mode & 3)) {
			uint32_t const a = ticks16(M.t5.counter, M.t5.compareA), b = ticks16(M.t5.counter, M.t5.compareB);
			least(&bound, toTicks(periods02[M.t5.mode & 3], a < b ? a : b));
		}
	}
	if (pcktLink) {
		uint64_t const at = sioNext();
		least(&bound, at > M.sio.tick ? at - M.sio.tick : 1);
	}
	return bound < 0xffffffffu ? (uint32_t) bound : 0xffffffffu;
}

// ---- system/controls.cpp: up and down held together read as the last one alone, swapped once

static void controlsPoll(void) {
	uint16_t const b = ngp.buttons;
	bool const up = b & NGP_UP, down = b & NGP_DOWN, left = b & NGP_LEFT, right = b & NGP_RIGHT;
	if (!(up && down)) {
		M.controls.yHold = 0;
		M.controls.upLatch = up;
		M.controls.downLatch = down;
	} else if (!M.controls.yHold) {
		M.controls.yHold = 1;
		uint8_t const t = M.controls.upLatch;
		M.controls.upLatch = M.controls.downLatch;
		M.controls.downLatch = t;
	}
	if (!(left && right)) {
		M.controls.xHold = 0;
		M.controls.leftLatch = left;
		M.controls.rightLatch = right;
	} else if (!M.controls.xHold) {
		M.controls.xHold = 1;
		uint8_t const t = M.controls.leftLatch;
		M.controls.leftLatch = M.controls.rightLatch;
		M.controls.rightLatch = t;
	}
}

// cpu.cpp: the power button, polled each line by the display. It reads as held while ares holds it for
// the player (ngpCpuRun), then as the frontend has it.
void ngpPollPowerButton(void) {
	if (M.pollPowerButtonSkipCounter > 0) {
		--M.pollPowerButtonSkipCounter;
	} else {
		M.controls.power = (ngp.buttons & NGP_POWER) != 0;
	}
	ngpInterruptSet(NGP_NMI, !M.controls.power);
}

// ---- io.cpp

static uint8_t pins(struct NgpPin const* p, unsigned first, unsigned count) {
	uint8_t data = 0;
	for (unsigned n = 0; n < count; n++) {
		data |= (uint8_t) (pinRead(&p[first + n]) << (first + n));
	}
	return data;
}

static void setLatches(struct NgpPin* p, unsigned first, unsigned count, uint8_t data) {
	for (unsigned n = first; n < first + count; n++) {
		p[n].latch = BIT(data, n);
	}
}

static void setFlows(struct NgpPin* p, unsigned first, unsigned count, uint8_t data) {
	for (unsigned n = first; n < first + count; n++) {
		p[n].flow = BIT(data, n);
	}
}

static void setModes(struct NgpPin* p, unsigned first, unsigned count, uint8_t data) {
	for (unsigned n = first; n < first + count; n++) {
		p[n].mode = BIT(data, n);
	}
}

static uint8_t pending(unsigned low, unsigned high) {
	return (uint8_t) (M.interrupts[low].pending << 3 | M.interrupts[high].pending << 7);
}

static uint8_t serialControl(struct NgpSerial* s) {
	uint8_t const data = (uint8_t) (s->inputClock | s->clockEdge << 1 | s->framingError << 2 | s->parityError << 3 |
		s->overrunError << 4 | s->parityAddition << 5 | s->parity << 6 | s->receiveBit8 << 7);
	s->framingError = 0;
	s->parityError = 0;
	s->overrunError = 0;
	return data;
}

static uint8_t serialMode(struct NgpSerial const* s) {
	return (uint8_t) (s->clock | s->mode << 2 | s->wakeUp << 4 | s->receiving << 5 | s->handshake << 6 |
		s->transferBit8 << 7);
}

static uint8_t readIO(uint8_t address) {
	uint8_t data = 0;
	switch (address) {
	case 0x01: data = pins(M.p1, 0, 8); break; // P1
	case 0x06: data = pins(M.p2, 0, 8); break; // P2
	case 0x0d: data = (uint8_t) (M.miscP5 | pins(M.p5, 2, 4)); break; // P5
	case 0x12: data = pins(M.p6, 0, 6); break; // P6
	case 0x13: data = pins(M.p7, 0, 8); break; // P7
	case 0x18: data = pins(M.p8, 0, 6); break; // P8
	case 0x19: data = pins(M.p9, 0, 4); break; // P9
	case 0x1e: // PA
		data = (uint8_t) (M.pa[0].latch | pa1Read() << 1 | M.pa[2].latch << 2 | M.pa[3].latch << 3);
		break;
	case 0x1f: data = pins(M.pb, 0, 8); break; // PB
	case 0x20: // TRUN
		data = (uint8_t) (M.t0.enable | M.t1.enable << 1 | M.t2.enable << 2 | M.t3.enable << 3 | M.t4.enable << 4 |
			M.t5.enable << 5 | M.prescalerEnable << 7);
		break;
	case 0x24: data = (uint8_t) (M.t0.mode | M.t1.mode << 2 | M.t01.pwm << 4 | M.t01.mode << 6); break; // T01MOD
	case 0x25: // TFFCR
		data = (uint8_t) (M.ff1.source | M.ff1.invert << 1 | 3 << 2 | M.ff3.source << 4 | M.ff3.invert << 5 | 3 << 6);
		break;
	case 0x28: data = (uint8_t) (M.t2.mode | M.t3.mode << 2 | M.t23.pwm << 4 | M.t23.mode << 6); break; // T23MOD
	case 0x29: data = (uint8_t) (M.t01.bufferEnable | M.t23.bufferEnable << 1); break; // TRDC
	case 0x34: data = (uint8_t) M.t4.captureA; break; // CAP1
	case 0x35: data = (uint8_t) (M.t4.captureA >> 8); break;
	case 0x36: data = (uint8_t) M.t4.captureB; break; // CAP2
	case 0x37: data = (uint8_t) (M.t4.captureB >> 8); break;
	case 0x38: // T4MOD
		data = (uint8_t) (M.t4.mode | M.t4.clearOnCompareB << 2 | M.t4.captureMode << 3 | 1 << 5 |
			M.ff5.flipOnCompareB << 6 | M.ff5.flipOnCaptureB << 7);
		break;
	case 0x39: // T4FFCR
		data = (uint8_t) (3 | M.ff4.flipOnCompareA << 2 | M.ff4.flipOnCompareB << 3 | M.ff4.flipOnCaptureA << 4 |
			M.ff4.flipOnCaptureB << 5 | 3 << 6);
		break;
	case 0x3a: // T45CR
		data = (uint8_t) (M.t4.bufferEnable | M.t5.bufferEnable << 1 | M.pg0.shiftTrigger << 2 |
			M.pg1.shiftTrigger << 3);
		break;
	case 0x3c: data = (uint8_t) (M.bus[NGP_CS0].address >> 16); break; // MSAR0
	case 0x3d: // MAMR0
		data = (uint8_t) ((M.bus[NGP_CS0].mask >> 8 & 3) | (M.bus[NGP_CS0].mask >> 15 & 0x3f) << 2);
		break;
	case 0x3e: data = (uint8_t) (M.bus[NGP_CS1].address >> 16); break; // MSAR1
	case 0x3f: // MAMR1
		data = (uint8_t) ((M.bus[NGP_CS1].mask >> 8 & 3) | (M.bus[NGP_CS1].mask >> 16 & 0x3f) << 2);
		break;
#ifndef NGP_ARES
	// Not ares's (OPEN.md 58): CAP3L, CAP3H, CAP4L, CAP4H, as the data book's map has them
	// (Table 5). ares read CAP3's low byte at 0x44 and 0x46 and CAP4's high byte at 0x45 and 0x47.
	case 0x44: data = (uint8_t) M.t5.captureA; break; // CAP3
	case 0x45: data = (uint8_t) (M.t5.captureA >> 8); break;
	case 0x46: data = (uint8_t) M.t5.captureB; break; // CAP4
	case 0x47: data = (uint8_t) (M.t5.captureB >> 8); break;
#else
	case 0x44: data = (uint8_t) M.t5.captureA; break;
	case 0x45: data = (uint8_t) (M.t5.captureB >> 8); break;
	case 0x46: data = (uint8_t) M.t5.captureA; break;
	case 0x47: data = (uint8_t) (M.t5.captureB >> 8); break;
#endif
	case 0x48: data = (uint8_t) (M.t5.mode | M.t5.clearOnCompareB << 2 | M.t5.captureMode << 3 | 1 << 5); break;
	case 0x49: // T5FFCR
		data = (uint8_t) (3 | M.ff6.flipOnCompareA << 2 | M.ff6.flipOnCompareB << 3 | M.ff6.flipOnCaptureA << 4 |
			M.ff6.flipOnCaptureB << 5 | 3 << 6);
		break;
	case 0x4c: data = M.pg0.shiftAlternateRegister; break; // PG0REG
	case 0x4d: data = M.pg1.shiftAlternateRegister; break; // PG1REG
	case 0x4e: // PG01CR
		data = (uint8_t) (M.pg0.triggerInputEnable | M.pg0.excitationMode << 1 | M.pg0.rotatingDirection << 2 |
			M.pg0.writeMode << 3 | M.pg1.triggerInputEnable << 4 | M.pg1.excitationMode << 5 |
			M.pg1.rotatingDirection << 6 | M.pg1.writeMode << 7);
		break;
	case 0x50: data = pcktLink ? sioReadBuffer() : M.sc0.buffer; break; // SC0BUF
	case 0x51: data = serialControl(&M.sc0); break; // SC0CR
	case 0x52: data = serialMode(&M.sc0); break; // SC0MOD
	case 0x53: data = (uint8_t) (M.sc0.baudRateDividend | M.sc0.baudRateDivider << 4); break; // BR0CR
	case 0x54: data = M.sc1.buffer; break; // SC1BUF
	case 0x55: data = serialControl(&M.sc1); break; // SC1CR
	case 0x56: data = serialMode(&M.sc1); break; // SC1MOD
	case 0x57: data = (uint8_t) (M.sc1.baudRateDividend | M.sc1.baudRateDivider << 4); break; // BR1CR
	case 0x58: data = (uint8_t) (M.p8[0].drain | M.p8[3].drain << 1); break; // ODE
	case 0x5a: // DREFCR
		data = (uint8_t) (M.dram.refreshCycle | M.dram.refreshCycleWidth << 1 | M.dram.refreshCycleInsertion << 4 |
			M.dram.dummyCycle << 7);
		break;
	case 0x5b: // DMEMCR
		data = (uint8_t) (M.dram.memoryAccessEnable | M.dram.multiplexAddressLength << 1 |
			M.dram.multiplexAddressEnable << 3 | M.dram.memoryAccessSpeed << 4 | M.dram.busReleaseMode << 5);
		break;
	case 0x5c: data = (uint8_t) (M.bus[NGP_CS2].address >> 16); break; // MSAR2
	case 0x5d: data = (uint8_t) (M.bus[NGP_CS2].mask >> 15); break; // MAMR2
	case 0x5e: data = (uint8_t) (M.bus[NGP_CS3].address >> 16); break; // MSAR3
	case 0x5f: data = (uint8_t) (M.bus[NGP_CS3].mask >> 15); break; // MAMR3
	case 0x60: case 0x62: case 0x64: case 0x66: // ADREGxL
		data = (uint8_t) (0x3f | (M.adc.result[(address - 0x60) >> 1] & 3) << 6);
		M.adc.end = 0;
		break;
	case 0x61: case 0x63: case 0x65: case 0x67: // ADREGxH
		data = (uint8_t) (M.adc.result[(address - 0x61) >> 1] >> 2);
		M.adc.end = 0;
		ngpInterruptClear(NGP_INTAD);
		break;
	case 0x6d: // ADMOD
		data = (uint8_t) (M.adc.channel | M.adc.speed << 3 | M.adc.scan << 4 | M.adc.repeat << 5 | M.adc.busy << 6 |
			M.adc.end << 7);
		break;
	case 0x6e: // WDMOD
		data = (uint8_t) (M.watchdog.drive | M.watchdog.reset << 1 | M.watchdog.standby << 2 | M.watchdog.warmup << 4 |
			M.watchdog.frequency << 5 | M.watchdog.enable << 7);
		break;
	case 0x70: data = pending(NGP_INT0, NGP_INTAD); break;
	case 0x71: data = pending(NGP_INT4, NGP_INT5); break;
	case 0x72: data = pending(NGP_INT6, NGP_INT7); break;
	case 0x73: data = pending(NGP_INTT0, NGP_INTT1); break;
	case 0x74: data = pending(NGP_INTT2, NGP_INTT3); break;
	case 0x75: data = pending(NGP_INTTR4, NGP_INTTR5); break;
	case 0x76: data = pending(NGP_INTTR6, NGP_INTTR7); break;
	case 0x77: data = pending(NGP_INTRX0, NGP_INTTX0); break;
	case 0x78: data = pending(NGP_INTRX1, NGP_INTTX1); break;
	case 0x79: data = pending(NGP_INTTC0, NGP_INTTC1); break;
	case 0x7a: data = pending(NGP_INTTC2, NGP_INTTC3); break;
	case 0x7b: // IIMC
		data = (uint8_t) (M.interrupts[NGP_NMI].edgeRising | M.interrupts[NGP_INT0].levelHigh << 1 |
			M.interrupts[NGP_INT0].enable << 2);
		break;
	case 0x80: data = M.clockRate & 7; break; // not confirmed (ares)
	case 0x90: data = M.rtc.enable; break;
	case 0x91: data = M.rtc.year; break;
	case 0x92: data = M.rtc.month; break;
	case 0x93: data = M.rtc.day; break;
	case 0x94: data = M.rtc.hour; break;
	case 0x95: data = M.rtc.minute; break;
	case 0x96: data = M.rtc.second; break;
	case 0x97: data = (uint8_t) ((M.rtc.weekday & 15) | (M.rtc.year & 3) << 4); break;
	case 0xb0: // the buttons
		controlsPoll();
		data = (uint8_t) (M.controls.upLatch | M.controls.downLatch << 1 | M.controls.leftLatch << 2 |
			M.controls.rightLatch << 3 | ((ngp.buttons & NGP_A) != 0) << 4 | ((ngp.buttons & NGP_B) != 0) << 5 |
			((ngp.buttons & NGP_OPTION) != 0) << 6);
		break;
	case 0xb1:
		// The power button (polled in ngpPollPowerButton), the sub battery, and a bit that must be 1 or a
		// game shows a link error (ares)
		data = (uint8_t) ((!M.controls.power) | 1 << 1 | 1 << 2);
		break;
	case 0xb2: data = M.rtsDisable; break;
	case 0xb3: data = (uint8_t) (M.interrupts[NGP_NMI].enable << 2); break;
	case 0xb4: case 0xb5: case 0xb6: case 0xb7: data = M.unknown[address - 0xb4]; break;
	case 0xbc: data = M.apu.portData; break;
	}
	return data;
}

static void intePair(unsigned low, unsigned high, uint8_t data) {
	ngpInterruptSetPriority(low, data & 7);
	if (!BIT(data, 3)) {
		ngpInterruptClear(low);
	}
	ngpInterruptSetPriority(high, data >> 4 & 7);
	if (!BIT(data, 7)) {
		ngpInterruptClear(high);
	}
}

static void setFlipFlop(bool (*get)(void), void (*set)(bool), unsigned how) {
	if (how == 0) set(!get());
	if (how == 1) set(1);
	if (how == 2) set(0);
}

static bool ff1Get(void) { return M.ff1.output; }
static bool ff3Get(void) { return M.ff3.output; }
static bool ff4Get(void) { return M.ff4.output; }
static bool ff5Get(void) { return M.ff5.output; }
static bool ff6Get(void) { return M.ff6.output; }
static void ff4Set(bool v) { setFf4(v); }
static void ff5Set(bool v) { setFf5(v); }
static void ff6Set(bool v) { setFf6(v); }
static void ff1Set(bool v) { setFf1(v); }
static void ff3Set(bool v) { setFf3(v); }

static void chipSelect(unsigned bus, uint8_t data) {
	M.bus[bus].timing = data & 3;
	M.bus[bus].width = BIT(data, 2) ? 1 : 2;
	if (bus == NGP_CS2 || bus == NGP_CS3) {
		M.bus[bus].mode = (uint8_t) BIT(data, 3);
	}
	if (bus != NGP_CSX) {
		M.bus[bus].enable = (uint8_t) BIT(data, 4);
	}
}

static void writeIO(uint8_t address, uint8_t data) {
	switch (address) {
	case 0x01: setLatches(M.p1, 0, 8, data); break; // P1
	case 0x04: setFlows(M.p1, 0, 8, data); break;   // P1CR
	case 0x06: setLatches(M.p2, 0, 8, data); break; // P2
	case 0x09: setModes(M.p2, 0, 8, data); break;   // P2FC
	case 0x0d: // P5
		M.miscP5 = data & 1;
		setLatches(M.p5, 2, 4, data);
		break;
	case 0x10: setFlows(M.p5, 2, 4, data); break;   // P5CR
	case 0x11: setModes(M.p5, 2, 4, data); break;   // P5FC
	case 0x12: setLatches(M.p6, 0, 6, data); break; // P6
	case 0x13: setLatches(M.p7, 0, 8, data); break; // P7
	case 0x15: setModes(M.p6, 0, 6, data); break;   // P6FC
	case 0x16: setFlows(M.p7, 0, 8, data); break;   // P7CR
	case 0x17: setModes(M.p7, 0, 8, data); break;   // P7FC
	case 0x18: setLatches(M.p8, 0, 6, data); break; // P8
	case 0x1a: setFlows(M.p8, 0, 6, data); break;   // P8CR
	case 0x1b: // P8FC
		M.p8[0].mode = (uint8_t) BIT(data, 0);
		M.p8[2].mode = (uint8_t) BIT(data, 2);
		M.p8[3].mode = (uint8_t) BIT(data, 3);
		M.p8[5].mode = (uint8_t) BIT(data, 5);
		break;
	case 0x1e: // PA: ares tests PA2's function for PA3 as well
		M.pa[0].latch = (uint8_t) BIT(data, 0);
		pa1Write(BIT(data, 1));
		if (M.pa[2].mode == 0) pa2Write(BIT(data, 2));
		if (M.pa[2].mode == 0) pa3Write(BIT(data, 3));
		break;
	case 0x1f: // PB
		pb0Write(BIT(data, 0));
		pb1Write(BIT(data, 1));
		break;
	case 0x20: // TRUN
		if (M.t0.enable && !BIT(data, 0)) t0Disable();
		if (M.t1.enable && !BIT(data, 1)) t1Disable();
		if (M.t2.enable && !BIT(data, 2)) t2Disable();
		if (M.t3.enable && !BIT(data, 3)) t3Disable();
		if (M.t4.enable && !BIT(data, 4)) t4Disable();
		if (M.t5.enable && !BIT(data, 5)) t5Disable();
		M.t0.enable = (uint8_t) BIT(data, 0);
		M.t1.enable = (uint8_t) BIT(data, 1);
		M.t2.enable = (uint8_t) BIT(data, 2);
		M.t3.enable = (uint8_t) BIT(data, 3);
		M.t4.enable = (uint8_t) BIT(data, 4);
		M.t5.enable = (uint8_t) BIT(data, 5);
		M.prescalerEnable = (uint8_t) BIT(data, 7);
		if (!M.prescalerEnable) {
			M.prescalerCounter = 0;
		}
		break;
	case 0x22: // TREG0
		if (!M.t01.bufferEnable) M.t0.compare = data;
		M.t01.bufferCompare = data;
		break;
	case 0x23: M.t1.compare = data; break; // TREG1
	case 0x24: // T01MOD
		M.t0.mode = data & 3;
		M.t1.mode = data >> 2 & 3;
		M.t01.pwm = data >> 4 & 3;
		M.t01.mode = data >> 6 & 3;
		break;
	case 0x25: // TFFCR
		M.ff1.source = (uint8_t) BIT(data, 0);
		M.ff1.invert = (uint8_t) BIT(data, 1);
		setFlipFlop(ff1Get, ff1Set, data >> 2 & 3);
		M.ff3.source = (uint8_t) BIT(data, 4);
		M.ff3.invert = (uint8_t) BIT(data, 5);
		setFlipFlop(ff3Get, ff3Set, data >> 6 & 3);
		break;
	case 0x26: // TREG2
		if (!M.t23.bufferEnable) M.t2.compare = data;
		M.t23.bufferCompare = data;
		break;
	case 0x27: M.t3.compare = data; break; // TREG3
	case 0x28: // T23MOD
		M.t2.mode = data & 3;
		M.t3.mode = data >> 2 & 3;
		M.t23.pwm = data >> 4 & 3;
		M.t23.mode = data >> 6 & 3;
		break;
	case 0x29: // TRDC
		M.t01.bufferEnable = (uint8_t) BIT(data, 0);
		M.t23.bufferEnable = (uint8_t) BIT(data, 1);
		break;
	case 0x2c: setFlows(M.pa, 0, 4, data); break; // PACR
	case 0x2d: // PAFC
		M.pa[2].mode = (uint8_t) BIT(data, 2);
		M.pa[3].mode = (uint8_t) BIT(data, 3);
		break;
	case 0x2e: setFlows(M.pb, 0, 8, data); break; // PBCR
	case 0x2f: // PBFC
		M.pb[2].mode = (uint8_t) BIT(data, 2);
		M.pb[3].mode = (uint8_t) BIT(data, 3);
		M.pb[6].mode = (uint8_t) BIT(data, 6);
		break;
	case 0x30: // TREG4
		if (!M.t4.bufferEnable) M.t4.compareA = (uint16_t) ((M.t4.compareA & 0xff00) | data);
		M.t4.bufferCompare = (uint16_t) ((M.t4.bufferCompare & 0xff00) | data);
		break;
	case 0x31:
		if (!M.t4.bufferEnable) M.t4.compareA = (uint16_t) ((M.t4.compareA & 0x00ff) | data << 8);
		M.t4.bufferCompare = (uint16_t) ((M.t4.bufferCompare & 0x00ff) | data << 8);
		break;
	case 0x32: M.t4.compareB = (uint16_t) ((M.t4.compareB & 0xff00) | data); break; // TREG5
	case 0x33: M.t4.compareB = (uint16_t) ((M.t4.compareB & 0x00ff) | data << 8); break;
	case 0x34: M.t4.captureA = (uint16_t) ((M.t4.captureA & 0xff00) | data); break; // CAP1
	case 0x35: M.t4.captureA = (uint16_t) ((M.t4.captureA & 0x00ff) | data << 8); break;
	case 0x36: M.t4.captureB = (uint16_t) ((M.t4.captureB & 0xff00) | data); break; // CAP2
	case 0x37: M.t4.captureB = (uint16_t) ((M.t4.captureB & 0x00ff) | data << 8); break;
	case 0x38: // T4MOD
		M.t4.mode = data & 3;
		M.t4.clearOnCompareB = (uint8_t) BIT(data, 2);
		M.t4.captureMode = data >> 3 & 3;
		if (!BIT(data, 5)) t4CaptureA();
		M.ff5.flipOnCompareB = (uint8_t) BIT(data, 6);
		M.ff5.flipOnCaptureB = (uint8_t) BIT(data, 7);
		M.interrupts[NGP_INT4].edgeRising = M.t4.captureMode != 2;
		M.interrupts[NGP_INT4].edgeFalling = M.t4.captureMode == 2;
		break;
	case 0x39: // T4FFCR
		setFlipFlop(ff4Get, ff4Set, data & 3);
		M.ff4.flipOnCompareA = (uint8_t) BIT(data, 2);
		M.ff4.flipOnCompareB = (uint8_t) BIT(data, 3);
		M.ff4.flipOnCaptureA = (uint8_t) BIT(data, 4);
		M.ff4.flipOnCaptureB = (uint8_t) BIT(data, 5);
		setFlipFlop(ff5Get, ff5Set, data >> 6 & 3);
		break;
	case 0x3a: // T45CR
		M.t4.bufferEnable = (uint8_t) BIT(data, 0);
		M.t5.bufferEnable = (uint8_t) BIT(data, 1);
		M.pg0.shiftTrigger = (uint8_t) BIT(data, 2);
		M.pg1.shiftTrigger = (uint8_t) BIT(data, 3);
		break;
	case 0x3c: // MSAR0
		M.bus[NGP_CS0].address = (M.bus[NGP_CS0].address & 0x00ffff) | (uint32_t) data << 16;
		break;
	case 0x3d: { // MAMR0: bit 1 masks bits 9-14
		uint32_t mask = M.bus[NGP_CS0].mask & ~0x1fff00u;
		mask |= (uint32_t) BIT(data, 0) << 8;
		mask |= BIT(data, 1) ? 0x7e00u : 0;
		mask |= (uint32_t) (data >> 2 & 0x3f) << 15;
		M.bus[NGP_CS0].mask = mask;
		break;
	}
	case 0x3e: // MSAR1
		M.bus[NGP_CS1].address = (M.bus[NGP_CS1].address & 0x00ffff) | (uint32_t) data << 16;
		break;
	case 0x3f: { // MAMR1: bit 1 masks bits 9-15
		uint32_t mask = M.bus[NGP_CS1].mask & ~0x3fff00u;
		mask |= (uint32_t) BIT(data, 0) << 8;
		mask |= BIT(data, 1) ? 0xfe00u : 0;
		mask |= (uint32_t) (data >> 2 & 0x3f) << 16;
		M.bus[NGP_CS1].mask = mask;
		break;
	}
	case 0x40: // TREG6
		if (!M.t5.bufferEnable) M.t5.compareA = (uint16_t) ((M.t5.compareA & 0xff00) | data);
		M.t5.bufferCompare = (uint16_t) ((M.t5.bufferCompare & 0xff00) | data);
		break;
	case 0x41:
		if (!M.t5.bufferEnable) M.t5.compareA = (uint16_t) ((M.t5.compareA & 0x00ff) | data << 8);
		M.t5.bufferCompare = (uint16_t) ((M.t5.bufferCompare & 0x00ff) | data << 8);
		break;
	case 0x42: M.t5.compareB = (uint16_t) ((M.t5.compareB & 0xff00) | data); break; // TREG7
	case 0x43: M.t5.compareB = (uint16_t) ((M.t5.compareB & 0x00ff) | data << 8); break;
	case 0x44: M.t5.captureA = (uint16_t) ((M.t5.captureA & 0xff00) | data); break; // CAP3
	case 0x45: M.t5.captureA = (uint16_t) ((M.t5.captureA & 0x00ff) | data << 8); break;
	case 0x46: M.t5.captureB = (uint16_t) ((M.t5.captureB & 0xff00) | data); break; // CAP4
	case 0x47: M.t5.captureB = (uint16_t) ((M.t5.captureB & 0x00ff) | data << 8); break;
	case 0x48: // T5MOD
		M.t5.mode = data & 3;
		M.t5.clearOnCompareB = (uint8_t) BIT(data, 2);
		M.t5.captureMode = data >> 3 & 3;
		if (!BIT(data, 5)) t5CaptureA();
		M.interrupts[NGP_INT6].edgeRising = M.t5.captureMode != 2;
		M.interrupts[NGP_INT6].edgeFalling = M.t5.captureMode == 2;
		break;
	case 0x49: // T5FFCR
		setFlipFlop(ff6Get, ff6Set, data & 3);
		M.ff6.flipOnCompareA = (uint8_t) BIT(data, 2);
		M.ff6.flipOnCompareB = (uint8_t) BIT(data, 3);
		M.ff6.flipOnCaptureA = (uint8_t) BIT(data, 4);
		M.ff6.flipOnCaptureB = (uint8_t) BIT(data, 5);
		break;
	case 0x4c: // PG0REG
		M.pg0.shiftAlternateRegister = data & 15;
		M.pg0.patternGenerationOutput = data >> 4;
		break;
	case 0x4d: // PG1REG
		M.pg1.shiftAlternateRegister = data & 15;
		M.pg1.patternGenerationOutput = data >> 4;
		break;
	case 0x4e: // PG01CR
		M.pg0.triggerInputEnable = (uint8_t) BIT(data, 0);
		M.pg0.excitationMode = (uint8_t) BIT(data, 1);
		M.pg0.rotatingDirection = (uint8_t) BIT(data, 2);
		M.pg0.writeMode = (uint8_t) BIT(data, 3);
		M.pg1.triggerInputEnable = (uint8_t) BIT(data, 4);
		M.pg1.excitationMode = (uint8_t) BIT(data, 5);
		M.pg1.rotatingDirection = (uint8_t) BIT(data, 6);
		M.pg1.writeMode = (uint8_t) BIT(data, 7);
		break;
	case 0x50: // SC0BUF
		M.sc0.buffer = data;
		if (pcktLink) {
			sioStart(M.sio.tick);
		}
		break;
	case 0x51: // SC0CR
		M.sc0.inputClock = (uint8_t) BIT(data, 0);
		M.sc0.clockEdge = (uint8_t) BIT(data, 1);
		M.sc0.parityAddition = (uint8_t) BIT(data, 5);
		M.sc0.parity = (uint8_t) BIT(data, 6);
		break;
	case 0x52: // SC0MOD
		M.sc0.clock = data & 3;
		M.sc0.mode = data >> 2 & 3;
		M.sc0.wakeUp = (uint8_t) BIT(data, 4);
		M.sc0.receiving = (uint8_t) BIT(data, 5);
		M.sc0.handshake = (uint8_t) BIT(data, 6);
		M.sc0.transferBit8 = (uint8_t) BIT(data, 7);
		break;
	case 0x53: // BR0CR
		M.sc0.baudRateDividend = data & 15;
		M.sc0.baudRateDivider = data >> 4 & 3;
		break;
	case 0x54: M.sc1.buffer = data; break; // SC1BUF
	case 0x55: // SC1CR
		M.sc1.inputClock = (uint8_t) BIT(data, 0);
		M.sc1.clockEdge = (uint8_t) BIT(data, 1);
		M.sc1.parityAddition = (uint8_t) BIT(data, 5);
		M.sc1.parity = (uint8_t) BIT(data, 6);
		break;
	case 0x56: // SC1MOD (its handshake is fixed at 0)
		M.sc1.clock = data & 3;
		M.sc1.mode = data >> 2 & 3;
		M.sc1.wakeUp = (uint8_t) BIT(data, 4);
		M.sc1.receiving = (uint8_t) BIT(data, 5);
		M.sc1.transferBit8 = (uint8_t) BIT(data, 7);
		break;
	case 0x57: // BR1CR
		M.sc1.baudRateDividend = data & 15;
		M.sc1.baudRateDivider = data >> 4 & 3;
		break;
	case 0x58: // ODE
		M.p8[0].drain = (uint8_t) BIT(data, 0);
		M.p8[3].drain = (uint8_t) BIT(data, 1);
		break;
	case 0x5a: // DREFCR
		M.dram.refreshCycle = (uint8_t) BIT(data, 0);
		M.dram.refreshCycleWidth = data >> 1 & 7;
		M.dram.refreshCycleInsertion = data >> 4 & 7;
		M.dram.dummyCycle = (uint8_t) BIT(data, 7);
		break;
	case 0x5b: // DMEMCR
		M.dram.memoryAccessEnable = (uint8_t) BIT(data, 0);
		M.dram.multiplexAddressLength = data >> 1 & 3;
		M.dram.multiplexAddressEnable = (uint8_t) BIT(data, 3);
		M.dram.memoryAccessSpeed = (uint8_t) BIT(data, 4);
		M.dram.busReleaseMode = (uint8_t) BIT(data, 5);
		M.dram.selfRefresh = (uint8_t) BIT(data, 7);
		break;
	case 0x5c: // MSAR2
		M.bus[NGP_CS2].address = (M.bus[NGP_CS2].address & 0x00ffff) | (uint32_t) data << 16;
		break;
	case 0x5d: // MAMR2
		M.bus[NGP_CS2].mask = (M.bus[NGP_CS2].mask & ~0x7f8000u) | (uint32_t) data << 15;
		break;
	case 0x5e: // MSAR3
		M.bus[NGP_CS3].address = (M.bus[NGP_CS3].address & 0x00ffff) | (uint32_t) data << 16;
		break;
	case 0x5f: // MAMR3
		M.bus[NGP_CS3].mask = (M.bus[NGP_CS3].mask & ~0x7f8000u) | (uint32_t) data << 15;
		break;
	case 0x68: chipSelect(NGP_CS0, data); break; // B0CS
	case 0x69: chipSelect(NGP_CS1, data); break; // B1CS
	case 0x6a: chipSelect(NGP_CS2, data); break; // B2CS
	case 0x6b: chipSelect(NGP_CS3, data); break; // B3CS
	case 0x6c: chipSelect(NGP_CSX, data); break; // BEXCS
	case 0x6d: { // ADMOD
		uint8_t const busy = M.adc.busy;
		M.adc.channel = data & 3;
		bool const start = BIT(data, 2);
		M.adc.speed = (uint8_t) BIT(data, 3);
		M.adc.scan = (uint8_t) BIT(data, 4);
		M.adc.repeat = (uint8_t) BIT(data, 5);
		if (!busy && start) {
			M.adc.busy = 1;
			M.adc.counter = 0;
		}
		break;
	}
	case 0x6e: // WDMOD
		M.watchdog.drive = (uint8_t) BIT(data, 0);
		M.watchdog.reset = (uint8_t) BIT(data, 1);
		M.watchdog.standby = data >> 2 & 3;
		M.watchdog.warmup = (uint8_t) BIT(data, 4);
		M.watchdog.frequency = data >> 5 & 3;
		M.watchdog.enable = (uint8_t) BIT(data, 7);
		if (M.watchdog.enable) {
			M.watchdog.counter = 0; // (ares asks whether only when it's turned on)
		}
		break;
	case 0x6f: // WDCR
		if (data == 0x4e) M.watchdog.counter = 0;
		if (data == 0xb1) M.watchdog.enable = 0;
		break;
	case 0x70: intePair(NGP_INT0, NGP_INTAD, data); break;
	case 0x71: intePair(NGP_INT4, NGP_INT5, data); break;
	case 0x72: intePair(NGP_INT6, NGP_INT7, data); break;
	case 0x73: intePair(NGP_INTT0, NGP_INTT1, data); break;
	case 0x74: intePair(NGP_INTT2, NGP_INTT3, data); break;
	case 0x75: intePair(NGP_INTTR4, NGP_INTTR5, data); break;
	case 0x76: intePair(NGP_INTTR6, NGP_INTTR7, data); break;
	case 0x77: intePair(NGP_INTRX0, NGP_INTTX0, data); break;
	case 0x78: intePair(NGP_INTRX1, NGP_INTTX1, data); break;
	case 0x79: intePair(NGP_INTTC0, NGP_INTTC1, data); break;
	case 0x7a: intePair(NGP_INTTC2, NGP_INTTC3, data); break;
	case 0x7b: // IIMC
		M.interrupts[NGP_NMI].edgeRising = (uint8_t) BIT(data, 0);
		M.interrupts[NGP_INT0].edgeRising = !BIT(data, 1);
		M.interrupts[NGP_INT0].levelHigh = (uint8_t) BIT(data, 1);
		ngpInterruptSetEnable(NGP_INT0, BIT(data, 2));
		ngpInterruptsPoll();
		break;
	case 0x7c: case 0x7d: case 0x7e: case 0x7f: { // DMA0V-DMA3V
		uint8_t* const v = &M.dmaVector[address - 0x7c];
		*v = (uint8_t) ((*v & ~0x7cu) | (data & 0x1f) << 2);
		ngpInterruptsPoll();
		break;
	}
	case 0x80: M.clockRate = data & 7; break;
	case 0x90: M.rtc.enable = data & 1; break;
	case 0x91: M.rtc.year = data; break;
	case 0x92: M.rtc.month = data; break;
	case 0x93: M.rtc.day = data; break;
	case 0x94: M.rtc.hour = data; break;
	case 0x95: M.rtc.minute = data; break;
	case 0x96: M.rtc.second = data; break;
	case 0x97: M.rtc.weekday = data & 15; break;
	case 0xa0: ngpPsgCatchUp(M.clock[NGP_CPU]); ngpPsgWriteRight(data); break;
	case 0xa1: ngpPsgCatchUp(M.clock[NGP_CPU]); ngpPsgWriteLeft(data); break;
	case 0xa2: ngpPsgCatchUp(M.clock[NGP_CPU]); M.psg.dacRight = data; break;
	case 0xa3: ngpPsgCatchUp(M.clock[NGP_CPU]); M.psg.dacLeft = data; break;
	case 0xb2: // RTS, to the other console's CTS0
		if (pcktLink && (data & 1) != M.rtsDisable) {
			uint64_t const now = M.sio.tick;
			struct ArqCableEvent const e = { now + pcktLink->lookahead(pcktLink->context), ARQ_CABLE_LINE, (uint8_t) (data & 1), 0 };
			pcktLink->send(pcktLink->context, now, &e);
		}
		M.rtsDisable = data & 1;
		break;
	case 0xb3: ngpInterruptSetEnable(NGP_NMI, BIT(data, 2)); break;
	case 0xb4: case 0xb5: case 0xb6: case 0xb7: M.unknown[address - 0xb4] = data; break;
	case 0xb8: // the T6W28 or the DACs
		ngpPsgCatchUp(M.clock[NGP_CPU]);
		if (data == 0x55) M.psg.enable = 1;
		if (data == 0xaa) M.psg.enable = 0;
		break;
	case 0xb9: // the Z80 on or off
		if (data == 0x55) ngpApuEnable();
		if (data == 0xaa) M.apu.enable = 0;
		break;
	case 0xba: M.apu.nmiLine = 1; break;
	case 0xbc: M.apu.portData = data; break;
	}
}

static void pinSet(struct NgpPin* p, unsigned first, unsigned count, uint8_t latch, uint8_t flow, uint8_t mode) {
	for (unsigned n = first; n < first + count; n++) {
		p[n].latch = latch;
		p[n].flow = flow;
		p[n].mode = mode;
	}
}

// CPU::power's part for these
void ngpIoPower(void) {
	// As ares: what it doesn't set (port 7's directions, port 8's open drains) stays as it was
	pinSet(M.p1, 0, 8, 0, 1, 0);
	pinSet(M.p2, 0, 8, 1, 0, 1);
	pinSet(M.p5, 2, 4, 1, 1, 1);
	pinSet(M.p6, 0, 6, 1, 0, 1);
	for (unsigned n = 0; n < 8; n++) {
		M.p7[n].latch = 1;
		M.p7[n].mode = 1;
	}
	pinSet(M.p8, 0, 6, 1, 1, 1);
	M.p8[1].mode = M.p8[4].mode = 0;
	pinSet(M.p9, 0, 4, 1, 0, 0);
	M.pa[0].latch = 0, M.pa[0].flow = 1;
	M.pa[1].latch = 1, M.pa[1].flow = 1;
	M.pa[2].latch = 1, M.pa[2].flow = 1, M.pa[2].mode = 1;
	M.pa[3].latch = 1, M.pa[3].flow = 1, M.pa[3].mode = 1;
	pinSet(M.pb, 0, 8, 1, 1, 0);
	M.pb[2].mode = M.pb[3].mode = M.pb[6].mode = 1;

	M.prescalerEnable = 0;
	M.prescalerCounter = 0;
	M.ti0 = M.ti4 = M.ti5 = M.ti6 = M.ti7 = 0;
	M.to1 = M.to3 = M.to4 = M.to5 = M.to6 = M.to7 = 0;
	memset(&M.t0, 0, sizeof M.t0);
	memset(&M.t1, 0, sizeof M.t1);
	memset(&M.t2, 0, sizeof M.t2);
	memset(&M.t3, 0, sizeof M.t3);
	memset(&M.t01, 0, sizeof M.t01);
	memset(&M.t23, 0, sizeof M.t23);
	memset(&M.ff1, 0, sizeof M.ff1);
	memset(&M.ff3, 0, sizeof M.ff3);
	memset(&M.ff4, 0, sizeof M.ff4);
	memset(&M.ff5, 0, sizeof M.ff5);
	memset(&M.ff6, 0, sizeof M.ff6);
	memset(&M.t4, 0, sizeof M.t4);
	memset(&M.t5, 0, sizeof M.t5);
	memset(&M.pg0, 0, sizeof M.pg0);
	memset(&M.pg1, 0, sizeof M.pg1);
	memset(&M.sc0, 0, sizeof M.sc0);
	memset(&M.sc1, 0, sizeof M.sc1);
	memset(&M.sio, 0, sizeof M.sio);
	memset(&M.adc, 0, sizeof M.adc);
#ifdef NGP_ARES
	memset(&M.rtc, 0, sizeof M.rtc);
#endif
	// (Not ares's: the clock runs on the console's battery, so switching it off and on leaves it as it was.
	// It starts cleared, with the rest of the machine, when the console is made or its memory cleared.)
	memset(&M.watchdog, 0, sizeof M.watchdog);
	memset(&M.dram, 0, sizeof M.dram);
	M.dram.selfRefresh = 1;
}

// The CPU's I/O sees the timers, RTC, watchdog and A/D converter as they are by now, and may change when
// they next do anything
uint8_t ngpReadIO(uint8_t address) {
	ngpPeripheralsFlush();
	uint8_t const data = readIO(address);
	ngp.pendingBound = ngpClocksToEvent();
	return data;
}

void ngpWriteIO(uint8_t address, uint8_t data) {
	ngpApuSettle(); // (the Z80's ports, power and lines, and the timers that raise its interrupt, are here)
	ngpPeripheralsFlush();
	writeIO(address, data);
	ngp.pendingBound = ngpClocksToEvent();
}
