# arqPCKT's open BIOSes

Two BIOSes of arqPCKT's own, built into the core, for a player without the consoles':

| Image | For | Source |
| --- | --- | --- |
| `pokemini.min` (4 KiB) | Pokémon Mini | `pokemini.s` |
| `ngp.rom` (64 KiB) | Neo Geo Pocket and Neo Geo Pocket Color, one for both | `ngp.s`, `ngpfont.txt` |

The console's own BIOS file, in the system folder, is used before them (System > BIOS, Auto). They run in
arqPCKT; neither has been tried on a console, and neither shows a logo or an opening.

    python3 bios/build.py            # the images, src/openbios-*.c and the test programs
    python3 bios/build.py --check    # whether what's there is what the sources build

`asm.py` is the assembler, with `s1c88.py` and `tlcs900.py` its instruction tables, so building needs Python and
nothing else. `openbiostest` (CMake's) makes the calls as a game does and checks what each leaves
(`tests/openbios-*.s`): `openbiostest tests`.

A save state holds what a BIOS was doing, so one made with the console's BIOS doesn't load with the open one, nor
the other way round. A change that moves a routine called at a frame's end breaks the open BIOS's older states:
the state's version (`STATE_VERSION`, `src/pckt.c`) should go up with it.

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

- **Metal Slug 2nd Mission** is reported to look for the original's own characters in the display's memory, and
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
