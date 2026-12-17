/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// Headless runner: pcktrun <game> <frames> [picture.ppm]
// Runs a game (its system picked by its extension) for a number of frames, printing a CRC of each
// frame's picture and, at the end, of all the sound, and writes the last picture as a PPM. PCKT_BIOS
// names a folder holding the system's BIOS files under MAME's names (ngp_bios.ngp, ngpcbios.rom,
// bios.min, d78c11agf_e19.u1, internal.bin and external.bin): copies, never a folder with saves in it.
// PCKT_INPUT holds buttons as "first-last:bits,..." (frames, and pckt.h's bits in hex), and
// "every N held:bits" presses those bits for "held" frames in each N. PCKT_STYLUS holds "x,y": where a
// Game.com's stylus touches when its bit is pressed.
#include "pckt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint8_t* readFile(const char* path, size_t* size) {
	FILE* f = fopen(path, "rb");
	if (!f) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long const length = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* data = length > 0 ? malloc((size_t) length) : NULL;
	if (data && fread(data, 1, (size_t) length, f) != (size_t) length) {
		free(data);
		data = NULL;
	}
	fclose(f);
	*size = data ? (size_t) length : 0;
	return data;
}

static struct Pckt pckt;

int main(int argc, char** argv) {
	if (argc < 3) {
		fprintf(stderr, "pcktrun <game> <frames> [picture.ppm]\n");
		return 2;
	}
	const char* const dot = strrchr(argv[1], '.');
	enum PcktSystem const system = dot ? pcktSystemFor(dot + 1) : PCKT_SYSTEMS;
	if (system == PCKT_SYSTEMS) {
		fprintf(stderr, "%s: not a game of a system here\n", argv[1]);
		return 1;
	}
	const struct PcktSystemInfo* const info = pcktSystemInfo(system);
	size_t romSize = 0;
	uint8_t* const rom = readFile(argv[1], &romSize);
	uint8_t* bios[2] = { NULL, NULL };
	size_t biosSize[2] = { 0, 0 };
	const char* const biosFolder = getenv("PCKT_BIOS");
	for (int i = 0; i < 2; i++) {
		if (info->bios[i].size && biosFolder) {
			char path[4096];
			snprintf(path, sizeof path, "%s/%s", biosFolder, info->bios[i].loose);
			bios[i] = readFile(path, &biosSize[i]);
		}
	}
	if (!rom || !pcktLoad(&pckt, system, rom, romSize, (const uint8_t* const*) bios, biosSize)) {
		fprintf(stderr, "%s: couldn't be loaded as a %s game (its BIOS files in PCKT_BIOS?)\n", argv[1], info->name);
		return 1;
	}
	free(rom);
	free(bios[0]);
	free(bios[1]);
	unsigned long const frames = strtoul(argv[2], NULL, 10);
	uLong sound = crc32(0, Z_NULL, 0);
	const char* const input = getenv("PCKT_INPUT");
	const char* const stylus = getenv("PCKT_STYLUS");
	unsigned stylusX = 0, stylusY = 0;
	if (stylus && sscanf(stylus, "%u,%u", &stylusX, &stylusY) == 2) {
		pckt.stylusX = (uint16_t) stylusX;
		pckt.stylusY = (uint16_t) stylusY;
	}
	for (unsigned long f = 0; f < frames; f++) {
		pckt.buttons = 0;
		for (const char* at = input; at && *at;) {
			unsigned long first = 0, last = 0, bits = 0;
			int used = 0;
			if (sscanf(at, "every %lu %lu:%lx%n", &first, &last, &bits, &used) == 3) {
				pckt.buttons |= first && f % first < last ? (uint16_t) bits : 0;
			} else if (sscanf(at, "%lu-%lu:%lx%n", &first, &last, &bits, &used) == 3) {
				pckt.buttons |= f >= first && f <= last ? (uint16_t) bits : 0;
			} else {
				break;
			}
			at += used;
			at += *at == ',';
		}
		pcktRunFrame(&pckt);
		uLong const picture = crc32(0, (const Bytef*) pckt.picture, (uInt) (info->width * info->height * sizeof(uint32_t)));
		sound = crc32(sound, (const Bytef*) pckt.sound, (uInt) (pckt.soundFrames * 2 * sizeof(int16_t)));
		printf("%lu %08lx\n", f, picture);
	}
	printf("sound %08lx\n", sound);
	if (argc > 3) {
		FILE* const out = fopen(argv[3], "wb");
		if (!out) {
			return 1;
		}
		fprintf(out, "P6\n%u %u\n255\n", info->width, info->height);
		for (unsigned i = 0; i < info->width * info->height; i++) {
			uint32_t const c = pckt.picture[i];
			uint8_t const rgb[3] = { (uint8_t) (c >> 16), (uint8_t) (c >> 8), (uint8_t) c };
			fwrite(rgb, 1, 3, out);
		}
		fclose(out);
	}
	pcktUnload(&pckt);
	return 0;
}
