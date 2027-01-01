/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#ifndef ARQPCKT_NGP_JIT_H
#define ARQPCKT_NGP_JIT_H

#include "ngp.h"

// The recompiler: the TLCS-900/H's code compiled to the host's, laid out as arqGBA's recompiler and
// arqGB's (Arqulators gb/jit*) are. NGP_JIT_BACKEND says whether this host has a backend; without one
// blocks.c runs the same blocks as prepared operations (NGP_BLOCKS), and where the compiler can't build
// that, nojit.c stands in and the interpreter runs.
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if defined(__aarch64__) && (defined(__linux__) || (defined(__APPLE__) && TARGET_OS_OSX))
#define NGP_JIT_BACKEND 1
#else
#define NGP_JIT_BACKEND 0
#endif
#if defined(__GNUC__)
#define NGP_BLOCKS 1
#else
#define NGP_BLOCKS 0
#endif

// Whether the recompiler runs the CPU from the next ngpJitInit (the frontend's CPU Emulation; on unless
// told otherwise). ARQ_PCKT_JIT, when set, decides instead (0: the interpreter, 1: the recompiler, 2: the
// blocks of prepared operations).
void ngpJitWanted(bool on);
// Sets the recompiler up (false where there is none, or it couldn't be), and puts it away
bool ngpJitInit(void);
void ngpJitDeinit(void);
// Whether compiled code runs the CPU (ngpRunFrame)
bool ngpJitActive(void);
// The CPU's turns up to the frame's end, with compiled code in the interpreter's place
void ngpJitRunLoop(void);
// Everything compiled thrown away: the code may have changed under it (a state loaded, the BIOS patched)
void ngpJitFlush(void);

#endif
