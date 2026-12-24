#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_by_strings.py SP_XBE SP_GEN MP_XBE MP_GEN ADDR...: for campaign functions that
matches_sp.tsv didn't pair, the multiplayer functions that use the same strings (the text the function pushes or
loads, read from each program's .xbe). Prints each SP function's strings and the MP functions naming all of them."""
import glob, re, struct, sys, collections

HEX = re.compile(r"0x([0-9A-Fa-f]{5,8})u?\b")


def xbe(path):
    d = open(path, "rb").read()
    base, = struct.unpack_from("<I", d, 0x104)
    n, sh = struct.unpack_from("<II", d, 0x11C)
    secs = [struct.unpack_from("<IIIII", d, sh - base + i * 56) for i in range(n)]

    def text(va):
        for _, v, vs, r, rs in secs:
            if v <= va < v + rs:
                o = r + va - v
                e = d.find(b"\0", o, o + 200)
                s = d[o:e] if e > o else b""
                if len(s) >= 3 and all(32 <= c < 127 for c in s):
                    return s.decode()
        return None
    return text


def bodies(gen):
    out, name = {}, None
    for path in sorted(glob.glob(gen + "/recomp_0*.c")):
        for line in open(path, errors="replace"):
            if line.startswith("void sub_") and line.rstrip().endswith("(void)"):
                name = line[9:17].upper(); out[name] = []
            elif name:
                out[name] += [int(h, 16) for h in HEX.findall(line)]
    return out


def main():
    sp_text, sp_b = xbe(sys.argv[1]), bodies(sys.argv[2])
    mp_text, mp_b = xbe(sys.argv[3]), bodies(sys.argv[4])
    mp_strings = {f: set(filter(None, (mp_text(v) for v in set(vs)))) for f, vs in mp_b.items()}
    for a in sys.argv[5:]:
        a = a.upper().zfill(8)
        ss = set(filter(None, (sp_text(v) for v in set(sp_b.get(a, [])))))
        hits = [f for f, s in mp_strings.items() if ss and ss <= s]
        print(a, sorted(ss)[:4], "->", hits[:6])


if __name__ == "__main__":
    main()
