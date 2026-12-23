// The Pokemon mini BIOS's use, observed: entries into 0000-0FFF from outside it and their returns, with the opcode
// that entered, registers in and out, flags, and the writes made inside; the state at the cartridge's first instruction.
#include "pokemini/pm.h"
#include <stdio.h>
#include <string.h>
#define M pm.m
extern FILE* traceOut; extern unsigned long traceFrame;
uint8_t pmPeek(uint32_t address);
static int inBios = 1, started; static uint32_t prevPc;
struct PRec { uint32_t target, from; uint8_t op, op1; struct S1c88 in; unsigned nw; uint32_t wa[48]; uint8_t wd[48]; unsigned long frame; };
static struct PRec st[8]; static int depth; static unsigned seen[65536];
static uint32_t full(uint16_t pc) { return pc < 0x8000 ? pc : (uint32_t) M.cpu.cb << 15 | (pc & 0x7fff); }
void pmTraceWrite(uint32_t a, uint8_t d) { if (!depth) return; struct PRec* r = &st[depth - 1]; if (r->nw < 48) { r->wa[r->nw] = a; r->wd[r->nw] = d; } r->nw++; }
static void regs(const struct S1c88* c) { fprintf(traceOut, " BA=%04x HL=%04x IX=%04x IY=%04x SP=%04x BR=%02x SC=%02x NB=%02x CB=%02x EP=%02x XP=%02x YP=%02x", c->rp[0], c->rp[1], c->rp[2], c->rp[3], c->sp, c->br, c->sc, c->nb, c->cb, c->ep, c->xp, c->yp); }
void pmTraceBoundary(void) {
	uint16_t pc = M.cpu.pc; int in = pc < 0x1000;
	if (!started && pc >= 0x2100) { started = 1; fprintf(traceOut, "START pc %06x frame %lu", full(pc), traceFrame); regs(&M.cpu); fputc('\n', traceOut);
		for (uint32_t a = 0x1000; a < 0x2100; a += 32) { uint8_t l[32]; int nz = 0; for (int i = 0; i < 32; i++) { l[i] = a < 0x2000 ? pmPeek(a + i) : M.reg[(a + i) & 0xff]; nz |= l[i]; }
			if (!nz) continue; fprintf(traceOut, "MEM %06x", a); for (int i = 0; i < 32; i++) fprintf(traceOut, " %02x", l[i]); fputc('\n', traceOut); } }
	if (!inBios && in && depth < 8) { struct PRec* r = &st[depth++]; memset(r, 0, sizeof *r); r->target = pc; r->from = prevPc; r->op = pmPeek(prevPc); r->op1 = pmPeek(prevPc + 1); r->in = M.cpu; r->frame = traceFrame; }
	else if (inBios && !in && depth) { struct PRec* r = &st[--depth];
		if (started && seen[(r->target << 4 ^ r->in.rp[0]) & 0xffff]++ < 12) {
			fprintf(traceOut, "CALL to %04x from %06x op %02x %02x frame %lu ret %06x | in", r->target, r->from, r->op, r->op1, r->frame, full(pc)); regs(&r->in);
			fprintf(traceOut, " | out"); regs(&M.cpu); fprintf(traceOut, " | w%u", r->nw);
			for (unsigned i = 0; i < r->nw && i < 48; i++) fprintf(traceOut, " %06x:1:%x", r->wa[i], r->wd[i]); fputc('\n', traceOut); } }
	inBios = in; prevPc = full(pc);
}
