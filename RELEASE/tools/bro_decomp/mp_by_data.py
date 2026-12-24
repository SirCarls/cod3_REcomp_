#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_by_data.py SP_GEN MP_GEN DATAMAP ADDR...: for campaign functions matches_sp.tsv
didn't pair (boilerplate like the shader classes' _Register functions, whose code is the same and only their data
differs): map the function's SP data addresses through mp_datamap.py's table and list the MP functions that name
all of the mapped ones. One hit = the counterpart."""
import glob, re, sys

HEX = re.compile(r"0x([0-9A-Fa-f]{5,8})u?\b")


def consts(gen):
    out, name = {}, None
    for path in sorted(glob.glob(gen + "/recomp_0*.c")):
        for line in open(path, errors="replace"):
            if line.startswith("void sub_") and line.rstrip().endswith("(void)"):
                name = line[9:17].upper(); out[name] = set()
            elif name:
                out[name].update(int(h, 16) for h in HEX.findall(line))
    return out


sp, mp = consts(sys.argv[1]), consts(sys.argv[2])
dm = {}
for line in open(sys.argv[3]).read().splitlines()[1:]:
    a, b, v, against, _ = line.split("\t")
    if against == "0":
        dm[int(a, 16)] = int(b, 16)
for a in sys.argv[4:]:
    a = a.upper().zfill(8)
    want = {dm[c] for c in sp.get(a, ()) if c in dm}
    hits = [f for f, cs in mp.items() if want and want <= cs] if want else []
    print(a, "mapped data", len(want), "->", hits[:5])
