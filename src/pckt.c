/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "pckt.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

// The screens and frame rates: the WonderSwans' and Neo Geo Pockets' as ares has them (3.072 MHz, 256
// clocks a line and 159 lines; 6.144 MHz, 515 clocks and 199 lines), the rest as MAME's drivers have
// them until their documents are read. The BIOS files are MAME's (their sizes and CRCs).
static const struct PcktSystemInfo systems[PCKT_SYSTEMS] = {
	[PCKT_WONDERSWAN] = { "WonderSwan", "ws", 224, 144, 3072000.0 / (256 * 159), { { 0 } } },
	[PCKT_WONDERSWAN_COLOR] = { "WonderSwan Color", "wsc", 224, 144, 3072000.0 / (256 * 159), { { 0 } } },
	[PCKT_POCKET_CHALLENGE_V2] = { "Pocket Challenge V2", "pc2", 224, 144, 3072000.0 / (256 * 159), { { 0 } } },
	[PCKT_NEOGEO_POCKET] = { "Neo Geo Pocket", "ngp", 160, 152, 6144000.0 / (515 * 199),
		{ { "the Neo Geo Pocket's BIOS", "ngp_bios.ngp", "ngp.zip", 0x10000, 0x6232df8d } } },
	[PCKT_NEOGEO_POCKET_COLOR] = { "Neo Geo Pocket Color", "ngc|npc", 160, 152, 6144000.0 / (515 * 199),
		{ { "the Neo Geo Pocket Color's BIOS", "ngpcbios.rom", "ngpc.zip", 0x10000, 0x6eeb6f40 } } },
	[PCKT_POKEMON_MINI] = { "Pokemon Mini", "min", 96, 64, 72.0,
		{ { "the Pokemon Mini's BIOS", "bios.min", "pokemini.zip", 0x1000, 0xaed3c14d } } },
	[PCKT_GAME_MASTER] = { "Game Master", "bin", 61, 64, 60.0,
		{ { "the Game Master's CPU ROM", "d78c11agf_e19.u1", "gmaster.zip", 0x1000, 0x05cc45e5 } } },
	[PCKT_GAMECOM] = { "Game.com", "tgc", 200, 160, 59.732155,
		{ { "the Game.com's internal ROM", "internal.bin", "gamecom.zip", 0x1000, 0xa0cec361 },
			{ "the Game.com's kernel ROM", "external.bin", "gamecom.zip", 0x40000, 0xe235a589 } } },
};

const struct PcktSystemInfo* pcktSystemInfo(enum PcktSystem system) {
	return system < PCKT_SYSTEMS ? &systems[system] : NULL;
}

enum PcktSystem pcktSystemFor(const char* extension) {
	size_t const length = strlen(extension);
	for (int s = 0; s < PCKT_SYSTEMS; s++) {
		for (const char* e = systems[s].extensions; *e;) {
			size_t const n = strcspn(e, "|");
			if (n == length && !strncasecmp(e, extension, n)) {
				return (enum PcktSystem) s;
			}
			e += n + (e[n] == '|');
		}
	}
	return PCKT_SYSTEMS;
}

static uint8_t* copy(const uint8_t* data, size_t size) {
	uint8_t* const c = malloc(size);
	if (c) {
		memcpy(c, data, size);
	}
	return c;
}

bool pcktLoad(struct Pckt* p, enum PcktSystem system, const uint8_t* rom, size_t romSize,
	const uint8_t* const bios[2], const size_t biosSize[2]) {
	if (system >= PCKT_SYSTEMS || !rom || !romSize) {
		return false;
	}
	memset(p, 0, sizeof *p);
	p->system = system;
	p->rom = copy(rom, romSize);
	p->romSize = romSize;
	bool ok = p->rom != NULL;
	for (int i = 0; i < 2; i++) {
		uint32_t const wanted = systems[system].bios[i].size;
		if (!wanted) {
			continue;
		}
		if (!bios || !bios[i] || biosSize[i] != wanted) {
			ok = false;
			continue;
		}
		p->bios[i] = copy(bios[i], biosSize[i]);
		p->biosSize[i] = biosSize[i];
		ok = ok && p->bios[i];
	}
	if (!ok) {
		pcktUnload(p);
		return false;
	}
	pcktReset(p);
	return true;
}

void pcktUnload(struct Pckt* p) {
	free(p->rom);
	free(p->bios[0]);
	free(p->bios[1]);
	p->rom = p->bios[0] = p->bios[1] = NULL;
	p->romSize = p->biosSize[0] = p->biosSize[1] = 0;
}

void pcktReset(struct Pckt* p) {
	memset(p->picture, 0, sizeof p->picture);
	p->soundFrames = 0;
	p->frame = 0;
	p->soundCarry = 0;
}

void pcktRunFrame(struct Pckt* p) {
	// No system runs yet: a black screen and silence, as long as a frame lasts
	double const samples = PCKT_SOUND_RATE / systems[p->system].fps + p->soundCarry;
	size_t const whole = (size_t) samples;
	p->soundCarry = samples - (double) whole;
	p->soundFrames = whole < PCKT_SOUND_FRAMES ? whole : PCKT_SOUND_FRAMES;
	memset(p->sound, 0, p->soundFrames * 2 * sizeof *p->sound);
	p->frame++;
}

// A state: "PCKT", its version, the system, then the frame count and the sound's carry
enum { STATE_VERSION = 1, STATE_SIZE = 4 + 4 + 4 + 8 + 8 };

size_t pcktStateSize(const struct Pckt* p) {
	(void) p;
	return STATE_SIZE;
}

static void put32(uint8_t* at, uint32_t v) {
	for (int i = 0; i < 4; i++) {
		at[i] = (uint8_t) (v >> 8 * i);
	}
}

static uint32_t get32(const uint8_t* at) {
	return (uint32_t) at[0] | (uint32_t) at[1] << 8 | (uint32_t) at[2] << 16 | (uint32_t) at[3] << 24;
}

void pcktSave(const struct Pckt* p, uint8_t* data) {
	memcpy(data, "PCKT", 4);
	put32(data + 4, STATE_VERSION);
	put32(data + 8, (uint32_t) p->system);
	put32(data + 12, (uint32_t) p->frame);
	put32(data + 16, (uint32_t) (p->frame >> 32));
	memcpy(data + 20, &p->soundCarry, 8);
}

bool pcktLoadState(struct Pckt* p, const uint8_t* data, size_t size) {
	if (size < STATE_SIZE || memcmp(data, "PCKT", 4) || get32(data + 4) != STATE_VERSION ||
		get32(data + 8) != (uint32_t) p->system) {
		return false;
	}
	double carry;
	memcpy(&carry, data + 20, 8);
	// A crafted state's carry brought into range
	if (!(carry >= 0 && carry < 1)) {
		carry = 0;
	}
	p->frame = get32(data + 12) | (uint64_t) get32(data + 16) << 32;
	p->soundCarry = carry;
	return true;
}
