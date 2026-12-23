# BIOS call traces: checking an open BIOS against the console's

`cmake -DPCKT_BIOS_TRACE=ON` builds the core with hooks in the NGP bus and interrupt entry (src/ngp/ngpcpu.c) and the
Pokemon mini bus and instruction loop (src/pokemini/pm.c), and `bt`, a headless runner (tests/bt.c) that logs, per game:

- START: the state at the cartridge's first instruction (registers, then the RAM and registers that aren't zero).
- CALL: each entry into the BIOS from outside it and its return: how it was entered (CALL through the NGP's 0xFFFE00
  table, SWI, the Pokemon mini's INT, or an interrupt), the caller, registers in and out, flags, and the writes made.
  The first 12 per call and input per game are printed in full.
- IRQ and BIOSREAD (NGP): the interrupt entries into the BIOS, and the game's own reads of the BIOS area.
- PIC every 300 frames, and the sound's CRC.

Without the option nothing changes: the hooks compile to nothing. bt runs the interpreter (the recompiler off), with the
console memory files from PCKT_CONSOLE (so the BIOS skips its setup), BIOS files from PCKT_BIOS, for the frames given,
with scripted presses: `PCKT_BIOS=<dir> PCKT_CONSOLE=<dir> ./bt <game> 1800 > game.txt`.

Kits (run through arqlab on a test device): bt, bios/, the console files, games/ngp, games/ngpc or games/pokemini, and
go-ngp.sh (console's BIOS), go-open.sh (no BIOS file: the core's open BIOS) or go-pm.sh (`B=nobios` for the open one).

Compare: `cmp.py <reference traces> <new traces>` (NGP) and `cmp-pm.py` (Pokemon mini). Per game: the start PC and system
RAM, then each call matched by call site and inputs (so timing doesn't matter): registers out, flags, the writes outside
the stack (the NGP font call by address only, since an open BIOS draws its own font). Saves: compare the flash after games
that erase or write it, since the bus commands themselves may differ.

What a trace can't check: timing (pictures and sound won't match frame for frame), the BIOS's own start-up before the
cartridge, calls no game makes in the frames run, and a BIOS that answers calls without running code in the BIOS area.
