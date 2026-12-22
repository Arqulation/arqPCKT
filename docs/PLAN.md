# Plan

## Systems, in order

1. The WonderSwan, WonderSwan Color and SwanCrystal, and the Pocket Challenge V2.
2. The Neo Geo Pocket and Neo Geo Pocket Color.
3. The Pokémon Mini, then the Game Master.
4. Then the Game.com.

## How it's written

- **The WonderSwans and Neo Geo Pockets are ported to C from ares** (`ares/ws`, `ares/ngp`, ISC), with
  their CPUs: the NEC V30MZ in Arqulators' `cpu/v30` and the Toshiba TLCS-900/H in Arqulators'
  `cpu/tlcs900`, shared like the Z80 (which the Neo Geo Pocket's sound uses). Each port is checked
  against ares itself, built outside the repository: the same random programs give the same registers,
  clocks and bus accesses.
- **The Pokémon Mini, Game Master and Game.com** are written from their documents (Epson's S1C88 manual,
  NEC's µPD78C1x manual, Sharp's SM8521 datasheet where it can be found), with MAME read for behaviour
  only. No µPD78C11 or SM8521 document has been found, so those two follow MAME's behaviour. Emulators under licenses GPL-2.0-or-later can't take (GPL-3) are read for notes only, in our
  own words.
- **No C++** anywhere in the build.
- Manuals, datasheets and hardware tests come first; emulators are not evidence. Every disagreement
  goes in docs/OPEN.md.

## Milestones

1. The skeleton: loaders for every system's files and BIOS, a black picture, `pcktrun`, this plan and
   docs/OPEN.md. **Done.**
2. The V30MZ in Arqulators, with its fuzz against ares and its tests from the WSdev wiki. **Done**, in
   Arqulators' main, checked against NEC's manual and two test suites that pass on the chip too; it
   follows them where ares doesn't (docs/OPEN.md).
3. The WonderSwan and the Pocket Challenge V2: memory map, interrupts, timers, display, sound, EEPROM,
   mappers, keys, rotation. Then every set swept headless, and pictures and traces compared with ares's.
   **Done**: the same pictures and sound as ares over every game (docs/OPEN.md, where the port isn't
   ares). The console's EEPROM is kept between runs (Console Memory), a WonderWitch's flash in its save,
   and the boot ROM is an option (untried: no dump to hand).
4. The WonderSwan Color and SwanCrystal: colour modes, DMA, Hyper Voice. **Done**, with milestone 3
   (ares has them together). The SwanCrystal is a choice in the frontend (WonderSwan Model).
5. The Neo Geo Pocket and Color: the TLCS-900/H (Arqulators), K1GE/K2GE, the Z80, the T6W28 and DACs,
   flash saves, the BIOS.
6. The Pokémon Mini: the S1C88, display, timers, sound, rumble, infrared, clock. **Running**: the
   S1C88 from Epson's manual, and the machine from the hardware wiki. The BIOS starts and every game
   runs with picture and sound, and saves and states work. The shock sensor, rumble, LCD ghosting and
   PokeMini's `.eep` saves work too. Not yet: infrared, and hardware tests for docs/OPEN.md 72-81.
7. The Game Master, then the Game.com. **The Game Master runs**: the uPD78C11 (written from MAME's behaviour,
   its opcode map recoded by tools/upd7810tab.py), the two SED1520s, the speaker on the timer's flip-flop.
   Every game in MAME's list runs with picture and sound; run-ahead and states repeat. **The Game.com
   runs**: the SM8500 core and the SM8521's banks, LCD, DMA, timers, clock and sound (from MAME's
   behaviour; no SM8521 datasheet has been found), the keys and the touch screen. The kernel's menu
   starts every game in MAME's list, with picture and sound; run-ahead and states repeat.
8. The link cable, for games two play, as arqGBA's Link Mode: Together (both consoles on each device, for
   one device or RetroArch's netplay, exact) and Separate (one console each, through netplay's packets).
   **Done for the WonderSwans and Neo Geo Pockets**, with Separate's Exact timing, and the Pokémon Mini's
   infrared (Together only); not yet the Game.com's cable (no datasheet on disk).
9. Open BIOSes for the Neo Geo Pockets and the Pokémon Mini, for a player without the consoles' (bios/).
   **Running** on free programs; no game sold for the consoles has been tried on them yet.
10. Options as Arqulators' docs/OPTIONS.md lays them out, timing on ARM handhelds, then releases.
