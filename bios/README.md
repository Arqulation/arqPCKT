# arqPCKT's open BIOSes

BIOSes of arqPCKT's own, built into the core, for a player without the consoles':

| Image | For | Source |
| --- | --- | --- |
| `pokemini.min` (4 KiB) | Pokémon Mini | `pokemini.s`, `pokemini-intro.s` |
| `ngp.rom` (64 KiB) | Neo Geo Pocket and Neo Geo Pocket Color, one for both | `ngp.s`, `ngp-intro.s`, `ngpfont.txt` |
| `ws.rom` (4 KiB) | WonderSwan: the opening alone | `ws.s`, `ws-intro.s` |
| `wsc.rom` (8 KiB) | WonderSwan Color and SwanCrystal: the opening alone | `wsc.s`, `ws-intro.s` |

The console's own BIOS file, in the system folder, is used before them (System > BIOS, Auto). They run in
arqPCKT; none has been tried on a console.

    python3 bios/build.py            # the images, src/openbios-*.c and the test programs
    python3 bios/build.py --check    # whether what's there is what the sources build

`asm.py` is the assembler, with `s1c88.py`, `tlcs900.py` and `v30.py` its instruction tables, so building needs Python and
nothing else. `openbiostest` (CMake's) makes the calls as a game does and checks what each leaves
(`tests/openbios-*.s`): `openbiostest tests`.

A save state holds what a BIOS was doing, so one made with the console's BIOS doesn't load with the open one, nor
the other way round. A change that moves a routine called at a frame's end breaks the open BIOS's older states:
the state's version (`STATE_VERSION`, `src/pckt.c`) should go up with it.

## The openings

Each plays a five-second opening: ARQ and the console's name on two flat shapes that turn together while a chord
arrives, "Open BIOS", and a fade. Any button newly pressed ends it, and System > Fast Boot skips it. `python3
bios/intro/make.py` works out the frames, the pictures and the notes (it needs Pillow and the arqulators submodule's
font) and writes `intro/*.s`; the players are the `*-intro.s` files. Nothing in them is drawn from the consoles' own
logos.

A game finds the same console with the opening or without. The Neo Geo Pockets' runs before the cartridge is looked at
and puts back what it used, and the program always starts at line 161 of the display, as on the console, give or take
a few clocks (three, measured, which is enough for some games' random numbers to come out differently). The Pokémon
Mini's comes before anything else at a cold start. The WonderSwans' is a boot ROM that does nothing else: when it
locks itself out, as a boot ROM does, the core powers the console on again as it does without one. With Fast Boot the
core has it still, but doesn't run it, so a state made during the opening goes on either way; one made in another boot
ROM is refused.

Reset starts a game afresh, with the opening. A Neo Geo Pocket program may ask to be resumed when the console is next
switched on: that's done when the console's memory is loaded from its file, without the opening, and not at a reset.

`boottest <game>` checks all this: the opening on and skipped, a reset during it and during play, and states made at
either point and loaded either way.

## Where it comes from

Every line is written for arqPCKT. No original BIOS, and no listing of one, was read, and nothing of one is in
here: no code, font, logo, sound or picture. The font was drawn for it.

**Pokémon Mini**: pm-dev-docs (its pages PM_Bios, PM_Registers, PM_IRQs, PM_Cartridge, PM_Second_Counter,
PM_I_O_Port and LCD_Controller) and Epson's S1C88 core manual. PokeMini's FreeBIOS (GPL-3) was run beside it, its
source unread, to compare what each call leaves.

**Neo Geo Pocket and Color**:

- `ngpcspec.txt`, the developers' notes that go round with homebrew kits, and the names in the sample's
  `SYSTEM.INC`: the calls, the system's bytes at 6F80 on, the interrupts, the cartridge's header, starting up and
  switching off.
- NgpCraft's developer reference (MIT) and its emulator's specifications (MIT): the calls' arguments and answers,
  the link's calls and rings, the bytes at 6C24 on and 6C58, the state at a program's start, and where each
  character is in the font. **These are descriptions, but their author worked out part of them from the console's
  BIOS**, by measuring and by reading it, so what follows them isn't a clean-room work in the strict sense.
- NeoPop (GPL-2.0-or-later): the cartridge's details at 6C00-6C13, 6C55, 6E82 and 6F95.
- arqPCKT's own docs/OPEN.md, items 66, 67 and 98, part of it found by tracing games on the console's BIOS.
- Toshiba's TMP95C061 data book and TLCS-900/H manual; the flash chips' commands are AMD's, as the cartridges' are.

| Call | What it does here | From |
| --- | --- | --- |
| 00 SHUTDOWN | Everything stopped until the power button; with 6F86 bit 7, resumed if the same game is there | ngpcspec |
| 01 CLOCKGEARSET | The CPU's clock halved 0-4 times; full speed at a button, if asked | NgpCraft; when it speeds up: our reading |
| 02 RTCGET | The clock's seven bytes, BCD | NgpCraft |
| 04 INTLVSET | An interrupt's level, 5 at most, its byte's copy at 6C24 on | NgpCraft; the vertical blank's level is kept beside the Z80's: our reading |
| 05 SYSFONTSET | 256 characters to A000, in two of the four colours | NgpCraft |
| 06-08, 0D flash | Pages written, a block or the whole chip erased, blocks protected, on either chip | NgpCraft, AMD's commands, item 67 |
| 09 ALARMSET | The program's alarm, looked for at each vertical blank, once | ngpcspec, NgpCraft; how it's looked for: ours |
| 0B ALARMDOWNSET | Taken, and never heard | |
| 0E GEMODESET | The Color's display its own way (10 or more), or a Neo Geo Pocket's | ngpcspec; the argument: our reading |
| 10-1A COM | The link cable, 19200 baud, a ring of 64 bytes each way | NgpCraft, item 98; the interrupts' level (5), and XHL left past the bytes moved: our reading |

## What is different, or missing

- **A run-and-gun game's sequel** is reported to look for the original's own characters in the display's memory, and
  not to let the player shoot or jump without them. They're SNK's, so they aren't here, and the game isn't expected
  to play properly.
- The characters 1C-1F, SNK's logo in the original, are blank; 02-0F, which the documents only call gauges and
  blocks, are our reading. A game that shows them shows ours.
- The language and the clock aren't asked for at the first start: the language is English, and the clock starts at
  noon on 1 January 2000. **Holding Option (Start on a RetroPad) while a game starts** opens a screen that sets
  both. They're kept with Console Memory: Kept.
- The original asks a program to switch off after ten minutes without a button. This doesn't.
- A program that takes no notice of the power button is switched off after 4 seconds.
- The battery always reads full, and an alarm can't switch the console on.
- A black-and-white game on a Color is in greys, and there are no colour themes to choose.
- On the Pokémon Mini, 21 and 24 (suspended, and off) wait for the power key, and 24 starts the game again with the
  clock kept. The calls the documents have no use for do nothing.

## Found by tracing games on the console's BIOS

Each of these is a value or behaviour a game was seen to depend on. Each was found by running all 146 Neo Geo
Pocket and 49 Pokémon mini games on both BIOSes (`tests/biostrace`) and comparing what the game reads, what the
calls leave, and what reaches the hardware. No BIOS code was read and no BIOS bytes were copied. Each value is
either a register setting or a value written here.

| What | Value | Why: what a game does with it |
| --- | --- | --- |
| Timer 4's mode (0x38), timer 5's (0x48) | 0x30 | The mode also picks the INT4 pin's edge. With 0 the vertical blank's interrupt came where the blank ends (line 0), and games that check in their handler that they're in the blank waited for ever |
| The byte to the Z80 (0xBC) | 0xFE | Games with sound programs of their own read it before they talk to them, and go no further without it |
| Timers 0-3 (TREG, T01MOD, T23MOD, TFFCR) | As a game finds them, stopped | Games that only start a timer, without setting it up, got the wrong rate |
| The serial port (SC0MOD, SC0CR, BR0CR) | 0x69, 0x20, 0x15 | As a game finds them |
| Call 10 (COMINIT) | Sets TRUN bit 7, keeps the other bits | The console's writes 80, 88, 89 or 8B: the prescaler on, the running timers kept. Stopping them stopped timer 3, which clocks the Z80's interrupts, and games waiting on their sound programs waited for ever |
| Call 0E (GEMODESET) | Keeps A, keeps the mode at 6F95 | What a game reads back |
| The vertical blank | Feeds the watchdog | The console's does, and a game may leave it to the BIOS |
| XIX, XIY, XIZ, bank 3's XHL at the start | Two addresses in this BIOS, 0x6480, 0x5040 | One game clears 400 words through XIX without setting it. With 0 there it cleared every I/O register and crashed. On the console both point into the BIOS, where writes do nothing; here they point at two of this BIOS's own labels |
| 0x6C7A-0x6C7D | 0x5AA5A5A5 | One game demo reads it, through a copy loop that runs over it. It's a sign the console has started; kept as an interface value |
| 0xFFF800-0xFFF8FF | An 8-bit Galois LFSR (taps 0xB8) from 1, its 255 values in turn, then 0 | A card game demo takes random numbers from here by an index and waits for one under 0x69; with all FF it waited for ever. Not the console's bytes: any spread of values does |
| The greys at 0x6DC6-0x6E57 | Not set | No game reads them before writing them. The one demo whose copy loop runs over them shows the same pictures without them |
| Pokémon mini 2A (contrast shown) | Takes the PRC off the panel while the contrast is sent; A 80 and Z clear if it was copying, else A 81 and Z set | What a game gets back on the console |
| Pokémon mini 3F (PRC rate) | Keeps the register's other bits; A the rate as written to 0x81 | What a game gets back on the console |

Most games' saves come out the same as on the console. With the same clock and the same button presses, 13 dumps'
don't. Eleven of those also change when the buttons are pressed one frame later: they hold times or random numbers.
The other two save memory they never set, so they keep what the BIOS left in it: with the console's leftovers put there
one comes out the same and the other all but one byte. The open BIOS leaves that memory clear. (The console's file in
the trace kit has its clock at 1 January 1999, and the open BIOS starts its own at noon on 1 January 2000.)
