# arqPCKT

A libretro core, with its own standalone app, for small handhelds, for ARM and x86 handhelds: the
WonderSwan, WonderSwan Color and SwanCrystal, the Pocket Challenge V2, the Neo Geo Pocket and Neo Geo
Pocket Color, the Pokémon Mini, the Game Master and the Game.com.

**Early days.** Each system's games and BIOS files load, and the screen stays black: no system runs
yet. The WonderSwans come first (docs/PLAN.md).

## Legal

- **Your own games.** arqPCKT comes with no games and doesn't download any. Play only games you own,
  dumped from your own cartridges or bought legally. arqPCKT doesn't support or promote piracy.
- **Nothing is shared in netplay.** Each player needs their own copy of the game and of the BIOS.
- **Independent.** arqPCKT is not affiliated with or endorsed by Bandai, Benesse, SNK, Nintendo, The
  Pokémon Company, Hartung or Tiger Electronics. Their systems' names are their owners' trademarks, and
  the BIOS files are their owners' copyright.

## What it opens

| System | Games | BIOS, in the system folder |
| --- | --- | --- |
| WonderSwan, WonderSwan Color, SwanCrystal | `.ws`, `.wsc` | None needed |
| Pocket Challenge V2 | `.pc2` | None needed |
| Neo Geo Pocket | `.ngp` | `ngp_bios.ngp`, or in `ngp.zip` |
| Neo Geo Pocket Color | `.ngc`, `.npc` | `ngpcbios.rom`, or in `ngpc.zip` or `ngp.zip` |
| Pokémon Mini | `.min` | `bios.min`, or in `pokemini.zip` |
| Game Master | `.bin` | `gmaster.zip` (`d78c11agf_e19.u1`) |
| Game.com | `.tgc` | `gamecom.zip` (`internal.bin` and `external.bin`), or both loose |

A BIOS file is found by its size and CRC, so in a .zip it may have any name (MAME's or TOSEC's). Games
inside `.zip` and `.7z` archives open too.

## Building

    git submodule update --init
    cmake -S . -B build
    cmake --build build --target arq_pckt_libretro

This makes `arq_pckt_libretro.so`; `libretro/arq_pckt_libretro.info` goes in RetroArch's info
directory. The build is C only.

## Standalone app

`arq_pckt` runs games in a window without RetroArch. It is Arqulators' app (the `arqulators`
submodule), which the arq emulators share; arqPCKT gives it its names and systems (`app.cmake`) and its
hooks (`app/`):

    git submodule update --init
    cmake -S . -B build -DARQ_PCKT_APP=ON
    cmake --build build --target arq_pckt-app

## Diagnostics

`pcktrun <game> <frames> [picture.ppm]` runs a game headless and prints a CRC of each frame's picture
and of all the sound; `PCKT_BIOS=<folder>` gives it the BIOS files under MAME's names. `coretest <core>
<game>` drives any libretro core and checks that a save state taken and loaded again replays the same
picture and sound; its variables are listed at the top of `tests/coretest.c`.

## Credits

Code taken from other projects, each under its own license (see License):

- **RetroArch** (MIT, public domain): libretro-common, the LZMA SDK and rcheevos, in Arqulators'
  `deps/`.
- **stb_truetype** (Sean Barrett, public domain or MIT): the app's text, in Arqulators' `app/`.
- **Inter** (The Inter Project Authors) and **Chakra Petch** (The Chakra Petch Project Authors),
  OFL-1.1: the app's fonts.

To come: **ares** (ISC: the ares team, Near and others), whose WonderSwan and Neo Geo Pocket, with
their V30MZ and TLCS-900/H, are being ported to C (the V30MZ in Arqulators' `cpu/v30`).

## License

Distributed under the GNU General Public License, version 2 or (at your option) any later version
(`LICENSE`). Each part keeps its own notice:

| Part | License |
| --- | --- |
| `src/`, `libretro/`, `tests/`, `app/`, `app.cmake` | GPL-2.0-or-later |
| Code ported from ares, as it comes | GPL-2.0-or-later, and ares's ISC license (`LICENSES/ISC-ares.txt`) |
| `arqulators/` | Arqulators' own (see its README) |
