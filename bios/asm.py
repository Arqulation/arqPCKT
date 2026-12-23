# Copyright (c) 2026 Magnominus
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""The assembler both BIOSes are built with: lines, labels, expressions and data, in two passes. Each CPU's
instructions are a table in its own file (s1c88.py, tlcs900.py), so building needs nothing but Python.

A line is  label:  instruction  ; comment.  A label starting with a dot belongs to the last one without. Directives:
.org address, .equ name value, .db .dw .dl (numbers or "text"), .fill count value, .align n, .include file, and
.font file: 256 characters of eight bytes, from a drawing of them."""
import os
import re


class Error(Exception):
    pass


NAME = re.compile(r"\.?[A-Za-z_][A-Za-z_0-9.]*")


def split(text, by=","):
    """Split at commas outside quotes and brackets."""
    out, depth, quote, at = [], 0, "", ""
    for c in text:
        if quote:
            quote = "" if c == quote else quote
        elif c in "\"'":
            quote = c
        elif c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        elif c == by and not depth:
            out.append(at.strip())
            at = ""
            continue
        at += c
    if at.strip() or out:
        out.append(at.strip())
    return out


def font(path):
    """Characters drawn eight to a band, a # for each dot, under the code of the band's first; a byte each row."""
    image, code, row = bytearray(256 * 8), 0, 0
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip()
            if line.startswith("# ") or not line:
                continue
            if len(line) == 2:
                code, row = int(line, 16), 0
                continue
            for i, dots in enumerate(line.split(" ")):
                image[(code + i) * 8 + row] = int(dots.replace("#", "1").replace(".", "0"), 2)
            row += 1
    return image


class Assembler:
    def __init__(self, cpu, base, size, fill=0xFF):
        self.cpu, self.base, self.size = cpu, base, size
        self.image = bytearray([fill]) * size
        self.used = bytearray(size)
        self.symbols = {}
        self.scope = ""
        self.final = False
        self.pc = base
        self.lengths = []  # each instruction's length in the pass before, so a form never changes size late

    # ---- Expressions: numbers (10, 0x10, 0b10, 'c'), names, $ (this address), + - * / % & | ^ << >> ~ ( )

    def value(self, text):
        unknown = []

        def name(m):
            n = m.group(0)
            full = self.scope + n if n.startswith(".") else n
            if full in self.symbols:
                return str(self.symbols[full])
            unknown.append(n)
            return str(self.pc)

        t = re.sub(r"'(.)'", lambda m: str(ord(m.group(1))), text)
        t = t.replace("$", " %d " % self.pc)
        t = re.sub(r"0[xb][0-9A-Fa-f]+|" + NAME.pattern + r"|\d+",
                   lambda m: m.group(0) if m.group(0)[0].isdigit() else name(m), t)
        if unknown and self.final:
            raise Error("unknown name " + unknown[0])
        if not re.fullmatch(r"[0-9A-Fa-fxb+\-*/%&|^<>~() ]+", t):
            raise Error("not a number: " + text)
        return int(eval(t.replace("/", "//"), {"__builtins__": {}}))

    def known(self, text):
        """The value if every name in it is defined already, else None (for picking a short form)."""
        final, self.final = self.final, True
        try:
            return self.value(text)
        except (Error, SyntaxError):
            return None
        finally:
            self.final = final

    # ---- Output

    def emit(self, data):
        for b in data:
            at = self.pc - self.base
            if not 0 <= at < self.size:
                raise Error("outside the image: %06x" % self.pc)
            if self.final:
                if self.used[at]:
                    raise Error("written twice: %06x" % self.pc)
                self.used[at] = 1
                self.image[at] = b & 0xFF
            self.pc += 1

    def directive(self, op, rest):
        if op == ".org":
            self.pc = self.value(rest)
        elif op == ".equ":
            name, value = rest.split(None, 1)
            self.symbols[name] = self.value(value)
        elif op in (".db", ".dw", ".dl"):
            width = {".db": 1, ".dw": 2, ".dl": 4}[op]
            for item in split(rest):
                if item.startswith('"'):
                    self.emit(item[1:-1].encode("latin-1"))
                else:
                    self.emit((self.value(item) & (1 << 8 * width) - 1).to_bytes(width, "little"))
        elif op == ".fill":
            count, value = split(rest)
            self.emit([self.value(value)] * self.value(count))
        elif op == ".font":
            self.emit(font(os.path.join(self.folder, rest)))
        elif op == ".align":
            n = self.value(rest)
            while self.pc % n:
                self.pc += 1
        else:
            raise Error("unknown directive " + op)

    def lines(self, path):
        with open(path, encoding="utf-8") as f:
            for number, line in enumerate(f, 1):
                text, quote = "", ""
                for c in line.rstrip("\n"):
                    if quote:
                        quote = "" if c == quote else quote
                    elif c in "\"":
                        quote = c
                    elif c == ";":
                        break
                    text += c
                m = re.match(r"\s*\.include\s+\"(.*)\"", text)
                if m:
                    yield from self.lines(os.path.join(os.path.dirname(path), m.group(1)))
                else:
                    yield path, number, text

    def run(self, path):
        self.folder = os.path.dirname(path)
        source = list(self.lines(path))
        before = None
        for attempt in range(8):
            self.pc, self.scope, starts = self.base, "", dict(self.symbols)
            for where, number, text in source:
                try:
                    self.line(text)
                except (Error, ValueError, KeyError) as e:
                    raise SystemExit("%s:%d: %s\n    %s" % (where, number, e, text.strip()))
            if self.final:
                return self
            if before == self.symbols:
                self.final = True  # every address has settled: the last pass writes
            before = dict(self.symbols)
            if attempt == 6:
                raise SystemExit("addresses don't settle")
        return self

    def line(self, text):
        while True:
            m = re.match(r"\s*(" + NAME.pattern + r"):", text)
            if not m:
                break
            name = m.group(1)
            if name.startswith("."):
                name = self.scope + name
            else:
                self.scope = name
            if self.final and self.symbols.get(name) != self.pc:
                raise Error("label moved or defined twice: " + name)
            self.symbols[name] = self.pc
            text = text[m.end():]
        text = text.strip()
        if not text:
            return
        parts = text.split(None, 1)
        op, rest = parts[0].lower(), parts[1] if len(parts) > 1 else ""
        if op.startswith("."):
            self.directive(op, rest)
        else:
            self.emit(self.cpu(self, op, split(rest)))


def listing(image, name, comment):
    """The image as C, for the core to hold."""
    out = ["/* Copyright (c) 2026 Magnominus", " *", " * SPDX-License-Identifier: GPL-2.0-or-later */", "",
           "// " + comment, "// Built by bios/build.py; change the source there, not this.", "",
           '#include "openbios.h"', "", "const uint8_t %s[%d] = {" % (name, len(image))]
    # Runs of one byte to a designator, so the empty space doesn't fill the file
    at = 0
    while at < len(image):
        end = at
        while end < len(image) and image[end] == image[at]:
            end += 1
        if end - at >= 32:
            out.append("\t[%d ... %d] = 0x%02x," % (at, end - 1, image[at]))
            at = end
            continue
        stop = at + 1
        while stop < len(image) and stop - at < 16:
            if image[stop:stop + 32] == bytes([image[stop]]) * 32:
                break
            stop += 1
        out.append("\t[%d] = %s," % (at, ", ".join("0x%02x" % b for b in image[at:stop])))
        at = stop
    return "\n".join(out + ["};", ""])
