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

#endif
