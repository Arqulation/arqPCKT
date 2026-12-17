/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "pckt.h"
#include "ngp/jit.h"
#include "ngp/ngp.h"
#include "pokemini/pm.h"
#include "ws/ws.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

// The screens and frame rates: the WonderSwans' and Neo Geo Pockets' as ares has them (3.072 MHz, 256
// clocks a line and 159 lines, a sound sample each 128 clocks; 6.144 MHz, 515 clocks and 199 lines),
// the Pokemon mini's from its documents (4 MHz, 65 steps of 856 states of the PRC's counter), the rest as
// MAME's drivers have them until their documents are read. The BIOS files are MAME's (their
// sizes and CRCs). A WonderSwan's boot ROM isn't needed: without one the game starts at once, from what the
// boot ROM leaves when it hands over (src/ws/ws.c, docs/OPEN.md).
static const struct PcktSystemInfo systems[PCKT_SYSTEMS] = {
	[PCKT_WONDERSWAN] = { "WonderSwan", "ws", 224, 144, 3072000.0 / (256 * 159), WS_SOUND_RATE, { { 0 } } },
	[PCKT_WONDERSWAN_COLOR] = { "WonderSwan Color", "wsc", 224, 144, 3072000.0 / (256 * 159), WS_SOUND_RATE,
		{ { 0 } } },
	[PCKT_POCKET_CHALLENGE_V2] = { "Pocket Challenge V2", "pc2", 224, 144, 3072000.0 / (256 * 159),
		WS_SOUND_RATE, { { 0 } } },
	[PCKT_NEOGEO_POCKET] = { "Neo Geo Pocket", "ngp", 160, 152, 6144000.0 / (515 * 199), 48000,
		{ { "the Neo Geo Pocket's BIOS", "ngp_bios.ngp", "ngp.zip", 0x10000, 0x6232df8d } } },
	[PCKT_NEOGEO_POCKET_COLOR] = { "Neo Geo Pocket Color", "ngc|npc", 160, 152, 6144000.0 / (515 * 199), 48000,
		{ { "the Neo Geo Pocket Color's BIOS", "ngpcbios.rom", "ngpc.zip", 0x10000, 0x6eeb6f40 } } },
	[PCKT_POKEMON_MINI] = { "Pokemon Mini", "min", PM_WIDTH, PM_HEIGHT, 4000000.0 / PM_FRAME_STATES, PM_SOUND_RATE,
		{ { "the Pokemon Mini's BIOS", "bios.min", "pokemini.zip", 0x1000, 0xaed3c14d } } },
	[PCKT_GAME_MASTER] = { "Game Master", "bin", 61, 64, 60.0, 48000,
		{ { "the Game Master's CPU ROM", "d78c11agf_e19.u1", "gmaster.zip", 0x1000, 0x05cc45e5 } } },
	[PCKT_GAMECOM] = { "Game.com", "tgc", 200, 160, 59.732155, 48000,
		{ { "the Game.com's internal ROM", "internal.bin", "gamecom.zip", 0x1000, 0xa0cec361 },
			{ "the Game.com's kernel ROM", "external.bin", "gamecom.zip", 0x40000, 0xe235a589 } } },
};

#define SAME(a, b) ((int) (a) == (int) (b))
_Static_assert(SAME(PCKT_WS_Y1, WS_Y1) && SAME(PCKT_WS_X4, WS_X4) && SAME(PCKT_WS_B, WS_B) &&
	SAME(PCKT_WS_A, WS_A) && SAME(PCKT_WS_START, WS_START) && SAME(PCKT_WS_VOLUME, WS_VOLUME),
	"pckt.h's WonderSwan buttons are ws.h's");
_Static_assert(SAME(PCKT_PC2_UP, PC2_UP) && SAME(PCKT_PC2_RIGHT, PC2_RIGHT) && SAME(PCKT_PC2_PASS, PC2_PASS) &&
	SAME(PCKT_PC2_CIRCLE, PC2_CIRCLE) && SAME(PCKT_PC2_CLEAR, PC2_CLEAR) && SAME(PCKT_PC2_VIEW, PC2_VIEW) &&
	SAME(PCKT_PC2_ESCAPE, PC2_ESCAPE), "pckt.h's Pocket Challenge V2 buttons are ws.h's");
_Static_assert(SAME(PCKT_NGP_UP, NGP_UP) && SAME(PCKT_NGP_DOWN, NGP_DOWN) && SAME(PCKT_NGP_LEFT, NGP_LEFT) &&
	SAME(PCKT_NGP_RIGHT, NGP_RIGHT) && SAME(PCKT_NGP_A, NGP_A) && SAME(PCKT_NGP_B, NGP_B) &&
	SAME(PCKT_NGP_OPTION, NGP_OPTION) && SAME(PCKT_NGP_POWER, NGP_POWER), "pckt.h's Neo Geo Pocket buttons are ngp.h's");
_Static_assert(SAME(PCKT_PM_A, PM_A) && SAME(PCKT_PM_B, PM_B) && SAME(PCKT_PM_C, PM_C) && SAME(PCKT_PM_UP, PM_UP) &&
	SAME(PCKT_PM_DOWN, PM_DOWN) && SAME(PCKT_PM_LEFT, PM_LEFT) && SAME(PCKT_PM_RIGHT, PM_RIGHT) &&
	SAME(PCKT_PM_POWER, PM_POWER) && SAME(PCKT_PM_SHAKE, PM_SHAKE), "pckt.h's Pokemon mini buttons are pm.h's");
#undef SAME
_Static_assert(WS_SOUND_MAX <= PCKT_SOUND_FRAMES, "a WonderSwan frame's sound fits");
_Static_assert(NGP_SOUND_MAX <= PCKT_SOUND_FRAMES, "a Neo Geo Pocket frame's sound fits");
_Static_assert(NGP_WIDTH <= PCKT_MAX_WIDTH && NGP_HEIGHT <= PCKT_MAX_HEIGHT, "a Neo Geo Pocket's picture fits");
_Static_assert(PM_SOUND_MAX <= PCKT_SOUND_FRAMES, "a Pokemon mini frame's sound fits");

static bool isWonderSwan(enum PcktSystem system) {
	return system == PCKT_WONDERSWAN || system == PCKT_WONDERSWAN_COLOR || system == PCKT_POCKET_CHALLENGE_V2;
}

static bool isNeoGeoPocket(enum PcktSystem system) {
	return system == PCKT_NEOGEO_POCKET || system == PCKT_NEOGEO_POCKET_COLOR;
}

static bool isPokemonMini(enum PcktSystem system) {
	return system == PCKT_POKEMON_MINI;
}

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

bool pcktHasRecompiler(enum PcktSystem system) {
	return NGP_JIT_BACKEND && isNeoGeoPocket(system);
}

void pcktSetRecompiler(bool on) {
	ngpJitWanted(on);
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
	if (ok && isWonderSwan(system)) {
		enum WsModel const model = system == PCKT_WONDERSWAN ? WS_WONDERSWAN
			: system == PCKT_WONDERSWAN_COLOR ? WS_WONDERSWAN_COLOR : WS_POCKET_CHALLENGE_V2;
		ok = wsLoad(model, rom, romSize, NULL, 0);
	}
	if (ok && isNeoGeoPocket(system)) {
		ok = ngpLoad(system == PCKT_NEOGEO_POCKET ? NGP_MONO : NGP_COLOR, rom, romSize, p->bios[0], p->biosSize[0]);
	}
	if (ok && isPokemonMini(system)) {
		ok = pmLoad(rom, romSize, p->bios[0], p->biosSize[0]);
	}
	if (!ok) {
		pcktUnload(p);
		return false;
	}
	pcktReset(p);
	return true;
}

void pcktUnload(struct Pckt* p) {
	if (isWonderSwan(p->system)) {
		wsUnload();
	}
	if (isNeoGeoPocket(p->system)) {
		ngpUnload();
	}
	if (isPokemonMini(p->system)) {
		pmUnload();
	}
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
	if (isWonderSwan(p->system)) {
		// ares's reset is a power cycle
		wsPower();
		p->rotation = ws.m.ppu.rotation;
	}
	if (isNeoGeoPocket(p->system)) {
		ngpPower(); // ares's reset is a power cycle
	}
	if (isPokemonMini(p->system)) {
		pmPower();
		p->rumble = false;
	}
}

void pcktSetTime(struct Pckt* p, int64_t now) {
	p->now = now;
}

static void wonderSwanFrame(struct Pckt* p) {
	wsSetTime(p->now);
	if (ws.hasRtc && !p->clockCaughtUp) {
		// The frontend has put the saved clock back by now
		wsRtcLoad(p->now);
	}
	p->clockCaughtUp = true;
	if (wsRunFrame(p->buttons)) {
		for (unsigned y = 0; y < WS_HEIGHT; y++) {
			memcpy(p->picture + y * WS_WIDTH, ws.picture + y * WS_WIDTH, WS_WIDTH * sizeof *p->picture);
		}
	}
	p->soundFrames = ws.soundFrames;
	memcpy(p->sound, ws.sound, ws.soundFrames * 2 * sizeof *p->sound);
	p->rotation = ws.m.ppu.rotation;
	if (ws.hasRtc) {
		wsRtcSave(p->now);
	}
	p->frame++;
}

static void neoGeoPocketFrame(struct Pckt* p) {
	ngpRunFrame(p->buttons);
	memcpy(p->picture, ngp.picture, sizeof ngp.picture);
	p->soundFrames = ngp.soundFrames;
	memcpy(p->sound, ngp.sound, ngp.soundFrames * 2 * sizeof *p->sound);
	p->frame++;
}

static void pokemonMiniFrame(struct Pckt* p) {
	pm.rawFrames = p->rawFrames;
	pmRunFrame(p->buttons);
	memcpy(p->picture, pm.picture, sizeof pm.picture);
	p->soundFrames = pm.soundFrames;
	memcpy(p->sound, pm.sound, pm.soundFrames * 2 * sizeof *p->sound);
	p->rumble = pm.rumbled;
	p->frame++;
}

void pcktRunFrame(struct Pckt* p) {
	if (isPokemonMini(p->system)) {
		pokemonMiniFrame(p);
		return;
	}
	if (isWonderSwan(p->system)) {
		wonderSwanFrame(p);
		return;
	}
	if (isNeoGeoPocket(p->system)) {
		neoGeoPocketFrame(p);
		return;
	}
	// No system runs yet: a black screen and silence, as long as a frame lasts
	double const samples = systems[p->system].soundRate / systems[p->system].fps + p->soundCarry;
	size_t const whole = (size_t) samples;
	p->soundCarry = samples - (double) whole;
	p->soundFrames = whole < PCKT_SOUND_FRAMES ? whole : PCKT_SOUND_FRAMES;
	memset(p->sound, 0, p->soundFrames * 2 * sizeof *p->sound);
	p->frame++;
}

void* pcktMemory(struct Pckt* p, enum PcktMemory which, size_t* size) {
	*size = 0;
	if (isPokemonMini(p->system)) {
		if (which == PCKT_MEMORY_SAVE) {
			*size = sizeof pm.m.eeprom.data;
			return pm.m.eeprom.data;
		}
		if (which == PCKT_MEMORY_RAM) {
			*size = sizeof pm.view;
			return pm.view;
		}
		return NULL;
	}
	if (isNeoGeoPocket(p->system)) {
		if (which == PCKT_MEMORY_RAM) {
			*size = 12 * 1024;
			return ngp.m.ram;
		}
		return NULL;
	}
	if (!isWonderSwan(p->system)) {
		return NULL;
	}
	switch (which) {
	case PCKT_MEMORY_SAVE:
		if (ws.hasSram) {
			*size = ws.sramSize;
			return ws.sram;
		}
		if (ws.hasEeprom) {
			*size = ws.m.cartEeprom.size;
			return ws.m.cartEeprom.data;
		}
		return NULL;
	case PCKT_MEMORY_CLOCK:
		if (ws.hasRtc) {
			*size = sizeof ws.m.rtcRam;
			return ws.m.rtcRam;
		}
		return NULL;
	case PCKT_MEMORY_RAM:
		*size = ws.iramSize;
		return ws.m.iram;
	}
	return NULL;
}

const char* pcktSaveFileExtension(const struct Pckt* p) {
	return isNeoGeoPocket(p->system) ? "ngf" : NULL;
}

size_t pcktSaveFileWrite(const struct Pckt* p, uint8_t* data, size_t room) {
	return isNeoGeoPocket(p->system) ? ngpSaveWrite(data, room) : 0;
}

bool pcktSaveFileRead(struct Pckt* p, const uint8_t* data, size_t size) {
	return isNeoGeoPocket(p->system) && ngpSaveRead(data, size);
}

uint32_t pcktSaveFileChanges(const struct Pckt* p) {
	return isNeoGeoPocket(p->system) ? ngp.flashChanges : 0;
}

const char* pcktConsoleName(const struct Pckt* p) {
	return p->system == PCKT_NEOGEO_POCKET ? "ngp" : p->system == PCKT_NEOGEO_POCKET_COLOR ? "ngpc"
		: isPokemonMini(p->system) ? "pokemini" : NULL;
}

size_t pcktConsoleSize(const struct Pckt* p) {
	return isNeoGeoPocket(p->system) ? NGP_CONSOLE_SIZE : isPokemonMini(p->system) ? PM_CONSOLE_SIZE : 0;
}

void pcktConsoleSave(const struct Pckt* p, uint8_t* data) {
	if (isNeoGeoPocket(p->system)) {
		ngpConsoleSave(data, p->now);
	}
	if (isPokemonMini(p->system)) {
		pmConsoleSave(data, p->now);
	}
}

bool pcktConsoleLoad(struct Pckt* p, const uint8_t* data, size_t size, int64_t now) {
	bool const loaded = isNeoGeoPocket(p->system) ? ngpConsoleLoad(data, size, now)
		: isPokemonMini(p->system) && pmConsoleLoad(data, size, now);
	if (!loaded) {
		return false;
	}
	pcktReset(p);
	return true;
}

void pcktConsoleClear(struct Pckt* p) {
	if (isNeoGeoPocket(p->system)) {
		ngpConsoleClear();
	}
	if (isPokemonMini(p->system)) {
		pmConsoleClear();
	}
	pcktReset(p);
}

// A state: "PCKT", its version, the system, the frame count and the sound's carry, then the machine's
enum { STATE_VERSION = 4, STATE_SIZE = 4 + 4 + 4 + 8 + 8 };

size_t pcktStateSize(const struct Pckt* p) {
	return STATE_SIZE + (isWonderSwan(p->system) ? wsStateSize() : isNeoGeoPocket(p->system) ? ngpStateSize()
		: isPokemonMini(p->system) ? pmStateSize() : 0);
}

static void put32(uint8_t* at, uint32_t v) {
	for (int i = 0; i < 4; i++) {
		at[i] = (uint8_t) (v >> 8 * i);
	}
}

static uint32_t get32(const uint8_t* at) {
	return (uint32_t) at[0] | (uint32_t) at[1] << 8 | (uint32_t) at[2] << 16 | (uint32_t) at[3] << 24;
}

bool pcktSave(const struct Pckt* p, uint8_t* data) {
	memcpy(data, "PCKT", 4);
	put32(data + 4, STATE_VERSION);
	put32(data + 8, (uint32_t) p->system);
	put32(data + 12, (uint32_t) p->frame);
	put32(data + 16, (uint32_t) (p->frame >> 32));
	memcpy(data + 20, &p->soundCarry, 8);
	if (isWonderSwan(p->system)) {
		wsStateSave(data + STATE_SIZE);
	}
	if (isNeoGeoPocket(p->system)) {
		return ngpStateSave(data + STATE_SIZE);
	}
	if (isPokemonMini(p->system)) {
		pmStateSave(data + STATE_SIZE);
	}
	return true;
}

bool pcktLoadState(struct Pckt* p, const uint8_t* data, size_t size) {
	if (size < pcktStateSize(p) || memcmp(data, "PCKT", 4) || get32(data + 4) != STATE_VERSION ||
		get32(data + 8) != (uint32_t) p->system) {
		return false;
	}
	if (isWonderSwan(p->system)) {
		if (!wsStateLoad(data + STATE_SIZE, size - STATE_SIZE)) {
			return false;
		}
		p->rotation = ws.m.ppu.rotation;
	}
	if (isNeoGeoPocket(p->system) && !ngpStateLoad(data + STATE_SIZE, size - STATE_SIZE)) {
		return false;
	}
	if (isPokemonMini(p->system) && !pmStateLoad(data + STATE_SIZE, size - STATE_SIZE)) {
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
