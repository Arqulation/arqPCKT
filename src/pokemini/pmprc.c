/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "pm.h"

#include <string.h>

// The PRC and the LCD controller, from pm-dev-docs' PM_PRC, PM_RAM and LCD_Controller.
//
// The PRC's counter (0x208A) steps from 0x01 to 0x41 and wraps, 65 steps a frame. Each wrap moves its divider
// on; the frame in which the divider is at its top (the rate in 0x2081 picks 2-12 frames) is a PRC frame. In it,
// at count 0x17, the map and the sprites are drawn into the frame buffer (RAM 0x1000-0x12FF) if they're on, and
// the CPU waits 33 steps for them; at 0x38 the frame divider interrupt (0x04) is raised and, if copying is on,
// the frame buffer goes to the LCD controller's RAM, the CPU waits 11 more steps, and the copy interrupt (0x03)
// is raised when they are over. Those waits are the documents' timing table (67.7% and 16.9% of a frame).

#define M (pm.m)

static const uint8_t rateDivider[8] = { 3, 6, 9, 12, 2, 4, 6, 8 };
static const uint8_t mapWidth[4] = { 12, 16, 24, 24 }, mapHeight[4] = { 16, 12, 8, 16 };

#define RENDER_START 0x17
#define COPY_START 0x38
#define RENDER_STEPS (COPY_START - RENDER_START)
#define COPY_STEPS 11

void pmPrcPower(void) {
	M.prcCount = 1;
	M.prcDivider = 0;
	M.prcActive = 0;
	M.prcCopied = 0;
	memset(&M.lcd, 0, sizeof M.lcd);
	M.lcd.contrast = 0x20;
}

static void stall(unsigned steps) {
	M.stallUntil = M.time + (uint64_t) steps * PM_PRC_STATES * PM_TICKS_PER_STATE;
}

// The map: tiles of 8 bytes at mapBase, each byte a column of 8 pixels (bit 0 at the top), picked by the tile
// map at RAM 0x1360, drawn from the accepted scroll position
static void drawMap(void) {
	unsigned const size = M.reg[0x80] >> 4 & 3;
	unsigned const width = mapWidth[size];
	uint8_t const invert = M.reg[0x80] & 1 ? 0xff : 0;
	for (unsigned page = 0; page < 8; page++) {
		unsigned const y = page * 8 + M.scrollY;
		unsigned const row = y >> 3, shift = y & 7;
		for (unsigned x = 0; x < 96; x++) {
			unsigned const column = x + M.scrollX;
			unsigned const tile = M.ram[(0x360 + row * width + (column >> 3)) & 0xfff];
			unsigned byte = pmPeek(M.mapBase + tile * 8 + (column & 7)) >> shift;
			if (shift) {
				unsigned const below = M.ram[(0x360 + (row + 1) * width + (column >> 3)) & 0xfff];
				byte |= (unsigned) pmPeek(M.mapBase + below * 8 + (column & 7)) << (8 - shift);
			}
			M.ram[page * 96 + x] = (uint8_t) byte ^ invert;
		}
	}
}

// The sprites: 24 of 16x16 from the attributes at RAM 0x1300 (x, y, tile, flags: 8 on, 4 invert, 2 vertical
// flip, 1 horizontal flip), placed 16 pixels up and left; 64 bytes a tile at spriteBase: the left half's mask
// (top, bottom), its drawing (top, bottom), then the right half's. A set mask bit leaves the pixel. The last
// sprite is drawn first, so sprite 0 is on top.
static void drawSprites(void) {
	for (int i = 23; i >= 0; i--) {
		const uint8_t* const a = M.ram + 0x300 + 4 * i;
		if (!(a[3] & 8)) {
			continue;
		}
		int const left = (a[0] & 0x7f) - 16, top = (a[1] & 0x7f) - 16;
		uint32_t const base = M.spriteBase + a[2] * 64u;
		for (int px = 0; px < 16; px++) {
			int const x = left + px;
			if (x < 0 || x >= 96) {
				continue;
			}
			unsigned const sourceX = a[3] & 1 ? 15 - px : px;
			uint32_t const at = base + (sourceX >> 3) * 32 + (sourceX & 7);
			unsigned const mask = pmPeek(at) | pmPeek(at + 8) << 8;
			unsigned drawing = pmPeek(at + 16) | pmPeek(at + 24) << 8;
			if (a[3] & 4) {
				drawing = ~drawing;
			}
			for (int py = 0; py < 16; py++) {
				int const y = top + py;
				if (y < 0 || y >= 64) {
					continue;
				}
				unsigned const sourceY = a[3] & 2 ? 15 - py : py;
				if (mask >> sourceY & 1) {
					continue;
				}
				uint8_t* const byte = &M.ram[(y >> 3) * 96 + x];
				uint8_t const bit = (uint8_t) (1u << (y & 7));
				*byte = drawing >> sourceY & 1 ? *byte | bit : *byte & (uint8_t) ~bit;
			}
		}
	}
}

// The frame buffer into the LCD's pages 0-7, columns 0-95 as the display shows them
static void copyToLcd(void) {
	for (unsigned page = 0; page < 8; page++) {
		memcpy(M.lcd.ram[page], M.ram + page * 96, 96);
	}
}

void pmPrcStep(void) {
	unsigned const divider = rateDivider[M.reg[0x81] >> 1 & 7];
	if (++M.prcCount > 0x41) {
		M.prcCount = 1;
		M.prcDivider = M.prcDivider + 1u >= divider ? 0 : (uint8_t) (M.prcDivider + 1);
		pm.frameDone = true;
	}
	uint8_t const mode = M.reg[0x80];
	if (M.prcCount == RENDER_START) {
		M.prcActive = M.prcDivider == divider - 1;
		if (M.prcActive && (mode & 6)) {
			if (mode & 2) {
				drawMap();
			}
			if (mode & 4) {
				drawSprites();
			}
			stall(RENDER_STEPS);
		}
	} else if (M.prcCount == COPY_START && M.prcActive) {
		M.prcActive = 0;
		pmIrqRaise(0x27, 0x40);
		if (mode & 8) {
			copyToLcd();
			M.prcCopied = 1;
			stall(COPY_STEPS);
		}
	} else if (M.prcCopied && M.prcCount == COPY_START + COPY_STEPS - 0x41) {
		M.prcCopied = 0;
		pmIrqRaise(0x27, 0x80);
	}
}

// The registers 0x2080-0x208F
uint8_t pmPrcRead(unsigned reg) {
	switch (reg) {
	case 0x81:
		return (uint8_t) (M.prcDivider << 4 | (M.reg[reg] & 0x0f));
	case 0x8a:
		return M.prcCount;
	case 0x8b ... 0x8f:
		return 0;
	default:
		return M.reg[reg];
	}
}

// A scroll position is taken only when it keeps the screen inside the map; one that doesn't stays in the
// register but isn't used, and a later change of map size doesn't check it again (PM_PRC)
static void scroll(unsigned reg) {
	unsigned const size = M.reg[0x80] >> 4 & 3;
	if (reg == 0x85 && M.reg[0x85] <= mapHeight[size] * 8 - 64) {
		M.scrollY = M.reg[0x85];
	}
	if (reg == 0x86 && M.reg[0x86] <= mapWidth[size] * 8 - 96) {
		M.scrollX = M.reg[0x86];
	}
}

void pmPrcWrite(unsigned reg, uint8_t data) {
	static const uint8_t masks[16] = { 0x3f, 0x0f, 0xf8, 0xff, 0x1f, 0x7f, 0x7f, 0xc0, 0xff, 0x1f, 0, 0, 0, 0, 0, 0 };
	if (reg == 0x8a) {
		return;
	}
	M.reg[reg] = data & masks[reg & 15];
	M.mapBase = (uint32_t) M.reg[0x82] | M.reg[0x83] << 8 | (uint32_t) M.reg[0x84] << 16;
	M.spriteBase = (uint32_t) M.reg[0x87] | M.reg[0x88] << 8 | (uint32_t) M.reg[0x89] << 16;
	scroll(reg);
}

// ---- The LCD controller (LCD_Controller): an SED1565-like chip with 132 columns by 65 lines of RAM, 96 by 64
// of them shown. 0x20FE takes commands, 0x20FF data; both read back.

static unsigned lcdColumn(void) {
	struct PmLcd const* const l = &M.lcd;
	return l->reverseColumns ? 131u - l->column : l->column;
}

static void lcdCommand(uint8_t c) {
	struct PmLcd* const l = &M.lcd;
	if (l->contrastNext) {
		l->contrast = c & 0x3f;
		l->contrastNext = 0;
		return;
	}
	if (c < 0x10) {
		l->column = (uint8_t) ((l->column & 0xf0) | c);
	} else if (c < 0x18) {
		l->column = (uint8_t) ((c & 0x0f) << 4 | (l->column & 0x0f));
	} else if (c >= 0x40 && c < 0x80) {
		l->startLine = c & 0x3f;
	} else if (c == 0x81) {
		l->contrastNext = 1;
	} else if ((c & 0xfe) == 0xa0) {
		l->reverseColumns = c & 1;
	} else if ((c & 0xfe) == 0xa2) {
		l->bias = c & 1;
	} else if ((c & 0xfe) == 0xa4) {
		l->allOn = c & 1;
	} else if ((c & 0xfe) == 0xa6) {
		l->invert = c & 1;
	} else if ((c & 0xfe) == 0xae) {
		l->on = c & 1;
	} else if ((c & 0xf0) == 0xb0) {
		l->page = c & 0x0f;
	} else if ((c & 0xf0) == 0xc0) {
		l->reverseRows = c >> 3 & 1;
	} else if (c == 0xe0) {
		l->readModifyWrite = 1;
		l->savedColumn = l->column;
	} else if (c == 0xee) {
		l->readModifyWrite = 0;
		l->column = l->savedColumn;
	} else if (c == 0xe2) {
		l->startLine = 0, l->column = 0, l->page = 0, l->reverseRows = 0, l->readModifyWrite = 0;
		l->contrast = 0x20;
	}
}

static void lcdData(uint8_t d) {
	struct PmLcd* const l = &M.lcd;
	if (l->contrastNext) {
		l->contrast = d & 0x3f;
		l->contrastNext = 0;
		return;
	}
	if (l->page < 9 && l->column < 132) {
		l->ram[l->page][lcdColumn()] = d;
	}
	if (l->column < 131) {
		l->column++;
	}
}

uint8_t pmLcdRead(unsigned reg) {
	struct PmLcd* const l = &M.lcd;
	if (reg == 0xfe) {
		// The status: busy (never), ADC, display off, resetting (never)
		return (uint8_t) (l->reverseColumns << 6 | !l->on << 5);
	}
	uint8_t const d = l->page < 9 && l->column < 132 ? l->ram[l->page][lcdColumn()] : 0;
	if (!l->readModifyWrite && l->column < 131) {
		l->column++;
	}
	return d;
}

void pmLcdWrite(unsigned reg, uint8_t data) {
	if (reg == 0xfe) {
		lcdCommand(data);
	} else {
		lcdData(data);
	}
}

// The picture: a lit pixel dark, an unlit one light, in plain greys that the contrast moves (lit pixels fade
// below 0x20, unlit ones darken above 0x30), a guess until the panel is measured.
//
// The panel's liquid crystal turns slowly, and games make greys by drawing a pixel lit in some frames and not
// in others. So each pixel's shade moves halfway to where the frame puts it at each frame (each wrap of the
// PRC's counter, which refreshes the panel), and the picture shows the shade halfway through that move. A
// pixel lit every other frame then shows a steady half grey, and one lit two frames in three two thirds. These
// rates are ours, not measured; pm.rawFrames shows each frame as drawn instead. The shades are kept either way,
// so turning it on and off doesn't change the machine.
void pmLcdPicture(void) {
	struct PmLcd const* const l = &M.lcd;
	int const lit = l->contrast < 0x20 ? (0x20 - l->contrast) * 6 : 0;
	int const unlit = 255 - (l->contrast > 0x30 ? (l->contrast - 0x30) * 8 : 0);
	for (unsigned y = 0; y < PM_HEIGHT; y++) {
		unsigned const row = l->reverseRows ? 63 - y : y;
		unsigned const line = (row + l->startLine) & 63;
		const uint8_t* const page = l->ram[line >> 3];
		for (unsigned x = 0; x < PM_WIDTH; x++) {
			bool pixel = page[x] >> (line & 7) & 1;
			pixel = ((pixel ^ l->invert) | l->allOn) && l->on;
			unsigned const i = y * PM_WIDTH + x;
			int const was = M.shade[i], to = pixel ? 255 : 0, move = to - was;
			int const now = was + (move > 0 ? (move + 1) / 2 : (move - 1) / 2);
			M.shade[i] = (uint8_t) now;
			int const shown = pm.rawFrames ? to : (was + now + 1) / 2;
			uint32_t const grey = (uint32_t) (unlit + (lit - unlit) * shown / 255);
			pm.picture[i] = grey * 0x010101u;
		}
	}
}
