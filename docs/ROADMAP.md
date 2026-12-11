# Roadmap

Where arqPCKT stands and what is left, in order. docs/PLAN.md has the milestones and how the code is
written; docs/OPEN.md has every place the code and a source disagree, for Jake to decide.

## Where it stands (2026-12-11)

| Part | Where | Tested | Verified |
|---|---|---|---|
| NEC V30MZ | Arqulators main | fuzzed against ares; NEC's manual; two test suites | yes |
| WonderSwan, Color, SwanCrystal, Pocket Challenge V2 | arqPCKT main | every set against ares | yes |
| Toshiba TLCS-900/H | Arqulators branch `tlcs900h` (4792211) | see below | not yet |
| Neo Geo Pocket and Color | arqPCKT branch `ngp` (00a6f7f) | builds without warnings | no: never run |
| Pokémon Mini, Game Master, Game.com | arqPCKT main | load their files, black screen | no |

The TLCS-900/H:

- Done: the same registers, clocks and bus accesses as ares built out of tree over 8 random seeds on
  x86-64 and AArch64. The CMake test pins one seed's end state.
- Done: 1515 checks of clocks and flags against Toshiba's CPU900H manual pass. In 51 more, Toshiba
  differs from ares, and the core keeps ares's (docs/OPEN.md entries 39-51).
- Not done: the sanitizer runs (ASan and UBSan) of its fuzz and save-state tests. They were cancelled
  at the wrap-up.

## Next: the Neo Geo Pocket (milestone 5)

1. **First runs.** Boot both BIOSes and a few games on the mini PC, and look at the pictures. The kit
   is ready: `pcktrun`, BIOS copies and three games.
2. **A reference build of ares.** Its NGP built outside the repository, like the WonderSwan's: a hook
   on its sound stream, buttons read where the run ends, and a copy of the Z80 with ares's own HALT
   and NMI timing. The shared Z80 follows Zilog there instead.
3. **Every NGP and NGPC set against ares.** Pictures and sound frame by frame, fixed until they are
   the same or each difference is explained.
4. **Sanitizers.** The TLCS-900/H kit, and the NGP with crafted save states.
5. **docs/OPEN.md for the NGP.** Where the port follows ares against the hardware or the manuals, and
   what isn't ares:
   - ares's quirks kept as they are:
     - the CAP3 and CAP4 reads;
     - PA3 written under PA2's mode;
     - the clock's month length looked up by the day;
     - the year that never wraps;
     - T2's mode 2 clearing T3;
     - the T6W28 not reset by power.
   - Frontend choices:
     - the sound averaged from 192 kHz to 48 kHz;
     - where a run ends;
     - the button layout.
6. **Jake's decisions:**
   - The 51 TLCS-900/H differences: follow Toshiba, as the V30MZ follows NEC, or keep ares's.
   - Saves: the whole flash (up to 4 MiB, as ares saves it) or only the blocks a game writes.
   - States: these carry the whole flash too, which is slow for run-ahead.
   - Whether the console's RAM is kept between runs. The hardware keeps it on its battery; ares saves
     the Z80's RAM only.
   - ROMs smaller than 4 Mbit, or of sizes ares's flash doesn't know: these are refused now.
7. **Merge.** First `tlcs900h` into Arqulators main. Then `ngp` into arqPCKT main, with the arqulators
   submodule moved to that merge.

## Then

- **The WonderSwans' leftovers:**
  - the console's EEPROM and a WonderWitch's flash kept between runs;
  - a boot ROM option;
  - the SwanCrystal as a choice in the frontend.
- **The Pokémon Mini (milestone 6):**
  - the S1C88 from Epson's manual;
  - the display, timers, sound, rumble, infrared and clock;
  - MAME read for behaviour only.
- **The Game Master, then the Game.com (milestone 7).**
- **Releases (milestone 8):**
  - options laid out as Arqulators' docs/OPTIONS.md says;
  - the controls audit;
  - timing on the ARM handhelds;
  - releases.
