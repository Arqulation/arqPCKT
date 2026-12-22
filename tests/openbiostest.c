/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The open BIOSes, called as a game calls them: openbiostest <tests folder>
// The Pokemon mini's program (tests/openbios-pokemini.s, built by bios/build.py) makes a call, says which
// step it's at, and waits here while what the call did to the machine is compared with what it should do.
#include "openbios.h"
#include "pokemini/pm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
	{ 0x11, KEEP, 0x11, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "2a, a contrast shown" },
	{ 0x2c, KEEP, 0x11, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "29, the contrast kept" },
	{ 0x2c, KEEP, 0x2c, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "28, the kept contrast shown" },
	{ 0x00, 0, 0x2d, 1, 0xb7, 0x20, 0xc0, 0x20, 0x07, "27, a step up" },
	{ 0x00, 1, 0x2c, 1, 0xb3, 0x20, 0xc0, 0x20, 0x07, "27, a step down" },
	{ 0xff, KEEP, 0x3f, 1, 0xff, 0x20, 0xc0, 0x20, 0x07, "27, no higher than 3f" },
	{ 0xff, KEEP, 0x00, 1, 0x03, 0x20, 0xc0, 0x20, 0x07, "27, no lower than 0" },
	{ KEEP, KEEP, 0x1f, 0, 0x7f, 0x20, 0xc0, 0x20, KEEP, "2b, the display off" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "2c, the LCD set up" },
	{ KEEP, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "2d, the display on" },
	{ KEEP, 0, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "3d, a cartridge in" },
	{ KEEP, 1, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x07, "41, not one of many games" },
	{ 0x05, KEEP, 0x1f, 1, 0x7f, 0x20, 0xc0, 0x20, 0x0b, "3f, a picture rate" },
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
	if (!rom || !pmLoad(rom, size, openBiosPokemonMini, sizeof openBiosPokemonMini)) {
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
			pmRunFrame(frames > 200 && frames < 210 ? PM_POWER : 0);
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

int main(int argc, char** argv) {
	const char* const folder = argc > 1 ? argv[1] : "tests";
	pokemonMini(folder);
	printf("%d failed\n", failures);
	return failures != 0;
}
