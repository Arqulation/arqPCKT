#include <stdlib.h>
// The BIOS's use, observed: calls into it (SWI or CALL) with registers in and out and what they wrote,
// interrupt entries counted, reads of the BIOS area from outside it, and the state at the game's start.
#include "ngp/ngp.h"
#include <stdio.h>
#include <string.h>
#define M ngp.m
uint8_t tracePeek(uint32_t a);
FILE* traceOut; unsigned long traceFrame; unsigned long traceStartFrame = ~0ul, traceAlignFrame = ~0ul; // (the frame of the game's first vertical blank interrupt)
static int inBios = 1, irqFlag, started; static uint32_t prevPc;
struct Rec { int kind; uint32_t target, from, fn; uint32_t in[8], in3[4]; unsigned nw; uint32_t wa[48], wd[48]; uint8_t ws[48]; unsigned long frame; };
static struct Rec stack[8]; static int depth;
static unsigned seen[4][65536 / 4]; // lines printed per (kind, target low 16 bits)
static unsigned long irqCount[256]; static uint32_t irqTarget[256]; static int irqN;
static unsigned long biosReads[256]; // per 256-byte page of 0xff0000
static void regs(uint32_t* r) { const struct Tlcs900* c = &M.cpu; for (int i = 0; i < 4; i++) r[i] = c->bank[c->rfp][i]; for (int i = 0; i < 4; i++) r[4 + i] = c->x[i]; }
void traceIrq(void) { irqFlag = 1; }
// PCKT_SPIN=<frame>: from that frame, where the CPU runs and what it reads (outside the BIOS's own stack), to find a loop
static unsigned long spinFrom = ~0ul; static int spinInit; static unsigned long pcHist[1 << 16], rdHist[1 << 16]; static uint32_t pcAt[1 << 16], rdAt[1 << 16];
static void spinNote(unsigned long* h, uint32_t* at, uint32_t a) { unsigned i = (a * 2654435761u) >> 16; for (int k = 0; k < 64; k++, i = (i + 1) & 0xffff) { if (!h[i] || at[i] == a) { at[i] = a; h[i]++; return; } } }
static void spinTop(const char* tag, unsigned long* h, uint32_t* at) { for (int n = 0; n < 24; n++) { unsigned best = 0; for (unsigned i = 0; i < 65536; i++) if (h[i] > h[best]) best = i; if (!h[best]) break; fprintf(traceOut, "%s %06x %lu\n", tag, at[best], h[best]); h[best] = 0; } }
static int sndOn = -1; static unsigned long sndN;
static void sndInit(void) { if (sndOn < 0) sndOn = getenv("PCKT_SND") != NULL; }
// The Z80's writes: the sound chip (4000 right, 4001 left), the byte for the CPU (8000), the CPU's interrupt (C000)
void traceZ80(uint16_t a, uint8_t d) { sndInit(); if (sndOn && started && sndN++ < 400000) fprintf(traceOut, "Z %lu %04x %02x\n", traceFrame, a, d); }
static unsigned long probeReads[2]; static uint32_t probeFirst[2];
// Bytes of 6C7A-6E57 the game has written: a read of one of those is of the game's own data, not counted
static uint8_t probeWritten[0x6e58 - 0x6c7a];
void traceRead(unsigned size, uint32_t a, uint32_t d) {
	if (started && (M.cpu.pc & 0xffffff) < 0xff0000) { int k = a + size > 0x6c7a && a < 0x6c7e ? 0 : a + size > 0x6dc6 && a < 0x6e58 ? 1 : -1; int fresh = 0; for (uint32_t b = a; b < a + size; b++) if (b >= 0x6c7a && b < 0x6e58 && !probeWritten[b - 0x6c7a]) fresh = 1; if (k >= 0 && fresh) { if (!probeReads[k]) probeFirst[k] = (M.cpu.pc & 0xffffff) << 8 | (traceFrame > 255 ? 255 : traceFrame); probeReads[k]++; } }
	if (sndOn > 0 && started && a == 0xbc && sndN++ < 400000) fprintf(traceOut, "CR %lu %s %02x\n", traceFrame, (M.cpu.pc & 0xffffff) < 0xff0000 ? "game" : "bios", d & 0xff);
	if (traceFrame >= spinFrom && (a < 0x6b00 || a >= 0x7000)) spinNote(rdHist, rdAt, a);
	(void) d; if (a >= 0xff0000 && M.cpu.pc < 0xff0000 && started) biosReads[(a >> 8) & 255] += size;
}
static int ioLast[256];
void traceWrite(unsigned size, uint32_t a, uint32_t d) {
	sndInit();
	if (started && (M.cpu.pc & 0xffffff) < 0xff0000) for (uint32_t b = a; b < a + size; b++) if (b >= 0x6c7a && b < 0x6e58) probeWritten[b - 0x6c7a] = 1;
	if (sndOn && started && sndN < 400000) {
		int g = (M.cpu.pc & 0xffffff) < 0xff0000;
		if (a == 0xba || a == 0xbc || a == 0xa2 || a == 0xa3 || a == 0xb8 || a == 0xb9) { sndN++; fprintf(traceOut, "C %lu %s %02x %0*x\n", traceFrame, g ? "game" : "bios", a, (int) size * 2, d); }
		else if (a >= 0x7000 && a < 0x8000) { sndN++; fprintf(traceOut, "R %lu %s %04x %0*x\n", traceFrame, g ? "game" : "bios", a - 0x7000, (int) size * 2, d); }
	}
	if (a < 0x100 && !started) for (unsigned i = 0; i < size && a + i < 0x100; i++) ioLast[a + i] = 0x100 | (int) ((d >> 8 * i) & 0xff);
	{ static long w = -2; static unsigned wn; if (w == -2) w = getenv("PCKT_WATCH") ? strtol(getenv("PCKT_WATCH"), 0, 16) : -1; if (w >= 0 && a <= (uint32_t) w && (uint32_t) w < a + size && wn++ < 60) { uint32_t sp = M.cpu.x[3]; fprintf(traceOut, "WATCH %06x %0*x frame %lu pc %06x line %u st %02x stack", a, (int) size * 2, d, traceFrame, M.cpu.pc & 0xffffff, tracePeek(0x8009), tracePeek(0x8010)); for (int k = 0; k < 24; k += 4) fprintf(traceOut, " %06x", tracePeek(sp + k) | tracePeek(sp + k + 1) << 8 | tracePeek(sp + k + 2) << 16); fputc('\n', traceOut); } }
	if (a < 0x100 && getenv("PCKT_IOLOG")) { static unsigned n[2][256]; int b = (M.cpu.pc & 0xffffff) >= 0xff0000; if (n[b][a]++ < 8) fprintf(traceOut, "IOW %s %02x %0*x frame %lu pc %06x\n", b ? "bios" : "game", a, (int) size * 2, d, traceFrame, M.cpu.pc & 0xffffff); }
	if (!depth) return; struct Rec* r = &stack[depth - 1]; if (r->kind == 0) return;
	if (r->nw < 48) { r->wa[r->nw] = a; r->wd[r->nw] = d; r->ws[r->nw] = size; } r->nw++;
}
static void dumpStart(uint32_t pc) {
	// PCKT_RTC=YYMMDDhhmmssW (BCD, W the weekday from Sunday 0): both BIOSes' games find the same clock, from the start
	{ const char* t = getenv("PCKT_RTC"); if (t && strlen(t) >= 13) { unsigned v[7]; for (int i = 0; i < 6; i++) v[i] = (unsigned) ((t[i * 2] - '0') << 4 | (t[i * 2 + 1] - '0')); v[6] = (unsigned) (t[12] - '0');
		M.rtc.year = (uint8_t) v[0]; M.rtc.month = (uint8_t) v[1]; M.rtc.day = (uint8_t) v[2]; M.rtc.hour = (uint8_t) v[3]; M.rtc.minute = (uint8_t) v[4]; M.rtc.second = (uint8_t) v[5]; M.rtc.weekday = (uint8_t) v[6]; M.rtc.counter = 0; M.rtc.enable = 1; } }
	fprintf(traceOut, "IOSTATE"); for (int i = 0; i < 256; i++) if (ioLast[i]) fprintf(traceOut, " %02x=%02x", i, ioLast[i] & 0xff); fputc('\n', traceOut);
	fprintf(traceOut, "START pc %06x frame %lu rfp %u iff %u sr-flags c%u z%u", pc, traceFrame, M.cpu.rfp, M.cpu.iff, M.cpu.cf, M.cpu.zf);
	for (int b = 0; b < 4; b++) for (int i = 0; i < 4; i++) fprintf(traceOut, " b%d%d=%08x", b, i, M.cpu.bank[b][i]);
	for (int i = 0; i < 4; i++) fprintf(traceOut, " x%d=%08x", i, M.cpu.x[i]);
	fputc('\n', traceOut);
	// (not the Z80's RAM, 7000-7FFF: on the console's BIOS it holds the console's own sound program, which isn't
	// to be read; only how much of it isn't zero)
	{ unsigned nz = 0; for (uint32_t a = 0x7000; a < 0x8000; a++) nz += tracePeek(a) != 0; fprintf(traceOut, "Z80RAM %u bytes not zero\n", nz); }
	for (uint32_t a = 0x4000; a < 0xc000; a += 32) { if (a >= 0x7000 && a < 0x8000) continue; uint8_t l[32]; int nz = 0; for (int i = 0; i < 32; i++) { l[i] = tracePeek(a + i); nz |= l[i]; }
		if (!nz) continue; fprintf(traceOut, "MEM %06x", a); for (int i = 0; i < 32; i++) fprintf(traceOut, " %02x", l[i]); fputc('\n', traceOut); }
}
void traceBoundary(void) {
	uint32_t pc = M.cpu.pc & 0xffffff; int in = pc >= 0xff0000;
	if (!spinInit) { spinInit = 1; if (getenv("PCKT_SPIN")) spinFrom = strtoul(getenv("PCKT_SPIN"), 0, 10); }
	if (traceFrame >= spinFrom) spinNote(pcHist, pcAt, pc);
	if (traceFrame == spinFrom || traceFrame == spinFrom + 1) { static int lastLine = -1; int ln = tracePeek(0x8009); if (ln != lastLine) { lastLine = ln; fprintf(traceOut, "LN %lu %d pc %06x iff %u\n", traceFrame, ln, pc, M.cpu.iff); } }
	if (!started && ((pc >= 0x200000 && pc < 0x400000) || (pc >= 0x800000 && pc < 0xa00000))) { started = 1; traceStartFrame = traceFrame; dumpStart(pc); }
	if (!inBios && in && depth < 8) {
		struct Rec* r = &stack[depth++]; memset(r, 0, sizeof *r);
		uint8_t op = tracePeek(prevPc);
		r->kind = irqFlag ? 0 : (op >= 0xf8 ? 1 : 2); r->target = pc; r->from = prevPc; r->frame = traceFrame;
		r->fn = r->kind == 1 ? op & 7 : 0; regs(r->in); for (int i = 0; i < 4; i++) r->in3[i] = M.cpu.bank[3][i];
		{ static int all = -1; if (all < 0) all = getenv("PCKT_CALLS") != NULL; if (all && started && r->kind) fprintf(traceOut, "FN %lu %s %06x %02x\n", traceFrame, r->kind == 1 ? "swi" : "call", pc, (r->in3[0] >> 8) & 0xff); }
		if (r->kind == 0 && started && traceAlignFrame == ~0ul && tracePeek(0x8009) >= 152) traceAlignFrame = traceFrame;
		if (r->kind == 0) { int k; for (k = 0; k < irqN && irqTarget[k] != pc; k++) ; if (k == irqN && irqN < 256) irqTarget[irqN++] = pc; if (k < 256) irqCount[k]++; }
	} else if (inBios && !in && depth) {
		struct Rec* r = &stack[--depth];
		if (r->kind && started) {
			unsigned* s = &seen[r->kind][(r->target ^ (r->in3[0] >> 8 & 0xff) << 8) & 0x3fff];
			if (*s < 12) {
				uint32_t out[8]; regs(out);
				fprintf(traceOut, "CALL %s%u to %06x from %06x frame %lu rw3 %02x ret %06x |", r->kind == 1 ? "swi" : "call", r->fn, r->target, r->from, r->frame, r->in3[0] >> 8 & 0xff, pc);
				for (int i = 0; i < 8; i++) fprintf(traceOut, " %08x", r->in[i]); fprintf(traceOut, " | b3");
				for (int i = 0; i < 4; i++) fprintf(traceOut, " %08x", r->in3[i]); fprintf(traceOut, " | out");
				for (int i = 0; i < 8; i++) fprintf(traceOut, " %08x", out[i]); fprintf(traceOut, " | b3");
				for (int i = 0; i < 4; i++) fprintf(traceOut, " %08x", M.cpu.bank[3][i]);
				fprintf(traceOut, " | c%u z%u | w%u", M.cpu.cf, M.cpu.zf, r->nw);
				for (unsigned i = 0; i < r->nw && i < 48; i++) fprintf(traceOut, " %06x:%u:%x", r->wa[i], r->ws[i], r->wd[i]);
				fputc('\n', traceOut);
			}
			(*s)++;
		}
	}
	inBios = in; irqFlag = 0; prevPc = pc;
}
void traceEnd(void) {
	fprintf(traceOut, "ALIGN start %lu vblank %lu\n", traceStartFrame, traceAlignFrame);
	fprintf(traceOut, "GAMEREADS marker %lu greys %lu first %08x %08x\n", probeReads[0], probeReads[1], probeFirst[0], probeFirst[1]);
	if (spinFrom != ~0ul) { spinTop("SPINPC", pcHist, pcAt); spinTop("SPINRD", rdHist, rdAt); }
	for (int k = 0; k < irqN; k++) fprintf(traceOut, "IRQ %06x %lu\n", irqTarget[k], irqCount[k]);
	for (int p = 0; p < 256; p++) if (biosReads[p]) fprintf(traceOut, "BIOSREAD %06x %lu\n", 0xff0000 + p * 256, biosReads[p]);
	for (int k = 1; k < 3; k++) for (int i = 0; i < 0x4000; i++) if (seen[k][i] > 12) fprintf(traceOut, "COUNT %d %04x %u\n", k, i, seen[k][i]);
}
