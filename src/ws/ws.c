/* Copyright (c) 2004-2025 ares team, Near et al
 * Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Ported from ares (ISC); see LICENSES/ISC-ares.txt. */
#include "ws/ws.h"
#include "link.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// ares's ws/system, ws/memory and ws/cpu, mia's reading of the footer (mia/medium/wonderswan.cpp), and
// ares's scheduler (ares/scheduler), for the WonderSwan.
//
// ares runs each part as a thread with a 64-bit clock: a step adds the clocks times the part's scalar
// (2^63 - 1 over its frequency), and a part that got ahead hands over to one behind. Each part starts at
// its place in the scheduler's list (uniqueID), so no two are ever level. The CPU, after each step, runs
// every other part, in the list's order, that is behind it; a part, once running, goes on until it is
// past the CPU. Here each part's turn is a function (its loop's body from just after one step to the end
// of the next), and the clocks, scalars and list are ares's, so every part sees the others as it would
// in ares. A frame ends in the middle of the display's turn, as in ares; ares then polls the buttons
// before the rest of that turn and of the CPU's instruction, where this finishes them and polls the
// buttons at the next frame's start (the newest buttons, a frame sooner than ares would see them).

struct Ws ws;

static void wsStep(unsigned clocks);
static unsigned cpuWidth(uint32_t address);
static unsigned cpuSpeed(uint32_t address);
static uint8_t busRead(uint32_t address);
static void busWrite(uint32_t address, uint8_t data);
static unsigned ioWidth(uint16_t port);
static unsigned ioSpeed(uint16_t port);
static uint8_t busReadIO(uint16_t port);
static void busWriteIO(uint16_t port, uint8_t data);

#define v30 (ws.m.cpu)
#define V30_STEP(clocks) wsStep(clocks)
#define V30_WIDTH(address) cpuWidth(address)
#define V30_SPEED(address) cpuSpeed(address)
#define V30_READ(address) busRead(address)
#define V30_WRITE(address, data) busWrite(address, data)
#define V30_IOWIDTH(port) ioWidth(port)
#define V30_IOSPEED(port) ioSpeed(port)
#define V30_IN(port) busReadIO(port)
#define V30_OUT(port, data) busWriteIO(port, data)
#define V30_ASWAN (ws.soc == WS_ASWAN)
#include "v30.inc"

// The scheduler

static void serialRun(void);

static void updateNext(void) {
	uint64_t next = UINT64_MAX;
	for (unsigned i = 0; i < ws.threads; i++) {
		unsigned const t = ws.order[i];
		if (t != WS_CPU && ws.m.clock[t] < next) {
			next = ws.m.clock[t];
		}
	}
	ws.next = next;
}

// ares's Scheduler::exit: every clock less the least (each less its uniqueID), so none overflows
static void reduce(void) {
	uint64_t least = UINT64_MAX;
	for (unsigned i = 0; i < ws.threads; i++) {
		uint64_t const c = ws.m.clock[ws.order[i]] - i;
		if (c < least) {
			least = c;
		}
	}
	for (unsigned i = 0; i < ws.threads; i++) {
		ws.m.clock[ws.order[i]] -= least;
	}
	updateNext();
}

static void catchUp(void) {
	for (unsigned i = 0; i < ws.threads; i++) {
		unsigned const t = ws.order[i];
		// The CPU's clock is read afresh each time: a frame's end lowers every clock
		if (t == WS_CPU || ws.m.clock[t] >= ws.m.clock[WS_CPU]) {
			continue;
		}
		do {
			switch (t) {
			case WS_RTC: wsRtcRun(); break;
			case WS_KARNAK: wsKarnakRun(); break;
			case WS_PPU: wsPpuRun(); break;
			case WS_APU: wsApuRun(); break;
			default: serialRun(); break;
			}
		} while (ws.m.clock[t] <= ws.m.clock[WS_CPU]);
	}
	updateNext();
}

static void wsStep(unsigned clocks) {
	ws.m.clock[WS_CPU] += (uint64_t) clocks * ws.scalar[WS_CPU];
	if (ws.m.clock[WS_CPU] > ws.next) {
		catchUp();
	}
}

// Memory

bool wsColor(void) {
	return ws.m.mode & 4;
}

uint8_t wsIramRead(uint16_t address) {
	if (address >= ws.iramSize) {
		return 0x90;
	}
	return ws.m.iram[address & (ws.iramSize - 1)];
}

static uint8_t busRead(uint32_t address) {
	if (!ws.m.io.cartridgeEnable && address >= 0x100000 - ws.bootSize) {
		return ws.boot[address & (ws.bootSize - 1)];
	}
	switch (address >> 16) {
	case 0:
		if ((address & 0xc000) && !wsColor()) {
			return 0x90;
		}
		return wsIramRead((uint16_t) address);
	case 1:
		return wsCartReadRam(address);
	default:
		if (ws.m.io.cartridgeRomWidth != ws.wordWidth) {
			if (ws.wordWidth) {
				return wsCartReadRom(address & ~1u);
			}
			return (address & 1) ? (uint8_t) (ws.m.cart.openbus >> 8) : wsCartReadRom(address);
		}
		return wsCartReadRom(address);
	}
}

uint8_t wsBusRead(uint32_t address) {
	return busRead(address & 0xfffff);
}

static void busWrite(uint32_t address, uint8_t data) {
	if (!ws.m.io.cartridgeEnable && address >= 0x100000 - ws.bootSize) {
		return; // the boot ROM
	}
	switch (address >> 16) {
	case 0:
		if ((address & 0xc000) && !wsColor()) {
			return;
		}
		if ((address & 0xffff) < ws.iramSize) {
			ws.m.iram[address & (ws.iramSize - 1)] = data;
		}
		return;
	case 1:
		wsCartWriteRam(address, data);
		return;
	default:
		return; // the SoC blocks writes to the ROM
	}
}

static unsigned cpuWidth(uint32_t address) {
	switch (address >> 16) {
	case 0: return V30_WORD;
	case 1: return V30_BYTE;
	default: return ws.m.io.cartridgeRomWidth ? V30_WORD : V30_BYTE;
	}
}

static unsigned cpuSpeed(uint32_t address) {
	switch (address >> 16) {
	case 0: return 1;
	case 1: return (ws.m.io.cartridgeSramWait || ws.soc == WS_ASWAN) ? 2 : 1;
	default: return ws.m.io.cartridgeRomWait ? 2 : 1;
	}
}

static unsigned ioWidth(uint16_t port) {
	return port >= 0xc0 && port <= 0xff ? V30_BYTE : V30_WORD;
}

static unsigned ioSpeed(uint16_t port) {
	if (port >= 0xc0 && port <= 0xff) {
		return (ws.m.io.cartridgeIoWait || ws.soc == WS_ASWAN) ? 2 : 1;
	}
	return 1;
}

// The ports: which part answers each, as ares maps them at power on

enum { DEV_NONE, DEV_SYSTEM, DEV_CPU, DEV_PPU, DEV_APU, DEV_CART, DEV_SERIAL };
static uint8_t portMap[256];

static void mapPorts(unsigned device, unsigned lo, unsigned hi) {
	for (unsigned port = lo; port <= hi; port++) {
		portMap[port] = (uint8_t) device;
	}
}

static uint8_t systemReadIO(uint8_t port);
static void systemWriteIO(uint8_t port, uint8_t data);
static uint8_t cpuReadIO(uint8_t port);
static void handOver(void);
static void power(bool boot);
static void cpuWriteIO(uint8_t port, uint8_t data);
static uint8_t serialReadIO(uint8_t port);
static void serialWriteIO(uint8_t port, uint8_t data);

static uint8_t busReadIO(uint16_t port) {
	if (!(port & 0x100) && (port < 0x100 || (port & 0xff) < 0xb8)) {
		uint8_t const p = (uint8_t) port;
		switch (portMap[p]) {
		case DEV_SYSTEM: return systemReadIO(p);
		case DEV_CPU: return cpuReadIO(p);
		case DEV_PPU: return wsPpuReadIO(p);
		case DEV_APU: return wsApuReadIO(p);
		case DEV_CART: return wsCartReadIO(p);
		case DEV_SERIAL: return serialReadIO(p);
		default: break;
		}
	}
	return wsColor() ? 0x00 : 0x90; // open bus
}

static void busWriteIO(uint16_t port, uint8_t data) {
	if (!(port & 0x100) && (port < 0x100 || (port & 0xff) < 0xb8)) {
		uint8_t const p = (uint8_t) port;
		switch (portMap[p]) {
		case DEV_SYSTEM: systemWriteIO(p, data); break;
		case DEV_CPU: cpuWriteIO(p, data); break;
		case DEV_PPU: wsPpuWriteIO(p, data); break;
		case DEV_APU: wsApuWriteIO(p, data); break;
		case DEV_CART: wsCartWriteIO(p, data); break;
		case DEV_SERIAL: serialWriteIO(p, data); break;
		default: break;
		}
	}
}

// Interrupts

void wsRaise(unsigned irq) {
	if (!(ws.m.io.interruptEnable >> irq & 1)) {
		return;
	}
	ws.m.io.interruptStatus |= (uint8_t) (1u << irq);
}

void wsIrqLevel(unsigned irq, bool value) {
	ws.m.io.interruptLevel = (uint8_t) ((ws.m.io.interruptLevel & ~(1u << irq)) | (unsigned) value << irq);
}

static void cpuPoll(void) {
	if (!v30.poll) {
		return;
	}
	ws.m.io.interruptStatus |= ws.m.io.interruptLevel & ws.m.io.interruptEnable;
	for (int id = 7; id >= 0; id--) {
		if (ws.m.io.interruptStatus >> id & 1) {
			v30Irq((uint8_t) ((ws.m.io.interruptBase & ~7u) | (unsigned) id));
			return;
		}
	}
}

// The keypad. ares writes each selected row's lines in turn, so with two rows selected the later one's
// lines replace the earlier one's.

static unsigned keypadRead(void) {
	unsigned data = 0;
	bool const horizontal = ws.m.ppu.rotation == 0;
	unsigned const b = ws.m.buttons;
	unsigned const matrix = ws.m.keypadMatrix;
#define KEY(bit, button) data = (data & ~(1u << (bit))) | (unsigned) ((b & (button)) != 0) << (bit)
	if (ws.model != WS_POCKET_CHALLENGE_V2) {
		if (matrix & 1) {
			if (horizontal) {
				KEY(0, WS_Y1); KEY(1, WS_Y2); KEY(2, WS_Y3); KEY(3, WS_Y4);
			} else {
				KEY(0, WS_X4); KEY(1, WS_X1); KEY(2, WS_X2); KEY(3, WS_X3);
			}
		}
		if (matrix & 2) {
			if (horizontal) {
				KEY(0, WS_X1); KEY(1, WS_X2); KEY(2, WS_X3); KEY(3, WS_X4);
			} else {
				KEY(0, WS_Y4); KEY(1, WS_Y1); KEY(2, WS_Y2); KEY(3, WS_Y3);
			}
		}
		if (matrix & 4) {
			KEY(1, WS_START); KEY(2, WS_A); KEY(3, WS_B);
		}
	} else {
		// This line is held high, which skips the boot ROM's menu
		data |= 2;
		if (matrix & 1) {
			KEY(0, PC2_CLEAR); KEY(2, PC2_CIRCLE); KEY(3, PC2_PASS);
		}
		if (matrix & 2) {
			KEY(0, PC2_VIEW); KEY(2, PC2_ESCAPE);
			data = (data & ~8u) | (unsigned) ws.m.rightLatch << 3;
		}
		if (matrix & 4) {
			data = (data & ~1u) | ws.m.leftLatch;
			KEY(2, PC2_DOWN); KEY(3, PC2_UP);
		}
	}
#undef KEY
	return data;
}

static void keypadPoll(void) {
	unsigned const polled = keypadRead() & 7;
	if (polled & ~(unsigned) ws.m.keypadLastPolled) {
		wsRaise(WS_IRQ_INPUT);
	}
	ws.m.keypadLastPolled = (uint8_t) polled;
}

static void controlsPoll(uint16_t buttons) {
	if (ws.model != WS_POCKET_CHALLENGE_V2) {
		bool const volume = ws.m.buttons & WS_VOLUME;
		ws.m.buttons = buttons;
		if (!volume && (buttons & WS_VOLUME)) {
			// One step down, 0 wrapping to the top: the mono SoC has three steps, the Color's four
			ws.m.apu.masterVolume = (uint8_t) ((ws.m.apu.masterVolume - 1) & 3);
			if (ws.soc == WS_ASWAN && ws.m.apu.masterVolume == 3) {
				ws.m.apu.masterVolume = 2;
			}
		}
	} else {
		ws.m.buttons = buttons;
		// The pad's left and right are a rocker: both can't be down, so the first held wins
		bool const left = buttons & PC2_LEFT, right = buttons & PC2_RIGHT;
		if (!(left && right)) {
			ws.m.xHold = 0;
			ws.m.leftLatch = left;
			ws.m.rightLatch = right;
		} else if (!ws.m.xHold) {
			ws.m.xHold = 1;
			uint8_t const l = ws.m.leftLatch;
			ws.m.leftLatch = ws.m.rightLatch;
			ws.m.rightLatch = l;
		}
	}
	keypadPoll();
}

// The general DMA (the Color's)

static bool dmaValid(uint32_t address) {
	return cpuSpeed(address) == 1 && cpuWidth(address) == V30_WORD;
}

static void dmaTransfer(void) {
	// A length of 0 or a source in SRAM ends it at once
	if (ws.m.dma.length == 0 || !dmaValid(ws.m.dma.source)) {
		ws.m.dma.enable = 0;
		return;
	}
	wsStep(5);
	while (ws.m.dma.length) {
		wsStep(2);
		// Once it has begun, reads from SRAM still take their time but carry nothing
		if (dmaValid(ws.m.dma.source)) {
			uint16_t data = busRead(ws.m.dma.source);
			data |= (uint16_t) (busRead((ws.m.dma.source + 1) & 0xfffff) << 8);
			busWrite(ws.m.dma.target, (uint8_t) data);
			busWrite((uint32_t) ws.m.dma.target + 1, (uint8_t) (data >> 8));
		}
		ws.m.dma.source = (ws.m.dma.source + (ws.m.dma.direction ? 0xffffe : 2)) & 0xfffff;
		ws.m.dma.target = (uint16_t) (ws.m.dma.target + (ws.m.dma.direction ? -2 : 2));
		ws.m.dma.length = (uint16_t) (ws.m.dma.length - 2);
	}
	ws.m.dma.enable = 0;
}

// The CPU's ports

static uint8_t cpuReadIO(uint8_t port) {
	unsigned data = 0;
	switch (port) {
	case 0x40: case 0x41: case 0x42: // DMA_SRC
		if (wsColor()) {
			data = ws.m.dma.source >> 8 * (port - 0x40);
		}
		break;
	case 0x44: case 0x45: // DMA_DST
		if (wsColor()) {
			data = ws.m.dma.target >> 8 * (port - 0x44);
		}
		break;
	case 0x46: case 0x47: // DMA_LEN
		if (wsColor()) {
			data = ws.m.dma.length >> 8 * (port - 0x46);
		}
		break;
	case 0x48: // DMA_CTRL
		if (wsColor()) {
			data = ws.m.dma.direction | (unsigned) ws.m.dma.enable << 7;
		}
		break;
	case 0x62: // WSC_SYSTEM
		data = (unsigned) (ws.soc == WS_SPHINX2) << 7;
		break;
	case 0xa0: // HW_FLAGS (bit 7: the self-test passed)
		data = ws.m.io.cartridgeEnable | (unsigned) (ws.soc != WS_ASWAN) << 1 |
			(unsigned) ws.m.io.cartridgeRomWidth << 2 | (unsigned) ws.m.io.cartridgeRomWait << 3 | 0x80;
		break;
	case 0xb0: { // INT_BASE, and the highest interrupt pending
		unsigned last = 0;
		for (unsigned x = ws.m.io.interruptStatus; x >>= 1;) {
			last++;
		}
		data = ws.m.io.interruptBase | last;
		break;
	}
	case 0xb2: // INT_ENABLE
		data = ws.m.io.interruptEnable;
		break;
	case 0xb4: // INT_STATUS: the level-triggered ones join it only when the CPU polls
		data = ws.m.io.interruptStatus | (ws.m.io.interruptLevel & ws.m.io.interruptEnable);
		break;
	case 0xb5: // KEYPAD
		data = keypadRead() | (unsigned) ws.m.keypadMatrix << 4;
		break;
	case 0xb7: // NMI
		data = (unsigned) ws.m.io.nmiOnLowBattery << 4;
		break;
	default:
		break;
	}
	return (uint8_t) data;
}

static void cpuWriteIO(uint8_t port, uint8_t data) {
	switch (port) {
	case 0x40: case 0x41: case 0x42: { // DMA_SRC
		if (!wsColor()) {
			break;
		}
		unsigned const shift = 8 * (port - 0x40u);
		ws.m.dma.source = ((ws.m.dma.source & ~(0xffu << shift)) | (uint32_t) data << shift) & 0xffffe;
		break;
	}
	case 0x44: case 0x45: { // DMA_DST
		if (!wsColor()) {
			break;
		}
		unsigned const shift = 8 * (port - 0x44u);
		ws.m.dma.target = (uint16_t) (((ws.m.dma.target & ~(0xffu << shift)) | (unsigned) data << shift) & 0xfffe);
		break;
	}
	case 0x46: case 0x47: { // DMA_LEN
		if (!wsColor()) {
			break;
		}
		unsigned const shift = 8 * (port - 0x46u);
		ws.m.dma.length = (uint16_t) (((ws.m.dma.length & ~(0xffu << shift)) | (unsigned) data << shift) & 0xfffe);
		break;
	}
	case 0x48: // DMA_CTRL
		if (!wsColor()) {
			break;
		}
		ws.m.dma.direction = data >> 6 & 1;
		ws.m.dma.enable = data >> 7;
		if (ws.m.dma.enable) {
			dmaTransfer();
		}
		break;
	case 0x62: // WSC_SYSTEM: bit 0 turns the console off; ares's run ends there, and its frontend goes on
		if (data & 1) {
			ws.runEnd = true;
		}
		break;
	case 0xa0: // HW_FLAGS: once set, bit 0 stays set (the boot ROM locked out)
		if (ws.bootOpen && (data & 1) && !ws.m.io.cartridgeEnable) {
			ws.bootDone = true;
			ws.runEnd = true;
		}
		ws.m.io.cartridgeEnable |= data & 1;
		ws.m.io.cartridgeRomWidth = data >> 2 & 1;
		ws.m.io.cartridgeRomWait = data >> 3 & 1;
		break;
	case 0xb0: // INT_BASE
		ws.m.io.interruptBase = data & ~7u;
		break;
	case 0xb2: // INT_ENABLE: disabling one that's pending doesn't clear it
		ws.m.io.interruptEnable = data;
		break;
	case 0xb5: // KEYPAD
		ws.m.keypadMatrix = data >> 4 & 7;
		break;
	case 0xb6: // INT_ACK
		ws.m.io.interruptStatus &= (uint8_t) ~data;
		break;
	case 0xb7: // NMI
		ws.m.io.nmiOnLowBattery = data >> 4 & 1;
		break;
	default:
		break;
	}
}

// The system's ports: DISP_MODE and the console's EEPROM

static uint8_t systemReadIO(uint8_t port) {
	switch (port) {
	case 0x60: // DISP_MODE
		return (uint8_t) (ws.m.io.cartridgeClock | ws.m.io.cartridgeSramWait << 1 | ws.m.io.cartridgeIoWait << 3 |
			ws.m.mode << 5);
	case 0xba: return wsEepromRead(&ws.m.eeprom, WS_EEPROM_DATA_LO, true);
	case 0xbb: return wsEepromRead(&ws.m.eeprom, WS_EEPROM_DATA_HI, true);
	case 0xbc: return wsEepromRead(&ws.m.eeprom, WS_EEPROM_COMMAND_LO, true);
	case 0xbd: return wsEepromRead(&ws.m.eeprom, WS_EEPROM_COMMAND_HI, true);
	case 0xbe: return wsEepromRead(&ws.m.eeprom, WS_EEPROM_STATUS, true);
	default: return 0;
	}
}

static void systemWriteIO(uint8_t port, uint8_t data) {
	switch (port) {
	case 0x60: // DISP_MODE
		ws.m.io.cartridgeClock = data & 1;
		ws.m.io.cartridgeSramWait = data >> 1 & 1;
		ws.m.io.cartridgeIoWait = data >> 3 & 1;
		ws.m.mode = data >> 5;
		break;
	case 0xba: wsEepromWrite(&ws.m.eeprom, WS_EEPROM_DATA_LO, data, true); break;
	case 0xbb: wsEepromWrite(&ws.m.eeprom, WS_EEPROM_DATA_HI, data, true); break;
	case 0xbc: wsEepromWrite(&ws.m.eeprom, WS_EEPROM_COMMAND_LO, data, true); break;
	case 0xbd: wsEepromWrite(&ws.m.eeprom, WS_EEPROM_COMMAND_HI, data, true); break;
	case 0xbe: wsEepromWrite(&ws.m.eeprom, WS_EEPROM_STATUS, data, true); break;
	default: break;
	}
}

// The serial port (the UART on the accessory port, the WSdev wiki's UART page): 8N1 at 9600 or 38400
// baud, a bit each 320 or 80 clocks, one byte to send and one received at a time. Not ares's, which is a
// stub: a byte takes 10 bits (start, 8 data, stop), not 9, and with a cable (src/link.h) it reaches the
// other console when its stop bit ends. A byte that comes in while the last is unread sets the overrun
// and is lost (which one a real console keeps is unknown, docs/OPEN.md). Nothing plugged in, nothing
// comes in and what's sent goes nowhere.

static void serialReceive(void) {
	bool const listening = ws.m.serial.enable;
	struct ArqCableEvent e;
	while (pcktLink->receive(pcktLink->context, ws.m.serial.tick, listening, &e)) {
		if (!listening || e.arrive < ws.m.serial.enabledAt || e.kind != ARQ_CABLE_BYTE || e.extra != ws.m.serial.baudRate) {
			continue; // the port off, or the other at the other speed: nothing whole comes in
		}
		if (ws.m.serial.rxFull) {
			ws.m.serial.rxOverrun = 1;
		} else {
			ws.m.serial.dataRx = e.value;
			ws.m.serial.rxFull = 1;
		}
	}
}

static void serialRun(void) {
	ws.m.serial.tick++;
	if (ws.m.serial.started) {
		if (pcktLink) {
			pcktLink->progress(pcktLink->context, ws.m.serial.tick);
			serialReceive();
		}
		wsIrqLevel(WS_IRQ_SERIAL_SEND, ws.m.serial.enable && !ws.m.serial.txFull);
		wsIrqLevel(WS_IRQ_SERIAL_RECEIVE, ws.m.serial.enable && ws.m.serial.rxFull);
		if (ws.m.serial.enable && !(!ws.m.serial.baudRate && ++ws.m.serial.baudClock < 4)) {
			ws.m.serial.baudClock = 0;
			if (ws.m.serial.txFull) {
				if (ws.m.serial.txBitClock == 0 && pcktLink) {
					// The start bit: the byte is on its way, whole at the other end 10 bits on
					uint64_t const bit = ws.m.serial.baudRate ? 1 : 4;
					struct ArqCableEvent const e = { ws.m.serial.tick + 10 * bit, ARQ_CABLE_BYTE, ws.m.serial.dataTx,
						ws.m.serial.baudRate };
					pcktLink->send(pcktLink->context, ws.m.serial.tick, &e);
				}
				if (++ws.m.serial.txBitClock == 10) {
					ws.m.serial.txBitClock = 0;
					ws.m.serial.txFull = 0;
				}
			}
		}
	}
	// ares's loop steps first, so its first turn does nothing else
	ws.m.serial.started = 1;
	ws.m.clock[WS_SERIAL] += 80 * ws.scalar[WS_SERIAL];
}

static uint8_t serialReadIO(uint8_t port) {
	if (port == 0xb1) { // SER_DATA
		ws.m.serial.rxFull = 0;
		return ws.m.serial.dataRx;
	}
	if (port == 0xb3) { // SER_STATUS
		return (uint8_t) (ws.m.serial.rxFull | ws.m.serial.rxOverrun << 1 | !ws.m.serial.txFull << 2 |
			ws.m.serial.baudRate << 6 | ws.m.serial.enable << 7);
	}
	return 0;
}

static void serialWriteIO(uint8_t port, uint8_t data) {
	if (port == 0xb1) { // SER_DATA
		if (!ws.m.serial.txFull) {
			ws.m.serial.dataTx = data;
			ws.m.serial.txFull = 1;
		}
	} else if (port == 0xb3) { // SER_STATUS
		if (data & 0x20) {
			ws.m.serial.rxOverrun = 0;
		}
		ws.m.serial.baudRate = data >> 6 & 1;
		if (!ws.m.serial.enable && data >> 7) {
			ws.m.serial.enabledAt = ws.m.serial.tick;
		}
		ws.m.serial.enable = data >> 7;
	}
}

// The picture, in its colours, from the lines the display drew

static void showPicture(void) {
	for (unsigned i = 0; i < WS_WIDTH * WS_HEIGHT; i++) {
		ws.picture[i] = ws.colors[ws.m.lines[i] & 0xfff];
	}
	ws.newPicture = true;
}

// Not ares's: where a run ends. ares's run ends at the frame's end, after vblank, and reads the buttons
// there; games read them in vblank, so what they do with them is drawn in the next frame and shown at
// its end. This run ends when the display has drawn the picture's 144 lines, at line 144 as vblank
// begins: the picture is shown a frame sooner, and the next run's buttons are in before vblank. The
// machine runs the same either way (docs/OPEN.md 30). In a frame that never ends no picture is shown,
// and the clocks are lowered here instead.

void wsLinesDone(void) {
	if (ws.m.framed) {
		showPicture();
		ws.m.framed = 0;
	} else {
		reduce();
	}
	ws.runEnd = true;
}

// The frame's end, from the display: the next picture begun on the screen's fill (white on the mono
// SoC, black on the Color's), and every clock lowered as ares's scheduler does

void wsFrame(void) {
	uint16_t const fill = ws.soc == WS_ASWAN ? 0xfff : 0;
	for (unsigned i = 0; i < WS_WIDTH * WS_HEIGHT; i++) {
		ws.m.lines[i] = fill;
	}
	reduce();
	ws.m.framed = 1;
}

bool wsRunFrame(uint16_t buttons) {
	if (!ws.rom) {
		return false;
	}
	if (ws.m.ran) {
		controlsPoll(buttons);
	}
	ws.m.ran = 1;
	ws.soundFrames = 0;
	ws.runEnd = false;
	ws.newPicture = false;
	// The line counter is 8 bits and counts every 256 clocks, and the CPU's time goes on even halted, so
	// line 144 comes within 256 lines, within the sound buffer, even in a frame that never ends
	while (!ws.runEnd) {
		// ares's CPU polls for interrupts, then runs an instruction. A run that ends while an interrupt is
		// taken stops there, and the next one goes on with the instruction, without polling again.
		if (!ws.m.polled) {
			cpuPoll();
			if (ws.runEnd) {
				ws.m.polled = 1;
				break;
			}
		}
		ws.m.polled = 0;
		v30Instruction();
	}
	if (ws.bootDone) {
		// arqPCKT's own boot ROM has played its opening: the game starts as it does with none
		power(false);
	}
	return ws.newPicture;
}

// Loading and power

// The console's EEPROM as the factory leaves it (ares's guess: the names are from recordings of real
// consoles starting, the settings from what the boot ROMs write)
static void consoleEeprom(void) {
	struct WsEeprom* const e = &ws.m.eeprom;
	const char* name = NULL;
	if (ws.model == WS_WONDERSWAN) {
		wsEepromAllocate(e, 128, 16, true, 0x00);
		e->data[0x76] = 0x01;
		e->data[0x77] = 0x00;
		e->data[0x78] = 0x24;
		e->data[0x7c] = 0x01;
		name = "WONDERSWAN";
	} else if (ws.model == WS_WONDERSWAN_COLOR || ws.model == WS_SWANCRYSTAL) {
		wsEepromAllocate(e, 2048, 16, true, 0x00);
		e->data[0x76] = 0x01;
		e->data[0x77] = 0x01;
		e->data[0x78] = 0x27;
		e->data[0x7c] = 0x01;
		e->data[0x80] = 0x01;
		e->data[0x81] = 0x01;
		e->data[0x82] = 0x27;
		e->data[0x83] = 0x03; // bits 0-1 the volume, bit 6 the contrast
		name = ws.model == WS_SWANCRYSTAL ? "SWANCRYSTAL" : "WONDERSWANCOLOR";
		if (ws.model == WS_SWANCRYSTAL) {
			// Which one of SwanCrystal's makers' consoles it is (read by its software)
			e->data[0x7a] = 0x7f;
			e->data[0x7b] = 0x52;
			e->data[0x7fe] = 0x34;
			e->data[0x7ff] = 0x12;
		}
	}
	// The Pocket Challenge V2 has none
	for (unsigned i = 0; name && name[i]; i++) {
		e->data[0x60 + i] = (uint8_t) (name[i] - 'A' + 0x0b);
	}
}

void wsConsoleFactory(void) {
	consoleEeprom();
}

static uint32_t roundUp(uint32_t size) {
	uint32_t r = 1;
	while (r < size) {
		r <<= 1;
	}
	return r;
}

bool wsLoad(enum WsModel model, const uint8_t* rom, size_t size, const uint8_t* boot, size_t bootSize, bool open, bool skip) {
	wsUnload();
	if (size < 0x10000 || size > 0x4000000) {
		return false;
	}
	memset(&ws, 0, sizeof ws);
	ws.model = model;
	ws.soc = model == WS_WONDERSWAN_COLOR ? WS_SPHINX : model == WS_SWANCRYSTAL ? WS_SPHINX2 : WS_ASWAN;
	ws.iramSize = ws.soc == WS_ASWAN ? 0x4000 : 0x10000;

	// mia's reading of the footer: the last 16 bytes
	const uint8_t* const footer = rom + size - 16;
	uint32_t ramSize = 0;
	bool eeprom = false;
	switch (footer[11]) {
	case 0x01: case 0x02: ramSize = 0x8000; break;
	case 0x03: ramSize = 0x20000; break;
	case 0x04: ramSize = 0x40000; break;
	case 0x05: ramSize = 0x80000; break;
	case 0x10: ramSize = 128; eeprom = true; break;
	case 0x20: ramSize = 2048; eeprom = true; break;
	case 0x50: ramSize = 1024; eeprom = true; break;
	default: break;
	}
	ws.vertical = footer[12] & 1;
	ws.wordWidth = footer[12] & 4;
	ws.hasRtc = footer[13] == 1;
	// A WonderWitch: its program in flash
	ws.hasFlash = size == 0x80000 && !memcmp(rom + 0x70000, "ELISA", 5) && rom[0x7fff6] == 0 &&
		rom[0x7fff8] == 0 && rom[0x7fffb] == 4 && rom[0x7fffd] == 1;
	ws.hasKarnak = model == WS_POCKET_CHALLENGE_V2;

	uint32_t const romSize = roundUp((uint32_t) size);
	ws.rom = malloc(romSize);
	if (!ws.rom) {
		return false;
	}
	memset(ws.rom, 0xff, romSize - size);
	memcpy(ws.rom + romSize - size, rom, size);
	ws.romMask = romSize - 1;
	if (ws.hasFlash) {
		ws.flashLoaded = malloc(romSize);
		if (!ws.flashLoaded) {
			wsUnload();
			return false;
		}
		memcpy(ws.flashLoaded, ws.rom, romSize);
	}
	if (ramSize && !eeprom) {
		ws.sram = malloc(ramSize);
		if (!ws.sram) {
			wsUnload();
			return false;
		}
		memset(ws.sram, 0xff, ramSize);
		ws.sramSize = ramSize;
		ws.sramMask = ramSize - 1;
		ws.hasSram = true;
	}
	if (eeprom) {
		wsEepromAllocate(&ws.m.cartEeprom, ramSize, 16, true, 0xff);
		ws.hasEeprom = true;
	}
	if (ws.hasRtc) {
		memset(ws.m.rtcRam, 0xff, sizeof ws.m.rtcRam);
	}
	uint32_t const bootWanted = ws.soc == WS_ASWAN ? 0x1000 : 0x2000;
	if (boot && bootSize == bootWanted) {
		ws.boot = malloc(bootSize);
		if (!ws.boot) {
			wsUnload();
			return false;
		}
		memcpy(ws.boot, boot, bootSize);
		ws.bootSize = bootWanted;
		ws.bootOpen = open;
		ws.bootSkip = skip;
	}
	consoleEeprom();

	// The parts: the cartridge's connect first (its clock, the Karnak), then the console's power on
	ws.threads = 0;
	if (ws.hasRtc) {
		ws.order[ws.threads++] = WS_RTC;
	}
	if (ws.hasKarnak) {
		ws.order[ws.threads++] = WS_KARNAK;
	}
	ws.order[ws.threads++] = WS_CPU;
	ws.order[ws.threads++] = WS_PPU;
	ws.order[ws.threads++] = WS_APU;
	ws.order[ws.threads++] = WS_SERIAL;
	uint64_t const second = UINT64_MAX >> 1;
	ws.scalar[WS_RTC] = second / 32768;
	ws.scalar[WS_KARNAK] = second / 384000;
	ws.scalar[WS_CPU] = ws.scalar[WS_PPU] = ws.scalar[WS_APU] = ws.scalar[WS_SERIAL] = second / 3072000;

	// nall's one-pole high-pass at 15.915 Hz, as ares's stream adds it. nall's pi is a long double holding this
	// double; cos in double gives the same coefficients bit for bit (checked against ares's own on x86-64).
	double const pi = 3.14159265358979323846;
	double const x = cos(2.0 * pi * 15.915 / 24000.0);
	ws.filterB1 = -2.0 - x + sqrt((-2.0 - x) * (-2.0 - x) - 1);
	ws.filterA0 = 1.0 + ws.filterB1;

	wsPpuColors();
	wsPower();
	return true;
}

void wsUnload(void) {
	free(ws.rom);
	free(ws.sram);
	free(ws.boot);
	free(ws.flashLoaded);
	ws.rom = ws.sram = ws.boot = ws.flashLoaded = NULL;
}

void wsPower(void) {
	power(ws.boot != NULL && !ws.bootSkip);
}

enum WsBoot wsInBoot(void) {
	return ws.m.io.cartridgeEnable || !ws.boot ? WS_BOOT_NONE : ws.bootOpen ? WS_BOOT_OPEN : WS_BOOT_CONSOLE;
}

bool wsHasBoot(enum WsBoot boot) {
	return boot == WS_BOOT_NONE || (ws.boot && ws.bootOpen == (boot == WS_BOOT_OPEN));
}

// With the boot ROM or, without, as one leaves the console for the game
static void power(bool boot) {
	// What ares's power on leaves as it was: the general DMA's registers, the keypad's rows, the EEPROMs'
	// contents and write enables, the cartridge's open bus and clock memory, the
	// buttons last polled, the sound filter and the LCD's unknown bits
	memset(portMap, 0, sizeof portMap);
	memset(ws.m.iram, 0, sizeof ws.m.iram);
	wsEepromPower(&ws.m.eeprom);

	v30Power();
	ws.m.clock[WS_CPU] = 0;
	mapPorts(DEV_CPU, 0xa0, 0xa0);
	mapPorts(DEV_CPU, 0xb0, 0xb0);
	mapPorts(DEV_CPU, 0xb2, 0xb2);
	mapPorts(DEV_CPU, 0xb4, 0xb7);
	if (ws.model == WS_WONDERSWAN_COLOR || ws.model == WS_SWANCRYSTAL) {
		mapPorts(DEV_CPU, 0x40, 0x49);
		mapPorts(DEV_CPU, 0x62, 0x62);
	}
	memset(&ws.m.io, 0, sizeof ws.m.io);
	ws.m.keypadLastPolled = (uint8_t) (keypadRead() & 7);

	wsPpuPower();
	mapPorts(DEV_PPU, 0x00, 0x17);
	mapPorts(DEV_PPU, 0x1c, 0x3f);
	mapPorts(DEV_PPU, 0xa2, 0xa2);
	mapPorts(DEV_PPU, 0xa4, 0xab);

	wsApuPower();
	mapPorts(DEV_APU, 0x4a, 0x4c);
	mapPorts(DEV_APU, 0x4e, 0x50);
	mapPorts(DEV_APU, 0x52, 0x52);
	mapPorts(DEV_APU, 0x64, 0x6b);
	mapPorts(DEV_APU, 0x80, 0x9b);
	mapPorts(DEV_APU, 0x9e, 0x9e);

	wsCartPower();
	mapPorts(DEV_CART, 0xc0, 0xff);

	memset(&ws.m.serial, 0, sizeof ws.m.serial);
	mapPorts(DEV_SERIAL, 0xb1, 0xb1);
	mapPorts(DEV_SERIAL, 0xb3, 0xb3);

	// Each part's clock starts at its place in the list
	for (unsigned i = 0; i < ws.threads; i++) {
		ws.m.clock[ws.order[i]] = i;
	}
	updateNext();

	mapPorts(DEV_SYSTEM, 0x60, 0x60);
	mapPorts(DEV_SYSTEM, 0xba, 0xbe);
	ws.m.mode = 0;
	ws.m.ran = 0;
	ws.m.polled = 0;
	ws.m.framed = 1;
	if (!boot) {
		handOver();
	}
	// Not ares's (docs/OPEN.md): a game starts the way up its cartridge's footer says, until it sets an icon.
	// arqPCKT's own opening is always drawn on its side
	wsPpuStartUpright(ws.vertical && !(boot && ws.bootOpen));
	ws.bootDone = false;
}

// Not ares's (docs/OPEN.md): without a boot ROM, ares starts the game with the bus as power on leaves it,
// 8 bits wide, and a cartridge on a 16-bit bus then reads its own reset jump wrong; ares itself always
// has the boot ROM, which its download ships. This leaves what the boot ROM leaves when it hands over,
// as the WSdev wiki gives it (ws.nesdev.org/wiki/Boot_ROM and ROM_header), written through the ports as
// the boot ROM would: HW_FLAGS with the boot ROM locked out and the footer's ROM width and wait (its byte
// 12, bits 2 and 3); the LCD on; on the Color and SwanCrystal, the ports and the top of RAM the wiki lists
// for them (ports it gives only for those stay as power on leaves them on the mono models); and the CPU's
// registers. The flags stay as power on leaves them: the wiki isn't sure of the boot ROM's.
static void handOver(void) {
	const uint8_t* const footer = ws.rom + ws.romMask + 1 - 16;
	bool const mono = ws.soc == WS_ASWAN;
	if (!mono) {
		memset(ws.m.iram + 0xfe00, 0xff, 0x200);
	}
	busWriteIO(0xa0, (uint8_t) (1 | (footer[12] & 0x0c))); // HW_FLAGS
	busWriteIO(0x14, 0x01);                                // LCD_CTRL: on
	if (!mono) {
		busWriteIO(0x60, 0x0a); // DISP_MODE: SRAM and I/O waits, mono mode
		busWriteIO(0xb5, 0x40); // KEYPAD
		if (!(footer[9] & 0x80)) {
			busWriteIO(0xbe, 0x80); // the console's EEPROM write-protected, unless the footer says not to
		}
	}
	struct V30* const c = &ws.m.cpu;
	c->r[0] = (uint16_t) (0xff00 | busReadIO(0xa0)); // AW (AX): AL is HW_FLAGS
	c->r[3] = 0x0040;                                 // BW (BX)
	c->r[4] = 0x2000;                                 // SP
	c->r[5] = 0x0000;                                 // BP
	c->r[6] = mono ? 0x023d : 0x0457;                 // IX (SI)
	c->r[7] = 0x040d;                                 // IY (DI)
	c->s[0] = 0x0000;                                 // DS1 (ES)
	c->s[2] = 0x0000;                                 // SS
	c->s[3] = mono ? 0xff00 : 0xfe00;                 // DS0 (DS)
}

uint8_t* wsConsoleEeprom(size_t* size) {
	*size = ws.m.eeprom.size;
	return ws.m.eeprom.size ? ws.m.eeprom.data : NULL;
}

// Saves: the SRAM or EEPROM, the clock's memory (the time saved in it), then a WonderWitch's flash

size_t wsSaveSize(void) {
	return (ws.hasSram ? ws.sramSize : 0) + (ws.hasEeprom ? ws.m.cartEeprom.size : 0) +
		(ws.hasRtc ? sizeof ws.m.rtcRam : 0) + (ws.hasFlash ? ws.romMask + 1 : 0);
}

void wsSetTime(int64_t now) {
	ws.now = now;
}

void wsSaveWrite(uint8_t* data) {
	if (ws.hasSram) {
		memcpy(data, ws.sram, ws.sramSize);
		data += ws.sramSize;
	}
	if (ws.hasEeprom) {
		memcpy(data, ws.m.cartEeprom.data, ws.m.cartEeprom.size);
		data += ws.m.cartEeprom.size;
	}
	if (ws.hasRtc) {
		wsRtcSave(ws.now);
		memcpy(data, ws.m.rtcRam, sizeof ws.m.rtcRam);
		data += sizeof ws.m.rtcRam;
	}
	if (ws.hasFlash) {
		memcpy(data, ws.rom, ws.romMask + 1);
	}
}

void wsSaveRead(const uint8_t* data, size_t size) {
	if (size != wsSaveSize()) {
		return;
	}
	if (ws.hasSram) {
		memcpy(ws.sram, data, ws.sramSize);
		data += ws.sramSize;
	}
	if (ws.hasEeprom) {
		memcpy(ws.m.cartEeprom.data, data, ws.m.cartEeprom.size);
		data += ws.m.cartEeprom.size;
	}
	if (ws.hasRtc) {
		memcpy(ws.m.rtcRam, data, sizeof ws.m.rtcRam);
		data += sizeof ws.m.rtcRam;
		wsRtcLoad(ws.now);
	}
	if (ws.hasFlash) {
		memcpy(ws.rom, data, ws.romMask + 1);
	}
}

// States: the machine, the SRAM, and a WonderWitch's flash. The flash is the program the person loaded,
// so a state holds a bitmap of the bytes that differ from it and those bytes, every other byte zero: a state
// never carries the program's image.
static size_t flashStateSize(void) {
	return ws.hasFlash ? (ws.romMask + 1) / 8 + ws.romMask + 1 : 0;
}

size_t wsStateSize(void) {
	return sizeof ws.m + (ws.hasSram ? ws.sramSize : 0) + flashStateSize();
}

void wsStateSave(uint8_t* data) {
	memcpy(data, &ws.m, sizeof ws.m);
	data += sizeof ws.m;
	if (ws.hasSram) {
		memcpy(data, ws.sram, ws.sramSize);
		data += ws.sramSize;
	}
	if (ws.hasFlash) {
		uint8_t* const mask = data;
		uint8_t* const changed = data + (ws.romMask + 1) / 8;
		memset(mask, 0, flashStateSize());
		for (size_t i = 0; i <= ws.romMask; i++) {
			if (ws.rom[i] != ws.flashLoaded[i]) {
				mask[i >> 3] |= (uint8_t) (1u << (i & 7));
				changed[i] = ws.rom[i];
			}
		}
	}
}

// A crafted state brought into range wherever a field indexes an array or counts a shift; a saved one is
// left as it was. The EEPROMs' shapes come from the game, not the state.
static void loadedEeprom(struct WsEeprom* e, const struct WsEeprom* shape) {
	e->size = shape->size;
	e->width = shape->width;
	e->endian = shape->endian;
	e->addressLength = shape->addressLength;
	e->dataLength = shape->dataLength;
	if (e->inCount > 32) {
		e->inValue = e->inCount = 0;
	}
	e->control &= 15;
}

bool wsStateLoad(const uint8_t* data, size_t size) {
	if (size < wsStateSize()) {
		return false;
	}
	struct WsEeprom const console = ws.m.eeprom, cart = ws.m.cartEeprom;
	memcpy(&ws.m, data, sizeof ws.m);
	data += sizeof ws.m;
	if (ws.hasSram) {
		memcpy(ws.sram, data, ws.sramSize);
		data += ws.sramSize;
	}
	if (ws.hasFlash) {
		uint8_t const* const mask = data;
		uint8_t const* const changed = data + (ws.romMask + 1) / 8;
		for (size_t i = 0; i <= ws.romMask; i++) {
			ws.rom[i] = mask[i >> 3] >> (i & 7) & 1 ? changed[i] : ws.flashLoaded[i];
		}
	}
	v30Loaded();
	loadedEeprom(&ws.m.eeprom, &console);
	loadedEeprom(&ws.m.cartEeprom, &cart);
	struct WsPpu* const p = &ws.m.ppu;
	p->field &= 1;
	p->rotation = p->rotation ? 90 : 0;
	// arqPCKT 1.2 and earlier started every game on its side: one whose footer says upright, and that has
	// set no icon, is turned
	if (ws.vertical && !p->orientation && !(p->icons & 4) && wsInBoot() != WS_BOOT_OPEN) {
		wsPpuStartUpright(true);
	}
	for (int f = 0; f < 2; f++) {
		if (p->sprite.oamCount[f] > 128) {
			p->sprite.oamCount[f] = 128;
		}
	}
	if (p->sprite.objectCount > 32) {
		p->sprite.objectCount = 32;
	}
	for (int i = 0; i < 16; i++) {
		for (int j = 0; j < 4; j++) {
			p->palette[i][j] &= 7;
		}
	}
	ws.m.mode &= 7;
	ws.m.apu.speakerShift &= 3;
	ws.m.apu.noiseMode &= 7;
	ws.m.apu.hyper.volume &= 3;
	ws.m.apu.hyper.scale &= 3;
	ws.m.apu.hyper.speed &= 7;
	ws.m.apu.hyper.channel &= 1;
	if (ws.m.cart.karnak.adpcmStepIndex < 0 || ws.m.cart.karnak.adpcmStepIndex > 15) {
		ws.m.cart.karnak.adpcmStepIndex = 0;
	}
	ws.runEnd = false;
	ws.newPicture = false;
	updateNext();
	return true;
}
