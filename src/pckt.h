/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// arqPCKT's machines: the small handhelds, one at a time, picked by the game's file. Each system is
// ported to C from ares (the WonderSwans and Neo Geo Pockets) or written from its documents (the rest);
// until its port lands, a system loads its game and BIOS and shows a black screen.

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
	struct PcktBios bios[2]; // the BIOS files it needs (size 0: none)
};

const struct PcktSystemInfo* pcktSystemInfo(enum PcktSystem system);
// The system a file with this extension (no dot, any case) is for; PCKT_SYSTEMS for none.
enum PcktSystem pcktSystemFor(const char* extension);

#define PCKT_MAX_WIDTH 224
#define PCKT_MAX_HEIGHT 160
#define PCKT_SOUND_RATE 48000
#define PCKT_SOUND_FRAMES 1024 // the most one frame makes (48000 / 59.7 is 804)

struct Pckt {
	enum PcktSystem system;
	uint8_t* rom;
	size_t romSize;
	uint8_t* bios[2];
	size_t biosSize[2];
	// The last frame: width by height of the system's screen, 0RGB8888, a row each width pixels
	uint32_t picture[PCKT_MAX_WIDTH * PCKT_MAX_HEIGHT];
	// Its sound, 16-bit stereo at PCKT_SOUND_RATE
	int16_t sound[2 * PCKT_SOUND_FRAMES];
	size_t soundFrames;
	// Frames since power on, and the sound's fraction of a sample carried between frames
	uint64_t frame;
	double soundCarry;
};

// The game and the system's BIOS files (bios[i] NULL where the system needs none) are copied. False if
// any is missing or the wrong size.
bool pcktLoad(struct Pckt* p, enum PcktSystem system, const uint8_t* rom, size_t romSize,
	const uint8_t* const bios[2], const size_t biosSize[2]);
void pcktUnload(struct Pckt* p);
void pcktReset(struct Pckt* p);
void pcktRunFrame(struct Pckt* p);

size_t pcktStateSize(const struct Pckt* p);
void pcktSave(const struct Pckt* p, uint8_t* data);
// False, and nothing changed, if the state isn't one of this system's.
bool pcktLoadState(struct Pckt* p, const uint8_t* data, size_t size);
