/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ngp.h"
#include "jit.h"
#include "../link.h"

#include <stdlib.h>
#include <string.h>

// ares's ngp/system and its scheduler (ares/scheduler), for the Neo Geo Pocket.
//
// ares runs each part as a thread with a 64-bit clock: a step adds the clocks times the part's scalar
// (2^63 - 1 over its frequency), and a part that got ahead hands over to one behind. Each part starts at
// its place in the scheduler's list (its uniqueID), so no two are ever level. The CPU, after each step,
// runs every other part, in the list's order, that is behind it; a part, once running, goes on until it
// hands over. Here each part is a function that runs from where it stopped until it hands over (ngpkge.c,
// ngpapu.c), and the clocks, scalars and list are ares's, so every part sees the others as it would in
// ares. A frame ends where the display reaches line 152, in the middle of its turn and of the CPU's
// instruction, as in ares; here the rest of that instruction runs before the run returns, so buttons
// changed for the next frame are seen from the next instruction on (ares sees them from the same point).

struct Ngp ngp;

#define M (ngp.m)

enum { MIBIT = 0x20000 };

// The scheduler

void ngpUpdateNext(void) {
	uint64_t next = UINT64_MAX;
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		if (t != NGP_CPU && t != NGP_PSG && M.clock[t] < next) {
			next = M.clock[t];
		}
	}
	ngp.next = next;
}

// Scheduler::exit: every clock less the least (each less its uniqueID), so none overflows
static void reduce(void) {
	uint64_t least = UINT64_MAX;
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		if (M.clock[t] - t < least) {
			least = M.clock[t] - t;
		}
	}
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] -= least;
	}
	ngpUpdateNext();
}

void ngpThreadRecreate(unsigned thread) {
	ngpPsgCatchUp(M.clock[NGP_CPU]); // its clock as ares's would be
	unsigned n = 0;
	for (unsigned i = 0; i < NGP_THREADS; i++) {
		if (M.order[i] != thread) {
			M.order[n++] = M.order[i];
		}
	}
	M.order[n] = (uint8_t) thread;
	// Its uniqueID is its number (ares gives the first unused, and only the Z80 is ever made again), and
	// its clock that past the furthest ahead of the rest
	uint64_t most = 0;
	for (unsigned i = 0; i < n; i++) {
		unsigned const t = M.order[i];
		uint64_t const clock = t == NGP_KGE ? ngpKgeClock() : M.clock[t];
		if (clock - t > most) {
			most = clock - t;
		}
	}
	M.clock[thread] = most + thread;
	ngpUpdateNext();
}

// Thread::synchronize(): each part behind the CPU, in the list's order, run until it isn't
void ngpCatchUp(void) {
	bool kgeFirst = false;
	for (unsigned i = 0; i < NGP_THREADS; i++) {
		if (M.order[i] == NGP_APU || M.order[i] == NGP_KGE) {
			kgeFirst = M.order[i] == NGP_KGE;
			break;
		}
	}
	if (kgeFirst) {
		while (M.clock[NGP_KGE] < M.clock[NGP_CPU]) ngpKgeRun();
	}
	ngpApuCatchUp();
	if (!kgeFirst) {
		while (M.clock[NGP_KGE] < M.clock[NGP_CPU]) ngpKgeRun();
	}
	ngp.next = M.clock[NGP_APU] < M.clock[NGP_KGE] ? M.clock[NGP_APU] : M.clock[NGP_KGE];
}

void ngpStep(unsigned clocks) {
	M.clock[NGP_CPU] += (uint64_t) clocks * ngp.scalar[NGP_CPU];
	if (M.clock[NGP_CPU] > ngp.next) {
		ngpCatchUp();
	}
}

// Running

static void frameKeep(void);
static bool frameBack(void);

static void runFrame(void) {
	ngp.runEnd = false;
	ngp.soundFrames = 0;
	if (ngpJitActive()) {
		ngpJitRunLoop();
	} else {
		while (!ngp.runEnd) {
			ngpCpuRun();
		}
	}
	ngpApuSettle(); // (a state has the Z80 as ares's)
	ngpPeripheralsFlush();
	ngpPsgCatchUp(M.clock[NGP_CPU]);
	reduce();
}

void ngpRunFrame(uint16_t buttons) {
	if (!ngp.rom) {
		return;
	}
	ngp.buttons = buttons;
	if (!pcktLink || !pcktLink->again) {
		runFrame();
		return;
	}
	// Separate with Exact timing: the frame is run again until neither console sent anything the other
	// hadn't run with (Arqulators' docs/LINK.md, "Exact at even intervals")
	frameKeep();
	runFrame();
	while (pcktLink->again(pcktLink->context, M.sio.tick) && frameBack()) {
		runFrame();
	}
}

// Loading and power

// What a frame that may be run again started from (frameKeep)
static struct {
	struct NgpMachine machine;
	uint8_t flash[NGP_STATE_FLASH];
	uint32_t flashChanges;
	bool flashKept, flashFits; // flash is the cartridge's as it is now; it all fitted
} frame;

static bool chipSize(size_t size) {
	return size == 4 * MIBIT || size == 8 * MIBIT || size == 16 * MIBIT;
}

// ares's loader (mia's analyze): a file is put on the smallest cartridge that holds it, one chip of 4, 8 or
// 16 Mbit or 16 and then 4, 8 or 16, the rest of the chips erased, as a smaller game written to a larger
// cartridge's flash is. 0 for a file larger than any cartridge.
static size_t cartridgeSize(size_t size) {
	static const size_t sizes[] = { 4 * MIBIT, 8 * MIBIT, 16 * MIBIT, 20 * MIBIT, 24 * MIBIT, 32 * MIBIT };
	for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
		if (size <= sizes[i]) {
			return sizes[i];
		}
	}
	return 0;
}

// Dumps shorter than their cartridges: each file, by its CRC-32 and length, and the cartridge it came from.
// The BIOS turns a game's block numbers into addresses from the chip's size, read at start, so on the
// file's own size their saves erase or write the game's own code (OPEN.md 67). The first two are ares's
// loader's (it matches them by SHA-256); the core's probe of every game's flash found the other two.
static const struct ShortDump {
	uint32_t crc, length, cartridge;
} shortDumps[] = {
	{ 0xadd4fdffu, 4 * MIBIT, 8 * MIBIT },  // a puzzle game (ares's)
	{ 0x78acdbcbu, 4 * MIBIT, 16 * MIBIT }, // a prize machine's controller program (ares's)
	{ 0xa0c26f9bu, 4 * MIBIT, 8 * MIBIT },  // a pachi-slot game, whose other release is 8 Mbit
	{ 0x22c07c25u, 4 * MIBIT, 8 * MIBIT },  // a board game, which writes its save at 0x80000
};

static uint32_t crc32Of(const uint8_t* data, size_t size) {
	uint32_t crc = 0xffffffffu;
	for (size_t i = 0; i < size; i++) {
		crc ^= data[i];
		for (int k = 0; k < 8; k++) {
			crc = crc >> 1 ^ (0xedb88320u & (0u - (crc & 1)));
		}
	}
	return ~crc;
}

bool ngpLoad(enum NgpModel model, const uint8_t* rom, size_t fileSize, const uint8_t* bios, size_t biosSize, bool openBios) {
	ngpUnload();
	size_t romSize = cartridgeSize(fileSize);
	for (unsigned i = 0; i < sizeof shortDumps / sizeof *shortDumps; i++) {
		if (fileSize == shortDumps[i].length && crc32Of(rom, fileSize) == shortDumps[i].crc) {
			romSize = shortDumps[i].cartridge;
			break;
		}
	}
	size_t const first = romSize < 16 * MIBIT ? romSize : 16 * MIBIT;
	if (biosSize != 0x10000 || fileSize == 0 || !romSize) {
		return false;
	}
	ngp.rom = malloc(romSize);
	ngp.dump = malloc(romSize);
	ngp.touched = calloc(romSize / 256 / 8, 1);
	ngp.bios = malloc(0x10000);
	if (!ngp.rom || !ngp.dump || !ngp.touched || !ngp.bios) {
		ngpUnload();
		return false;
	}
	memcpy(ngp.rom, rom, fileSize);
	memset(ngp.rom + fileSize, 0xff, romSize - fileSize);
	memcpy(ngp.dump, ngp.rom, romSize);
	ngp.flashChanges = 0;
	frame.flashKept = false;
	memcpy(ngp.bios, bios, 0x10000);
	ngp.openBios = openBios;
	ngp.romSize = romSize;

	memset(&M, 0, sizeof M);
	M.model = (uint8_t) model;
	// Cartridge::connect: the first 16 Mbit on chip 0, the rest on chip 1
	ngpFlashReset(0, (uint32_t) first);
	ngpFlashReset(1, chipSize(romSize - first) ? (uint32_t) (romSize - first) : 0);
	ngp.flash[0] = ngp.rom;
	ngp.flash[1] = ngp.rom + first;

	// System::load: the parts in the scheduler's list in the order ares makes them, with their scalars
	M.order[0] = NGP_CPU;
	M.order[1] = NGP_APU;
	M.order[2] = NGP_KGE;
	M.order[3] = NGP_PSG;
	uint64_t const second = UINT64_MAX >> 1;
	ngp.scalar[NGP_CPU] = ngp.scalar[NGP_KGE] = second / 6144000;
	ngp.scalar[NGP_APU] = second / 3072000;
	ngp.scalar[NGP_PSG] = second / 192000;

	ngpKgeColors();
	ngpSoundSetup();
	ngpJitInit();
	ngpPower();
	return true;
}

void ngpUnload(void) {
	ngpJitDeinit();
	free(ngp.rom);
	free(ngp.dump);
	free(ngp.touched);
	free(ngp.bios);
	ngp.rom = ngp.dump = ngp.touched = ngp.bios = NULL;
	ngp.flash[0] = ngp.flash[1] = NULL;
	ngp.romSize = 0;
}

// System::power. What ares leaves as it was: the RAMs (the CPU's and the Z80's), the T6W28, the buttons'
// latches and the parts' order in the scheduler's list.
void ngpPower(void) {
	ngpSpinReset();
	ngpJitFlush();
	// The BIOS's boot animation: a return in its place with Fast Boot, else the BIOS's own "ld". The open BIOS
	// has none
	if (!ngp.openBios) {
		ngp.bios[M.model == NGP_COLOR ? 0x530c : 0x4618] = ngp.fastBoot ? 0x0e : 0xf1;
	}
	ngpFlashPower();
	ngpCpuPower();
	ngpApuPower();
	ngpKgePower();
	ngpPsgPower();
	// scheduler.power(cpu): each clock at its uniqueID
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] = t;
	}
	ngpUpdateNext();
	ngp.yieldTo = NGP_CPU;
	ngp.runEnd = false;
}

// The flash as it differs from the game as loaded

void ngpFlashTouched(size_t offset, size_t length) {
	frame.flashKept = false;
	if (!length || offset >= ngp.romSize) {
		return;
	}
	size_t const last = (offset + length - 1 < ngp.romSize ? offset + length - 1 : ngp.romSize - 1) >> 8;
	for (size_t page = offset >> 8; page <= last; page++) {
		ngp.touched[page >> 3] |= (uint8_t) (1u << (page & 7));
	}
}

static bool touched(size_t page) {
	return ngp.touched[page >> 3] >> (page & 7) & 1;
}

// The ranges of the flash that differ from the dump, in order, none spanning a gap of gap equal bytes or
// more, none more than most long, none crossing from one chip to the other; each given to found. False
// when found says stop.
static bool differences(size_t gap, size_t most, bool (*found)(size_t offset, size_t length, void* with), void* with) {
	size_t const chip = ngp.romSize < 16 * MIBIT ? ngp.romSize : 16 * MIBIT;
	size_t start = 0, end = 0; // the range being gathered (end past its last differing byte), none if equal
	bool open = false;
	for (size_t page = 0; page < ngp.romSize / 256; page++) {
		if (!touched(page)) {
			continue;
		}
		for (size_t i = page * 256; i < page * 256 + 256; i++) {
			if (ngp.rom[i] == ngp.dump[i]) {
				continue;
			}
			if (open && (i - end >= gap || i + 1 - start > most || (start < chip) != (i < chip))) {
				if (!found(start, end - start, with)) {
					return false;
				}
				open = false;
			}
			if (!open) {
				start = i, open = true;
			}
			end = i + 1;
		}
	}
	return !open || found(start, end - start, with);
}

static void put(uint8_t* at, uint64_t v, unsigned bytes) {
	for (unsigned i = 0; i < bytes; i++) {
		at[i] = (uint8_t) (v >> 8 * i);
	}
}

static uint64_t get(const uint8_t* at, unsigned bytes) {
	uint64_t v = 0;
	for (unsigned i = 0; i < bytes; i++) {
		v |= (uint64_t) at[i] << 8 * i;
	}
	return v;
}

// Saves: NeoPop's flash file

enum { SAVE_BLOCKS = 32, SAVE_BLOCK_MOST = 0x8000 };

struct SaveWriting {
	uint8_t* data;  // NULL while counting
	size_t room, length;
	unsigned blocks, most; // stops past most blocks
};

static bool saveBlock(size_t offset, size_t length, void* with) {
	struct SaveWriting* w = with;
	size_t const chip = ngp.romSize < 16 * MIBIT ? ngp.romSize : 16 * MIBIT;
	if (w->data && w->length + 8 + length <= w->room) {
		uint32_t const address = offset < chip ? 0x200000 + (uint32_t) offset : 0x800000 + (uint32_t) (offset - chip);
		put(w->data + w->length, address, 4);
		put(w->data + w->length + 4, length, 4); // (NeoPop's 16 bits and 2 spare, RACE's 32)
		memcpy(w->data + w->length + 8, ngp.rom + offset, length);
	}
	w->length += 8 + length;
	return ++w->blocks <= w->most;
}

size_t ngpSaveWrite(uint8_t* data, size_t room) {
	if (!ngp.rom) {
		return 0;
	}
	// The fewest blocks for the bytes: ranges apart by a page, else by a 64 KiB block, else one each 32 KiB
	static const size_t gaps[] = { 256, 0x10000, SIZE_MAX };
	struct SaveWriting w;
	size_t g = 0;
	for (;; g++) {
		w = (struct SaveWriting) { NULL, 0, 8, 0, g < 2 ? SAVE_BLOCKS : UINT32_MAX };
		if (differences(gaps[g], SAVE_BLOCK_MOST, saveBlock, &w)) {
			break;
		}
	}
	if (data && w.length <= room) {
		struct SaveWriting const counted = w;
		w = (struct SaveWriting) { data, room, 8, 0, UINT32_MAX };
		differences(gaps[g], SAVE_BLOCK_MOST, saveBlock, &w);
		put(data, 0x0053, 2);
		put(data + 2, counted.blocks, 2);
		put(data + 4, counted.length, 4);
	}
	return w.length;
}

bool ngpSaveRead(const uint8_t* data, size_t size) {
	if (!ngp.rom || size < 8 || get(data, 2) != 0x0053) {
		return false;
	}
	size_t const chip = ngp.romSize < 16 * MIBIT ? ngp.romSize : 16 * MIBIT;
	unsigned const blocks = (unsigned) get(data + 2, 2);
	size_t const length = (size_t) get(data + 4, 4);
	if (length < 8 || length > size) {
		return false;
	}
	// Checked whole, then put on
	for (int pass = 0; pass < 2; pass++) {
		size_t at = 8;
		for (unsigned b = 0; b < blocks; b++) {
			if (at + 8 > length) {
				return false;
			}
			uint32_t const address = (uint32_t) get(data + at, 4);
			size_t bytes = (size_t) get(data + at + 4, 4);
			if (bytes > length - at - 8) {
				bytes &= 0xffff; // NeoPop's two spare bytes, if they weren't 0
			}
			size_t offset;
			if (address >= 0x200000 && address < 0x200000 + chip) {
				offset = address - 0x200000;
			} else if (address >= 0x800000 && address < 0x800000 + ngp.romSize - chip) {
				offset = chip + (address - 0x800000);
			} else {
				return false;
			}
			if (bytes > length - at - 8 || bytes > ngp.romSize - offset) {
				return false;
			}
			if (pass == 1) {
				memcpy(ngp.rom + offset, data + at + 8, bytes);
				ngpFlashTouched(offset, bytes);
			}
			at += 8 + bytes;
		}
	}
	ngp.flashRewrites++;
	return true;
}

// The console's memory: "NGPM", the model, 3 spare, the CPU's 12 KiB of RAM, the Z80's 4, the clock (its
// counter, then enable, second, minute, hour, weekday, day, month, year) and the time it was saved at, as
// little-endian numbers

static const uint8_t consoleTag[4] = { 'N', 'G', 'P', 'M' };

void ngpConsoleSave(uint8_t* data, int64_t now) {
	memset(data, 0, NGP_CONSOLE_SIZE);
	memcpy(data, consoleTag, 4);
	data[4] = M.model;
	uint8_t* at = data + 8;
	memcpy(at, M.ram, 12 * 1024);
	at += 12 * 1024;
	memcpy(at, M.apu.ram, 4 * 1024);
	at += 4 * 1024;
	put(at, M.rtc.counter, 4);
	uint8_t const clock[8] = { M.rtc.enable, M.rtc.second, M.rtc.minute, M.rtc.hour, M.rtc.weekday, M.rtc.day,
		M.rtc.month, M.rtc.year };
	memcpy(at + 4, clock, 8);
	put(at + 12, (uint64_t) now, 8);
}

bool ngpConsoleLoad(const uint8_t* data, size_t size, int64_t now) {
	if (!ngp.rom || size != NGP_CONSOLE_SIZE || memcmp(data, consoleTag, 4) || data[4] != M.model) {
		return false;
	}
	const uint8_t* at = data + 8;
	memcpy(M.ram, at, 12 * 1024);
	at += 12 * 1024;
	memcpy(M.apu.ram, at, 4 * 1024);
	at += 4 * 1024;
	M.rtc.counter = (uint32_t) get(at, 4) % 6144000u; // (the CPU's clock)
	M.rtc.enable = at[4] & 1;
	M.rtc.second = at[5], M.rtc.minute = at[6], M.rtc.hour = at[7], M.rtc.weekday = at[8] % 7;
	M.rtc.day = at[9], M.rtc.month = at[10], M.rtc.year = at[11];
	int64_t const saved = (int64_t) get(at + 12, 8);
	if (now > saved) {
		ngpRtcRunOn((uint64_t) (now - saved));
	}
	ngp.consoleLoaded = true;
	return true;
}

void ngpConsoleClear(void) {
	memset(M.ram, 0, sizeof M.ram);
	memset(M.apu.ram, 0, sizeof M.apu.ram);
	memset(&M.rtc, 0, sizeof M.rtc);
}

// States: the machine, then the flash's runs: a count, then each run's offset and length (the top bit set
// for an erased one, whose bytes aren't given) and bytes, then 0s to the room's end

#define RUN_ERASED 0x80000000u

struct StateWriting {
	uint8_t* data; // the room
	size_t length;
	uint32_t runs;
};

static bool stateRun(size_t offset, size_t length, void* with) {
	struct StateWriting* w = with;
	bool erased = true;
	for (size_t i = 0; i < length && erased; i++) {
		erased = ngp.rom[offset + i] == 0xff;
	}
	size_t const needed = 8 + (erased ? 0 : length);
	if (w->length + needed > NGP_STATE_FLASH) {
		return false;
	}
	put(w->data + w->length, offset, 4);
	put(w->data + w->length + 4, length | (erased ? RUN_ERASED : 0), 4);
	if (!erased) {
		memcpy(w->data + w->length + 8, ngp.rom + offset, length);
	}
	w->length += needed;
	w->runs++;
	return true;
}

size_t ngpStateSize(void) {
	return sizeof M + NGP_STATE_FLASH;
}

static bool flashRuns(uint8_t* room) {
	memset(room, 0, NGP_STATE_FLASH);
	struct StateWriting w = { room, 4, 0 };
	if (!differences(16, SIZE_MAX, stateRun, &w)) {
		return false;
	}
	put(room, w.runs, 4);
	return true;
}

bool ngpStateSave(uint8_t* data) {
	memcpy(data, &M, sizeof M);
	return flashRuns(data + sizeof M);
}

// The flash's runs checked, and then (putOn) put on the flash as loaded
static bool stateFlash(const uint8_t* room, bool putOn) {
	uint32_t const runs = (uint32_t) get(room, 4);
	size_t at = 4;
	if (putOn) {
		frame.flashKept = false;
		for (size_t page = 0; page < ngp.romSize / 256; page++) {
			if (touched(page)) {
				memcpy(ngp.rom + page * 256, ngp.dump + page * 256, 256);
			}
		}
		memset(ngp.touched, 0, ngp.romSize / 256 / 8);
	}
	for (uint32_t r = 0; r < runs; r++) {
		if (at + 8 > NGP_STATE_FLASH) {
			return false;
		}
		size_t const offset = (size_t) get(room + at, 4);
		uint32_t const word = (uint32_t) get(room + at + 4, 4);
		size_t const length = word & ~RUN_ERASED;
		bool const erased = word & RUN_ERASED;
		at += 8;
		if (offset >= ngp.romSize || length > ngp.romSize - offset || (!erased && length > NGP_STATE_FLASH - at)) {
			return false;
		}
		if (putOn) {
			if (erased) {
				memset(ngp.rom + offset, 0xff, length);
			} else {
				memcpy(ngp.rom + offset, room + at, length);
			}
			ngpFlashTouched(offset, length);
		}
		at += erased ? 0 : length;
	}
	return true;
}

static void machineLoaded(void) {
	ngp.runEnd = false;
	ngp.yieldTo = NGP_CPU;
	ngpSpinReset();
	ngpUpdateNext();
}

// A crafted state brought into range wherever a field indexes an array or counts a shift; a saved one is
// left as it was. The flash chips' shapes come from the game, not the state.
bool ngpStateLoad(const uint8_t* data, size_t size) {
	if (!ngp.rom || size < ngpStateSize() || !stateFlash(data + sizeof M, false)) {
		return false;
	}
	struct NgpFlash const flash[2] = { M.flash[0], M.flash[1] };
	uint8_t const model = M.model;
	memcpy(&M, data, sizeof M);
	stateFlash(data + sizeof M, true);
	M.model = model;
	for (unsigned c = 0; c < 2; c++) {
		struct NgpFlash* f = &M.flash[c];
		f->size = flash[c].size;
		f->vendorID = flash[c].vendorID;
		f->deviceID = flash[c].deviceID;
		f->blockCount = flash[c].blockCount;
		for (unsigned b = 0; b < flash[c].blockCount; b++) {
			f->blocks[b].offset = flash[c].blocks[b].offset;
			f->blocks[b].length = flash[c].blocks[b].length;
			f->blocks[b].writable = f->blocks[b].writable != 0;
		}
		f->mode = f->mode <= NGP_FLASH_ACKNOWLEDGE ? f->mode : NGP_FLASH_READ;
	}
	// The scheduler's list: each part once
	unsigned seen = 0;
	for (unsigned i = 0; i < NGP_THREADS; i++) {
		seen |= M.order[i] < NGP_THREADS ? 1u << M.order[i] : 0;
	}
	if (seen != (1u << NGP_THREADS) - 1) {
		M.order[0] = NGP_CPU, M.order[1] = NGP_APU, M.order[2] = NGP_KGE, M.order[3] = NGP_PSG;
	}
	ngpCpuLoaded();
	ngpApuLoaded();
	ngpJitFlush();
	M.clockRate &= 7;
	M.psg.stage = M.psg.stage <= 2 ? M.psg.stage : 0;
	M.psg.latchChannel &= 3;
	M.psg.noise.rate &= 3;
	for (unsigned n = 0; n < 3; n++) {
		M.psg.tone[n].volumeLeft &= 15;
		M.psg.tone[n].volumeRight &= 15;
	}
	M.psg.noise.volumeLeft &= 15;
	M.psg.noise.volumeRight &= 15;
	M.kge.stage = M.kge.stage <= 2 ? M.kge.stage : 0;
	M.kge.vlines = M.kge.vlines < 152 ? 152 : M.kge.vlines; // as a write leaves it: else no frame would end
	M.kge.x = M.kge.x <= NGP_WIDTH ? M.kge.x : 0; // NGP_WIDTH once a line's pixels are done
	M.kge.y = M.kge.y < NGP_HEIGHT ? M.kge.y : 0;
	M.kge.drawn = M.kge.drawn <= NGP_WIDTH ? M.kge.drawn : NGP_WIDTH;
	M.kge.window.color &= 7;
	M.kge.backgroundColor &= 7;
	M.kge.planePriority &= 1;
	M.kge.colorMode &= 1;
	for (unsigned n = 0; n < 64; n++) {
		M.kge.sprite.objects[n].character &= 0x1ff;
		M.kge.sprite.objects[n].code &= 15;
		M.kge.sprite.objects[n].palette &= 1;
		M.kge.sprite.tiles[n].character &= 0x1ff;
		M.kge.sprite.tiles[n].code &= 15;
		M.kge.sprite.tiles[n].palette &= 1;
		M.kge.sprite.tiles[n].y &= 7;
	}
	for (unsigned n = 0; n < 2048; n++) {
		M.kge.attributes[n].character &= 0x1ff;
		M.kge.attributes[n].code &= 15;
		M.kge.attributes[n].palette &= 1;
	}
	for (unsigned p = 0; p < 2; p++) {
		for (unsigned q = 0; q < 2; q++) {
			for (unsigned i = 0; i < 4; i++) {
				M.kge.plane[p].palette[q][i] &= 7;
				M.kge.sprite.palette[q][i] &= 7;
			}
		}
	}
	for (unsigned c = 0; c < 256; c++) {
		M.kge.colors[c] &= 0xfff;
	}
	for (unsigned c = 0; c < 512; c++) {
		for (unsigned y = 0; y < 8; y++) {
			for (unsigned x = 0; x < 8; x++) {
				M.kge.characters[c][y][x] &= 3;
			}
		}
	}
	M.adc.channel &= 3;
	// The parts' clocks as reduce leaves them (the least, less its uniqueID, 0), none more than four frames
	// of 256 lines ahead: else one could wait 2^63 clocks for another. A saved state is already so.
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] = M.clock[t] < t ? t : M.clock[t];
	}
	reduce();
	uint64_t const ahead = 4 * 256 * 515 * ngp.scalar[NGP_KGE];
	for (unsigned t = 0; t < NGP_THREADS; t++) {
		M.clock[t] = M.clock[t] - t > ahead ? t + ahead : M.clock[t];
	}
	machineLoaded();
	return true;
}

// The machine as it was when the frame began, to run it again. The flash is copied only once the game has
// changed it, and code compiled from the cartridge stays good unless this frame did.
static void frameKeep(void) {
	frame.machine = M;
	frame.flashChanges = ngp.flashChanges;
	if (!frame.flashKept) {
		frame.flashFits = flashRuns(frame.flash);
		frame.flashKept = true;
	}
}

static bool frameBack(void) {
	if (ngp.flashChanges != frame.flashChanges) {
		if (!frame.flashFits) {
			return false;
		}
		stateFlash(frame.flash, true);
		ngp.flashRewrites++;
		frame.flashChanges = ngp.flashChanges;
		frame.flashKept = true;
	}
	M = frame.machine;
	ngpCpuLoaded();
	ngpApuLoaded();
	machineLoaded();
	return true;
}
