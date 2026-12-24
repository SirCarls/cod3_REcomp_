#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_addrs_wanted.py DATAMAP SRC OUT.tsv: every data address (>= 0x00800000) the
hand-written BRO code names, with its multiplayer address: 'voted' from mp_datamap.py (no votes against), or 'between'
when the nearest voted addresses below and above it (each within 0x400) moved by the same amount (an address inside
a struct or table whose ends were matched). Anything else is 'unknown' and has to be found by hand."""
import bisect, glob, os, re, sys

dm, src, out = sys.argv[1:4]
voted = {}
for line in open(dm).read().splitlines()[1:]:
    a, b, v, against, f = line.split("\t")
    if against == "0":
        voted[int(a, 16)] = int(b, 16)
keys = sorted(voted)
want = {}
for p in glob.glob(src + "/**/*", recursive=True):
    if "/bro_xnet." in p or "/bro_mp_" in p:      # multiplayer-only, with its own addresses
        continue
    if not p.endswith((".c", ".cpp", ".h")) or ".bak" in p:
        continue
    for h in re.findall(r"0x00([7-9A-F][0-9A-F]{5})u?\b", open(p, errors="replace").read()):
        if 0x007B2FE0 <= int(h, 16) < 0x009A0D78:      # default.xbe .rdata through .XTLID
            want.setdefault(int(h, 16), set()).add(os.path.relpath(p, src))
counts = {"voted": 0, "between": 0, "unknown": 0}
with open(out, "w") as o:
    o.write("sp\tmp\thow\tfiles\n")
    for a in sorted(want):
        how, b = "unknown", 0
        if a in voted:
            how, b = "voted", voted[a]
        else:
            i = bisect.bisect_left(keys, a)
            if 0 < i < len(keys):
                lo, hi = keys[i - 1], keys[i]
                if a - lo <= 0x400 and hi - a <= 0x400 and voted[lo] - lo == voted[hi] - hi:
                    how, b = "between", a + voted[lo] - lo
        counts[how] += 1
        o.write(f"{a:08X}\t{b:08X}\t{how}\t{','.join(sorted(want[a]))}\n")
print(counts)
