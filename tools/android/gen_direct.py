#!/usr/bin/env python3
"""Writes runtime/direct_tab.h: what the "direct" build (the game's code interpreted straight from the ROM,
nothing compiled from it) needs to know about where things are.

  gen_direct.py        (from the project folder)

From hle.txt, wrap.txt, tags.txt, patches.txt and the symbol map, addresses only: nothing of the game.
All are USA addresses; the runtime moves the main code's for the European ROM (nds.h: usa_main)."""
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CFG = os.path.join(ROOT, "config", "usa", "arm9")
SYM = re.compile(r"^(\S+) kind:function\((arm|thumb),size=0x([0-9a-f]+)[^)]*\) addr:0x([0-9a-f]+)")


def lines(name):
    for line in open(os.path.join(ROOT, name)):
        p = line.split("#")[0].split()
        if p:
            yield p


def syms(mod):
    path = os.path.join(CFG, "symbols.txt") if mod == "main" else \
        os.path.join(CFG, mod, "symbols.txt") if mod in ("itcm", "dtcm") else os.path.join(CFG, "overlays", mod, "symbols.txt")
    out = {}
    for line in open(path):
        m = SYM.match(line)
        if m:
            out[int(m.group(4), 16)] = (m.group(2) == "thumb", int(m.group(3), 16))
    return out


def main():
    cache = {}
    def at(mod, a):
        if mod not in cache:
            cache[mod] = syms(mod)
        if a not in cache[mod]:
            raise SystemExit(f"{mod} {a:08x}: not a function in the symbol map")
        return cache[mod][a]
    ovl = lambda mod: int(mod[2:]) if mod.startswith("ov") else -1
    out = ["/* written by tools/android/gen_direct.py (addresses only; USA ones) */", "#pragma once", ""]
    out += [f"void hle_{p[2]}(Cpu* c);" for p in lines("hle.txt")]
    hooks = {}
    for mod, a, name in lines("wrap.txt"):
        hooks.setdefault((mod, int(a, 16)), []).append(name)
    names = [n for v in hooks.values() for n in v]
    out += [f"void wrap_{n}(Cpu* c);" for n in names]
    out += ["", "/* always there: the game's thread switches */", "static const DirectHook DIRECT_HLE[] = {"]
    for mod, a, name in lines("hle.txt"):
        th, _ = at(mod, int(a, 16))
        out.append(f'    {{ {ovl(mod)}, 0x{int(a, 16) | th:08x}u, hle_{name}, "{name}" }},')
    out += ["};", "/* the runtime's hooks around the game's own functions (wrap.txt), outermost first */",
            "static const DirectHook DIRECT_WRAP[] = {"]
    tail = []
    for i, ((mod, a), ns) in enumerate(hooks.items()):
        th, _ = at(mod, a)
        out.append(f'    {{ {ovl(mod)}, 0x{a | th:08x}u, wrap_{ns[0]}, "{ns[0]}" }},')
        for n, nxt in zip(ns, ns[1:]):
            tail.append(f"void wrap_{n}_orig(Cpu* c) {{ wrap_{nxt}(c); }}")
        tail.append(f"void wrap_{ns[-1]}_orig(Cpu* c) {{ direct_original(c, {i}); }}")
    out += ["};", "static void direct_original(Cpu* c, int i);"] + tail
    out += ["", "/* where each overlay's code is (the rest is data, which changes once it runs): id, first, end */",
            "static const uint32_t DIRECT_OVL[][3] = {"]
    for d in sorted(os.listdir(os.path.join(CFG, "overlays"))):
        s = syms(d)
        if s:
            out.append(f"    {{ {ovl(d)}, 0x{min(s):08x}u, 0x{max(a + v[1] for a, v in s.items()):08x}u }},")
    out += ["};", "", "/* calls whose 3D carries a tag (tags.txt): the call's address, the tag */", "static const uint32_t DIRECT_TAGS[][2] = {"]
    out += [f"    {{ 0x{int(a, 16):08x}u, {t} }}," for m, a, t in lines("tags.txt")]
    out += ["};", "/* instructions replaced (patches.txt): overlay, address, the new word */", "static const uint32_t DIRECT_PATCH[][3] = {"]
    out += [f"    {{ {ovl(m)}, 0x{int(a, 16):08x}u, 0x{int(w, 16):08x}u }}," for m, a, w in lines("patches.txt")]
    out += ["};", ""]
    with open(os.path.join(ROOT, "runtime", "direct_tab.h"), "w", newline="\n") as f:
        f.write("\n".join(out))


main()
