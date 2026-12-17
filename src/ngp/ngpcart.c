/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"

#include <string.h>

// ares's ngp/cartridge: the game is on one or two flash chips of 4, 8 or 16 Mbit (Toshiba's, as ares
// identifies them), on chip selects 0 and 1. A game saves by writing its own flash.

#define FLASH(chip) (ngp.m.flash[chip])

// A chip of this size (0: none) with its blocks: 64 KiB ones, then 32, 8, 8 and 16 KiB at its top
void ngpFlashReset(unsigned chip, uint32_t size) {
	struct NgpFlash* f = &FLASH(chip);
	memset(f, 0, sizeof *f);
	if (size == 0x80000) {
		f->deviceID = 0xab;
	} else if (size == 0x100000) {
		f->deviceID = 0x2c;
	} else if (size == 0x200000) {
		f->deviceID = 0x2f;
	} else {
		return;
	}
	f->size = size;
	f->vendorID = 0x98;
	unsigned n = 0;
	for (uint32_t index = 0; index < size / 0x10000 - 1; index++) {
		f->blocks[n++] = (struct NgpFlashBlock) { index * 0x10000, 0x10000, 1, { 0 } };
	}
	f->blocks[n++] = (struct NgpFlashBlock) { size - 0x10000, 0x8000, 1, { 0 } };
	f->blocks[n++] = (struct NgpFlashBlock) { size - 0x8000, 0x2000, 1, { 0 } };
	f->blocks[n++] = (struct NgpFlashBlock) { size - 0x6000, 0x2000, 1, { 0 } };
	f->blocks[n++] = (struct NgpFlashBlock) { size - 0x4000, 0x4000, 1, { 0 } };
	f->blockCount = (uint8_t) n;
}

static void status(struct NgpFlash* f, uint8_t mode) {
	f->mode = mode;
	if (mode == NGP_FLASH_READ) {
		f->index = 0;
	}
	if (mode == NGP_FLASH_INDEX) {
		f->index++;
	}
}

void ngpFlashPower(void) {
	status(&FLASH(0), NGP_FLASH_READ);
	status(&FLASH(1), NGP_FLASH_READ);
}

static int block(struct NgpFlash const* f, uint32_t address) {
	for (unsigned n = 0; n < f->blockCount; n++) {
		if (address >= f->blocks[n].offset && address < f->blocks[n].offset + f->blocks[n].length) {
			return (int) n;
		}
	}
	return -1;
}

uint8_t ngpFlashRead(unsigned chip, uint32_t address) {
	struct NgpFlash* f = &FLASH(chip);
	if (!f->size) {
		return 0x00;
	}
	address &= 0x1fffff;
	if (f->mode == NGP_FLASH_READ_ID) {
		switch (address & 0x3fff) { // (the mask is ares's guess)
		case 0: return f->vendorID;
		case 1: return f->deviceID;
		case 2: return 0x02;
		case 3: return 0x80;
		}
		return 0xff;
	}
	if (f->mode == NGP_FLASH_ACKNOWLEDGE) {
		status(f, NGP_FLASH_READ);
		return 0xff;
	}
	return ngp.flash[chip][address & (f->size - 1)];
}

static void program(unsigned chip, uint32_t address, uint8_t data) {
	struct NgpFlash* f = &FLASH(chip);
	int const id = block(f, address);
	if (id >= 0 && f->blocks[id].writable) {
		uint8_t* const byte = &ngp.flash[chip][address & (f->size - 1)];
		if (*byte != (*byte & data)) {
			f->modified = 1;
			*byte &= data;
			ngpFlashTouched((size_t) (byte - ngp.rom), 1);
			ngp.flashRewrites++;
		}
		ngp.flashChanges++;
	}
	status(f, NGP_FLASH_READ);
}

static void protect(unsigned chip, uint32_t address) {
	struct NgpFlash* f = &FLASH(chip);
	int const id = block(f, address);
	if (id >= 0 && f->blocks[id].writable) {
		f->blocks[id].writable = 0;
		f->modified = 1;
		ngp.flashChanges++;
	}
	status(f, NGP_FLASH_READ);
}

// An erase leaves the chip acknowledging (its command index where it was)
static void erase(unsigned chip, uint32_t address) {
	struct NgpFlash* f = &FLASH(chip);
	int const id = block(f, address);
	if (id >= 0 && f->blocks[id].writable) {
		memset(ngp.flash[chip] + f->blocks[id].offset, 0xff, f->blocks[id].length);
		ngp.flashRewrites++;
		f->modified = 1;
		ngpFlashTouched((size_t) (ngp.flash[chip] - ngp.rom) + f->blocks[id].offset, f->blocks[id].length);
		ngp.flashChanges++;
	}
	status(f, NGP_FLASH_ACKNOWLEDGE);
}

void ngpFlashWrite(unsigned chip, uint32_t address, uint8_t data) {
	struct NgpFlash* f = &FLASH(chip);
	if (!f->size) {
		return;
	}
	address &= 0x1fffff;
	if (f->mode == NGP_FLASH_WRITE) {
		program(chip, address, data);
		return;
	}
	if (data == 0xf0) {
		status(f, NGP_FLASH_READ);
		return;
	}
	uint32_t const command = address & 0x7fff;
	unsigned const index = f->index;
	if (index == 0 && command == 0x5555 && data == 0xaa) { status(f, NGP_FLASH_INDEX); return; }
	if (index == 1 && command == 0x2aaa && data == 0x55) { status(f, NGP_FLASH_INDEX); return; }
	// (ares treats erasing and protecting alike up to here)
	if (index == 2 && command == 0x5555 && data == 0x80) { status(f, NGP_FLASH_INDEX); return; }
	if (index == 2 && command == 0x5555 && data == 0x9a) { status(f, NGP_FLASH_INDEX); return; }
	if (index == 2 && command == 0x5555 && data == 0x90) { status(f, NGP_FLASH_READ_ID); return; }
	if (index == 2 && command == 0x5555 && data == 0xa0) { status(f, NGP_FLASH_WRITE); return; }
	if (index == 2 && command == 0x5555 && data == 0xf0) { status(f, NGP_FLASH_READ); return; }
	if (index == 3 && command == 0x5555 && data == 0xaa) { status(f, NGP_FLASH_INDEX); return; }
	if (index == 4 && command == 0x2aaa && data == 0x55) { status(f, NGP_FLASH_INDEX); return; }
	if (index == 5 && command == 0x5555 && data == 0x10) {
		for (unsigned n = 0; n < f->blockCount; n++) {
			erase(chip, f->blocks[n].offset);
		}
		return;
	}
	if (index == 5 && data == 0x30) { erase(chip, address); return; }
	if (index == 5 && data == 0x9a) { protect(chip, address); return; }
	status(f, NGP_FLASH_READ);
}
