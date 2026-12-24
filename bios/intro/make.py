# Copyright (c) 2026 Magnominus
#
# SPDX-License-Identifier: GPL-2.0-or-later
"""Writes the open BIOSes' openings' data: bios/intro/ngp.s for the Neo Geo Pockets, pokemini.s for the Pokemon mini,
and ws.s and wsc.s for the WonderSwan and the WonderSwan Color.

ARQ and the system's name in Chakra Petch Bold (SIL Open Font License 1.1, see bios/NOTICE), fading in on two flat
shapes that turn together while a chord arrives, then "Open BIOS" coming in from left to right in bands, and all of
it fading. Every frame is worked out here, so the BIOS only plays it: the shapes' corners, how bright each part is,
and what goes to the sound chip. Needs Pillow and the arqulators submodule's Chakra Petch Bold.
python3 bios/intro/make.py; bios/build.py then builds the BIOSes with it."""
import math
import os

from PIL import Image, ImageDraw, ImageFont

here = os.path.dirname(os.path.abspath(__file__))
FONT = os.path.join(here, "../../arqulators/app/fonts/ChakraPetch-Bold.ttf")

# "Open BIOS", drawn on the pixel grid (arqPSX's and arqGBA's), scaled to each screen
SUBTITLE = """
..#######..............................................########.....###....#######......#######..
.#########.............................................#########....###...#########....#########.
###########............................................##########...###..###########..###########
###.....###............................................###....###...###..###.....###..###.....###
###.....###..###.####......######....###.####..........###....###...###..###.....###..###.....###
###.....###..#########....########...#########.........###....###...###..###.....###..###........
###.....###..##########..##########..##########........#########....###..###.....###..#########..
###.....###..###....###..###....###..###....###........##########...###..###.....###...#########.
###.....###..###....###..##########..###....###........###########..###..###.....###....#########
###.....###..###....###..##########..###....###........###.....###..###..###.....###..........###
###.....###..###....###..##########..###....###........###.....###..###..###.....###..###.....###
###.....###..###....###..###.........###....###........###.....###..###..###.....###..###.....###
###########..##########..##########..###....###........###########..###..###########..###########
.#########...#########....#########..###....###........##########...###...#########....#########.
..#######....###.####......########..###....###........#########....###....#######......#######..
.............###.................................................................................
.............###.................................................................................
.............###.................................................................................
.............###.................................................................................
.............###.................................................................................
"""


def subtitle(scale):
    """The grid at scale, its greys 0-255."""
    grid = SUBTITLE.strip("\n").split("\n")
    big = Image.new("L", (len(grid[0]) * 4, len(grid) * 4), 0)
    for y, row in enumerate(grid):
        for x, c in enumerate(row):
            if c == "#":
                big.paste(255, (x * 4, y * 4, x * 4 + 4, y * 4 + 4))
    return big.resize((round(big.width * scale / 4), round(big.height * scale / 4)), Image.BOX)


def word(text, cap):
    """Text in Chakra Petch Bold with capitals cap pixels high, drawn 4 times larger and averaged down."""
    size = cap * 8
    while True:
        font = ImageFont.truetype(FONT, size)
        m = Image.new("L", (size * 2, size * 2), 0)
        ImageDraw.Draw(m).text((size // 2, size // 2), "H", font=font, fill=255)
        box = m.getbbox()
        if box[3] - box[1] <= cap * 4:
            break
        size -= 1
    m = Image.new("L", (size * len(text) * 2, size * 3), 0)
    ImageDraw.Draw(m).text((size, size), text, font=font, fill=255)
    m = m.crop(m.getbbox())
    pad = Image.new("L", ((m.width + 3) // 4 * 4, (m.height + 3) // 4 * 4), 0)
    pad.paste(m, (0, 0))
    return pad.resize((pad.width // 4, pad.height // 4), Image.BOX)


def ease(t):
    """0 to 1 over t 0-1, slowing to a stop."""
    t = min(1.0, max(0.0, t))
    return 1 - (1 - t) ** 3


def smooth(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


# ==== The Neo Geo Pockets: 160x152, a frame a 60th of a second

W, H = 160, 152
# The shapes' area: screen tile rows AREA_TOP to AREA_TOP + AREA_ROWS - 1, all 20 columns
AREA_TOP, AREA_ROWS = 1, 13
MIDDLE = (80, 60)  # the shapes turn about this, and the name sits on it

# When, in frames: the shapes come in, turning, and the chord with them; the name fades in over them; at ARRIVE
# they're still and the chord has arrived, the shapes brighter a moment; "Open BIOS" comes in from left to right a
# band at a time; then everything fades, and at FRAMES the game starts.
FRAMES, ARRIVE, NAME_IN, REVEAL, BAND_EVERY, BAND_FADE, FADE_OUT, GONE = 300, 96, 24, 112, 3, 10, 228, 276
SHAPES_EVERY = 2  # the shapes are drawn every other frame
SWING, GROW, MOVE = 24, 0.18, (10, 5)
BLOOM, BLOOM_FRAMES = 0.35, 24

# Two long diamonds, one the other turned half way round, set apart so they overlap in a band behind the name.
DIAMOND = [(62, 0), (0, -24), (-62, 0), (0, 24)]
OFFSET = (12, -5)

# Their colours (12 bits, 0BGR as the Color has them; each 0-15) and the black-and-white one's shades (0 white,
# 7 black). The overlap adds the two, as light would.
COLOUR = {"back": (0, 0, 0), "a": (7, 2, 2), "b": (7, 5, 1), "name": (15, 15, 15), "sub": (12, 11, 13)}
COLOUR["both"] = tuple(min(15, x + y) for x, y in zip(COLOUR["a"], COLOUR["b"]))
SHADE = {"back": 7, "a": 5, "b": 6, "both": 3, "name": 0, "sub": 2}


def corners(frame):
    """The shapes' corners on the screen at frame: each turned SWING degrees and larger by GROW, set MOVE further
    apart, coming in to where they rest at ARRIVE."""
    t = 1 - ease(frame / ARRIVE)
    angle, scale = math.radians(SWING * t), 1 + GROW * t
    out = []
    for sign in (1, -1):
        ox, oy = sign * (OFFSET[0] + MOVE[0] * t), sign * (OFFSET[1] - MOVE[1] * t)
        for x, y in DIAMOND:
            x, y = sign * x * scale + ox, sign * y * scale + oy
            out.append((MIDDLE[0] + x * math.cos(angle) - y * math.sin(angle),
                        MIDDLE[1] + x * math.sin(angle) + y * math.cos(angle)))
    return out


def shapeSpans(frame):
    """Each line of the area at frame: where shape A starts and ends, and B, in dots; a start as its end where the
    line misses it."""
    cs, out = corners(frame), []
    for y in range(AREA_TOP * 8, (AREA_TOP + AREA_ROWS) * 8):
        line = []
        for shape in (cs[:4], cs[4:]):
            xs = []
            for (x0, y0), (x1, y1) in zip(shape, shape[1:] + shape[:1]):
                if (y0 <= y + 0.5) != (y1 <= y + 0.5):
                    xs.append(x0 + (y + 0.5 - y0) * (x1 - x0) / (y1 - y0))
            if not xs:  # the corner it's nearest
                xs = [min(shape, key=lambda c: abs(c[1] - y - 0.5))[0]] * 2
            line += [max(0, min(W, math.ceil(x - 0.5))) for x in (min(xs), max(xs))]
        out.append(tuple(line))
    return out


def shapeChange(before, now):
    """What drawShapes needs to turn one frame's shapes into the next's."""
    out = []
    for b, n in zip(before, now):
        columns = set()
        for x0, x1 in zip(b, n):
            if x0 != x1:
                columns |= set(range(min(x0, x1) // 8, (max(x0, x1) - 1) // 8 + 1))
        if not columns:
            out.append(0xFF)
            continue
        out += n
        c = min(columns)
        while c < 20:
            count = 0
            while count < 8 and c + count in columns:
                count += 1
            if count:
                out.append(c << 3 | count - 1)
            c += max(1, count)
        out.append(0xFF)
    return out


def levels(frame):
    """How bright the shapes, the name and each band of "Open BIOS" are at frame, 64 for as drawn."""
    out = 1 - smooth((frame - FADE_OUT) / (GONE - FADE_OUT))
    shapes = smooth(frame / 60) * (1 + BLOOM * max(0.0, 1 - abs(frame - ARRIVE) / BLOOM_FRAMES) *
                                   (1 if frame >= ARRIVE - 6 else 0))
    name = smooth((frame - NAME_IN) / (ARRIVE - NAME_IN))
    bands = [smooth((frame - REVEAL - BAND_EVERY * k) / BAND_FADE) for k in range(BANDS)]
    return [min(255, round(64 * v * out)) for v in [shapes] + bands], name, out


def nameLook(frame):
    """The name's three colours and three shades at frame: it comes out of the shapes' overlap behind it, and the
    first two are its edges, a third and two thirds of the way from that."""
    (shapes, *_), name, out = levels(frame)
    colours, shades = [], []
    behind = tuple(min(15, v * shapes / 64) for v in COLOUR["both"])
    top = blend(behind, tuple(v * out for v in COLOUR["name"]), name, round_=False)
    dark = 7 - min(7, (7 - SHADE["both"]) * shapes / 64)
    light = dark + (7 - (7 - SHADE["name"]) * out - dark) * name
    for k in (1, 2, 3):
        colours.append(colour12(blend(behind, top, k / 3)))
        shades.append(round(dark + (light - dark) * k / 3))
    return colours, shades


# The sound: the T6W28's three square waves at 96000 / (n + 1) Hz, levels 0 (loudest) to 15 (off) in 2 dB steps,
# each set for the left and the right. A cluster of pitches slides into a chord as the shapes come in, which
# arrives with them; two plucks bend up into their notes as "Open BIOS" comes in; it all dies away with the fade.
def divider(hz):
    return max(1, min(1023, round(96000 / hz) - 1))


CHORD = [(196.00, (6, 9)), (261.63, (7, 7)), (329.63, (9, 6))]  # G3, C4, E4: each's levels left, right
CLUSTER = [168.0, 231.0, 207.0]
PLUCKS = [(REVEAL, 369.99, 392.00), (REVEAL + 30, 493.88, 523.25)]  # (frame, from, to): F#4 into G4, B4 into C5


def sound(frame):
    """What each channel is at frame: [(pitch divider, left level, right level)] for the three."""
    voices = []
    swell = smooth(frame / ARRIVE)
    release = smooth((frame - FADE_OUT + 20) / (GONE - FADE_OUT + 10))
    for (hz, (left, right)), start in zip(CHORD, CLUSTER):
        f = start * (hz / start) ** ease(frame / ARRIVE)

        def level(base):
            # silent to the voice's own level as the shapes come in, and back to silent with the fade
            return min(15, round(15 - (15 - base) * swell * (1 - release)))
        voices.append([divider(f), level(left), level(right)])
    for at, f0, f1 in PLUCKS:
        if at <= frame < at + 36:
            k = frame - at
            f = f0 * (f1 / f0) ** min(1.0, k / 4)  # a semitone up into the note over 4 frames
            voices[2] = [divider(f), min(15, 2 + k // 3), min(15, 3 + k // 3)]  # dying 2 dB every 3 frames
    return voices


def psgWrites(before, now):
    """The writes that change the three channels from before to now: (port, byte), the left port 0 (it has the
    pitches) and the right 1."""
    out = []
    for n, (b, v) in enumerate(zip(before, now)):
        if b[0] != v[0]:
            out += [(0, 0x80 | n << 5 | v[0] & 15), (0, v[0] >> 4 & 0x3f)]
        if b[1] != v[1]:
            out.append((0, 0x90 | n << 5 | v[1]))
        if b[2] != v[2]:
            out.append((1, 0x90 | n << 5 | v[2]))
    return out


# ==== Pictures: the name and "Open BIOS" as 2-bit tiles, each pixel's grey 0-3

def tiles(image, levels=3):
    """The image's 8x8 tiles, left to right then down, as the K2GE has them: a row a word, the leftmost dot in its
    top two bits; and the size in tiles."""
    w, h = (image.width + 7) // 8, (image.height + 7) // 8
    out = []
    for ty in range(h):
        for tx in range(w):
            rows = []
            for y in range(8):
                word_ = 0
                for x in range(8):
                    px, py = tx * 8 + x, ty * 8 + y
                    v = image.getpixel((px, py)) if px < image.width and py < image.height else 0
                    word_ = word_ << 2 | min(3, (v * levels + 127) // 255)
                rows.append(word_)
            out.append(rows)
    return out, w, h


def placed(image, cx, cy):
    """The image on a blank one as large as its tiles, placed so its middle is at screen cx, cy on the tile grid:
    the image, and its top-left tile."""
    left, top = cx - image.width // 2, cy - image.height // 2
    tx, ty = left // 8, top // 8
    ox, oy = left - tx * 8, top - ty * 8
    canvas = Image.new("L", ((ox + image.width + 7) // 8 * 8, (oy + image.height + 7) // 8 * 8), 0)
    canvas.paste(image, (ox, oy))
    return canvas, tx, ty


BANDS = 10


def colour12(c):
    return c[2] << 8 | c[1] << 4 | c[0]


def blend(a, b, t, round_=True):
    out = tuple(x + (y - x) * t for x, y in zip(a, b))
    return tuple(round(v) for v in out) if round_ else out


def ngp():
    lines = ["; Generated by bios/intro/make.py. Don't edit.", ""]
    name = {}
    for model, text, cap in (("mono", "ARQNGP", 16), ("colour", "ARQNGPC", 15)):
        img, tx, ty = placed(word(text, cap), MIDDLE[0], MIDDLE[1])
        name[model] = (tiles(img), tx, ty)
    sub, stx, sty = placed(subtitle(0.75), MIDDLE[0], 118)
    subTiles = tiles(sub)
    assert subTiles[1] <= BANDS
    lines += [".equ INTRO_FRAMES\t%d" % FRAMES, ".equ AREA_TOP\t%d" % AREA_TOP, ".equ AREA_ROWS\t%d" % AREA_ROWS,
              ".equ BANDS\t%d" % BANDS, ""]
    for model in ("mono", "colour"):
        (t, w, h), tx, ty = name[model]
        lines += [".equ NAME_%s_X\t%d" % (model.upper(), tx), ".equ NAME_%s_Y\t%d" % (model.upper(), ty),
                  ".equ NAME_%s_W\t%d" % (model.upper(), w), ".equ NAME_%s_H\t%d" % (model.upper(), h)]
    (t, w, h) = subTiles
    lines += [".equ SUB_X\t%d" % stx, ".equ SUB_Y\t%d" % sty, ".equ SUB_W\t%d" % w, ".equ SUB_H\t%d" % h, ""]

    def tileData(label, t):
        lines.append(label + ":")
        for rows in t:
            lines.append("\t.dw " + ", ".join("0x%04x" % r for r in rows))
    tileData("introNameMono", name["mono"][0][0])
    tileData("introNameColour", name["colour"][0][0])
    tileData("introSub", subTiles[0])

    # A tile row's 2-bit dots from the Nth on, N -160 to 160: the low bits for shape A, then the high for B
    lines.append("introEdges:")
    for k in (0, 1):
        t = [sum(1 << (14 - 2 * d + k) for d in range(max(0, min(8, n)), 8)) for n in range(-160, 161)]
        for i in range(0, 321, 16):
            lines.append("\t.dw " + ", ".join("0x%04x" % v for v in t[i:i + 16]))
    lines += [".equ EDGES_B\t%d" % (321 * 2), ""]

    # The palettes as drawn (64 in the levels): the Color's 12-bit colours and the shades. The name's greys 1 and 2
    # are white partly over the overlap, which is what's behind it.
    c, s = COLOUR, SHADE
    lines += ["", "; The Color's: the shapes' (1 a, 2 b, 3 both), \"Open BIOS\"'s, and the background",
              "introColours:",
              "\t.dw 0x%03x, 0x%03x, 0x%03x" % (colour12(c["a"]), colour12(c["b"]), colour12(c["both"])),
              "\t.dw " + ", ".join("0x%03x" % colour12(blend(c["back"], c["sub"], k / 3)) for k in (1, 2, 3)),
              "\t.dw 0x%03x" % colour12(c["back"]),
              "; The black-and-white one's shades, the same way",
              "introShades:",
              "\t.db %d, %d, %d" % (s["a"], s["b"], s["both"]),
              "\t.db " + ", ".join("%d" % round(s["back"] + (s["sub"] - s["back"]) * k / 3) for k in (1, 2, 3)),
              "\t.db %d" % s["back"]]

    # Each frame: the levels (shapes, the bands, a 0), the name's colours and shades (and a 0), the sound chip's writes (a count, then a port, 0 left 1
    # right, and a byte each), then 0, or 1 and
    # what has changed of the shapes (see drawShapes).
    lines += ["", "introFrames:"]
    before = [[0, 15, 15] for _ in range(3)]
    drawn = [(0, 0, 0, 0)] * (AREA_ROWS * 8)
    total = 0
    for f in range(FRAMES):
        now = sound(f)
        if f >= GONE:
            now = [[0, 15, 15] for _ in range(3)]
        w_ = psgWrites(before, now)
        before = now
        change = []
        if f % SHAPES_EVERY == 0 and f <= ARRIVE + SHAPES_EVERY:
            spans = shapeSpans(f)
            if spans != drawn:
                change = shapeChange(drawn, spans)
                drawn = spans
        colours, shades = nameLook(f)
        rec = levels(f)[0] + [0] + [b for v in colours for b in (v & 0xFF, v >> 8)] + shades + [0, len(w_)] + [b for pair in w_ for b in pair] + [1 if change else 0]
        lines.append("\t.db " + ", ".join("%d" % v for v in rec))
        for i in range(0, len(change), 32):
            lines.append("\t.db " + ", ".join("%d" % v for v in change[i:i + 32]))
        total += len(rec) + len(change)
    open(os.path.join(here, "ngp.s"), "w").write("\n".join(lines) + "\n")
    print("ngp: frames %d bytes, name %s/%s tiles, sub %dx%d" % (total, name["mono"][0][1:], name["colour"][0][1:], w, h))


# ==== The Pokemon mini: 96x64, a dot lit or not, 2.8 KiB to do it in

# Its name and "Open BIOS" are drawn by hand, the name after Chakra Petch Bold's capitals: thresholded letters this
# small come out ragged.
PM_NAME = """
...###....########...#######..########..##....###
..#####...#########.#########.#########.##...###.
..##.##...##.....##.##.....##.##.....##.##..###..
.##...##..##.....##.##.....##.##.....##.##.###...
.##...##..#########.##.....##.#########.#####....
##.....##.########..##.....##.########..#####....
#########.##...##...##..##.##.##........##.###...
#########.##....##..##..#####.##........##..###..
##.....##.##.....##.########..##........##...###.
##.....##.##.....##..#####.##.##........##....###
"""
PM_SUB = """
.#####..............................#####...##..#####...####.
##...##.............................##..##..##.##...##.##..##
##...##.#####...####..#####.........##..##..##.##...##.##....
##...##.##..##.##..##.##..##........#####...##.##...##..####.
##...##.##..##.######.##..##........##..##..##.##...##.....##
##...##.##..##.##.....##..##........##..##..##.##...##.##..##
.#####..#####...####..##..##........#####...##..#####...####.
........##...................................................
........##...................................................
"""
PM_W, PM_ROWS = 96, 40  # the shapes are on the screen's top 5 pages
PM_MIDDLE = (47.5, 21)
PM_SLAB = [(-39, 12), (-29, -12), (39, -12), (29, 12)]  # from its left corner round over the top
PM_OFFSET = (4, -4)
PM_FRAMES, PM_SWING, PM_MOVE = 26, 13, (7, 3)  # until they're still


def drawn(text, rows, middle):
    """A drawing as the LCD has it: a byte each 8 rows of a column, the top one bit 0, a page after another; its
    first column, its width, and its pages."""
    grid = text.strip("\n").split("\n")
    w = len(grid[0])
    out = [sum((grid[p * 8 + b][x] == "#") << b for b in range(8) if p * 8 + b < len(grid))
           for p in range((rows + 7) // 8) for x in range(w)]
    return out, round(middle - w / 2 + 0.5), w


def pokemini():
    lines = ["; Generated by bios/intro/make.py. Don't edit.", ""]
    name, sub = drawn(PM_NAME, 10, PM_MIDDLE[0]), drawn(PM_SUB, 9, PM_MIDDLE[0])
    for label, (data, x, w) in (("introName", name), ("introSub", sub)):
        lines += [".equ %s_X\t%d" % (label, x), ".equ %s_W\t%d" % (label, w), label + ":"]
        lines += ["\t.db " + ", ".join("0x%02x" % v for v in data[i:i + 16]) for i in range(0, len(data), 16)]

    # Shape A at each frame: the first column it's in, then its top edge's two lines and its bottom edge's, each how
    # many columns, the row at the first (8.8, rounded to a dot by dropping the fraction) and the step a column.
    # B is A turned half way round the middle.
    lines += [".equ PM_TURN\t%d" % round(2 * PM_MIDDLE[1]), ".equ PM_FRAMES\t%d" % PM_FRAMES, "introSlabs:"]
    for f in range(PM_FRAMES):
        t = 1 - ease(f / (PM_FRAMES - 1))
        a, dx, dy = math.radians(PM_SWING * t), PM_OFFSET[0] + PM_MOVE[0] * t, PM_OFFSET[1] - PM_MOVE[1] * t
        c = [(PM_MIDDLE[0] + (x + dx) * math.cos(a) - (y + dy) * math.sin(a),
              PM_MIDDLE[1] + (x + dx) * math.sin(a) + (y + dy) * math.cos(a)) for x, y in PM_SLAB]
        assert c[0][0] < min(c[1][0], c[3][0]) and c[2][0] > max(c[1][0], c[3][0])

        def column(x):
            return max(0, min(PM_W, math.ceil(x)))
        rec = "\t.db %d" % column(c[0][0])
        for path in ((c[0], c[1], c[2]), (c[0], c[3], c[2])):
            for (x0, y0), (x1, y1) in zip(path, path[1:]):
                first, step = column(x0), (y1 - y0) / (x1 - x0)
                y = y0 + (first - x0) * step + 0.5
                rec += "\n\t.db %d\n\t.dw %d, %d" % (column(x1) - first, round(y * 256), round(step * 256))
        lines.append(rec)

    # The beeper's one voice plays the chord a note at a time, faster than it can be followed: each step how many
    # 32nds of a second, the volume, and three notes (timer 3's presets, at 500 kHz)
    lines.append("introSong:")
    chord = [hz for hz, _ in CHORD]
    for ticks, volume, notes in [(9, 2, CLUSTER), (9, 2, blendNotes(0.4)), (9, 2, blendNotes(0.7)),
                                 (9, 3, blendNotes(0.9)), (26, 3, chord), (2, 3, [369.99] * 3), (9, 3, [392.0] * 3),
                                 (5, 2, [392.0] * 3), (2, 3, [493.88] * 3), (9, 3, [523.25] * 3),
                                 (9, 2, [523.25] * 3), (50, 2, chord), (255, 0, chord)]:
        lines.append("\t.db %d, %d\n\t.dw %s" % (ticks, volume, ", ".join("%d" % (round(500000 / n) - 1) for n in notes)))
    open(os.path.join(here, "pokemini.s"), "w").write("\n".join(lines) + "\n")
    print("pokemini: %d bytes of slabs" % (PM_FRAMES * 21))


def blendNotes(t):
    return [a * (hz / a) ** t for a, (hz, _) in zip(CLUSTER, CHORD)]


# ==== The WonderSwans: 224x144, 75.47 frames a second. A step is some frames; the times are the Neo Geo Pockets'

WS_RATE = 3072000 / (256 * 159)
WS_AREA_TOP, WS_AREA_ROWS, WS_MIDDLE = 2, 10, (112, 56)  # the shapes' tile rows, and the logo's middle
# Two flat slabs, as the console lies on its side: A's corners p and q from its own middle (the others are opposite),
# and that from the logo's; B is A turned half way round
WS_P, WS_Q, WS_OFFSET = (80, -16), (64, 16), (16, -9)
WS_SWING, WS_GROW, WS_MOVE = 14, 0.12, (10, 4)
WS_COLOUR = {"back": (0, 0, 1), "a": (2, 4, 8), "b": (1, 6, 5), "name": (15, 15, 15), "sub": (11, 13, 14)}
WS_COLOUR["both"] = tuple(x + y for x, y in zip(WS_COLOUR["a"], WS_COLOUR["b"]))
WS_SHADE = {"back": 15, "a": 12, "b": 13, "both": 10, "name": 0, "sub": 4}  # 0 white, 15 black


def wsShape(frame):
    """A's middle from the logo's, and its corners p and q from its own, in 16ths of a dot."""
    t = 1 - ease(frame / ARRIVE)
    a, scale = math.radians(-WS_SWING * t), 1 + WS_GROW * t
    out = []
    for x, y in ((WS_OFFSET[0] + WS_MOVE[0] * t, WS_OFFSET[1] - WS_MOVE[1] * t),
                 (WS_P[0] * scale, WS_P[1] * scale), (WS_Q[0] * scale, WS_Q[1] * scale)):
        out += [round(16 * (x * math.cos(a) - y * math.sin(a))), round(16 * (x * math.sin(a) + y * math.cos(a)))]
    return out


def wsPalette(frame, colour):
    """The step's colours: the back, A, B, both; the name's three (it comes out of the overlap behind it) and "Open
    BIOS"'s; or as shades, two for each of those, two to a byte."""
    (shapes, *_), name, out = levels(frame)
    shapes /= 64
    if colour:
        c = WS_COLOUR
        a, b, both = (tuple(min(15, v * shapes) for v in c[k]) for k in ("a", "b", "both"))
        top = blend(both, tuple(v * out for v in c["name"]), name, round_=False)
        sub = tuple(v * out for v in c["sub"])
        look = [c["back"], a, b, both] + [blend(both, top, k / 3) for k in (1, 2, 3)] + \
            [blend(c["back"], sub, k / 3) for k in (1, 2, 3)]
        look = [tuple(max(v, dark) for v, dark in zip(l, c["back"])) for l in look]  # (never darker than the back)
        words = [round(r) << 8 | round(g) << 4 | round(b_) for r, g, b_ in look]
        return [v for w in words for v in (w & 0xFF, w >> 8)]
    s = {k: 15 - v for k, v in WS_SHADE.items()}  # as light
    a, b, both = (min(15, s[k] * shapes) for k in ("a", "b", "both"))
    top, sub = both + (s["name"] * out - both) * name, s["sub"] * out
    look = [15 - round(v) for v in (s["back"], a, b, both, (both + top) / 2, top, sub / 2, sub)]
    return [look[i] | look[i + 1] << 4 for i in range(0, 8, 2)]


def planar(t):
    """2-bit tiles as the WonderSwan has them: a row its low bits' byte, then its high ones', bit 7 the leftmost."""
    out = []
    for rows in t:
        for r in rows:
            dots = [r >> (14 - 2 * i) & 3 for i in range(8)]
            out += [sum((d >> p & 1) << (7 - i) for i, d in enumerate(dots)) for p in (0, 1)]
    return out


def wonderswan(file, text, cap, colour, step):
    lines = ["; Generated by bios/intro/make.py. Don't edit.", ""]
    img, nx, ny = placed(word(text, cap), *WS_MIDDLE)
    name, nw, nh = tiles(img)
    img, sx, sy = placed(subtitle(0.75), WS_MIDDLE[0], 113)
    sub, sw, sh = tiles(img)
    for k, v in (("AREA_TOP", WS_AREA_TOP), ("AREA_ROWS", WS_AREA_ROWS), ("STEP_FRAMES", step),
                 ("MIDDLE_X", WS_MIDDLE[0] * 16), ("MIDDLE_Y", (WS_MIDDLE[1] - WS_AREA_TOP * 8) * 16),
                 ("NAME_X", nx), ("NAME_Y", ny), ("NAME_W", nw), ("NAME_H", nh),
                 ("SUB_X", sx), ("SUB_Y", sy), ("SUB_W", sw), ("SUB_H", sh)):
        lines.append(".equ %s\t%d" % (k, v))

    def data(label, values):
        lines.append(label + ":")
        for i in range(0, len(values), 24):
            lines.append("\t.db " + ", ".join("%d" % v for v in values[i:i + 24]))

    # A soft wave: a sine and a little of its second and third harmonics, 32 4-bit samples, two to a byte
    wave = [math.sin(t) + 0.35 * math.sin(2 * t) + 0.15 * math.sin(3 * t) for t in (math.tau * i / 32 for i in range(32))]
    peak = max(map(abs, wave))
    wave = [round(7.5 + 7.5 * v / peak) for v in wave]
    # Ports, ended by a 0: the maps, the waves at 0x480, three voices, the headphones; and the console's own
    # (and the LCD level, whichever way the last game had it)
    ports = [(0x15, 4), (0x15, 0), (0x07, 0x21), (0x8F, 0x0480 >> 6), (0x91, 0x0F), (0x90, 0x07)]
    ports += [(0x60, 0x80), (0x9E, 3)] if colour else [(0x20, 0x10), (0x21, 0x32), (0x28, 0x40), (0x29, 0x54),
                                                       (0x2A, 0x60), (0x2B, 0x76)]
    lines.append("\t.org 0x%x" % 0x400)
    data("introName", planar(name) + planar(sub))
    data("introWave", [wave[i] | wave[i + 1] << 4 for i in range(0, 32, 2)])
    data("introPorts", [v for p in ports for v in p] + [0, 0])

    def voices(frame):
        """Each port's value: pitches 2048 - 96000 / Hz, and volumes 0-15 for the 2 dB steps down."""
        out = {}
        for n, (d, left, right) in enumerate(sound(frame) if frame < GONE else [[None, 15, 15]] * 3):
            if d is not None:
                out[0x80 + 2 * n], out[0x81 + 2 * n] = (2048 - (d + 1)) & 0xFF, (2048 - (d + 1)) >> 8
            loud = [min(15, round(15 * 10 ** ((5 - v) / 10))) if v < 15 else 0 for v in (left, right)]
            out[0x88 + n] = loud[0] << 4 | loud[1]
        return out

    look = wsPalette(0, colour)
    out, before, shape, columns = list(look), {}, None, 0
    f = 0
    while f * 60 / WS_RATE < FRAMES:
        t = f * 60 / WS_RATE
        now = voices(t)
        writes = [(p, v) for p, v in now.items() if before.get(p) != v]
        before.update(now)
        flags, rest = 0, [v for w in writes for v in w]
        new = wsPalette(t, colour)
        if new != look:
            flags |= 1
            rest += new
            look = new
        turned = wsShape(t)
        if turned != shape:
            flags |= 2
            rest += [b for v in turned for b in (v & 0xFF, v >> 8 & 0xFF)]
            shape = turned
        if columns < sw and t >= REVEAL + columns * BAND_EVERY:
            flags |= 4
            columns += 1
        out += [flags | len(writes) << 3] + rest
        f += step
    data("introSteps", out + [0xFF])
    open(os.path.join(here, file), "w").write("\n".join(lines) + "\n")
    print("%s: %d bytes of steps, name %dx%d, sub %dx%d" % (file, len(out), nw, nh, sw, sh))


if __name__ == "__main__":
    ngp()
    pokemini()
    wonderswan("ws.s", "ARQWS", 20, False, 3)
    wonderswan("wsc.s", "ARQWSC", 19, True, 2)
