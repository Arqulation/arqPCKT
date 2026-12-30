/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQ_PCKT_LINKMODES_H
#define ARQ_PCKT_LINKMODES_H

#include "libretro.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "linkmode.h"
#include "pair.h"

// Link Mode (link.c): Together, a second console in a copy of this core with the cable between them, and
// Separate, the cable through RetroArch's netplay packets to another device's console. The rest is
// Arqulators' (libretro/linkmode.h and pair.h).

// Exact: the follower keeps just behind the leader, so what one sends comes in at the tick it should
void linkSeparate(retro_environment_t environment, bool on, bool exact, uint64_t lookahead, uint64_t interval);

// Each frame of a Neo Geo Pocket in Separate's Standard: a message as another player joins, as some of its
// games need quicker answers than Standard's
void linkSuggestExact(retro_environment_t environment);

bool togetherStart(retro_environment_t environment, const struct retro_game_info* game, const char* saveDir,
	uint64_t lookahead, char* error, size_t errorSize);
void togetherStop(void);

#endif
