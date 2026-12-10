/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "libretro.h"
#include "options.h"
#include "pckt.h"

#include <file/archive_file.h>
#include <file/file_path.h>
#include <lists/string_list.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

// The libretro core: the small handhelds, the system picked by the game's extension (or, in an archive,
// the extension of the game inside it).

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;

static struct Pckt pckt;
static bool loaded;

#define EXTENSIONS "ws|wsc|pc2|ngp|ngc|npc|min|bin|tgc"

// Keys and values match saved configurations; labels are what the menu shows. The sections and their
// order are Arqulators' (docs/OPTIONS.md), the same in every arq emulator. None yet.
static struct retro_core_option_v2_definition optionDefinitions[] = {
	{ NULL, NULL, NULL, NULL, NULL, NULL, { { NULL, NULL } }, NULL },
};

static struct retro_core_option_v2_category categories[] = {
	{ NULL, NULL, NULL },
};

static struct retro_core_options_v2 options = { categories, optionDefinitions };

void retro_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	bool noGame = false;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &noGame);
	static const struct retro_controller_description pads[] = {
		{ "Handheld", RETRO_DEVICE_JOYPAD },
	};
	static const struct retro_controller_info info[] = {
		{ pads, 1 }, { NULL, 0 },
	};
	cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*) info);
	optionsGive(cb, &options);
}

void retro_set_video_refresh(retro_video_refresh_t cb) {
	video_cb = cb;
}

void retro_set_audio_sample(retro_audio_sample_t cb) {
	(void) cb;
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
	audio_batch_cb = cb;
}

void retro_set_input_poll(retro_input_poll_t cb) {
	input_poll_cb = cb;
}

void retro_set_input_state(retro_input_state_t cb) {
	input_state_cb = cb;
}

void retro_init(void) {
}

void retro_deinit(void) {
}

unsigned retro_api_version(void) {
	return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info* info) {
	memset(info, 0, sizeof(*info));
	info->library_version = "0.1";
	// RetroArch unpacks archives itself, so achievements identify the game inside; a frontend that
	// hands over a whole archive still has it opened here
	info->library_name = "arqPCKT";
	info->valid_extensions = EXTENSIONS;
	info->need_fullpath = false;
	info->block_extract = false;
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
	memset(info, 0, sizeof(*info));
	const struct PcktSystemInfo* const s = pcktSystemInfo(loaded ? pckt.system : PCKT_WONDERSWAN);
	info->geometry = (struct retro_game_geometry) { s->width, s->height, PCKT_MAX_WIDTH, PCKT_MAX_HEIGHT,
		(float) s->width / (float) s->height };
	info->timing.fps = s->fps;
	info->timing.sample_rate = PCKT_SOUND_RATE;
}

void retro_set_controller_port_device(unsigned port, unsigned device) {
	(void) port;
	(void) device;
}

void retro_reset(void) {
	if (loaded) {
		pcktReset(&pckt);
	}
}

void retro_run(void) {
	input_poll_cb();
	pcktRunFrame(&pckt);
	if (pckt.soundFrames) {
		audio_batch_cb(pckt.sound, pckt.soundFrames);
	}
	const struct PcktSystemInfo* const s = pcktSystemInfo(pckt.system);
	video_cb(pckt.picture, s->width, s->height, s->width * sizeof(uint32_t));
}

// --- Loading ---

static uint8_t* readFile(const char* path, size_t* size) {
	FILE* f = path ? fopen(path, "rb") : NULL;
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

// A file in a .zip or .7z
static uint8_t* archiveRead(const char* archive, const char* name, size_t* size) {
	char inner[4096];
	int const written = snprintf(inner, sizeof(inner), "%s#%s", archive, name);
	if (written < 0 || (size_t) written >= sizeof(inner)) {
		return NULL;
	}
	void* data = NULL;
	int64_t length = 0;
	if (!file_archive_compressed_read(inner, &data, NULL, &length) || length <= 0) {
		free(data);
		return NULL;
	}
	*size = (size_t) length;
	return data;
}

// The system a name's extension picks
static enum PcktSystem systemOf(const char* name) {
	const char* const dot = name ? strrchr(name, '.') : NULL;
	return dot ? pcktSystemFor(dot + 1) : PCKT_SYSTEMS;
}

// The game's file, which a frontend may hand over as a whole .zip or .7z: then the first file in it
// with a game's extension, whose extension picks the system
static uint8_t* unpacked;

static bool unpack(const struct retro_game_info* game, const uint8_t** data, size_t* size, enum PcktSystem* system) {
	free(unpacked);
	unpacked = NULL;
	*system = PCKT_SYSTEMS;
	if (game->path && path_is_compressed_file(game->path)) {
		struct string_list* games = file_archive_get_file_list(game->path, EXTENSIONS);
		if (games && games->size) {
			*system = systemOf(games->elems[0].data);
			unpacked = archiveRead(game->path, games->elems[0].data, size);
		}
		string_list_free(games);
		*data = unpacked;
	} else {
		*system = systemOf(game->path);
		if (game->data) {
			*data = game->data;
			*size = game->size;
		} else {
			unpacked = readFile(game->path, size);
			*data = unpacked;
		}
	}
	return *data != NULL && *system != PCKT_SYSTEMS;
}

static bool matches(const uint8_t* data, size_t size, const struct PcktBios* b) {
	return data && size == b->size && (uint32_t) crc32(0, data, (uInt) size) == b->crc;
}

// A BIOS file from the system folder, found by its size and CRC: under its MAME name loose, or in any
// of the sets MAME keeps these systems' BIOS files in, under any name (TOSEC's, say). NULL without it.
static uint8_t* findBios(const struct PcktBios* b, size_t* size) {
	const char* system = NULL;
	if (!environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system) || !system) {
		return NULL;
	}
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s", system, b->loose);
	uint8_t* data = path_is_valid(path) ? readFile(path, size) : NULL;
	if (matches(data, *size, b)) {
		return data;
	}
	free(data);
	// Its own set first, then the others'
	const char* zips[2 * PCKT_SYSTEMS + 1] = { b->zip };
	size_t count = 1;
	for (int s = 0; s < PCKT_SYSTEMS; s++) {
		for (int i = 0; i < 2; i++) {
			const char* const zip = pcktSystemInfo((enum PcktSystem) s)->bios[i].zip;
			bool seen = !zip;
			for (size_t j = 0; j < count && !seen; j++) {
				seen = !strcmp(zips[j], zip);
			}
			if (!seen) {
				zips[count++] = zip;
			}
		}
	}
	for (size_t z = 0; z < count; z++) {
		snprintf(path, sizeof(path), "%s/%s", system, zips[z]);
		struct string_list* files = path_is_valid(path) ? file_archive_get_file_list(path, NULL) : NULL;
		for (size_t i = 0; files && i < files->size; i++) {
			data = archiveRead(path, files->elems[i].data, size);
			if (matches(data, *size, b)) {
				string_list_free(files);
				return data;
			}
			free(data);
		}
		string_list_free(files);
	}
	return NULL;
}

bool retro_load_game(const struct retro_game_info* game) {
	loaded = false;
	if (!game || (!game->data && !game->path)) {
		return false;
	}
	enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
		return false;
	}
	const uint8_t* data = NULL;
	size_t size = 0;
	enum PcktSystem system;
	if (!unpack(game, &data, &size, &system)) {
		free(unpacked);
		unpacked = NULL;
		struct retro_message message = { "arqPCKT: this game couldn't be read", 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
		return false;
	}
	const struct PcktSystemInfo* const info = pcktSystemInfo(system);
	uint8_t* bios[2] = { NULL, NULL };
	size_t biosSize[2] = { 0, 0 };
	for (int i = 0; i < 2; i++) {
		if (info->bios[i].size && !(bios[i] = findBios(&info->bios[i], &biosSize[i]))) {
			static char text[512];
			snprintf(text, sizeof(text), "arqPCKT: the %s needs %s in the system folder: %s, or in %s", info->name,
				info->bios[i].what, info->bios[i].loose, info->bios[i].zip);
			struct retro_message message = { text, 480 };
			environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
			free(bios[0]);
			free(unpacked);
			unpacked = NULL;
			return false;
		}
	}
	bool const ok = pcktLoad(&pckt, system, data, size, (const uint8_t* const*) bios, biosSize);
	free(bios[0]);
	free(bios[1]);
	free(unpacked);
	unpacked = NULL;
	if (!ok) {
		struct retro_message message = { "arqPCKT: this game couldn't be loaded", 360 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
		return false;
	}
	loaded = true;
	return true;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info* info, size_t num) {
	(void) type;
	(void) info;
	(void) num;
	return false;
}

void retro_unload_game(void) {
	if (loaded) {
		pcktUnload(&pckt);
		loaded = false;
	}
}

unsigned retro_get_region(void) {
	return RETRO_REGION_NTSC;
}

size_t retro_serialize_size(void) {
	return loaded ? pcktStateSize(&pckt) : 0;
}

bool retro_serialize(void* data, size_t size) {
	if (!loaded || size < pcktStateSize(&pckt)) {
		return false;
	}
	pcktSave(&pckt, data);
	return true;
}

bool retro_unserialize(const void* data, size_t size) {
	return loaded && pcktLoadState(&pckt, data, size);
}

void retro_cheat_reset(void) {
}

void retro_cheat_set(unsigned index, bool enabled, const char* code) {
	(void) index;
	(void) enabled;
	(void) code;
}

void* retro_get_memory_data(unsigned id) {
	(void) id;
	return NULL;
}

size_t retro_get_memory_size(unsigned id) {
	(void) id;
	return 0;
}
