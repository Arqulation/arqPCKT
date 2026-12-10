/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ws/ws.h"

#include <string.h>

// ares's ws/cartridge (the Bandai 2001 and 2003 mappers, the 2003's clock, a WonderWitch's flash, the
// Pocket Challenge V2's Karnak), ws/eeprom and component/eeprom/m93lcx6.

#define C (ws.m.cart)

static inline void setOpenbus(unsigned byte, uint8_t value) {
	C.openbus = (uint16_t) ((C.openbus & ~(0xffu << 8 * byte)) | (unsigned) value << 8 * byte);
}

// flash.cpp: the WonderWitch's MBM29DL400TC (no sector protection, no timings, banks only for erasing)

static uint16_t flashRead(uint32_t address, bool words) {
	address &= 0x7ffff;
	if (C.flash.fastmode) {
		// The embedded program's status: done
		return (uint16_t) ((ws.rom[address & ws.romMask] & 0x80) | 4);
	}
	if (C.flash.idmode) {
		if (!words) {
			if (address & 1) {
				return 0;
			}
			address >>= 1;
		}
		if ((address & 0xfff) == 0x000) {
			return 0x04;
		}
		if ((address & 0xfff) == 0x001) {
			return 0x220c;
		}
		return 0;
	}
	if (!words) {
		return ws.rom[address & ws.romMask];
	}
	return (uint16_t) (ws.rom[(address << 1) & ws.romMask] | ws.rom[((address << 1) | 1) & ws.romMask] << 8);
}

static void flashWrite(uint32_t address, uint8_t byte) {
	address &= 0x7ffff;
	if (C.flash.programmode) {
		ws.rom[address & ws.romMask] &= byte;
		C.flash.programmode = 0;
		return;
	}
	if (C.flash.fastmode) {
		if (byte == 0xa0) {
			C.flash.programmode = 1;
		}
		if (byte == 0x90) {
			C.flash.fastmode = 0;
		}
		return;
	}
	if (C.flash.unlock == 0) {
		if (byte == 0xf0) {
			C.flash.idmode = 0;
		}
		if (byte == 0xaa && (address & 0xfff) == 0xaaa) {
			C.flash.unlock = 1;
		}
	} else if (C.flash.unlock == 1) {
		C.flash.unlock = byte == 0x55 && (address & 0xfff) == 0x555 ? 2 : 0;
	} else if (C.flash.unlock == 2) {
		if (C.flash.erasemode) {
			if (byte == 0x10) {
				memset(ws.rom, 0xff, ws.romMask + 1);
			}
			if (byte == 0x30) {
				uint32_t offset, size;
				if (address < 0x60000) {
					offset = address & 0x70000;
					size = 0x10000;
				} else if (address < 0x64000) {
					offset = 0x60000;
					size = 0x4000;
				} else if (address < 0x6c000) {
					offset = 0x64000;
					size = 0x8000;
				} else if (address < 0x74000) {
					offset = address & 0x7e000;
					size = 0x2000;
				} else if (address < 0x7c000) {
					offset = 0x74000;
					size = 0x8000;
				} else {
					offset = 0x7c000;
					size = 0x4000;
				}
				for (uint32_t n = 0; n < size; n++) {
					ws.rom[offset++ & ws.romMask] = 0xff;
				}
			}
			C.flash.erasemode = 0;
		}
		if (byte == 0xf0) {
			C.flash.idmode = 0;
		}
		if (byte == 0x90) {
			C.flash.idmode = 1;
		}
		if (byte == 0xa0) {
			C.flash.programmode = 1;
		}
		if (byte == 0x80) {
			C.flash.erasemode = 1;
		}
		if (byte == 0x20) {
			C.flash.fastmode = 1;
		}
		C.flash.unlock = 0;
	}
}

// memory.cpp

uint8_t wsCartReadRom(uint32_t address) {
	unsigned const busbyte = (address & 1) && ws.m.io.cartridgeRomWidth ? 1 : 0;
	uint32_t offset;
	switch (address >> 16 & 15) {
	case 2: offset = (uint32_t) C.romBank0 << 16 | (address & 0xffff); break;
	case 3: offset = (uint32_t) C.romBank1 << 16 | (address & 0xffff); break;
	default: offset = (uint32_t) C.romBank2 << 20 | (address & 0xfffff); break;
	}
	uint8_t value;
	if (ws.hasFlash && (C.flash.idmode || C.flash.fastmode)) {
		uint16_t const data = flashRead(offset >> 1, true);
		value = (uint8_t) (address & 1 ? data >> 8 : data);
	} else {
		value = ws.rom[offset & ws.romMask];
	}
	setOpenbus(busbyte, value);
	return value;
}

uint8_t wsCartReadRam(uint32_t address) {
	uint32_t const offset = (uint32_t) C.sramBank << 16 | (address & 0xffff);
	uint8_t value;
	if (C.flashEnable) {
		if (!ws.hasFlash) {
			return (uint8_t) C.openbus;
		}
		value = (uint8_t) flashRead(offset, false);
	} else {
		if (!ws.hasSram) {
			return (uint8_t) C.openbus;
		}
		value = ws.sram[offset & ws.sramMask];
	}
	setOpenbus(0, value);
	return value;
}

void wsCartWriteRam(uint32_t address, uint8_t data) {
	setOpenbus(0, data);
	uint32_t const offset = (uint32_t) C.sramBank << 16 | (address & 0xffff);
	if (C.flashEnable) {
		if (ws.hasFlash) {
			flashWrite(offset, data);
		}
	} else if (ws.hasSram) {
		ws.sram[offset & ws.sramMask] = data;
	}
}

// rtc.cpp: the 2003 mapper's clock (Seiko's S-3511A), counted from a 32.768 kHz thread

#define RTC_YEAR ws.m.rtcRam[0]
#define RTC_MONTH ws.m.rtcRam[1]
#define RTC_DAY ws.m.rtcRam[2]
#define RTC_WEEKDAY ws.m.rtcRam[3]
#define RTC_HOUR ws.m.rtcRam[4]
#define RTC_MINUTE ws.m.rtcRam[5]
#define RTC_SECOND ws.m.rtcRam[6]
#define RTC_STATUS ws.m.rtcRam[7]
#define RTC_ALARM_HOUR ws.m.rtcRam[16]
#define RTC_ALARM_MINUTE ws.m.rtcRam[17]

static uint8_t bcdIncrement(uint8_t* data) {
	if ((*data & 0x0f) >= 0x09) {
		*data = (uint8_t) ((*data & 0xf0) + 0x10);
	} else {
		(*data)++;
	}
	return *data;
}

static void tickSecond(void) {
	if (bcdIncrement(&RTC_SECOND) < 0x60) {
		return;
	}
	RTC_SECOND = 0;
	if (bcdIncrement(&RTC_MINUTE) < 0x60) {
		return;
	}
	RTC_MINUTE = 0;
	if (RTC_STATUS & 0x40) { // 24-hour clock
		if ((bcdIncrement(&RTC_HOUR) & 0x7f) < 0x24) {
			return;
		}
		RTC_HOUR &= 0xc0;
	} else { // 12-hour clock
		if ((bcdIncrement(&RTC_HOUR) & 0x7f) < 0x12) {
			return;
		}
		RTC_HOUR &= 0xc0;
		RTC_HOUR ^= 0x80;
	}
	RTC_WEEKDAY = (uint8_t) ((uint8_t) (RTC_WEEKDAY + 1) % 7);
	// Not ares's (docs/OPEN.md): ares looks the month's length up by the month's BCD value, so each month
	// gets the next one's length, and past its table's end from October; and it takes a leap year from the
	// BCD year's low two bits, which misses 12, 16 and the like and counts 10, 14 and 18, and never year 0.
	// This takes the month and year as the numbers they are: January 1, a month that isn't one 31 days, a
	// year divisible by 4 a leap year (the chip's years are 2000-2099).
	static const uint8_t bcdDaysInMonth[12] = { 0x31, 0x28, 0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x30, 0x31, 0x30, 0x31 };
	unsigned const month = (RTC_MONTH >> 4) * 10u + (RTC_MONTH & 15);
	unsigned const year = (RTC_YEAR >> 4) * 10u + (RTC_YEAR & 15);
	unsigned days = month >= 1 && month <= 12 ? bcdDaysInMonth[month - 1] : 0x31;
	if (month == 2 && year % 4 == 0) {
		days++;
	}
	if (bcdIncrement(&RTC_DAY) <= days) {
		return;
	}
	RTC_DAY = 1;
	if (bcdIncrement(&RTC_MONTH) <= 0x12) {
		return;
	}
	RTC_MONTH = 1;
	bcdIncrement(&RTC_YEAR);
}

static void checkAlarm(void) {
	// ares: "a lot of this is vaguely informed guesswork"
	uint8_t const status = RTC_STATUS;
	if (status & 0x08) { // per-minute edge or steady
		if (C.rtc.counter < 256) {
			wsIrqLevel(WS_IRQ_CARTRIDGE, 1);
		}
		if ((status & 0x02) && RTC_SECOND == 0x30 && C.rtc.counter == 0) {
			wsIrqLevel(WS_IRQ_CARTRIDGE, 0);
		}
	} else if (status & 0x02) { // the chosen frequency, steady
		uint16_t const duty = (uint16_t) ((C.rtc.counter << 1) ^ 0xffff);
		uint16_t const mask = (uint16_t) (RTC_ALARM_HOUR | RTC_ALARM_MINUTE << 8);
		wsIrqLevel(WS_IRQ_CARTRIDGE, (duty & mask) != 0);
	} else if (status & 0x20) { // the alarm
		if (status & 0x40) {
			wsIrqLevel(WS_IRQ_CARTRIDGE, (RTC_HOUR & 0x3f) == (RTC_ALARM_HOUR & 0x3f) &&
				(RTC_MINUTE & 0x7f) == (RTC_ALARM_MINUTE & 0x7f));
		} else {
			wsIrqLevel(WS_IRQ_CARTRIDGE, (RTC_HOUR & 0xbf) == (RTC_ALARM_HOUR & 0xbf) &&
				(RTC_MINUTE & 0x7f) == (RTC_ALARM_MINUTE & 0x7f));
		}
	} else {
		wsIrqLevel(WS_IRQ_CARTRIDGE, 0);
	}
}

static void initRegs(bool reset) {
	RTC_YEAR = 0;
	RTC_MONTH = 1;
	RTC_DAY = 1;
	RTC_WEEKDAY = 0;
	RTC_HOUR = 0;
	RTC_MINUTE = 0;
	RTC_SECOND = 0;
	RTC_STATUS = reset ? 0x00 : 0x82;
	RTC_ALARM_HOUR = 0x00;
	RTC_ALARM_MINUTE = reset ? 0x00 : 0x80;
}

static void rtcFetch(void) {
	uint8_t data = 0;
	switch (C.rtc.command & 0x0e) {
	case 0x02: // STATUS
		data = RTC_STATUS;
		RTC_STATUS &= 0x7f;
		C.rtc.index = 1;
		C.rtc.active = 0;
		break;
	case 0x04: // DATETIME
		switch (C.rtc.index) {
		case 0: data = RTC_YEAR; break;
		case 1: data = RTC_MONTH; break;
		case 2: data = RTC_DAY; break;
		case 3: data = RTC_WEEKDAY; break;
		case 4: data = RTC_HOUR; break;
		case 5: data = RTC_MINUTE; break;
		case 6: data = RTC_SECOND; break;
		default: break;
		}
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 7) {
			C.rtc.active = 0;
		}
		break;
	case 0x06: // TIME
		switch (C.rtc.index) {
		case 0: data = RTC_HOUR; break;
		case 1: data = RTC_MINUTE; break;
		case 2: data = RTC_SECOND; break;
		default: break;
		}
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 3) {
			C.rtc.active = 0;
		}
		break;
	case 0x08: // ALARM
		switch (C.rtc.index) {
		case 0: data = RTC_ALARM_HOUR; break;
		case 1: data = RTC_ALARM_MINUTE; break;
		default: break;
		}
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 2) {
			C.rtc.active = 0;
		}
		break;
	case 0x0a: // nothing
		data = 0xff;
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 2) {
			C.rtc.active = 0;
		}
		break;
	default:
		break;
	}
	C.rtc.ready = 1;
	C.rtc.fetchedData = data;
}

static uint8_t rtcRead(void) {
	uint8_t const data = C.rtc.fetchedData;
	if (!C.rtc.active) {
		C.rtc.ready = 0;
	}
	if (C.rtc.active && (C.rtc.command & 1)) {
		rtcFetch();
	}
	return data;
}

static void rtcWrite(uint8_t data) {
	C.rtc.fetchedData = data;
	if (!C.rtc.active) {
		C.rtc.ready = 0;
	}
	if (!C.rtc.active || (C.rtc.command & 1)) {
		return;
	}
	switch (C.rtc.command & 0x0e) {
	case 0x02: // STATUS
		RTC_STATUS = (uint8_t) ((RTC_STATUS & ~0x6au) | (data & 0x6a));
		C.rtc.active = 0;
		break;
	case 0x04: // DATETIME
		switch (C.rtc.index) {
		case 0: RTC_YEAR = data; break;
		case 1: RTC_MONTH = data; break;
		case 2: RTC_DAY = data; break;
		case 3: RTC_WEEKDAY = data; break;
		case 4: RTC_HOUR = data; break;
		case 5: RTC_MINUTE = data; break;
		case 6: RTC_SECOND = (uint8_t) ((RTC_SECOND & 0x80) | (data & 0x7f)); break;
		default: break;
		}
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 7) {
			C.rtc.active = 0;
		}
		break;
	case 0x06: // TIME
		switch (C.rtc.index) {
		case 0: RTC_HOUR = data; break;
		case 1: RTC_MINUTE = data; break;
		case 2: RTC_SECOND = (uint8_t) ((RTC_SECOND & 0x80) | (data & 0x7f)); break;
		default: break;
		}
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 3) {
			C.rtc.active = 0;
		}
		break;
	case 0x08: // ALARM
		switch (C.rtc.index) {
		case 0: RTC_ALARM_HOUR = data; break;
		case 1: RTC_ALARM_MINUTE = data; break;
		default: break;
		}
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 2) {
			C.rtc.active = 0;
		}
		break;
	case 0x0a: // nothing
		C.rtc.index = (C.rtc.index + 1) & 15;
		if (C.rtc.index >= 2) {
			C.rtc.active = 0;
		}
		break;
	default:
		C.rtc.active = 0;
		break;
	}
}

static uint8_t rtcControlRead(void) {
	return (uint8_t) ((C.rtc.command & 15) | C.rtc.active << 4 | C.rtc.ready << 7);
}

static void rtcControlWrite(uint8_t data) {
	C.rtc.command = data & 15;
	C.rtc.active = data >> 4 & 1;
	if (C.rtc.active) {
		switch (C.rtc.command & 0x0e) {
		case 0x00: // RESET
			initRegs(true);
			C.rtc.active = 0;
			break;
		case 0x02: case 0x04: case 0x06: case 0x08: case 0x0a:
			C.rtc.index = 0;
			break;
		default:
			break;
		}
	}
	C.rtc.ready = 1;
	if (C.rtc.active && (C.rtc.command & 1)) {
		rtcFetch();
	}
	if (C.rtc.active && !(C.rtc.command & 1)) {
		rtcWrite(C.rtc.fetchedData);
	}
}

void wsRtcRun(void) {
	C.rtc.counter = (C.rtc.counter + 1) & 0x7fff;
	if (C.rtc.counter == 0) {
		tickSecond();
	}
	checkAlarm();
	ws.m.clock[WS_RTC] += ws.scalar[WS_RTC];
}

// The time since the save was written, run on (at most five years' worth); a new save's (all 0xff)
// stays as it is, and a status with bits that are always 0 set starts the clock afresh
void wsRtcLoad(int64_t now) {
	uint64_t timestamp = 0;
	for (int n = 0; n < 8; n++) {
		timestamp |= (uint64_t) ws.m.rtcRam[8 + n] << 8 * n;
	}
	if (!timestamp || !(timestamp + 1)) {
		return;
	}
	if (RTC_STATUS & 0x15) {
		initRegs(false);
		return;
	}
	timestamp = (uint64_t) now - timestamp;
	if (timestamp < 60ull * 60 * 24 * 365 * 5) {
		while (timestamp--) {
			tickSecond();
		}
	}
}

void wsRtcSave(int64_t now) {
	for (int n = 0; n < 8; n++) {
		ws.m.rtcRam[8 + n] = (uint8_t) ((uint64_t) now >> 8 * n);
	}
}

// karnak.cpp: the Pocket Challenge V2's timer and ADPCM decoder, on a 384 kHz thread

static const int16_t adpcmAccumulatorStep[16][16] = {
	{ 0, 0, 1, 2, 3, 5, 7, 10, 0, 0, -1, -2, -3, -5, -7, -10 },
	{ 0, 1, 2, 3, 4, 6, 8, 13, 0, -1, -2, -3, -4, -6, -8, -13 },
	{ 0, 1, 2, 4, 5, 7, 10, 15, 0, -1, -2, -4, -5, -7, -10, -15 },
	{ 0, 1, 3, 4, 6, 9, 13, 19, 0, -1, -3, -4, -6, -9, -13, -19 },
	{ 0, 2, 3, 5, 8, 11, 15, 23, 0, -2, -3, -5, -8, -11, -15, -23 },
	{ 0, 2, 4, 7, 10, 14, 19, 29, 0, -2, -4, -7, -10, -14, -19, -29 },
	{ 0, 3, 5, 8, 12, 16, 22, 33, 0, -3, -5, -8, -12, -16, -22, -33 },
	{ 1, 4, 7, 10, 15, 20, 29, 43, -1, -4, -7, -10, -15, -20, -29, -43 },
	{ 1, 4, 8, 13, 18, 25, 35, 53, -1, -4, -8, -13, -18, -25, -35, -53 },
	{ 1, 6, 10, 16, 22, 31, 43, 64, -1, -6, -10, -16, -22, -31, -43, -64 },
	{ 2, 7, 12, 19, 27, 37, 51, 76, -2, -7, -12, -19, -27, -37, -51, -76 },
	{ 2, 9, 16, 24, 34, 46, 64, 96, -2, -9, -16, -24, -34, -46, -64, -96 },
	{ 3, 11, 19, 29, 41, 57, 79, 117, -3, -11, -19, -29, -41, -57, -79, -117 },
	{ 4, 13, 24, 36, 50, 69, 96, 143, -4, -13, -24, -36, -50, -69, -96, -143 },
	{ 4, 16, 29, 44, 62, 85, 118, 175, -4, -16, -29, -44, -62, -85, -118, -175 },
	{ 6, 20, 36, 54, 76, 104, 144, 214, -6, -20, -36, -54, -76, -104, -144, -214 },
};
static const int8_t adpcmIndexStep[8] = { -1, -1, 0, 0, 1, 2, 2, 3 };

static void adpcmReset(void) {
	C.karnak.adpcmAccumulator = 0x100;
	C.karnak.adpcmInputShift = 0;
	C.karnak.adpcmStepIndex = 0;
}

static void adpcmNext(unsigned sample) {
	sample &= 15;
	C.karnak.adpcmAccumulator = (uint16_t) ((C.karnak.adpcmAccumulator +
		adpcmAccumulatorStep[C.karnak.adpcmStepIndex & 15][sample]) & 0x3ff);
	int const index = C.karnak.adpcmStepIndex + adpcmIndexStep[sample & 7];
	C.karnak.adpcmStepIndex = (int8_t) (index < 0 ? 0 : index > 15 ? 15 : index);
}

void wsKarnakRun(void) {
	if (C.karnak.enable) {
		if (!C.karnak.timerCounter) {
			C.karnak.timerCounter = (uint16_t) (((C.karnak.timerPeriod + 1) * 2) & 0x1ff);
		}
		C.karnak.timerCounter = (C.karnak.timerCounter - 1) & 0x1ff;
	}
	wsIrqLevel(WS_IRQ_CARTRIDGE, C.karnak.enable && !C.karnak.timerCounter);
	ws.m.clock[WS_KARNAK] += ws.scalar[WS_KARNAK];
}

// cartridge.cpp

void wsCartPower(void) {
	if (ws.hasEeprom) {
		wsEepromPower(&ws.m.cartEeprom);
	}
	if (ws.hasRtc) {
		ws.m.clock[WS_RTC] = 0;
		C.rtc.command = C.rtc.active = C.rtc.ready = C.rtc.index = 0;
		C.rtc.counter = 0;
		C.rtc.fetchedData = 0xff;
	}
	if (ws.hasFlash) {
		memset(&C.flash, 0, sizeof C.flash);
	}
	if (ws.hasKarnak) {
		ws.m.clock[WS_KARNAK] = 0;
		C.karnak.enable = 0;
		C.karnak.timerPeriod = 0;
		C.karnak.timerCounter = 0;
		adpcmReset();
	}
	C.romBank2 = C.sramBank = C.romBank0 = C.romBank1 = 0xffff;
	C.gpoEnable = C.gpoData = C.flashEnable = 0;
}

// io.cpp

uint8_t wsCartReadIO(uint8_t port) {
	unsigned data = 0;
	switch (port) {
	case 0xc0: case 0xcf: data = C.romBank2 & 0xff; break; // BANK_ROM2
	case 0xc1: case 0xd0: data = C.sramBank & 0xff; break; // BANK_SRAM
	case 0xd1: data = C.sramBank >> 8; break;
	case 0xc2: case 0xd2: data = C.romBank0 & 0xff; break; // BANK_ROM0
	case 0xd3: data = C.romBank0 >> 8; break;
	case 0xc3: case 0xd4: data = C.romBank1 & 0xff; break; // BANK_ROM1
	case 0xd5: data = C.romBank1 >> 8; break;
	case 0xc4: data = wsEepromRead(&ws.m.cartEeprom, WS_EEPROM_DATA_LO, false); break;
	case 0xc5: data = wsEepromRead(&ws.m.cartEeprom, WS_EEPROM_DATA_HI, false); break;
	case 0xc6: data = wsEepromRead(&ws.m.cartEeprom, WS_EEPROM_COMMAND_LO, false); break;
	case 0xc7: data = wsEepromRead(&ws.m.cartEeprom, WS_EEPROM_COMMAND_HI, false); break;
	case 0xc8: data = wsEepromRead(&ws.m.cartEeprom, WS_EEPROM_STATUS, false); break;
	case 0xca: data = rtcControlRead(); break; // RTC_STATUS
	case 0xcb: // RTC_DATA: read (and its state moved on) even with no clock
		data = rtcRead();
		if (!ws.hasRtc) {
			data = 0xff;
		}
		break;
	case 0xcc: data = C.gpoEnable; break;
	case 0xcd: data = C.gpoData; break;
	case 0xce: data = C.flashEnable; break; // MEMORY_CTRL
	case 0xd6: data = (unsigned) C.karnak.enable << 7 | (C.karnak.timerPeriod & 0x7f); break; // KARNAK_TIMER
	case 0xd7: case 0xd8: data = 0xff; break; // KARNAK_ADPCM_INPUT
	case 0xd9: // KARNAK_ADPCM_OUTPUT
		if (C.karnak.adpcmAccumulator >= 0x300) {
			data = 0x00;
		} else if (C.karnak.adpcmAccumulator >= 0x200) {
			data = 0xff;
		} else {
			data = C.karnak.adpcmAccumulator >> 1;
		}
		break;
	default:
		break;
	}
	setOpenbus(0, (uint8_t) data);
	return (uint8_t) data;
}

void wsCartWriteIO(uint8_t port, uint8_t data) {
	setOpenbus(0, data);
	switch (port) {
	case 0xc0: case 0xcf: C.romBank2 = (uint16_t) ((C.romBank2 & 0xff00) | data); break;
	case 0xc1: case 0xd0: C.sramBank = (uint16_t) ((C.sramBank & 0xff00) | data); break;
	case 0xd1: C.sramBank = (uint16_t) ((C.sramBank & 0x00ff) | data << 8); break;
	case 0xc2: case 0xd2: C.romBank0 = (uint16_t) ((C.romBank0 & 0xff00) | data); break;
	case 0xd3: C.romBank0 = (uint16_t) ((C.romBank0 & 0x00ff) | data << 8); break;
	case 0xc3: case 0xd4: C.romBank1 = (uint16_t) ((C.romBank1 & 0xff00) | data); break;
	case 0xd5: C.romBank1 = (uint16_t) ((C.romBank1 & 0x00ff) | data << 8); break;
	case 0xc4: wsEepromWrite(&ws.m.cartEeprom, WS_EEPROM_DATA_LO, data, false); break;
	case 0xc5: wsEepromWrite(&ws.m.cartEeprom, WS_EEPROM_DATA_HI, data, false); break;
	case 0xc6: wsEepromWrite(&ws.m.cartEeprom, WS_EEPROM_COMMAND_LO, data, false); break;
	case 0xc7: wsEepromWrite(&ws.m.cartEeprom, WS_EEPROM_COMMAND_HI, data, false); break;
	case 0xc8: wsEepromWrite(&ws.m.cartEeprom, WS_EEPROM_STATUS, data, false); break;
	case 0xca: // RTC_CMD
		if (ws.hasRtc) {
			rtcControlWrite(data & 0x1f);
		}
		break;
	case 0xcb: // RTC_DATA
		if (ws.hasRtc) {
			rtcWrite(data);
		}
		break;
	case 0xcc: C.gpoEnable = data; break;
	case 0xcd: C.gpoData = data; break;
	case 0xce: C.flashEnable = data & 1; break;
	case 0xd6: // KARNAK_TIMER
		C.karnak.enable = data >> 7;
		C.karnak.timerPeriod = data & 0x7f;
		if (!C.karnak.enable) {
			adpcmReset();
		}
		break;
	case 0xd8: // KARNAK_ADPCM_INPUT: the low nibble, then the high
		if (!C.karnak.enable) {
			return;
		}
		adpcmNext(data >> (C.karnak.adpcmInputShift ? 0 : 4));
		C.karnak.adpcmInputShift ^= 1;
		break;
	default:
		break;
	}
}

// The 93LCx6 (m93lcx6.cpp). Its shift registers push bits in at the bottom and take them out there too,
// and ignore 0s until the first 1 (the start bit).

static void inFlush(struct WsEeprom* e) {
	e->inValue = e->inCount = 0;
}

static void outFlush(struct WsEeprom* e) {
	e->outValue = e->outCount = 0;
}

static void inWrite(struct WsEeprom* e, unsigned bit) {
	if (!bit && !e->inCount) {
		return;
	}
	e->inValue = e->inValue << 1 | bit;
	e->inCount++;
}

static unsigned inRead(struct WsEeprom* e) {
	unsigned const bit = e->inValue & 1;
	e->inValue >>= 1;
	e->inCount--;
	return bit;
}

static void outWrite(struct WsEeprom* e, unsigned bit) {
	if (!bit && !e->outCount) {
		return;
	}
	e->outValue = e->outValue << 1 | bit;
	e->outCount++;
}

static unsigned outRead(struct WsEeprom* e) {
	unsigned const bit = e->outValue & 1;
	e->outValue >>= 1;
	e->outCount--;
	return bit;
}

static bool inAddress(const struct WsEeprom* e, unsigned* address) {
	if (e->inCount < 3 + e->addressLength) {
		return false;
	}
	*address = e->inValue >> (e->inCount - (3 + e->addressLength)) & ((1u << e->addressLength) - 1);
	return true;
}

static bool inData(const struct WsEeprom* e, unsigned* data) {
	if (e->inCount < 3 + e->addressLength + e->dataLength) {
		return false;
	}
	*data = e->inValue >> (e->inCount - (3 + e->addressLength + e->dataLength)) & ((1u << e->dataLength) - 1);
	return true;
}

static void setBit(struct WsEeprom* e, uint32_t address, unsigned index, unsigned bit) {
	uint8_t* const byte = &e->data[(address + ((index >> 3 & 1) ^ !e->endian)) & 2047];
	*byte = (uint8_t) ((*byte & ~(1u << (index & 7))) | bit << (index & 7));
}

static unsigned getBit(const struct WsEeprom* e, uint32_t address, unsigned index) {
	return e->data[(address + ((index >> 3 & 1) ^ !e->endian)) & 2047] >> (index & 7) & 1;
}

static void edge(struct WsEeprom* e) {
	if (e->inCount < 1) {
		return; // waiting for the start bit
	}
	if ((e->inValue >> (e->inCount - 1) & 1) != 1) {
		inFlush(e);
		return;
	}
	if (e->inCount < 3) {
		return; // the opcode
	}
	unsigned const opcode = e->inValue >> (e->inCount - 3) & 3;
	unsigned address;
	if (!inAddress(e, &address)) {
		return;
	}
	address = (address << (e->width == 16)) & (e->size - 1);
	unsigned data;
	if (opcode == 0) {
		switch (e->inValue >> (e->inCount - 5) & 3) {
		case 0: // EWDS
			e->writable = 0;
			inFlush(e);
			return;
		case 1: // WRAL
			if (!inData(e, &data)) {
				return;
			}
			if (!e->writable) {
				inFlush(e);
				return;
			}
			if (e->width == 8) {
				data = (data | data << 8) & 0xffff;
			}
			for (uint32_t a = 0; a < e->size; a += 2) {
				for (unsigned index = 0; index < 16; index++) {
					setBit(e, a, index, data >> index & 1);
				}
			}
			e->busy = 16;
			inFlush(e);
			return;
		case 2: // ERAL
			if (!e->writable) {
				inFlush(e);
				return;
			}
			memset(e->data, 0xff, sizeof e->data);
			e->busy = 8;
			inFlush(e);
			return;
		default: // EWEN
			e->writable = 1;
			inFlush(e);
			return;
		}
	}
	if (opcode == 1) { // WRITE
		if (!inData(e, &data)) {
			return;
		}
		if (!e->writable) {
			inFlush(e);
			return;
		}
		for (unsigned index = 0; index < e->width; index++) {
			setBit(e, address, index & 15, inRead(e));
		}
		e->busy = 4;
		inFlush(e);
		return;
	}
	if (opcode == 2) { // READ: a dummy bit after the data
		outFlush(e);
		for (unsigned index = 0; index < e->width; index++) {
			outWrite(e, getBit(e, address, index & 15));
		}
		outWrite(e, 0);
		return;
	}
	// ERASE
	if (!e->writable) {
		inFlush(e);
		return;
	}
	for (unsigned index = 0; index < e->width; index++) {
		setBit(e, address, index & 15, 1);
	}
	e->busy = 4;
	inFlush(e);
}

void wsEepromAllocate(struct WsEeprom* e, uint32_t size, uint32_t width, bool endian, uint8_t fill) {
	if (size != 128 && size != 256 && size != 512 && size != 1024 && size != 2048) {
		return;
	}
	if (width != 8 && width != 16) {
		return;
	}
	e->size = size;
	e->width = width;
	e->endian = endian;
	memset(e->data, fill, sizeof e->data);
	e->dataLength = width;
	// The 93LC56 and 93LC76 have an extra dummy address bit
	if (size == 128) {
		e->addressLength = width == 16 ? 6 : 7;
	} else if (size <= 512) {
		e->addressLength = width == 16 ? 8 : 9;
	} else {
		e->addressLength = width == 16 ? 10 : 11;
	}
}

void wsEepromPower(struct WsEeprom* e) {
	e->busy = 0;
	inFlush(e);
	outFlush(e);
	e->read = e->write = e->command = 0;
	e->readComplete = e->control = e->protect = 0;
	e->ready = 1;
}

uint8_t wsEepromRead(struct WsEeprom* e, unsigned port, bool internal) {
	if (!e->size) {
		return 0xff;
	}
	switch (port) {
	case WS_EEPROM_DATA_LO: return (uint8_t) e->read;
	case WS_EEPROM_DATA_HI: return (uint8_t) (e->read >> 8);
	case WS_EEPROM_COMMAND_LO: return (uint8_t) e->command;
	case WS_EEPROM_COMMAND_HI: return (uint8_t) (e->command >> 8);
	default: // the status; the console's shows its protection in bit 7
		return (uint8_t) (e->readComplete | e->ready << 1 | (e->control & 15) << 4 | (internal ? e->protect << 7 : 0));
	}
}

// The console's EEPROM: once protected, only its first 0x30 words (ares's guess at the rule). A Color in
// mono mode treats its 93C86 as a 93C46, the address bits moved up.
static bool canWrite(const struct WsEeprom* e, uint16_t command, bool internal) {
	if (!internal || !e->protect) {
		return true;
	}
	if (ws.soc == WS_ASWAN) {
		return !(command & 0xc0) || (command & 0x3f) < 0x30;
	}
	return !(command & 0xc00) || (command & 0x3ff) < 0x30;
}

static uint16_t padCommand(uint16_t command, bool internal) {
	if (internal && ws.soc != WS_ASWAN && !wsColor()) {
		if (command & 0xc0) {
			return (uint16_t) (((command & 0xffc0) << 4) | (command & 0x3f));
		}
		return (uint16_t) (command << 4);
	}
	return command;
}

void wsEepromWrite(struct WsEeprom* e, unsigned port, uint8_t data, bool internal) {
	if (!e->size) {
		return;
	}
	switch (port) {
	case WS_EEPROM_DATA_LO: e->write = (uint16_t) ((e->write & 0xff00) | data); return;
	case WS_EEPROM_DATA_HI: e->write = (uint16_t) ((e->write & 0x00ff) | data << 8); return;
	case WS_EEPROM_COMMAND_LO: e->command = (uint16_t) ((e->command & 0xff00) | data); return;
	case WS_EEPROM_COMMAND_HI: e->command = (uint16_t) ((e->command & 0x00ff) | data << 8); return;
	default: break;
	}
	// The control port
	e->control = data >> 4;
	uint16_t const command = padCommand(e->command, internal);
	if (e->control == 1) { // read
		for (int index = 15; index >= 0; index--) {
			inWrite(e, command >> index & 1);
		}
		edge(e);
		outRead(e); // the dummy bit
		uint16_t read = 0;
		for (int index = 15; index >= 0; index--) {
			read = (uint16_t) (read | outRead(e) << index);
		}
		e->read = read;
		e->readComplete = 1;
	} else if (e->control == 2 && canWrite(e, command, internal)) { // write
		for (int index = 15; index >= 0; index--) {
			inWrite(e, command >> index & 1);
		}
		for (int index = 15; index >= 0; index--) {
			inWrite(e, e->write >> index & 1);
		}
		edge(e);
	} else if (e->control == 4 && canWrite(e, command, internal)) { // erase and the rest
		for (int index = 15; index >= 0; index--) {
			inWrite(e, command >> index & 1);
		}
		edge(e);
	} else if (e->control == 8) { // protect (the console's)
		e->protect = 1;
	}
	e->control = 0;
	e->ready = 1;
	inFlush(e);
	outFlush(e);
}
