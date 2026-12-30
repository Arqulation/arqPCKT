/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "pckt.h"
#include "link.h"
#include "openbios.h"
#include "gamecom/gc.h"
#include "gmaster/gm.h"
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
	[PCKT_GAME_MASTER] = { "Game Master", "bin", GM_WIDTH, GM_HEIGHT, 60.0, GM_SOUND_RATE,
		{ { "the Game Master's CPU ROM", "d78c11agf_e19.u1", "gmaster.zip", 0x1000, 0x05cc45e5 } } },
	[PCKT_GAMECOM] = { "Game.com", "tgc", GC_WIDTH, GC_HEIGHT, (double) GC_CLOCK / GC_FRAME_STATES, GC_SOUND_RATE,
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
_Static_assert(SAME(PCKT_GM_RIGHT, GM_RIGHT) && SAME(PCKT_GM_LEFT, GM_LEFT) && SAME(PCKT_GM_DOWN, GM_DOWN) &&
	SAME(PCKT_GM_UP, GM_UP) && SAME(PCKT_GM_B, GM_B) && SAME(PCKT_GM_A, GM_A) && SAME(PCKT_GM_SELECT, GM_SELECT) &&
	SAME(PCKT_GM_START, GM_START), "pckt.h's Game Master buttons are gm.h's");
_Static_assert(SAME(PCKT_GC_UP, GC_UP) && SAME(PCKT_GC_DOWN, GC_DOWN) && SAME(PCKT_GC_LEFT, GC_LEFT) &&
	SAME(PCKT_GC_RIGHT, GC_RIGHT) && SAME(PCKT_GC_MENU, GC_MENU) && SAME(PCKT_GC_PAUSE, GC_PAUSE) &&
	SAME(PCKT_GC_SOUND, GC_SOUND) && SAME(PCKT_GC_A, GC_A) && SAME(PCKT_GC_B, GC_B) && SAME(PCKT_GC_C, GC_C) &&
	SAME(PCKT_GC_D, GC_D) && SAME(PCKT_GC_POWER, GC_POWER) && SAME(PCKT_GC_STYLUS, GC_STYLUS),
	"pckt.h's Game.com buttons are gc.h's");
#undef SAME
_Static_assert(GM_SOUND_MAX <= PCKT_SOUND_FRAMES, "a Game Master frame's sound fits");
_Static_assert(GC_SOUND_MAX <= PCKT_SOUND_FRAMES, "a Game.com frame's sound fits");
_Static_assert(GC_WIDTH <= PCKT_MAX_WIDTH && GC_HEIGHT <= PCKT_MAX_HEIGHT, "a Game.com's picture fits");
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

static bool isGameMaster(enum PcktSystem system) {
	return system == PCKT_GAME_MASTER;
}

static bool isGamecom(enum PcktSystem system) {
	return system == PCKT_GAMECOM;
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

enum PcktSystem pcktSystemForGame(enum PcktSystem system, const uint8_t* rom, size_t size) {
	return system == PCKT_NEOGEO_POCKET && size > 0x23 && rom[0x23] == 0x10 ? PCKT_NEOGEO_POCKET_COLOR : system;
}

static uint8_t* copy(const uint8_t* data, size_t size) {
	uint8_t* const c = malloc(size);
	if (c) {
		memcpy(c, data, size);
	}
	return c;
}

static enum PcktSwan swanWanted;
static const uint8_t* bootRom;
static size_t bootRomSize;

void pcktSetSwan(enum PcktSwan swan) {
	swanWanted = swan;
}

static enum WsModel swanModel(enum PcktSystem system) {
	if (system == PCKT_POCKET_CHALLENGE_V2) {
		return WS_POCKET_CHALLENGE_V2;
	}
	if (swanWanted == PCKT_SWAN_CRYSTAL) {
		return WS_SWANCRYSTAL;
	}
	return swanWanted == PCKT_SWAN_COLOR || system == PCKT_WONDERSWAN_COLOR ? WS_WONDERSWAN_COLOR : WS_WONDERSWAN;
}

static const struct PcktBios bootRoms[] = {
	[WS_WONDERSWAN] = { "the WonderSwan's boot ROM", "wswan_boot.rom", "wswan.zip", 0x1000, 0x7f35f890 },
	[WS_WONDERSWAN_COLOR] = { "the WonderSwan Color's boot ROM", "wscolor_boot.rom", "wscolor.zip", 0x2000, 0xcb06d9c3 },
	[WS_SWANCRYSTAL] = { "the SwanCrystal's boot ROM", "swancrystal_boot.rom", NULL, 0x2000, 0x0b382c81 },
};

const struct PcktBios* pcktBootRom(enum PcktSystem system) {
	if (system != PCKT_WONDERSWAN && system != PCKT_WONDERSWAN_COLOR) {
		return NULL;
	}
	return &bootRoms[swanModel(system)];
}

void pcktSetBootRom(const uint8_t* data, size_t size) {
	bootRom = data;
	bootRomSize = data ? size : 0;
}

bool pcktHasRecompiler(enum PcktSystem system) {
	return NGP_JIT_BACKEND && isNeoGeoPocket(system);
}

void pcktSetRecompiler(bool on) {
	ngpJitWanted(on);
}

static bool fastBoot;

void pcktSetFastBoot(bool on) {
	fastBoot = on;
}

const uint8_t* pcktOpenBios(enum PcktSystem system) {
	return isPokemonMini(system) ? openBiosPokemonMini : isNeoGeoPocket(system) ? openBiosNeoGeoPocket : NULL;
}

bool pcktHasOpening(enum PcktSystem system) {
	return pcktOpenBios(system) || system == PCKT_WONDERSWAN || system == PCKT_WONDERSWAN_COLOR;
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
		const uint8_t* const open = i == 0 && (!bios || !bios[0]) ? pcktOpenBios(system) : NULL;
		if (!open && (!bios || !bios[i] || biosSize[i] != wanted)) {
			ok = false;
			continue;
		}
		p->openBios = p->openBios || open;
		p->bios[i] = copy(open ? open : bios[i], wanted);
		p->biosSize[i] = wanted;
		ok = ok && p->bios[i];
		if (open && fastBoot && p->bios[i]) {
			// The open BIOS's byte that skips its opening (bios/ngp-intro.s INTRO_SKIP, bios/pokemini.s)
			uint32_t const skip = isNeoGeoPocket(system) ? OPEN_BIOS_NGP_SKIP : OPEN_BIOS_PM_SKIP;
			p->bios[i][skip] = 1;
		}
	}
	if (ok && isWonderSwan(system)) {
		enum WsModel const model = swanModel(system);
		if (model != WS_POCKET_CHALLENGE_V2 && bootRom && bootRomSize == bootRoms[model].size) {
			ok = wsLoad(model, rom, romSize, bootRom, bootRomSize, false, false);
		} else if (pcktHasOpening(system)) {
			bool const mono = model == WS_WONDERSWAN;
			ok = wsLoad(model, rom, romSize, mono ? openBiosWonderSwan : openBiosWonderSwanColor,
				mono ? sizeof openBiosWonderSwan : sizeof openBiosWonderSwanColor, true, fastBoot);
		} else {
			ok = wsLoad(model, rom, romSize, NULL, 0, false, false);
		}
	}
	if (ok && isNeoGeoPocket(system)) {
		ok = ngpLoad(system == PCKT_NEOGEO_POCKET ? NGP_MONO : NGP_COLOR, rom, romSize, p->bios[0], p->biosSize[0], p->openBios);
	}
	if (ok && isPokemonMini(system)) {
		ok = pmLoad(rom, romSize, p->bios[0], p->biosSize[0]);
	}
	if (ok && isGameMaster(system)) {
		ok = gmLoad(rom, romSize, p->bios[0], p->biosSize[0]);
	}
	if (ok && isGamecom(system)) {
		ok = gcLoad(rom, romSize, p->bios[0], p->biosSize[0], p->bios[1], p->biosSize[1]);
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
	if (isGameMaster(p->system)) {
		gmUnload();
	}
	if (isGamecom(p->system)) {
		gcUnload();
	}
	free(p->rom);
	free(p->bios[0]);
	free(p->bios[1]);
	p->rom = p->bios[0] = p->bios[1] = NULL;
	p->romSize = p->biosSize[0] = p->biosSize[1] = 0;
}

void pcktReset(struct Pckt* p) {
	memset(p->picture, 0, sizeof p->picture);
	memset(p->lastFrame, 0, sizeof p->lastFrame);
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
	if (isGameMaster(p->system)) {
		gmPower();
	}
	if (isGamecom(p->system)) {
		gcPower();
	}
}

const struct ArqCable* pcktLink;

void pcktSetLink(const struct ArqCable* link) {
	pcktLink = link;
}

bool pcktHasLink(enum PcktSystem system) {
	return (isWonderSwan(system) && system != PCKT_POCKET_CHALLENGE_V2) || isNeoGeoPocket(system) ||
		system == PCKT_POKEMON_MINI;
}

uint64_t pcktLinkLookahead(enum PcktSystem system) {
	// a byte at 38400 baud in 80-clock ticks; two lines of a Neo Geo Pocket's clocks, past the cable's look; a
	// Pokemon mini's infrared look, in CPU states
	return isWonderSwan(system) ? 10 : isNeoGeoPocket(system) ? 1024 : system == PCKT_POKEMON_MINI ? PM_IR_STATES : 0;
}

uint64_t pcktLinkInterval(enum PcktSystem system) {
	return isNeoGeoPocket(system) ? 515 * 199 : 0; // a frame's clocks
}

void pcktSetTime(struct Pckt* p, int64_t now) {
	p->now = now;
}

// The picture as shown. A WonderSwan's and Neo Geo Pocket's LCD is slow: each frame is shown half and half
// with the last, as ares's interframe blending does, so flickered pixels show as their blend. A black-and-white
// screen's greys are then shown in the palette's colours, from its dark to its light one.
static const uint32_t paletteEnds[PCKT_PALETTES][2] = {
	[PCKT_PALETTE_GREY] = { 0x000000, 0xffffff },
	[PCKT_PALETTE_GREEN] = { 0x1c2a14, 0xb8c89a },
	[PCKT_PALETTE_BLUE] = { 0x0a1638, 0x9cc4f2 },
	[PCKT_PALETTE_AMBER] = { 0x301000, 0xf6b04c },
	[PCKT_PALETTE_INVERTED] = { 0xffffff, 0x000000 },
};

bool pcktMonochrome(const struct Pckt* p) {
	return (isWonderSwan(p->system) && (ws.model == WS_WONDERSWAN || ws.model == WS_POCKET_CHALLENGE_V2)) ||
		(isNeoGeoPocket(p->system) && ngp.m.model == NGP_MONO) || isPokemonMini(p->system) ||
		isGameMaster(p->system) || isGamecom(p->system);
}

static void showPalette(struct Pckt* p, size_t pixels) {
	if (p->palette == PCKT_PALETTE_GREY || p->palette >= PCKT_PALETTES || !pcktMonochrome(p)) {
		return;
	}
	uint32_t table[256];
	uint32_t const dark = paletteEnds[p->palette][0], light = paletteEnds[p->palette][1];
	for (int v = 0; v < 256; v++) {
		uint32_t c = 0;
		for (int shift = 0; shift < 24; shift += 8) {
			int const d = (int) (dark >> shift & 0xff), l = (int) (light >> shift & 0xff);
			c |= (uint32_t) (d + (l - d) * v / 255) << shift;
		}
		table[v] = c;
	}
	for (size_t i = 0; i < pixels; i++) {
		p->picture[i] = table[p->picture[i] >> 8 & 0xff]; // the green channel: the greys are even
	}
}

static void showBlended(struct Pckt* p, const uint32_t* drawn, size_t pixels) {
	for (size_t i = 0; i < pixels; i++) {
		uint32_t const now = drawn[i], last = p->lastFrame[i];
		p->picture[i] = p->rawFrames ? now : ((now & 0xfefefe) >> 1) + ((last & 0xfefefe) >> 1) + (now & last & 0x010101);
		p->lastFrame[i] = now;
	}
}

static void wonderSwanFrame(struct Pckt* p) {
	wsSetTime(p->now);
	if (ws.hasRtc && !p->clockCaughtUp) {
		// The frontend has put the saved clock back by now
		wsRtcLoad(p->now);
	}
	p->clockCaughtUp = true;
	if (wsRunFrame(p->buttons)) {
		showBlended(p, ws.picture, WS_WIDTH * WS_HEIGHT);
		showPalette(p, WS_WIDTH * WS_HEIGHT);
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
	showBlended(p, ngp.picture, NGP_WIDTH * NGP_HEIGHT);
	showPalette(p, NGP_WIDTH * NGP_HEIGHT);
	p->soundFrames = ngp.soundFrames;
	memcpy(p->sound, ngp.sound, ngp.soundFrames * 2 * sizeof *p->sound);
	p->frame++;
}

static void pokemonMiniFrame(struct Pckt* p) {
	pm.rawFrames = p->rawFrames;
	pmRunFrame(p->buttons);
	memcpy(p->picture, pm.picture, sizeof pm.picture);
	showPalette(p, PM_WIDTH * PM_HEIGHT);
	p->soundFrames = pm.soundFrames;
	memcpy(p->sound, pm.sound, pm.soundFrames * 2 * sizeof *p->sound);
	p->rumble = pm.rumbled;
	p->frame++;
}

static void gameMasterFrame(struct Pckt* p) {
	gmRunFrame((uint8_t) p->buttons);
	showBlended(p, gm.picture, GM_WIDTH * GM_HEIGHT);
	showPalette(p, GM_WIDTH * GM_HEIGHT);
	p->soundFrames = gm.soundFrames;
	memcpy(p->sound, gm.sound, gm.soundFrames * 2 * sizeof *p->sound);
	p->frame++;
}

static void gamecomFrame(struct Pckt* p) {
	gcRunFrame(p->buttons, p->stylusX, p->stylusY);
	showBlended(p, gc.picture, GC_WIDTH * GC_HEIGHT);
	showPalette(p, GC_WIDTH * GC_HEIGHT);
	p->soundFrames = gc.soundFrames;
	memcpy(p->sound, gc.sound, gc.soundFrames * 2 * sizeof *p->sound);
	p->frame++;
}

void pcktRunFrame(struct Pckt* p) {
	if (isGamecom(p->system)) {
		gamecomFrame(p);
		return;
	}
	if (isGameMaster(p->system)) {
		gameMasterFrame(p);
		return;
	}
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
	const struct PcktSystemInfo* const info = &systems[p->system < PCKT_SYSTEMS ? p->system : 0];
	double const samples = info->soundRate / info->fps + p->soundCarry;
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
	if (isGameMaster(p->system)) {
		if (which == PCKT_MEMORY_RAM) {
			*size = sizeof gm.m.ram;
			return gm.m.ram;
		}
		return NULL;
	}
	if (isGamecom(p->system)) {
		if (which == PCKT_MEMORY_RAM) {
			*size = sizeof gc.m.ram;
			return gc.m.ram;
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

uint8_t* pcktSoundRam(struct Pckt* p, size_t* size) {
	bool const has = isNeoGeoPocket(p->system);
	*size = has ? sizeof ngp.m.apu.ram : 0;
	return has ? ngp.m.apu.ram : NULL;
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

// A WonderSwan's is its EEPROM (its owner's name, birthday and settings), as the model's file
static bool hasConsoleEeprom(enum PcktSystem system) {
	return isWonderSwan(system) && ws.model != WS_POCKET_CHALLENGE_V2;
}

const char* pcktConsoleName(const struct Pckt* p) {
	if (hasConsoleEeprom(p->system)) {
		return ws.model == WS_SWANCRYSTAL ? "swancrystal" : ws.model == WS_WONDERSWAN_COLOR ? "wonderswancolor"
			: "wonderswan";
	}
	// (the open BIOS keeps its settings its own way, so in a file of its own)
	if (isNeoGeoPocket(p->system) && p->openBios) {
		return p->system == PCKT_NEOGEO_POCKET ? "ngp-open" : "ngpc-open";
	}
	return p->system == PCKT_NEOGEO_POCKET ? "ngp" : p->system == PCKT_NEOGEO_POCKET_COLOR ? "ngpc"
		: isPokemonMini(p->system) ? "pokemini" : NULL;
}

size_t pcktConsoleSize(const struct Pckt* p) {
	size_t eeprom = 0;
	if (hasConsoleEeprom(p->system)) {
		wsConsoleEeprom(&eeprom);
	}
	return isNeoGeoPocket(p->system) ? NGP_CONSOLE_SIZE : isPokemonMini(p->system) ? PM_CONSOLE_SIZE : eeprom;
}

void pcktConsoleSave(const struct Pckt* p, uint8_t* data) {
	if (hasConsoleEeprom(p->system)) {
		size_t size;
		const uint8_t* const eeprom = wsConsoleEeprom(&size);
		memcpy(data, eeprom, size);
	}
	if (isNeoGeoPocket(p->system)) {
		ngpConsoleSave(data, p->now);
	}
	if (isPokemonMini(p->system)) {
		pmConsoleSave(data, p->now);
	}
}

bool pcktConsoleLoad(struct Pckt* p, const uint8_t* data, size_t size, int64_t now) {
	bool loaded = isNeoGeoPocket(p->system) ? ngpConsoleLoad(data, size, now)
		: isPokemonMini(p->system) && pmConsoleLoad(data, size, now);
	if (hasConsoleEeprom(p->system)) {
		size_t room;
		uint8_t* const eeprom = wsConsoleEeprom(&room);
		loaded = eeprom && size == room;
		if (loaded) {
			memcpy(eeprom, data, size);
		}
	}
	if (!loaded) {
		return false;
	}
	pcktReset(p);
	return true;
}

void pcktConsoleClear(struct Pckt* p) {
	if (hasConsoleEeprom(p->system)) {
		wsConsoleFactory();
	}
	if (isNeoGeoPocket(p->system)) {
		ngpConsoleClear();
	}
	if (isPokemonMini(p->system)) {
		pmConsoleClear();
	}
	pcktReset(p);
}

static void put32(uint8_t* at, uint32_t v) {
	for (int i = 0; i < 4; i++) {
		at[i] = (uint8_t) (v >> 8 * i);
	}
}

static uint32_t get32(const uint8_t* at) {
	return (uint32_t) at[0] | (uint32_t) at[1] << 8 | (uint32_t) at[2] << 16 | (uint32_t) at[3] << 24;
}

// A state: "PCKT", its version, the system, the frame count and the sound's carry, the last frame drawn
// (lastFrame: the pixels of the system's screen; up to version 7, room for the largest one's), then the
// machine's
enum { STATE_VERSION = 8, STATE_VERSION_WIDE = 7, STATE_HEADER = 4 + 4 + 4 + 8 + 8 };

// The bytes of lastFrame in a state
static size_t lastFrameSize(enum PcktSystem system, uint32_t version) {
	if (version == STATE_VERSION_WIDE) {
		return PCKT_MAX_WIDTH * PCKT_MAX_HEIGHT * 4;
	}
	// A Pokemon mini blends its frames itself
	size_t const pixels = isWonderSwan(system) ? WS_WIDTH * WS_HEIGHT
		: isNeoGeoPocket(system) ? NGP_WIDTH * NGP_HEIGHT : isGameMaster(system) ? GM_WIDTH * GM_HEIGHT
		: isGamecom(system) ? GC_WIDTH * GC_HEIGHT : 0;
	return pixels * 4;
}

static size_t machineStateSize(const struct Pckt* p) {
	return isWonderSwan(p->system) ? wsStateSize() : isNeoGeoPocket(p->system) ? ngpStateSize()
		: isPokemonMini(p->system) ? pmStateSize() : isGameMaster(p->system) ? gmStateSize()
		: isGamecom(p->system) ? gcStateSize() : 0;
}

size_t pcktStateSize(const struct Pckt* p) {
	return STATE_HEADER + lastFrameSize(p->system, STATE_VERSION) + machineStateSize(p);
}

size_t pcktStateSizeOf(const struct Pckt* p, const uint8_t* data, size_t size) {
	uint32_t const version = size < STATE_HEADER || memcmp(data, "PCKT", 4) ? 0 : get32(data + 4);
	if (version != STATE_VERSION && version != STATE_VERSION_WIDE) {
		return 0;
	}
	return STATE_HEADER + lastFrameSize(p->system, version) + machineStateSize(p);
}

bool pcktStateUpdate(const struct Pckt* p, const uint8_t* data, size_t size, uint8_t* to) {
	size_t const own = pcktStateSizeOf(p, data, size);
	if (!own || size < own) {
		return false;
	}
	size_t const frame = lastFrameSize(p->system, STATE_VERSION);
	memcpy(to, data, STATE_HEADER + frame);
	put32(to + 4, STATE_VERSION);
	memcpy(to + STATE_HEADER + frame, data + STATE_HEADER + lastFrameSize(p->system, get32(data + 4)), machineStateSize(p));
	return true;
}

// The system, and whether it runs the open BIOS: a state made inside one BIOS can't go on in another. Above them,
// the boot ROM a WonderSwan was still running (enum WsBoot), which it needs to go on
enum { STATE_BOOT_SHIFT = 9, STATE_BOOT = 3 << STATE_BOOT_SHIFT };
static uint32_t stateSystem(const struct Pckt* p) {
	return (uint32_t) p->system | (p->openBios ? 0x100 : 0);
}

bool pcktSave(const struct Pckt* p, uint8_t* data) {
	memcpy(data, "PCKT", 4);
	put32(data + 4, STATE_VERSION);
	put32(data + 8, stateSystem(p) | (isWonderSwan(p->system) ? (uint32_t) wsInBoot() << STATE_BOOT_SHIFT : 0));
	put32(data + 12, (uint32_t) p->frame);
	put32(data + 16, (uint32_t) (p->frame >> 32));
	memcpy(data + 20, &p->soundCarry, 8);
	size_t const frame = lastFrameSize(p->system, STATE_VERSION);
	memcpy(data + STATE_HEADER, p->lastFrame, frame);
	uint8_t* const machine = data + STATE_HEADER + frame;
	if (isWonderSwan(p->system)) {
		wsStateSave(machine);
	}
	if (isNeoGeoPocket(p->system)) {
		return ngpStateSave(machine);
	}
	if (isPokemonMini(p->system)) {
		pmStateSave(machine);
	}
	if (isGameMaster(p->system)) {
		gmStateSave(machine);
	}
	if (isGamecom(p->system)) {
		gcStateSave(machine);
	}
	return true;
}

bool pcktLoadState(struct Pckt* p, const uint8_t* data, size_t size) {
	size_t const own = pcktStateSizeOf(p, data, size);
	if (!own || size < own || (get32(data + 8) & ~(uint32_t) STATE_BOOT) != stateSystem(p)) {
		return false;
	}
	size_t const frame = lastFrameSize(p->system, get32(data + 4));
	const uint8_t* const machine = data + STATE_HEADER + frame;
	size_t const machineSize = size - STATE_HEADER - frame;
	uint32_t const boot = (get32(data + 8) & STATE_BOOT) >> STATE_BOOT_SHIFT;
	if (boot && (!isWonderSwan(p->system) || !wsHasBoot((enum WsBoot) boot))) {
		return false;
	}
	if (isWonderSwan(p->system)) {
		if (!wsStateLoad(machine, machineSize)) {
			return false;
		}
		p->rotation = ws.m.ppu.rotation;
	}
	if (isNeoGeoPocket(p->system) && !ngpStateLoad(machine, machineSize)) {
		return false;
	}
	if (isPokemonMini(p->system) && !pmStateLoad(machine, machineSize)) {
		return false;
	}
	if (isGameMaster(p->system) && !gmStateLoad(machine, machineSize)) {
		return false;
	}
	if (isGamecom(p->system) && !gcStateLoad(machine, machineSize)) {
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
	memcpy(p->lastFrame, data + STATE_HEADER, frame);
	return true;
}
