// crcrun <game> <frames>: one line per frame with the picture's CRC-32, then the sound's; buttons pressed now and then
#include "pckt.h"
#include <stdio.h>
extern FILE* traceOut; extern unsigned long traceFrame; void traceEnd(void);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t table[256];
static uint32_t crc(uint32_t c, const void* data, size_t n) { const uint8_t* p = data; c = ~c; while (n--) c = table[(c ^ *p++) & 255] ^ c >> 8; return ~c; }
static uint8_t* readFile(const char* p, size_t* n) { FILE* f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
	uint8_t* d = malloc(l); if (fread(d, 1, l, f) != (size_t) l) { free(d); d = NULL; } fclose(f); *n = l; return d; }
static struct Pckt pckt;
int main(int argc, char** argv) {
	for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1))); table[i] = c; }
	pcktSetRecompiler(false);
	enum PcktSystem s = pcktSystemFor(strrchr(argv[1], '.') + 1);
	const struct PcktSystemInfo* info = pcktSystemInfo(s);
	size_t rs; uint8_t* rom = readFile(argv[1], &rs); uint8_t* b[2] = { 0 }; size_t bs[2] = { 0 };
	for (int i = 0; i < 2; i++) if (info->bios[i].size) { char p[4096]; snprintf(p, sizeof p, "%s/%s", getenv("PCKT_BIOS"), info->bios[i].loose); b[i] = readFile(p, &bs[i]); }
	if (!rom || !pcktLoad(&pckt, s, rom, rs, (const uint8_t* const*) b, bs)) { puts("load failed"); return 1; }
	if ((s == PCKT_NEOGEO_POCKET || s == PCKT_NEOGEO_POCKET_COLOR) && !(getenv("PCKT_CONSOLE") && !strcmp(getenv("PCKT_CONSOLE"), "none"))) { /* the console's memory, past its first-boot setup (PCKT_CONSOLE=none: a new console) */
		char cp[4096]; snprintf(cp, sizeof cp, "%s/%s", getenv("PCKT_CONSOLE") ? getenv("PCKT_CONSOLE") : ".", s == PCKT_NEOGEO_POCKET ? "mono.console" : "color.console");
		size_t cn; uint8_t* cd = readFile(cp, &cn); if (!cd || !pcktConsoleLoad(&pckt, cd, cn, 0)) { fprintf(stderr, "no console %s\n", cp); return 1; } }
	int ngp = s == PCKT_NEOGEO_POCKET || s == PCKT_NEOGEO_POCKET_COLOR;
	traceOut = stdout;
	unsigned long n = strtoul(argv[2], 0, 10); uint32_t sound = 0;
	for (unsigned long f = 0; f < n; f++) {
		uint16_t k = 0;
		if (f % 60 < 4) k |= ngp ? 0x40 : 0x400;
		if (f % 97 < 3) k |= ngp ? 0x10 : 0x200;
		if (f % 400 > 200 && f % 400 < 230) k |= ngp ? 0x08 : 0x20; // right
		if (f % 300 > 150 && f % 300 < 160) k |= ngp ? 0x02 : 0x40; // down
		if (f % 151 < 2) k |= ngp ? 0x20 : 0x100;
		pckt.buttons = k;
		traceFrame = f; pcktRunFrame(&pckt);
		if (f % 300 == 299) printf("PIC %lu %08x\n", f, crc(0, pckt.picture, info->width * info->height * 4));
		sound = crc(sound, pckt.sound, pckt.soundFrames * 4);
	}
	printf("sound %08x\n", sound); if (ngp) { static uint8_t fl[4 << 20]; size_t n = pcktSaveFileWrite(&pckt, fl, sizeof fl); printf("FLASH %zu %08x changes %u\n", n, crc(0, fl, n <= sizeof fl ? n : 0), pcktSaveFileChanges(&pckt)); const char* fo = getenv("PCKT_FLASHOUT"); if (fo && n <= sizeof fl) { FILE* o = fopen(fo, "wb"); if (o) { fwrite(fl, 1, n, o); fclose(o); } } } traceEnd();
	return 0;
}
