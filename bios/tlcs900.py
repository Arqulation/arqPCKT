# Copyright (c) 2026 Magnominus
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""The Toshiba TLCS-900/H's instructions, as its CPU manual codes them, for the Neo Geo Pockets' BIOS.

Written as Toshiba writes them, but for the size where no register gives it: ld.b (0x6f82),0 (.b .w .l). Memory is
in brackets: (xhl) (xhl+4) (xhl+a) (xhl+bc) (-xhl) (xhl+) (address), the address in the shortest form it fits. A
register of a bank not in use is named with it: a3, rw3, xhl3 (w3 would read as a word's name, so W is rw too)."""
import re

from asm import Error

BYTES, WORDS = "w a b c d e h l".split(), "wa bc de hl ix iy iz sp".split()
LONGS = ["x" + w for w in WORDS]
CONDITIONS = {n: i for i, names in enumerate(
    "f lt le ule ov mi,m eq,z ult,c t ge gt ugt nov pl,p ne,nz uge,nc".split()) for n in names.split(",")}
SHIFTS = {n: i for i, n in enumerate("rlc rrc rl rr sla sra sll srl".split())}
ALU = {"add": 0, "adc": 1, "sub": 2, "sbc": 3, "and": 4, "xor": 5, "or": 6, "cp": 7}
PLAIN = {"nop": [0x00], "halt": [0x05], "reti": [0x07], "incf": [0x0C], "decf": [0x0D], "rcf": [0x10],
         "scf": [0x11], "ccf": [0x12], "zcf": [0x13]}
BLOCK = {"ldi": 0x10, "ldir": 0x11, "ldd": 0x12, "lddr": 0x13}
COMPARE = {"cpi": 0x14, "cpir": 0x15, "cpd": 0x16, "cpdr": 0x17}
CARRY = {"andcf": 0, "orcf": 1, "xorcf": 2, "ldcf": 3, "stcf": 4}
BITS = {"tset": 0xA8, "res": 0xB0, "set": 0xB8, "chg": 0xC0, "bit": 0xC8}
CONTROL = {"%s%d" % (n, i): (base + 4 * i, size) for n, base, size in
           (("dmas", 0x00, 4), ("dmad", 0x10, 4), ("dmac", 0x20, 2), ("dmam", 0x22, 1)) for i in range(4)}
CONTROL["intnest"] = (0x3C, 2)
BANKED = {n: at for at, n in enumerate("a w qa qw c b qc qb e d qe qd l h ql qh".split())}


class Reg:
    """A register: its size, its 3-bit code where it has one, and its full 8-bit id."""

    def __init__(self, size, code, number):
        self.size, self.code, self.number = size, code, number


def register(text):
    t = text.lower()
    if t in BYTES:
        return Reg(1, BYTES.index(t), 0xE0 + BANKED[t])
    if t in WORDS:
        return Reg(2, WORDS.index(t), 0xE0 + 4 * WORDS.index(t))
    if t in LONGS:
        return Reg(4, LONGS.index(t), 0xE0 + 4 * LONGS.index(t))
    m = re.fullmatch(r"q(wa|bc|de|hl|ix|iy|iz|sp)", t)
    if m:
        return Reg(2, None, 0xE2 + 4 * WORDS.index(m.group(1)))
    if t in BANKED:
        return Reg(1, None, 0xE0 + BANKED[t])
    m = re.fullmatch(r"(xwa|xbc|xde|xhl|wa|bc|de|hl|rw|q?[abcdehl]|qw)([0-3])", t)
    if m:
        name, bank = m.group(1), 16 * int(m.group(2))
        if name[0] == "x":
            return Reg(4, None, bank + 4 * LONGS.index(name))
        if len(name) == 2 and name in WORDS:
            return Reg(2, None, bank + 4 * WORDS.index(name))
        return Reg(1, None, bank + BANKED[name.replace("rw", "w")])
    return None


def little(value, size):
    return list((value & (1 << 8 * size) - 1).to_bytes(size, "little"))


def immediate(asm, text, size):
    value = asm.value(text)
    if asm.final and not -(1 << 8 * size - 1) <= value < 1 << 8 * size:
        raise Error("%s doesn't fit %d bytes" % (text, size))
    return little(value, size)


def small(asm, text, low, high):
    value = asm.known(text)
    return value if value is not None and low <= value <= high else None


def displacement(asm, target, length, size):
    value = asm.value(target) - (asm.pc + length)
    if asm.final and not -(1 << 8 * size - 1) <= value < 1 << 8 * size - 1:
        raise Error("too far: " + target)
    return little(value, size)


def memory(asm, text, base, step=None):
    """The bytes that address memory. base is 0x80, 0x90 or 0xa0 for a source of that size, 0xb0 for a target (and
    step how far (-xhl) or (xhl+) moves then)."""
    inner = text[1:-1].strip()
    wide = base + 0x40
    m = re.fullmatch(r"-\s*(x\w+)|(x\w+)\s*\+", inner, re.I)
    if m:
        r = register(m.group(1) or m.group(2))
        size = {0x80: 1, 0x90: 2, 0xA0: 4}.get(base, step)
        return [wide + (4 if m.group(1) else 5), r.number + {1: 0, 2: 1, 4: 2}[size]]
    m = re.fullmatch(r"(x\w+)\s*(?:([+-])\s*(.+))?", inner, re.I)
    r = register(m.group(1)) if m else None
    if r and r.size == 4:
        if not m.group(2):
            return [base + r.code] if r.code is not None else [wide + 3, r.number]
        index = register(m.group(3))
        if index:
            if index.size > 2 or m.group(2) == "-":
                raise Error("not an index: " + text)
            return [wide + 3, 0x03 if index.size == 1 else 0x07, r.number, index.number]
        value = small(asm, m.group(2) + "(" + m.group(3) + ")", -128, 127)
        if value is not None and r.code is not None:
            return [base + 8 + r.code] + little(value, 1)
        return [wide + 3, r.number + 1] + immediate(asm, m.group(2) + "(" + m.group(3) + ")", 2)
    value = asm.known(inner)
    size = 3 if value is None or value > 0xFFFF else 2 if value > 0xFF else 1
    return [wide + size - 1] + immediate(asm, inner, size)


def on_register(r):
    """The bytes before an instruction on a register."""
    group = {1: 0xC0, 2: 0xD0, 4: 0xE0}[r.size]
    return [group + 8 + r.code] if r.code is not None else [group + 7, r.number]


def is_memory(text):
    return text.startswith("(") and text.endswith(")")


def cpu(asm, op, args):
    op, _, suffix = op.partition(".")
    size = {"b": 1, "w": 2, "l": 4, "": None}[suffix]
    source = {1: 0x80, 2: 0x90, 4: 0xA0}
    n = len(args)
    regs = [register(a) for a in args]
    first, second = (regs + [None, None])[:2]
    mem = [is_memory(a) for a in args]

    if op in PLAIN and not n:
        return PLAIN[op]
    if op == "ei":
        return [0x06, small(asm, args[0], 0, 7) if n else 0]
    if op == "di":
        return [0x06, 7]
    if op == "ldf":
        return [0x17, small(asm, args[0], 0, 3)]
    if op == "swi":
        return [0xF8 + small(asm, args[0], 0, 7)]
    if op == "ret":
        return [0xB0, 0xF0 + CONDITIONS[args[0].lower()]] if n else [0x0E]
    if op == "retd":
        return [0x0F] + immediate(asm, args[0], 2)
    if op == "ex" and [a.lower() for a in args] == ["f", "f'"]:
        return [0x16]
    if op in BLOCK:  # ldir is (xde+),(xhl+), and the other pair where it's given
        return [(0x93 if size == 2 else 0x83) + (2 if n and "xix" in args[0].lower() else 0), BLOCK[op]]
    if op in COMPARE:  # cpir a,(xhl+)
        r = register(args[1].strip("()+- "))
        return [source[first.size] + r.code, COMPARE[op]]

    if op in ("jr", "jrl", "calr", "jp", "call", "djnz"):
        if op == "djnz":
            r = first if n == 2 else register("b")
            head = on_register(r) + [0x1C]
            return head + displacement(asm, args[-1], len(head) + 1, 1)
        condition = CONDITIONS[args[0].lower()] if n == 2 else 8
        if op == "jr":
            return [0x60 + condition] + displacement(asm, args[-1], 2, 1)
        if op == "jrl":
            return [0x70 + condition] + displacement(asm, args[-1], 3, 2)
        if op == "calr":
            return [0x1E] + displacement(asm, args[-1], 3, 2)
        if mem[-1]:  # jp (xhl): to the address in it
            return memory(asm, args[-1], 0xB0) + [(0xD0 if op == "jp" else 0xE0) + condition]
        if n == 2:
            return [0xF2] + immediate(asm, args[1], 3) + [(0xD0 if op == "jp" else 0xE0) + condition]
        return [0x1B if op == "jp" else 0x1D] + immediate(asm, args[0], 3)

    if op in ("push", "pop"):
        push = op == "push"
        name = args[0].lower()
        if name == "sr":
            return [0x02 if push else 0x03]
        if name == "f":
            return [0x18 if push else 0x19]
        if name == "a":
            return [0x14 if push else 0x15]
        if first and first.size > 1 and first.code is not None:
            return [{2: 0x28, 4: 0x38}[first.size] + (0 if push else 0x20) + first.code]
        if first:
            return on_register(first) + [0x04 if push else 0x05]
        if mem[0]:
            return memory(asm, args[0], source[size]) + [0x04] if push else \
                memory(asm, args[0], 0xB0) + [{1: 0x04, 2: 0x06}[size]]
        return [{1: 0x09, 2: 0x0B}[size]] + immediate(asm, args[0], size)

    if op == "ldc":
        control = args[0].lower() in CONTROL
        number, width = CONTROL[args[0 if control else 1].lower()]
        r = second if control else first
        if r.size != width:
            raise Error("a register of %d bytes" % width)
        return on_register(r) + [0x2E if control else 0x2F, number]
    if op == "lda":
        return memory(asm, args[1] if mem[1] else "(" + args[1] + ")", 0xB0) + [{2: 0x20, 4: 0x30}[first.size] + first.code]

    if op == "ld":
        if first and mem[1]:
            if first.code is None:
                raise Error("not from memory: " + args[0])
            return memory(asm, args[1], source[first.size]) + [0x20 + first.code]
        if mem[0] and second:
            if second.code is None:
                raise Error("not to memory: " + args[1])
            return memory(asm, args[0], 0xB0, second.size) + [{1: 0x40, 2: 0x50, 4: 0x60}[second.size] + second.code]
        if first and second:
            if first.size != second.size:
                raise Error("sizes differ")
            if first.code is not None:
                return on_register(second) + [0x88 + first.code]
            return on_register(first) + [0x98 + second.code]
        if first:
            value = small(asm, args[1], 0, 7)
            if value is not None and not (first.size == 1 and first.code is not None):
                return on_register(first) + [0xA8 + value]
            if first.code is not None:
                return [{1: 0x20, 2: 0x30, 4: 0x40}[first.size] + first.code] + immediate(asm, args[1], first.size)
            return on_register(first) + [0x03] + immediate(asm, args[1], first.size)
        if mem[0] and mem[1]:
            return memory(asm, args[0], 0xB0, size) + [{1: 0x14, 2: 0x16}[size]] + immediate(asm, args[1][1:-1], 2)
        if mem[0]:
            short = small(asm, args[0], 0, 0xFF)
            if short is not None:
                return [{1: 0x08, 2: 0x0A}[size], short] + immediate(asm, args[1], size)
            return memory(asm, args[0], 0xB0, size) + [{1: 0x00, 2: 0x02}[size]] + immediate(asm, args[1], size)

    if op == "ex":
        if mem[0]:
            return memory(asm, args[0], source[second.size]) + [0x30 + second.code]
        return on_register(second) + [0xB8 + first.code]

    if op in ALU:
        i = ALU[op]
        if first and mem[1]:
            return memory(asm, args[1], source[first.size]) + [0x80 + 16 * i + first.code]
        if mem[0] and second:
            return memory(asm, args[0], source[second.size]) + [0x88 + 16 * i + second.code]
        if first and second:
            if first.size != second.size:
                raise Error("sizes differ")
            return on_register(second) + [0x80 + 16 * i + first.code]
        if first:
            value = small(asm, args[1], 0, 7)
            if op == "cp" and value is not None and first.size < 4:
                return on_register(first) + [0xD8 + value]
            return on_register(first) + [0xC8 + i] + immediate(asm, args[1], first.size)
        return memory(asm, args[0], source[size]) + [0x38 + i] + immediate(asm, args[1], size)

    if op in ("inc", "dec"):
        count = small(asm, args[0], 1, 8) & 7
        code = (0x60 if op == "inc" else 0x68) + count
        return on_register(second) + [code] if second else memory(asm, args[1], source[size]) + [code]

    if op in SHIFTS:
        i = SHIFTS[op]
        if n == 1:
            return memory(asm, args[0], source[size]) + [0x78 + i]
        if args[0].lower() == "a":
            return on_register(second) + [0xF8 + i]
        return on_register(second) + [0xE8 + i, small(asm, args[0], 1, 16) & 15]

    if op in CARRY:
        i = CARRY[op]
        if args[0].lower() == "a":
            return (on_register(second) if second else memory(asm, args[1], 0xB0)) + [0x28 + i]
        if second:
            return on_register(second) + [0x20 + i, small(asm, args[0], 0, 15)]
        return memory(asm, args[1], 0xB0) + [0x80 + 8 * i + small(asm, args[0], 0, 7)]
    if op in BITS:
        if second:
            code = {"res": 0x30, "set": 0x31, "chg": 0x32, "bit": 0x33, "tset": 0x34}[op]
            return on_register(second) + [code, small(asm, args[0], 0, 15)]
        return memory(asm, args[1], 0xB0) + [BITS[op] + small(asm, args[0], 0, 7)]

    if op in ("mul", "muls", "div", "divs"):  # the first is the wide one: mul wa,c is WA = A x C
        i = ("mul", "muls", "div", "divs").index(op)
        width = first.size // 2
        # A byte's product is in WA, BC, DE or HL, named by its low byte
        code = 2 * first.code + 1 if width == 1 else first.code
        if second:
            return on_register(second) + [0x40 + 8 * i + code]
        if mem[1]:
            return memory(asm, args[1], source[width]) + [0x40 + 8 * i + code]
        low = Reg(width, code, None)
        return on_register(low) + [0x08 + i] + immediate(asm, args[1], width)

    one = {"cpl": 0x06, "neg": 0x07, "daa": 0x10, "extz": 0x12, "exts": 0x13, "paa": 0x14, "mirr": 0x16}
    if op in one:
        return on_register(first) + [one[op]]
    if op == "scc":
        return on_register(second) + [0x70 + CONDITIONS[args[0].lower()]]
    raise Error("no such instruction: %s %s" % (op, ",".join(args)))
