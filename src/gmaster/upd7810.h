/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQPCKT_UPD7810_H
#define ARQPCKT_UPD7810_H

#include <stdint.h>

// NEC's uPD78C11 (the CMOS uPD7811: a uPD7810 with 4 KiB of ROM): its registers, its 256 bytes of RAM at
// 0xFF00, and the peripherals a game can reach: the ports, the two 8-bit timers and their flip-flop (TO), the
// 16-bit timer/event counter, the A/D converter's timing and the interrupt controller. The serial port isn't
// here (the Game Master has nothing on it). Timed in states: three clocks of the crystal each.
struct Upd7810 {
	uint64_t states;     // since power on
	uint16_t pc, sp;
	uint16_t ea, va, bc, de, hl;      // V is va's high byte, A its low
	uint16_t ea2, va2, bc2, de2, hl2; // the alternate set
	uint8_t psw, iff, iffPending, halt;
	uint8_t cnt0, cnt1, tm0, tm1;
	uint16_t ecnt, ecpt, etm0, etm1;
	uint8_t ma, mb, mcc, mc, mm, mf, mt, tmm, etmm, eom, sml, smh, panm, anm, mkl, mkh, zcm;
	uint8_t paOut, pbOut, pcOut, pdOut, pfOut;
	uint8_t cr[4], txb, rxb;
	uint8_t to, ci, lv0, lv1, co0, co1, nmi, int1, int2;
	uint8_t tmpcr, shdone, adout, adin, adrange, spare;
	uint16_t irr, itf;
	int32_t ovc0, ovc1, ovce, ovcf, adcnt, adtot;
	uint8_t ram[256];
};

#endif
