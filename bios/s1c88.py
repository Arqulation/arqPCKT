# Copyright (c) 2026 Magnominus
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""The Epson S1C88's instructions, as its Core CPU Manual (MF658-05a) codes them: those the Pokemon mini's BIOS
uses and their neighbours. In a pattern n is a byte, w a word (low byte first), r a branch's byte and R its word,
both counted from the branch's last byte, as the manual has them."""
from asm import Error

R8, R16 = ["a", "b", "l", "h"], ["ba", "hl", "ix", "iy"]
SOURCES = R8 + ["[br:n]", "[hl]", "[ix]", "[iy]"]
TABLE = {}


def add(text, *code):
    TABLE[text] = code


for i, d in enumerate(R8):
    for j, s in enumerate(SOURCES):
        add("ld %s,%s" % (d, s), 0x40 + 8 * i + j, *("n" if s == "[br:n]" else ""))
    add("ld %s,#n" % d, 0xB0 + i, "n")
    add("ld %s,[w]" % d, 0xCE, 0xD0 + i, "w")
    add("ld [w],%s" % d, 0xCE, 0xD4 + i, "w")
    add("inc " + d, 0x80 + i)
    add("dec " + d, 0x88 + i)
    add("push " + d, 0xCF, 0xB0 + i)
    add("pop " + d, 0xCF, 0xB4 + i)
for i, r in enumerate(R8):
    for j, m in enumerate(["[ix+n]", "[iy+n]"]):
        add("ld %s,%s" % (r, m), 0xCE, 0x40 + 8 * i + j, "n")
        add("ld %s,%s" % (m, r), 0xCE, 0x44 + 8 * i + j, "n")
for j, m in enumerate(["[ix+l]", "[iy+l]"]):
    for i, r in enumerate(R8):
        add("ld %s,%s" % (r, m), 0xCE, 0x42 + 8 * i + j)
    for i, op in enumerate(["add", "adc", "sub", "sbc", "and", "or", "cp", "xor"]):
        add("%s a,%s" % (op, m), 0xCE, 0x02 + 8 * i + j)
for i, t in enumerate(["ix,ba", "ix,hl", "iy,ba", "iy,hl"]):
    add("add " + t, 0xCF, 0x40 + i)
for i, s in enumerate(R16):
    add("add ba," + s, 0xCF, i)
    add("add hl," + s, 0xCF, 0x20 + i)
    add("ld %s,[iy]" % s, 0xCF, 0xD8 + i)
for i, d in enumerate(["[ix]", "[hl]", "[iy]", "[br:n]"]):
    for j, s in enumerate(R8):
        add("ld %s,%s" % (d, s), 0x60 + 8 * i + j, *("n" if d == "[br:n]" else ""))
for i, d in enumerate(["[hl]", "[ix]", "[iy]"]):
    add("ld %s,#n" % d, 0xB5 + i, "n")
for i, d in enumerate(R16):
    add("ld %s,#w" % d, 0xC4 + i, "w")
    add("ld %s,[w]" % d, 0xB8 + i, "w")
    add("ld [w],%s" % d, 0xBC + i, "w")
    add("add %s,#w" % d, 0xC0 + i, "w")
    add("sub %s,#w" % d, 0xD0 + i, "w")
    add("cp %s,#w" % d, 0xD4 + i, "w")
    add("inc " + d, 0x90 + i)
    add("dec " + d, 0x98 + i)
    add("push " + d, 0xA0 + i)
    add("pop " + d, 0xA8 + i)
    add("ld sp," + d, 0xCF, 0xF0 + i)
    add("ld %s,[sp+n]" % d, 0xCF, 0x70 + i, "n")
    add("ld [sp+n],%s" % d, 0xCF, 0x74 + i, "n")
    for j, s in enumerate(R16):
        add("ld %s,%s" % (d, s), 0xCF, 0xE0 + 4 * i + j)
for i, op in enumerate(["add", "adc", "sub", "sbc", "and", "or", "cp", "xor"]):
    for j, s in enumerate(["a", "b", "#n", "[hl]", "[br:n]", "[w]", "[ix]", "[iy]"]):
        add("%s a,%s" % (op, s), 8 * i + j, *("n" if "n" in s else "w" if "w" in s else ""))
for i, op in enumerate(["and", "or", "xor", "cp", "bit", "ld"]):
    add(op + " [br:n],#n", 0xD8 + i, "n", "n")
for i, op in enumerate(["and", "or", "xor", "ld"]):
    add(op + " sc,#n", 0x9C + i, "n")
for i, r in enumerate(["br", "ep", "ip", "sc"]):
    add("push " + r, 0xA4 + i)
    add("pop " + r, 0xAC + i)
for i, r in enumerate(["nb", "ep", "xp", "yp"]):
    add("ld %s,#n" % r, 0xCE, 0xC4 + i, "n")
    add("ld a," + r, 0xCE, 0xC8 + i)
    add("ld %s,a" % r, 0xCE, 0xCC + i)
for i, c in enumerate(["c,", "nc,", "z,", "nz,"]):
    add("cars %sr" % c, 0xE0 + i, "r")
    add("jrs %sr" % c, 0xE4 + i, "r")
    add("carl %sR" % c, 0xE8 + i, "R")
    add("jrl %sR" % c, 0xEC + i, "R")
for text, code in {"cars r": (0xF0, "r"), "jrs r": (0xF1, "r"), "carl R": (0xF2, "R"), "jrl R": (0xF3, "R"),
                   "jp hl": (0xF4,), "djr nz,r": (0xF5, "r"), "swap a": (0xF6,), "ret": (0xF8,), "rete": (0xF9,),
                   "int [n]": (0xFC, "n"), "jp [n]": (0xFD, "n"), "nop": (0xFF,), "ld br,#n": (0xB4, "n"),
                   "bit a,#n": (0x96, "n"), "bit b,#n": (0x97, "n"), "bit [hl],#n": (0x95, "n"),
                   "ex ba,hl": (0xC8,), "ex a,b": (0xCC,), "halt": (0xCE, 0xAE), "slp": (0xCE, 0xAF),
                   "sll a": (0xCE, 0x84), "srl a": (0xCE, 0x8C), "rr a": (0xCE, 0x98), "cpl a": (0xCE, 0xA0),
                   "inc [hl]": (0x86,), "dec [hl]": (0x8E,), "ld a,br": (0xCE, 0xC0), "ld a,sc": (0xCE, 0xC1),
                   "ld sp,#w": (0xCF, 0x6E, "w"), "push all": (0xCF, 0xB8), "push ale": (0xCF, 0xB9),
                   "pop all": (0xCF, 0xBC), "pop ale": (0xCF, 0xBD)}.items():
    add(text, *code)


def kind(op, operand):
    """An operand as a pattern, with the expression in it."""
    o = operand.lower().replace(" ", "")
    if op in ("cars", "jrs", "djr", "carl", "jrl") and o not in ("c", "nc", "z", "nz"):
        return ("R" if op in ("carl", "jrl") else "r"), operand
    if o.startswith("#"):
        return "#", operand[1:]
    if o.startswith("[br:"):
        return "[br:n]", operand.strip()[4:-1]
    if o in ("[ix+l]", "[iy+l]"):
        return o, None
    if o[:4] in ("[sp+", "[ix+", "[iy+"):
        return o[:4] + "n]", operand.strip()[1:-1].split("+", 1)[1]
    if o.startswith("[") and o not in ("[hl]", "[ix]", "[iy]"):
        return ("[n]" if op in ("int", "jp") else "[w]"), operand.strip()[1:-1]
    return o, None


def cpu(asm, op, operands):
    kinds = [kind(op, o) for o in operands]
    texts = [k for k, _ in kinds]
    for imm in ("n", "w"):
        code = TABLE.get(op + (" " + ",".join("#" + imm if t == "#" else t for t in texts) if texts else ""))
        if code:
            break
    else:
        raise Error("no such instruction")
    values = [asm.value(e) for _, e in kinds if e is not None]
    out = []
    for c in code:
        if isinstance(c, int):
            out.append(c)
            continue
        v = values.pop(0)
        if c == "n":
            if not -128 <= v <= 255:
                raise Error("past a byte: %x" % v)
            out.append(v & 0xFF)
        elif c == "w":
            out += [v & 0xFF, v >> 8 & 0xFF]
        elif c == "r":
            d = v - (asm.pc + len(out))
            if asm.final and not -128 <= d <= 127:
                raise Error("too far for a short branch")
            out.append(d & 0xFF)
        else:
            d = v - (asm.pc + len(out) + 1)
            out += [d & 0xFF, d >> 8 & 0xFF]
    return out
