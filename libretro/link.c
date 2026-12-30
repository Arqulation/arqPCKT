/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "linkmodes.h"

#include <stdio.h>
#include <string.h>

#include "../src/link.h"
#include "linksession.h"
#include "pair.h"
#include "pckt.h"

// Link Mode, from Arqulators' shared cable and second console (its docs/LINK.md), the two ways arqGBA's
// has. Together: both consoles on every device, the second another copy of this core linked into the
// library, each running its frame on a thread of its own, the cable between them exact and the same every
// time. Separate: one console on each device, the cable through RetroArch's netplay packets.

// Called in the second copy by the first, and in the first by itself: its end of a Together cable
RETRO_API void retro_arq_pckt_together(struct ArqCableShared* shared, unsigned side) {
	pcktSetLink(arqCableTogether(shared, side));
}

void linkSeparate(retro_environment_t environment, bool on, bool exact, uint64_t lookahead, uint64_t interval) {
	static bool separate;
	arqCableSeparateInterval(interval);
	const struct ArqCable* const cable = arqCableSeparate(environment, on, exact, lookahead, "arqPCKT link 5", "Link cable");
	if (on && !separate) {
		arqCableTogether(NULL, 0);
		pcktSetLink(cable);
	} else if (!on && separate) {
		pcktSetLink(NULL);
	}
	separate = on;
}

void linkSuggestExact(retro_environment_t environment) {
	static bool joined;
	bool const now = arqLinkSessionOnCable();
	if (now && !joined) {
		struct retro_message message = { "arqPCKT: if the game doesn't connect, both players can set Separate Timing to Exact and restart", 480 };
		environment(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
	}
	joined = now;
}

#if defined(ARQ_PCKT_PAIR)
ARQ_PAIR_CORE(arq_pckt_together);

// The second console's link is the first's (retro_arq_pckt_together); its EEPROM is its own and it
// doesn't rumble
static const char* pairOption(const char* key) {
	return !strcmp(key, "arq_pckt_link_mode") ? "off" : !strcmp(key, "arq_pckt_eeprom") ? "per_game" :
		!strcmp(key, "arq_pckt_rumble") ? "disabled" : NULL;
}

bool togetherStart(retro_environment_t environment, const struct retro_game_info* game, const char* saveDir,
	uint64_t lookahead, char* error, size_t errorSize) {
	struct ArqPairSetup const setup = { environment, saveDir, lookahead, PCKT_SOUND_FRAMES, pairOption, NULL };
	if (!arqPairStart(&arqPairCore, &setup, game, error, errorSize)) {
		return false;
	}
	retro_arq_pckt_together(arqPairCable(), 0);
	return true;
}

void togetherStop(void) {
	bool const running = arqPairRunning();
	arqPairStop();
	if (running) {
		retro_arq_pckt_together(NULL, 0);
	}
}
#else
bool togetherStart(retro_environment_t environment, const struct retro_game_info* game, const char* saveDir,
	uint64_t lookahead, char* error, size_t errorSize) {
	(void) environment;
	(void) game;
	(void) saveDir;
	(void) lookahead;
	snprintf(error, errorSize, "this build has no second console");
	return false;
}

void togetherStop(void) {
}
#endif
