/* Copyright (c) 2026 Magnominus
 * SPDX-License-Identifier: GPL-2.0-or-later */

// What arqPCKT adds to the shared app (app-hooks.h has what each hook is for).

#include "app-hooks.h"
#include "rc_consoles.h"

// The hook has the game's bytes only, so a WonderSwan's, a Neo Geo Pocket's and a Pokémon Mini's must
// be told apart by their headers. That comes with each system; until then no game is filed under a
// console, and achievements stay off in the app.
static uint32_t cheevosConsole(const uint8_t* data, size_t size) {
	(void) data;
	(void) size;
	return RC_CONSOLE_UNKNOWN;
}

const struct AppHooks appHooks = {
	.cheevosConsole = cheevosConsole,
};
