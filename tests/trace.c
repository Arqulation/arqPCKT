#include <stdlib.h>
// The BIOS's use, observed: calls into it (SWI or CALL) with registers in and out and what they wrote,
// interrupt entries counted, reads of the BIOS area from outside it, and the state at the game's start.
#include "ngp/ngp.h"
#include <stdio.h>
#include <string.h>
#define M ngp.m
uint8_t tracePeek(uint32_t a);
FILE* traceOut; unsigned long traceFrame;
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
void traceRead(unsigned size, uint32_t a, uint32_t d) {
	if (traceFrame >= spinFrom && (a < 0x6b00 || a >= 0x7000)) spinNote(rdHist, rdAt, a);
	(void) d; if (a >= 0xff0000 && M.cpu.pc < 0xff0000 && started) biosReads[(a >> 8) & 255] += size;
}
static int ioLast[256];
void traceWrite(unsigned size, uint32_t a, uint32_t d) {
	if (a < 0x100 && !started) for (unsigned i = 0; i < size && a + i < 0x100; i++) ioLast[a + i] = 0x100 | (int) ((d >> 8 * i) & 0xff);
	{ static long w = -2; static unsigned wn; if (w == -2) w = getenv("PCKT_WATCH") ? strtol(getenv("PCKT_WATCH"), 0, 16) : -1; if (w >= 0 && a <= (uint32_t) w && (uint32_t) w < a + size && wn++ < 60) fprintf(traceOut, "WATCH %06x %0*x frame %lu pc %06x\n", a, (int) size * 2, d, traceFrame, M.cpu.pc & 0xffffff); }
	if (a < 0x100 && getenv("PCKT_IOLOG")) { static unsigned n[2][256]; int b = (M.cpu.pc & 0xffffff) >= 0xff0000; if (n[b][a]++ < 8) fprintf(traceOut, "IOW %s %02x %0*x frame %lu pc %06x\n", b ? "bios" : "game", a, (int) size * 2, d, traceFrame, M.cpu.pc & 0xffffff); }
	if (!depth) return; struct Rec* r = &stack[depth - 1]; if (r->kind == 0) return;
	if (r->nw < 48) { r->wa[r->nw] = a; r->wd[r->nw] = d; r->ws[r->nw] = size; } r->nw++;
}
static void dumpStart(uint32_t pc) {
	fprintf(traceOut, "IOSTATE"); for (int i = 0; i < 256; i++) if (ioLast[i]) fprintf(traceOut, " %02x=%02x", i, ioLast[i] & 0xff); fputc('\n', traceOut);
	fprintf(traceOut, "START pc %06x frame %lu rfp %u iff %u sr-flags c%u z%u", pc, traceFrame, M.cpu.rfp, M.cpu.iff, M.cpu.cf, M.cpu.zf);
	for (int b = 0; b < 4; b++) for (int i = 0; i < 4; i++) fprintf(traceOut, " b%d%d=%08x", b, i, M.cpu.bank[b][i]);
	for (int i = 0; i < 4; i++) fprintf(traceOut, " x%d=%08x", i, M.cpu.x[i]);
	fputc('\n', traceOut);
	for (uint32_t a = 0x4000; a < 0xc000; a += 32) { uint8_t l[32]; int nz = 0; for (int i = 0; i < 32; i++) { l[i] = tracePeek(a + i); nz |= l[i]; }
		if (!nz) continue; fprintf(traceOut, "MEM %06x", a); for (int i = 0; i < 32; i++) fprintf(traceOut, " %02x", l[i]); fputc('\n', traceOut); }
}
void traceBoundary(void) {
	uint32_t pc = M.cpu.pc & 0xffffff; int in = pc >= 0xff0000;
	if (!spinInit) { spinInit = 1; if (getenv("PCKT_SPIN")) spinFrom = strtoul(getenv("PCKT_SPIN"), 0, 10); }
	if (traceFrame >= spinFrom) spinNote(pcHist, pcAt, pc);
	if (!started && ((pc >= 0x200000 && pc < 0x400000) || (pc >= 0x800000 && pc < 0xa00000))) { started = 1; dumpStart(pc); }
	if (!inBios && in && depth < 8) {
		struct Rec* r = &stack[depth++]; memset(r, 0, sizeof *r);
		uint8_t op = tracePeek(prevPc);
		r->kind = irqFlag ? 0 : (op >= 0xf8 ? 1 : 2); r->target = pc; r->from = prevPc; r->frame = traceFrame;
		r->fn = r->kind == 1 ? op & 7 : 0; regs(r->in); for (int i = 0; i < 4; i++) r->in3[i] = M.cpu.bank[3][i];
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
	if (spinFrom != ~0ul) { spinTop("SPINPC", pcHist, pcAt); spinTop("SPINRD", rdHist, rdAt); }
	for (int k = 0; k < irqN; k++) fprintf(traceOut, "IRQ %06x %lu\n", irqTarget[k], irqCount[k]);
	for (int p = 0; p < 256; p++) if (biosReads[p]) fprintf(traceOut, "BIOSREAD %06x %lu\n", 0xff0000 + p * 256, biosReads[p]);
	for (int k = 1; k < 3; k++) for (int i = 0; i < 0x4000; i++) if (seen[k][i] > 12) fprintf(traceOut, "COUNT %d %04x %u\n", k, i, seen[k][i]);
}
