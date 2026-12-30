# arqPCKT

A libretro core, with its own standalone app, for small handhelds, for ARM and x86 handhelds: the
WonderSwan, WonderSwan Color and SwanCrystal, the Pocket Challenge V2, the Neo Geo Pocket and Neo Geo
Pocket Color, the Pokémon Mini, the Game Master and the Game.com.

The WonderSwans and Neo Geo Pockets play, ported from ares, and the Pokémon Mini, written from its
documents. The Game Master and the Game.com, which have no documents to be found, are written from what
MAME's drivers do. Where arqPCKT does what ares or MAME doesn't, it is listed in docs/OPEN.md.

## Legal

- **Your own games.** arqPCKT comes with no games and doesn't download any. Play only games you own,
  dumped from your own cartridges or bought legally. arqPCKT doesn't support or promote piracy.
- **Nothing is shared in netplay.** Each player needs their own copy of the game, and of the BIOS where
  arqPCKT has none of its own.
- **Independent.** arqPCKT is not affiliated with or endorsed by Bandai, Benesse, SNK, Nintendo, The
  Pokémon Company, Hartung or Tiger Electronics. Their systems' names are their owners' trademarks, and
  the BIOS files are their owners' copyright. arqPCKT's open BIOSes hold nothing of them.

## What it opens

| System | Games | BIOS, in the system folder |
| --- | --- | --- |
| WonderSwan, WonderSwan Color, SwanCrystal | `.ws`, `.wsc` | None needed |
| Pocket Challenge V2 | `.pc2` | None needed |
| Neo Geo Pocket | `.ngp` (a colour game named so plays on the Color) | `ngp_bios.ngp`, or in `ngp.zip`; or none |
| Neo Geo Pocket Color | `.ngc`, `.npc` | `ngpcbios.rom`, or in `ngpc.zip` or `ngp.zip`; or none |
| Pokémon Mini | `.min` | `bios.min`, or in `pokemini.zip`; or none |
| Game Master | `.bin` | `gmaster.zip` (`d78c11agf_e19.u1`) |
| Game.com | `.tgc` | `gamecom.zip` (`internal.bin` and `external.bin`), or both loose |

A BIOS file is found by its size and CRC, so in a .zip it may have any name (MAME's or TOSEC's). Games
inside `.zip` and `.7z` archives open too. A WonderSwan game starts from what the console's
boot ROM leaves when it hands over; no boot ROM is needed.

The Neo Geo Pockets and the Pokémon Mini start without a BIOS file too, on arqPCKT's own open BIOS
([bios/](bios/README.md)). The console's own is the surer choice, and is used when it's there (System >
BIOS picks the open one all the same): the open one's font is its own. Without the console's own BIOS, or
a WonderSwan's boot ROM, a game starts after arqPCKT's own five-second opening; any button skips
it, and System > Fast Boot turns it off. Hold Start as a Neo Geo Pocket game starts to set the language and the clock. A save state goes on
only with the BIOS it was made with; the games' own saves work with either.

## Options

The menu shows only the options for the system being played. On 64-bit ARM the Neo Geo Pockets' CPU
runs on a recompiler (System > CPU Emulation; Interpreter gives the same timing and results, slower).
Save states and run-ahead work on every system.

- **System**: CPU Emulation; BIOS (the console's own, or arqPCKT's open one); WonderSwan Model (each game on its own console, or every one on a WonderSwan
  Color or SwanCrystal); WonderSwan Boot ROM (MAME's `wswan.zip` or `wscolor.zip`, or
  `swancrystal_boot.rom`, in the system folder); Neo Geo Pocket Model (black-and-white games on a Color);
  Console Memory (what the console's battery keeps between games: a WonderSwan's owner and settings, a
  Neo Geo Pocket's settings and clock, a Pokémon Mini's clock).
- **Video**: LCD Ghosting (each frame blended into the last, as the slow screens did; on by default) and
  the Black-and-White Palette.
- **Input**: Rumble (the Pokémon Mini's).
- **Link**: Link Mode and Screen Layout (see Playing together).
- **Media and Saves**: the Pokémon Mini's EEPROM, per game or shared.

Cheats are codes of the form `AAAA:VV` (hex), as Beetle WonderSwan reads them, several joined by `+`:
below `10000` the address is in the system's RAM, from `10000` in the cartridge's save. In a linked
pair they are written on the first console only. A code that writes to the save changes it for good:
turning the cheat off doesn't bring the old save back.

## Playing together

The WonderSwans' and Neo Geo Pockets' link cable, and the Pokémon Mini's infrared, join two consoles for
games two play (Link > Link Mode, then Restart):

- **Together**: both consoles run on each device, side by side or as Screen Layout has them, player 2's
  controller on the second. Two can play on one device, or over RetroArch's netplay, which keeps both
  consoles in step on both devices (run-ahead and save states work too). Player 2's saves are in
  `arqPCKT Together` in the save folder. The standalone app has it too.
- **Separate**: each device runs its own console in RetroArch's netplay (host one, join from the
  other), and the cable runs through the netplay connection. Each player keeps their own saves.
  Separate Timing picks how:
  - Standard: each console runs at its own pace, and what one sends comes in a frame or more late.
    Games that wait patiently for each other work; games that time the cable tightly don't connect.
  - Exact: what's sent comes in exactly when a real cable would bring it, which the games that time the
    cable tightly need. The network's delay slows both consoles, so it wants a short ping. The Neo Geo
    Pockets run each frame again until both have what the other sent in it, so they need about twice the
    speed. A two-player match played right at up to 16 ms of ping: at full speed to 8 ms on a PC and to 4
    on the slowest handheld tried (57 fps at 8), and at 54 fps at 16. On the others, the console that
    sent last leads and the other keeps just behind it.

  Both players pick the same timing and have the same version; a message says when the link doesn't work
  because they differ. Some Neo Geo Pocket games need quicker answers than Standard brings and never
  connect in it, so a message suggests Exact when two of those consoles join in Standard. Messages also
  say when the cable joins and when the other player leaves.

The Pokémon Mini's infrared flashes far faster than a frame, so its games link only Together. The
Pocket Challenge V2 has no link port, and the Game Master and the Game.com have no link yet.

## Controls

The left stick presses the D-pad too, on every console (Input > Left Stick as D-Pad, on by default).

The buttons are laid out on a RetroPad as ares's own frontend lays them out, with the WonderSwan's
Sound button, which ares leaves off, on Select:

| WonderSwan | RetroPad | | Pocket Challenge V2 | RetroPad |
| --- | --- | --- | --- | --- |
| X1-X4 | D-pad | | Arrows | D-pad |
| Y1, Y2, Y3, Y4 | L, L2, R, R2 | | Circle, Clear, Pass | B, A, Y |
| A, B | A, B | | View | Start |
| Start | Start | | Escape | Select |
| Sound | Select | | | |

| Pokémon Mini | RetroPad |
| --- | --- |
| D-pad | D-pad |
| A, B | B, A |
| C | R |
| Power | Select |
| Shake (the shock sensor) | L |

| Game Master | RetroPad |
| --- | --- |
| D-pad | D-pad |
| A, B | A, B |
| Start, Select | Start, Select |

| Game.com | RetroPad |
| --- | --- |
| D-pad | D-pad |
| A, B, C, D | Y, B, A, X |
| Menu, Pause | Select, Start |
| Sound | L |
| Touch screen | Pointer (a touch, or the mouse) |

The Game.com starts in its own menu: highlight Cartridge with the D-pad (or touch it) and press A to
start the game.

The Pokémon Mini's rumble runs the controller's (Input > Rumble), and its slow LCD blends flickering
pixels into greys (Video > LCD Ghosting; Off shows each frame as drawn). A save PokeMini wrote,
`<game>.eep` in the saves folder, is read when there is no `.srm` yet. Media and Saves > Pokemon Mini
EEPROM set to Shared keeps one EEPROM for every game, `arqPCKT/pokemini.eeprom` in the saves folder, as
the console has: the clock set in one game holds in all, and, as on the console, it has room for only
a few games' saves.

A game played upright turns the picture a quarter left, and the console reads the pads turned with it,
so the D-pad still steers. Upright, the console's Y buttons are under the left thumb and its X buttons under the
right, so the X buttons go on the face buttons, each where it is in the picture:

| WonderSwan, upright | RetroPad |
| --- | --- |
| Y buttons (the left thumb's) | D-pad |
| X buttons (the right thumb's), as top, right, bottom, left | X, A, B, Y (right and left on L2 and R2 too) |
| B, A | L, R |
| Start, Sound | Start, Select |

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
and of all the sound; `PCKT_BIOS=<folder>` gives it the BIOS files under MAME's names (without it, the open
BIOSes run). `openbiostest tests` checks the open BIOSes' calls. `coretest <core>
<game>` drives any libretro core and checks that a save state taken and loaded again replays the same
picture and sound; its variables are listed at the top of `tests/coretest.c`.

## Credits

Code taken from other projects, each under its own license (see License):

- **RetroArch** (MIT, public domain): libretro-common, the LZMA SDK and rcheevos, in Arqulators'
  `deps/`.
- **stb_truetype** (Sean Barrett, public domain or MIT): the app's text, in Arqulators' `app/`.
- **Inter** (The Inter Project Authors) and **Chakra Petch** (The Chakra Petch Project Authors),
  OFL-1.1: the app's fonts.

- **ares** (ISC: the ares team, Near and others): the WonderSwans (`src/ws`) and their V30MZ (Arqulators'
  `cpu/v30`), ported to C. Its Neo Geo Pocket and TLCS-900/H are to come.

## License

Distributed under the GNU General Public License, version 2 or (at your option) any later version
(`LICENSE`). Each part keeps its own notice:

| Part | License |
| --- | --- |
| `src/`, `bios/`, `libretro/`, `tests/`, `app/`, `app.cmake` | GPL-2.0-or-later |
| Code ported from ares, as it comes | GPL-2.0-or-later, and ares's ISC license (`LICENSES/ISC-ares.txt`) |
| `arqulators/` | Arqulators' own (see its README) |
