/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The Epson S1C88's instructions, written from Epson's "S1C88 Core CPU Manual" (MF658-05a), for the machine that
// includes this after s1c88.h. The core is MODEL3 in maximum mode, as the Pokemon mini has it. Before it, the
// includer defines:
//   s1c88                           its struct S1c88 (an lvalue)
//   S1C88_STEP(cycles)              the clock moved on by that many bus cycles (a bus cycle is four states,
//                                   two CLK periods) and the other parts caught up
//   S1C88_READ(address)             the byte at a 24-bit address
//   S1C88_WRITE(address, data)      a byte written to one
// and may define:
//   S1C88_SPP()                     the stack page the peripheral circuit puts on SPP0-SPP7 (0 if not defined)
//   S1C88_CC()                      the customize condition flags F0-F3 on the core's F0-F3 inputs, in bits
//                                   0-3 (0 if not defined)
//   S1C88_ACKNOWLEDGE(level, vector) the core accepting an exception (its IACK): level 4 for an NMI, 1-3 for
//                                   an IRQ, 0 for the zero division, with the vector address it is about to
//                                   read; an IRQ's peripheral may change s1c88.irqVector here, as the core
//                                   reads it after this (INT [kk] gives no IACK)
// and gets:
//   s1c88Power()                    the reset: the registers the manual sets, PC from the vector at 000000
//   s1c88Instruction()              one instruction, or one exception taken before it, or one bus cycle in
//                                   HALT or SLEEP; it calls S1C88_STEP with the bus cycles used
//   s1c88Irq(level, vector)         the highest IRQ the machine holds up (1-3, or 0 for none) and its vector
//                                   address; call it whenever the interrupt controller's output changes. The
//                                   request is a level: taking it does not clear it.
//   s1c88Nmi()                      a falling edge on NMI; it is taken once
//   s1c88Loaded()                   to call after a save state is put back into s1c88
// The macros expand inside this file's functions, whose parameters and locals have names of their own: name
// the machine's variables otherwise (address, data and cycles are taken), or call a function.
//
// Clocks: each instruction calls S1C88_STEP once, after its work, with the bus cycles the manual's instruction
// list gives for maximum mode. The core does not split an instruction into its bus cycles, and it does not
// model the fetch of the next op-code overlapping an instruction's last cycle: the manual's counts already
// include that fetch, so the sum is right.

#ifndef S1C88_SPP
#define S1C88_SPP() 0
#endif
#ifndef S1C88_CC
#define S1C88_CC() 0
#endif
#ifndef S1C88_ACKNOWLEDGE
#define S1C88_ACKNOWLEDGE(level, vector) ((void) 0)
#endif
#define S1C88_INLINE_ static inline __attribute__((always_inline))

// The bus cycles of each instruction in maximum mode, from the manual's instruction list (section 4.3.3): the
// first op-code's table, then the tables after CE and after CF. A conditional call (CARS, CARL) is listed with
// its count when taken; it steps its own count when not. An undefined code is 1: see s1c88Undefined_.
static const u8 s1c88Clocks_[3][256] = {
	{ // first byte
		 2,  2,  2,  2,  3,  4,  2,  2,  2,  2,  2,  2,  3,  4,  2,  2, // 00
		 2,  2,  2,  2,  3,  4,  2,  2,  2,  2,  2,  2,  3,  4,  2,  2, // 10
		 2,  2,  2,  2,  3,  4,  2,  2,  2,  2,  2,  2,  3,  4,  2,  2, // 20
		 2,  2,  2,  2,  3,  4,  2,  2,  2,  2,  2,  2,  3,  4,  2,  2, // 30
		 1,  1,  1,  1,  3,  2,  2,  2,  1,  1,  1,  1,  3,  2,  2,  2, // 40
		 1,  1,  1,  1,  3,  2,  2,  2,  1,  1,  1,  1,  3,  2,  2,  2, // 50
		 2,  2,  2,  2,  4,  3,  3,  3,  2,  2,  2,  2,  4,  3,  3,  3, // 60
		 2,  2,  2,  2,  4,  3,  3,  3,  3,  3,  3,  3,  1,  4,  4,  4, // 70
		 2,  2,  2,  2,  2,  4,  3,  2,  2,  2,  2,  2,  2,  4,  3,  2, // 80
		 2,  2,  2,  2,  2,  3,  2,  2,  2,  2,  2,  2,  3,  3,  3,  3, // 90
		 4,  4,  4,  4,  3,  3,  4,  3,  3,  3,  3,  3,  2,  2,  3,  2, // A0
		 2,  2,  2,  2,  2,  3,  3,  3,  5,  5,  5,  5,  5,  5,  5,  5, // B0
		 3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  2,  3,  0,  0, // C0
		 3,  3,  3,  3,  3,  3,  3,  3,  5,  5,  5,  4,  4,  4,  2,  2, // D0
		 5,  5,  5,  5,  2,  2,  2,  2,  6,  6,  6,  6,  3,  3,  3,  3, // E0
		 5,  2,  6,  3,  2,  4,  2,  3,  4,  5,  6,  8,  8,  4,  1,  2, // F0
	},
	{ // CE xx
		 4,  4,  4,  4,  4,  5,  5,  5,  4,  4,  4,  4,  4,  5,  5,  5, // 00
		 4,  4,  4,  4,  4,  5,  5,  5,  4,  4,  4,  4,  4,  5,  5,  5, // 10
		 4,  4,  4,  4,  4,  5,  5,  5,  4,  4,  4,  4,  4,  5,  5,  5, // 20
		 4,  4,  4,  4,  3,  4,  4,  4,  4,  4,  4,  4,  4,  5,  5,  5, // 30
		 4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4, // 40
		 4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4, // 50
		 5,  5,  5,  5,  1,  1,  1,  1,  5,  5,  5,  5,  1,  1,  1,  1, // 60
		 1,  1,  1,  1,  1,  1,  1,  1,  5,  5,  5,  5,  1,  1,  1,  1, // 70
		 3,  3,  5,  4,  3,  3,  5,  4,  3,  3,  5,  4,  3,  3,  5,  4, // 80
		 3,  3,  5,  4,  3,  3,  5,  4,  3,  3,  5,  4,  3,  3,  5,  4, // 90
		 3,  3,  5,  4,  3,  3,  5,  4,  3,  1,  1,  1,  1,  1,  3,  3, // A0
		 3,  3,  3,  1,  3,  3,  3,  1,  3,  3,  3,  1,  3,  3,  3,  3, // B0
		 2,  2,  2,  3,  4,  3,  3,  3,  2,  2,  2,  2,  3,  2,  2,  2, // C0
		 5,  5,  5,  5,  5,  5,  5,  5, 12, 13,  1,  1,  1,  1,  1,  1, // D0
		 3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3, // E0
		 6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6, // F0
	},
	{ // CF xx
		 4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4, // 00
		 1,  1,  1,  1,  1,  1,  1,  1,  4,  4,  4,  4,  1,  1,  1,  1, // 10
		 4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4, // 20
		 1,  1,  1,  1,  1,  1,  1,  1,  4,  4,  4,  4,  1,  1,  1,  1, // 30
		 4,  4,  4,  4,  4,  4,  1,  1,  4,  4,  4,  4,  4,  4,  1,  1, // 40
		 1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  4,  4,  1,  1, // 50
		 4,  4,  4,  4,  1,  1,  1,  1,  4,  1,  4,  1,  4,  1,  4,  1, // 60
		 6,  6,  6,  6,  6,  6,  6,  6,  6,  1,  1,  1,  6,  1,  1,  1, // 70
		 1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1, // 80
		 1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1, // 90
		 1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1, // A0
		 3,  3,  3,  3,  3,  3,  3,  3, 12, 15,  1,  1, 11, 14,  1,  1, // B0
		 5,  5,  5,  5,  5,  5,  5,  5,  1,  1,  1,  1,  1,  1,  1,  1, // C0
		 5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5, // D0
		 2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2, // E0
		 2,  2,  2,  2,  2,  2,  1,  1,  2,  2,  2,  1,  1,  1,  2,  1, // F0
	},
};

// An exception's processing (section 3.5.4): from the end of the instruction before it to the fetch of its
// routine's first op-code, eight bus cycles for zero division, NMI and IRQ1-IRQ3 in maximum mode (a dummy cycle
// or the vector address read, four pushes, two vector reads, the fetch). The reset's sequence is two dummy
// cycles, the two vector reads and the fetch.
enum { S1C88_EXCEPTION_CYCLES_ = 8, S1C88_RESET_CYCLES_ = 5 };

// ---- Registers. A, B, L and H by the number the instructions give them (0-3).

static inline u8 s1c88R_(unsigned n) {
	u16 const pair = s1c88.rp[n >> 1 & 1];
	return (u8) (n & 1 ? pair >> 8 : pair);
}

static inline void s1c88SetR_(unsigned n, u8 data) {
	u16* const pair = &s1c88.rp[n >> 1 & 1];
	*pair = n & 1 ? (u16) ((*pair & 0x00ff) | data << 8) : (u16) ((*pair & 0xff00) | data);
}

#define S1C88_A_() s1c88R_(0)
#define S1C88_B_() s1c88R_(1)
#define S1C88_L_() s1c88R_(2)
#define S1C88_H_() s1c88R_(3)

// N, V, C and Z set together, the rest of SC kept.
static inline void s1c88Flags_(unsigned n, unsigned v, unsigned c, unsigned z) {
	s1c88.sc = (u8) ((s1c88.sc & ~(S1C88_N | S1C88_V | S1C88_C | S1C88_Z)) | (n ? S1C88_N : 0) |
	                 (v ? S1C88_V : 0) | (c ? S1C88_C : 0) | (z ? S1C88_Z : 0));
}

// Only N and Z (logic operations), or only Z (INC and DEC).
static inline void s1c88FlagsNZ_(unsigned n, unsigned z) {
	s1c88.sc = (u8) ((s1c88.sc & ~(S1C88_N | S1C88_Z)) | (n ? S1C88_N : 0) | (z ? S1C88_Z : 0));
}

static inline void s1c88FlagZ_(unsigned z) {
	s1c88.sc = (u8) ((s1c88.sc & ~S1C88_Z) | (z ? S1C88_Z : 0));
}

static inline unsigned s1c88Carry_(void) {
	return s1c88.sc & S1C88_C ? 1u : 0u;
}

// ---- The bus. A data address is a page in bits 16-23 and a logical address in bits 0-15; an address the core
// works out (IX+dd, HL+1) stays in its page, as the manual gives the page register for the whole access.

static inline u32 s1c88Page_(unsigned page, unsigned logical) {
	return (u32) (page & 0xff) << 16 | (logical & 0xffff);
}

S1C88_INLINE_ u8 s1c88Read_(u32 address) {
	return (u8) S1C88_READ(address & 0xffffff);
}

S1C88_INLINE_ void s1c88Write_(u32 address, u8 data) {
	S1C88_WRITE(address & 0xffffff, data);
}

// The byte after an address, in the same page.
static inline u32 s1c88Next_(u32 address) {
	return (address & 0xff0000) | ((address + 1) & 0xffff);
}

S1C88_INLINE_ u16 s1c88Read16_(u32 address) {
	u8 const low = s1c88Read_(address);
	return (u16) (low | s1c88Read_(s1c88Next_(address)) << 8);
}

S1C88_INLINE_ void s1c88Write16_(u32 address, u16 data) {
	s1c88Write_(address, (u8) data);
	s1c88Write_(s1c88Next_(address), (u8) (data >> 8));
}

// Program memory (section 2.3.2): PC's bit 15 picks bank 0 or the bank in CB, and its other 15 bits go out on
// A0-A14, with the bank on A15-A22 and 0 on A23. PC counts in 16 bits: running past FFFF goes on at 0000 in
// bank 0, and CB does not change.
S1C88_INLINE_ u8 s1c88Fetch_(void) {
	u16 const pc = s1c88.pc;
	u32 const address = pc & 0x8000 ? (u32) s1c88.cb << 15 | (pc & 0x7fff) : pc;
	s1c88.pc = (u16) (pc + 1);
	return s1c88Read_(address);
}

S1C88_INLINE_ u16 s1c88Fetch16_(void) {
	u8 const low = s1c88Fetch_();
	return (u16) (low | s1c88Fetch_() << 8);
}

// The stack (section 2.4.3): a push decrements SP first, a pop increments it after, in the SPP page.
S1C88_INLINE_ void s1c88Push_(u8 data) {
	s1c88.sp = (u16) (s1c88.sp - 1);
	s1c88Write_(s1c88Page_(S1C88_SPP(), s1c88.sp), data);
}

S1C88_INLINE_ u8 s1c88Pop_(void) {
	u8 const data = s1c88Read_(s1c88Page_(S1C88_SPP(), s1c88.sp));
	s1c88.sp = (u16) (s1c88.sp + 1);
	return data;
}

// A 16-bit register pushes its high byte first, so its low byte ends up at the lower address.
S1C88_INLINE_ void s1c88Push16_(u16 data) {
	s1c88Push_((u8) (data >> 8));
	s1c88Push_((u8) data);
}

S1C88_INLINE_ u16 s1c88Pop16_(void) {
	u8 const low = s1c88Pop_();
	return (u16) (low | s1c88Pop_() << 8);
}

// ---- Addressing modes (section 4.1). [HL], [BR:ll] and [hhll] are in EP's page, [IX] and its displacements in
// XP's, [IY] in YP's. The displacement dd and the L register of [IX+L] are signed.

static inline u32 s1c88AtHL_(void) {
	return s1c88Page_(s1c88.ep, s1c88.rp[S1C88_HL]);
}

static inline u32 s1c88AtIX_(void) {
	return s1c88Page_(s1c88.xp, s1c88.rp[S1C88_IX]);
}

static inline u32 s1c88AtIY_(void) {
	return s1c88Page_(s1c88.yp, s1c88.rp[S1C88_IY]);
}

S1C88_INLINE_ u32 s1c88AtBR_(void) {
	u8 const ll = s1c88Fetch_();
	return s1c88Page_(s1c88.ep, (unsigned) s1c88.br << 8 | ll);
}

S1C88_INLINE_ u32 s1c88AtAbsolute_(void) {
	return s1c88Page_(s1c88.ep, s1c88Fetch16_());
}

S1C88_INLINE_ u32 s1c88AtIXd_(void) {
	i8 const dd = (i8) s1c88Fetch_();
	return s1c88Page_(s1c88.xp, (unsigned) (s1c88.rp[S1C88_IX] + dd));
}

S1C88_INLINE_ u32 s1c88AtIYd_(void) {
	i8 const dd = (i8) s1c88Fetch_();
	return s1c88Page_(s1c88.yp, (unsigned) (s1c88.rp[S1C88_IY] + dd));
}

static inline u32 s1c88AtIXL_(void) {
	return s1c88Page_(s1c88.xp, (unsigned) (s1c88.rp[S1C88_IX] + (i8) S1C88_L_()));
}

static inline u32 s1c88AtIYL_(void) {
	return s1c88Page_(s1c88.yp, (unsigned) (s1c88.rp[S1C88_IY] + (i8) S1C88_L_()));
}

S1C88_INLINE_ u32 s1c88AtSPd_(void) {
	i8 const dd = (i8) s1c88Fetch_();
	return s1c88Page_(S1C88_SPP(), (unsigned) (s1c88.sp + dd));
}

// The four indexed operands the CE codes number 0-3: [IX+dd], [IY+dd], [IX+L], [IY+L].
S1C88_INLINE_ u32 s1c88AtIndexed_(unsigned n) {
	switch (n & 3) {
	case 0:
		return s1c88AtIXd_();
	case 1:
		return s1c88AtIYd_();
	case 2:
		return s1c88AtIXL_();
	default:
		return s1c88AtIYL_();
	}
}

// ---- 8-bit arithmetic (sections 2.2.3-2.2.5). ADD, ADC, SUB, SBC and NEG follow D and U:
// - neither: an 8-bit operation; N is bit 7, V the two's complement overflow, C the carry out of bit 7 or the
//   borrow into it, Z a zero result.
// - D: both operands are two BCD digits and so is the result; N and V are 0, C is the carry out of or the
//   borrow into the two digits, Z a zero result. Operands that are not BCD give what this correction gives
//   (the manual says only that the result may not be right).
// - U: only the low four bits of each operand count, the upper four are taken as 0 and the result's are 0; N is
//   bit 3, V the overflow of a 4-bit two's complement value (-8 to 7), C the carry out of bit 3 or the borrow
//   into it, Z a zero low nibble.
// - D and U: one BCD digit in the low four bits; N and V are 0, C the digit's carry or borrow, Z a zero digit.

S1C88_INLINE_ u8 s1c88Add_(u8 x, u8 y, unsigned carry) {
	unsigned const sc = s1c88.sc;
	if (sc & S1C88_U) {
		x &= 0x0f;
		y &= 0x0f;
	}
	if (!(sc & S1C88_D)) {
		unsigned const r = (unsigned) x + y + carry;
		if (sc & S1C88_U) {
			s1c88Flags_(r & 0x08, (x ^ r) & (y ^ r) & 0x08, r & 0x10, !(r & 0x0f));
			return (u8) (r & 0x0f);
		}
		s1c88Flags_(r & 0x80, (x ^ r) & (y ^ r) & 0x80, r & 0x100, !(r & 0xff));
		return (u8) r;
	}
	unsigned low = (x & 0x0fu) + (y & 0x0fu) + carry;
	if (low > 9) {
		low += 6;
	}
	unsigned const lowCarry = low > 0x0f;
	low &= 0x0f;
	if (sc & S1C88_U) {
		s1c88Flags_(0, 0, lowCarry, !low);
		return (u8) low;
	}
	unsigned high = (unsigned) (x >> 4) + (y >> 4) + lowCarry;
	if (high > 9) {
		high += 6;
	}
	u8 const r = (u8) ((high & 0x0f) << 4 | low);
	s1c88Flags_(0, 0, high > 0x0f, !r);
	return r;
}

S1C88_INLINE_ u8 s1c88Sub_(u8 x, u8 y, unsigned borrow) {
	unsigned const sc = s1c88.sc;
	if (sc & S1C88_U) {
		x &= 0x0f;
		y &= 0x0f;
	}
	if (!(sc & S1C88_D)) {
		unsigned const r = (unsigned) x - y - borrow;
		if (sc & S1C88_U) {
			s1c88Flags_(r & 0x08, (x ^ y) & (x ^ r) & 0x08, r & 0x10, !(r & 0x0f));
			return (u8) (r & 0x0f);
		}
		s1c88Flags_(r & 0x80, (x ^ y) & (x ^ r) & 0x80, r & 0x100, !(r & 0xff));
		return (u8) r;
	}
	int low = (x & 0x0f) - (y & 0x0f) - (int) borrow;
	unsigned const lowBorrow = low < 0;
	if (lowBorrow) {
		low -= 6;
	}
	low &= 0x0f;
	if (sc & S1C88_U) {
		s1c88Flags_(0, 0, lowBorrow, !low);
		return (u8) low;
	}
	int high = (x >> 4) - (y >> 4) - (int) lowBorrow;
	unsigned const highBorrow = high < 0;
	if (highBorrow) {
		high -= 6;
	}
	u8 const r = (u8) ((high & 0x0f) << 4 | low);
	s1c88Flags_(0, 0, highBorrow, !r);
	return r;
}

// CP is a subtraction that keeps only the flags, and it is always binary: D and U do not apply to it.
static inline void s1c88Compare_(u8 x, u8 y) {
	unsigned const r = (unsigned) x - y;
	s1c88Flags_(r & 0x80, (x ^ y) & (x ^ r) & 0x80, r & 0x100, !(r & 0xff));
}

// AND, OR, XOR, BIT and CPL set N and Z and leave V and C.
static inline u8 s1c88Logic_(u8 r) {
	s1c88FlagsNZ_(r & 0x80, !r);
	return r;
}

// The eight operations the codes 00-3F (and CE 00-3F) number by bits 3-5: ADD ADC SUB SBC AND OR CP XOR.
enum { S1C88_ADD_, S1C88_ADC_, S1C88_SUB_, S1C88_SBC_, S1C88_AND_, S1C88_OR_, S1C88_CP_, S1C88_XOR_ };

// The result to write back; CP's is x, and its callers do not write it.
S1C88_INLINE_ u8 s1c88Alu_(unsigned operation, u8 x, u8 y) {
	switch (operation & 7) {
	case S1C88_ADD_:
		return s1c88Add_(x, y, 0);
	case S1C88_ADC_:
		return s1c88Add_(x, y, s1c88Carry_());
	case S1C88_SUB_:
		return s1c88Sub_(x, y, 0);
	case S1C88_SBC_:
		return s1c88Sub_(x, y, s1c88Carry_());
	case S1C88_AND_:
		return s1c88Logic_(x & y);
	case S1C88_OR_:
		return s1c88Logic_(x | y);
	case S1C88_CP_:
		s1c88Compare_(x, y);
		return x;
	default:
		return s1c88Logic_(x ^ y);
	}
}

// ---- Rotates and shifts (CE 80-9F): SLA SLL SRA SRL RL RLC RR RRC by bits 2-4 of the code. All set N from bit
// 7 of the result, C from the bit shifted out and Z from the result. V: SLA sets it when bit 7 changes (the
// arithmetic shift overflowed), SRA resets it, the others leave it.
S1C88_INLINE_ u8 s1c88Shift_(unsigned operation, u8 x) {
	unsigned const sc = s1c88.sc;
	unsigned const carry = s1c88Carry_();
	u8 r;
	unsigned out;
	unsigned v = sc & S1C88_V;
	switch (operation & 7) {
	case 0: // SLA
		r = (u8) (x << 1);
		out = x >> 7;
		v = (x ^ r) & 0x80;
		break;
	case 1: // SLL
		r = (u8) (x << 1);
		out = x >> 7;
		break;
	case 2: // SRA: bit 7 stays
		r = (u8) ((x >> 1) | (x & 0x80));
		out = x & 1;
		v = 0;
		break;
	case 3: // SRL
		r = (u8) (x >> 1);
		out = x & 1;
		break;
	case 4: // RL: through the carry
		r = (u8) (x << 1 | carry);
		out = x >> 7;
		break;
	case 5: // RLC: bit 7 to bit 0 and to the carry
		r = (u8) (x << 1 | x >> 7);
		out = x >> 7;
		break;
	case 6: // RR: through the carry
		r = (u8) (x >> 1 | carry << 7);
		out = x & 1;
		break;
	default: // RRC: bit 0 to bit 7 and to the carry
		r = (u8) (x >> 1 | x << 7);
		out = x & 1;
		break;
	}
	s1c88Flags_(r & 0x80, v, out, !r);
	return r;
}

// ---- 16-bit arithmetic: ADD, ADC, SUB, SBC and CP on BA, HL, IX, IY and SP set N V C Z as the 8-bit ones do,
// from bit 15; D and U do not apply.

static inline u16 s1c88Add16_(u16 x, u16 y, unsigned carry) {
	u32 const r = (u32) x + y + carry;
	s1c88Flags_(r & 0x8000, (x ^ r) & (y ^ r) & 0x8000, r & 0x10000, !(r & 0xffff));
	return (u16) r;
}

static inline u16 s1c88Sub16_(u16 x, u16 y, unsigned borrow) {
	u32 const r = (u32) x - y - borrow;
	s1c88Flags_(r & 0x8000, (x ^ y) & (x ^ r) & 0x8000, r & 0x10000, !(r & 0xffff));
	return (u16) r;
}

// The CF codes number their 16-bit operations by bits 2-3: ADD ADC SUB SBC.
static inline u16 s1c88Alu16_(unsigned operation, u16 x, u16 y) {
	switch (operation & 3) {
	case 0:
		return s1c88Add16_(x, y, 0);
	case 1:
		return s1c88Add16_(x, y, s1c88Carry_());
	case 2:
		return s1c88Sub16_(x, y, 0);
	default:
		return s1c88Sub16_(x, y, s1c88Carry_());
	}
}

// ---- Branches (sections 2.3.3-2.3.4). A branch that is taken loads NB into CB, so a bank set in NB beforehand
// becomes the bank the program goes on in; one that is not taken loads CB into NB, dropping a bank set for it.
// A relative branch adds its displacement to the address of its own last byte: with PC past the instruction,
// that is PC - 1.

static inline void s1c88Jump_(u16 target) {
	s1c88.pc = target;
	s1c88.cb = s1c88.nb;
}

static inline void s1c88Stay_(void) {
	s1c88.nb = s1c88.cb;
}

static inline u16 s1c88Relative_(int displacement) {
	return (u16) (s1c88.pc - 1 + displacement);
}

// A call in maximum mode pushes CB, then PC's high and low bytes (PC is the next instruction's address).
S1C88_INLINE_ void s1c88Call_(u16 target) {
	s1c88Push_(s1c88.cb);
	s1c88Push16_(s1c88.pc);
	s1c88Jump_(target);
}

// RET's pops: PC's low and high bytes, then CB, which NB follows.
S1C88_INLINE_ void s1c88Return_(void) {
	u16 const pc = s1c88Pop16_();
	s1c88.cb = s1c88Pop_();
	s1c88.nb = s1c88.cb;
	s1c88.pc = pc;
}

// C NC Z NZ (cc1), by number.
static inline bool s1c88Condition1_(unsigned n) {
	unsigned const sc = s1c88.sc;
	switch (n & 3) {
	case 0:
		return sc & S1C88_C;
	case 1:
		return !(sc & S1C88_C);
	case 2:
		return sc & S1C88_Z;
	default:
		return !(sc & S1C88_Z);
	}
}

// LT LE GT GE V NV P M F0 F1 F2 F3 NF0 NF1 NF2 NF3 (cc2), by number: the signed comparisons from N, V and Z,
// and the customize condition flags F0-F3 from outside the core.
static inline bool s1c88Condition2_(unsigned n) {
	unsigned const sc = s1c88.sc;
	bool const less = !(sc & S1C88_N) != !(sc & S1C88_V);
	switch (n & 15) {
	case 0:
		return less;
	case 1:
		return less || (sc & S1C88_Z);
	case 2:
		return !less && !(sc & S1C88_Z);
	case 3:
		return !less;
	case 4:
		return sc & S1C88_V;
	case 5:
		return !(sc & S1C88_V);
	case 6:
		return !(sc & S1C88_N);
	case 7:
		return sc & S1C88_N;
	default: {
		bool const flag = (unsigned) S1C88_CC() >> (n & 3) & 1;
		return n & 4 ? !flag : flag;
	}
	}
}

// ---- Exceptions (section 3.5). In maximum mode the core pushes CB, PC's high and low bytes and SC, then loads
// PC from the vector, a logical address in page 0; neither CB nor NB changes, so a routine reached from more than
// one bank has to be in bank 0 (000000-007FFF), as the manual says.

S1C88_INLINE_ void s1c88Exception_(unsigned vector) {
	s1c88Push_(s1c88.cb);
	s1c88Push16_(s1c88.pc);
	s1c88Push_(s1c88.sc);
	s1c88.pc = s1c88Read16_(vector & 0xffff);
}

// The levels the core takes (section 3.5.3): an NMI always, an IRQ above the level in I1 and I0.
static inline bool s1c88Pending_(void) {
	return s1c88.nmi || s1c88.irq > (s1c88.sc >> 6);
}

// Take the highest exception waiting. Accepting one sets I1 and I0 to its level (an NMI's is 3), after SC has
// been pushed, so RETE puts back the level that was before.
static void s1c88Accept_(void) {
	unsigned level;
	unsigned vector;
	s1c88.halt = 0;
	if (s1c88.nmi) {
		s1c88.nmi = 0;
		level = 3;
		vector = 0x04;
		S1C88_ACKNOWLEDGE(4, 0x04);
	} else {
		level = s1c88.irq;
		S1C88_ACKNOWLEDGE(level, s1c88.irqVector);
		vector = s1c88.irqVector;
	}
	s1c88Exception_(vector);
	s1c88.sc = (u8) ((s1c88.sc & 0x3f) | level << 6);
	S1C88_STEP(S1C88_EXCEPTION_CYCLES_);
}

static __attribute__((unused)) void s1c88Irq(unsigned level, unsigned vector) {
	s1c88.irq = (u8) (level > 3 ? 3 : level);
	s1c88.irqVector = (u8) vector;
}

static __attribute__((unused)) void s1c88Nmi(void) {
	s1c88.nmi = 1;
}

// The reset (section 3.3, table 3.3.1): I1 and I0 set, the other flags reset, NB 01 and CB loaded from it, EP, XP
// and YP 00, and PC from the vector at 000000. The manual leaves the other registers undefined; they are 0 here.
static __attribute__((unused, cold)) void s1c88Power(void) {
	for (unsigned n = 0; n < 4; ++n) {
		s1c88.rp[n] = 0;
	}
	s1c88.sp = 0;
	s1c88.br = 0;
	s1c88.sc = S1C88_I1 | S1C88_I0;
	s1c88.nb = 0x01;
	s1c88.cb = s1c88.nb;
	s1c88.ep = 0;
	s1c88.xp = 0;
	s1c88.yp = 0;
	s1c88.halt = 0;
	s1c88.irq = 0;
	s1c88.irqVector = 0;
	s1c88.nmi = 0;
	s1c88.shadow = 0;
	s1c88.pc = s1c88Read16_(0x000000);
	S1C88_STEP(S1C88_RESET_CYCLES_);
}

// After a save state is put back: the fields that count or pick are brought into range. A state the core saved
// itself is not changed.
static __attribute__((unused, cold)) void s1c88Loaded(void) {
	if (s1c88.halt > 2) {
		s1c88.halt = 1;
	}
	if (s1c88.irq > 3) {
		s1c88.irq = 3;
	}
	s1c88.nmi = s1c88.nmi != 0;
	s1c88.shadow = s1c88.shadow != 0;
}

// Not from the manual. The manual's op-code maps mark the codes these take as "Undefined Code" and say nothing
// more about them. Until hardware is tested, they do what MAME's minx core does: nothing, reading no operands
// (the first byte for 7C and FE, the two bytes for an undefined CE or CF code). MAME gives them one state; one
// bus cycle (four states) is the least the clock here counts, so they take that.
static inline void s1c88Undefined_(void) {
}

// ---- The instructions after CE.

static void s1c88Ce_(void) {
	u8 const code = s1c88Fetch_();
	u8 const cycles = s1c88Clocks_[1][code];
	switch (code) {
	case 0x00 ... 0x3f: { // ADD ADC SUB SBC AND OR CP XOR with A,[IX+dd] A,[IY+dd] A,[IX+L] A,[IY+L] [HL],A
		                    // [HL],#nn [HL],[IX] [HL],[IY]
		unsigned const operation = code >> 3 & 7;
		unsigned const mode = code & 7;
		if (mode < 4) {
			u8 const y = s1c88Read_(s1c88AtIndexed_(mode));
			u8 const r = s1c88Alu_(operation, S1C88_A_(), y);
			if (operation != S1C88_CP_) {
				s1c88SetR_(0, r);
			}
			break;
		}
		u32 const target = s1c88AtHL_();
		u8 y;
		switch (mode) {
		case 4:
			y = S1C88_A_();
			break;
		case 5:
			y = s1c88Fetch_();
			break;
		case 6:
			y = s1c88Read_(s1c88AtIX_());
			break;
		default:
			y = s1c88Read_(s1c88AtIY_());
			break;
		}
		u8 const r = s1c88Alu_(operation, s1c88Read_(target), y);
		if (operation != S1C88_CP_) {
			s1c88Write_(target, r);
		}
		break;
	}
	case 0x40 ... 0x5f: { // LD r,[IX+dd] r,[IY+dd] r,[IX+L] r,[IY+L], then the four stores of r the other way
		unsigned const r = code >> 3 & 3;
		u32 const address = s1c88AtIndexed_(code & 3);
		if (code & 4) {
			s1c88Write_(address, s1c88R_(r));
		} else {
			s1c88SetR_(r, s1c88Read_(address));
		}
		break;
	}
	case 0x60 ... 0x63: // LD [HL],[IX+dd] [HL],[IY+dd] [HL],[IX+L] [HL],[IY+L]
	case 0x68 ... 0x6b: // LD [IX],...
	case 0x78 ... 0x7b: { // LD [IY],...
		u8 const data = s1c88Read_(s1c88AtIndexed_(code & 3));
		u32 const target = code < 0x68 ? s1c88AtHL_() : code < 0x78 ? s1c88AtIX_() : s1c88AtIY_();
		s1c88Write_(target, data);
		break;
	}
	case 0x80 ... 0x9f: { // SLA SLL SRA SRL RL RLC RR RRC on A, B, [BR:ll], [HL]
		unsigned const operation = code >> 2 & 7;
		switch (code & 3) {
		case 0:
		case 1:
			s1c88SetR_(code & 1, s1c88Shift_(operation, s1c88R_(code & 1)));
			break;
		default: {
			u32 const address = code & 1 ? s1c88AtHL_() : s1c88AtBR_();
			s1c88Write_(address, s1c88Shift_(operation, s1c88Read_(address)));
			break;
		}
		}
		break;
	}
	case 0xa0 ... 0xa7: { // CPL then NEG, on A, B, [BR:ll], [HL]
		bool const negate = code & 4;
		u32 address = 0;
		u8 x;
		if ((code & 3) < 2) {
			x = s1c88R_(code & 1);
		} else {
			address = code & 1 ? s1c88AtHL_() : s1c88AtBR_();
			x = s1c88Read_(address);
		}
		u8 const r = negate ? s1c88Sub_(0, x, 0) : s1c88Logic_((u8) ~x);
		if ((code & 3) < 2) {
			s1c88SetR_(code & 1, r);
		} else {
			s1c88Write_(address, r);
		}
		break;
	}
	case 0xa8: // SEP: bit 7 of A through B
		s1c88SetR_(1, S1C88_A_() & 0x80 ? 0xff : 0x00);
		break;
	case 0xae: // HALT: the core stops, the peripherals run on; an interrupt ends it (section 3.7.1)
		s1c88.halt = 1;
		break;
	case 0xaf: // SLP: the core and the peripherals stop; an interrupt or a reset ends it (section 3.7.2). The
		       // oscillator's stopping and its wait to settle are the machine's.
		s1c88.halt = 2;
		break;
	case 0xb0 ... 0xb2: // AND B,#nn L,#nn H,#nn
	case 0xb4 ... 0xb6: // OR
	case 0xb8 ... 0xba: { // XOR
		unsigned const r = (code & 3) + 1;
		u8 const y = s1c88Fetch_();
		u8 const x = s1c88R_(r);
		s1c88SetR_(r, s1c88Logic_(code < 0xb4 ? x & y : code < 0xb8 ? x | y : x ^ y));
		break;
	}
	case 0xbc ... 0xbe: // CP B,#nn L,#nn H,#nn
		s1c88Compare_(s1c88R_((code & 3) + 1), s1c88Fetch_());
		break;
	case 0xbf: // CP BR,#hh
		s1c88Compare_(s1c88.br, s1c88Fetch_());
		break;
	case 0xc0: // LD A,BR
		s1c88SetR_(0, s1c88.br);
		break;
	case 0xc1: // LD A,SC
		s1c88SetR_(0, s1c88.sc);
		break;
	case 0xc2: // LD BR,A
		s1c88.br = S1C88_A_();
		break;
	case 0xc3: // LD SC,A
		s1c88.sc = S1C88_A_();
		s1c88.shadow = 1;
		break;
	case 0xc4: // LD NB,#bb
		s1c88.nb = s1c88Fetch_();
		s1c88.shadow = 1;
		break;
	case 0xc5: // LD EP,#pp
		s1c88.ep = s1c88Fetch_();
		break;
	case 0xc6: // LD XP,#pp
		s1c88.xp = s1c88Fetch_();
		break;
	case 0xc7: // LD YP,#pp
		s1c88.yp = s1c88Fetch_();
		break;
	case 0xc8: // LD A,NB
		s1c88SetR_(0, s1c88.nb);
		break;
	case 0xc9: // LD A,EP
		s1c88SetR_(0, s1c88.ep);
		break;
	case 0xca: // LD A,XP
		s1c88SetR_(0, s1c88.xp);
		break;
	case 0xcb: // LD A,YP
		s1c88SetR_(0, s1c88.yp);
		break;
	case 0xcc: // LD NB,A
		s1c88.nb = S1C88_A_();
		s1c88.shadow = 1;
		break;
	case 0xcd: // LD EP,A
		s1c88.ep = S1C88_A_();
		break;
	case 0xce: // LD XP,A
		s1c88.xp = S1C88_A_();
		break;
	case 0xcf: // LD YP,A
		s1c88.yp = S1C88_A_();
		break;
	case 0xd0 ... 0xd3: // LD r,[hhll]
		s1c88SetR_(code & 3, s1c88Read_(s1c88AtAbsolute_()));
		break;
	case 0xd4 ... 0xd7: // LD [hhll],r
		s1c88Write_(s1c88AtAbsolute_(), s1c88R_(code & 3));
		break;
	case 0xd8: { // MLT: HL = L * A, unsigned; N from bit 15, V and C reset, Z a zero product
		u16 const product = (u16) (S1C88_L_() * S1C88_A_());
		s1c88.rp[S1C88_HL] = product;
		s1c88Flags_(product & 0x8000, 0, 0, !product);
		break;
	}
	case 0xd9: { // DIV: L = HL / A, H = the remainder, unsigned
		u16 const dividend = s1c88.rp[S1C88_HL];
		u8 const divisor = S1C88_A_();
		if (!divisor) {
			// The zero division exception comes straight after the instruction, ahead of an NMI (table
			// 3.5.1.1), with HL kept. The flags are those of section 2.2.6's example: N and V set, C and Z
			// reset. I1 and I0 do not change.
			s1c88Flags_(1, 1, 0, 0);
			S1C88_STEP(cycles);
			S1C88_ACKNOWLEDGE(0, 0x02);
			s1c88Exception_(0x02);
			S1C88_STEP(S1C88_EXCEPTION_CYCLES_);
			return;
		}
		unsigned const quotient = dividend / divisor;
		// A quotient past 8 bits sets V and leaves HL as it was; N and Z still come from the quotient's
		// low byte, as the manual's example (0301H / 02H: N set, Z reset) has them.
		if (quotient > 0xff) {
			s1c88Flags_(quotient & 0x80, 1, 0, !(quotient & 0xff));
			break;
		}
		s1c88.rp[S1C88_HL] = (u16) ((dividend % divisor) << 8 | quotient);
		s1c88Flags_(quotient & 0x80, 0, 0, !quotient);
		break;
	}
	case 0xe0 ... 0xef: { // JRS cc2,rr
		i8 const rr = (i8) s1c88Fetch_();
		if (s1c88Condition2_(code)) {
			s1c88Jump_(s1c88Relative_(rr));
		} else {
			s1c88Stay_();
		}
		break;
	}
	case 0xf0 ... 0xff: { // CARS cc2,rr
		i8 const rr = (i8) s1c88Fetch_();
		if (s1c88Condition2_(code)) {
			s1c88Call_(s1c88Relative_(rr));
			break;
		}
		s1c88Stay_();
		S1C88_STEP(3);
		return;
	}
	default:
		s1c88Undefined_();
		break;
	}
	S1C88_STEP(cycles);
}

// ---- The instructions after CF.

static void s1c88Cf_(void) {
	u8 const code = s1c88Fetch_();
	u8 const cycles = s1c88Clocks_[2][code];
	switch (code) {
	case 0x00 ... 0x0f: // ADD ADC SUB SBC BA,rp
		s1c88.rp[S1C88_BA] = s1c88Alu16_(code >> 2, s1c88.rp[S1C88_BA], s1c88.rp[code & 3]);
		break;
	case 0x18 ... 0x1b: // CP BA,rp
		s1c88Sub16_(s1c88.rp[S1C88_BA], s1c88.rp[code & 3], 0);
		break;
	case 0x20 ... 0x2f: // ADD ADC SUB SBC HL,rp
		s1c88.rp[S1C88_HL] = s1c88Alu16_(code >> 2, s1c88.rp[S1C88_HL], s1c88.rp[code & 3]);
		break;
	case 0x38 ... 0x3b: // CP HL,rp
		s1c88Sub16_(s1c88.rp[S1C88_HL], s1c88.rp[code & 3], 0);
		break;
	case 0x40 ... 0x43: { // ADD IX,BA IX,HL IY,BA IY,HL
		u16* const target = &s1c88.rp[S1C88_IX + (code >> 1 & 1)];
		*target = s1c88Add16_(*target, s1c88.rp[code & 1], 0);
		break;
	}
	case 0x44:
	case 0x45: // ADD SP,BA SP,HL
		s1c88.sp = s1c88Add16_(s1c88.sp, s1c88.rp[code & 1], 0);
		break;
	case 0x48 ... 0x4b: { // SUB IX,BA IX,HL IY,BA IY,HL
		u16* const target = &s1c88.rp[S1C88_IX + (code >> 1 & 1)];
		*target = s1c88Sub16_(*target, s1c88.rp[code & 1], 0);
		break;
	}
	case 0x4c:
	case 0x4d: // SUB SP,BA SP,HL
		s1c88.sp = s1c88Sub16_(s1c88.sp, s1c88.rp[code & 1], 0);
		break;
	case 0x5c:
	case 0x5d: // CP SP,BA SP,HL
		s1c88Sub16_(s1c88.sp, s1c88.rp[code & 1], 0);
		break;
	case 0x60: // ADC BA,#mmnn
	case 0x61: // ADC HL,#mmnn
	case 0x62: // SBC BA,#mmnn
	case 0x63: { // SBC HL,#mmnn
		u16* const target = &s1c88.rp[code & 1];
		u16 const y = s1c88Fetch16_();
		*target = code & 2 ? s1c88Sub16_(*target, y, s1c88Carry_()) : s1c88Add16_(*target, y, s1c88Carry_());
		break;
	}
	case 0x68: // ADD SP,#mmnn
		s1c88.sp = s1c88Add16_(s1c88.sp, s1c88Fetch16_(), 0);
		break;
	case 0x6a: // SUB SP,#mmnn
		s1c88.sp = s1c88Sub16_(s1c88.sp, s1c88Fetch16_(), 0);
		break;
	case 0x6c: // CP SP,#mmnn
		s1c88Sub16_(s1c88.sp, s1c88Fetch16_(), 0);
		break;
	case 0x6e: // LD SP,#mmnn
		s1c88.sp = s1c88Fetch16_();
		break;
	case 0x70 ... 0x73: // LD rp,[SP+dd]
		s1c88.rp[code & 3] = s1c88Read16_(s1c88AtSPd_());
		break;
	case 0x74 ... 0x77: // LD [SP+dd],rp
		s1c88Write16_(s1c88AtSPd_(), s1c88.rp[code & 3]);
		break;
	case 0x78: // LD SP,[hhll]
		s1c88.sp = s1c88Read16_(s1c88AtAbsolute_());
		break;
	case 0x7c: // LD [hhll],SP
		s1c88Write16_(s1c88AtAbsolute_(), s1c88.sp);
		break;
	case 0xb0 ... 0xb3: // PUSH A B L H
		s1c88Push_(s1c88R_(code & 3));
		break;
	case 0xb4 ... 0xb7: // POP A B L H
		s1c88SetR_(code & 3, s1c88Pop_());
		break;
	case 0xb8: // PUSH ALL: BA HL IX IY BR
	case 0xb9: // PUSH ALE: and EP, IP
		for (unsigned n = 0; n < 4; ++n) {
			s1c88Push16_(s1c88.rp[n]);
		}
		s1c88Push_(s1c88.br);
		if (code & 1) {
			s1c88Push_(s1c88.ep);
			s1c88Push_(s1c88.xp);
			s1c88Push_(s1c88.yp);
		}
		break;
	case 0xbc: // POP ALL: BR IY IX HL BA
	case 0xbd: // POP ALE: IP, EP, then the same
		if (code & 1) {
			s1c88.yp = s1c88Pop_();
			s1c88.xp = s1c88Pop_();
			s1c88.ep = s1c88Pop_();
		}
		s1c88.br = s1c88Pop_();
		for (unsigned n = 4; n-- > 0;) {
			s1c88.rp[n] = s1c88Pop16_();
		}
		break;
	case 0xc0 ... 0xc3: // LD rp,[HL]
		s1c88.rp[code & 3] = s1c88Read16_(s1c88AtHL_());
		break;
	case 0xc4 ... 0xc7: // LD [HL],rp
		s1c88Write16_(s1c88AtHL_(), s1c88.rp[code & 3]);
		break;
	case 0xd0 ... 0xd3: // LD rp,[IX]
		s1c88.rp[code & 3] = s1c88Read16_(s1c88AtIX_());
		break;
	case 0xd4 ... 0xd7: // LD [IX],rp
		s1c88Write16_(s1c88AtIX_(), s1c88.rp[code & 3]);
		break;
	case 0xd8 ... 0xdb: // LD rp,[IY]
		s1c88.rp[code & 3] = s1c88Read16_(s1c88AtIY_());
		break;
	case 0xdc ... 0xdf: // LD [IY],rp
		s1c88Write16_(s1c88AtIY_(), s1c88.rp[code & 3]);
		break;
	case 0xe0 ... 0xef: // LD rp,rp
		s1c88.rp[code >> 2 & 3] = s1c88.rp[code & 3];
		break;
	case 0xf0 ... 0xf3: // LD SP,rp
		s1c88.sp = s1c88.rp[code & 3];
		break;
	case 0xf4: // LD HL,SP
		s1c88.rp[S1C88_HL] = s1c88.sp;
		break;
	case 0xf5: // LD HL,PC: the address after this instruction (section 2.3.2)
		s1c88.rp[S1C88_HL] = s1c88.pc;
		break;
	case 0xf8: // LD BA,SP
		s1c88.rp[S1C88_BA] = s1c88.sp;
		break;
	case 0xf9: // LD BA,PC
		s1c88.rp[S1C88_BA] = s1c88.pc;
		break;
	case 0xfa: // LD IX,SP
		s1c88.rp[S1C88_IX] = s1c88.sp;
		break;
	case 0xfe: // LD IY,SP
		s1c88.rp[S1C88_IY] = s1c88.sp;
		break;
	default:
		s1c88Undefined_();
		break;
	}
	S1C88_STEP(cycles);
}

// ---- One instruction.

// An 8-bit operand by the number the codes 40-7F give it: A B L H [BR:ll] [HL] [IX] [IY] as a source.
S1C88_INLINE_ u8 s1c88Source_(unsigned n) {
	switch (n & 7) {
	case 0 ... 3:
		return s1c88R_(n & 3);
	case 4:
		return s1c88Read_(s1c88AtBR_());
	case 5:
		return s1c88Read_(s1c88AtHL_());
	case 6:
		return s1c88Read_(s1c88AtIX_());
	default:
		return s1c88Read_(s1c88AtIY_());
	}
}

static __attribute__((unused)) void s1c88Instruction(void) {
	// Exceptions are sampled at the start of each instruction (section 3.5.4), except straight after one that
	// wrote NB or SC: that one and the next run together (section 3.5.3), so a bank set in NB reaches its branch.
	if (s1c88.shadow) {
		s1c88.shadow = 0;
	} else if (s1c88Pending_()) {
		s1c88Accept_();
		return;
	}
	// In HALT or SLEEP the core samples interrupts each bus cycle (each Th2 state in HALT) and does nothing else.
	// An interrupt it would not accept does not wake it.
	if (s1c88.halt) {
		S1C88_STEP(1);
		return;
	}
	u8 const code = s1c88Fetch_();
	switch (code) {
	case 0x00 ... 0x3f: { // ADD ADC SUB SBC AND OR CP XOR, A with A B #nn [HL] [BR:ll] [hhll] [IX] [IY]
		u8 y;
		switch (code & 7) {
		case 0:
			y = S1C88_A_();
			break;
		case 1:
			y = S1C88_B_();
			break;
		case 2:
			y = s1c88Fetch_();
			break;
		case 3:
			y = s1c88Read_(s1c88AtHL_());
			break;
		case 4:
			y = s1c88Read_(s1c88AtBR_());
			break;
		case 5:
			y = s1c88Read_(s1c88AtAbsolute_());
			break;
		case 6:
			y = s1c88Read_(s1c88AtIX_());
			break;
		default:
			y = s1c88Read_(s1c88AtIY_());
			break;
		}
		unsigned const operation = code >> 3 & 7;
		u8 const r = s1c88Alu_(operation, S1C88_A_(), y);
		if (operation != S1C88_CP_) {
			s1c88SetR_(0, r);
		}
		break;
	}
	case 0x40 ... 0x5f: // LD r,src for A B L H
		s1c88SetR_(code >> 3 & 3, s1c88Source_(code));
		break;
	case 0x60 ... 0x7b:
	case 0x7d ... 0x7f: { // LD [IX],src [HL],src [IY],src [BR:ll],src
		// The source is read first; it fetches ll itself for [IX],[BR:ll] and the like. A [BR:ll] target's
		// ll is the instruction's only operand byte, as its sources (78-7B registers, 7D-7F [HL] [IX] [IY])
		// fetch none.
		unsigned const target = code >> 3 & 3;
		u8 const data = s1c88Source_(code);
		u32 const address =
			target == 0 ? s1c88AtIX_() : target == 1 ? s1c88AtHL_() : target == 2 ? s1c88AtIY_() : s1c88AtBR_();
		s1c88Write_(address, data);
		break;
	}
	case 0x80 ... 0x83: // INC A B L H
		s1c88SetR_(code & 3, (u8) (s1c88R_(code & 3) + 1));
		s1c88FlagZ_(!s1c88R_(code & 3));
		break;
	case 0x84: // INC BR
		s1c88.br = (u8) (s1c88.br + 1);
		s1c88FlagZ_(!s1c88.br);
		break;
	case 0x85: // INC [BR:ll]
	case 0x86: { // INC [HL]
		u32 const address = code & 1 ? s1c88AtBR_() : s1c88AtHL_();
		u8 const r = (u8) (s1c88Read_(address) + 1);
		s1c88Write_(address, r);
		s1c88FlagZ_(!r);
		break;
	}
	case 0x87: // INC SP
		s1c88.sp = (u16) (s1c88.sp + 1);
		s1c88FlagZ_(!s1c88.sp);
		break;
	case 0x88 ... 0x8b: // DEC A B L H
		s1c88SetR_(code & 3, (u8) (s1c88R_(code & 3) - 1));
		s1c88FlagZ_(!s1c88R_(code & 3));
		break;
	case 0x8c: // DEC BR
		s1c88.br = (u8) (s1c88.br - 1);
		s1c88FlagZ_(!s1c88.br);
		break;
	case 0x8d: // DEC [BR:ll]
	case 0x8e: { // DEC [HL]
		u32 const address = code & 1 ? s1c88AtBR_() : s1c88AtHL_();
		u8 const r = (u8) (s1c88Read_(address) - 1);
		s1c88Write_(address, r);
		s1c88FlagZ_(!r);
		break;
	}
	case 0x8f: // DEC SP
		s1c88.sp = (u16) (s1c88.sp - 1);
		s1c88FlagZ_(!s1c88.sp);
		break;
	case 0x90 ... 0x93: // INC rp
		s1c88.rp[code & 3] = (u16) (s1c88.rp[code & 3] + 1);
		s1c88FlagZ_(!s1c88.rp[code & 3]);
		break;
	case 0x94: // BIT A,B
		s1c88Logic_(S1C88_A_() & S1C88_B_());
		break;
	case 0x95: { // BIT [HL],#nn
		u8 const x = s1c88Read_(s1c88AtHL_());
		s1c88Logic_(x & s1c88Fetch_());
		break;
	}
	case 0x96: // BIT A,#nn
	case 0x97: // BIT B,#nn
		s1c88Logic_(s1c88R_(code & 1) & s1c88Fetch_());
		break;
	case 0x98 ... 0x9b: // DEC rp
		s1c88.rp[code & 3] = (u16) (s1c88.rp[code & 3] - 1);
		s1c88FlagZ_(!s1c88.rp[code & 3]);
		break;
	case 0x9c: // AND SC,#nn: SC itself is the result, so every flag comes from it
		s1c88.sc &= s1c88Fetch_();
		s1c88.shadow = 1;
		break;
	case 0x9d: // OR SC,#nn
		s1c88.sc |= s1c88Fetch_();
		s1c88.shadow = 1;
		break;
	case 0x9e: // XOR SC,#nn
		s1c88.sc ^= s1c88Fetch_();
		s1c88.shadow = 1;
		break;
	case 0x9f: // LD SC,#nn
		s1c88.sc = s1c88Fetch_();
		s1c88.shadow = 1;
		break;
	case 0xa0 ... 0xa3: // PUSH rp
		s1c88Push16_(s1c88.rp[code & 3]);
		break;
	case 0xa4: // PUSH BR
		s1c88Push_(s1c88.br);
		break;
	case 0xa5: // PUSH EP
		s1c88Push_(s1c88.ep);
		break;
	case 0xa6: // PUSH IP: XP, then YP
		s1c88Push_(s1c88.xp);
		s1c88Push_(s1c88.yp);
		break;
	case 0xa7: // PUSH SC
		s1c88Push_(s1c88.sc);
		break;
	case 0xa8 ... 0xab: // POP rp
		s1c88.rp[code & 3] = s1c88Pop16_();
		break;
	case 0xac: // POP BR
		s1c88.br = s1c88Pop_();
		break;
	case 0xad: // POP EP
		s1c88.ep = s1c88Pop_();
		break;
	case 0xae: // POP IP: YP, then XP
		s1c88.yp = s1c88Pop_();
		s1c88.xp = s1c88Pop_();
		break;
	case 0xaf: // POP SC
		s1c88.sc = s1c88Pop_();
		s1c88.shadow = 1;
		break;
	case 0xb0 ... 0xb3: // LD r,#nn
		s1c88SetR_(code & 3, s1c88Fetch_());
		break;
	case 0xb4: // LD BR,#hh
		s1c88.br = s1c88Fetch_();
		break;
	case 0xb5: { // LD [HL],#nn
		u8 const data = s1c88Fetch_();
		s1c88Write_(s1c88AtHL_(), data);
		break;
	}
	case 0xb6: { // LD [IX],#nn
		u8 const data = s1c88Fetch_();
		s1c88Write_(s1c88AtIX_(), data);
		break;
	}
	case 0xb7: { // LD [IY],#nn
		u8 const data = s1c88Fetch_();
		s1c88Write_(s1c88AtIY_(), data);
		break;
	}
	case 0xb8 ... 0xbb: // LD rp,[hhll]
		s1c88.rp[code & 3] = s1c88Read16_(s1c88AtAbsolute_());
		break;
	case 0xbc ... 0xbf: // LD [hhll],rp
		s1c88Write16_(s1c88AtAbsolute_(), s1c88.rp[code & 3]);
		break;
	case 0xc0 ... 0xc3: // ADD rp,#mmnn
		s1c88.rp[code & 3] = s1c88Add16_(s1c88.rp[code & 3], s1c88Fetch16_(), 0);
		break;
	case 0xc4 ... 0xc7: // LD rp,#mmnn
		s1c88.rp[code & 3] = s1c88Fetch16_();
		break;
	case 0xc8 ... 0xca: { // EX BA,HL BA,IX BA,IY
		u16 const swap = s1c88.rp[S1C88_BA];
		s1c88.rp[S1C88_BA] = s1c88.rp[(code & 3) + 1];
		s1c88.rp[(code & 3) + 1] = swap;
		break;
	}
	case 0xcb: { // EX BA,SP
		u16 const swap = s1c88.rp[S1C88_BA];
		s1c88.rp[S1C88_BA] = s1c88.sp;
		s1c88.sp = swap;
		break;
	}
	case 0xcc: // EX A,B
		s1c88.rp[S1C88_BA] = (u16) (s1c88.rp[S1C88_BA] << 8 | s1c88.rp[S1C88_BA] >> 8);
		break;
	case 0xcd: { // EX A,[HL]
		u32 const address = s1c88AtHL_();
		u8 const data = s1c88Read_(address);
		s1c88Write_(address, S1C88_A_());
		s1c88SetR_(0, data);
		break;
	}
	case 0xce:
		s1c88Ce_();
		return;
	case 0xcf:
		s1c88Cf_();
		return;
	case 0xd0 ... 0xd3: // SUB rp,#mmnn
		s1c88.rp[code & 3] = s1c88Sub16_(s1c88.rp[code & 3], s1c88Fetch16_(), 0);
		break;
	case 0xd4 ... 0xd7: // CP rp,#mmnn
		s1c88Sub16_(s1c88.rp[code & 3], s1c88Fetch16_(), 0);
		break;
	case 0xd8 ... 0xdb: { // AND OR XOR CP [BR:ll],#nn
		u32 const address = s1c88AtBR_();
		u8 const y = s1c88Fetch_();
		u8 const x = s1c88Read_(address);
		switch (code & 3) {
		case 0:
			s1c88Write_(address, s1c88Logic_(x & y));
			break;
		case 1:
			s1c88Write_(address, s1c88Logic_(x | y));
			break;
		case 2:
			s1c88Write_(address, s1c88Logic_(x ^ y));
			break;
		default:
			s1c88Compare_(x, y);
			break;
		}
		break;
	}
	case 0xdc: { // BIT [BR:ll],#nn
		u32 const address = s1c88AtBR_();
		u8 const y = s1c88Fetch_();
		s1c88Logic_(s1c88Read_(address) & y);
		break;
	}
	case 0xdd: { // LD [BR:ll],#nn
		u32 const address = s1c88AtBR_();
		s1c88Write_(address, s1c88Fetch_());
		break;
	}
	case 0xde: // PACK: A's high nibble from B's low one, A's low nibble kept; B kept
		s1c88SetR_(0, (u8) (S1C88_B_() << 4 | (S1C88_A_() & 0x0f)));
		break;
	case 0xdf: { // UPCK: A's high nibble to B's low one, both high nibbles 0
		u8 const a = S1C88_A_();
		s1c88.rp[S1C88_BA] = (u16) ((a >> 4) << 8 | (a & 0x0f));
		break;
	}
	case 0xe0 ... 0xe3: { // CARS cc1,rr
		i8 const rr = (i8) s1c88Fetch_();
		if (s1c88Condition1_(code)) {
			s1c88Call_(s1c88Relative_(rr));
			break;
		}
		s1c88Stay_();
		S1C88_STEP(2);
		return;
	}
	case 0xe4 ... 0xe7: { // JRS cc1,rr
		i8 const rr = (i8) s1c88Fetch_();
		if (s1c88Condition1_(code)) {
			s1c88Jump_(s1c88Relative_(rr));
		} else {
			s1c88Stay_();
		}
		break;
	}
	case 0xe8 ... 0xeb: { // CARL cc1,qqrr
		i16 const qqrr = (i16) s1c88Fetch16_();
		if (s1c88Condition1_(code)) {
			s1c88Call_(s1c88Relative_(qqrr));
			break;
		}
		s1c88Stay_();
		S1C88_STEP(3);
		return;
	}
	case 0xec ... 0xef: { // JRL cc1,qqrr
		i16 const qqrr = (i16) s1c88Fetch16_();
		if (s1c88Condition1_(code)) {
			s1c88Jump_(s1c88Relative_(qqrr));
		} else {
			s1c88Stay_();
		}
		break;
	}
	case 0xf0: // CARS rr
		s1c88Call_(s1c88Relative_((i8) s1c88Fetch_()));
		break;
	case 0xf1: // JRS rr
		s1c88Jump_(s1c88Relative_((i8) s1c88Fetch_()));
		break;
	case 0xf2: // CARL qqrr
		s1c88Call_(s1c88Relative_((i16) s1c88Fetch16_()));
		break;
	case 0xf3: // JRL qqrr
		s1c88Jump_(s1c88Relative_((i16) s1c88Fetch16_()));
		break;
	case 0xf4: // JP HL
		s1c88Jump_(s1c88.rp[S1C88_HL]);
		break;
	case 0xf5: { // DJR NZ,rr: B decremented, Z from it, and JRS while it is not 0
		i8 const rr = (i8) s1c88Fetch_();
		u8 const b = (u8) (S1C88_B_() - 1);
		s1c88SetR_(1, b);
		s1c88FlagZ_(!b);
		if (b) {
			s1c88Jump_(s1c88Relative_(rr));
		} else {
			s1c88Stay_();
		}
		break;
	}
	case 0xf6: { // SWAP A
		u8 const a = S1C88_A_();
		s1c88SetR_(0, (u8) (a << 4 | a >> 4));
		break;
	}
	case 0xf7: { // SWAP [HL]
		u32 const address = s1c88AtHL_();
		u8 const data = s1c88Read_(address);
		s1c88Write_(address, (u8) (data << 4 | data >> 4));
		break;
	}
	case 0xf8: // RET
		s1c88Return_();
		break;
	case 0xf9: // RETE: SC first, then as RET
		s1c88.sc = s1c88Pop_();
		s1c88Return_();
		break;
	case 0xfa: // RETS: as RET, skipping the two bytes after the call
		s1c88Return_();
		s1c88.pc = (u16) (s1c88.pc + 2);
		break;
	case 0xfb: { // CALL [hhll]: the vector in EP's page
		u16 const target = s1c88Read16_(s1c88AtAbsolute_());
		s1c88Call_(target);
		break;
	}
	case 0xfc: { // INT [kk]: as an exception, with the vector in page 0, and CB loaded from NB
		u8 const kk = s1c88Fetch_();
		s1c88Exception_(kk);
		s1c88.cb = s1c88.nb;
		break;
	}
	case 0xfd: // JP [kk]: the vector in page 0
		s1c88Jump_(s1c88Read16_(s1c88Fetch_()));
		break;
	case 0xff: // NOP
		break;
	default: // 7C, FE
		s1c88Undefined_();
		break;
	}
	S1C88_STEP(s1c88Clocks_[0][code]);
}

#undef S1C88_A_
#undef S1C88_B_
#undef S1C88_L_
#undef S1C88_H_
#undef S1C88_INLINE_
