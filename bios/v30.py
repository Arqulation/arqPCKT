# Copyright (c) 2026 Magnominus
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""The 80186's instructions that the WonderSwans' open boot ROMs use, as Intel's manual codes them, for their V30MZ.

Written as Intel writes them. Memory is in square brackets, its segment before it where it isn't the usual one:
[bx] [si+4] cs:[label]; where no register gives the size, it's on the instruction: mov.w [LINE],8. jmp and call reach
anywhere, the conditional jumps and jr 127 bytes."""
import re

from asm import Error

BYTES, WORDS = "al cl dl bl ah ch dh bh".split(), "ax cx dx bx sp bp si di".split()
SEGMENTS = "es cs ss ds".split()
ALU = {n: i for i, n in enumerate("add or adc sbb and sub xor cmp".split())}
SHIFTS = {"rol": 0, "ror": 1, "rcl": 2, "rcr": 3, "shl": 4, "shr": 5, "sar": 7}
UNARY = {"not": 2, "neg": 3, "mul": 4, "imul": 5, "div": 6, "idiv": 7}
JUMPS = {n: i for i, names in enumerate(
    "jo jno jb,jc jae,jnc je,jz jne,jnz jbe ja js jns jp jnp jl jge jle jg".split()) for n in names.split(",")}
PLAIN = {"cbw": [0x98], "cwd": [0x99], "ret": [0xC3], "hlt": [0xF4], "clc": [0xF8], "stc": [0xF9], "cli": [0xFA],
         "sti": [0xFB], "cld": [0xFC], "nop": [0x90], "movsb": [0xA4], "movsw": [0xA5], "stosb": [0xAA],
         "stosw": [0xAB], "lodsb": [0xAC], "lodsw": [0xAD], "xlat": [0xD7]}
PLAIN.update({"rep_" + n: [0xF3] + PLAIN[n] for n in ("movsb", "movsw", "stosb", "stosw")})
PLAIN.update({"cs_" + n: [0x2E] + PLAIN[n] for n in ("lodsb", "lodsw")})
MODES = {frozenset(m.split("+")): i for i, m in enumerate("bx+si bx+di bp+si bp+di si di bp bx".split())}


def little(value, size):
    return list((value & (1 << 8 * size) - 1).to_bytes(size, "little"))


def signed8(asm, text):
    value = asm.known(text)
    return value is not None and -128 <= value <= 127


def memory(asm, text, field):
    """The segment's prefix, then the ModRM byte with field in its middle, and the displacement."""
    prefix = []
    if text[2] == ":":
        prefix, text = [0x26 + 8 * SEGMENTS.index(text[:2].lower())], text[3:]
    registers, rest = set(), ""
    for sign, term in re.findall(r"([+-]?)([^+-]+)", text[1:-1]):
        if term.strip().lower() in WORDS:
            registers.add(term.strip().lower())
        else:
            rest += (sign or "+") + term.strip()
    if not registers:
        return prefix, [field << 3 | 6] + little(asm.value(rest), 2)
    mode = MODES[frozenset(registers)]
    if not rest and mode != 6:
        return prefix, [field << 3 | mode]
    rest = rest or "0"
    if signed8(asm, rest):
        return prefix, [0x40 | field << 3 | mode] + little(asm.value(rest), 1)
    return prefix, [0x80 | field << 3 | mode] + little(asm.value(rest), 2)


def relative(asm, target, length, size):
    value = asm.value(target) - (asm.pc + length)
    if asm.final and not -(1 << 8 * size - 1) <= value < 1 << 8 * size - 1:
        raise Error("too far: " + target)
    return little(value, size)


def cpu(asm, op, args):
    op, _, suffix = op.partition(".")
    low = [a.lower() for a in args]
    if op in PLAIN and not args:
        return PLAIN[op]
    if op in JUMPS:
        return [0x70 + JUMPS[op]] + relative(asm, args[0], 2, 1)
    if op in ("jr", "loop", "jcxz"):
        return [{"jr": 0xEB, "loop": 0xE2, "jcxz": 0xE3}[op]] + relative(asm, args[0], 2, 1)
    if op in ("jmp", "call"):
        return [0xE9 if op == "jmp" else 0xE8] + relative(asm, args[0], 3, 2)
    if op == "jmpf":  # segment, offset
        return [0xEA] + little(asm.value(args[1]), 2) + little(asm.value(args[0]), 2)
    if op in ("in", "out"):
        port, r = (args[1], low[0]) if op == "in" else (args[0], low[1])
        code = (0xE4 if op == "in" else 0xE6) + (r == "ax")
        return [code + 8] if port.lower() == "dx" else [code] + little(asm.value(port), 1)
    if op in ("push", "pop") and low[0] in SEGMENTS:
        return [(0x06 if op == "push" else 0x07) + 8 * SEGMENTS.index(low[0])]
    if op in ("push", "pop"):
        return [(0x50 if op == "push" else 0x58) + WORDS.index(low[0])]

    size = {"b": 1, "w": 2, "": 0}[suffix]
    for a in low:
        size = size or (1 if a in BYTES else 2 if a in WORDS else 0)
    names = BYTES if size == 1 else WORDS
    wide = size == 2
    mem = [a.endswith("]") for a in args]

    def place(at, field):
        """Operand at as a register or memory, the instruction's other field, and any prefix."""
        if mem[at]:
            return memory(asm, args[at], field)
        return [], [0xC0 | field << 3 | names.index(low[at])]

    def coded(code, at, field, after=()):
        prefix, rest = place(at, field)
        return prefix + [code] + rest + list(after)

    if op == "mov" and low[0] in SEGMENTS:
        return [0x8E, 0xC0 | SEGMENTS.index(low[0]) << 3 | WORDS.index(low[1])]
    if op == "mov" and low[1] in SEGMENTS:
        return [0x8C, 0xC0 | SEGMENTS.index(low[1]) << 3 | WORDS.index(low[0])]
    if not size:
        raise Error("no size")
    if op in ("inc", "dec"):
        if wide and not mem[0]:
            return [(0x40 if op == "inc" else 0x48) + WORDS.index(low[0])]
        return coded(0xFE + wide, 0, op == "dec")
    if op in UNARY:
        return coded(0xF6 + wide, 0, UNARY[op])
    if op in SHIFTS:
        if low[1] == "cl":
            return coded(0xD2 + wide, 0, SHIFTS[op])
        if low[1] == "1":
            return coded(0xD0 + wide, 0, SHIFTS[op])
        return coded(0xC0 + wide, 0, SHIFTS[op], little(asm.value(args[1]), 1))
    second = low[1] in names
    if op == "xchg":
        return coded(0x86 + wide, 1, names.index(low[0])) if mem[1] else coded(0x86 + wide, 0, names.index(low[1]))
    base = {"mov": 0x88, "test": 0x84}.get(op, 8 * ALU[op] if op in ALU else None)
    if base is None:
        raise Error("no such instruction")
    if second:
        return coded(base + wide, 0, names.index(low[1]))
    if mem[1]:
        return coded(base + (0 if op == "test" else 2) + wide, 1, names.index(low[0]))
    value = little(asm.value(args[1]), size)
    if op == "mov":
        return coded(0xC6 + wide, 0, 0, value) if mem[0] else [0xB0 + 8 * wide + names.index(low[0])] + value
    if op == "test":
        return coded(0xF6 + wide, 0, 0, value)
    if wide and signed8(asm, args[1]):
        return coded(0x83, 0, ALU[op], value[:1])
    return coded(0x80 + wide, 0, ALU[op], value)
