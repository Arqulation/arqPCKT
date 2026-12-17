/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE // dladdr
#endif
#include "linkmodes.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/link.h"
#include "pckt.h"

#if !defined(_WIN32)
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#endif

// Two consoles' link ports joined, the two ways arqGBA's Link Mode has:
//
// Together: both consoles on every device, the second another copy of this core (the library copied and
// loaded again, so it has all of its own state), running each frame on a thread of its own while this
// one runs. The cable between them is exact and the same every time, so run-ahead, states and
// RetroArch's netplay (which runs both on each device, each player's controller on their own) work: what
// one console sends at a tick reaches the other at the tick its last bit is in, and a console that
// listens waits whenever the other hasn't got far enough for it to know what has reached it.
// A console that has ended its frame has sent all it will this frame; one that waits on it takes what
// it has, and anything sent in the next frame that should have come sooner comes as soon as it's known,
// the same every time.
//
// Separate: one console on each device, in RetroArch's netplay, what one sends going to the other in a
// packet; it comes in when the packet does.

enum { QUEUE = 512 };

struct Side {
	_Atomic uint64_t progress;
	_Atomic uint32_t head;  // written by this side
	_Atomic uint32_t tail;  // by the other
	_Atomic int64_t frame;  // the frame this side is in
	_Atomic int64_t parked; // the last frame it ended
	struct PcktLinkEvent events[QUEUE];
};

struct Shared {
	struct Side side[2];
	uint64_t lookahead;
	_Atomic uint32_t lost; // events dropped on a full queue (never seen)
};

// This copy's end of the link: its side of a Together pair, or Separate's
static struct {
	struct Shared* shared;
	unsigned side;
	bool separate;
	struct PcktLink link;
} here;

static uint64_t linkLookahead(void* context) {
	(void) context;
	return here.shared ? here.shared->lookahead : 0;
}

static void relax(unsigned* spins) {
#if !defined(_WIN32)
	if (++*spins > 64) {
		sched_yield();
	}
#else
	(void) spins;
#endif
}

static void togetherSend(void* context, uint64_t tick, const struct PcktLinkEvent* event) {
	(void) context;
	(void) tick;
	struct Side* const me = &here.shared->side[here.side];
	uint32_t const head = atomic_load_explicit(&me->head, memory_order_relaxed);
	if (head - atomic_load_explicit(&me->tail, memory_order_acquire) >= QUEUE) {
		atomic_fetch_add(&here.shared->lost, 1);
		return;
	}
	me->events[head % QUEUE] = *event;
	atomic_store_explicit(&me->head, head + 1, memory_order_release);
}

static bool takeEvent(struct Side* other, uint64_t tick, struct PcktLinkEvent* event) {
	uint32_t const tail = atomic_load_explicit(&other->tail, memory_order_relaxed);
	if (tail == atomic_load_explicit(&other->head, memory_order_acquire) || other->events[tail % QUEUE].arrive > tick) {
		return false;
	}
	*event = other->events[tail % QUEUE];
	atomic_store_explicit(&other->tail, tail + 1, memory_order_release);
	return true;
}

static bool togetherReceive(void* context, uint64_t tick, bool listening, struct PcktLinkEvent* event) {
	(void) context;
	struct Side* const me = &here.shared->side[here.side];
	struct Side* const other = &here.shared->side[!here.side];
	if (listening) {
		// Wait until nothing more can arrive by the tick: the other far enough on, or done with this frame
		int64_t const frame = atomic_load_explicit(&me->frame, memory_order_relaxed);
		unsigned spins = 0;
		while (atomic_load_explicit(&other->progress, memory_order_acquire) + here.shared->lookahead <= tick &&
			atomic_load_explicit(&other->parked, memory_order_acquire) != frame) {
			relax(&spins);
		}
	}
	return takeEvent(other, tick, event);
}

static void togetherProgress(void* context, uint64_t tick) {
	(void) context;
	atomic_store_explicit(&here.shared->side[here.side].progress, tick, memory_order_release);
}

void linkFrameBegin(void) {
	if (here.shared) {
		struct Side* const me = &here.shared->side[here.side];
		atomic_store_explicit(&me->frame, atomic_load_explicit(&me->frame, memory_order_relaxed) + 1, memory_order_release);
	}
}

void linkFrameEnd(void) {
	if (here.shared) {
		struct Side* const me = &here.shared->side[here.side];
		atomic_store_explicit(&me->parked, atomic_load_explicit(&me->frame, memory_order_relaxed), memory_order_release);
	}
}

// Called in the second copy by the first: its end of the pair
RETRO_API void retro_arq_pckt_together(void* shared, unsigned side) {
	here.shared = shared;
	here.side = side;
	here.separate = false;
	here.link = (struct PcktLink) { NULL, linkLookahead, togetherSend, togetherReceive, togetherProgress };
	pcktSetLink(shared ? &here.link : NULL);
}

// ---- Separate: RetroArch's netplay packets ----

enum { PACKET_BYTES = 3, INBOX = 256 };

static struct {
	retro_environment_t environment;
	retro_netpacket_send_t send;
	retro_netpacket_poll_receive_t poll;
	bool on, connected;
	uint16_t peer;
	struct PcktLinkEvent inbox[INBOX];
	unsigned inHead, inTail;
	uint64_t polledAt;
} net;

static void separateSend(void* context, uint64_t tick, const struct PcktLinkEvent* event) {
	(void) context;
	(void) tick;
	if (!net.send || !net.connected) {
		return;
	}
	uint8_t const packet[PACKET_BYTES] = { event->kind, event->value, event->speed };
	net.send(RETRO_NETPACKET_RELIABLE | RETRO_NETPACKET_FLUSH_HINT, packet, sizeof packet, RETRO_NETPACKET_BROADCAST);
}

static bool separateReceive(void* context, uint64_t tick, bool listening, struct PcktLinkEvent* event) {
	(void) context;
	// Listening, look for packets now and then within the frame as well as between frames
	if (listening && net.poll && net.inHead == net.inTail && tick - net.polledAt >= 64) {
		net.polledAt = tick;
		net.poll();
	}
	if (net.inHead == net.inTail) {
		return false;
	}
	*event = net.inbox[net.inTail++ % INBOX];
	event->arrive = tick; // here now
	return true;
}

static void separateProgress(void* context, uint64_t tick) {
	(void) context;
	if (tick < net.polledAt) {
		net.polledAt = tick; // a state loaded
	}
}

static void RETRO_CALLCONV netStart(uint16_t client, retro_netpacket_send_t send, retro_netpacket_poll_receive_t poll) {
	net.send = send;
	net.poll = poll;
	net.connected = client != 0; // a player who joined has the host; the host waits for one
	net.peer = 0;
	net.inHead = net.inTail = 0;
}

static void RETRO_CALLCONV netReceive(const void* buffer, size_t size, uint16_t client) {
	(void) client;
	if (size != PACKET_BYTES || net.inHead - net.inTail >= INBOX) {
		return;
	}
	const uint8_t* const b = buffer;
	net.inbox[net.inHead++ % INBOX] = (struct PcktLinkEvent) { 0, b[0], b[1], b[2] };
}

static void RETRO_CALLCONV netStop(void) {
	net.send = NULL;
	net.poll = NULL;
	net.connected = false;
}

// The cable joins two: the host and the first who joins
static bool RETRO_CALLCONV netConnected(uint16_t client) {
	if (net.connected) {
		return false;
	}
	net.connected = true;
	net.peer = client;
	return true;
}

static void RETRO_CALLCONV netDisconnected(uint16_t client) {
	if (client == net.peer) {
		net.connected = false;
	}
}

void linkSeparate(retro_environment_t environment, bool on) {
	static const struct retro_netpacket_callback callbacks = {
		netStart, netReceive, netStop, NULL, netConnected, netDisconnected, "arqPCKT link 1",
	};
	if (on == net.on) {
		return;
	}
	net.on = on;
	environment(RETRO_ENVIRONMENT_SET_NETPACKET_INTERFACE, on ? (void*) &callbacks : NULL);
	if (on) {
		here.shared = NULL;
		here.separate = true;
		here.link = (struct PcktLink) { NULL, linkLookahead, separateSend, separateReceive, separateProgress };
		pcktSetLink(&here.link);
	} else if (here.separate) {
		here.separate = false;
		pcktSetLink(NULL);
	}
}

// ---- Together: the second copy ----

#if !defined(_WIN32)
static struct {
	void* lib;
	char libPath[1024 + 64];
	void (*setEnvironment)(retro_environment_t);
	void (*setVideo)(retro_video_refresh_t);
	void (*setAudio)(retro_audio_sample_t);
	void (*setAudioBatch)(retro_audio_sample_batch_t);
	void (*setPoll)(retro_input_poll_t);
	void (*setInput)(retro_input_state_t);
	void (*init)(void);
	void (*deinit)(void);
	bool (*load)(const struct retro_game_info*);
	void (*unload)(void);
	void (*run)(void);
	void (*reset)(void);
	size_t (*stateSize)(void);
	bool (*save)(void*, size_t);
	bool (*restore)(const void*, size_t);
	void (*attach)(void*, unsigned);
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t wake;
	bool go, done, quit, running;
	retro_environment_t environment;
	char saveDir[1024];
	uint32_t* frame;
	unsigned w, h;
	int16_t sound[2 * PCKT_SOUND_FRAMES];
	size_t soundFrames;
	int16_t buttons[16]; // player 2's, as read for this frame
	struct Shared shared;
} pair = { .lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER };

static bool pairEnvironment(unsigned cmd, void* data) {
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
	case RETRO_ENVIRONMENT_SET_MESSAGE:
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		return pair.environment(cmd, data);
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char**) data = pair.saveDir;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable* const v = data;
		if (!strcmp(v->key, "arq_pckt_link_mode")) {
			v->value = "off"; // its link is the first's (retro_arq_pckt_together)
			return true;
		}
		if (!strcmp(v->key, "arq_pckt_eeprom") || !strcmp(v->key, "arq_pckt_rumble")) {
			v->value = !strcmp(v->key, "arq_pckt_eeprom") ? "per_game" : "disabled";
			return true;
		}
		return pair.environment(cmd, data);
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool*) data = false;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return *(const enum retro_pixel_format*) data == RETRO_PIXEL_FORMAT_XRGB8888;
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
	case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
	case RETRO_ENVIRONMENT_SET_VARIABLES:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
	case RETRO_ENVIRONMENT_SET_ROTATION:
		return true;
	}
	return false;
}

static void pairVideo(const void* data, unsigned w, unsigned h, size_t pitch) {
	if (!data || w == 0 || h == 0) {
		return;
	}
	if (w != pair.w || h != pair.h) {
		free(pair.frame);
		pair.frame = malloc((size_t) w * h * sizeof(uint32_t));
		pair.w = pair.frame ? w : 0;
		pair.h = pair.frame ? h : 0;
	}
	for (unsigned y = 0; pair.frame && y < h; ++y) {
		memcpy(pair.frame + (size_t) y * w, (const uint8_t*) data + (size_t) y * pitch, w * sizeof(uint32_t));
	}
}

static void pairAudio(int16_t left, int16_t right) {
	(void) left;
	(void) right;
}

static size_t pairAudioBatch(const int16_t* data, size_t frames) {
	size_t const n = frames < PCKT_SOUND_FRAMES ? frames : PCKT_SOUND_FRAMES;
	memcpy(pair.sound, data, n * 2 * sizeof(int16_t));
	pair.soundFrames = n;
	return frames;
}

static void pairPoll(void) {
}

// Player 2's controller, as read for the frame before it began
static int16_t pairInput(unsigned port, unsigned device, unsigned index, unsigned id) {
	return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 && id < 16 ? pair.buttons[id] : 0;
}

static void* pairThread(void* unused) {
	(void) unused;
	pthread_mutex_lock(&pair.lock);
	for (;;) {
		while (!pair.go && !pair.quit) {
			pthread_cond_wait(&pair.wake, &pair.lock);
		}
		if (pair.quit) {
			break;
		}
		pair.go = false;
		pthread_mutex_unlock(&pair.lock);
		pair.soundFrames = 0;
		pair.run();
		pthread_mutex_lock(&pair.lock);
		pair.done = true;
		pthread_cond_broadcast(&pair.wake);
	}
	pthread_mutex_unlock(&pair.lock);
	return NULL;
}

static void resetShared(void) {
	for (int i = 0; i < 2; i++) {
		struct Side* const s = &pair.shared.side[i];
		atomic_store(&s->progress, 0);
		atomic_store(&s->head, 0);
		atomic_store(&s->tail, 0);
		atomic_store(&s->frame, 0);
		atomic_store(&s->parked, -1);
	}
}

void togetherStop(void) {
	if (pair.running) {
		pthread_mutex_lock(&pair.lock);
		pair.quit = true;
		pthread_cond_broadcast(&pair.wake);
		pthread_mutex_unlock(&pair.lock);
		pthread_join(pair.thread, NULL);
		pair.unload();
		pair.deinit();
		pair.running = false;
	}
	if (pair.lib) {
		dlclose(pair.lib);
		pair.lib = NULL;
		unlink(pair.libPath);
	}
	if (here.shared == &pair.shared) {
		retro_arq_pckt_together(NULL, 0);
	}
	free(pair.frame);
	pair.frame = NULL;
	pair.w = pair.h = 0;
}

static bool copyFile(const char* from, const char* to) {
	FILE* const in = fopen(from, "rb");
	FILE* const out = in ? fopen(to, "wb") : NULL;
	bool ok = in && out;
	char buffer[65536];
	size_t n;
	while (ok && (n = fread(buffer, 1, sizeof buffer, in)) > 0) {
		ok = fwrite(buffer, 1, n, out) == n;
	}
	if (in) {
		fclose(in);
	}
	if (out && fclose(out) != 0) {
		ok = false;
	}
	return ok;
}

bool togetherStart(retro_environment_t environment, const struct retro_game_info* game, const char* saveDir,
	uint64_t lookahead, char* error, size_t errorSize) {
	Dl_info self;
	if (!dladdr((void*) retro_run, &self) || !self.dli_fname) {
		snprintf(error, errorSize, "can't find this core's library");
		return false;
	}
	if (!strstr(self.dli_fname, ".so") && !strstr(self.dli_fname, ".dylib")) {
		snprintf(error, errorSize, "it needs the libretro core (a standalone app can't load a second copy of itself)");
		return false;
	}
	pair.environment = environment;
	snprintf(pair.saveDir, sizeof pair.saveDir, "%s", saveDir);
	// A copy of the library, somewhere it can be loaded from: a temporary folder, or beside the core
	// (Android's cores are in the app's own storage, where libraries load)
	char coreDir[1024];
	snprintf(coreDir, sizeof coreDir, "%s", self.dli_fname);
	char* const slash = strrchr(coreDir, '/');
	if (slash) {
		*slash = 0;
	}
	const char* const places[] = { getenv("TMPDIR"), "/tmp", slash ? coreDir : NULL, saveDir };
	for (size_t i = 0; i < sizeof places / sizeof *places && !pair.lib; ++i) {
		if (!places[i] || !*places[i]) {
			continue;
		}
		snprintf(pair.libPath, sizeof pair.libPath, "%s/arqpckt-together-%ld.so", places[i], (long) getpid());
		if (copyFile(self.dli_fname, pair.libPath)) {
			pair.lib = dlopen(pair.libPath, RTLD_NOW | RTLD_LOCAL);
			if (!pair.lib) {
				unlink(pair.libPath);
			}
		}
	}
	if (!pair.lib) {
		snprintf(error, errorSize, "can't load a second copy of the core");
		return false;
	}
#define PAIR_FUNCTION(field, name) *(void**) &pair.field = dlsym(pair.lib, name)
	PAIR_FUNCTION(setEnvironment, "retro_set_environment");
	PAIR_FUNCTION(setVideo, "retro_set_video_refresh");
	PAIR_FUNCTION(setAudio, "retro_set_audio_sample");
	PAIR_FUNCTION(setAudioBatch, "retro_set_audio_sample_batch");
	PAIR_FUNCTION(setPoll, "retro_set_input_poll");
	PAIR_FUNCTION(setInput, "retro_set_input_state");
	PAIR_FUNCTION(init, "retro_init");
	PAIR_FUNCTION(deinit, "retro_deinit");
	PAIR_FUNCTION(load, "retro_load_game");
	PAIR_FUNCTION(unload, "retro_unload_game");
	PAIR_FUNCTION(run, "retro_run");
	PAIR_FUNCTION(reset, "retro_reset");
	PAIR_FUNCTION(stateSize, "retro_serialize_size");
	PAIR_FUNCTION(save, "retro_serialize");
	PAIR_FUNCTION(restore, "retro_unserialize");
	PAIR_FUNCTION(attach, "retro_arq_pckt_together");
#undef PAIR_FUNCTION
	if (!pair.setEnvironment || !pair.setVideo || !pair.setAudio || !pair.setAudioBatch || !pair.setPoll ||
		!pair.setInput || !pair.init || !pair.deinit || !pair.load || !pair.unload || !pair.run || !pair.reset ||
		!pair.stateSize || !pair.save || !pair.restore || !pair.attach) {
		togetherStop();
		snprintf(error, errorSize, "the core's copy lacks a function");
		return false;
	}
	resetShared();
	pair.shared.lookahead = lookahead;
	pair.setEnvironment(pairEnvironment);
	pair.setVideo(pairVideo);
	pair.setAudio(pairAudio);
	pair.setAudioBatch(pairAudioBatch);
	pair.setPoll(pairPoll);
	pair.setInput(pairInput);
	pair.init();
	pair.attach(&pair.shared, 1);
	if (!pair.load(game)) {
		pair.deinit();
		togetherStop();
		snprintf(error, errorSize, "the second console couldn't start the game");
		return false;
	}
	pair.go = pair.done = pair.quit = false;
	if (pthread_create(&pair.thread, NULL, pairThread, NULL) != 0) {
		pair.unload();
		pair.deinit();
		togetherStop();
		snprintf(error, errorSize, "can't start the second console's thread");
		return false;
	}
	pair.running = true;
	retro_arq_pckt_together(&pair.shared, 0);
	return true;
}

bool togetherRunning(void) {
	return pair.running;
}

void togetherFrameStart(const int16_t buttons[16]) {
	if (!pair.running) {
		return;
	}
	memcpy(pair.buttons, buttons, sizeof pair.buttons);
	pthread_mutex_lock(&pair.lock);
	pair.go = true;
	pair.done = false;
	pthread_cond_broadcast(&pair.wake);
	pthread_mutex_unlock(&pair.lock);
}

void togetherFrameEnd(void) {
	if (!pair.running) {
		return;
	}
	pthread_mutex_lock(&pair.lock);
	while (!pair.done) {
		pthread_cond_wait(&pair.wake, &pair.lock);
	}
	pthread_mutex_unlock(&pair.lock);
}

const uint32_t* togetherPicture(unsigned* w, unsigned* h) {
	*w = pair.w;
	*h = pair.h;
	return pair.frame;
}

const int16_t* togetherSound(size_t* frames) {
	*frames = pair.soundFrames;
	return pair.sound;
}

void togetherReset(void) {
	if (pair.running) {
		pair.reset();
		resetShared();
	}
}

// A state: the second console's, then what's on the cable
size_t togetherStateSize(void) {
	return pair.running ? 4 + pair.stateSize() + 2 * (4 + QUEUE * sizeof(struct PcktLinkEvent)) : 0;
}

bool togetherSave(uint8_t* data) {
	uint32_t const size = (uint32_t) pair.stateSize();
	memcpy(data, &size, 4);
	if (!pair.save(data + 4, size)) {
		return false;
	}
	data += 4 + size;
	for (int i = 0; i < 2; i++) {
		struct Side* const s = &pair.shared.side[i];
		uint32_t const tail = atomic_load(&s->tail), count = atomic_load(&s->head) - tail;
		memcpy(data, &count, 4);
		memset(data + 4, 0, QUEUE * sizeof(struct PcktLinkEvent));
		for (uint32_t k = 0; k < count; k++) {
			memcpy(data + 4 + k * sizeof(struct PcktLinkEvent), &s->events[(tail + k) % QUEUE], sizeof(struct PcktLinkEvent));
		}
		data += 4 + QUEUE * sizeof(struct PcktLinkEvent);
	}
	return true;
}

bool togetherLoad(const uint8_t* data, size_t size) {
	uint32_t pairSize;
	if (size < togetherStateSize()) {
		return false;
	}
	memcpy(&pairSize, data, 4);
	if (pairSize != pair.stateSize() || !pair.restore(data + 4, pairSize)) {
		return false;
	}
	data += 4 + pairSize;
	resetShared();
	for (int i = 0; i < 2; i++) {
		struct Side* const s = &pair.shared.side[i];
		uint32_t count;
		memcpy(&count, data, 4);
		count = count > QUEUE ? QUEUE : count;
		for (uint32_t k = 0; k < count; k++) {
			memcpy(&s->events[k], data + 4 + k * sizeof(struct PcktLinkEvent), sizeof(struct PcktLinkEvent));
		}
		atomic_store(&s->head, count);
		data += 4 + QUEUE * sizeof(struct PcktLinkEvent);
	}
	return true;
}
#else
void togetherStop(void) {
}
bool togetherStart(retro_environment_t environment, const struct retro_game_info* game, const char* saveDir,
	uint64_t lookahead, char* error, size_t errorSize) {
	(void) environment;
	(void) game;
	(void) saveDir;
	(void) lookahead;
	snprintf(error, errorSize, "Together isn't in Windows builds yet");
	return false;
}
bool togetherRunning(void) {
	return false;
}
void togetherFrameStart(const int16_t buttons[16]) {
	(void) buttons;
}
void togetherFrameEnd(void) {
}
const uint32_t* togetherPicture(unsigned* w, unsigned* h) {
	*w = *h = 0;
	return NULL;
}
const int16_t* togetherSound(size_t* frames) {
	*frames = 0;
	return NULL;
}
void togetherReset(void) {
}
size_t togetherStateSize(void) {
	return 0;
}
bool togetherSave(uint8_t* data) {
	(void) data;
	return false;
}
bool togetherLoad(const uint8_t* data, size_t size) {
	(void) data;
	(void) size;
	return false;
}
#endif
