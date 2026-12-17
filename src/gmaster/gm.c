/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "gm.h"

#include <stdlib.h>
#include <string.h>

struct Gm gm;

#define U (gm.m.cpu)

static uint8_t updRead(uint16_t address);
static void updWrite(uint16_t address, uint8_t data);
static uint8_t updPortIn(int port);
static void updPortOut(int port, uint8_t data, uint64_t at);

#include "upd7810.inc"

// The LCD controllers (SED1520): A0 picks the status and commands (0) or the display RAM (1)

static void lcdPower(struct GmLcd* lcd) {
	memset(lcd, 0, sizeof *lcd);
	lcd->page = 3;
	lcd->adc = 1;
}

static uint8_t lcdRead(struct GmLcd* lcd, unsigned a0) {
	if (!a0) {
		return (uint8_t) (lcd->adc << 6 | lcd->on << 5);
	}
	// A read gives the latch, then fills it from the RAM (the first read after setting the address is a dummy)
	uint8_t const data = lcd->data;
	if (lcd->column < 80) {
		lcd->data = lcd->ram[lcd->page * 80 + lcd->column];
		if (!lcd->readModifyWrite) {
			lcd->column++;
		}
	} else {
		lcd->data = 0;
	}
	return data;
}

static void lcdWrite(struct GmLcd* lcd, unsigned a0, uint8_t data) {
	if (a0) {
		lcd->data = data;
		if (lcd->column < 80) {
			lcd->ram[lcd->page * 80 + lcd->column++] = data;
		}
		return;
	}
	if ((data & 0xfe) == 0xae) {
		lcd->on = data & 1;
	} else if ((data & 0xe0) == 0xc0) {
		lcd->startLine = data & 0x1f;
	} else if ((data & 0xfc) == 0xb8) {
		lcd->page = data & 3;
	} else if (!(data & 0x80)) {
		lcd->column = data & 0x7f;
	} else if ((data & 0xfe) == 0xa0) {
		lcd->adc = data & 1;
	} else if ((data & 0xfe) == 0xa4) {
		lcd->staticDrive = data & 1;
	} else if ((data & 0xfe) == 0xa8) {
		lcd->duty = data & 1;
	} else if (data == 0xe0) {
		lcd->readModifyWrite = 1;
		lcd->savedColumn = lcd->column;
	} else if (data == 0xee) {
		lcd->readModifyWrite = 0;
		lcd->column = lcd->savedColumn;
	} else if (data == 0xe2) {
		lcd->startLine = lcd->column = 0;
		lcd->page = 3;
	}
}

static void picture(void) {
	for (unsigned y = 0; y < GM_HEIGHT; y++) {
		const struct GmLcd* const lcd = &gm.m.lcd[y >> 5];
		unsigned const line = ((y & 31) + lcd->startLine) & 31; // the RAM line this row shows
		for (unsigned x = 0; x < GM_WIDTH; x++) {
			bool const dark = lcd->on && !lcd->staticDrive && (lcd->ram[(line >> 3) * 80 + x] >> (line & 7) & 1);
			gm.picture[y * GM_WIDTH + x] = dark ? 0x000000 : 0xffffff;
		}
	}
}

// The sound: the speaker's level, averaged over each sample's span (250 thirds of a state)

enum { SAMPLE_THIRDS = 250, LEVEL = 0x1800 };

static void soundTo(uint64_t until) {
	int32_t const level = gm.m.speaker ? LEVEL : -LEVEL;
	while (gm.m.soundAt < until) {
		uint64_t const end = (gm.m.soundSample + 1) * SAMPLE_THIRDS;
		uint64_t const to = until < end ? until : end;
		gm.m.soundSum += level * (int64_t) (to - gm.m.soundAt);
		gm.m.soundAt = to;
		if (to == end) {
			int32_t const in = (int32_t) (gm.m.soundSum / SAMPLE_THIRDS);
			// A DC blocker, as the speaker's coupling capacitor does
			gm.m.highPassOut = in - gm.m.highPassIn + (int32_t) (gm.m.highPassOut * 0.995);
			gm.m.highPassIn = in;
			int32_t out = gm.m.highPassOut;
			out = out > 32767 ? 32767 : out < -32768 ? -32768 : out;
			if (gm.soundFrames < GM_SOUND_MAX) {
				gm.sound[2 * gm.soundFrames] = gm.sound[2 * gm.soundFrames + 1] = (int16_t) out;
				gm.soundFrames++;
			}
			gm.m.soundSum = 0;
			gm.m.soundSample++;
		}
	}
}

// The bus

static uint8_t updRead(uint16_t address) {
	if (address < 0x1000) {
		return gm.bios[address];
	}
	if (address >= 0x8000) {
		return gm.rom[(address - 0x8000) % gm.romSize];
	}
	if (address >= 0x4000) {
		uint8_t data = 0; // nothing selected: nothing drives the bus (MAME reads 0)
		if (gm.m.chipSelect & 1) {
			data |= gm.m.ram[address & 0x7ff];
		}
		for (unsigned i = 0; i < 2; i++) {
			if (gm.m.chipSelect & (2 << i)) {
				data |= lcdRead(&gm.m.lcd[i], address & 1);
			}
		}
		return data;
	}
	return 0xff;
}

static void updWrite(uint16_t address, uint8_t data) {
	if (address < 0x4000 || address >= 0x8000) {
		return;
	}
	if (gm.m.chipSelect & 1) {
		gm.m.ram[address & 0x7ff] = data;
	}
	for (unsigned i = 0; i < 2; i++) {
		if (gm.m.chipSelect & (2 << i)) {
			lcdWrite(&gm.m.lcd[i], address & 1, data);
		}
	}
}

static uint8_t updPortIn(int port) {
	return port == UPD_PA ? (uint8_t) ~gm.m.keys : 0xff;
}

static void updPortOut(int port, uint8_t data, uint64_t at) {
	if (port != UPD_PC) {
		return;
	}
	gm.m.chipSelect = data & 7;
	uint8_t const speaker = (data >> 4) & 1;
	if (speaker != gm.m.speaker) {
		soundTo(at * 3);
		gm.m.speaker = speaker;
	}
}

// The machine

bool gmLoad(const uint8_t* rom, size_t romSize, const uint8_t* bios, size_t biosSize) {
	gmUnload();
	if (!bios || biosSize != sizeof gm.bios || !rom || !romSize || romSize > 0x8000) {
		return false;
	}
	gm.rom = malloc(romSize);
	if (!gm.rom) {
		return false;
	}
	memcpy(gm.rom, rom, romSize);
	gm.romSize = romSize;
	memcpy(gm.bios, bios, sizeof gm.bios);
	memset(&gm.m, 0, sizeof gm.m);
	gmPower();
	return true;
}

void gmUnload(void) {
	free(gm.rom);
	gm.rom = NULL;
	gm.romSize = 0;
}

void gmPower(void) {
	updPower();
	memset(gm.m.ram, 0, sizeof gm.m.ram);
	lcdPower(&gm.m.lcd[0]);
	lcdPower(&gm.m.lcd[1]);
	gm.m.chipSelect = 7; // port C's pins are inputs, pulled up
	gm.m.speaker = 1;
	gm.m.keys = 0;
	gm.m.frameEnd = GM_THIRDS_PER_FRAME;
	gm.m.soundAt = gm.m.soundSample = 0;
	gm.m.soundSum = 0;
	gm.m.highPassIn = gm.m.highPassOut = 0;
	picture();
}

void gmRunFrame(uint8_t keys) {
	gm.m.keys = keys;
	gm.soundFrames = 0;
	while (U.states * 3 < gm.m.frameEnd) {
		updStep();
	}
	soundTo(gm.m.frameEnd);
	gm.m.frameEnd += GM_THIRDS_PER_FRAME;
	picture();
}

size_t gmStateSize(void) {
	return sizeof gm.m;
}

void gmStateSave(uint8_t* data) {
	memcpy(data, &gm.m, sizeof gm.m);
}

bool gmStateLoad(const uint8_t* data, size_t size) {
	if (size < sizeof gm.m) {
		return false;
	}
	memcpy(&gm.m, data, sizeof gm.m);
	picture();
	return true;
}
