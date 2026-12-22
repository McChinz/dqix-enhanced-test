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
        return "static const u32 MODEL[][2] = {" + ",".join(f"{{{a},{v}u}}" for a, v in out) + "};\n"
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
    return "static const u32 MODEL[][2] = {" + ",".join(f"{{{a},{v}u}}" for a, v in out) + "};\n"


def make_rom(path, high, overlay, naming=False, model=False):
    d = tempfile.mkdtemp(prefix="direct_")
    open(f"{d}/models.h", "w").write(models(model == 2))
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
        make_rom(sys.argv[2], True, overlay, "naming" in sys.argv[3:], 2 if "scenery" in sys.argv[3:] else "models" in sys.argv[3:]); return 0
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
    return 0 if ok else 1


sys.exit(main())
