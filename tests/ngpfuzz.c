/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// ngpfuzz [first] [programs] [frames]: random programs for the Neo Geo Pocket's CPU, each run by the
// interpreter, the blocks of prepared operations (src/ngp/blocks.c) and the recompiler where there is one,
// and compared every frame: the picture, the sound and the whole state. A program is a long loop of random
// instructions over the console's RAM (odd addresses, its edges and what lies outside it too), with
// branches, calls, the stack, waits and the display's interrupt; it is a cartridge of its own, started by the
// open BIOS. Each way runs in a process of its own (ARQ_PCKT_JIT is read once). POSIX only.
#include "ngp/ngp.h"
#include "pckt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { ROM_SIZE = 0x80000, MAIN = 0x200100, HANDLER = 0x200040, COUNTER = 0x200060, SUBS = 0x240000, SUB_COUNT = 16, SUB_SIZE = 0x100, LENGTH = 700 };

static uint8_t rom[ROM_SIZE];
static uint32_t at;
static uint64_t seed;

static unsigned rnd(unsigned n) {
	seed ^= seed << 13;
	seed ^= seed >> 7;
	seed ^= seed << 17;
	return (unsigned) ((seed * 0x2545F4914F6CDD1Dull) >> 33) % n;
}

static void byte(unsigned v) {
	rom[at++ - 0x200000] = (uint8_t) v;
}

static void bytes(uint32_t v, int n) {
	while (n--) {
		byte(v & 0xff);
		v >>= 8;
	}
}

// A register's code random instructions may change: not XIX and XIY (which point at the RAM) nor XSP
static unsigned reg(int size) {
	static const uint8_t wide[5] = { 0, 1, 2, 3, 6 };
	return size == 1 ? rnd(8) : wide[rnd(5)];
}

static void registerOp(void) {
	int const z = (int) rnd(3), size = 1 << z;
	unsigned const r = reg(size);
	byte((z == 0 ? 0xc8 : z == 1 ? 0xd8 : 0xe8) + r);
	switch (rnd(size == 4 ? 8 : 13)) {
	case 0: byte(0x03); bytes(rnd(0x7fffffff) * 2u + rnd(2), size); break; // LD r,#
	case 1:
	case 2: byte(0x80 + 0x10 * rnd(8) + reg(size)); break; // ADD ADC SUB SBC AND XOR OR CP R,r
	case 3: byte(0xc8 + rnd(8)); bytes(rnd(4) ? rnd(0x7fffffff) : rnd(3) - 1u, size); break;
	case 4: byte(0x60 + rnd(16)); break; // INC DEC
	case 5: byte(rnd(2) ? 0x88 + reg(size) : 0xa8 + rnd(8)); break; // LD R,r, LD r,#3
	case 6: byte(0xe8 + rnd(8)); byte(rnd(16)); break; // shifts by #4
	case 7: byte(size == 1 ? 0x07 : 0x12 + rnd(2)); break; // NEG, EXTZ, EXTS
	case 8: byte(0x06 + rnd(2)); break; // CPL NEG
	case 9: byte(0x30 + rnd(4)); byte(rnd(8u * (unsigned) size)); break; // RES SET CHG BIT
	case 10: byte(0x70 + rnd(16)); break; // SCC
	case 11: byte(0xd8 + rnd(8)); break; // CP r,#3
	default: byte(0xb8 + reg(size)); break; // EX
	}
}

// A memory operand's prefix with its address
static void operand(bool target, int z) {
	unsigned const p = 4 + rnd(2);
	unsigned const base = target ? 0xb0 : 0x80 + 0x10u * (unsigned) z;
	unsigned const wide = target ? 0xf0 : 0xc0 + 0x10u * (unsigned) z;
	switch (rnd(8)) {
	case 0:
	case 1: byte(base + p); break;
	case 2:
	case 3: byte(base + 8 + p); byte(rnd(256)); break;
	case 4: byte(wide + 1); bytes(0x4100 + rnd(0x1e00), 2); break;
	case 5: byte(wide + 4 + rnd(2)); byte(0xe0 + 4 * p + rnd(3)); break; // -XRR, XRR+
	case 6: byte(wide + 1); bytes(rnd(2) ? 0x9800 + rnd(0x700) : 0x7c00 + rnd(0x300), 2); break; // the display's, the Z80's RAM
	default: byte(wide + 2); bytes(0x4100 + rnd(0x1e00), 3); break;
	}
}

static void memoryOp(void) {
	int const z = (int) rnd(3), size = 1 << z;
	if (rnd(3) == 0) {
		operand(true, 0);
		switch (rnd(5)) {
		case 0: byte(0x00); byte(rnd(256)); break;
		case 1: byte(0x02); bytes(rnd(65536), 2); break;
		case 2: byte(0x20 + 0x10 * rnd(2) + reg(4)); break; // LDA
		case 3: byte(0xa8 + rnd(40)); break; // TSET RES SET CHG BIT
		default: byte((z == 0 ? 0x40 : z == 1 ? 0x50 : 0x60) + reg(size)); break;
		}
		return;
	}
	operand(false, z);
	switch (rnd(size == 4 ? 3 : 7)) {
	case 0: byte(0x20 + reg(size)); break;
	case 1: byte(0x80 + 0x10 * rnd(8) + reg(size)); break;
	case 2: byte(0x88 + 0x10 * rnd(8) + reg(size)); break;
	case 3: byte(0x38 + rnd(8)); bytes(rnd(65536), size); break;
	case 4: byte(0x60 + rnd(16)); break;
	case 5: byte(0x78 + rnd(8)); break;
	default: byte(0x19); bytes(0x4100 + rnd(0x1e00), 2); break;
	}
}

static void straight(void) {
	unsigned const k = rnd(20);
	if (k < 9) {
		registerOp();
	} else if (k < 17) {
		memoryOp();
	} else if (k == 17) {
		byte(0x10 + rnd(4)); // RCF SCF CCF ZCF
	} else {
		// PUSH and POP, of the same size
		bool const wide = rnd(2);
		byte((wide ? 0x38 : 0x28) + reg(2));
		if (rnd(2)) {
			registerOp();
		}
		byte((wide ? 0x58 : 0x48) + reg(2));
	}
}

static void any(bool calls) {
	unsigned const k = rnd(12);
	if (k == 0 || k == 1) {
		// JR cc or JRL cc, or DJNZ, over what comes next
		bool const counts = rnd(4) == 0, far = !counts && rnd(3) == 0;
		if (counts) {
			byte(0xc8 + rnd(8));
			byte(0x1c);
		} else {
			byte((far ? 0x70 : 0x60) + rnd(16));
		}
		uint32_t const hole = at;
		bytes(0, far ? 2 : 1);
		for (unsigned n = 1 + rnd(3); n--;) {
			straight();
		}
		uint32_t const over = at - hole - (far ? 2 : 1);
		rom[hole - 0x200000] = (uint8_t) over;
		if (far) {
			rom[hole + 1 - 0x200000] = (uint8_t) (over >> 8);
		}
	} else if (k == 2 && calls) {
		uint32_t const to = SUBS + SUB_SIZE * rnd(SUB_COUNT);
		if (rnd(2)) {
			byte(0x1d);
			bytes(to, 3);
		} else {
			byte(0xf2);
			bytes(to, 3);
			byte(0xe0 + rnd(16)); // CALL cc
		}
	} else {
		straight();
	}
}

// A wait for the display's interrupt, as games wait (which spin skipping takes in whole times round), or
// one that counts in the RAM meanwhile (which it mustn't)
static void waiting(void) {
	unsigned const kind = rnd(3);
	byte(0xc1); bytes(0x6000, 2); byte(0x21); // LD A,(6000h)
	if (kind == 1) {
		byte(0xc1); bytes(0x6010, 2); byte(0x61); // INC 1,(6010h)
	} else if (kind == 2) {
		byte(0x1d); bytes(COUNTER, 3); // CALL, to the same and RET (each time round goes through the run loop)
	}
	byte(0xc1); bytes(0x6000, 2); byte(0xf1); // CP A,(6000h)
	byte(0x66); byte(kind ? 0xf6 : 0xfa); // JR Z
}

static void pointers(void) {
	// XIX and XIY into the RAM, now and then at its edges
	byte(0x44);
	bytes(0x4200 + rnd(0x1c00), 4);
	byte(0x45);
	bytes(rnd(12) ? 0x4200 + rnd(0x1c00) : 0x3ff8 + rnd(16), 4);
}

static void makeProgram(unsigned number) {
	seed = 0x9E3779B97F4A7C15ull * (number + 1);
	memset(rom, 0xff, sizeof(rom));
	memcpy(rom, "COPYRIGHT BY SNK CORPORATION", 28);
	at = 0x20001c;
	bytes(MAIN, 4);
	bytes(0, 3);
	byte(0x10);
	memcpy(rom + 0x24, "FUZZ        ", 12);
	// The display's interrupt: a count, and back
	at = HANDLER;
	byte(0xc1); bytes(0x6000, 2); byte(0x61);
	byte(0x07);
	at = COUNTER;
	byte(0xc1); bytes(0x6010, 2); byte(0x61);
	byte(0x0e);
	for (unsigned s = 0; s < SUB_COUNT; ++s) {
		at = SUBS + SUB_SIZE * s;
		for (unsigned n = 2 + rnd(12); n--;) {
			any(false);
			if (rnd(8) == 0) {
				byte(0xb0);
				byte(0xf0 + rnd(16)); // RET cc
			}
		}
		byte(0x0e);
	}
	at = MAIN;
	byte(0xf1); bytes(0x6fcc, 2); byte(0x02); bytes(HANDLER & 0xffff, 2);
	byte(0xf1); bytes(0x6fce, 2); byte(0x02); bytes(HANDLER >> 16, 2);
	byte(0x06); byte(0x00); // EI 0
	uint32_t const top = at;
	byte(0xc1); bytes(0x6012, 2); byte(0x61); // INC 1,(6012h): the times round
	for (unsigned n = 0; n < LENGTH; ++n) {
		if (n % 40 == 0) {
			pointers();
		}
		if (n % 200 == 150 && (number & 1)) { // (a wait takes a frame, so half the programs have none)
			waiting();
		}
		any(true);
	}
	byte(0x1b);
	bytes(top, 3);
}

static uint64_t hash(uint64_t h, const void* data, size_t size) {
	const uint8_t* b = data;
	while (size--) {
		h = (h ^ *b++) * 1099511628211ull;
	}
	return h;
}

static struct Pckt pckt;
extern struct Ngp ngp;

// The state's own bytes that are never read: the Z80's log past what is in it
static void unusedLog(uint8_t* machine) {
	size_t const from = (size_t) ((uint8_t*) &ngp.m.apu - (uint8_t*) &ngp.m);
	__typeof__(ngp.m.apu) apu;
	memcpy(&apu, machine + from, sizeof(apu));
	memset(apu.log + apu.logged, 0, sizeof(apu.log) - apu.logged);
	memcpy(machine + from, &apu, sizeof(apu));
}

struct Frame {
	uint64_t hash;
	uint32_t pc;
	// The program's interrupts and times round so far (each modulo 256)
	uint8_t interrupts, rounds;
};

static int runWay(const char* way, unsigned frames, int to) {
	setenv("ARQ_PCKT_JIT", way, 1);
	pcktSetFastBoot(true);
	const uint8_t* const none[2] = { NULL, NULL };
	size_t const sizes[2] = { 0, 0 };
	if (!pcktLoad(&pckt, pcktSystemFor("ngc"), rom, sizeof(rom), none, sizes)) {
		return 1;
	}
	size_t const size = pcktStateSize(&pckt), machine = size - ngpStateSize();
	uint8_t* const state = calloc(1, size);
	for (unsigned f = 0; f < frames; ++f) {
		// (a button now and then, for the BIOS to read)
		pckt.buttons = f % 40 == 20 ? PCKT_NGP_A : 0;
		pcktRunFrame(&pckt);
		struct Frame frame;
		memset(&frame, 0, sizeof(frame));
		frame.hash = 14695981039346656037ull;
		frame.pc = ngp.m.cpu.pc;
		frame.interrupts = ngp.m.ram[0x2000];
		frame.rounds = ngp.m.ram[0x2012];
		frame.hash = hash(frame.hash, pckt.picture, NGP_WIDTH * NGP_HEIGHT * 4);
		frame.hash = hash(frame.hash, pckt.sound, pckt.soundFrames * 4);
		if (pcktSave(&pckt, state)) {
			unusedLog(state + machine);
			frame.hash = hash(frame.hash, state, size);
			// (now and then loaded again, in the middle of whatever it was at)
			if (f % 16 == 15 && !pcktLoadState(&pckt, state, size)) {
				return 1;
			}
		}
		if (write(to, &frame, sizeof(frame)) != sizeof(frame)) {
			return 1;
		}
	}
	return 0;
}

int main(int argc, char** argv) {
	unsigned const first = argc > 1 ? (unsigned) atoi(argv[1]) : 0;
	unsigned const programs = argc > 2 ? (unsigned) atoi(argv[2]) : 20;
	unsigned const frames = argc > 3 ? (unsigned) atoi(argv[3]) : 150;
	static const char* const ways[3] = { "0", "2", "1" };
	static const char* const names[3] = { "interpreter", "blocks", "recompiler" };
	struct Frame* results[3];
	int const count = 3;
	unsigned bad = 0, inProgram = 0, interrupts = 0, rounds = 0, stuck = 0;
	for (int w = 0; w < count; ++w) {
		results[w] = calloc(frames, sizeof(struct Frame));
	}
	for (unsigned n = first; n < first + programs; ++n) {
		makeProgram(n);
		for (int w = 0; w < count; ++w) {
			int ends[2];
			fflush(stdout);
			if (pipe(ends)) {
				return 2;
			}
			pid_t const child = fork();
			if (!child) {
				close(ends[0]);
				_exit(runWay(ways[w], frames, ends[1]));
			}
			close(ends[1]);
			memset(results[w], 0, frames * sizeof(struct Frame));
			size_t got = 0;
			for (ssize_t r; (r = read(ends[0], (uint8_t*) results[w] + got, frames * sizeof(struct Frame) - got)) > 0;) {
				got += (size_t) r;
			}
			close(ends[0]);
			int status;
			waitpid(child, &status, 0);
			if (status) {
				printf("program %u: the %s stopped (status %x)\n", n, names[w], (unsigned) status);
				++bad;
				continue;
			}
			for (unsigned f = 0; w && f < frames; ++f) {
				if (results[w][f].hash != results[0][f].hash) {
					printf("program %u: %s differs at frame %u, PC %06x and %06x\n", n, names[w], f, (unsigned) results[w][f].pc,
						(unsigned) results[0][f].pc);
					++bad;
					break;
				}
			}
		}
		for (unsigned f = 0; f < frames; ++f) {
			inProgram += results[0][f].pc >= MAIN && results[0][f].pc < 0x280000;
			if (f) {
				interrupts += (uint8_t) (results[0][f].interrupts - results[0][f - 1].interrupts);
				rounds += (uint8_t) (results[0][f].rounds - results[0][f - 1].rounds);
			}
		}
		stuck += frames > 20 && results[0][frames - 1].rounds == results[0][frames - 20].rounds;
	}
	printf("%u programs of %u frames, %u differences; %.0f%% of frames ended in the program; each took %.1f interrupts and went "
		"round %.1f times; %u stuck\n", programs, frames, bad, 100.0 * inProgram / programs / frames, (double) interrupts / programs,
		(double) rounds / programs, stuck);
	return bad || !inProgram || stuck;
}
