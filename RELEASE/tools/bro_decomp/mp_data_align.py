#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_data_align.py SP_GEN MP_GEN MATCHES EXTRA ADDR...: the MP address of SP data
addresses that mp_datamap.py couldn't map (their functions changed shape between the programs). For each paired
function (matches_sp.tsv plus the EXTRA pairs) that names the address, the two bodies are lined up line by line
(difflib, every hex number blanked); in a line that lines up, the n-th number of the SP line is the n-th of the MP
line. Votes per MP address; also tries struct offsets (the address minus a few bytes found as a whole)."""
import collections, difflib, glob, re, sys

HEX = re.compile(r"0x([0-9A-Fa-f]{5,8})u?\b")


def bodies(gen):
    out, name = {}, None
    for path in sorted(glob.glob(gen + "/recomp_0*.c")):
        for line in open(path, errors="replace"):
            if line.startswith("void sub_") and line.rstrip().endswith("(void)"):
                name = line[9:17].upper(); out[name] = []
            elif name and line.strip() and not line.startswith("loc_") and "PUSH32(esp, 0x00" not in line:
                out[name].append(line.strip())
    return out


sp, mp = bodies(sys.argv[1]), bodies(sys.argv[2])
pairs = collections.defaultdict(set)
for line in open(sys.argv[3]).read().splitlines()[1:]:
    f = line.split("\t"); pairs[f[1].upper()].add(f[0].upper())
for line in open(sys.argv[4]).read().splitlines()[1:]:
    f = line.split("\t"); pairs[f[0].upper()] = {f[1].upper()}
for want in sys.argv[5:]:
    w = int(want, 16)
    votes = collections.Counter()
    for f, lines in sp.items():
        if not any(("%X" % w) in l.upper() for l in lines):
            continue
        for g in pairs.get(f, ()):
            if g not in mp:
                continue
            a = [HEX.sub("#", l) for l in lines]
            b = [HEX.sub("#", l) for l in mp[g]]
            sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
            for i, j, n in sm.get_matching_blocks():
                for k in range(n):
                    x = [int(h, 16) for h in HEX.findall(lines[i + k])]
                    y = [int(h, 16) for h in HEX.findall(mp[g][j + k])]
                    for p, q in zip(x, y):
                        if p == w:
                            votes[(q, f)] += 1
    tally = collections.Counter()
    for (q, f), n in votes.items():
        tally[q] += 1
    print(want, [("%08X" % q, n) for q, n in tally.most_common(3)])
