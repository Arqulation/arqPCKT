/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ws/ws.h"

#include <string.h>

// ares's ws/apu, its default mode: 128 clocks at a time, a sample at the start of each.

#define A (ws.m.apu)

// The four wavetable channels: a 32-sample wave each, stepped when the period counts round to the pitch

static inline void tick(struct WsChannel* c) {
	if (c->enable) {
		c->period = (c->period - 1) & 0x7ff;
		if (c->period == c->pitch) {
			c->period = 0;
			c->sampleOffset = (c->sampleOffset + 1) & 31;
		}
	}
}

// Not ares's way, with its result: n ticks at once, the times the period came round returned
static unsigned ticks(struct WsChannel* c, unsigned n) {
	if (!c->enable || !n) {
		return 0;
	}
	if (c->pitch > 0x7ff) { // (a state's: it never matches)
		c->period = (uint16_t) ((c->period - n) & 0x7ff);
		return 0;
	}
	unsigned first = (c->period - c->pitch) & 0x7ff; // ticks to the first match
	first = first ? first : 0x800;
	if (first > n) {
		c->period = (uint16_t) ((c->period - n) & 0x7ff);
		return 0;
	}
	unsigned cycle = (0x800 - c->pitch) & 0x7ff; // from 0 to the next
	cycle = cycle ? cycle : 0x800;
	unsigned const matches = 1 + (n - first) / cycle;
	c->period = (uint16_t) ((0x800 - (n - first) % cycle) & 0x7ff);
	c->sampleOffset = (uint8_t) ((c->sampleOffset + matches) & 31);
	return matches;
}

static unsigned sample(unsigned channel, unsigned index) {
	if (A.seqDbgChForce4) {
		return 4;
	}
	if (A.seqDbgChForce2) {
		return 2;
	}
	uint8_t const data = wsIramRead((uint16_t) ((A.waveBase << 6) + ((channel - 1) << 4) + (index >> 1)));
	return index & 1 ? data >> 4 : data & 15;
}

static bool sequencerHeld(void) {
	return A.seqDbgHold || A.seqDbgOutputForce55;
}

static void add(unsigned left, unsigned right) {
	A.outputLeft = (A.outputLeft + left) & 0x3ff;
	A.outputRight = (A.outputRight + right) & 0x3ff;
}

static void channelOutput(unsigned channel, const struct WsChannel* c) {
	if (sequencerHeld()) {
		return;
	}
	unsigned const s = sample(channel, c->sampleOffset);
	add(s * c->volumeLeft, s * c->volumeRight);
}

static void channel2Output(void) {
	if (sequencerHeld()) {
		return;
	}
	if (A.voice) {
		// The voice: the volume register as an 8-bit sample, whole or halved to each side
		unsigned const volume = (unsigned) (A.ch2.volumeLeft << 4 | A.ch2.volumeRight) & 0xff;
		add(A.voiceEnableLeftFull ? volume : A.voiceEnableLeftHalf ? volume >> 1 : 0,
			A.voiceEnableRightFull ? volume : A.voiceEnableRightHalf ? volume >> 1 : 0);
	} else {
		channelOutput(2, &A.ch2);
	}
}

static void channel3Sweep(void) {
	if (A.sweep && --A.sweepCounter < 0) {
		A.sweepCounter = A.sweepTime;
		A.ch3.pitch = (uint16_t) ((A.ch3.pitch + A.sweepValue) & 0x7ff);
	}
}

static void channel4Tick(void) {
	struct WsChannel* const c = &A.ch4;
	if (c->enable) {
		c->period = (c->period - 1) & 0x7ff;
		if (c->period == c->pitch) {
			c->period = 0;
			c->sampleOffset = (c->sampleOffset + 1) & 31;
			if (A.noiseUpdate && !A.seqDbgNoise) {
				static const unsigned taps[8] = { 14, 10, 13, 4, 8, 6, 9, 11 };
				unsigned const tap = taps[A.noiseMode & 7];
				A.noiseOutput = (1 ^ (A.noiseLfsr >> 7) ^ (A.noiseLfsr >> tap)) & 1;
				A.noiseLfsr = (uint16_t) ((A.noiseLfsr << 1 | A.noiseOutput) & 0x7fff);
			}
		}
	}
}

static void channel4Output(void) {
	if (sequencerHeld()) {
		return;
	}
	unsigned const s = A.noise ? (A.noiseOutput ? 15 : 0) : sample(4, A.ch4.sampleOffset);
	add(s * A.ch4.volumeLeft, s * A.ch4.volumeRight);
}

// Hyper Voice (channel5.cpp)

static void hyperWrite(uint8_t data) {
	if (A.hyper.channel) {
		A.hyper.right = data;
		A.hyper.rightChanged = 1;
	} else {
		A.hyper.left = data;
		A.hyper.leftChanged = 1;
	}
}

static void hyperDmaWrite(uint8_t data) {
	if (A.hyper.mode == 0) {
		hyperWrite(data);
		A.hyper.channel ^= 1;
	}
	if (A.hyper.mode == 1 || A.hyper.mode == 3) {
		A.hyper.channel = 0;
		hyperWrite(data);
	}
	if (A.hyper.mode == 2 || A.hyper.mode == 3) {
		A.hyper.channel = 1;
		hyperWrite(data);
	}
}

static int16_t hyperScale(uint8_t data) {
	int const sample = (int8_t) data;
	unsigned const volume = A.hyper.volume & 3;
	if (!volume) {
		return (int16_t) (sample * 256);
	}
	switch (A.hyper.scale & 3) {
	case 0: return (int16_t) (data << (8 - volume));
	case 1: return (int16_t) ((data << (8 - volume)) - (0x10000 >> volume));
	case 2: return (int16_t) (sample * (1 << (8 - volume)));
	default: return (int16_t) (sample * 256);
	}
}

static void hyperRunOutput(void) {
	static const uint32_t divisors[8] = { 1, 2, 3, 4, 5, 6, 8, 12 };
	if (++A.hyper.clock < divisors[A.hyper.speed & 7]) {
		return;
	}
	A.hyper.clock = 0;
	if (A.hyper.leftChanged) {
		A.hyper.outLeft = hyperScale(A.hyper.left);
		A.hyper.leftChanged = 0;
	}
	if (A.hyper.rightChanged) {
		A.hyper.outRight = hyperScale(A.hyper.right);
		A.hyper.rightChanged = 0;
	}
}

// The sound DMA (the Color's), feeding channel 2's volume (the voice) or Hyper Voice

static void dmaRun(void) {
	if (!A.dma.enable) {
		return;
	}
	if (A.dma.rate == 0 && ++A.dma.clock < 6) { // 4000 Hz
		return;
	}
	if (A.dma.rate == 1 && ++A.dma.clock < 4) { // 6000 Hz
		return;
	}
	if (A.dma.rate == 2 && ++A.dma.clock < 2) { // 12000 Hz
		return;
	}
	A.dma.clock = 0; // 24000 Hz runs always
	uint8_t data = 0;
	if (!A.dma.hold) {
		data = wsBusRead(A.dma.source);
		A.dma.source = (A.dma.source + (A.dma.direction ? 0xfffff : 1)) & 0xfffff;
	}
	if (A.dma.target == 0) {
		A.ch2.volumeRight = data & 15;
		A.ch2.volumeLeft = data >> 4;
	} else {
		hyperDmaWrite(data);
	}
	if (A.dma.hold) {
		return;
	}
	A.dma.length = (A.dma.length - 1) & 0xfffff;
	if (A.dma.length) {
		return;
	}
	if (A.dma.loop) {
		A.dma.source = A.dma.stateSource;
		A.dma.length = A.dma.stateLength;
	} else {
		A.dma.enable = 0;
	}
}

static void sequencerClear(void) {
	A.outputLeft = A.outputRight = 0;
	if (A.seqDbgOutputForce55) {
		A.outputLeft = A.outputRight = 0x55;
	}
}

// The sample: through the headphones in stereo with Hyper Voice, or the speaker's mono mix, at the master
// volume (three steps on the mono SoC, four on the Color's), then ares's filter
static void output(void) {
	bool const enable = A.headphonesConnected ? A.headphonesEnable : A.speakerEnable;
	double left = 0, right = 0;
	if (enable) {
		int32_t l = A.outputLeft, r = A.outputRight;
		if (A.headphonesConnected) {
			l = (int16_t) (l << 5);
			r = (int16_t) (r << 5);
			if (A.hyper.enable) {
				l += A.hyper.outLeft;
				r += A.hyper.outRight;
			}
		} else {
			l = r = (((l + r) >> (A.speakerShift & 3)) & 0xff) << 7;
		}
		double const amplitude = 1.0 / (ws.soc == WS_ASWAN ? 2.0 : 3.0) * A.masterVolume;
		left = l / 32768.0 * amplitude;
		right = r / 32768.0 * amplitude;
	}
	// ares's stream adds 1e-25 against denormals before its filters
	double* const z = ws.m.filter;
	z[0] = (left + 1e-25) * ws.filterA0 + z[0] * ws.filterB1;
	z[1] = (right + 1e-25) * ws.filterA0 + z[1] * ws.filterB1;
	if (ws.soundFrames < WS_SOUND_MAX) {
		for (int c = 0; c < 2; c++) {
			double const v = z[c] * 32768.0;
			ws.sound[2 * ws.soundFrames + c] = (int16_t) (v >= 32767.0 ? 32767 : v <= -32768.0 ? -32768 : v);
		}
		ws.soundFrames++;
	}
}

void wsApuRun(void) {
	dmaRun();
	sequencerClear();
	if (A.seqDbgSweepClock) {
		for (unsigned s = 0; s < 128; s++) {
			tick(&A.ch1);
			tick(&A.ch2);
			tick(&A.ch3);
			A.sweepClock = (A.sweepClock + 1) & 0x1fff;
			channel3Sweep();
			channel4Tick();
		}
	} else {
		// The channels don't affect each other in a tick, so each takes its 128 at once; channel 3 up to the
		// sweep's tick (if it's among them), the sweep, then the rest
		ticks(&A.ch1, 128);
		ticks(&A.ch2, 128);
		unsigned const toSweep = (0x2000 - A.sweepClock) & 0x1fff; // (0: 8192)
		if (toSweep && toSweep <= 128) {
			ticks(&A.ch3, toSweep);
			channel3Sweep();
			ticks(&A.ch3, 128 - toSweep);
		} else {
			ticks(&A.ch3, 128);
		}
		A.sweepClock = (A.sweepClock + 128) & 0x1fff;
		unsigned const matches = ticks(&A.ch4, 128);
		if (A.noiseUpdate && !A.seqDbgNoise) {
			static const unsigned taps[8] = { 14, 10, 13, 4, 8, 6, 9, 11 };
			unsigned const tap = taps[A.noiseMode & 7];
			for (unsigned m = 0; m < matches; m++) {
				A.noiseOutput = (1 ^ (A.noiseLfsr >> 7) ^ (A.noiseLfsr >> tap)) & 1;
				A.noiseLfsr = (uint16_t) ((A.noiseLfsr << 1 | A.noiseOutput) & 0x7fff);
			}
		}
	}
	hyperRunOutput();
	if (A.ch1.enable) {
		channelOutput(1, &A.ch1);
	}
	if (A.ch2.enable || A.voice) {
		channel2Output();
	}
	if (A.ch3.enable) {
		channelOutput(3, &A.ch3);
	}
	if (A.ch4.enable) {
		channel4Output();
	}
	output();
	ws.m.clock[WS_APU] += 128 * ws.scalar[WS_APU];
}

void wsApuPower(void) {
	memset(&A, 0, sizeof A);
	A.headphonesConnected = 1; // ares's Headphones setting, on by default
	A.masterVolume = ws.soc == WS_ASWAN ? 2 : 3;
}

// io.cpp

uint8_t wsApuReadIO(uint8_t port) {
	unsigned data = 0;
	switch (port) {
	case 0x4a: case 0x4b: case 0x4c: // SDMA_SRC
		if (wsColor()) {
			data = A.dma.source >> 8 * (port - 0x4a);
		}
		break;
	case 0x4e: case 0x4f: case 0x50: // SDMA_LEN
		if (wsColor()) {
			data = A.dma.length >> 8 * (port - 0x4e);
		}
		break;
	case 0x52: // SDMA_CTRL
		if (wsColor()) {
			data = A.dma.rate | A.dma.hold << 2 | A.dma.loop << 3 | A.dma.target << 4 | A.dma.direction << 6 |
				A.dma.enable << 7;
		}
		break;
	case 0x6a: // SND_HYPER_CTRL
		if (wsColor()) {
			data = A.hyper.volume | A.hyper.scale << 2 | A.hyper.speed << 4 | A.hyper.enable << 7;
		}
		break;
	case 0x6b: // SND_HYPER_CHAN_CTRL
		if (wsColor()) {
			data = A.hyper.unknown | A.hyper.mode << 5;
		}
		break;
	case 0x80: case 0x81: data = A.ch1.pitch >> 8 * (port - 0x80); break;
	case 0x82: case 0x83: data = A.ch2.pitch >> 8 * (port - 0x82); break;
	case 0x84: case 0x85: data = A.ch3.pitch >> 8 * (port - 0x84); break;
	case 0x86: case 0x87: data = A.ch4.pitch >> 8 * (port - 0x86); break;
	case 0x88: data = A.ch1.volumeRight | A.ch1.volumeLeft << 4; break;
	case 0x89: data = A.ch2.volumeRight | A.ch2.volumeLeft << 4; break;
	case 0x8a: data = A.ch3.volumeRight | A.ch3.volumeLeft << 4; break;
	case 0x8b: data = A.ch4.volumeRight | A.ch4.volumeLeft << 4; break;
	case 0x8c: data = (uint8_t) A.sweepValue; break;
	case 0x8d: data = A.sweepTime; break;
	case 0x8e: data = A.noiseMode | A.noiseUpdate << 4; break; // the reset bit reads 0
	case 0x8f: data = A.waveBase; break;
	case 0x90: // SND_CTRL
		data = A.ch1.enable | A.ch2.enable << 1 | A.ch3.enable << 2 | A.ch4.enable << 3 | A.voice << 5 |
			A.sweep << 6 | A.noise << 7;
		break;
	case 0x91: // SND_OUTPUT
		data = A.speakerEnable | A.speakerShift << 1 | A.headphonesEnable << 3 | A.headphonesConnected << 7;
		break;
	case 0x92: case 0x93: data = A.noiseLfsr >> 8 * (port - 0x92); break; // SND_RANDOM
	case 0x94: // SND_VOICE_CTRL
		data = A.voiceEnableRightHalf | A.voiceEnableRightFull << 1 | A.voiceEnableLeftHalf << 2 |
			A.voiceEnableLeftFull << 3;
		break;
	case 0x95:
		data = A.seqDbgHold | A.seqDbgSweepClock << 1 | A.seqDbgNoise << 2 | A.seqDbgUnknown << 4 |
			A.seqDbgOutputForce55 << 5 | A.seqDbgChForce2 << 6 | A.seqDbgChForce4 << 7;
		break;
	case 0x96: case 0x97: data = A.outputRight >> 8 * (port - 0x96); break; // SND_OUT_R
	case 0x98: case 0x99: data = A.outputLeft >> 8 * (port - 0x98); break;  // SND_OUT_L
	case 0x9a: case 0x9b: // SND_OUT_M
		data = ((A.outputLeft + A.outputRight) & 0x7ff) >> 8 * (port - 0x9a);
		break;
	case 0x9e: // SND_VOLUME
		if (ws.soc != WS_ASWAN) {
			data = A.masterVolume;
		}
		break;
	default:
		break;
	}
	return (uint8_t) data;
}

static void setByte16(uint16_t* word, unsigned n, uint8_t data) {
	*word = (uint16_t) ((*word & ~(0xffu << 8 * n)) | (unsigned) data << 8 * n);
}

static void setByte20(uint32_t* word, unsigned n, uint8_t data) {
	*word = ((*word & ~(0xffu << 8 * n)) | (uint32_t) data << 8 * n) & 0xfffff;
}

void wsApuWriteIO(uint8_t port, uint8_t data) {
	switch (port) {
	case 0x4a: case 0x4b: case 0x4c: // SDMA_SRC
		if (wsColor()) {
			setByte20(&A.dma.source, port - 0x4au, data);
			setByte20(&A.dma.stateSource, port - 0x4au, data);
		}
		break;
	case 0x4e: case 0x4f: case 0x50: // SDMA_LEN
		if (wsColor()) {
			setByte20(&A.dma.length, port - 0x4eu, data);
			setByte20(&A.dma.stateLength, port - 0x4eu, data);
		}
		break;
	case 0x52: // SDMA_CTRL
		if (wsColor()) {
			A.dma.rate = data & 3;
			A.dma.hold = data >> 2 & 1;
			A.dma.loop = data >> 3 & 1;
			A.dma.target = data >> 4 & 1;
			A.dma.direction = data >> 6 & 1;
			A.dma.enable = data >> 7;
		}
		break;
	case 0x64: case 0x65: // Hyper Voice's output, set directly
		if (wsColor()) {
			uint16_t v = (uint16_t) A.hyper.outLeft;
			setByte16(&v, port - 0x64u, data);
			A.hyper.outLeft = (int16_t) v;
		}
		break;
	case 0x66: case 0x67:
		if (wsColor()) {
			uint16_t v = (uint16_t) A.hyper.outRight;
			setByte16(&v, port - 0x66u, data);
			A.hyper.outRight = (int16_t) v;
		}
		break;
	case 0x69:
		if (wsColor()) {
			hyperWrite(data);
			A.hyper.channel ^= 1;
		}
		break;
	case 0x6a: // SND_HYPER_CTRL
		if (wsColor()) {
			A.hyper.volume = data & 3;
			A.hyper.scale = data >> 2 & 3;
			A.hyper.speed = data >> 4 & 7;
			A.hyper.enable = data >> 7;
		}
		break;
	case 0x6b: // SND_HYPER_CHAN_CTRL
		if (wsColor()) {
			A.hyper.unknown = data & 15;
			A.hyper.mode = data >> 5 & 3;
		}
		break;
	case 0x80: case 0x81: setByte16(&A.ch1.pitch, port - 0x80u, data); A.ch1.pitch &= 0x7ff; break;
	case 0x82: case 0x83: setByte16(&A.ch2.pitch, port - 0x82u, data); A.ch2.pitch &= 0x7ff; break;
	case 0x84: case 0x85: setByte16(&A.ch3.pitch, port - 0x84u, data); A.ch3.pitch &= 0x7ff; break;
	case 0x86: case 0x87: setByte16(&A.ch4.pitch, port - 0x86u, data); A.ch4.pitch &= 0x7ff; break;
	case 0x88: A.ch1.volumeRight = data & 15; A.ch1.volumeLeft = data >> 4; break;
	case 0x89: A.ch2.volumeRight = data & 15; A.ch2.volumeLeft = data >> 4; break;
	case 0x8a: A.ch3.volumeRight = data & 15; A.ch3.volumeLeft = data >> 4; break;
	case 0x8b: A.ch4.volumeRight = data & 15; A.ch4.volumeLeft = data >> 4; break;
	case 0x8c: A.sweepValue = (int8_t) data; break;
	case 0x8d: A.sweepTime = data & 31; break;
	case 0x8e: // SND_NOISE
		A.noiseMode = data & 7;
		A.noiseUpdate = data >> 4 & 1;
		if (data & 8) {
			A.noiseLfsr = 0;
		}
		break;
	case 0x8f: A.waveBase = data; break;
	case 0x90: // SND_CTRL
		A.ch1.enable = data & 1;
		A.ch2.enable = data >> 1 & 1;
		A.ch3.enable = data >> 2 & 1;
		A.ch4.enable = data >> 3 & 1;
		A.voice = data >> 5 & 1;
		A.sweep = data >> 6 & 1;
		A.noise = data >> 7;
		break;
	case 0x91: // SND_OUTPUT
		A.speakerEnable = data & 1;
		A.speakerShift = data >> 1 & 3;
		A.headphonesEnable = data >> 3 & 1;
		break;
	case 0x94: // SND_VOICE_CTRL
		A.voiceEnableRightHalf = data & 1;
		A.voiceEnableRightFull = data >> 1 & 1;
		A.voiceEnableLeftHalf = data >> 2 & 1;
		A.voiceEnableLeftFull = data >> 3 & 1;
		break;
	case 0x95:
		A.seqDbgHold = data & 1;
		A.seqDbgSweepClock = data >> 1 & 1;
		A.seqDbgNoise = data >> 2 & 3;
		A.seqDbgUnknown = data >> 4 & 1;
		A.seqDbgOutputForce55 = data >> 5 & 1;
		A.seqDbgChForce2 = data >> 6 & 1;
		A.seqDbgChForce4 = data >> 7;
		break;
	case 0x9e: // SND_VOLUME
		if (ws.soc != WS_ASWAN) {
			A.masterVolume = data & 3;
		}
		break;
	default:
		break;
	}
}
