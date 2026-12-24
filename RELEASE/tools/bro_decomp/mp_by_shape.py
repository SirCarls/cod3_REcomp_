#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_by_shape.py SP_GEN MP_GEN ADDR...: for campaign functions matches_sp.tsv didn't pair,
the multiplayer functions whose lifted C has the same shape (every hex number blanked, labels dropped), and, if none
does, the closest by line similarity (difflib ratio, best 3)."""
import difflib, glob, re, sys

HEX = re.compile(r"0x[0-9A-Fa-f]+u?\b|\bsub_[0-9A-Fa-f]{8}\b|\bloc_[0-9A-Fa-f]{8}\b")


def bodies(gen):
    out, name = {}, None
    for path in sorted(glob.glob(gen + "/recomp_0*.c")):
        for line in open(path, errors="replace"):
            if line.startswith("void sub_") and line.rstrip().endswith("(void)"):
                name = line[9:17].upper(); out[name] = []
            elif name and line.strip() and not line.startswith("loc_"):
                out[name].append(HEX.sub("#", line.strip()))
    return {k: tuple(v) for k, v in out.items()}


sp, mp = bodies(sys.argv[1]), bodies(sys.argv[2])
by_shape = {}
for k, v in mp.items():
    by_shape.setdefault(v, []).append(k)
for a in sys.argv[3:]:
    a = a.upper().zfill(8)
    s = sp.get(a)
    if s is None:
        print(a, "not in SP gen"); continue
    same = by_shape.get(s, [])
    if same:
        print(a, "same shape:", same[:5]); continue
    near = sorted(((difflib.SequenceMatcher(None, s, v, autojunk=False).quick_ratio(), k) for k, v in mp.items()
                   if abs(len(v) - len(s)) <= max(8, len(s) // 5)), reverse=True)[:8]
    best = sorted(((difflib.SequenceMatcher(None, s, mp[k], autojunk=False).ratio(), k) for _, k in near), reverse=True)[:3]
    print(a, len(s), "lines; closest:", [(k, round(r, 3)) for r, k in best])
