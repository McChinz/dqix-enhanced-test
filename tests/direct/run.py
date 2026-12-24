#!/usr/bin/env python3
"""Tests the direct build (Android: runtime/direct.h) as a whole without the game: a tiny DS program (arm9.c) goes
through start-up, interrupts, thread switches, the divider and the 3D, once with the DS's 4 MB and once as a ROM
with a block of its own above them (as Water's Edition). Also the overlays' decompression, and the speed.

  tests/direct/run.py [direct build's program] [ROM to write instead of testing]"""
import os
import random
import re
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FLAGS = ["--target=armv5te-none-eabi", "-O1", "-ffreestanding", "-fno-builtin", "-mfloat-abi=soft", "-fno-unwind-tables", "-nostdlib"]
LD = """ENTRY(_start) SECTIONS {
 . = 0x02000800; .start : { *(.start) } .text : { *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) }
 . = 0x020CD5A4; .cpctx : { *(.cpctx) }
 . = ALIGN(4); __blocks = .; .blocks : { *(.blocks) } /DISCARD/ : { *(.ARM.*) *(.comment*) } }"""


def sh(*c):
    subprocess.run(c, check=True)


def blz(data):
    """a plain packer for the DS's backwards LZ"""
    n, out, pos = len(data), bytearray(), len(data)
    src = data
    while pos > 0:
        flags, body = 0, bytearray()
        for bit in range(8):
            if pos <= 0:
                break
            best = (0, 0)
            for disp in range(3, min(0x1002, n - pos) + 1):
                k = 0
                while k < 18 and pos - 1 - k >= 0 and src[pos - 1 - k] == src[pos - 1 - k + disp]:
                    k += 1
                if k > best[0]:
                    best = (k, disp)
            if best[0] >= 3:
                v = (best[0] - 3) << 12 | (best[1] - 3)
                body += bytes([v >> 8, v & 255]); flags |= 0x80 >> bit; pos -= best[0]
            else:
                pos -= 1; body.append(src[pos])
        out.append(flags); out += body
    out.reverse()
    pad = -len(out) % 4
    enc = len(out) + pad + 8
    return bytes(out) + b"\xff" * pad + struct.pack("<II", (8 + pad) << 24 | enc, n - enc)


def models(scene=False):
    """A low-polygon ball (normals sent), a bent limb (cel-shaded, none sent), a box (one normal a side) on a plain floor."""
    from math import cos, pi, sin
    out = []
    w = lambda port, v: out.append((port, v & 0xFFFFFFFF))
    fx = lambda v: int(round(v * 4096))
    def matrix(mode, m):
        w(0x40, mode)
        for v in m:
            w(0x58, fx(v))
    f = 1.8                                                     # (perspective: near 1, far 30)
    matrix(0, [f * .75, 0, 0, 0, 0, f, 0, 0, 0, 0, -31 / 29, -1, 0, 0, -60 / 29, 0])
    w(0x180, 0 | 0 << 8 | 255 << 16 | 191 << 24)
    rot = lambda ax, ay, t: [cos(ay), sin(ax) * sin(ay), -cos(ax) * sin(ay), 0, 0, cos(ax), sin(ax), 0, sin(ay), -sin(ax) * cos(ay), cos(ax) * cos(ay), 0, *t, 1]
    n10 = lambda n: sum((int(max(-512, min(511, round(c * 511)))) & 1023) << 10 * i for i, c in enumerate(n))
    def vtx(p):
        w(0x8C, (fx(p[0]) & 0xFFFF) | (fx(p[1]) & 0xFFFF) << 16); w(0x8C, fx(p[2]) & 0xFFFF)
    matrix(2, rot(0, 0, (0, 0, 0)))
    w(0xC8, n10((-.4, -.6, -.7))); w(0xCC, 0x7FFF)
    w(0xC0, (20 | 14 << 5 | 8 << 10) | (9 | 8 << 5 | 10 << 10) << 16); w(0xC4, 0)
    texels = "static const u16 TEXELS[] = {0x8000};\n"
    if scene in ("town", "room", "cave", "lake", "spell", "valley", "hall", "deck", "hide", "away"):
        real, scene = scene, "town" if scene in ("lake", "spell", "valley") else "room" if scene in ("hall", "deck", "hide", "away") else scene
        """A little town as the DS would draw it: textured, no light on it; a cel-shaded hero in the middle; a window's box over it."""
        rnd = random.Random(4)
        def tex(fn):
            return [0x8000 | sum(max(0, min(31, int(c))) << 5 * i for i, c in enumerate(fn(x, y))) for y in range(64) for x in range(64)]
        spots = {(rnd.randrange(64), rnd.randrange(64)) for _ in range(420)}
        def grass(x, y):
            v = rnd.uniform(-1.2, 1.2) + (4 if (x, y) in spots else -3 if (x, (y - 1) % 64) in spots else 0)
            return 9 + v * .8, 18 + v, 6 + v * .4
        def brick(x, y):
            row = y // 8; gap = y % 8 == 0 or (x + (row & 1) * 8) % 16 == 0; v = rnd.uniform(-1, 1) + ((row * 7 + (x + (row & 1) * 8) // 16 * 5) % 4)
            return (15, 14, 13) if gap else (21 + v, 19 + v, 16 + v)
        def roof(x, y):
            e = y % 10; v = rnd.uniform(-1, 1) - e * .7 + (3 if e == 0 else 0) - (4 if (x + (y // 10 & 1) * 5) % 10 == 0 else 0)
            return 25 + v, 11 + v * .6, 8 + v * .5
        def path(x, y):
            v = rnd.uniform(-1.6, 1.6) + (3 if (x * 5 + y * 3) % 23 < 2 else 0)
            return 22 + v, 18 + v, 12 + v
        def leaf(x, y):
            v = rnd.uniform(-3, 3) + (2 if (x + y * 3) % 9 < 4 else -2)
            return 6 + v * .5, 15 + v, 5 + v * .3
        def bark(x, y):
            v = rnd.uniform(-1, 1) + (3 if x % 7 < 3 else -1)
            return 15 + v, 10 + v * .7, 6 + v * .5
        def flame(x, y):                                        # white-yellow inside, orange round it, nothing elsewhere
            h = (63 - y) / 63; wd = 26 * min(1, h * 5 + .3) * max(0, 1 - h) ** .8 + 1; d = abs(x - 31 - 5 * sin(h * 7)) / wd
            if d > 1 or h > .95: return 0
            c = (31, 30, 19) if d < .35 - h * .1 else (31, 25, 7) if d < .65 else (31, 15, 3)
            return 0x8000 | c[0] | c[1] << 5 | c[2] << 10
        def villager(x, y):                                     # a sprite: yellow hair, warm skin, a blue coat, dark lines
            d = ((x - 31) ** 2 + (y - 16) ** 2) ** .5
            c = (6, 4, 3) if 13 < d < 15 else ((31, 26, 8) if y < 13 else (31, 25, 18)) if d <= 13 else (8, 11, 24) if y >= 29 and abs(x - 31) < 6 + (y - 29) * .3 else None
            return 0x8000 | c[0] | c[1] << 5 | c[2] << 10 if c else 0
        def ripples(x, y):
            v = 3 * sin(x * .2 + 2 * sin(y * .1)) + 3 * sin(y * .3 + x * .1) + rnd.uniform(-1, 1)
            return 0x8000 | int(6 + v * .5) | int(15 + v * .7) << 5 | int(24 + v * .8) << 10
        def slates(x, y):
            v = rnd.uniform(-1, 1) - (4 if y % 10 == 0 or (x + (y // 10 & 1) * 5) % 10 == 0 else 0)
            return 0x8000 | int(9 + v) | int(13 + v) << 5 | int(24 + v) << 10
        def rail(x, y):                                         # a golden railing: posts and bars, with gaps (the Observatory's; nearly a flame's colours)
            if 14 < y < 50 and x % 16 > 8: return 0
            c = (31, 28, 14) if y % 14 < 5 or x % 16 < 3 else (31, 20, 6)
            return 0x8000 | c[0] | c[1] << 5 | c[2] << 10
        pictures = [f(x, y) for f in (flame, rail if real == "deck" else villager, ripples, slates) for y in range(64) for x in range(64)]
        if scene == "cave":
            def rock(x, y):
                v = rnd.uniform(-2, 2) + 3 * sin(x * .4 + 2 * sin(y * .2)) * sin(y * .35)
                return 15 + v, 14 + v, 14 + v
            grass = brick = roof = path = rock
        if scene == "room":                                     # planks, plaster over panels, a window, a wall with a window in it
            def wood(x, y):
                v = rnd.uniform(-1, 1) + (x // 16 * 5 % 3) - (5 if x % 16 == 0 or (y + x // 16 * 23) % 64 == 0 else 0)
                return 19 + v, 12 + v * .8, 7 + v * .5
            def wallpaper(x, y):
                v = rnd.uniform(-.7, .7)
                return (13 + v, 8 + v, 5 + v) if y > 44 or y < 4 else (17 + v, 14 + v, 11 + v)
            def pane(x, y):
                return (12, 7, 4) if x < 5 or y < 5 or x > 58 or y > 58 or abs(x - 31) < 2 or abs(y - 31) < 2 else (28, 30, 31)
            def built_in(x, y):
                return pane((x - 20) * 64 // 24, (y - 10) * 64 // 28) if 20 <= x < 44 and 10 <= y < 38 else wallpaper(x, y)
            grass, brick, roof, path = wood, wallpaper, pane, built_in
        if real == "hall":                                      # all of it bright: cream tiles, pale stone, gold trim (the Observatory)
            def tiles(x, y):
                v = rnd.uniform(-.7, .7) - (7 if x % 32 == 0 or y % 32 == 0 else 0)
                return (29 + v, 24 + v, 13 + v) if (x // 32 + y // 32) & 1 else (30 + v, 28 + v, 21 + v)
            def stone(x, y):
                v = rnd.uniform(-.7, .7) - (4 if y % 16 == 0 or (x + (y // 16 & 1) * 16) % 32 == 0 else 0)
                return 26 + v, 25 + v, 22 + v
            def gold(x, y):
                v = rnd.uniform(-1, 1) - (3 if x % 16 == 0 else 0)
                return 31, 25 + v, 9 + v
            grass, brick, path, bark = tiles, stone, stone, gold
        if real == "deck":                                      # teal floor, a grey walk, green beside it
            def teal(x, y):
                v = rnd.uniform(-1, 1) - (3 if x % 32 == 0 or y % 32 == 0 else 0); return 8 + v, 15 + v, 15 + v
            def walk(x, y):
                v = rnd.uniform(-1, 1) - (3 if x % 32 == 0 or y % 32 == 0 else 0); return 17 + v, 16 + v, 17 + v
            def carpet(x, y):
                v = rnd.uniform(-1, 1); return 10 + v, 14 + v, 3 + v * .5
            grass, brick, path, leaf = teal, teal, walk, carpet
        texels = "static const u16 TEXELS[] = {" + ",".join(map(str, sum(map(tex, (grass, brick, roof, path, leaf, bark)), []) + pictures)) + "};\n"
        view = rot(.62, 0, (0, -.7, -11))
        def use(n, c=(31, 31, 31)):
            w(0x104, 0)
            w(0xA8, n * 1024 | 3 << 16 | 3 << 20 | 3 << 23 | 7 << 26 if n is not None else 0); w(0x80, c[0] | c[1] << 5 | c[2] << 10); w(0x100, 1)
        def quad(pts, uv):
            for p, (s, t) in zip(pts, uv): w(0x88, (int(s * 1024) & 0xFFFF) | (int(t * 1024) & 0xFFFF) << 16); vtx(p)
        def wall(a, b, y0, y1, k=.5):
            l = ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2) ** .5 * k; h = (y1 - y0) * k
            quad([(a[0], y1, a[1]), (b[0], y1, b[1]), (b[0], y0, b[1]), (a[0], y0, a[1])], [(0, 0), (l, 0), (l, h), (0, h)])
        def spun(x, z, n, rings):
            P = lambda i, r, y: (x + r * cos(2 * pi * i / n), y, z + r * sin(2 * pi * i / n))
            for (r0, y0), (r1, y1) in zip(rings, rings[1:]):
                for i in range(n):
                    quad([P(i, r0, y0), P(i + 1, r0, y0), P(i + 1, r1, y1), P(i, r1, y1)], [(i / 3, 0), ((i + 1) / 3, 0), ((i + 1) / 3, .6), (i / 3, .6)])
        def torch(x, z, y=0):
            use(5); spun(x, z, 5, ((.05, y + .75), (.05, y)))
            use(6); quad([(x - .2, y + 1.3, z), (x + .2, y + 1.3, z), (x + .2, y + .7, z), (x - .2, y + .7, z)], [(0, 0), (1, 0), (1, 1), (0, 1)])
        def person(x, z, y=0):
            use(7); quad([(x - .4, y + 1.1, z), (x + .4, y + 1.1, z), (x + .4, y, z), (x - .4, y, z)], [(0, 0), (1, 0), (1, 1), (0, 1)])
        if scene == "cave":
            matrix(2, rot(.62, 0, (0, -.7, -9))); w(0xA4, 0x1F80C0 | 3 << 24); use(0)
            for i in range(-5, 5):
                for j in range(-4, 4): quad([(i, 0, j), (i + 1, 0, j), (i + 1, 0, j + 1), (i, 0, j + 1)], [(i / 2, j / 2), (i / 2 + .5, j / 2), (i / 2 + .5, j / 2 + .5), (i / 2, j / 2 + .5)])
            wall((-5, -4), (5, -4), 0, 3); wall((-5, 4), (-5, -4), 0, 3); wall((5, -4), (5, 4), 0, 3)
            for x, z in ((-2, -1.8), (2.2, -1.2), (-1.2, 2)): spun(x, z, 7, ((.4, 3), (.35, 1.5), (.5, 0)))
            torch(-3.4, -2.6); torch(1, -3.2); torch(3.6, 1); person(1.1, .6)
        elif scene == "room":
            """A room: two walls and a back wall; a window hung on the left one, another part of the back wall's own texture."""
            matrix(2, rot(.75, 0, (0, -.9, -8.2))); w(0xA4, 0x1F80C0 | 3 << 24)
            use(0)
            for i in range(-4, 4):
                for j in range(-3, 0 if real in ("hide", "away") else 3): quad([(i, 0, j), (i + 1, 0, j), (i + 1, 0, j + 1), (i, 0, j + 1)], [(i / 2, j / 2), (i / 2 + .5, j / 2), (i / 2 + .5, j / 2 + .5), (i / 2, j / 2 + .5)])
            use(1)
            for i in range(-4, 4, 2):
                if i != 0: quad([(i, 2.4, -3), (i + 2, 2.4, -3), (i + 2, 0, -3), (i, 0, -3)], [(0, 0), (1, 0), (1, 1), (0, 1)])
            for j in range(-3, 3, 2):
                quad([(-4, 2.4, j + 2), (-4, 2.4, j), (-4, 0, j), (-4, 0, j + 2)], [(0, 0), (1, 0), (1, 1), (0, 1)])
                quad([(4, 2.4, j), (4, 2.4, j + 2), (4, 0, j + 2), (4, 0, j)], [(0, 0), (1, 0), (1, 1), (0, 1)])
            use(3); quad([(0, 2.4, -3), (2, 2.4, -3), (2, 0, -3), (0, 0, -3)], [(0, 0), (1, 0), (1, 1), (0, 1)])
            use(2); quad([(-3.98, 2, 1), (-3.98, 2, -.1), (-3.98, .9, -.1), (-3.98, .9, 1)], [(0, 0), (1, 0), (1, 1), (0, 1)])
            use(5)
            def box(x0, x1, y0, y1, z0, z1):
                quad([(x0, y1, z1), (x1, y1, z1), (x1, y0, z1), (x0, y0, z1)], [(0, 0), (1, 0), (1, .5), (0, .5)])
                quad([(x1, y1, z1), (x1, y1, z0), (x1, y0, z0), (x1, y0, z1)], [(0, 0), (1, 0), (1, .5), (0, .5)])
                quad([(x0, y1, z0), (x0, y1, z1), (x0, y0, z1), (x0, y0, z0)], [(0, 0), (1, 0), (1, .5), (0, .5)])
                quad([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], [(0, 0), (1, 0), (1, .5), (0, .5)])
            box(1.6, 2.9, .55, .65, -.6, .4)
            for a in (1.65, 2.75):
                for b in (-.55, .25): box(a, a + .1, 0, .55, b, b + .1)
            box(-3.6, -2.4, 0, .9, -2.9, -2.3)
            if real in ("hide", "away"): box(-1.6, 1.6, -.9, 2.1, 1, 1.2)   # a wall between him and the camera, and no floor before it
            if real == "hide" and "person" in sys.argv: person(.45, 1.3, .7)
            if real == "deck":
                for n, a, b in ((3, -1, 1), (4, -2.2, -1), (4, 1, 2.2)):
                    use(n); quad([(a, .01, -3), (b, .01, -3), (b, .01, 3), (a, .01, 3)], [(0, 0), (1, 0), (1, 3), (0, 3)])
                use(7)
                for x in (-1, 1):
                    for i in range(12): quad([(x, .35, -3 + i / 2), (x, .35, -2.5 + i / 2), (x, 0, -2.5 + i / 2), (x, 0, -3 + i / 2)], [(0, 0), (1, 0), (1, 1), (0, 1)])
                use(5)
                for i in range(9):                                  # light running down the back wall
                    x = -3.9 + i * .85
                    for q, (a, b) in zip([(x, 2.3, -2.97), (x + .8, 2.3, -2.97), (x + .8, 1.6, -2.97), (x, 1.6, -2.97)], [(0, 0), (1, 0), (1, 1), (0, 1)]):
                        w(0x1088, (a * 1024 + i * 1400) & 0x3FFF | (b * 1024) << 16); vtx(q)
                torch(3, 1.5)
                use(5)
                for x in (-1.3, 1.3): spun(x, .4, 8, ((.2, 1), (.2, 0)))
            if real == "hall":
                for a in (-3.2, -1.6, 0, 1.6, 3.2):
                    box(a - .2, a + .2, 1.0, 1.4, -2.98, -2.8); box(a - .2, a + .2, 0, .3, 1.6, 1.9)
                for b in (-1.6, 0, 1.6): box(-3.98, -3.8, .3, .7, b, b + .4); box(3.8, 3.98, .3, .7, b, b + .4)
        else: matrix(2, view); w(0xA4, 0x1F80C0 | 3 << 24)
        for n in (0, 3) if scene == "town" else ():
            use(n)
            for i in range(-7, 7):
                for j in range(-7, 5):
                    if real == "lake" and j >= 0 and i > 1 - j / 2: continue
                    if (i in (-1, 0) or j == -1) == (n == 3):
                        quad([(i, 0, j), (i + 1, 0, j), (i + 1, 0, j + 1), (i, 0, j + 1)], [(i / 2, j / 2), (i / 2 + .5, j / 2), (i / 2 + .5, j / 2 + .5), (i / 2, j / 2 + .5)])
        for x0, z0, x1, z1 in () if scene != "town" else ((-5.6, -5.4, -2.4, -2.6), (2.2, -5.8, 5.4, -3)):
            use(1); wall((x0, z1), (x1, z1), 0, 1.8); wall((x1, z1), (x1, z0), 0, 1.8); wall((x0, z0), (x0, z1), 0, 1.8)
            xm = (x0 + x1) / 2
            quad([(xm, 3.1, z1), (xm, 3.1, z1), (x1, 1.8, z1), (x0, 1.8, z1)], [(.8, 0), (.8, 0), (1.6, .6), (0, .6)])
            use(9 if real == "lake" and x0 < 0 else 2)
            for s, xe in ((-1, x0 - .3), (1, x1 + .3)):
                quad([(xm, 3.15, z0 - .3), (xm, 3.15, z1 + .3), (xe, 1.6, z1 + .3), (xe, 1.6, z0 - .3)], [(0, 0), (1.6, 0), (1.6, 1.1), (0, 1.1)])
            use(None, (7, 5, 4)); quad([(xm - .35, 1.1, z1 + .02), (xm + .35, 1.1, z1 + .02), (xm + .35, 0, z1 + .02), (xm - .35, 0, z1 + .02)], [(0, 0)] * 4)
            use(None, (31, 29, 18))
            for xw in (x0 + .5, x1 - 1): quad([(xw, 1.3, z1 + .02), (xw + .5, 1.3, z1 + .02), (xw + .5, .8, z1 + .02), (xw, .8, z1 + .02)], [(0, 0)] * 4)
        if real == "lake":
            w(0x104, 0); w(0xA4, 0x1A80C0 | 5 << 24); use(8)
            for i in range(-2, 7):
                for j in range(0, 5):
                    quad([(i, -.12, j), (i + 1, -.12, j), (i + 1, -.12, j + 1), (i, -.12, j + 1)], [(i / 2, j / 2), (i / 2 + .5, j / 2), (i / 2 + .5, j / 2 + .5), (i / 2, j / 2 + .5)])
            w(0x104, 0); w(0xA4, 0x1F80C0 | 3 << 24)
        trees = ((-3.6, .9), (.25, 2.2), (5.6, -2.8), (-6.2, -.4), (-1.7, -6.6), (1.4, -7)) if real == "lake" else () if scene != "town" else ((-3.6, .9), (3.4, 1.3), (5.6, -.8), (-6.2, -.4), (-1.7, -6.6), (1.4, -7), (6.6, 2.4))
        use(5)
        for x, z in trees: spun(x, z, 6, ((.22, 1), (.26, 0)))
        use(4)
        for x, z in trees: spun(x, z, 7, ((0, 2.7), (.6, 2.3), (.85, 1.6), (.55, .95), (0, .8)))
        if real == "valley":                                    # the same again and again, farther and farther
            for k in range(1, 5):
                d = 12 * k; w(0x104, 0); matrix(2, rot(.62, 0, (0, -.7 + d * .581, -11 - d * .814))); w(0xA4, 0x1F80C0 | 3 << 24); use(0)
                for i in range(-7, 7, 2):
                    for j in range(-7, 5, 3): quad([(i, 0, j), (i + 2, 0, j), (i + 2, 0, j + 3), (i, 0, j + 3)], [(0, 0), (1, 0), (1, 1.5), (0, 1.5)])
                use(5)
                for x, z in ((-5, 2), (-3, -4), (2.5, 1), (5.5, -3)): spun(x, z, 5, ((.22, 1), (.26, 0)))
                use(4)
                for x, z in ((-5, 2), (-3, -4), (2.5, 1), (5.5, -3)): spun(x, z, 6, ((0, 2.7), (.85, 1.8), (0, .8)))
            w(0x104, 0); matrix(2, view); w(0xA4, 0x1F80C0 | 3 << 24)
        use(5)                                                  # a well
        if scene == "town": spun(1.9, -1.9, 8, ((.45, .5), (.45, 0))); torch(-1.4, .6); person(-3, -1.4)
        # the hero
        w(0xA4, 0x1F00E1 | 9 << 24)
        for c, n, rings in (((8, 12, 26), 6, ((.13, .72), (.2, .6), (.27, .12))), ((29, 22, 17), 7, ((.0, 1.12), (.17, 1.05), (.21, .9), (.14, .72), (0, .68)))):
            use(None, c); w(0xC0, (c[0] | c[1] << 5 | c[2] << 10) | 0x2108 << 16)
            for (r0, y0), (r1, y1) in zip(rings, rings[1:]):
                for i in range(n):
                    for a, r, y in ((i, r0, y0), (i + 1, r0, y0), (i + 1, r1, y1), (i, r1, y1)):
                        an = 2 * pi * a / n; w(0x84, n10((cos(an) * .9, .4 if y > .8 else 0, sin(an) * .9))); vtx((r * cos(an) - (2.6 if real == "away" else 0), y, .2 + r * sin(an)))
        if real == "spell":                                     # a burst: see-through, in the colours of ice
            w(0x104, 0)
            for k, (r, c) in enumerate(((1.3, (10, 22, 31)), (.8, (20, 29, 31)))):
                w(0xA4, 0x0E00C0 | (12 + k) << 24); use(None, c)
                for i in range(8): a, b = 2 * pi * i / 8, 2 * pi * (i + 1) / 8; quad([(2.6 + r * cos(a), .9 + r * sin(a), .6), (2.6 + r * cos(b), .9 + r * sin(b), .6), (2.6, .9, .6), (2.6, .9, .6)], [(0, 0)] * 4)
        # the window's box: flat, see-through
        matrix(0, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1]); matrix(2, rot(0, 0, (0, 0, 0)))
        w(0xA4, 0x1808C0 | 20 << 24); use(None, (3, 4, 10)); quad([(-.9, -.6, .9), (.9, -.6, .9), (.9, -.95, .9), (-.9, -.95, .9)], [(0, 0)] * 4)
        w(0xA4, 0x1F00C0 | 21 << 24); use(None, (31, 31, 31))
        for i in range(14): quad([(-.8 + i * .1, -.7, .95), (-.74 + i * .1, -.7, .95), (-.74 + i * .1, -.76, .95), (-.8 + i * .1, -.76, .95)], [(0, 0)] * 4)
        w(0x104, 0)
        return texels + "static const u32 MODEL[][2] = {" + ",".join(f"{{{a},{v}u}}" for a, v in out) + "};\n"
    if scene:
        """Unlit scenery seen from above: ground, a wall, a six-sided pillar with a window on it, a box; and a spear and a
        sword whose one normal at the tip points along them."""
        view = rot(.45, .35, (.2, -.6, -7.5))
        def quad(pts, c):
            w(0x80, c[0] | c[1] << 5 | c[2] << 10)
            for p in pts: vtx(p)
        matrix(2, view); w(0xA4, 0x1F00C0 | 3 << 24); w(0x100, 1)
        for i in range(-3, 3):
            for j in range(-3, 3):
                quad([(i, -1, j), (i + 1, -1, j), (i + 1, -1, j + 1), (i, -1, j + 1)], (13, 22, 10) if (i + j) & 1 else (12, 20, 9))
        for i in range(-3, 3):
            quad([(i, -1, -3), (i + 1, -1, -3), (i + 1, 1.2, -3), (i, 1.2, -3)], (22, 20, 16))
        P = lambda i, y, r=.6, x=-1.2, z=-.6: (x + r * cos(2 * pi * i / 6), y, z + r * sin(2 * pi * i / 6))
        for i in range(6):
            quad([P(i, -1), P(i + 1, -1), P(i + 1, 1.2), P(i, 1.2)], (18, 13, 8))
            quad([P(i, 1.2), P(i + 1, 1.2), (-1.2, 1.2, -.6), (-1.2, 1.2, -.6)], (22, 17, 10))
        P2 = lambda i, y, r=.6: P(i, y, r, 1.4, -1.6)
        for i in range(6):
            quad([P2(i, -1), P2(i + 1, -1), P2(i + 1, 1.2), P2(i, 1.2)], (20, 20, 22))
            quad([P2(i, 1.2), P2(i + 1, 1.2), (1.4, 1.2, -1.6), (1.4, 1.2, -1.6)], (24, 24, 26))
            a, b = P2(i, 0, .61), P2(i + 1, 0, .61); m = lambda t, y: (a[0] + (b[0] - a[0]) * t, y, a[2] + (b[2] - a[2]) * t)
            quad([m(.3, 0), m(.7, 0), m(.7, .6), m(.3, .6)], (6, 8, 16))       # the windows
        for (x, y, z), c in (((0, 0, 1), (24, 18, 12)), ((1, 0, 0), (20, 14, 9)), ((0, 1, 0), (27, 21, 14))):
            u = (y, z, x); v = (z, x, y); o = (1.6, -.6, .7)
            quad([tuple(o[k] + .4 * ((x, y, z)[k] + s * u[k] + t * v[k]) for k in range(3)) for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))], c)
        for ox, sides, flat in ((-2.4, 6, 1), (.1, 4, .15)):                    # the spear, the sword
            matrix(2, rot(.45, .35, (ox, -.2, -5.5))); w(0xA4, 0x1F00C1 | 9 << 24); w(0x100, 1)
            R = lambda i, r, y: (r * cos(2 * pi * i / sides), y, r * flat * sin(2 * pi * i / sides))
            N = lambda i: (cos(2 * pi * i / sides), .2, sin(2 * pi * i / sides))
            for i in range(sides):
                for (r0, y0), (r1, y1) in (((.05, -.9), (.05, .2)), ((.05, .2), (.17, .3)), ((.17, .3), (0, 1.1))) if sides == 6 else (((.13, -.6), (.13, .7)), ((.13, .7), (0, 1.1))):
                    for a, r, y in ((i, r0, y0), (i + 1, r0, y0), (i + 1, r1, y1), (i, r1, y1)):
                        w(0x84, n10((0, 1, 0) if r == 0 else N(a))); vtx(R(a, r, y))
        w(0x104, 0)
        return texels + "static const u32 MODEL[][2] = {" + ",".join(f"{{{a},{v}u}}" for a, v in out) + "};\n"
    # the ball
    matrix(2, rot(.35, .3, (-1.6, .3, -6)))
    w(0xA4, 0x1F0081 | 5 << 24); w(0x100, 1)
    N, M = 6, 4
    ball = lambda i, j: (sin(pi * j / M) * cos(2 * pi * (i % N) / N), cos(pi * j / M), sin(pi * j / M) * sin(2 * pi * (i % N) / N))
    for j in range(M):
        for i in range(N):
            for a, b in ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1)):
                p = ball(a, b); w(0x84, n10(p)); vtx(p)
    # the limb
    matrix(2, rot(.1, .3, (.5, 0, -6)))
    w(0xA4, 0x1F00A0 | 9 << 24); w(0x100, 1); w(0x80, 25 | 18 << 5 | 12 << 10)
    ring = lambda i, y: ((.38 if abs(y) < 1 else .22) * cos(2 * pi * (i % 5) / 5) + .35 * (1 - y * y), y, (.38 if abs(y) < 1 else .22) * sin(2 * pi * (i % 5) / 5))
    ys = [1.3, .5, -.4, -1.3]
    for y0, y1 in zip(ys, ys[1:]):
        for i in range(5):
            for a, y in ((i, y0), (i + 1, y0), (i + 1, y1), (i, y1)):
                vtx(ring(a, y))
    # the box, part of it off the screen's right edge
    matrix(2, rot(.5, .7, (2.6, .2, -6)))
    w(0xA4, 0x1F0081 | 13 << 24); w(0x100, 1)
    for ax in range(3):
        for s in (-1, 1):
            n = [0, 0, 0]; n[ax] = s
            w(0x84, n10(n))
            for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                p = [0, 0, 0]; p[ax] = .7 * s; p[(ax + 1) % 3] = .7 * u * s; p[(ax + 2) % 3] = .7 * v; vtx(p)
    w(0x104, 0)
    return texels + "static const u32 MODEL[][2] = {" + ",".join(f"{{{a},{v}u}}" for a, v in out) + "};\n"


def make_rom(path, high, overlay, naming=False, model=False):
    d = tempfile.mkdtemp(prefix="direct_")
    open(f"{d}/models.h", "w").write(models("away" if model == 12 else "hide" if model == 11 else "deck" if model == 10 else "hall" if model == 9 else "valley" if model == 8 else "spell" if model == 7 else "lake" if model == 6 else "cave" if model == 5 else "room" if model == 4 else "town" if model == 3 else model == 2))
    h = ["-DHIGH"] if high else []
    sh("clang", *FLAGS, *(["-DNAMING"] if naming else []), *(["-DMODELS"] if model else []), f"-I{d}", "-c", f"{HERE}/arm9.c", "-o", f"{d}/a.o")
    sh("clang", *FLAGS, *h, "-x", "assembler-with-cpp", "-c", f"{HERE}/start.s", "-o", f"{d}/s.o")
    open(f"{d}/l.ld", "w").write(LD)
    sh("ld.lld", "-T", f"{d}/l.ld", f"{d}/s.o", f"{d}/a.o", "-o", f"{d}/a.elf")
    sh("llvm-objcopy", "-O", "binary", f"{d}/a.elf", f"{d}/a.bin")
    a9 = bytes(0x800) + open(f"{d}/a.bin", "rb").read()
    a7 = struct.pack("<IIII", 0xE3A00000, 0xEF060000, 0xEAFFFFFD, 0)     # halt for ever
    rom = bytearray(0x4000)
    rom[0:12] = b"DIRECT TEST\0"; rom[12:16] = b"YDQP"
    def put(b):
        while len(rom) % 512:
            rom.append(0xFF)
        o = len(rom); rom.extend(b); return o
    o9, o7 = put(a9), put(a7)
    z = blz(overlay)
    ov = put(z); fat = put(struct.pack("<II", ov, ov + len(z)))
    tab = put(struct.pack("<8I", 0, 0x02156B00, len(overlay), 0, 0, 0, 0, len(z) | 1 << 24))
    struct.pack_into("<8I", rom, 0x20, o9, 0x02000800, 0x02000000, len(a9), o7, 0x02380000, 0x02380000, len(a7))
    struct.pack_into("<IIII", rom, 0x48, fat, 8, tab, 32)
    open(path, "wb").write(rom)


def main():
    exe = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ROOT, "dqix-direct")
    random.seed(9)
    overlay = bytes(random.choice(b"abcd") for _ in range(3000)) + bytes(500)
    if len(sys.argv) > 2:
        make_rom(sys.argv[2], True, overlay, "naming" in sys.argv[3:], 12 if "away" in sys.argv[3:] else 11 if "hide" in sys.argv[3:] else 10 if "deck" in sys.argv[3:] else 9 if "hall" in sys.argv[3:] else 8 if "valley" in sys.argv[3:] else 7 if "spell" in sys.argv[3:] else 6 if "lake" in sys.argv[3:] else 5 if "cave" in sys.argv[3:] else 4 if "room" in sys.argv[3:] else 3 if "town" in sys.argv[3:] else 2 if "scenery" in sys.argv[3:] else "models" in sys.argv[3:]); return 0
    ok = True
    def check(name, got, want):
        nonlocal ok
        good = want(got) if callable(want) else got == want
        ok &= good
        print(f"{'ok  ' if good else 'FAIL'} {name}: {got:#x}" + ("" if good or callable(want) else f", expected {want:#x}"))
    d = tempfile.mkdtemp(prefix="direct_run_")
    for high in (False, True):
        rom = f"{d}/t.nds"; make_rom(rom, high, overlay)
        env = dict(os.environ, DQIX_RAMDUMP=f"{d},100", DQIX_FAST="1")
        t = time.time()
        r = subprocess.run([exe, rom, "-", "120", "1", f"{d}/t.sav"], cwd=d, env=env, capture_output=True, text=True, timeout=120)
        dt = time.time() - t
        dumps = [f for f in os.listdir(d) if "ram" in f.lower() and f.endswith(".bin")]
        if not dumps:
            print(r.stdout[-2000:], r.stderr[-3000:]); print("FAIL no memory dump"); return 1
        ram = open(f"{d}/{dumps[0]}", "rb").read()
        o = struct.unpack_from("<12I", ram, 0x300000)
        print(f"--- {'8' if high else '4'} MB ({dt:.1f} s for 120 frames)")
        check("memory size", len(ram), (8 if high else 4) << 20)
        check("the program ran", o[0], 0x39515144)
        check("calls (fib 15)", o[1], 610)
        check("a caller called again", o[2], 20)
        check("the block above 4 MB", o[3], 0x8BADF00D if high else (lambda v: v != 0x8BADF00D))
        check("0x027B1000 and 0x023B1000", o[4], 0x11111111 if high else 0x22222222)
        check("divider", o[5], 1000000 // 7)
        check("vertical blanks", o[6], lambda v: 85 <= v <= 100)
        check("thread B's argument", o[8], 0xB0B)
        check("thread B when asked for", o[9], 1)
        check("thread B from interrupts", o[7], lambda v: 80 <= v <= 100)
        check("long work across interrupts", o[11], 4 * 987)
        for f in dumps:
            os.remove(f"{d}/{f}")
    # the unpacker on its own
    src = f"{d}/b.c"
    z = blz(overlay)
    arr = lambda b: ",".join(map(str, b))
    open(src, "w").write('#include "nds.h"\n#undef getenv\nuint8_t* g_rom; size_t g_rom_size;\n'
                         f"static const uint8_t in[] = {{{arr(z)}}}, want[] = {{{arr(overlay)}}}; static uint8_t out[sizeof want];\n"
                         "int main(void) { return !(rom_blz_size(in, sizeof in) == sizeof want && rom_blz_unpack(in, sizeof in, out, sizeof out) && !memcmp(out, want, sizeof out)); }\n")
    sh("gcc", "-w", "-fsanitize=address,undefined", f"-I{ROOT}/runtime", src, f"{ROOT}/runtime/romscan.c", "-o", f"{d}/b")
    check("overlay unpacking", subprocess.run([f"{d}/b"]).returncode, 0)
    sh("gcc", "-O2", "-fsigned-char", "-ffp-contract=off", f"-I{ROOT}/runtime", f"{HERE}/smooth.c", f"{ROOT}/runtime/smooth3d.c", "-o", f"{d}/s", "-lm")
    ok &= subprocess.run([f"{d}/s"]).returncode == 0
    sh("gcc", "-O2", "-fsigned-char", f"-I{ROOT}/runtime", f"{HERE}/place.c", f"{ROOT}/runtime/place.c", "-o", f"{d}/p")
    ok &= subprocess.run([f"{d}/p"]).returncode == 0
    for cpu, own in ((9, []), (7, ["-DARM7", "-DINTERP7"])):   # the interpreter's table against asking one kind after another
        said = []
        for plain in ([], ["-DINTERP_PLAIN"]):
            for cc in ("gcc", "clang"):
                sh(cc, "-O2", "-w", "-fsigned-char", "-ffp-contract=off", "-DDQIX_DIRECT", f"-DRUN_IT=interp{cpu}_run", *own, *plain,
                   f"-I{ROOT}/runtime", f"{HERE}/interp.c", f"{ROOT}/runtime/interp.c", "-o", f"{d}/i")
                said.append(subprocess.run([f"{d}/i", "20000"], check=True, capture_output=True).stdout)
        assert len(said[0]) == 340000 and said.count(said[0]) == 4, f"the ARM{cpu}'s interpreters differ"
        print(f"interpreter, ARM{cpu}: 20000 programs, the same four ways")
    sh("gcc", "-O2", f"-I{ROOT}/runtime", f"{HERE}/steady.c", "-o", f"{d}/st")
    subprocess.run([f"{d}/st"], check=True)
    sh("gcc", "-O2", "-fsigned-char", f"-I{ROOT}/runtime", f"{HERE}/pivot.c", f"{ROOT}/runtime/pivot.c", "-o", f"{d}/v", "-lm")
    ok &= subprocess.run([f"{d}/v"]).returncode == 0
    return 0 if ok else 1


sys.exit(main())
