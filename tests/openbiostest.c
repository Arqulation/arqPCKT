/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The open BIOSes, called as a game calls them: openbiostest <tests folder> [recompiler]
// The Pokemon mini's program (tests/openbios-pokemini.s, built by bios/build.py) makes a call, says which
// step it's at, and waits here while what the call did to the machine is compared with what it should do.
#include "ngp/ngp.h"
#include "openbios.h"
#include "pckt.h"
#include "pokemini/pm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t biosPokemonMini[0x1000], biosNeoGeoPocket[0x10000];

static int failures;

static void check(bool ok, const char* what, int step, unsigned got, unsigned wanted) {
	if (!ok) {
		printf("%s, step %d: %02x, not %02x\n", what, step, got, wanted);
		failures++;
	}
}

static uint8_t* readFile(const char* folder, const char* name, size_t* size) {
	char path[4096];
	snprintf(path, sizeof path, "%s/%s", folder, name);
	FILE* const f = fopen(path, "rb");
	uint8_t* const data = f ? malloc(0x200000) : NULL;
	*size = data ? fread(data, 1, 0x200000, f) : 0;
	if (f) {
		fclose(f);
	}
	return data;
}

#define KEEP 0x100 // whatever it is

// What each step leaves: A, the Z flag, the contrast, the LCD on, registers 00-02, the interrupts at 24 and
// the picture rate at 81
static const struct {
	uint16_t a, z, contrast, lcd, r00, r01, r02, r24, r81;
	const char* what;
} pokemini[] = {
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x02, 0x07, "the program started" },
	{ 0x2c, KEEP, 0x2c, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "26, the contrast set" },
	{ 0x80, 0, 0x11, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "2a, a contrast shown" }, // (A 80, Z clear: the PRC was copying)
	{ 0x2c, KEEP, 0x11, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "29, the contrast kept" },
	{ 0x2c, KEEP, 0x2c, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "28, the kept contrast shown" },
	{ 0x00, 0, 0x2d, 1, 0xb7, 0x20, 0xc0, 0x20, 0x07, "27, a step up" },
	{ 0x00, 1, 0x2c, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "27, a step down" },
	{ 0xff, KEEP, 0x3f, 1, 0xff, 0x20, 0xc0, 0x20, 0x07, "27, no higher than 3f" },
	{ 0xff, KEEP, 0x00, 1, 0x03, 0x20, 0xc0, 0x20, 0x07, "27, no lower than 0" },
	{ KEEP, KEEP, 0x1f, 0, 0x7f, 0x20, 0xc0, 0x20, KEEP, "2d, the display off" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "2b, the display on" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "2c, the LCD set up" },
	{ KEEP, 0, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "3d, a cartridge in" },
	{ KEEP, 1, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "41, not one of many games" },
	{ 0x0a, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "3f, a picture rate" }, // (A the rate as written to 81)
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "40, the picture rate read" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0xe0, 0xc0, 0x20, 0x0b, "2e, the vector in RAM" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "2f, the vector in the cartridge" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, KEEP, 0x0b, "the cartridge's interrupt" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x22, 0x0b, "the cartridge's interrupt on" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "the cartridge's interrupt off" },
	{ KEEP, KEEP, 0x1f, 1, 0x7d, 0x20, 0x40, 0x20, 0x0b, "3b, the cartridge off" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "3c, the cartridge on" },
	{ 0x01, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "3e, a byte that's as asked" },
	{ 0x00, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "3e, a byte that isn't" },
	{ 0x77, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "3e, the program called with Z" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "4c, a pulse" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "23, asleep with the display on" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "22, asleep with the display off" },
	{ 0x34, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "21, suspended until the power key" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x02, 0x07, "24, off, and on again" },
};

#define RAM(address) pm.view[(address) - 0x1000]

static void pokemonMini(const char* folder) {
	size_t size;
	uint8_t* const rom = readFile(folder, "openbios-pokemini.min", &size);
	if (!rom || !pmLoad(rom, size, biosPokemonMini, sizeof biosPokemonMini)) {
		printf("openbios-pokemini.min couldn't be loaded\n");
		failures++;
		free(rom);
		return;
	}
	free(rom);
	pmPower();
	int const steps = sizeof pokemini / sizeof *pokemini;
	for (int i = 0; i < steps; i++) {
		int const step = i + 1;
		// 21 and 24 end with the power key, pressed after a while; the program counts its steps again after 24
		uint8_t const mark = step == steps ? 1 : (uint8_t) step;
		uint32_t const seconds = pm.m.seconds;
		bool dark = false;
		int frames = 0;
		if (step == steps) {
			RAM(0x1f00) = pm.m.ram[0xf00] = 0;
		}
		while (RAM(0x1f00) != mark && frames < 400) {
			pmRunFrame(frames > 200 && frames < 210 ? PM_POWER : step == 1 ? PM_C : 0);
			dark = dark || !pm.m.lcd.on;
			frames++;
		}
		const char* const what = pokemini[i].what;
		if (RAM(0x1f00) != mark) {
			printf("%s: step %d never came (at %04x)\n", what, step, pm.m.cpu.pc);
			failures++;
			break;
		}
		const uint8_t* const got = &RAM(0x1f02); // BA HL IX IY, SC, BR, EP
		unsigned const values[] = { got[0], got[8] & 1, pm.m.lcd.contrast, pm.m.lcd.on, pm.m.reg[0], pm.m.reg[1], pm.m.reg[2],
			pm.m.reg[0x24], pm.m.reg[0x81] };
		uint16_t const wanted[] = { pokemini[i].a, pokemini[i].z, pokemini[i].contrast, pokemini[i].lcd, pokemini[i].r00, pokemini[i].r01,
			pokemini[i].r02, pokemini[i].r24, pokemini[i].r81 };
		for (size_t v = 0; v < sizeof wanted / sizeof *wanted; v++) {
			check(wanted[v] == KEEP || values[v] == wanted[v], what, step, values[v], wanted[v]);
		}
		if (step == 1) {
			check(got[1] == (uint8_t) ~PM_C, "the keys held, in B", step, got[1], (uint8_t) ~PM_C);
		}
		if (step > 1 && step < steps) {
			check(got[9] == 0x55, "BR kept", step, got[9], 0x55);
		}
		if (step >= steps - 1) {
			check(dark && frames > 200, "off until the power key", step, (unsigned) frames, 201);
			check(pm.m.seconds >= seconds + 2, "the clock running while off", step, pm.m.seconds, seconds + 2);
		}
		RAM(0x1f01) = pm.m.ram[0xf01] = mark;
	}
	check(pm.m.ram[0xf20] == 2, "the program started twice", steps, pm.m.ram[0xf20], 2);
	pmUnload();
}

// The Neo Geo Pockets' (tests/openbios-ngp.s): the program makes the calls by itself, and leaves what came of
// each in RAM, where this looks at it

#define NRAM(address) ngp.m.ram[(address) - 0x4000]
#define NRAM16(address) (NRAM(address) | NRAM((address) + 1) << 8)

static void is(const char* what, unsigned got, unsigned wanted) {
	check(got == wanted, what, 0, got, wanted);
}

// Frames run until the program is this far, or 600 of them
static bool until(uint8_t done, uint16_t buttons) {
	for (int f = 0; f < 600 && NRAM(0x5f01) != done; f++) {
		ngpRunFrame(buttons);
	}
	if (NRAM(0x5f01) != done) {
		printf("the program never got to %d (at %06x)\n", done, ngp.m.cpu.pc);
		failures++;
	}
	return NRAM(0x5f01) == done;
}

static void neoGeoPocket(const char* folder, enum NgpModel model, uint8_t system) {
	printf("%s, a %s program\n", model == NGP_COLOR ? "Neo Geo Pocket Color" : "Neo Geo Pocket", system ? "Color" : "black-and-white");
	bool const color = model == NGP_COLOR;
	size_t size;
	uint8_t* const rom = readFile(folder, "openbios-ngp.ngc", &size);
	if (rom) {
		rom[0x23] = system;
	}
	if (!rom || !ngpLoad(model, rom, size, biosNeoGeoPocket, sizeof biosNeoGeoPocket, true)) {
		printf("openbios-ngp.ngc couldn't be loaded\n");
		failures++;
		free(rom);
		return;
	}
	free(rom);
	ngpPower();
	if (!until(2, 0)) {
		return;
	}
	is("interrupts held at the start", NRAM(0x4001) >> 4 & 7, 7);
	is("register bank 0 at the start", NRAM(0x4001) & 7, 0);
	is("XSP at the start", NRAM16(0x4004), 0x6c00);
	is("the battery", NRAM16(0x4010), 0x3ff);
	is("the buttons", NRAM(0x4012), 0);
	is("switched on", NRAM(0x4014), 0x40);
	is("no shutdown wanted", NRAM(0x4015), 0);
	is("English", NRAM(0x4017), 1);
	is("the model", NRAM(0x4021), color ? 0x10 : 0);
	is("the game's mode", NRAM(0x4025), color && system ? 0x10 : 0);
	is("the chips", NRAM16(0x4030), 0x0001);
	is("the window closed", NRAM16(0x4032), 0);
	is("the display's mode", NRAM(0x4034), color && !system ? 0x80 : 0);
	static const uint8_t noon[6] = { 0x00, 0x01, 0x01, 0x12, 0x00, 0x00 };
	for (int i = 0; i < 6; i++) {
		is("the clock, by swi 1", NRAM(0x4040 + i), noon[i]);
		is("the clock, by the table", NRAM(0x4048 + i), noon[i]);
	}
	for (int i = 0; i < 28; i++) {
		is("a register kept", NRAM(0x4050 + i), 0x10u * (unsigned) (i / 4) + 4 - (unsigned) i % 4);
	}
	unsigned letters = 0;
	for (int i = 0; i < 16; i++) {
		for (int dot = 0; dot < 8; dot += 2) {
			unsigned const c = NRAM(0x4070 + i) >> dot & 3;
			letters += c == 2;
			check(c == 1 || c == 2, "the font's colours", i, c, 2);
		}
	}
	is("the letter A's dots", letters, 18);
	is("the clock gear", NRAM(0x4080), 3);
	if (!until(3, NGP_A)) {
		return;
	}
	is("the button seen", NRAM(0x6f82), 0x10);
	is("INTE45's copy", NRAM(0x4083), 0xdc);
	is("INTET01's copy", NRAM(0x4084), 0x0b);
	is("timer 0's interrupts", NRAM16(0x40b8) > 100, 1);
	is("the alarm set", NRAM(0x4086), 0);
	is("the alarm heard once", NRAM16(0x5f06), 1);
	is("a page written", NRAM(0x4090), 0);
	is("before it", NRAM16(0x40a0), 0xffff);
	is("its first bytes", NRAM16(0x40a2), 0x0300);
	is("its last byte", NRAM(0x4091), 0xfd);
	is("no block 11", NRAM(0x4092), 0xff);
	is("no second chip", NRAM(0x4093), 0xff);
	is("nothing erased by those", NRAM16(0x4094), 0x0906);
	is("block 9 erased", NRAM(0x4096), 0);
	is("and empty", NRAM16(0x4098), 0xffff);
	is("as a Neo Geo Pocket", NRAM(0x409a), color ? 0x80 : 0);
	is("as a Color", NRAM(0x409b), 0);
	is("no room for a 65th byte", NRAM(0x40b0), 0xff);
	is("64 to send, and over", NRAM16(0x40b2), 0x0140);
	is("nothing came", NRAM(0x40b4), 1);
	is("no errors", NRAM16(0x40b6), 0);
	// The power button, held a moment. arqPCKT presses it again for the player, to switch on
	NRAM(0x5000) = 0x99;
	for (int f = 0; f < 40; f++) {
		ngpRunFrame(0); // (its first press, at the start, lasts 30 frames)
	}
	for (int f = 0; f < 60 && NRAM(0x5f01) == 3; f++) {
		ngpRunFrame(f < 5 ? NGP_POWER : 0);
	}
	if (!until(5, 0)) {
		return;
	}
	is("resumed", NRAM(0x4014), 0x20);
	is("its RAM kept", NRAM(0x5000), 0x99);
	is("started twice", NRAM(0x5f00), 2);
	for (int f = 0; f < 60; f++) {
		ngpRunFrame(0);
	}
	// A program that takes no notice of the power button is switched off for it, and starts anew
	for (int f = 0; f < 400 && NRAM(0x5f00) == 2; f++) {
		ngpRunFrame(f < 5 ? NGP_POWER : 0);
	}
	for (int f = 0; f < 60 && NRAM(0x5f00) == 0; f++) {
		ngpRunFrame(0);
	}
	is("switched off all the same", NRAM(0x5f00), 1);
	is("and on, not resumed", NRAM(0x4014), 0x40);
	ngpUnload();
}

// The settings screen: Option held at the start, a date put in its fields, and Option again
static void settings(const char* folder) {
	printf("The settings screen\n");
	size_t size;
	uint8_t* const rom = readFile(folder, "openbios-ngp.ngc", &size);
	bool const ok = rom && ngpLoad(NGP_COLOR, rom, size, biosNeoGeoPocket, sizeof biosNeoGeoPocket, true);
	free(rom);
	check(ok, "loading", 0, 0, 1);
	// Year, month and day in BCD, the day they become, and its day of the week
	static const uint8_t dates[][5] = {
		{ 0x99, 0x12, 0x31, 0x31, 5 }, { 0x00, 0x02, 0x30, 0x29, 2 }, { 0x24, 0x03, 0x01, 0x01, 5 }, { 0x26, 0x02, 0x29, 0x28, 6 },
		{ 0x26, 0x12, 0x22, 0x22, 2 }, { 0x92, 0x02, 0x29, 0x29, 6 }, { 0x92, 0x01, 0x01, 0x01, 3 }, { 0x89, 0x06, 0x31, 0x30, 4 },
		{ 0x90, 0x01, 0x01, 0x01, 1 },
	};
	for (size_t d = 0; ok && d < sizeof dates / sizeof *dates; d++) {
		ngpPower();
		for (int f = 0; f < 20; f++) {
			ngpRunFrame(NGP_OPTION);
		}
		for (int f = 0; f < 4; f++) {
			ngpRunFrame(0);
		}
		check(NRAM(0x6c31) == (d ? dates[d - 1][0] : 0), "the year kept through power off", (int) d, NRAM(0x6c31), d ? dates[d - 1][0] : 0);
		NRAM(0x6c30) = (uint8_t) (d & 1);
		memcpy(&NRAM(0x6c31), dates[d], 3);
		for (int f = 0; f < 4; f++) {
			ngpRunFrame(NGP_OPTION);
		}
		for (int f = 0; f < 20; f++) {
			ngpRunFrame(0);
		}
		check(ngp.m.rtc.day == dates[d][3], "the day", (int) d, ngp.m.rtc.day, dates[d][3]);
		check(ngp.m.rtc.weekday == dates[d][4], "its day of the week", (int) d, ngp.m.rtc.weekday, dates[d][4]);
		check(NRAM(0x6f87) == (d & 1), "the language", (int) d, NRAM(0x6f87), d & 1);
		NRAM(0x5f00) = 0;
	}
	ngpUnload();
}

int main(int argc, char** argv) {
	const char* const folder = argc > 1 ? argv[1] : "tests";
	// The openings skipped: the tests count frames from the start
	memcpy(biosPokemonMini, openBiosPokemonMini, sizeof biosPokemonMini);
	biosPokemonMini[OPEN_BIOS_PM_SKIP] = 1;
	memcpy(biosNeoGeoPocket, openBiosNeoGeoPocket, sizeof biosNeoGeoPocket);
	biosNeoGeoPocket[OPEN_BIOS_NGP_SKIP] = 1;
	pokemonMini(folder);
	pcktSetRecompiler(argc > 2 && !strcmp(argv[2], "recompiler"));
	neoGeoPocket(folder, NGP_MONO, 0x00);
	neoGeoPocket(folder, NGP_COLOR, 0x00);
	neoGeoPocket(folder, NGP_COLOR, 0x10);
	settings(folder);
	printf("%d failed\n", failures);
	return failures != 0;
}
