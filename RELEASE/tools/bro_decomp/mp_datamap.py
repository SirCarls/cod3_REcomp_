#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_datamap.py SP_GEN MP_GEN MATCHES OUT.tsv: a map of the campaign's (default.xbe) data
addresses to the multiplayer program's (codmp_xboxf.xbe) ones, from the lifted C of the function pairs that
dev/bro-decomp/bro_mp/matches_sp.tsv matched. In a pair whose bodies have the same shape (the same lines once every
hex number is blanked), the n-th number of one is the n-th number of the other, so each SP number that differs gives a
vote for its MP number. Only numbers in the SP data range (.rdata 0x007B2FE0 through .XTLID 0x009A0D78) are kept. Output: sp, mp, votes, against
(votes for other MP numbers), functions; the hand-written BRO code uses it to find its MP globals."""
import collections, glob, re, sys

HEX = re.compile(r"0x([0-9A-Fa-f]{5,8})u?\b")


def bodies(gen):
    out, name, lines = {}, None, []
    for path in sorted(glob.glob(gen + "/recomp_0*.c")):
        for line in open(path, errors="replace"):
            if line.startswith("void sub_") and line.rstrip().endswith("(void)"):
                if name:
                    out[name] = lines
                name, lines = line[9:17].upper(), []
            elif name:
                if line.startswith("}"):
                    out[name] = lines
                    name, lines = None, []
                elif "loc_" not in line and "PUSH32(esp, 0x00" not in line:
                    lines.append(line.strip())
    return out


def shape(lines):
    return [HEX.sub("#", l) for l in lines], [int(h, 16) for l in lines for h in HEX.findall(l)]


def main():
    sp_gen, mp_gen, matches, out = sys.argv[1:5]
    sp, mp = bodies(sp_gen), bodies(mp_gen)
    votes = collections.defaultdict(collections.Counter)
    where = collections.defaultdict(set)
    pairs = same = 0
    for row in open(matches).read().splitlines()[1:]:
        f = row.split("\t")
        m, s = f[0].upper(), f[1].upper()
        if s not in sp or m not in mp:
            continue
        pairs += 1
        ss, sn = shape(sp[s])
        ms, mn = shape(mp[m])
        if ss != ms or len(sn) != len(mn):
            continue
        same += 1
        for a, b in zip(sn, mn):
            if 0x007B2FE0 <= a < 0x009A0D78 and a != b:   # default.xbe .rdata through .XTLID
                votes[a][b] += 1
                where[a].add(s)
    with open(out, "w") as o:
        o.write("sp\tmp\tvotes\tagainst\tfunctions\n")
        for a in sorted(votes):
            (b, n), = votes[a].most_common(1)
            o.write(f"{a:08X}\t{b:08X}\t{n}\t{sum(votes[a].values()) - n}\t{len(where[a])}\n")
    print(f"pairs {pairs}, same shape {same}, data addresses mapped {len(votes)}")


if __name__ == "__main__":
    main()
