/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef ARQPCKT_OPENBIOS_H
#define ARQPCKT_OPENBIOS_H

#include <stdint.h>

// arqPCKT's own open BIOSes, which run where the player has no BIOS file: built from bios/ by bios/build.py
extern const uint8_t openBiosPokemonMini[0x1000];
// (the Neo Geo Pocket's and the Neo Geo Pocket Color's: one for both)
extern const uint8_t openBiosNeoGeoPocket[0x10000];

// The WonderSwans' boot ROMs, which only play the opening: the core then starts the game as it does without one
extern const uint8_t openBiosWonderSwan[0x1000];
extern const uint8_t openBiosWonderSwanColor[0x2000];

// The byte in each image that skips its opening when set (Fast Boot): ngp-intro.s's INTRO_SKIP, 0xfffef0, and
// pokemini.s's
#define OPEN_BIOS_NGP_SKIP 0xfef0
#define OPEN_BIOS_PM_SKIP 0x0ffe

#endif
