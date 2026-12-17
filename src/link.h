/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PCKT_LINK_H
#define PCKT_LINK_H

#include <stdbool.h>
#include <stdint.h>

// What a console's link port is plugged into: another console's (the link cable), or nothing (NULL). The
// frontend gives it (pcktSetLink). Times are the console's link ticks since it started, which both
// consoles count alike: a WonderSwan's 80 clocks (a bit at 38400 baud), a Neo Geo Pocket's CPU states.
//
// What a console puts on the link reaches the other at a tick it names (when the last bit is in), never
// sooner than the lookahead after it was sent; so a console can run on alone as long as the other has
// got far enough that nothing more can reach it before then.
enum PcktLinkKind {
	PCKT_LINK_BYTE,  // a byte that came in whole on the other's receive line
	PCKT_LINK_LINE,  // a handshake line's new level (value 0 or 1)
};

struct PcktLinkEvent {
	uint64_t arrive;
	uint8_t kind, value, speed; // speed: the sender's bit rate setting, for a byte
};

struct PcktLink {
	void* context;
	// The other console's ticks that a byte or level takes at the least, from being sent to arriving
	uint64_t (*lookahead)(void* context);
	// Something this console put on the link at a tick, arriving at the other's event.arrive
	void (*send)(void* context, uint64_t tick, const struct PcktLinkEvent* event);
	// The next thing that arrived by the tick, if any, in order. Listening, it waits until the other has
	// got far enough to know; not listening (the port off), it gives only what's already come, which
	// the console drops.
	bool (*receive)(void* context, uint64_t tick, bool listening, struct PcktLinkEvent* event);
	// How far this console has got, given now and then (each tick it counts)
	void (*progress)(void* context, uint64_t tick);
};

extern const struct PcktLink* pcktLink;

#endif
