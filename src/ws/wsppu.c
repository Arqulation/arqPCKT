/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ws/ws.h"

#include <math.h>
#include <string.h>

// ares's ws/ppu, its default mode: each line drawn whole at the start of its 256 clocks.

#define P (ws.m.ppu)

static inline bool planar(void) {
	return ws.m.mode != 7;
}

static inline bool packed(void) {
	return ws.m.mode == 7;
}

static inline unsigned depth(void) {
	return (ws.m.mode >> 1 & 3) != 3 ? 2 : 4;
}

static inline bool grayscale(void) {
	return !(ws.m.mode & 4);
}

// The display reads RAM wrapping within its size, with no open bus
static inline uint8_t iram8(uint16_t address) {
	return ws.m.iram[address & (ws.iramSize - 1)];
}

static inline uint16_t iram16(uint16_t address) {
	uint32_t const a = address & (ws.iramSize - 2);
	return (uint16_t) (ws.m.iram[a] | ws.m.iram[a | 1] << 8);
}

static inline uint32_t iram32(uint16_t address) {
	uint32_t const a = address & (ws.iramSize - 4);
	return ws.m.iram[a] | (uint32_t) ws.m.iram[a | 1] << 8 | (uint32_t) ws.m.iram[a | 2] << 16 |
		(uint32_t) ws.m.iram[a | 3] << 24;
}

// memory.cpp

static unsigned fetch(unsigned tile, unsigned x, unsigned y) {
	unsigned color = 0;
	x &= 7;
	y &= 7;
	tile &= grayscale() ? 0x1ff : 0x3ff;
	if (planar() && depth() == 2) {
		uint16_t const data = iram16((uint16_t) (0x2000 + (tile << 4) + (y << 1)));
		color = (data >> (7 - x) & 1) | (data >> (15 - x) & 1) << 1;
	}
	if (planar() && depth() == 4) {
		uint32_t const data = iram32((uint16_t) (0x4000 + (tile << 5) + (y << 2)));
		color = (data >> (7 - x) & 1) | (data >> (15 - x) & 1) << 1 | (data >> (23 - x) & 1) << 2 |
			(data >> (31 - x) & 1) << 3;
	}
	if (packed() && depth() == 2) {
		uint8_t const data = iram8((uint16_t) (0x2000 + (tile << 4) + (y << 1) + (x >> 2)));
		color = data >> (6 - ((x & 3) << 1)) & 3;
	}
	if (packed() && depth() == 4) {
		uint8_t const data = iram8((uint16_t) (0x4000 + (tile << 5) + (y << 2) + (x >> 1)));
		color = data >> (4 - ((x & 1) << 2)) & 15;
	}
	return color;
}

static uint16_t backdrop(uint8_t color) {
	if (grayscale()) {
		unsigned const luma = (15u - P.pool[color & 7]) & 15;
		return (uint16_t) (luma | luma << 4 | luma << 8);
	}
	return iram16((uint16_t) (0xfe00 + (color << 1))) & 0xfff;
}

static uint16_t palette(unsigned palette, unsigned color) {
	if (grayscale()) {
		unsigned const pool = P.palette[palette][color & 3];
		unsigned const luma = (15u - P.pool[pool]) & 15;
		return (uint16_t) (luma | luma << 4 | luma << 8);
	}
	return iram16((uint16_t) (0xfe00 + (palette << 5) + (color << 1))) & 0xfff;
}

static bool opaque(unsigned palette, unsigned color) {
	if (color) {
		return true;
	}
	return depth() == 2 && !(palette & 4);
}

// window.cpp

static void windowScanline(struct WsWindow* w) {
	w->enable[0] = w->enable[1];
	w->invert[0] = w->invert[1];
	w->x0[0] = w->x0[1];
	w->x1[0] = w->x1[1];
	w->y0[0] = w->y0[1];
	w->y1[0] = w->y1[1];
}

static bool windowInside(const struct WsWindow* w, uint8_t x, uint8_t y) {
	if ((x >= w->x0[0] && x <= w->x1[0]) || (x >= w->x1[0] && x <= w->x0[0])) {
		if ((y >= w->y0[0] && y <= w->y1[0]) || (y >= w->y1[0] && y <= w->y0[0])) {
			return true;
		}
	}
	return false;
}

static bool windowOutside(const struct WsWindow* w, uint8_t x, uint8_t y) {
	return x < w->x0[0] || x > w->x1[0] || y < w->y0[0] || y > w->y1[0];
}

// screen.cpp

static void screenScanline(struct WsScreen* s) {
	s->enable[0] = s->enable[1];
	s->mapBase[0] = s->mapBase[1];
	s->hscroll[0] = s->hscroll[1];
	s->vscroll[0] = s->vscroll[1];
}

// A tile's row of 8 colours, as fetch finds each
static void fetchRow(unsigned tile, unsigned y, uint8_t* row) {
	y &= 7;
	tile &= grayscale() ? 0x1ff : 0x3ff;
	if (planar() && depth() == 2) {
		uint16_t const data = iram16((uint16_t) (0x2000 + (tile << 4) + (y << 1)));
		for (unsigned x = 0; x < 8; x++) {
			row[x] = (uint8_t) ((data >> (7 - x) & 1) | (data >> (15 - x) & 1) << 1);
		}
	} else if (planar() && depth() == 4) {
		uint32_t const data = iram32((uint16_t) (0x4000 + (tile << 5) + (y << 2)));
		for (unsigned x = 0; x < 8; x++) {
			row[x] = (uint8_t) ((data >> (7 - x) & 1) | (data >> (15 - x) & 1) << 1 | (data >> (23 - x) & 1) << 2 |
				(data >> (31 - x) & 1) << 3);
		}
	} else if (packed() && depth() == 2) {
		for (unsigned x = 0; x < 8; x++) {
			uint8_t const data = iram8((uint16_t) (0x2000 + (tile << 4) + (y << 1) + (x >> 2)));
			row[x] = data >> (6 - ((x & 3) << 1)) & 3;
		}
	} else if (packed() && depth() == 4) {
		for (unsigned x = 0; x < 8; x++) {
			uint8_t const data = iram8((uint16_t) (0x4000 + (tile << 5) + (y << 2) + (x >> 1)));
			row[x] = data >> (4 - ((x & 1) << 2)) & 15;
		}
	} else {
		memset(row, 0, 8);
	}
}

// A screen's line, each pixel as ares's screen pixel finds it (a tile's 8 worked out once); its output
// left as the last pixel's
static void screenLine(struct WsScreen* s, uint8_t y, uint8_t* valid, uint16_t* colors) {
	if (!s->enable[0]) {
		memset(valid, 0, WS_WIDTH);
		memset(colors, 0, WS_WIDTH * sizeof *colors);
		s->output.valid = 0;
		s->output.color = 0;
		return;
	}
	uint8_t const sy = (uint8_t) (y + s->vscroll[0]);
	uint8_t tileValid[8];
	uint16_t tileColors[8];
	for (unsigned x = 0; x < WS_WIDTH; x++) {
		uint8_t const sx = (uint8_t) (x + s->hscroll[0]);
		if (x == 0 || !(sx & 7)) {
			unsigned const address = ((unsigned) (sx >> 3) << 1 | (unsigned) (sy >> 3) << 6 | (unsigned) s->mapBase[0] << 11) & 0x7fff;
			uint16_t const attributes = iram16((uint16_t) address);
			unsigned const tile = (attributes & 0x1ff) | (attributes >> 13 & 1) << 9;
			unsigned const pal = attributes >> 9 & 15;
			unsigned const hflip = (attributes >> 14 & 1) * 7;
			unsigned const vflip = (attributes >> 15 & 1) * 7;
			uint8_t row[8];
			fetchRow(tile, sy ^ vflip, row);
			for (unsigned i = 0; i < 8; i++) {
				unsigned const color = row[i ^ hflip];
				tileValid[i] = opaque(pal, color);
				tileColors[i] = tileValid[i] ? palette(pal, color) : 0;
			}
		}
		valid[x] = tileValid[sx & 7];
		colors[x] = tileColors[sx & 7];
	}
	s->output.valid = valid[WS_WIDTH - 1];
	s->output.color = colors[WS_WIDTH - 1];
}

// sprite.cpp

static void oamSyncScanline(void) {
	unsigned index = P.sprite.first & 127;
	unsigned const base = (unsigned) (P.sprite.oamBase & (grayscale() ? 0x1f : 0x3f)) << 9;
	unsigned const field = P.field & 1;
	unsigned const count = P.sprite.count < 128 ? P.sprite.count : 128;
	for (unsigned object = 0; object < count; object++) {
		P.sprite.oam[field][object] = iram32((uint16_t) (base + index * 4));
		index = (index + 1) & 127;
	}
	P.sprite.oamCount[field] = (uint8_t) count;
}

static void spriteScanline(uint8_t y) {
	P.sprite.enable[0] = P.sprite.enable[1];
	windowScanline(&P.sprite.window);
	P.sprite.objectCount = 0;
	if (!P.sprite.enable[0]) {
		return;
	}
	unsigned const field = !P.field;
	for (unsigned i = 0; i < P.sprite.oamCount[field]; i++) {
		uint32_t const attributes = P.sprite.oam[field][i];
		uint8_t const voffset = (uint8_t) (attributes >> 16);
		if ((uint8_t) (y - voffset) > 7) {
			continue;
		}
		P.sprite.objects[P.sprite.objectCount++] = attributes;
		if (P.sprite.objectCount == 32) {
			break;
		}
	}
}

// The sprites' line: at each pixel the first of the line's sprites (in their order) with a colour
// there that shows (a sprite behind screen 2 doesn't where it has a colour, and the search goes on), as
// ares's sprite pixel finds it; taken sprite by sprite, which keeps each pixel's order. Its output left
// as the last pixel's.
static void spriteLine(uint8_t y, const uint8_t* screen2, uint8_t* valid, uint16_t* colors) {
	memset(valid, 0, WS_WIDTH);
	memset(colors, 0, WS_WIDTH * sizeof *colors);
	P.sprite.output.valid = 0;
	P.sprite.output.color = 0;
	if (!P.sprite.enable[0]) {
		return;
	}
	for (unsigned i = 0; i < P.sprite.objectCount; i++) {
		uint32_t const attributes = P.sprite.objects[i];
		unsigned const tile = attributes & 0x1ff;
		unsigned const pal = (attributes >> 9 & 7) | 8;
		bool const region = attributes >> 12 & 1;
		bool const priority = attributes >> 13 & 1;
		unsigned const hflip = (attributes >> 14 & 1) * 7;
		unsigned const vflip = (attributes >> 15 & 1) * 7;
		uint8_t const voffset = (uint8_t) (attributes >> 16);
		uint8_t const hoffset = (uint8_t) (attributes >> 24);
		for (unsigned k = 0; k < 8; k++) {
			uint8_t const x = (uint8_t) (hoffset + k);
			if (x >= WS_WIDTH || valid[x]) {
				continue;
			}
			if (P.sprite.window.enable[0] && region != windowOutside(&P.sprite.window, x, y)) {
				continue;
			}
			unsigned const color = fetch(tile, k ^ hflip, (unsigned) (y - voffset) ^ vflip);
			if (opaque(pal, color)) {
				if (!priority && screen2[x]) {
					continue;
				}
				valid[x] = 1;
				colors[x] = palette(pal, color);
			}
		}
	}
	P.sprite.output.valid = valid[WS_WIDTH - 1];
	P.sprite.output.color = colors[WS_WIDTH - 1];
}

// dac.cpp

static void dacLine(uint16_t* line, const uint8_t* valid1, const uint16_t* colors1, const uint8_t* valid2,
	const uint16_t* colors2, const uint8_t* validS, const uint16_t* colorsS) {
	unsigned const back = backdrop(P.dac.backdrop[0]);
	bool const high = ws.model == WS_WONDERSWAN_COLOR && P.dac.contrast[0] == 1;
	for (unsigned x = 0; x < WS_WIDTH; x++) {
		unsigned color = back;
		if (P.dac.enable[0]) {
			if (valid1[x]) color = colors1[x];
			if (valid2[x]) color = colors2[x];
			if (validS[x]) color = colorsS[x];
			if (high) {
				// ares's rough model of the high contrast: each component times 1.5, at most 15
				unsigned result = 0;
				for (unsigned shift = 0; shift < 12; shift += 4) {
					unsigned const c = color >> shift & 15;
					result |= (c * 3 >= 31 ? 15 : c * 3 / 2) << shift;
				}
				color = result;
			}
		}
		line[x] = (uint16_t) color;
	}
}

// timer.cpp: true when the counter would reach 0, even if it's stopped

static bool timerStep(struct WsTimer* t) {
	uint16_t const next = (uint16_t) (t->counter - 1);
	if (t->enable && t->counter) {
		t->counter = next;
		if (t->repeat && !t->counter) {
			t->counter = t->frequency;
		}
	}
	return next == 0;
}

// ppu.cpp. A turn: the end of the last line (the line counter on, perhaps the frame's end), then this
// line's interrupts and drawing, and its 256 clocks. vtotal + 1 lines make a frame; below 143 there's no
// vblank, and the picture repeats down to line 144.

void wsPpuRun(void) {
	if (P.started) {
		P.vcounter++;
		if (P.vcounter == 144) {
			wsLinesDone();
		}
		unsigned const lines = P.vtotal + 1u > 144 ? P.vtotal + 1u : 144;
		if (P.vcounter >= lines) {
			P.vcounter = 0;
			P.field ^= 1;
			wsFrame();
		}
	}
	P.started = 1;

	if (P.vcounter == P.vcompare) {
		wsRaise(WS_IRQ_LINE_COMPARE);
	}
	if (timerStep(&P.htimer)) {
		wsRaise(WS_IRQ_HBLANK_TIMER);
	}
	if (P.vcounter < 144) {
		uint8_t const y = (uint8_t) (P.vcounter % (P.vtotal + 1u));
		screenScanline(&P.screen1);
		screenScanline(&P.screen2);
		windowScanline(&P.window2);
		spriteScanline(y);
		P.dac.enable[0] = P.dac.enable[1];
		P.dac.contrast[0] = P.dac.contrast[1];
		P.dac.backdrop[0] = P.dac.backdrop[1];
		uint16_t* const line = ws.m.lines + (y < WS_HEIGHT ? y : 0) * WS_WIDTH;
		// Not ares's way, with ares's result: each layer a line at a time, not each pixel through all of them
		uint8_t valid1[WS_WIDTH], valid2[WS_WIDTH], validS[WS_WIDTH];
		uint16_t colors1[WS_WIDTH], colors2[WS_WIDTH], colorsS[WS_WIDTH];
		screenLine(&P.screen1, y, valid1, colors1);
		screenLine(&P.screen2, y, valid2, colors2);
		if (P.window2.enable[0]) {
			for (unsigned x = 0; x < WS_WIDTH; x++) {
				bool const hidden = P.window2.invert[0] == 0 ? windowOutside(&P.window2, (uint8_t) x, y)
					: P.window2.invert[0] == 1 && windowInside(&P.window2, (uint8_t) x, y);
				if (hidden) {
					valid2[x] = 0;
					colors2[x] = 0;
				}
			}
			P.screen2.output.valid = valid2[WS_WIDTH - 1];
			P.screen2.output.color = colors2[WS_WIDTH - 1];
		}
		spriteLine(y, valid2, validS, colorsS);
		dacLine(line, valid1, colors1, valid2, colors2, validS, colorsS);
	} else if (P.vcounter == 144) {
		wsRaise(WS_IRQ_VBLANK);
		if (timerStep(&P.vtimer)) {
			wsRaise(WS_IRQ_VBLANK_TIMER);
		}
		oamSyncScanline();
	}
	// hcounter is 8 bits: 256 clocks leave it as it was
	ws.m.clock[WS_PPU] += 256 * ws.scalar[WS_PPU];
}

void wsPpuPower(void) {
	// The screen's buffers fill with its fill colour; the rotation stays (ares's screen keeps it)
	uint16_t const fill = ws.soc == WS_ASWAN ? 0xfff : 0;
	for (unsigned i = 0; i < WS_WIDTH * WS_HEIGHT; i++) {
		ws.m.lines[i] = fill;
	}
	uint8_t const rotation = P.rotation, unknown = P.dac.unknown;
	memset(&P, 0, sizeof P);
	P.rotation = rotation;
	P.dac.unknown = unknown;
	P.vsync = 155;
	P.vtotal = 158;
}

// The screen's rotation follows the LCD's orientation icons (ares's Automatic); the Pocket Challenge V2
// has none
static void updateOrientation(void) {
	if (ws.model == WS_POCKET_CHALLENGE_V2) {
		return;
	}
	if (P.icons & 2) {
		P.orientation = 1;
	}
	if (P.icons & 4) {
		P.orientation = 0;
	}
	P.rotation = P.orientation ? 90 : 0;
}

// io.cpp

uint8_t wsPpuReadIO(uint8_t port) {
	unsigned data = 0;
	switch (port) {
	case 0x00: // DISP_CTRL
		data = P.screen1.enable[1] | P.screen2.enable[1] << 1 | P.sprite.enable[1] << 2 |
			P.sprite.window.enable[1] << 3 | P.window2.invert[1] << 4 | P.window2.enable[1] << 5;
		break;
	case 0x01: // BACK_COLOR
		data = grayscale() ? P.dac.backdrop[1] & 7 : P.dac.backdrop[1];
		break;
	case 0x02: data = P.vcounter; break;  // LINE_CUR
	case 0x03: data = P.vcompare; break;  // LINE_CMP
	case 0x04: // SPR_BASE
		data = P.sprite.oamBase & (grayscale() ? 0x1f : 0x3f);
		break;
	case 0x05: data = P.sprite.first; break; // SPR_FIRST
	case 0x06: data = P.sprite.count; break; // SPR_COUNT
	case 0x07: // MAP_BASE
		if (grayscale()) {
			data = (P.screen1.mapBase[1] & 7) | (P.screen2.mapBase[1] & 7) << 4;
		} else {
			data = (P.screen1.mapBase[1] & 15) | (P.screen2.mapBase[1] & 15) << 4;
		}
		break;
	case 0x08: data = P.window2.x0[1]; break;
	case 0x09: data = P.window2.y0[1]; break;
	case 0x0a: data = P.window2.x1[1]; break;
	case 0x0b: data = P.window2.y1[1]; break;
	case 0x0c: data = P.sprite.window.x0[1]; break;
	case 0x0d: data = P.sprite.window.y0[1]; break;
	case 0x0e: data = P.sprite.window.x1[1]; break;
	case 0x0f: data = P.sprite.window.y1[1]; break;
	case 0x10: data = P.screen1.hscroll[1]; break;
	case 0x11: data = P.screen1.vscroll[1]; break;
	case 0x12: data = P.screen2.hscroll[1]; break;
	case 0x13: data = P.screen2.vscroll[1]; break;
	case 0x14: // LCD_CTRL
		data = P.dac.enable[1];
		if (ws.soc == WS_ASWAN) {
			data |= P.dac.unknown & 0xfe;
		}
		if (ws.soc == WS_SPHINX) {
			data |= (unsigned) P.dac.contrast[1] << 1 | (P.dac.unknown & 0xf0);
		}
		break;
	case 0x15: data = P.icons; break;  // LCD_ICON
	case 0x16: data = P.vtotal; break; // LCD_VTOTAL
	case 0x17: data = P.vsync; break;  // LCD_VSYNC
	case 0x1c: case 0x1d: case 0x1e: case 0x1f: { // PALMONO_POOL
		unsigned const i = (port & 3) << 1;
		data = P.pool[i] | P.pool[i | 1] << 4;
		break;
	}
	case 0xa2: // TMR_CTRL
		data = P.htimer.enable | P.htimer.repeat << 1 | P.vtimer.enable << 2 | P.vtimer.repeat << 3;
		break;
	case 0xa4: case 0xa5: data = P.htimer.frequency >> 8 * (port - 0xa4); break;
	case 0xa6: case 0xa7: data = P.vtimer.frequency >> 8 * (port - 0xa6); break;
	case 0xa8: case 0xa9: data = P.htimer.counter >> 8 * (port - 0xa8); break;
	case 0xaa: case 0xab: data = P.vtimer.counter >> 8 * (port - 0xaa); break;
	default:
		if (port >= 0x20 && port <= 0x3f) { // PALMONO
			unsigned const pal = port >> 1 & 15, i = (port & 1) << 1;
			data = P.palette[pal][i] | P.palette[pal][i | 1] << 4;
		}
		break;
	}
	return (uint8_t) data;
}

static void setByte(uint16_t* word, unsigned n, uint8_t data) {
	*word = (uint16_t) ((*word & ~(0xffu << 8 * n)) | (unsigned) data << 8 * n);
}

void wsPpuWriteIO(uint8_t port, uint8_t data) {
	switch (port) {
	case 0x00: // DISP_CTRL
		P.screen1.enable[1] = data & 1;
		P.screen2.enable[1] = data >> 1 & 1;
		P.sprite.enable[1] = data >> 2 & 1;
		P.sprite.window.enable[1] = data >> 3 & 1;
		P.window2.invert[1] = data >> 4 & 1;
		P.window2.enable[1] = data >> 5 & 1;
		break;
	case 0x01: P.dac.backdrop[1] = data; break;
	case 0x03: P.vcompare = data; break;
	case 0x04: P.sprite.oamBase = data & 0x3f; break;
	case 0x05: P.sprite.first = data & 0x7f; break;
	case 0x06: P.sprite.count = data; break;
	case 0x07: // MAP_BASE
		P.screen1.mapBase[1] = data & 15;
		P.screen2.mapBase[1] = data >> 4;
		break;
	case 0x08: P.window2.x0[1] = data; break;
	case 0x09: P.window2.y0[1] = data; break;
	case 0x0a: P.window2.x1[1] = data; break;
	case 0x0b: P.window2.y1[1] = data; break;
	case 0x0c: P.sprite.window.x0[1] = data; break;
	case 0x0d: P.sprite.window.y0[1] = data; break;
	case 0x0e: P.sprite.window.x1[1] = data; break;
	case 0x0f: P.sprite.window.y1[1] = data; break;
	case 0x10: P.screen1.hscroll[1] = data; break;
	case 0x11: P.screen1.vscroll[1] = data; break;
	case 0x12: P.screen2.hscroll[1] = data; break;
	case 0x13: P.screen2.vscroll[1] = data; break;
	case 0x14: // LCD_CTRL
		P.dac.enable[1] = data & 1;
		if (ws.soc == WS_ASWAN) {
			P.dac.unknown = (uint8_t) ((P.dac.unknown & 1) | (data & 0xfe));
		}
		if (ws.soc == WS_SPHINX) {
			P.dac.contrast[1] = data >> 1 & 1;
			P.dac.unknown = (uint8_t) ((P.dac.unknown & 0x0f) | (data & 0xf0));
		}
		break;
	case 0x15: // LCD_ICON
		P.icons = data & 0x3f;
		updateOrientation();
		break;
	case 0x16: P.vtotal = data; break;
	case 0x17: P.vsync = data; break;
	case 0x1c: case 0x1d: case 0x1e: case 0x1f: { // PALMONO_POOL
		unsigned const i = (port & 3) << 1;
		P.pool[i] = data & 15;
		P.pool[i | 1] = data >> 4;
		break;
	}
	case 0xa2: // TMR_CTRL
		P.htimer.enable = data & 1;
		P.htimer.repeat = data >> 1 & 1;
		P.vtimer.enable = data >> 2 & 1;
		P.vtimer.repeat = data >> 3 & 1;
		break;
	case 0xa4: case 0xa5: // HTMR_FREQ, which sets the counter too
		setByte(&P.htimer.frequency, port - 0xa4u, data);
		setByte(&P.htimer.counter, port - 0xa4u, data);
		break;
	case 0xa6: case 0xa7: // VTMR_FREQ
		setByte(&P.vtimer.frequency, port - 0xa6u, data);
		setByte(&P.vtimer.counter, port - 0xa6u, data);
		break;
	default:
		if (port >= 0x20 && port <= 0x3f) { // PALMONO: bits 0-2 stay 0 in palettes 4-7 and 12-15
			unsigned const pal = port >> 1 & 15, i = (port & 1) << 1;
			if ((port & 9) != 8) {
				P.palette[pal][i] = data & 7;
			}
			P.palette[pal][i | 1] = data >> 4 & 7;
		}
		break;
	}
}

// color.cpp: ares's colour emulation (on by default), as 0RGB8888 the way its screen takes 16-bit
// components (the top 8 bits)

static uint64_t normalize(uint64_t color, unsigned sourceDepth, unsigned targetDepth) {
	while (sourceDepth < targetDepth) {
		color = color << sourceDepth | color;
		sourceDepth += sourceDepth;
	}
	if (targetDepth < sourceDepth) {
		color >>= sourceDepth - targetDepth;
	}
	return color;
}

static uint32_t gammaBetween(uint32_t c, uint32_t lo, uint32_t hi) {
	return lo + (uint32_t) (pow(c / 15.0, 1 / 2.2) * (hi - lo));
}

void wsPpuColors(void) {
	for (uint32_t color = 0; color < 4096; color++) {
		uint32_t const b = color & 15, g = color >> 4 & 15, r = color >> 8 & 15;
		uint64_t R, G, B;
		if (ws.soc == WS_ASWAN) {
			// Like the Game Boy Pocket's screen
			R = gammaBetween(r, 0x2b2b, 0xe0e0);
			G = gammaBetween(g, 0x2b2b, 0xdbdb);
			B = gammaBetween(b, 0x2626, 0xcdcd);
		} else {
			// Like the Game Boy Color's
			R = r * 26 + g * 4 + b * 2;
			G = g * 24 + b * 8;
			B = r * 6 + g * 4 + b * 22;
			R = normalize(R < 480 ? R : 480, 9, 16);
			G = normalize(G < 480 ? G : 480, 9, 16);
			B = normalize(B < 480 ? B : 480, 9, 16);
		}
		ws.colors[color] = (uint32_t) ((R & 0xffff) >> 8 << 16 | (G & 0xffff) >> 8 << 8 | (B & 0xffff) >> 8);
	}
}
