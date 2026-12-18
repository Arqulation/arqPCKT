/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQ_PCKT_LINKMODES_H
#define ARQ_PCKT_LINKMODES_H

#include "libretro.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Link Mode (link.c): Together, a second console in a copy of this core with the cable between them, and
// Separate, the cable through RetroArch's netplay packets to another device's console.

// Each frame of both consoles' libretro runs is between these (the second copy calls them too)
void linkFrameBegin(void);
void linkFrameEnd(void);

// Exact: the follower keeps just behind the leader, so what one sends comes in at the tick it should
void linkSeparate(retro_environment_t environment, bool on, bool exact, uint64_t lookahead);

bool togetherStart(retro_environment_t environment, const struct retro_game_info* game, const char* saveDir,
	uint64_t lookahead, char* error, size_t errorSize);
void togetherStop(void);
bool togetherRunning(void);
// The second console's frame runs between these, at the same time as the first's, on player 2's buttons
// (RetroArch's joypad ids)
void togetherFrameStart(const int16_t buttons[16]);
void togetherFrameEnd(void);
const uint32_t* togetherPicture(unsigned* w, unsigned* h);
const int16_t* togetherSound(size_t* frames);
void togetherReset(void);
size_t togetherStateSize(void);
bool togetherSave(uint8_t* data);
bool togetherLoad(const uint8_t* data, size_t size);

#endif
