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


def make_rom(path, high, overlay, naming=False):
    d = tempfile.mkdtemp(prefix="direct_")
    h = ["-DHIGH"] if high else []
    sh("clang", *FLAGS, *(["-DNAMING"] if naming else []), "-c", f"{HERE}/arm9.c", "-o", f"{d}/a.o")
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
        make_rom(sys.argv[2], True, overlay, "naming" in sys.argv[3:]); return 0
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
    return 0 if ok else 1


sys.exit(main())
