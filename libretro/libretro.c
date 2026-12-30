/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "libretro.h"
#include "linkmodes.h"
#include "options.h"
#include "pckt.h"
#include "stickdpad.h"

#include <file/archive_file.h>
#include <file/file_path.h>
#include <lists/string_list.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <zlib.h>

// The libretro core: the small handhelds, the system picked by the game's extension (or, in an archive,
// the extension of the game inside it).

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;

static struct Pckt pckt;
static bool suggestExact; // Separate in Standard with a console some of whose games need Exact
static bool loaded;

#define EXTENSIONS "ws|wsc|pc2|ngp|ngc|npc|min|bin|tgc"

// Screen Layout, for Link Mode Together
enum { SCREENS_SIDE, SCREENS_STACKED, SCREENS_PLAYER1, SCREENS_PLAYER2 };
static int screens;

static void screensSize(unsigned w, unsigned h, unsigned* W, unsigned* H) {
	*W = arqPairRunning() && screens == SCREENS_SIDE ? 2 * w : w;
	*H = arqPairRunning() && screens == SCREENS_STACKED ? 2 * h : h;
}

// Keys and values match saved configurations; labels are what the menu shows. The sections and their
// order are Arqulators' (docs/OPTIONS.md), the same in every arq emulator.
static struct retro_core_option_v2_definition optionDefinitions[] = {
	{ "arq_pckt_cpu_core", "CPU Emulation", NULL,
		"Recompiler: fastest. Interpreter: runs the game one instruction at a time, with the same timing and "
		"results and no generated code; slower, for systems that don't allow generated code. Applies on "
		"Restart.",
		NULL, "system", { { "recompiler", "Recompiler" }, { "interpreter", "Interpreter" }, { NULL, NULL } },
		"recompiler" },
	{ "arq_pckt_ws_model", "WonderSwan Model", NULL,
		"Which WonderSwan plays the WonderSwans' games: each on its own (a WonderSwan game on a WonderSwan, a "
		"Color game on a Color), every one on a WonderSwan Color, or every one on a SwanCrystal, whose screen "
		"shows colours brighter and with less blur. Applies on Restart.",
		NULL, "system", { { "own", "Each on Its Own" }, { "color", "WonderSwan Color" }, { "crystal", "SwanCrystal" },
		{ NULL, NULL } }, "own" },
	{ "arq_pckt_ws_boot", "WonderSwan Boot ROM", NULL,
		"On: the console's boot ROM runs first, with its logo, as the console starts. It is found in the system folder: MAME's wswan.zip and wscolor.zip, or "
		"swancrystal_boot.rom. Off: arqPCKT's own opening plays instead, unless Fast Boot is on. Applies on Restart.",
		NULL, "system", { { "disabled", "Off" }, { "enabled", "On" }, { NULL, NULL } }, "disabled" },
	{ "arq_pckt_bios", "BIOS", NULL,
		"What starts the Neo Geo Pocket's, Neo Geo Pocket Color's and Pokemon mini's games. Auto: the console's own BIOS from the system "
		"folder, and without one arqPCKT's open BIOS. Open BIOS: arqPCKT's, whatever the system folder holds. Applies "
		"on Restart.",
		NULL, "system", { { "Auto", NULL }, { "Open BIOS", NULL }, { NULL, NULL } }, "Auto" },
	{ "arq_pckt_fast_boot", "Fast Boot", NULL,
		"Skips arqPCKT's opening, the logo and chord before a game that starts without the console's own BIOS. Any "
		"button skips it too. "
		"Applies on Restart.",
		NULL, "system", { { "disabled", "Off" }, { "enabled", "On" }, { NULL, NULL } }, "disabled" },
	{ "arq_pckt_ngp_model", "Neo Geo Pocket Model", NULL,
		"Which console plays black-and-white Neo Geo Pocket games: a Neo Geo Pocket, or a Neo Geo Pocket Color, "
		"as many were played (it runs ngpcbios.rom, and shares the Color's settings and clock). Applies on "
		"Restart.",
		NULL, "system", { { "own", "Neo Geo Pocket" }, { "color", "Neo Geo Pocket Color" }, { NULL, NULL } }, "own" },
	{ "arq_pckt_console_memory", "Console Memory", NULL,
		"Kept: the console remembers what its battery keeps from one game to the next: a WonderSwan its "
		"owner's name and settings, a Neo Geo Pocket its settings and clock, a Pokemon mini its clock. "
		"Cleared: each start and reset is a console whose battery ran out.",
		NULL, "system", { { "Kept", NULL }, { "Cleared", "Cleared at Each Start" }, { NULL, NULL } }, "Kept" },
	{ "arq_pckt_lcd_ghosting", "LCD Ghosting", NULL,
		"On: the console's slow LCD blends each frame into the last, so what games make by flickering pixels "
		"(greys, see-through shadows) shows as it did on the console. Off: each frame as drawn, sharper in "
		"motion.",
		NULL, "video", { { "enabled", "On" }, { "disabled", "Off" }, { NULL, NULL } }, "enabled" },
	{ "arq_pckt_palette", "Black-and-White Palette", NULL,
		"The colours a black-and-white screen is shown in: greys as the console's, or tinted.",
		NULL, "video", { { "grey", "Grey" }, { "green", "Green" }, { "blue", "Blue" }, { "amber", "Amber" },
		{ "inverted", "Inverted" }, { NULL, NULL } }, "grey" },
	{ "arq_pckt_left_stick_dpad", "Left Stick as D-Pad", NULL,
		"The left stick presses the D-pad too. Off: the game ignores the left stick.",
		NULL, "input", { { "enabled", "On" }, { "disabled", "Off" }, { NULL, NULL } }, "enabled" },
	{ "arq_pckt_rumble", "Rumble", NULL,
		"The Pokemon mini's rumble motor runs the controller's rumble.",
		NULL, "input", { { "enabled", "On" }, { "disabled", "Off" }, { NULL, NULL } }, "enabled" },
	{ "arq_pckt_link_mode", "Link Mode", NULL,
		"Two consoles joined by the link cable (the Pokemon mini's infrared), for games two play. Together: both consoles on every device, "
		"player 2's controller on the second (for two on one device, or RetroArch's netplay, which then keeps "
		"them in step). Separate: one console on each device, joined through RetroArch's netplay (not for the "
		"Pokemon mini, whose infrared is too quick for it). Player 2's "
		"saves are in arqPCKT Together in the save folder. Applies on Restart.",
		NULL, "link", { { "off", "Off" }, { "together", "Together" }, { "separate", "Separate" }, { NULL, NULL } },
		"off" },
	{ "arq_pckt_link_screens", "Screen Layout", NULL,
		"With Link Mode Together, how the two screens are shown, and whose sound is heard: both, or the one "
		"shown.",
		NULL, "link", { { "side", "Side by Side" }, { "stacked", "Top and Bottom" }, { "player1", "Player 1 Only" },
		{ "player2", "Player 2 Only" }, { NULL, NULL } }, "side" },
	{ "arq_pckt_link_timing", "Separate Timing", NULL,
		"With Link Mode Separate. Standard: each console runs at its own pace, and what one sends comes in "
		"when the network brings it, a frame or more late. Exact: what's sent comes in exactly when a real "
		"cable would bring it; the network's delay slows both consoles, so it wants a short ping, and a Neo "
		"Geo Pocket needs about twice the speed. Both players should pick the same. Applies on "
		"Restart.",
		NULL, "link", { { "standard", "Standard" }, { "exact", "Exact" }, { NULL, NULL } }, "standard" },
	{ "arq_pckt_eeprom", "Pokemon Mini EEPROM", "EEPROM",
		"Per Game: each Pokemon mini game keeps its own save. Shared: one EEPROM for every game, as the "
		"console has, so the clock set in one game holds in all, and like the console's it has room for only a "
		"few games' saves. Applies on Restart.",
		NULL, "media", { { "per_game", "Per Game" }, { "shared", "Shared, as the Console" }, { NULL, NULL } },
		"per_game" },
	{ NULL, NULL, NULL, NULL, NULL, NULL, { { NULL, NULL } }, NULL },
};

static struct retro_core_option_v2_category categories[] = {
	{ "system", "System", "The CPU and the console's own memory." },
	{ "video", "Video", "How the screen is shown." },
	{ "input", "Input", "The controller." },
	{ "link", "Link", "Two consoles joined by the link cable." },
	{ "media", "Media and Saves", "Where saves are kept." },
	{ NULL, NULL, NULL },
};

static struct retro_core_options_v2 options = { categories, optionDefinitions };

void retro_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	bool noGame = false;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &noGame);
	static const struct retro_controller_description pads[] = {
		{ "Handheld", RETRO_DEVICE_JOYPAD },
	};
	static const struct retro_controller_info info[] = {
		{ pads, 1 }, { NULL, 0 },
	};
	cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*) info);
	optionsGive(cb, &options);
}

void retro_set_video_refresh(retro_video_refresh_t cb) {
	video_cb = cb;
}

void retro_set_audio_sample(retro_audio_sample_t cb) {
	(void) cb;
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
	audio_batch_cb = cb;
}

void retro_set_input_poll(retro_input_poll_t cb) {
	input_poll_cb = cb;
}

void retro_set_input_state(retro_input_state_t cb) {
	input_state_cb = cb;
}

void retro_init(void) {
}

void retro_deinit(void) {
}

unsigned retro_api_version(void) {
	return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info* info) {
	memset(info, 0, sizeof(*info));
	info->library_version = "1.2.1";
	// RetroArch unpacks archives itself, so achievements identify the game inside; a frontend that
	// hands over a whole archive still has it opened here
	info->library_name = "arqPCKT";
	info->valid_extensions = EXTENSIONS;
	info->need_fullpath = false;
	info->block_extract = false;
}

// The picture turned a quarter left when a WonderSwan game is played upright, as ares turns its screen
static unsigned rotationShown;

// The shape is the one seen, after the turn: RetroArch only swaps it when it doesn't turn the picture itself
static struct retro_game_geometry geometry(unsigned w, unsigned h) {
	float const shape = rotationShown & 1 ? (float) h / (float) w : (float) w / (float) h;
	return (struct retro_game_geometry) { w, h, 2 * PCKT_MAX_WIDTH, 2 * PCKT_MAX_HEIGHT, shape };
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
	memset(info, 0, sizeof(*info));
	const struct PcktSystemInfo* const s = pcktSystemInfo(loaded ? pckt.system : PCKT_WONDERSWAN);
	unsigned W, H;
	screensSize(s->width, s->height, &W, &H);
	info->geometry = geometry(W, H);
	info->timing.fps = s->fps;
	info->timing.sample_rate = s->soundRate;
}

void retro_set_controller_port_device(unsigned port, unsigned device) {
	(void) port;
	(void) device;
}

// Whole or not at all: to a .part file, then renamed over the old one
static bool writeWhole(const char* path, const uint8_t* data, size_t size) {
	char part[4096 + 8];
	snprintf(part, sizeof(part), "%s.part", path);
	FILE* const f = fopen(part, "wb");
	bool ok = f && fwrite(data, 1, size, f) == size;
	ok = f && !fclose(f) && ok;
	if (ok) {
		remove(path);
		ok = !rename(part, path);
	}
	if (!ok) {
		remove(part);
	}
	return ok;
}

static uint8_t* readFile(const char* path, size_t* size);

// A save kept in a file of its own (a Neo Geo Pocket's flash): <saves>/<game>.ngf, named as RetroArch names
// a game's .srm. Read at load (else Mednafen's <game>.flash, the same file), and written two seconds after
// the game last wrote its flash, at reset and at unload.
static char saveFilePath[4096];
static uint32_t saveFileWritten; // pcktSaveFileChanges when it was
static unsigned saveFileQuiet;   // frames since the game last wrote, while not yet in the file

// The game's name, as RetroArch names its saves: after the last slash, before an archive's # and the last dot
static size_t gameName(const char* game, const char** name) {
	*name = game;
	for (const char* c = game; *c && *c != '#'; c++) {
		if (*c == '/' || *c == '\\') {
			*name = c + 1;
		}
	}
	size_t length = strcspn(*name, "#");
	for (size_t i = length; i > 0; i--) {
		if ((*name)[i - 1] == '.') {
			return i - 1;
		}
	}
	return length;
}

static void saveFileOpen(const char* game) {
	saveFilePath[0] = 0;
	const char* const extension = pcktSaveFileExtension(&pckt);
	const char* saves = NULL;
	if (!extension || !game || !environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves) || !saves || !saves[0]) {
		return;
	}
	const char* name;
	size_t const length = gameName(game, &name);
	char other[4096];
	int const n = snprintf(saveFilePath, sizeof(saveFilePath), "%s/%.*s.%s", saves, (int) length, name, extension);
	snprintf(other, sizeof(other), "%s/%.*s.flash", saves, (int) length, name);
	if (n < 0 || (size_t) n >= sizeof(saveFilePath)) {
		saveFilePath[0] = 0;
		return;
	}
	size_t size = 0;
	uint8_t* data = path_is_valid(saveFilePath) ? readFile(saveFilePath, &size) : NULL;
	if (!data && path_is_valid(other)) {
		data = readFile(other, &size);
	}
	if (data && !pcktSaveFileRead(&pckt, data, size)) {
		struct retro_message message = { "arqPCKT: the game's save file couldn't be read", 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
	}
	free(data);
	saveFileWritten = pcktSaveFileChanges(&pckt);
	saveFileQuiet = 0;
}

// A Pokemon mini's EEPROM as PokeMini keeps it, <saves>/<game>.eep: read at load, so a player coming from it
// keeps their saves. The frontend's own save (.srm), read after the load, wins when there is one.
static void eepromImport(const char* game) {
	const char* saves = NULL;
	if (pckt.system != PCKT_POKEMON_MINI || !game || !environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves) ||
		!saves || !saves[0]) {
		return;
	}
	const char* name;
	size_t const length = gameName(game, &name);
	char path[4096];
	int const n = snprintf(path, sizeof(path), "%s/%.*s.eep", saves, (int) length, name);
	if (n < 0 || (size_t) n >= sizeof(path) || !path_is_valid(path)) {
		return;
	}
	size_t size = 0, room = 0;
	uint8_t* const data = readFile(path, &size);
	uint8_t* const eeprom = pcktMemory(&pckt, PCKT_MEMORY_SAVE, &room);
	if (data && eeprom && size == room) {
		memcpy(eeprom, data, size);
	}
	free(data);
}

// A Pokemon mini's EEPROM shared by every game, as the console has it: <saves>/arqPCKT/pokemini.eeprom, read
// at load and written two seconds after the game last changed it, at reset and at unload. The frontend then
// isn't given it as the game's save.
static char sharedPath[4096];
static uint8_t sharedWritten[8192]; // the EEPROM as last written to the file
static unsigned sharedQuiet;

static void sharedOpen(void) {
	sharedPath[0] = 0;
	const char* saves = NULL;
	if (pckt.system != PCKT_POKEMON_MINI || !optionIs(environ_cb, "arq_pckt_eeprom", "shared") ||
		!environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves) || !saves || !saves[0]) {
		return;
	}
	char folder[4096];
	snprintf(folder, sizeof(folder), "%s/arqPCKT", saves);
	path_mkdir(folder);
	int const n = snprintf(sharedPath, sizeof(sharedPath), "%s/pokemini.eeprom", folder);
	size_t room = 0;
	uint8_t* const eeprom = pcktMemory(&pckt, PCKT_MEMORY_SAVE, &room);
	if (n < 0 || (size_t) n >= sizeof(sharedPath) || !eeprom || room != sizeof sharedWritten) {
		sharedPath[0] = 0;
		return;
	}
	size_t size = 0;
	uint8_t* const data = path_is_valid(sharedPath) ? readFile(sharedPath, &size) : NULL;
	if (data && size == room) {
		memcpy(eeprom, data, size);
	}
	free(data);
	memcpy(sharedWritten, eeprom, room);
	sharedQuiet = 0;
}

static void sharedWrite(bool now) {
	size_t room = 0;
	uint8_t* const eeprom = sharedPath[0] ? pcktMemory(&pckt, PCKT_MEMORY_SAVE, &room) : NULL;
	if (!eeprom || room != sizeof sharedWritten || !memcmp(eeprom, sharedWritten, room)) {
		return;
	}
	if (!now && ++sharedQuiet < 120) {
		return;
	}
	if (writeWhole(sharedPath, eeprom, room)) {
		memcpy(sharedWritten, eeprom, room);
	}
	sharedQuiet = 0;
}

static void saveFileWrite(bool now) {
	uint32_t const changes = pcktSaveFileChanges(&pckt);
	if (!saveFilePath[0] || changes == saveFileWritten) {
		return;
	}
	if (!now && ++saveFileQuiet < 120) {
		return;
	}
	size_t const size = pcktSaveFileWrite(&pckt, NULL, 0);
	uint8_t* const data = malloc(size);
	if (data && pcktSaveFileWrite(&pckt, data, size) == size && writeWhole(saveFilePath, data, size)) {
		saveFileWritten = changes;
	}
	saveFileQuiet = 0;
	free(data);
}

// The console's own memory (the Neo Geo Pockets' RAM and clock): <saves>/arqPCKT/<system>.console, read
// at load and written at unload and reset
static char consolePath[4096];

static bool consoleCleared(void) {
	return optionIs(environ_cb, "arq_pckt_console_memory", "Cleared");
}

static void consoleOpen(void) {
	consolePath[0] = 0;
	const char* const name = pcktConsoleName(&pckt);
	const char* saves = NULL;
	if (!name || !environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves) || !saves || !saves[0]) {
		return;
	}
	char folder[4096];
	snprintf(folder, sizeof(folder), "%s/arqPCKT", saves);
	path_mkdir(folder);
	int const n = snprintf(consolePath, sizeof(consolePath), "%s/%s.console", folder, name);
	if (n < 0 || (size_t) n >= sizeof(consolePath)) {
		consolePath[0] = 0;
		return;
	}
	if (consoleCleared()) {
		return;
	}
	size_t size = 0;
	uint8_t* const data = path_is_valid(consolePath) ? readFile(consolePath, &size) : NULL;
	if (data) {
		pcktConsoleLoad(&pckt, data, size, (int64_t) time(NULL));
	}
	free(data);
}

static void consoleWrite(void) {
	size_t const size = pcktConsoleSize(&pckt);
	uint8_t* const data = consolePath[0] && size ? malloc(size) : NULL;
	if (!data) {
		return;
	}
	pcktSetTime(&pckt, (int64_t) time(NULL));
	pcktConsoleSave(&pckt, data);
	writeWhole(consolePath, data, size);
	free(data);
}

// A Neo Geo Pocket's RAM where the CPU sees it: the work RAM at 0x4000 and the sound CPU's at 0x7000,
// which achievements read as one. RETRO_MEMORY_SYSTEM_RAM is the work RAM alone. libretro wants each
// range a power of two long, so the 12 KB of work RAM is given as 8 and 4.
static void memoryMap(void) {
	static struct retro_memory_descriptor ranges[3];
	size_t soundSize = 0, workSize = 0;
	uint8_t* const sound = pcktSoundRam(&pckt, &soundSize);
	if (!sound) {
		return;
	}
	uint8_t* const work = pcktMemory(&pckt, PCKT_MEMORY_RAM, &workSize);
	ranges[0] = (struct retro_memory_descriptor) { .flags = RETRO_MEMDESC_SYSTEM_RAM, .ptr = work,
		.start = 0x4000, .len = 0x2000 };
	ranges[1] = (struct retro_memory_descriptor) { .flags = RETRO_MEMDESC_SYSTEM_RAM, .ptr = work + 0x2000,
		.start = 0x6000, .len = workSize - 0x2000 };
	ranges[2] = (struct retro_memory_descriptor) { .flags = RETRO_MEMDESC_SYSTEM_RAM, .ptr = sound,
		.start = 0x7000, .len = soundSize };
	struct retro_memory_map map = { ranges, 3 };
	environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
}

// A black-and-white Neo Geo Pocket game, played on a Color (Neo Geo Pocket Model)
static bool ngpMonoGame;

// The options shown: those for the system the game is for
static void showOptions(void) {
	enum PcktSystem const system = pckt.system;
	bool const pokemonMini = system == PCKT_POKEMON_MINI;
	bool const neoGeoPocket = system == PCKT_NEOGEO_POCKET || system == PCKT_NEOGEO_POCKET_COLOR;
	bool const swan = system == PCKT_WONDERSWAN || system == PCKT_WONDERSWAN_COLOR;
	const struct {
		const char* key;
		bool shown;
	} shown[] = {
		{ "arq_pckt_cpu_core", pcktHasRecompiler(system) },
		{ "arq_pckt_ws_model", swan },
		{ "arq_pckt_ws_boot", swan },
		{ "arq_pckt_console_memory", neoGeoPocket || pokemonMini || swan },
		{ "arq_pckt_ngp_model", system == PCKT_NEOGEO_POCKET || (system == PCKT_NEOGEO_POCKET_COLOR && ngpMonoGame) },
		{ "arq_pckt_bios", pcktOpenBios(system) != NULL },
		{ "arq_pckt_fast_boot", pcktHasOpening(system) },
		{ "arq_pckt_lcd_ghosting", true },
		{ "arq_pckt_palette", pcktMonochrome(&pckt) },
		{ "arq_pckt_left_stick_dpad", true },
		{ "arq_pckt_rumble", pokemonMini },
		{ "arq_pckt_eeprom", pokemonMini },
		{ "arq_pckt_link_mode", pcktHasLink(system) },
		{ "arq_pckt_link_screens", arqPairRunning() },
		{ "arq_pckt_link_timing", pcktHasLink(system) },
	};
	for (size_t i = 0; i < sizeof shown / sizeof *shown; i++) {
		struct retro_core_option_display display = { shown[i].key, shown[i].shown };
		environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display);
	}
}

// The options that can change while a game runs
static struct retro_rumble_interface rumble;
static bool rumbleOn, rumbleShown;

// Left Stick as D-Pad, and the players whose buttons are named (describeButtons)
static bool stickDpad = true;
static unsigned playersNamed;

static void describeButtons(unsigned players);

static void readOptions(void) {
	pckt.rawFrames = optionIs(environ_cb, "arq_pckt_lcd_ghosting", "disabled");
	static const struct OptionChoice palettes[] = {
		{ "grey", PCKT_PALETTE_GREY }, { "green", PCKT_PALETTE_GREEN }, { "blue", PCKT_PALETTE_BLUE },
		{ "amber", PCKT_PALETTE_AMBER }, { "inverted", PCKT_PALETTE_INVERTED },
	};
	pckt.palette = (enum PcktPalette) optionChoice(environ_cb, "arq_pckt_palette", palettes,
		sizeof palettes / sizeof *palettes, PCKT_PALETTE_GREY);
	rumbleOn = !optionIs(environ_cb, "arq_pckt_rumble", "disabled");
	bool const stick = !optionIs(environ_cb, "arq_pckt_left_stick_dpad", "disabled");
	if (stick != stickDpad) {
		stickDpad = stick;
		if (playersNamed) {
			describeButtons(playersNamed);
		}
	}
	static const struct OptionChoice layouts[] = {
		{ "side", SCREENS_SIDE }, { "stacked", SCREENS_STACKED }, { "player1", SCREENS_PLAYER1 }, { "player2", SCREENS_PLAYER2 },
	};
	screens = optionChoice(environ_cb, "arq_pckt_link_screens", layouts, sizeof layouts / sizeof *layouts, SCREENS_SIDE);
}

static void showRumble(bool on) {
	if (on != rumbleShown && rumble.set_rumble_state) {
		rumble.set_rumble_state(0, RETRO_RUMBLE_STRONG, on ? 0xffff : 0);
	}
	rumbleShown = on;
}

void retro_reset(void) {
	if (loaded) {
		showRumble(false);
		saveFileWrite(true);
		sharedWrite(true);
		consoleWrite();
		if (consoleCleared()) {
			pcktConsoleClear(&pckt);
		} else {
			pcktReset(&pckt);
		}
		arqPairReset();
	}
}

// The buttons, as ares's own frontend lays them out on a pad: the WonderSwan's X pad on the d-pad, its
// Y pad on the shoulders (Y1 L, Y2 L2, Y3 R, Y4 R2), B and A on the bottom and right face buttons, Start;
// and the sound button, which ares leaves off, on Select; upright has its own (wonderSwanUprightButtons). The
// Pocket Challenge V2's arrows on the d-pad, Circle, Clear and Pass on the bottom, right and left face buttons,
// View on Start, Escape on Select. The Neo Geo Pocket's stick on the d-pad, A and B (left and right on the
// console) on the bottom and right face buttons, as the WonderSwan's B and A, Option on Start, and Power on
// Select.
struct Button {
	unsigned id;
	uint16_t bit;
	const char* name;
};

static const struct Button wonderSwanButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_WS_X1, "X1 (Up)" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_WS_X2, "X2 (Right)" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_WS_X3, "X3 (Down)" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_WS_X4, "X4 (Left)" },
	{ RETRO_DEVICE_ID_JOYPAD_L, PCKT_WS_Y1, "Y1" },
	{ RETRO_DEVICE_ID_JOYPAD_L2, PCKT_WS_Y2, "Y2" },
	{ RETRO_DEVICE_ID_JOYPAD_R, PCKT_WS_Y3, "Y3" },
	{ RETRO_DEVICE_ID_JOYPAD_R2, PCKT_WS_Y4, "Y4" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_WS_B, "B" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_WS_A, "A" },
	{ RETRO_DEVICE_ID_JOYPAD_START, PCKT_WS_START, "Start" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_WS_VOLUME, "Sound" },
};

// A WonderSwan held upright has its Y pad under the left thumb and its X pad under the right. The machine turns
// the pads (ws.c's keypadRead): the X bits then press the left thumb's four and the Y bits the right thumb's, as
// the picture has them (Y1 top, Y2 right, Y3 bottom, Y4 left). So those are on the face buttons, and B and A,
// which are then at the console's top, on L and R. The right and left ones stay on L2 and R2 too.
static const struct Button wonderSwanUprightButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_WS_X1, "Up" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_WS_X2, "Right" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_WS_X3, "Down" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_WS_X4, "Left" },
	{ RETRO_DEVICE_ID_JOYPAD_X, PCKT_WS_Y1, "Top Button" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_WS_Y2, "Right Button" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_WS_Y3, "Bottom Button" },
	{ RETRO_DEVICE_ID_JOYPAD_Y, PCKT_WS_Y4, "Left Button" },
	{ RETRO_DEVICE_ID_JOYPAD_L, PCKT_WS_B, "B" },
	{ RETRO_DEVICE_ID_JOYPAD_R, PCKT_WS_A, "A" },
	{ RETRO_DEVICE_ID_JOYPAD_L2, PCKT_WS_Y2, "Right Button" },
	{ RETRO_DEVICE_ID_JOYPAD_R2, PCKT_WS_Y4, "Left Button" },
	{ RETRO_DEVICE_ID_JOYPAD_START, PCKT_WS_START, "Start" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_WS_VOLUME, "Sound" },
};

static const struct Button pocketChallengeButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_PC2_UP, "Up" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_PC2_DOWN, "Down" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_PC2_LEFT, "Left" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_PC2_RIGHT, "Right" },
	{ RETRO_DEVICE_ID_JOYPAD_Y, PCKT_PC2_PASS, "Pass" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_PC2_CIRCLE, "Circle" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_PC2_CLEAR, "Clear" },
	{ RETRO_DEVICE_ID_JOYPAD_START, PCKT_PC2_VIEW, "View" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_PC2_ESCAPE, "Escape" },
};

static const struct Button neoGeoPocketButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_NGP_UP, "Up" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_NGP_DOWN, "Down" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_NGP_LEFT, "Left" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_NGP_RIGHT, "Right" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_NGP_A, "A" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_NGP_B, "B" },
	{ RETRO_DEVICE_ID_JOYPAD_START, PCKT_NGP_OPTION, "Option" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_NGP_POWER, "Power" },
};

static const struct Button pokemonMiniButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_PM_UP, "Up" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_PM_DOWN, "Down" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_PM_LEFT, "Left" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_PM_RIGHT, "Right" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_PM_A, "A" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_PM_B, "B" },
	{ RETRO_DEVICE_ID_JOYPAD_R, PCKT_PM_C, "C" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_PM_POWER, "Power" },
	{ RETRO_DEVICE_ID_JOYPAD_L, PCKT_PM_SHAKE, "Shake" },
};

static const struct Button gameMasterButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_GM_UP, "Up" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_GM_DOWN, "Down" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_GM_LEFT, "Left" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_GM_RIGHT, "Right" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_GM_B, "B" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_GM_A, "A" },
	{ RETRO_DEVICE_ID_JOYPAD_START, PCKT_GM_START, "Start" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_GM_SELECT, "Select" },
};

// The Game.com's: its four buttons in a row, Menu, Pause and Sound; the touch screen is the pointer (a touch
// or the mouse)
static const struct Button gamecomButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_UP, PCKT_GC_UP, "Up" },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN, PCKT_GC_DOWN, "Down" },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT, PCKT_GC_LEFT, "Left" },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT, PCKT_GC_RIGHT, "Right" },
	{ RETRO_DEVICE_ID_JOYPAD_Y, PCKT_GC_A, "A" },
	{ RETRO_DEVICE_ID_JOYPAD_B, PCKT_GC_B, "B" },
	{ RETRO_DEVICE_ID_JOYPAD_A, PCKT_GC_C, "C" },
	{ RETRO_DEVICE_ID_JOYPAD_X, PCKT_GC_D, "D" },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, PCKT_GC_MENU, "Menu" },
	{ RETRO_DEVICE_ID_JOYPAD_START, PCKT_GC_PAUSE, "Pause" },
	{ RETRO_DEVICE_ID_JOYPAD_L, PCKT_GC_SOUND, "Sound" },
};

static const struct Button* buttons;
static size_t buttonCount;

static void setButtons(enum PcktSystem system) {
	buttons = NULL;
	buttonCount = 0;
	if (system == PCKT_WONDERSWAN || system == PCKT_WONDERSWAN_COLOR) {
		buttons = wonderSwanButtons;
		buttonCount = sizeof wonderSwanButtons / sizeof *wonderSwanButtons;
	} else if (system == PCKT_POCKET_CHALLENGE_V2) {
		buttons = pocketChallengeButtons;
		buttonCount = sizeof pocketChallengeButtons / sizeof *pocketChallengeButtons;
	} else if (system == PCKT_NEOGEO_POCKET || system == PCKT_NEOGEO_POCKET_COLOR) {
		buttons = neoGeoPocketButtons;
		buttonCount = sizeof neoGeoPocketButtons / sizeof *neoGeoPocketButtons;
	} else if (system == PCKT_POKEMON_MINI) {
		buttons = pokemonMiniButtons;
		buttonCount = sizeof pokemonMiniButtons / sizeof *pokemonMiniButtons;
	} else if (system == PCKT_GAME_MASTER) {
		buttons = gameMasterButtons;
		buttonCount = sizeof gameMasterButtons / sizeof *gameMasterButtons;
	} else if (system == PCKT_GAMECOM) {
		buttons = gamecomButtons;
		buttonCount = sizeof gamecomButtons / sizeof *gamecomButtons;
	}
	describeButtons(1);
}

// A WonderSwan's buttons as its picture is turned now. Asked before each frame, so a state just loaded has its own.
static void turnButtons(void) {
	const struct Button* const was = buttons;
	if (buttons == wonderSwanButtons || buttons == wonderSwanUprightButtons) {
		if (pckt.rotation == 90) {
			buttons = wonderSwanUprightButtons;
			buttonCount = sizeof wonderSwanUprightButtons / sizeof *wonderSwanUprightButtons;
		} else {
			buttons = wonderSwanButtons;
			buttonCount = sizeof wonderSwanButtons / sizeof *wonderSwanButtons;
		}
	}
	if (buttons != was) {
		describeButtons(playersNamed);
	}
}

// The buttons a player holds, a bit each at its RETRO_DEVICE_ID_JOYPAD_* number, the left stick's directions
// with the d-pad's (no console here has a stick of its own to read). A WonderSwan turned upright turns its
// pads after this, so the stick turns with them.
static unsigned padHeld(unsigned port) {
	unsigned held = stickDpad ? stickDpadHeld(input_state_cb, port) : 0;
	const struct Button* asked = buttons;
	size_t count = buttonCount;
	if (asked == wonderSwanButtons) {
		// (Together's player 2 may be upright while player 1 isn't: these have every button of both ways)
		asked = wonderSwanUprightButtons;
		count = sizeof wonderSwanUprightButtons / sizeof *wonderSwanUprightButtons;
	}
	for (size_t i = 0; i < count; i++) {
		if (input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, asked[i].id)) {
			held |= 1u << asked[i].id;
		}
	}
	return held;
}

// The buttons named for RetroArch's remapping: player 1's, and with Link Mode Together player 2's too;
// and the left stick where it presses the d-pad
static void describeButtons(unsigned players) {
	struct retro_input_descriptor descriptors[2 * (16 + 2) + 1];
	playersNamed = players;
	size_t n = 0;
	for (unsigned port = 0; port < players; port++) {
		for (size_t i = 0; i < buttonCount && i < 16; i++) {
			descriptors[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_JOYPAD, 0, buttons[i].id, buttons[i].name };
		}
		if (stickDpad && buttonCount) {
			descriptors[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
				RETRO_DEVICE_ID_ANALOG_X, "Left / Right" };
			descriptors[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
				RETRO_DEVICE_ID_ANALOG_Y, "Up / Down" };
		}
	}
	descriptors[n] = (struct retro_input_descriptor) { 0, 0, 0, 0, NULL };
	environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descriptors);
}

static void showRotation(void) {
	turnButtons();
	unsigned const rotation = pckt.rotation == 90 ? 1 : 0;
	if (rotation != rotationShown) {
		environ_cb(RETRO_ENVIRONMENT_SET_ROTATION, (void*) &rotation);
		rotationShown = rotation;
		struct retro_system_av_info av;
		retro_get_system_av_info(&av);
		environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &av.geometry);
	}
}

// Together's two screens as Screen Layout has them, and the sound of those shown

static void showBoth(unsigned w, unsigned h) {
	static uint32_t both[4 * PCKT_MAX_WIDTH * PCKT_MAX_HEIGHT];
	static int16_t sound[2 * PCKT_SOUND_FRAMES];
	static unsigned toldW, toldH;
	unsigned sw, sh;
	const uint32_t* const second = arqPairPicture(&sw, &sh);
	unsigned W, H;
	screensSize(w, h, &W, &H);
	for (unsigned y = 0; y < H; y++) {
		for (unsigned x = 0; x < W; x++) {
			unsigned player = screens == SCREENS_PLAYER2 ? 1 : 0, px = x, py = y;
			if (screens == SCREENS_SIDE && x >= w) {
				player = 1;
				px = x - w;
			} else if (screens == SCREENS_STACKED && y >= h) {
				player = 1;
				py = y - h;
			}
			uint32_t c = 0;
			if (player == 0) {
				c = pckt.picture[py * w + px];
			} else if (second && px < sw && py < sh) {
				c = second[py * sw + px];
			}
			both[y * W + x] = c;
		}
	}
	if (W != toldW || H != toldH) {
		struct retro_game_geometry const g = geometry(W, H);
		environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, (void*) &g);
		toldW = W;
		toldH = H;
	}
	video_cb(both, W, H, W * sizeof(uint32_t));
	size_t secondFrames;
	const int16_t* const secondSound = arqPairSound(&secondFrames);
	size_t const frames = pckt.soundFrames;
	for (size_t i = 0; i < 2 * frames; i++) {
		int const a = screens == SCREENS_PLAYER2 ? 0 : pckt.sound[i];
		int const b = screens == SCREENS_PLAYER1 || i >= 2 * secondFrames ? 0 : secondSound[i];
		int const m = a + b;
		sound[i] = (int16_t) (m > 32767 ? 32767 : m < -32768 ? -32768 : m);
	}
	if (frames) {
		audio_batch_cb(sound, frames);
	}
}

// Cheats: "AAAA:VV" in hex, several joined by any of "+,;._ ", as Beetle WonderSwan reads them. Below
// 0x10000 the address is in the system's RAM, as RETRO_MEMORY_SYSTEM_RAM shows it, from 0x10000 in the
// cartridge's save. Each is written before every frame; in a linked pair, on the first console only.
#define CHEATS_MOST 65536 // as many as the app's lists hold

struct CheatWrite {
	uint32_t address;
	uint8_t value;
};

static char** cheatText;
static unsigned cheatCount;
// Every code's writes, in the cheats' order, read from their text once it changes
static struct CheatWrite* cheatWrites;
static size_t cheatWriteCount;
static bool cheatsChanged;

// The writes in a cheat's text, put in "to" unless it's NULL
static size_t cheatRead(const char* part, struct CheatWrite* to) {
	static const char between[] = "+,;._ ";
	static const char hex[] = "0123456789abcdefABCDEF";
	size_t count = 0;
	while (part && *(part += strspn(part, between))) {
		size_t const length = strcspn(part, between);
		size_t const digits = strspn(part, hex);
		// An address of one to five digits, a colon and two more
		if (digits >= 1 && digits <= 5 && length == digits + 3 && part[digits] == ':' &&
			strspn(part + digits + 1, hex) == 2) {
			if (to) {
				to[count] = (struct CheatWrite) { (uint32_t) strtoul(part, NULL, 16),
					(uint8_t) strtoul(part + digits + 1, NULL, 16) };
			}
			count++;
		}
		part += length;
	}
	return count;
}

static void cheatsRead(void) {
	size_t count = 0;
	for (unsigned i = 0; i < cheatCount; i++) {
		count += cheatRead(cheatText[i], NULL);
	}
	free(cheatWrites);
	cheatWrites = count ? malloc(count * sizeof *cheatWrites) : NULL;
	cheatWriteCount = 0;
	for (unsigned i = 0; cheatWrites && i < cheatCount; i++) {
		cheatWriteCount += cheatRead(cheatText[i], cheatWrites + cheatWriteCount);
	}
	cheatsChanged = false;
}

static void cheatsApply(void) {
	if (cheatsChanged) {
		cheatsRead();
	}
	if (!cheatWriteCount) {
		return;
	}
	size_t ramSize = 0, saveSize = 0;
	uint8_t* const ram = pcktMemory(&pckt, PCKT_MEMORY_RAM, &ramSize);
	uint8_t* const save = pcktMemory(&pckt, PCKT_MEMORY_SAVE, &saveSize);
	for (size_t i = 0; i < cheatWriteCount; i++) {
		uint32_t const address = cheatWrites[i].address;
		if (address < 0x10000 && ram && address < ramSize) {
			ram[address] = cheatWrites[i].value;
		} else if (address >= 0x10000 && save && address - 0x10000 < saveSize) {
			save[address - 0x10000] = cheatWrites[i].value;
		}
	}
}

void retro_cheat_reset(void) {
	for (unsigned i = 0; i < cheatCount; i++) {
		free(cheatText[i]);
	}
	free(cheatText);
	free(cheatWrites);
	cheatText = NULL;
	cheatWrites = NULL;
	cheatCount = 0;
	cheatWriteCount = 0;
	cheatsChanged = false;
}

void retro_cheat_set(unsigned index, bool enabled, const char* code) {
	if (index >= CHEATS_MOST) {
		return;
	}
	bool const on = enabled && code;
	if (index >= cheatCount) {
		if (!on) {
			return;
		}
		unsigned count = cheatCount ? cheatCount : 64;
		while (count <= index) {
			count *= 2;
		}
		char** const more = realloc(cheatText, count * sizeof *more);
		if (!more) {
			return;
		}
		memset(more + cheatCount, 0, (count - cheatCount) * sizeof *more);
		cheatText = more;
		cheatCount = count;
	}
	free(cheatText[index]);
	cheatText[index] = on ? strdup(code) : NULL;
	cheatsChanged = true;
}

void retro_run(void) {
	if (suggestExact) {
		linkSuggestExact(environ_cb);
	}
	bool updated = false;
	if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
		readOptions();
	}
	input_poll_cb();
	uint16_t held = 0;
	turnButtons();
	unsigned const pad = padHeld(0);
	for (size_t i = 0; i < buttonCount; i++) {
		if (pad >> buttons[i].id & 1) {
			held |= buttons[i].bit;
		}
	}
	if (pckt.system == PCKT_GAMECOM && input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED)) {
		// The pointer's -0x7fff to 0x7fff across the picture, to its pixels
		int const x = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
		int const y = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);
		const struct PcktSystemInfo* const info = pcktSystemInfo(pckt.system);
		if (x > -0x8000 && y > -0x8000) {
			held |= PCKT_GC_STYLUS;
			pckt.stylusX = (uint16_t) ((x + 0x7fff) * (int) info->width / 0xfffe);
			pckt.stylusY = (uint16_t) ((y + 0x7fff) * (int) info->height / 0xfffe);
		}
	}
	pckt.buttons = held;
	pcktSetTime(&pckt, (int64_t) time(NULL));
	arqCableFrameBegin();
	if (arqPairRunning()) {
		int16_t second[16] = { 0 }; // the system's buttons, as player 2 holds them
		unsigned const secondPad = padHeld(1);
		for (size_t i = 0; i < 16; i++) {
			second[i] = secondPad >> i & 1;
		}
		arqPairFrameStart(second);
	}
	cheatsApply();
	pcktRunFrame(&pckt);
	arqCableFrameEnd();
	arqPairFrameEnd();
	saveFileWrite(false);
	sharedWrite(false);
	showRotation();
	showRumble(rumbleOn && pckt.rumble);
	const struct PcktSystemInfo* const s = pcktSystemInfo(pckt.system);
	if (arqPairRunning()) {
		showBoth(s->width, s->height);
		return;
	}
	if (pckt.soundFrames) {
		audio_batch_cb(pckt.sound, pckt.soundFrames);
	}
	video_cb(pckt.picture, s->width, s->height, s->width * sizeof(uint32_t));
}

// --- Loading ---

static uint8_t* readFile(const char* path, size_t* size) {
	FILE* f = path ? fopen(path, "rb") : NULL;
	if (!f) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long const length = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* data = length > 0 ? malloc((size_t) length) : NULL;
	if (data && fread(data, 1, (size_t) length, f) != (size_t) length) {
		free(data);
		data = NULL;
	}
	fclose(f);
	*size = data ? (size_t) length : 0;
	return data;
}

// A file in a .zip or .7z
static uint8_t* archiveRead(const char* archive, const char* name, size_t* size) {
	char inner[4096];
	int const written = snprintf(inner, sizeof(inner), "%s#%s", archive, name);
	if (written < 0 || (size_t) written >= sizeof(inner)) {
		return NULL;
	}
	void* data = NULL;
	int64_t length = 0;
	if (!file_archive_compressed_read(inner, &data, NULL, &length) || length <= 0) {
		free(data);
		return NULL;
	}
	*size = (size_t) length;
	return data;
}

// The system a name's extension picks
static enum PcktSystem systemOf(const char* name) {
	const char* const dot = name ? strrchr(name, '.') : NULL;
	return dot ? pcktSystemFor(dot + 1) : PCKT_SYSTEMS;
}

// The game's file, which a frontend may hand over as a whole .zip or .7z: then the first file in it
// with a game's extension, whose extension picks the system
static uint8_t* unpacked;

static bool unpack(const struct retro_game_info* game, const uint8_t** data, size_t* size, enum PcktSystem* system) {
	free(unpacked);
	unpacked = NULL;
	*system = PCKT_SYSTEMS;
	if (game->path && path_is_compressed_file(game->path)) {
		struct string_list* games = file_archive_get_file_list(game->path, EXTENSIONS);
		if (games && games->size) {
			*system = systemOf(games->elems[0].data);
			unpacked = archiveRead(game->path, games->elems[0].data, size);
		}
		string_list_free(games);
		*data = unpacked;
	} else {
		*system = systemOf(game->path);
		if (game->data) {
			*data = game->data;
			*size = game->size;
		} else {
			unpacked = readFile(game->path, size);
			*data = unpacked;
		}
	}
	return *data != NULL && *system != PCKT_SYSTEMS;
}

// By size and CRC; one without a known CRC (crc 0) by size alone, and only loose, under its own name
static bool matches(const uint8_t* data, size_t size, const struct PcktBios* b) {
	return data && size == b->size && (!b->crc || (uint32_t) crc32(0, data, (uInt) size) == b->crc);
}

// A BIOS file from the system folder, found by its size and CRC: under its MAME name loose, or in any
// of the sets MAME keeps these systems' BIOS files in, under any name (TOSEC's, say). NULL without it.
static uint8_t* findBios(const struct PcktBios* b, size_t* size) {
	const char* system = NULL;
	if (!environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system) || !system) {
		return NULL;
	}
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s", system, b->loose);
	uint8_t* data = path_is_valid(path) ? readFile(path, size) : NULL;
	if (matches(data, *size, b)) {
		return data;
	}
	free(data);
	if (!b->zip || !b->crc) {
		return NULL;
	}
	// Its own set first, then the others'
	const char* zips[2 * PCKT_SYSTEMS + 1] = { b->zip };
	size_t count = 1;
	for (int s = 0; s < PCKT_SYSTEMS; s++) {
		for (int i = 0; i < 2; i++) {
			const char* const zip = pcktSystemInfo((enum PcktSystem) s)->bios[i].zip;
			bool seen = !zip;
			for (size_t j = 0; j < count && !seen; j++) {
				seen = !strcmp(zips[j], zip);
			}
			if (!seen) {
				zips[count++] = zip;
			}
		}
	}
	for (size_t z = 0; z < count; z++) {
		snprintf(path, sizeof(path), "%s/%s", system, zips[z]);
		struct string_list* files = path_is_valid(path) ? file_archive_get_file_list(path, NULL) : NULL;
		for (size_t i = 0; files && i < files->size; i++) {
			data = archiveRead(path, files->elems[i].data, size);
			if (matches(data, *size, b)) {
				string_list_free(files);
				return data;
			}
			free(data);
		}
		string_list_free(files);
	}
	return NULL;
}

// Link Mode: the second console beside this one, or the cable through netplay
static void linkStart(const struct retro_game_info* game) {
	suggestExact = false;
	if (!pcktHasLink(pckt.system)) {
		return;
	}
	if (optionIs(environ_cb, "arq_pckt_link_mode", "separate")) {
		bool const exact = optionIs(environ_cb, "arq_pckt_link_timing", "exact");
		linkSeparate(environ_cb, true, exact, pcktLinkLookahead(pckt.system), pcktLinkInterval(pckt.system));
		suggestExact = !exact && pcktLinkInterval(pckt.system);
		return;
	}
	const char* saves = NULL;
	if (!optionIs(environ_cb, "arq_pckt_link_mode", "together") ||
		!environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves) || !saves || !saves[0]) {
		return;
	}
	char folder[1024], error[256];
	snprintf(folder, sizeof folder, "%s/arqPCKT Together", saves);
	path_mkdir(folder);
	if (!togetherStart(environ_cb, game, folder, pcktLinkLookahead(pckt.system), error, sizeof error)) {
		static char text[400];
		snprintf(text, sizeof text, "arqPCKT: Link Mode Together couldn't start: %s", error);
		struct retro_message message = { text, 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
		return;
	}
	struct retro_system_av_info av;
	retro_get_system_av_info(&av);
	environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &av.geometry);
}

bool retro_load_game(const struct retro_game_info* game) {
	loaded = false;
	if (!game || (!game->data && !game->path)) {
		return false;
	}
	enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
		return false;
	}
	const uint8_t* data = NULL;
	size_t size = 0;
	enum PcktSystem system;
	if (!unpack(game, &data, &size, &system)) {
		free(unpacked);
		unpacked = NULL;
		struct retro_message message = { "arqPCKT: this game couldn't be read", 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
		return false;
	}
	system = pcktSystemForGame(system, data, size);
	ngpMonoGame = system == PCKT_NEOGEO_POCKET && optionIs(environ_cb, "arq_pckt_ngp_model", "color");
	if (ngpMonoGame) {
		system = PCKT_NEOGEO_POCKET_COLOR;
	}
	const struct PcktSystemInfo* const info = pcktSystemInfo(system);
	uint8_t* bios[2] = { NULL, NULL };
	size_t biosSize[2] = { 0, 0 };
	bool const open = pcktOpenBios(system) && optionIs(environ_cb, "arq_pckt_bios", "Open BIOS");
	for (int i = 0; i < 2 && !open; i++) {
		if (info->bios[i].size && !(bios[i] = findBios(&info->bios[i], &biosSize[i])) && !pcktOpenBios(system)) {
			static char text[512];
			snprintf(text, sizeof(text), "arqPCKT: the %s needs %s in the system folder: %s, or in %s", info->name,
				info->bios[i].what, info->bios[i].loose, info->bios[i].zip);
			struct retro_message message = { text, 480 };
			environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
			free(bios[0]);
			free(unpacked);
			unpacked = NULL;
			return false;
		}
	}
	pcktSetRecompiler(!optionIs(environ_cb, "arq_pckt_cpu_core", "interpreter"));
	pcktSetFastBoot(optionIs(environ_cb, "arq_pckt_fast_boot", "enabled"));
	pcktSetSwan(optionIs(environ_cb, "arq_pckt_ws_model", "crystal") ? PCKT_SWAN_CRYSTAL
		: optionIs(environ_cb, "arq_pckt_ws_model", "color") ? PCKT_SWAN_COLOR : PCKT_SWAN_OWN);
	// The WonderSwans' boot ROM, if wanted and found
	const struct PcktBios* const bootWanted = optionIs(environ_cb, "arq_pckt_ws_boot", "enabled") ? pcktBootRom(system) : NULL;
	size_t bootSize = 0;
	uint8_t* const boot = bootWanted ? findBios(bootWanted, &bootSize) : NULL;
	if (bootWanted && !boot) {
		static char text[512];
		snprintf(text, sizeof(text), "arqPCKT: %s isn't in the system folder (%s%s%s), so the game starts without it",
			bootWanted->what, bootWanted->loose, bootWanted->zip ? ", or in " : "", bootWanted->zip ? bootWanted->zip : "");
		struct retro_message message = { text, 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
	}
	pcktSetBootRom(boot, bootSize);
	bool const ok = pcktLoad(&pckt, system, data, size, (const uint8_t* const*) bios, biosSize);
	pcktSetBootRom(NULL, 0);
	free(boot);
	free(bios[0]);
	free(bios[1]);
	free(unpacked);
	unpacked = NULL;
	if (!ok) {
		struct retro_message message = { "arqPCKT: this game couldn't be loaded", 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
		return false;
	}
	loaded = true;
	saveFileOpen(game->path);
	sharedOpen();
	if (!sharedPath[0]) {
		eepromImport(game->path);
	}
	consoleOpen();
	memoryMap();
	readOptions();
	showOptions();
	if (!environ_cb(RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE, &rumble)) {
		rumble.set_rumble_state = NULL;
	}
	rumbleShown = false;
	setButtons(system);
	unsigned const rotation = 0;
	environ_cb(RETRO_ENVIRONMENT_SET_ROTATION, (void*) &rotation);
	rotationShown = 0;
	showRotation();
	linkStart(game);
	if (arqPairRunning()) {
		describeButtons(2);
	}
	showOptions();
	return true;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info* info, size_t num) {
	(void) type;
	(void) info;
	(void) num;
	return false;
}

void retro_unload_game(void) {
	retro_cheat_reset();
	if (loaded) {
		showRumble(false);
		saveFileWrite(true);
		sharedWrite(true);
		consoleWrite();
		togetherStop();
		linkSeparate(environ_cb, false, false, 0, 0);
		pcktUnload(&pckt);
		loaded = false;
	}
}

unsigned retro_get_region(void) {
	return RETRO_REGION_NTSC;
}

// With Link Mode Together, the second console and the cable follow this one's
size_t retro_serialize_size(void) {
	return loaded ? pcktStateSize(&pckt) + arqPairStateSize() : 0;
}

bool retro_serialize(void* data, size_t size) {
	if (!loaded || size < retro_serialize_size()) {
		return false;
	}
	return pcktSave(&pckt, data) && (!arqPairRunning() || arqPairSave((uint8_t*) data + pcktStateSize(&pckt)));
}

// Two consoles' state from an earlier version, whose size is another: both brought up to this one's, since
// the pair takes no other
static bool unserializeEarlierPair(const uint8_t* data, size_t size, size_t own) {
	size_t const now = pcktStateSize(&pckt), pair = arqPairStateSize(), cable = pair - 4 - now;
	uint32_t second;
	if (size < own + 4 + own + cable) {
		return false;
	}
	memcpy(&second, data + own, 4);
	uint8_t* const both = second == own ? malloc(now + pair) : NULL;
	if (!both) {
		return false;
	}
	uint32_t const nowSize = (uint32_t) now;
	memcpy(both + now, &nowSize, 4);
	bool const loads = pcktStateUpdate(&pckt, data, own, both) && pcktStateUpdate(&pckt, data + own + 4, own, both + now + 4);
	if (loads) {
		memcpy(both + now + 4 + now, data + own + 4 + own, cable);
	}
	bool const done = loads && pcktLoadState(&pckt, both, now) && arqPairLoad(both + now, pair);
	free(both);
	return done;
}

bool retro_unserialize(const void* data, size_t size) {
	size_t const own = loaded ? pcktStateSizeOf(&pckt, data, size) : 0;
	if (own && arqPairRunning() && own != pcktStateSize(&pckt)) {
		return unserializeEarlierPair(data, size, own);
	}
	if (!own || size < own + arqPairStateSize()) {
		return false;
	}
	return pcktLoadState(&pckt, data, own) && (!arqPairRunning() || arqPairLoad((const uint8_t*) data + own, size - own));
}

// The save (the cartridge's SRAM or EEPROM), its clock, and the console's RAM
static void* memory(unsigned id, size_t* size) {
	*size = 0;
	if (!loaded) {
		return NULL;
	}
	switch (id) {
	case RETRO_MEMORY_SAVE_RAM:
		if (sharedPath[0]) {
			*size = 0; // kept in the shared file instead
			return NULL;
		}
		return pcktMemory(&pckt, PCKT_MEMORY_SAVE, size);
	case RETRO_MEMORY_RTC: return pcktMemory(&pckt, PCKT_MEMORY_CLOCK, size);
	case RETRO_MEMORY_SYSTEM_RAM: return pcktMemory(&pckt, PCKT_MEMORY_RAM, size);
	default: return NULL;
	}
}

void* retro_get_memory_data(unsigned id) {
	size_t size;
	return memory(id, &size);
}

size_t retro_get_memory_size(unsigned id) {
	size_t size;
	memory(id, &size);
	return size;
}
