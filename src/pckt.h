/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// arqPCKT's machines: the small handhelds, one at a time, picked by the game's file. Each system is
// ported to C from ares (the WonderSwans and Neo Geo Pockets), written from its documents (the Pokemon
// mini) or from MAME's behaviour where none are to be found (the Game Master and Game.com). The
// WonderSwans' port is src/ws, the Neo Geo Pockets' src/ngp, the Pokemon mini src/pokemini, the Game
// Master src/gmaster and the Game.com src/gamecom.

enum PcktSystem {
	PCKT_WONDERSWAN,
	PCKT_WONDERSWAN_COLOR, // and the SwanCrystal, which runs the same games
	PCKT_POCKET_CHALLENGE_V2,
	PCKT_NEOGEO_POCKET,
	PCKT_NEOGEO_POCKET_COLOR,
	PCKT_POKEMON_MINI,
	PCKT_GAME_MASTER,
	PCKT_GAMECOM,
	PCKT_SYSTEMS
};

// A BIOS file a system needs: how big it is and its CRC-32, which find it under any name (MAME's,
// TOSEC's), loose in the system folder or in a .zip there; and the names it's looked for by first.
struct PcktBios {
	const char* what;   // for messages
	const char* loose;  // its name loose in the system folder
	const char* zip;    // MAME's set that holds it
	uint32_t size, crc;
};

struct PcktSystemInfo {
	const char* name;       // the system, as a message names it
	const char* extensions; // its games' extensions, |-separated
	unsigned width, height; // its screen
	double fps;
	unsigned soundRate;     // its sound's samples a second
	struct PcktBios bios[2]; // the BIOS files it needs (size 0: none)
};

const struct PcktSystemInfo* pcktSystemInfo(enum PcktSystem system);
// The system a file with this extension (no dot, any case) is for; PCKT_SYSTEMS for none.
enum PcktSystem pcktSystemFor(const char* extension);
// What a game is for when it says so itself: a Neo Geo Pocket cartridge's header names the console,
// whatever its file is called (colour games are often .ngp)
enum PcktSystem pcktSystemForGame(enum PcktSystem system, const uint8_t* rom, size_t size);

#define PCKT_MAX_WIDTH 224
#define PCKT_MAX_HEIGHT 160
#define PCKT_SOUND_FRAMES 2048 // the most one frame makes (48000 / 59.7 is 804; a WonderSwan's, 1000; a Neo
                               // Geo Pocket's, 1030 with its longest frame)

// The buttons, as bits of Pckt.buttons. The WonderSwan's: the pad on the left X1-X4 (up, right, down,
// left as a horizontal game holds it), the one above it Y1-Y4, A, B, Start and the sound button; when a
// game turns the screen upright, the console reads the Y pad as X and the X as Y (ares's keypad), so the
// X pad still steers. The Pocket Challenge V2's and the Neo Geo Pockets' are their own.
enum {
	PCKT_WS_Y1 = 1 << 0, PCKT_WS_Y2 = 1 << 1, PCKT_WS_Y3 = 1 << 2, PCKT_WS_Y4 = 1 << 3,
	PCKT_WS_X1 = 1 << 4, PCKT_WS_X2 = 1 << 5, PCKT_WS_X3 = 1 << 6, PCKT_WS_X4 = 1 << 7,
	PCKT_WS_B = 1 << 8, PCKT_WS_A = 1 << 9, PCKT_WS_START = 1 << 10, PCKT_WS_VOLUME = 1 << 11,
	PCKT_PC2_UP = 1 << 0, PCKT_PC2_DOWN = 1 << 1, PCKT_PC2_LEFT = 1 << 2, PCKT_PC2_RIGHT = 1 << 3,
	PCKT_PC2_PASS = 1 << 4, PCKT_PC2_CIRCLE = 1 << 5, PCKT_PC2_CLEAR = 1 << 6, PCKT_PC2_VIEW = 1 << 7,
	PCKT_PC2_ESCAPE = 1 << 8,
	PCKT_NGP_UP = 1 << 0, PCKT_NGP_DOWN = 1 << 1, PCKT_NGP_LEFT = 1 << 2, PCKT_NGP_RIGHT = 1 << 3,
	PCKT_NGP_A = 1 << 4, PCKT_NGP_B = 1 << 5, PCKT_NGP_OPTION = 1 << 6, PCKT_NGP_POWER = 1 << 7,
	PCKT_PM_A = 1 << 0, PCKT_PM_B = 1 << 1, PCKT_PM_C = 1 << 2, PCKT_PM_UP = 1 << 3,
	PCKT_PM_DOWN = 1 << 4, PCKT_PM_LEFT = 1 << 5, PCKT_PM_RIGHT = 1 << 6, PCKT_PM_POWER = 1 << 7,
	PCKT_PM_SHAKE = 1 << 8, // the shock sensor: the console shaken
	PCKT_GM_RIGHT = 1 << 0, PCKT_GM_LEFT = 1 << 1, PCKT_GM_DOWN = 1 << 2, PCKT_GM_UP = 1 << 3,
	PCKT_GM_B = 1 << 4, PCKT_GM_A = 1 << 5, PCKT_GM_SELECT = 1 << 6, PCKT_GM_START = 1 << 7,
	PCKT_GC_UP = 1 << 0, PCKT_GC_DOWN = 1 << 1, PCKT_GC_LEFT = 1 << 2, PCKT_GC_RIGHT = 1 << 3,
	PCKT_GC_MENU = 1 << 4, PCKT_GC_PAUSE = 1 << 5, PCKT_GC_SOUND = 1 << 6, PCKT_GC_A = 1 << 7,
	PCKT_GC_B = 1 << 8, PCKT_GC_C = 1 << 9, PCKT_GC_D = 1 << 10, PCKT_GC_POWER = 1 << 11,
	PCKT_GC_STYLUS = 1 << 12, // the Game.com's touch screen pressed at Pckt.stylusX, stylusY
};

// The palettes for black-and-white screens: greys, then tinted as some players like them
enum PcktPalette { PCKT_PALETTE_GREY, PCKT_PALETTE_GREEN, PCKT_PALETTE_BLUE, PCKT_PALETTE_AMBER, PCKT_PALETTE_INVERTED,
	PCKT_PALETTES };

// The memories a frontend keeps or looks into
enum PcktMemory {
	PCKT_MEMORY_SAVE,  // the cartridge's battery-backed SRAM or its EEPROM (a Neo Geo Pocket's: pcktSaveFile;
	                   // a Pokemon mini's: the console's 8 KiB EEPROM, kept for each game)
	PCKT_MEMORY_CLOCK, // the cartridge clock's registers and the time they were saved (pcktSetTime)
	PCKT_MEMORY_RAM,   // the console's RAM (a Pokemon mini's: 4 KiB, then its registers, 8 KiB in all, as other
	                   // emulators give it)
};

struct Pckt {
	enum PcktSystem system;
	uint8_t* rom;
	size_t romSize;
	uint8_t* bios[2];
	size_t biosSize[2];
	bool openBios; // it runs arqPCKT's open BIOS, given no BIOS file
	// The buttons held, for the next frame (the bits above), and where the stylus touches (a Game.com's
	// screen, in its pixels)
	uint16_t buttons;
	uint16_t stylusX, stylusY;
	// The last frame: width by height of the system's screen, 0RGB8888, a row each width pixels. A frame
	// that ended early (a WonderSwan Color's game turning it off) leaves the last one.
	uint32_t picture[PCKT_MAX_WIDTH * PCKT_MAX_HEIGHT];
	// Its sound, 16-bit stereo at the system's soundRate
	int16_t sound[2 * PCKT_SOUND_FRAMES];
	size_t soundFrames;
	// How the picture is shown: 0, or 90 turned a quarter left (a WonderSwan game played upright)
	unsigned rotation;
	// The rumble motor ran during the last frame (a Pokemon mini's)
	bool rumble;
	// Each frame shown as drawn, without the LCD's slow response that blends each frame into the last and
	// turns flickering pixels grey; the frontend's choice
	bool rawFrames;
	// The colours a black-and-white screen is shown in (all but the colour consoles');
	// the frontend's choice
	enum PcktPalette palette;
	// The last frame as drawn, which the LCD's slow response blends the next into (in a state, so run-ahead
	// and states show what a plain run does)
	uint32_t lastFrame[PCKT_MAX_WIDTH * PCKT_MAX_HEIGHT];
	// Frames since power on, and the sound's fraction of a sample carried between frames
	uint64_t frame;
	double soundCarry;
	// The time (seconds since 1970) for a cartridge's clock: the frontend's, given each frame
	int64_t now;
	bool clockCaughtUp;
};

// Whether a system's CPU has a recompiler on this host (the Neo Geo Pockets' on 64-bit ARM), and whether it
// runs the CPU from the next pcktLoad (else the interpreter does, with the same timing and results)
bool pcktHasRecompiler(enum PcktSystem system);
// Whether the game loaded shows on a black-and-white screen (which p->palette colours)
bool pcktMonochrome(const struct Pckt* p);
void pcktSetRecompiler(bool on);
// The openings the open BIOSes play (and, for a WonderSwan without its boot ROM, a boot ROM of arqPCKT's own that
// does only that): whether a system has one, and Fast Boot, no opening from the next pcktLoad
bool pcktHasOpening(enum PcktSystem system);
void pcktSetFastBoot(bool on);

// Which WonderSwan the WonderSwans' games run on, from the next pcktLoad: each on its own (a WonderSwan game
// on a WonderSwan, a Color game on a Color), every one on a WonderSwan Color, or every one on a SwanCrystal
enum PcktSwan { PCKT_SWAN_OWN, PCKT_SWAN_COLOR, PCKT_SWAN_CRYSTAL };
void pcktSetSwan(enum PcktSwan swan);
// The boot ROM, optional, that the next pcktLoad of a system's game would run first (its logo and its
// settings menu), NULL for a system without one: MAME's for the WonderSwan and Color, and the SwanCrystal's
// by its name alone (crc 0), no dump's CRC being published. pcktSetBootRom hands it to the next pcktLoad
// (copied there; NULL for none).
const struct PcktBios* pcktBootRom(enum PcktSystem system);
void pcktSetBootRom(const uint8_t* data, size_t size);

// arqPCKT's own open BIOS for a system, or NULL where there's none
const uint8_t* pcktOpenBios(enum PcktSystem system);

// The game and the system's BIOS files (bios[i] NULL where the system needs none, or for the open BIOS
// where there's one) are copied. False if any is missing or the wrong size.
bool pcktLoad(struct Pckt* p, enum PcktSystem system, const uint8_t* rom, size_t romSize,
	const uint8_t* const bios[2], const size_t biosSize[2]);
void pcktUnload(struct Pckt* p);
void pcktReset(struct Pckt* p);
void pcktRunFrame(struct Pckt* p);
// The wall clock's time, which a cartridge clock runs on from when its memory was last saved: the
// first frame catches it up, and each frame records the time in its memory
void pcktSetTime(struct Pckt* p, int64_t now);
// One of the memories above, or NULL (and size 0) where the game has none
void* pcktMemory(struct Pckt* p, enum PcktMemory which, size_t* size);
// A Neo Geo Pocket's sound CPU's RAM, which the main CPU sees at 0x7000, after the work RAM; NULL on
// the other systems
uint8_t* pcktSoundRam(struct Pckt* p, size_t* size);

// A save the frontend keeps in a file of its own, of any length, rather than as a memory: a Neo Geo
// Pocket's flash as it differs from the game, in NeoPop's flash file (RACE's .ngf, Mednafen's .flash).
// NULL for a system without one. pcktSaveFileWrite gives the file's length, and writes it when room holds
// it; pcktSaveFileRead puts a file back before the first frame (false, and nothing changed, for a spoilt
// one); pcktSaveFileChanges counts the game's writes, so a frontend can tell when to write the file.
const char* pcktSaveFileExtension(const struct Pckt* p);
size_t pcktSaveFileWrite(const struct Pckt* p, uint8_t* data, size_t room);
bool pcktSaveFileRead(struct Pckt* p, const uint8_t* data, size_t size);
uint32_t pcktSaveFileChanges(const struct Pckt* p);

// The console's own memory, which its battery keeps from game to game (a Neo Geo Pocket's RAM and clock, a
// Pokemon mini's second counter):
// a file for each system, by the name pcktConsoleName gives, NULL (and size 0) for a system without one.
const char* pcktConsoleName(const struct Pckt* p);
size_t pcktConsoleSize(const struct Pckt* p);
// As it is now, at the time pcktSetTime gave
void pcktConsoleSave(const struct Pckt* p, uint8_t* data);
// Put back, and the console started again as one switched back on, its clock run on to now. False, and
// nothing changed, for a spoilt file or another system's.
bool pcktConsoleLoad(struct Pckt* p, const uint8_t* data, size_t size, int64_t now);
// The console as one whose battery ran out, started again
void pcktConsoleClear(struct Pckt* p);

// The link port (src/link.h): what it's plugged into, NULL for nothing, for every console run from now on
// (a Pocket Challenge V2 has none). pcktHasLink: whether the system's port is modelled.
struct ArqCable;
void pcktSetLink(const struct ArqCable* link);
bool pcktHasLink(enum PcktSystem system);
// The least time, in the system's link ticks, from a console sending to the other having it
uint64_t pcktLinkLookahead(enum PcktSystem system);
// The ticks of the intervals the two consoles keep in step by with Separate's Exact timing, or 0 for a
// system where one leads and the other follows (Arqulators' docs/LINK.md)
uint64_t pcktLinkInterval(enum PcktSystem system);

size_t pcktStateSize(const struct Pckt* p);
// The size of the state in data (an earlier version's isn't this one's), or 0 if this version loads no
// such state
size_t pcktStateSizeOf(const struct Pckt* p, const uint8_t* data, size_t size);
// A state of an earlier version as pcktSave would write it, to (pcktStateSize bytes). False if this version
// loads no such state
bool pcktStateUpdate(const struct Pckt* p, const uint8_t* data, size_t size, uint8_t* to);
// False when the machine can't be held in a state (a Neo Geo Pocket game that wrote more of its flash
// than a state has room for)
bool pcktSave(const struct Pckt* p, uint8_t* data);
// False, and nothing changed, if the state isn't one of this system's.
bool pcktLoadState(struct Pckt* p, const uint8_t* data, size_t size);
