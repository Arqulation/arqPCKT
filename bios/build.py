#!/usr/bin/env python3
# Copyright (c) 2026 Magnominus
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds arqPCKT's open BIOSes: bios/pokemini.min from pokemini.s, bios/ngp.rom from ngp.s, and bios/ws.rom and
wsc.rom from ws.s and wsc.s, and each image as C in src/, which is built into the core. python3 bios/build.py; with --check, only says whether what's there is up to date."""
import pathlib
import sys

here = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import asm  # noqa: E402
import s1c88  # noqa: E402
import tlcs900  # noqa: E402
import v30  # noqa: E402

BIOSES = [
    ("pokemini.s", s1c88.cpu, 0x000000, 0x1000, "pokemini.min", "openbios-pokemini.c", "openBiosPokemonMini",
     "arqPCKT's open Pokemon mini BIOS"),
    ("ngp.s", tlcs900.cpu, 0xFF0000, 0x10000, "ngp.rom", "openbios-ngp.c", "openBiosNeoGeoPocket",
     "arqPCKT's open Neo Geo Pocket and Neo Geo Pocket Color BIOS"),
    ("ws.s", v30.cpu, 0x0000, 0x1000, "ws.rom", "openbios-ws.c", "openBiosWonderSwan",
     "arqPCKT's open WonderSwan boot ROM"),
    ("wsc.s", v30.cpu, 0x0000, 0x2000, "wsc.rom", "openbios-wsc.c", "openBiosWonderSwanColor",
     "arqPCKT's open WonderSwan Color and SwanCrystal boot ROM"),
]


# The programs that try them (tests/openbiostest.c)
TESTS = [
    ("openbios-pokemini.s", s1c88.cpu, 0x000000, 0x4000, "openbios-pokemini.min"),
    ("openbios-ngp.s", tlcs900.cpu, 0x200000, 0x1000, "openbios-ngp.ngc"),
]


def main():
    check = "--check" in sys.argv[1:]
    stale = False
    for source, cpu, base, size, image, c, name, comment in BIOSES:
        built = asm.Assembler(cpu, base, size).run(str(here / source))
        for path, data in ((here / image, bytes(built.image)),
                           (here.parent / "src" / c, asm.listing(built.image, name, comment).encode())):
            old = path.read_bytes() if path.exists() else None
            if old != data:
                stale = True
                if not check:
                    path.write_bytes(data)
        print("%s: %d of %d bytes used" % (image, sum(built.used), size))
        if "--symbols" in sys.argv[1:]:
            for symbol, value in sorted(built.symbols.items(), key=lambda s: s[1]):
                print("  %06x %s" % (value, symbol))
    for source, cpu, base, size, image in TESTS:
        path = here.parent / "tests" / image
        data = bytes(asm.Assembler(cpu, base, size).run(str(here.parent / "tests" / source)).image)
        if not path.exists() or path.read_bytes() != data:
            stale = True
            if not check:
                path.write_bytes(data)
    if check and stale:
        raise SystemExit("the images aren't what the sources build")


main()
