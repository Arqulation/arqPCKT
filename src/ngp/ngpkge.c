/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"

#include <string.h>

// ares's ngp/kge: the K1GE (the Neo Geo Pocket's display chip) and K2GE (the Color's). It draws a pixel
// each 3 clocks of 160 on a line of 515, for 152 of the 199 lines; vblank starts at line 152, where ares
// ends its frame.

#define M (ngp.m)
#define K (ngp.m.kge)
#define BIT(x, n) ((unsigned) ((x) >> (n)) & 1u)

static void draw(unsigned upTo);
static void pixelsReached(void);

static bool color(void) {
	return M.model == NGP_COLOR;
}

// ---- memory.cpp

static uint8_t readObject(uint8_t address) {
	struct NgpObject const* o = &K.sprite.objects[address >> 2];
	switch (address & 3) {
	case 0: return (uint8_t) o->character;
	case 1:
		return (uint8_t) (BIT(o->character, 8) | o->vchain << 1 | o->hchain << 2 | o->priority << 3 | o->palette << 5 |
			o->vflip << 6 | o->hflip << 7);
	case 2: return o->hoffset;
	default: return o->voffset;
	}
}

static void writeObject(uint8_t address, uint8_t data) {
	struct NgpObject* o = &K.sprite.objects[address >> 2];
	switch (address & 3) {
	case 0: o->character = (uint16_t) ((o->character & 0x100) | data); break;
	case 1:
		o->character = (uint16_t) ((o->character & 0xff) | (data & 1) << 8);
		o->vchain = (uint8_t) BIT(data, 1);
		o->hchain = (uint8_t) BIT(data, 2);
		o->priority = data >> 3 & 3;
		o->palette = (uint8_t) BIT(data, 5);
		o->vflip = (uint8_t) BIT(data, 6);
		o->hflip = (uint8_t) BIT(data, 7);
		break;
	case 2: o->hoffset = data; break;
	default: o->voffset = data; break;
	}
}

static uint8_t readColor(unsigned address) {
	if (!color()) {
		return 0x00;
	}
	uint16_t const c = K.colors[(address & 0x1ff) >> 1];
	return address & 1 ? (uint8_t) (c >> 8 & 15) : (uint8_t) c;
}

static void writeColor(unsigned address, uint8_t data) {
	if (!color()) {
		return;
	}
	uint16_t* c = &K.colors[(address & 0x1ff) >> 1];
	if (address & 1) {
		*c = (uint16_t) ((*c & 0x0ff) | (data & 15) << 8);
	} else {
		*c = (uint16_t) ((*c & 0xf00) | data);
	}
}

static uint8_t readAttribute(unsigned address) {
	struct NgpAttribute const* a = &K.attributes[(address & 0xfff) >> 1];
	if (!(address & 1)) {
		return (uint8_t) a->character;
	}
	return (uint8_t) (BIT(a->character, 8) | a->code << 1 | a->palette << 5 | a->vflip << 6 | a->hflip << 7);
}

static void writeAttribute(unsigned address, uint8_t data) {
	struct NgpAttribute* a = &K.attributes[(address & 0xfff) >> 1];
	if (!(address & 1)) {
		a->character = (uint16_t) ((a->character & 0x100) | data);
	} else {
		a->character = (uint16_t) ((a->character & 0xff) | (data & 1) << 8);
		a->code = data >> 1 & 15;
		a->palette = (uint8_t) BIT(data, 5);
		a->vflip = (uint8_t) BIT(data, 6);
		a->hflip = (uint8_t) BIT(data, 7);
	}
}

// A character's row: 2 bits a pixel, the leftmost in the top bits of the second byte
static uint8_t readCharacter(unsigned address) {
	uint8_t const* row = K.characters[(address & 0x1fff) >> 4][(address >> 1) & 7];
	if (!(address & 1)) {
		return (uint8_t) (row[7] | row[6] << 2 | row[5] << 4 | row[4] << 6);
	}
	return (uint8_t) (row[3] | row[2] << 2 | row[1] << 4 | row[0] << 6);
}

static void writeCharacter(unsigned address, uint8_t data) {
	uint8_t* row = K.characters[(address & 0x1fff) >> 4][(address >> 1) & 7];
	unsigned const first = address & 1 ? 0 : 4;
	row[first + 3] = data & 3;
	row[first + 2] = data >> 2 & 3;
	row[first + 1] = data >> 4 & 3;
	row[first + 0] = data >> 6 & 3;
}

uint8_t ngpKgeRead(uint32_t address) {
	address = 0x8000 | (address & 0x3fff);
	if (address >= 0x8200 && address <= 0x83ff) return readColor(address); // the Color's
	if (address >= 0x8800 && address <= 0x88ff) return readObject((uint8_t) address);
	if (address >= 0x8c00 && address <= 0x8c3f) return color() ? K.sprite.objects[address & 0x3f].code : 0x00;
	if (address >= 0x9000 && address <= 0x9fff) return readAttribute(address);
	if (address >= 0xa000 && address <= 0xbfff) return readCharacter(address);
	switch (address) {
	case 0x8000: return (uint8_t) (K.hblankEnableIRQ << 6 | K.vblankEnableIRQ << 7);
	case 0x8002: return K.window.hoffset;
	case 0x8003: return K.window.voffset;
	case 0x8004: return K.window.hlength;
	case 0x8005: return K.window.vlength;
	case 0x8006: return K.vlines;
	case 0x8008:
		pixelsReached();
		return (uint8_t) (K.hcounter >> 2);
	case 0x8009: return K.vcounter;
	case 0x8010: return (uint8_t) (K.vblankActive << 6 | K.characterOver << 7);
	case 0x8012: return (uint8_t) (K.window.color | K.negate << 7);
	case 0x8020: return K.sprite.hscroll;
	case 0x8021: return K.sprite.vscroll;
	case 0x8030: return (uint8_t) (K.planePriority << 7);
	case 0x8032: return K.plane[0].hscroll;
	case 0x8033: return K.plane[0].vscroll;
	case 0x8034: return K.plane[1].hscroll;
	case 0x8035: return K.plane[1].vscroll;
	case 0x8118:
		if (!color()) return 0x00;
		return (uint8_t) (K.backgroundColor | K.backgroundUnused << 3 | K.backgroundMode << 6);
	case 0x8400: return K.ledControl;
	case 0x8402: return K.ledFrequency;
	case 0x87e2:
		if (!color()) return 0x00;
		return (uint8_t) (K.colorMode << 7);
	case 0x87fe: return 0x3f; // the input port register (reserved)
	}
	if (address >= 0x8100 && address <= 0x8117) {
		unsigned const n = address - 0x8100;
		uint8_t const* palette = n < 8 ? K.sprite.palette[n >> 2] : K.plane[(n - 8) >> 3].palette[n >> 2 & 1];
		return palette[n & 3];
	}
	return 0x00;
}

// ares's IO's defaults, which a write of 0x52 to 0x87e0 brings back
static void ioReset(void) {
	K.vlines = 0xc6;
	K.vcounter = 0;
	K.hcounter = 0;
	K.hblankEnableIRQ = 1; // ares: should be 0
	K.vblankEnableIRQ = 1;
	K.hblankActive = 0;
	K.vblankActive = 0;
	K.characterOver = 0;
	K.planePriority = 0;
}

void ngpKgeWrite(uint32_t address, uint8_t data) {
	// The pixels the display has reached are drawn first, with what they saw
	if (K.stage == 1) {
		pixelsReached();
		draw(K.x);
	}
	address = 0x8000 | (address & 0x3fff);
	if (address >= 0x8200 && address <= 0x83ff) return writeColor(address, data);
	if (address >= 0x8800 && address <= 0x88ff) return writeObject((uint8_t) address, data);
	if (address >= 0x8c00 && address <= 0x8cff) {
		if (color()) {
			K.sprite.objects[address & 0x3f].code = data & 15;
		}
		return;
	}
	if (address >= 0x9000 && address <= 0x9fff) return writeAttribute(address, data);
	if (address >= 0xa000 && address <= 0xbfff) return writeCharacter(address, data);
	switch (address) {
	case 0x8000:
		K.hblankEnableIRQ = (uint8_t) BIT(data, 6);
		K.vblankEnableIRQ = (uint8_t) BIT(data, 7);
		return;
	case 0x8002: K.window.hoffset = data; return;
	case 0x8003: K.window.voffset = data; return;
	case 0x8004: K.window.hlength = data; return;
	case 0x8005: K.window.vlength = data; return;
	case 0x8006: K.vlines = data < 152 ? 152 : data; return; // (ares doesn't know if it can be less)
	case 0x8012:
		K.window.color = data & 7;
		K.negate = (uint8_t) BIT(data, 7);
		return;
	case 0x8020: K.sprite.hscroll = data; return;
	case 0x8021: K.sprite.vscroll = data; return;
	case 0x8030: K.planePriority = (uint8_t) BIT(data, 7); return;
	case 0x8032: K.plane[0].hscroll = data; return;
	case 0x8033: K.plane[0].vscroll = data; return;
	case 0x8034: K.plane[1].hscroll = data; return;
	case 0x8035: K.plane[1].vscroll = data; return;
	case 0x8118:
		K.backgroundColor = data & 7;
		K.backgroundUnused = data >> 3 & 7;
		K.backgroundMode = data >> 6;
		return;
	case 0x8400: K.ledControl = (uint8_t) ((K.ledControl & 7) | (data & 0xf8)); return;
	case 0x8402: K.ledFrequency = data; return;
	case 0x87e0:
		if (data == 0x52) {
			ioReset();
		}
		return;
	case 0x87e2:
		// The display's mode: only the BIOS may write it (a game that writes it in user mode expects to be
		// ignored, ares finds)
		if (color() && ngpPrivilegedMode()) {
			K.colorMode = (uint8_t) BIT(data, 7);
		}
		return;
	}
	// The palettes' entries 0 can't be written
	if (address >= 0x8100 && address <= 0x8117 && (address & 3)) {
		unsigned const n = address - 0x8100;
		uint8_t* palette = n < 8 ? K.sprite.palette[n >> 2] : K.plane[(n - 8) >> 3].palette[n >> 2 & 1];
		palette[n & 3] = data & 7;
	}
}

// ---- window.cpp, plane.cpp, sprite.cpp, dac.cpp: not ares's way, with ares's pixels. Each layer's
// pixels on a line are its final colours (the Color's palette looked up), 16 bits each: a plane's with
// NONE where it has none, the sprites' with their priority in bits 12 and 13 (0 where none). A plane's
// priority is the whole plane's, so the layers then mix in a fixed order, 8 pixels at a time.

#define NONE 0x8000u
#define SPAN (NGP_WIDTH + 16) // a line and a tile either side

typedef uint16_t u16x8 __attribute__((vector_size(16)));

// A plane's pixels on line y, a tile at a time, from the tile holding pixel x to the one holding end - 1;
// out[i] is pixel i (out has room for a tile either side)
static void planeLine(unsigned n, unsigned x, unsigned end, uint8_t y, uint16_t* out) {
	uint8_t const py = (uint8_t) (y + K.plane[n].vscroll);
	struct NgpAttribute const* row = &K.attributes[(unsigned) (py >> 3) << 5 | n << 10];
	uint8_t const* palettes = &K.plane[n].palette[0][0];
	bool const k2 = color();
	unsigned const mode = K.colorMode;
	unsigned const base = mode == 0 ? (n ? 0x80 : 0x40) : (n ? 0xe0 : 0xd0);
	uint8_t const hscroll = K.plane[n].hscroll;
	// Each tile's colours, by its palette (or in the colour mode 0, its code's low 4 bits)
	bool const byCode = k2 && mode == 0;
	uint16_t luts[16][4];
	for (unsigned key = 0; key < (byCode ? 16u : 2u); key++) {
		uint8_t const* palette = &palettes[(key & 1) * 4];
		luts[key][0] = NONE;
		for (unsigned i = 1; i < 4; i++) {
			if (!k2) {
				luts[key][i] = palette[i];
			} else if (mode == 0) {
				luts[key][i] = K.colors[base + ((key * 4u + i) & 63)];
			} else {
				luts[key][i] = K.colors[base + ((key * 8u + palette[i]) & 63)];
			}
		}
	}
	int sx = (int) x - (int) ((x + hscroll) & 7); // the screen pixel where its first tile starts
	for (; sx < (int) end; sx += 8) {
		uint8_t const px = (uint8_t) (sx + hscroll);
		struct NgpAttribute const* a = &row[px >> 3];
		uint8_t const* pixels = K.characters[a->character][a->vflip ? (py & 7) ^ 7 : py & 7];
		uint16_t const* const lut = luts[byCode ? a->code & 15 : a->palette & 1];
		uint16_t* o = out + sx;
		if (a->hflip) {
			for (unsigned i = 0; i < 8; i++) o[i] = lut[pixels[i ^ 7]];
		} else {
			for (unsigned i = 0; i < 8; i++) o[i] = lut[pixels[i]];
		}
	}
}

// The sprites on line y, in their order (ares buffers a line ahead and draws all 64 on one, as hardware
// does as long as the game leaves the display's memory alone while it draws; "character over" isn't
// emulated)
static void spriteBegin(uint8_t y) {
	for (unsigned n = 0; n < 64; n++) {
		K.sprite.tiles[n].priority = 0;
	}
	uint8_t count = 0, px = 0, py = 0;
	for (unsigned n = 0; n < 64; n++) {
		struct NgpObject const* o = &K.sprite.objects[n];
		uint8_t ox = o->hoffset;
		uint8_t oy = o->voffset;
		if (o->hchain) ox = (uint8_t) (ox + px);
		if (o->vchain) oy = (uint8_t) (oy + py);
		px = ox;
		py = oy;
		if (!o->priority) {
			continue; // invisible
		}
		ox = (uint8_t) (ox + K.sprite.hscroll);
		oy = (uint8_t) (y - (uint8_t) (oy + K.sprite.vscroll));
		if (oy >= 8) {
			continue;
		}
		if (o->vflip) oy ^= 7;
		struct NgpTile* t = &K.sprite.tiles[count++ & 63];
		t->x = ox;
		t->y = oy;
		t->character = o->character;
		t->priority = o->priority;
		t->palette = o->palette;
		t->hflip = o->hflip;
		t->code = o->code;
	}
}

// The sprites' pixels from x to end - 1, each the first of the line's sprites (in their order) with a
// colour there, as ares's sprite render finds it pixel by pixel; 0 where none has
static void spriteLine(unsigned x, unsigned end, uint16_t* out) {
	memset(out + x, 0, (end - x) * sizeof *out);
	bool const k2 = color();
	unsigned const mode = K.colorMode;
	for (unsigned n = 0; n < 64; n++) {
		struct NgpTile const* t = &K.sprite.tiles[n];
		if (!t->priority) {
			break; // (spriteBegin fills them from the first)
		}
		uint8_t const* pixels = K.characters[t->character][t->y & 7];
		uint8_t const* palette = K.sprite.palette[t->palette];
		uint16_t lut[4] = { 0, 0, 0, 0 };
		for (unsigned i = 1; i < 4; i++) {
			unsigned c;
			if (!k2) {
				c = palette[i];
			} else if (mode == 0) {
				c = K.colors[0x00 + ((t->code * 4u + i) & 63)];
			} else {
				c = K.colors[0xc0 + ((t->palette * 8u + palette[i]) & 63)];
			}
			lut[i] = (uint16_t) (c | (unsigned) t->priority << 12);
		}
		for (unsigned i = 0; i < 8; i++) {
			unsigned const px = (uint8_t) (t->x + i);
			if (px < x || px >= end || out[px]) {
				continue;
			}
			out[px] = lut[pixels[t->hflip ? i ^ 7 : i]];
		}
	}
}

// ---- kge.cpp: KGE::main. Its clock moves on 3 clocks a pixel and to 515 at the line's end; it runs
// from where it stopped until a step takes it past the CPU, where ares hands over to the CPU.

static void kgeStep(unsigned clocks) {
	M.clock[NGP_KGE] += (uint64_t) clocks * ngp.scalar[NGP_KGE];
}

// value where take is all ones, else c
static inline u16x8 pick(u16x8 c, u16x8 take, u16x8 value) {
	return (c & ~take) | (value & take);
}

// Not ares's way, with ares's result. ares's display takes a turn for each pixel (3 clocks), and the CPU
// sees two things of it on a line: the pixels drawn (what a write to the display's registers or memory
// changes from then on) and its counter at 0x8008. Neither changes anything else, so here the display's
// turn jumps to the pixels' end, where its hblank is, and works both out when the CPU looks: ares has
// drawn pixel x when its start (the line's start plus x pixels) is before the CPU's clock, as the
// display runs whenever the CPU passes it. Each pixel is drawn before anything it reads changes
// (ngpKgeWrite) or at the line's end.
static void draw(unsigned upTo) {
	unsigned const x = K.drawn;
	if (x >= upTo) {
		return;
	}
	// Whole blocks of 8 around the span, its pixels alone kept
	unsigned const x0 = x & ~7u, x1 = (upTo + 7) & ~7u;
	uint16_t planeBuffer[2][SPAN] __attribute__((aligned(16)));
	uint16_t sprites[NGP_WIDTH] __attribute__((aligned(16)));
	uint16_t* const plane1 = planeBuffer[0] + 8;
	uint16_t* const plane2 = planeBuffer[1] + 8;
	uint8_t const y = K.y;
	planeLine(0, x0, x1, y, plane1);
	planeLine(1, x0, x1, y, plane2);
	spriteLine(x0, x1, sprites);
	// plane 1 has priority 1 unless the priority bit gives it to plane 2
	uint16_t const* const low = K.planePriority ? plane1 : plane2;
	uint16_t const* const high = K.planePriority ? plane2 : plane1;

	// The development manual says only background mode 2 shows the background colour, but a game sets 0
	// and expects it, so ares takes the mode's low bit
	bool const k2 = color();
	uint16_t background = 0;
	if (!(K.backgroundMode & 1)) {
		background = K.backgroundColor;
		if (k2) background = K.colors[0xf0 + background];
	}
	uint16_t const window = k2 ? K.colors[0xf8 + K.window.color] : K.window.color;
	bool const rows = y >= K.window.voffset && y < (unsigned) K.window.voffset + K.window.vlength;
	uint16_t const h0 = rows ? K.window.hoffset : 0xffff;
	uint16_t const h1 = rows ? (uint16_t) (K.window.hoffset + K.window.hlength) : 0;
	uint16_t const flip = !k2 && K.negate ? 7 : 0;

	u16x8 const zero = { 0 }, none = zero + NONE, colors = zero + 0xfff;
	u16x8 const lane = { 0, 1, 2, 3, 4, 5, 6, 7 };
	uint16_t mixed[NGP_WIDTH] __attribute__((aligned(16)));
	for (unsigned b = x0; b < x1; b += 8) {
		u16x8 lo, hi, sp;
		memcpy(&lo, low + b, sizeof lo);
		memcpy(&hi, high + b, sizeof hi);
		memcpy(&sp, sprites + b, sizeof sp);
		u16x8 const priority = sp >> 12, spColor = sp & colors;
		u16x8 const xs = lane + (uint16_t) b;
		u16x8 const inside = (u16x8) ((xs >= h0) & (xs < h1));
		u16x8 c = zero + background;
		c = pick(c, (u16x8) (priority == 1), spColor);
		c = pick(c, (u16x8) ((lo & none) == 0), lo);
		c = pick(c, (u16x8) (priority == 2), spColor);
		c = pick(c, (u16x8) ((hi & none) == 0), hi);
		c = pick(c, (u16x8) (priority == 3), spColor);
		c = pick(c, ~inside, zero + window);
		c = (c ^ flip) & colors;
		memcpy(mixed + b, &c, sizeof c);
	}
	uint32_t* const picture = &ngp.picture[y * NGP_WIDTH];
	for (unsigned i = x; i < upTo; i++) {
		picture[i] = ngp.colors[mixed[i]];
	}
	K.drawn = (uint8_t) upTo;
}

// The pixels ares's display would have reached by now (K.x of them) and its counter; while it waits in
// its pixels (stage 1) its clock is at their end
static void pixelsReached(void) {
	if (K.stage != 1 || K.x >= NGP_WIDTH) {
		return;
	}
	uint64_t const step = 3 * ngp.scalar[NGP_KGE], start = M.clock[NGP_KGE] - NGP_WIDTH * step;
	uint64_t const cpu = M.clock[NGP_CPU];
	uint64_t reached = cpu > start ? (cpu - start - 1) / step + 1 : 0;
	reached = reached < NGP_WIDTH ? reached : NGP_WIDTH;
	if (reached > K.x) {
		K.hcounter = (uint16_t) ((K.hcounter + 3 * (reached - K.x)) & 0x3ff);
		K.x = (uint8_t) reached;
	}
}

// ares's display, waiting in a line's pixels, has its clock at the first pixel's end past the CPU's
uint64_t ngpKgeClock(void) {
	if (K.stage != 1 || K.x >= NGP_WIDTH) {
		return M.clock[NGP_KGE];
	}
	pixelsReached();
	uint64_t const step = 3 * ngp.scalar[NGP_KGE];
	return M.clock[NGP_KGE] - (NGP_WIDTH - K.x) * step;
}

// Not ares's: the display's clock where it next does something the CPU's loop could see (spin skipping,
// ngpcpu.c). Its lines' ends reach the CPU only through TI0 (a timer clocked by it, in mode 0), the
// vblank interrupt (at line 152 and as the count goes round) and the power button's poll (the same each
// line while nothing is pressed or let go); its counters are read only through 0x8008-0x8010, which a
// loop that is skipped doesn't read. Otherwise it is its next run's clock.
uint64_t ngpKgeVisibleClock(void) {
	uint64_t clock = M.clock[NGP_KGE];
	bool const steady = M.pollPowerButtonSkipCounter > 400 ||
		(!M.pollPowerButtonSkipCounter && M.controls.power == ((ngp.buttons & NGP_POWER) != 0));
	if (M.t0.mode == 0 || !steady || (K.stage != 1 && K.stage != 2)) {
		return clock;
	}
	uint64_t const step = ngp.scalar[NGP_KGE];
	unsigned stage = K.stage, v = K.vcounter;
	unsigned hcounter = (K.hcounter + 3 * (NGP_WIDTH - K.x)) & 0x3ff; // at the pixels' end (stage 1)
	for (unsigned lines = 0; lines < 400; lines++) {
		if (stage == 1) {
			clock += (515u - hcounter) * step; // to the line's end
		}
		// The line's end (afterLine)
		v++;
		if (v == 152 || v > K.vlines) {
			return clock;
		}
		if (v >= 152) {
			clock += 515u * step;
			stage = 2;
		} else {
			clock += 3u * NGP_WIDTH * step;
			hcounter = 3 * NGP_WIDTH;
			stage = 1;
		}
	}
	return M.clock[NGP_KGE];
}

// (each pixel went to the picture as it was drawn: the frontend sees it only once the frame has ended)
static void frame(void) {
	ngp.runEnd = true;
}

void ngpKgeRun(void) {
	switch (K.stage) {
	case 1: goto afterPixels;
	case 2: goto afterLine;
	default: break;
	}
start:
	if (K.vcounter >= 152) {
		goto lineEnd;
	}
	K.y = K.vcounter;
	spriteBegin(K.y);
	K.x = 0;
	K.drawn = 0;
	kgeStep(3 * NGP_WIDTH);
	if (M.clock[NGP_CPU] < M.clock[NGP_KGE]) {
		K.stage = 1;
		return; // the CPU's turn, until the pixels' end
	}
afterPixels:
	K.hcounter = (uint16_t) ((K.hcounter + 3 * (NGP_WIDTH - K.x)) & 0x3ff);
	K.x = NGP_WIDTH;
	draw(NGP_WIDTH);
	if (K.vcounter <= 150) {
		K.hblankActive = 1;
		ngpSetTi0(!K.hblankEnableIRQ);
	}

lineEnd:
	kgeStep(515u - K.hcounter);
	if (M.clock[NGP_CPU] < M.clock[NGP_KGE]) {
		K.stage = 2;
		return;
	}
afterLine:
	K.hcounter = 0;
	K.hblankActive = 0;
	ngpSetTi0(1);
	K.vcounter++;
	if (K.vcounter == 152) {
		K.vblankActive = 1;
		ngpInterruptSet(NGP_INT4, !K.vblankEnableIRQ);
		frame();
	}
	if (K.vcounter == K.vlines) {
		K.hblankActive = 1;
		ngpSetTi0(!K.hblankEnableIRQ);
	}
	if (K.vcounter > K.vlines) {
		K.vcounter = 0;
		K.vblankActive = 0;
		K.characterOver = 0;
		ngpInterruptSet(NGP_INT4, 1);
	}
	// (ares polls the power button here: after every instruction would cost too much)
	ngpPollPowerButton();
	K.stage = 0;
	goto start;
}

void ngpKgePower(void) {
	memset(&K, 0, sizeof K);
	K.ledControl = 0x07;
	K.ledFrequency = 0x80;
	ioReset();
}

// ---- color.cpp: the shades and colours as 0RGB8888, the top 8 bits of the 16 ares's screen gets

static uint64_t normalize(uint64_t value, unsigned sourceDepth, unsigned targetDepth) {
	while (sourceDepth < targetDepth) {
		value = value << sourceDepth | value;
		sourceDepth += sourceDepth;
	}
	if (targetDepth < sourceDepth) {
		value >>= sourceDepth - targetDepth;
	}
	return value;
}

void ngpKgeColors(void) {
	for (uint32_t c = 0; c < 4096; c++) {
		uint32_t r, g, b;
		if (!color()) {
			r = g = b = (uint32_t) (normalize(7 - (c & 7), 3, 16) & 0xffff) >> 8;
		} else {
			r = (uint32_t) (normalize(c & 15, 4, 16) & 0xffff) >> 8;
			g = (uint32_t) (normalize(c >> 4 & 15, 4, 16) & 0xffff) >> 8;
			b = (uint32_t) (normalize(c >> 8 & 15, 4, 16) & 0xffff) >> 8;
		}
		ngp.colors[c] = r << 16 | g << 8 | b;
	}
}
