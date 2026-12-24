// The start of a game on the open BIOSes: the opening on and skipped, a reset during it and during play, and states
// made at either point and loaded with the opening on or skipped. No BIOS files are used.
// boottest <game> [hash]: a line for each check, and the pictures' and sound's CRCs to compare between machines
// (with hash, only those). It returns 1 if a check failed.
#include "pckt.h"
#include "openbios.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { FRAMES = 700, EARLY = 100, PLAY = 550, AFTER = 300, OPENING = 300 };

static struct Pckt pckt;
static uint8_t* rom;
static size_t romSize;
static enum PcktSystem gameSystem;
static int failed;

static bool start(bool fast) {
	pcktSetFastBoot(fast);
	if (!pcktLoad(&pckt, gameSystem, rom, romSize, NULL, NULL)) {
		printf("load failed\n");
		return false;
	}
	pcktSetTime(&pckt, 946728000); // 1 January 2000, 12:00
	return true;
}

struct Frames {
	uint32_t picture[FRAMES], sound[FRAMES];
};

// From this frame of the game, count frames, with the first button pressed now and then
static uint16_t held; // buttons held besides

static void run(struct Frames* out, unsigned from, unsigned count) {
	const struct PcktSystemInfo* const info = pcktSystemInfo(gameSystem);
	for (unsigned i = 0; i < count; i++) {
		unsigned const f = from + i;
		pckt.buttons = f > 400 && f % 60 < 4 ? 0x450 : held;
		pcktRunFrame(&pckt);
		if (out) {
			out->picture[i] = (uint32_t) crc32(0, (const uint8_t*) pckt.picture, info->width * info->height * 4);
			out->sound[i] = (uint32_t) crc32(0, (const uint8_t*) pckt.sound, pckt.soundFrames * 4);
		}
	}
}

static void check(const char* what, bool fast, const struct Frames* a, const struct Frames* b, unsigned count, bool must) {
	unsigned pictures = 0, sounds = 0, first = count;
	for (unsigned i = 0; i < count; i++) {
		bool const p = a->picture[i] == b->picture[i], s = a->sound[i] == b->sound[i];
		pictures += p;
		sounds += s;
		if (!(p && s) && first == count) {
			first = i;
		}
	}
	bool const same = pictures == count && sounds == count;
	failed |= must && !same;
	printf("%s %-22s fast %d: pictures %u sound %u of %u", same ? "same" : must ? "FAIL" : "differs", what, fast, pictures, sounds, count);
	if (!same) {
		printf(", first at %u", first);
		// The same pictures, a frame or more sooner or later?
		int best = 0;
		unsigned most = pictures;
		for (int shift = -8; shift <= 8; shift++) {
			unsigned n = 0;
			for (int i = 0; i < (int) count; i++) {
				n += i + shift >= 0 && i + shift < (int) count && a->picture[i] == b->picture[i + shift];
			}
			if (n > most) {
				most = n;
				best = shift;
			}
		}
		if (best) {
			printf(", %u pictures %+d frames on", most, best);
		}
		if (getenv("BOOTTEST_LIST")) {
			for (unsigned i = 0; i < count; i++) {
				if (a->picture[i] != b->picture[i]) {
					printf(" %u", i);
				}
			}
		}
	}
	putchar('\n');
}

// A reset plays the opening again: all but a few of its frames (where the display was at the reset) as at the start
static void opening(const char* what, const struct Frames* a, const struct Frames* b) {
	unsigned same = 0;
	for (unsigned i = 0; i < OPENING; i++) {
		same += a->picture[i] == b->picture[i];
	}
	bool const plays = same >= OPENING - 20;
	failed |= !plays;
	printf("%s opening after %s: %u of %u\n", plays ? "same" : "FAIL", what, same, OPENING);
}

static void states(bool fast, unsigned at, const char* what) {
	static struct Frames went, again;
	char name[64];
	if (!start(fast)) {
		failed = 1;
		return;
	}
	run(NULL, 0, at);
	size_t const size = pcktStateSize(&pckt);
	uint8_t* const state = malloc(size);
	if (!state || !pcktSave(&pckt, state)) {
		printf("FAIL %s: not saved\n", what);
		failed = 1;
		free(state);
		return;
	}
	run(&went, at, AFTER);
	for (int other = 0; other < 2; other++) {
		// Into the same run, then into one started the other way
		if (other) {
			pcktUnload(&pckt);
			if (!start(!fast)) {
				failed = 1;
				break;
			}
			run(NULL, 0, 20);
		}
		snprintf(name, sizeof name, "state %s%s", what, other ? ", other way" : "");
		if (!pcktLoadState(&pckt, state, size)) {
			printf("FAIL %s fast %d: refused\n", name, fast);
			failed = 1;
			continue;
		}
		run(&again, at, AFTER);
		check(name, fast, &went, &again, AFTER, true);
	}
	free(state);
	pcktUnload(&pckt);
}

// A WonderSwan state made in one boot ROM is refused where another is loaded; one made in the game goes on anywhere.
// (arqPCKT's own boot ROM given as if it were the console's: only which it is matters)
static void otherBoot(void) {
	bool const mono = gameSystem == PCKT_WONDERSWAN;
	for (int from = 0; from < 2; from++) {
		for (int play = 0; play < 2; play++) {
			uint8_t* state = NULL;
			size_t size = 0;
			bool saved = false, loaded = false;
			for (int into = 0; into < 2; into++) {
				bool const console = into ? !from : from;
				pcktSetBootRom(console ? mono ? openBiosWonderSwan : openBiosWonderSwanColor : NULL,
					!console ? 0 : mono ? sizeof openBiosWonderSwan : sizeof openBiosWonderSwanColor);
				if (!start(false)) {
					failed = 1;
					break;
				}
				if (!into) {
					run(NULL, 0, play ? PLAY : EARLY);
					size = pcktStateSize(&pckt);
					state = malloc(size);
					saved = state && pcktSave(&pckt, state);
				} else {
					run(NULL, 0, 20);
					loaded = saved && pcktLoadState(&pckt, state, size);
					run(NULL, 0, 20);
				}
				pcktUnload(&pckt);
			}
			free(state);
			bool const right = saved && loaded == (play != 0);
			failed |= !right;
			printf("%s state %s, from %s boot ROM into the other: %s\n", right ? "same" : "FAIL", play ? "in play" : "early",
				from ? "the console's" : "our", loaded ? "loaded" : "refused");
		}
	}
	pcktSetBootRom(NULL, 0);
}

// Each button newly pressed ends the opening, and the game then goes as it does with Fast Boot (some games' timing
// or random numbers differ, so that's only counted); one held since before the start doesn't
static void buttons(void) {
	static struct Frames opened, fast, pressed;
	uint16_t const all = gameSystem == PCKT_WONDERSWAN || gameSystem == PCKT_WONDERSWAN_COLOR ? 0x7ff : 0x7f;
	if (!start(true)) {
		failed = 1;
		return;
	}
	run(&fast, 0, AFTER);
	pcktUnload(&pckt);
	if (!start(false)) {
		failed = 1;
		return;
	}
	run(&opened, 0, OPENING);
	pcktUnload(&pckt);
	for (unsigned b = 0; b < 12; b++) {
		uint16_t const button = (uint16_t) (1u << b);
		if (!(all & button) || !start(false)) {
			continue;
		}
		run(NULL, 0, EARLY);
		held = button;
		run(&pressed, EARLY, 6);
		held = 0;
		run(&pressed, EARLY + 6, AFTER);
		// The opening's pictures from 200 on, "Open BIOS" there, never come
		unsigned still = 0, most = 0;
		for (unsigned i = 94; i < 194; i++) {
			still += pressed.picture[i] == opened.picture[i + EARLY + 6];
		}
		int best = 0;
		for (int shift = -40; shift <= 40; shift++) {
			unsigned n = 0;
			for (int i = 40; i < 240; i++) {
				n += pressed.picture[i] == fast.picture[i + shift];
			}
			if (n > most) {
				most = n;
				best = shift;
			}
		}
		failed |= still > 50;
		printf("%s button %03x ends the opening: %u of its next pictures, %u of 200 as with Fast Boot at %+d\n",
			still > 50 ? "FAIL" : "same", button, still, most, best);
		pcktUnload(&pckt);
	}
	if (start(false)) {
		held = 0x10;
		run(&pressed, 0, OPENING);
		held = 0;
		unsigned same = 0;
		for (unsigned i = 0; i < OPENING; i++) {
			same += pressed.picture[i] == opened.picture[i];
		}
		failed |= same < OPENING - 20;
		printf("%s button held from the start doesn't: %u of %u\n", same < OPENING - 20 ? "FAIL" : "same", same, OPENING);
		pcktUnload(&pckt);
	}
}

int main(int argc, char** argv) {
	FILE* const f = argc > 1 ? fopen(argv[1], "rb") : NULL;
	const char* const dot = argc > 1 ? strrchr(argv[1], '.') : NULL;
	if (!f || !dot) {
		fprintf(stderr, "boottest <game> [hash]\n");
		return 2;
	}
	fseek(f, 0, SEEK_END);
	romSize = (size_t) ftell(f);
	rewind(f);
	rom = malloc(romSize);
	if (!rom || fread(rom, 1, romSize, f) != romSize) {
		return 2;
	}
	fclose(f);
	gameSystem = pcktSystemFor(dot + 1);
	bool const hashOnly = argc > 2;
	for (int recompiler = 0; recompiler <= pcktHasRecompiler(gameSystem); recompiler++) {
		pcktSetRecompiler(recompiler);
		printf("-- %s\n", recompiler ? "recompiler" : "interpreter");
		for (int fast = 0; fast < 2; fast++) {
			static struct Frames whole, again;
			if (!hashOnly && !fast) {
				buttons();
			}
			if (!start(fast)) {
				return 1;
			}
			run(&whole, 0, FRAMES);
			printf("HASH fast %d pictures %08lx sound %08lx\n", fast, crc32(0, (const uint8_t*) whole.picture, sizeof whole.picture),
				crc32(0, (const uint8_t*) whole.sound, sizeof whole.sound));
			if (hashOnly) {
				pcktUnload(&pckt);
				continue;
			}
			// (the game may have saved, and the clock has gone on, so what it does after its start may differ)
			pcktReset(&pckt);
			run(&again, 0, FRAMES);
			check("reset in play", fast, &whole, &again, FRAMES, false);
			if (!fast) {
				opening("reset in play", &whole, &again);
			}
			pcktUnload(&pckt);
			if (!start(fast)) {
				return 1;
			}
			run(NULL, 0, EARLY);
			pcktReset(&pckt);
			run(&again, 0, FRAMES);
			check("reset early", fast, &whole, &again, FRAMES, false);
			if (!fast) {
				opening("reset early", &whole, &again);
			}
			pcktUnload(&pckt);
			states(fast, EARLY, "early");
			states(fast, PLAY, "in play");
		}
	}
	if (!hashOnly && (gameSystem == PCKT_WONDERSWAN || gameSystem == PCKT_WONDERSWAN_COLOR)) {
		otherBoot();
	}
	printf(failed ? "FAILED\n" : "passed\n");
	free(rom);
	return failed;
}
