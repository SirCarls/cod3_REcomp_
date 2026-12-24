#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_missing_funcs.py XBE GEN OUT: functions the disassembly never found, because only
pointers reach them (callback and vtable entries, addresses pushed or stored by code). A candidate is a 32-bit value
in the image (any aligned word of the data sections, any immediate in the recompiled C) that points into a code
section, outside every recompiled function, right after padding or a return. OUT: one address a line."""
import bisect, glob, re, struct, sys

d = open(sys.argv[1], "rb").read()
base, = struct.unpack_from("<I", d, 0x104)
n, sh = struct.unpack_from("<II", d, 0x11C)
secs = []
for i in range(n):
    f, v, vs, r, rs, no = struct.unpack_from("<IIIIII", d, sh - base + i * 56)
    secs.append((d[no - base:d.index(b"\0", no - base)].decode(), v, vs, r, rs, f))
code = [s for s in secs if s[5] & 4 and s[0] not in (".rdata", ".data")]
DATA = (".rdata", ".data", "XON_RD", ".data1", "DOLBY")
ranges = []
consts = set()
for p in glob.glob(sys.argv[2] + "/recomp_0*.c"):
    for line in open(p, errors="replace"):
        m = re.match(r" \* Original: 0x([0-9A-F]+) - 0x([0-9A-F]+)", line)
        if m:
            ranges.append((int(m.group(1), 16), int(m.group(2), 16)))
        elif "CALL" not in line and "0x" in line:
            consts.update(int(h, 16) for h in re.findall(r"0x([0-9A-F]{5,8})\b", line))
ranges.sort()
st = [a for a, _ in ranges]


def byte(va):
    for _, v, vs, r, rs, _f in secs:
        if v <= va < v + rs:
            return d[r + va - v]
    return None


def inside(va):
    i = bisect.bisect_right(st, va) - 1
    return i >= 0 and ranges[i][0] <= va < ranges[i][1]


words = {}
for name, v, vs, r, rs, _ in secs:
    if name in DATA or name.startswith("MP_"):
        for o in range(0, rs - 3, 4):
            words.setdefault(struct.unpack_from("<I", d, r + o)[0], f"{name} {v + o:08X}")
for c in consts:
    words.setdefault(c, "code")
out = []
for va, where in sorted(words.items()):
    if not any(v <= va < v + rs for _, v, vs, r, rs, _f in code) or inside(va):
        continue
    prev, cur = byte(va - 1), byte(va)
    if va % 16 and where == "code" and prev not in (0xCC, 0x90, 0xC3):
        continue
    if cur in (0xCC, 0x00, None) or prev not in (0xCC, 0x90, 0xC3, 0x00, 0xFF, 0x03) and byte(va - 3) != 0xC2:
        continue
    out.append((va, where))
open(sys.argv[3], "w").write("".join(f"{a:08X}\t{w}\n" for a, w in out))
print(len(ranges), "functions known;", len(out), "missing candidates;", sum(a % 16 == 0 for a, _ in out), "16-aligned;", sum(w == "code" for _, w in out), "from code")
