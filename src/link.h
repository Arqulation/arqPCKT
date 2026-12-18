/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PCKT_LINK_H
#define PCKT_LINK_H

#include "cable.h"

// What a console's link port is plugged into: another console's, by the cable Arqulators' common/cable.h
// has (the Pokémon mini's by infrared), or nothing (NULL). The frontend gives it (pcktSetLink). Ticks: a
// WonderSwan's 80 clocks (a bit at 38400 baud), a Neo Geo Pocket's or a Pokémon mini's CPU states. A
// byte's extra is the sender's bit rate setting.
extern const struct ArqCable* pcktLink;

#endif
