/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Licensed under the GNU General Public License, version 2 or (at your option) any later version: see LICENSE. */
#include "jit.h"

// The recompiler's entry points on a host it has no backend for: the interpreter runs.
#if !NGP_JIT_BACKEND && !NGP_BLOCKS

void ngpJitWanted(bool on) {
	(void) on;
}

bool ngpJitInit(void) {
	return false;
}

void ngpJitDeinit(void) {
}

bool ngpJitActive(void) {
	return false;
}

void ngpJitRunLoop(void) {
	while (!ngp.runEnd) {
		ngpCpuRun();
	}
}

void ngpJitFlush(void) {
}

#endif
