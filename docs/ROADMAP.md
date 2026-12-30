# Roadmap

Where arqPCKT stands and what is left, in order. docs/PLAN.md has the milestones and how the code is
written; docs/OPEN.md has every place the code and a source disagree, for the maintainer to decide.

## Where it stands (2026-12-11)

| Part | Where | Tested | Verified |
|---|---|---|---|
| NEC V30MZ | Arqulators main | fuzzed against ares; NEC's manual; two test suites | yes |
| WonderSwan, Color, SwanCrystal, Pocket Challenge V2 | arqPCKT main | every set against ares | yes |
| Toshiba TLCS-900/H | Arqulators branch `tlcs900h` (080250b) | see below | not yet |
| Neo Geo Pocket and Color | arqPCKT branch `ngp` | boots and plays; matches ares in 146 games | not yet: merge |
| Pokémon Mini, Game Master, Game.com | arqPCKT main | load their files, black screen | no |

The TLCS-900/H:

- Done: the same registers, clocks and bus accesses as ares built out of tree over 8 random seeds on
  x86-64 and AArch64, and still with block instructions paused every third step (TLCS_PAUSE). The
  CMake test pins one seed's end state.
- Done: 1515 checks of clocks and flags against Toshiba's CPU900H manual pass. In 51 more, Toshiba
  differs from ares; the core follows Toshiba in 9 of the 13 entries (docs/OPEN.md 39-51).
- Done 2026-12-16: under UBSan on AArch64, the fuzz (two seeds), Toshiba's checks and the state fuzz
  pass; the state fuzz found a resumed block instruction leaving its registers set (fixed, 35585a2).
- Done: the same under ASan and UBSan on x86, clean. GCC's ASan won't start on the ARM test devices:
  their kernels use 52-bit addresses (Classic 6, RP5) or 16K pages (Pi 5).

## Next: the Neo Geo Pocket (milestone 5)

1. **First runs.** Done 2026-12-15: both BIOSes run their first-boot setup and logo, and games play
   on both models (on the Classic 6, since the mini PC was off).
2. **A reference build of ares.** Done: its NGP built outside the repository, with a hook on its sound
   stream, the CPU's instruction and interrupt traces, and a copy of the Z80 with ares's HALT and NMI
   timing.
3. **Every NGP and NGPC set against ares.** Done 2026-12-16: all 146 games match in every frame's
   picture and in the sound as one stream, 3,000 frames each. Two fixes on the way: a block
   instruction that outlasts a frame stops at the frame's end (Arqulators `tlcs900h` 3b9ee35), and the
   check takes the buttons where ares does. The interrupt mask follows Toshiba, not ares (OPEN.md 57).
4. **Sanitizers.** UBSan done: a state test (scratch ngpstatefuzz) on four games checks that a saved
   state replays exactly and loads unchanged, then loads 150 spoilt ones each and runs them. It found
   a display counter clamped wrongly and crafted clocks or line counts that hung a run (fixed,
   80b0453). Under ASan on x86, 421 spoilt states over the four games, clean.
5. **docs/OPEN.md for the NGP.** Done: entries 52-63 on the `ngp` branch.
6. **The maintainer's decisions** (2026-12-16). He confirmed the V30MZ's rule for the TLCS-900/H and the NGP:
   where the manufacturer's text is plain and ares differs, the core follows the text, marked "Not
   ares's" and logged in OPEN.md; where it needs interpreting, it stays as ares until a hardware test.
   Builds with `TLCS_ARES` and `NGP_ARES` still do what ares does, for the check against it.
   - The text's way: the interrupt mask (OPEN.md 57, 40 games change); the TLCS-900/H's 41-43, 45-48,
     50 and 51 (the clocks change every game, DIV and DIVS's V 18); CAP3 and CAP4 (58, none).
   - Kept as ares: 39, 40, 44, 49 and the NGP's 59-63.
   - Done on `ngp`, from his answers: saves only what the game wrote, in NeoPop's flash file (64);
     states carry only the flash's differences, in a fixed room (65); the console's RAM and clock kept,
     with System > Console Memory to clear them (66); small files padded as ares's loader pads (67).
     Each checked over the 146 games: states put the flash back byte for byte, a save file read on a
     fresh load gives the same flash.
   - The four dumps shorter than their cartridges (67): loaded at their cartridges' sizes from a table
     by CRC-32 (the maintainer: fine where it fixes a wrong description of the hardware); each now saves into
     blank flash.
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
