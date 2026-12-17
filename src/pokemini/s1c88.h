/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQPCKT_S1C88_H
#define ARQPCKT_S1C88_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;

// The Epson S1C88 core CPU, the Pokemon mini's, as Epson's "S1C88 Core CPU Manual" (MF658-05a) describes it:
// MODEL3 in maximum mode, so 24-bit addresses, the code banks CB and NB, the expand pages EP, XP and YP, and
// MLT and DIV. Its instructions are in s1c88.inc, which a machine includes after defining its bus and clock
// (s1c88.inc lists what), so the compiler inlines the bus into the CPU. The peripherals around the core
// (the interrupt controller that supplies IRQ vectors, the stack page on SPP0-SPP7, the F0-F3 inputs) are
// the machine's.

// SC, the system condition flags.
enum {
	S1C88_Z = 0x01,  // zero
	S1C88_C = 0x02,  // carry
	S1C88_V = 0x04,  // overflow
	S1C88_N = 0x08,  // negative
	S1C88_D = 0x10,  // decimal: 8-bit ADD, ADC, SUB, SBC and NEG work in BCD
	S1C88_U = 0x20,  // unpack: the same five work on the low four bits only
	S1C88_I0 = 0x40, // I1 and I0: the interrupt priority level; IRQs at or below it are masked
	S1C88_I1 = 0x80,
};

// The 16-bit registers in rp[], by number, as the instructions number them.
enum { S1C88_BA = 0, S1C88_HL = 1, S1C88_IX = 2, S1C88_IY = 3 };

struct S1c88 {
	u16 rp[4];    // BA HL IX IY; B is BA's high byte and A its low one, H and L likewise
	u16 sp;       // the stack pointer; its page comes from outside the core (SPP0-SPP7)
	u16 pc;       // the logical program counter: 0000-7FFF is bank 0, 8000-FFFF the bank in CB
	u8 br;        // the base register: the high byte of [BR:ll] addresses
	u8 sc;        // the system condition flags (S1C88_Z and the rest)
	u8 nb;        // the new code bank: loaded into CB when a branch is taken
	u8 cb;        // the code bank mapped at 8000-FFFF
	u8 ep;        // the expand page for [HL], [BR:ll] and [hhll]
	u8 xp;        // the expand page for [IX]
	u8 yp;        // the expand page for [IY]
	u8 halt;      // 0 running, 1 in the HALT status, 2 in the SLEEP status
	u8 irq;       // the maskable request the machine holds up: its level, 1-3 (IRQ1-IRQ3), or 0 for none
	u8 irqVector; // the vector address its peripheral gives (06-FE): the vector is at 0000xx and 0000xx+1
	u8 nmi;       // 1 while an NMI's falling edge has not been taken
	u8 shadow;    // 1 when the last instruction wrote NB or SC: no exception is taken before the next one
};
_Static_assert(sizeof(struct S1c88) == 24, "struct S1c88 has no padding");

#endif
