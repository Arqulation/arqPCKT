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
void traceRead(unsigned size, uint32_t a, uint32_t d) {
	(void) d; if (a >= 0xff0000 && M.cpu.pc < 0xff0000 && started) biosReads[(a >> 8) & 255] += size;
}
void traceWrite(unsigned size, uint32_t a, uint32_t d) {
	if (!depth) return; struct Rec* r = &stack[depth - 1]; if (r->kind == 0) return;
	if (r->nw < 48) { r->wa[r->nw] = a; r->wd[r->nw] = d; r->ws[r->nw] = size; } r->nw++;
}
static void dumpStart(uint32_t pc) {
	fprintf(traceOut, "START pc %06x frame %lu rfp %u iff %u sr-flags c%u z%u", pc, traceFrame, M.cpu.rfp, M.cpu.iff, M.cpu.cf, M.cpu.zf);
	for (int b = 0; b < 4; b++) for (int i = 0; i < 4; i++) fprintf(traceOut, " b%d%d=%08x", b, i, M.cpu.bank[b][i]);
	for (int i = 0; i < 4; i++) fprintf(traceOut, " x%d=%08x", i, M.cpu.x[i]);
	fputc('\n', traceOut);
	for (uint32_t a = 0x4000; a < 0xc000; a += 32) { uint8_t l[32]; int nz = 0; for (int i = 0; i < 32; i++) { l[i] = tracePeek(a + i); nz |= l[i]; }
		if (!nz) continue; fprintf(traceOut, "MEM %06x", a); for (int i = 0; i < 32; i++) fprintf(traceOut, " %02x", l[i]); fputc('\n', traceOut); }
}
void traceBoundary(void) {
	uint32_t pc = M.cpu.pc & 0xffffff; int in = pc >= 0xff0000;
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
	for (int k = 0; k < irqN; k++) fprintf(traceOut, "IRQ %06x %lu\n", irqTarget[k], irqCount[k]);
	for (int p = 0; p < 256; p++) if (biosReads[p]) fprintf(traceOut, "BIOSREAD %06x %lu\n", 0xff0000 + p * 256, biosReads[p]);
	for (int k = 1; k < 3; k++) for (int i = 0; i < 0x4000; i++) if (seen[k][i] > 12) fprintf(traceOut, "COUNT %d %04x %u\n", k, i, seen[k][i]);
}
