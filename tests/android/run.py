#!/usr/bin/env python3
"""Tests the app's patcher (Vcdiff.java) with patches written here from the format's description (RFC 3284):
every kind of instruction, code and address, checksums, and patches that must be refused. Needs a JDK."""
import os
import random
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "../../android/app/src/main/java/io/github/mcchinz/dqix/Vcdiff.java")
MAIN = """package io.github.mcchinz.dqix;
public class T { public static void main(String[] a) throws Exception {
  try { Vcdiff.apply(new java.io.File(a[0]), new java.io.FileInputStream(a[1]), new java.io.File(a[2]), null); }
  catch (Vcdiff.BadPatch e) { System.out.println("refused: " + e.getMessage()); System.exit(3); } } }"""


def table():
    t = [(("RUN", 0, 0),)] + [(("ADD", s, 0),) for s in range(18)]
    for m in range(9):
        t += [(("COPY", s, m),) for s in [0] + list(range(4, 19))]
    for m in range(9):
        for a in range(1, 5):
            for s in ((4, 5, 6) if m < 6 else (4,)):
                t.append((("ADD", a, 0), ("COPY", s, m)))
    return t + [(("COPY", 4, m), ("ADD", 1, 0)) for m in range(9)]


CODES = {c: i for i, c in enumerate(table())}
assert len(CODES) == 256


def num(v):
    out = [v & 127]
    while v > 127:
        v >>= 7
        out.append(v & 127 | 128)
    return bytes(reversed(out))


class Window:
    def __init__(self, rng, source, flags):
        self.r, self.src, self.flags = rng, source, flags
        self.t, self.data, self.addr = bytearray(), bytearray(), bytearray()
        self.near, self.same, self.slot = [0] * 4, [0] * 768, 0
        self.ops = []

    def add(self, b):
        self.data += b; self.t += b; self.ops.append(("ADD", len(b), 0))

    def run(self, v, n):
        self.data.append(v); self.t += bytes([v]) * n; self.ops.append(("RUN", n, 0))

    def copy(self, a, n):
        here = len(self.src) + len(self.t)
        ways = [(0, num(a)), (1, num(here - a))]
        ways += [(2 + i, num(a - x)) for i, x in enumerate(self.near) if a >= x]
        ways += [(6 + a % 768 // 256, bytes([a % 256]))] if self.same[a % 768] == a else []
        mode, enc = self.r.choice(ways)
        self.addr += enc
        self.near[self.slot] = a; self.slot = (self.slot + 1) % 4; self.same[a % 768] = a
        for i in range(a, a + n):
            self.t.append(self.src[i] if i < len(self.src) else self.t[i - len(self.src)])
        self.ops.append(("COPY", n, mode))

    def encode(self):
        inst, i = bytearray(), 0
        while i < len(self.ops):
            two = tuple(self.ops[i:i + 2])
            if two in CODES:
                inst.append(CODES[two]); i += 2; continue
            k, n, m = self.ops[i]; i += 1
            if ((k, n, m),) in CODES and n:
                inst.append(CODES[((k, n, m),)])
            else:
                inst.append(CODES[((k, 0, m),)]); inst += num(n)
        body = num(len(self.t)) + b"\0" + num(len(self.data)) + num(len(inst)) + num(len(self.addr))
        if self.flags & 4:
            body += zlib.adler32(bytes(self.t)).to_bytes(4, "big")
        return body + self.data + inst + self.addr


def make(rng, src, app, windows):
    out, patch = bytearray(), bytearray(b"\xd6\xc3\xc4\0" + (b"\x04" + num(len(app)) + app if app else b"\0"))
    for _ in range(windows):
        kind = rng.choice([0, 1, 1, 1] + ([2] if len(out) > 100 else [])) | rng.choice([0, 4, 4])
        whole = src if kind & 1 else bytes(out)
        pos = rng.randrange(len(whole) // 2) if kind & 3 else 0
        seg = whole[pos:pos + rng.randrange(20, len(whole) // 2 + 21)] if kind & 3 else b""
        w = Window(rng, seg, kind)
        w.add(rng.randbytes(5))
        for _ in range(rng.randrange(1, 400)):
            k = rng.randrange(4)
            if k == 0: w.add(rng.randbytes(rng.choice([1, 2, 3, 4, 17, 18, 200, 5000])))
            elif k == 1: w.run(rng.randrange(256), rng.choice([1, 100, 20000]))
            else:
                a = rng.choice(w.near + [rng.randrange(len(seg) + len(w.t))] * 3)
                a = min(a, len(seg) + len(w.t) - 1)
                w.copy(a, rng.choice([1, 4, 4, 5, 6, 18, 19, 300, 3000]) if a >= len(seg) else min(rng.choice([4, 5, 6, 18, 900]), max(1, len(seg) - a)))
        e = w.encode()
        patch += bytes([kind]) + (num(len(seg)) + num(pos) if kind & 3 else b"") + num(len(e)) + e
        out += w.t
    return bytes(patch), bytes(out)


def main():
    d = tempfile.mkdtemp(prefix="vcdiff_")
    open(f"{d}/T.java", "w").write(MAIN)
    subprocess.run(["javac", "-d", d, f"{d}/T.java", SRC], check=True)
    def apply(src, patch):
        open(f"{d}/s", "wb").write(src); open(f"{d}/p", "wb").write(patch)
        r = subprocess.run(["java", "-cp", d, "io.github.mcchinz.dqix.T", f"{d}/s", f"{d}/p", f"{d}/o"], capture_output=True, text=True)
        return r.returncode, r.stdout, open(f"{d}/o", "rb").read() if os.path.exists(f"{d}/o") else b""
    ok = True
    for seed in range(12):
        rng = random.Random(seed)
        src = rng.randbytes(60000)
        patch, want = make(rng, src, b"app//name" if seed % 2 else b"", 1 + seed)
        code, said, got = apply(src, patch)
        good = code == 0 and got == want
        ok &= good
        print("ok  " if good else "FAIL", f"patch {seed}: {len(patch)} -> {len(want)} bytes", said.strip())
    w = Window(random.Random(1), src, 5); w.copy(10, 500); e = w.encode()
    p = b"\xd6\xc3\xc4\0\0\x05" + num(len(src)) + num(0) + num(len(e)) + e
    other = src[:100] + bytes([src[100] ^ 1]) + src[101:]
    for name, s, q in (("a changed ROM", other, p), ("a shorter ROM", src[:200], p), ("not a patch", src, b"PATCH" + p), ("secondary compression", src, b"\xd6\xc3\xc4\0\x01\x02" + p[5:])):
        code, said, _ = apply(s, q)
        ok &= code == 3
        print("ok  " if code == 3 else "FAIL", f"{name}: {said.strip()}")
    return 0 if ok else 1


sys.exit(main())
