#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_translate.py: BRO's hand-written code for the multiplayer program (bromp), made at
build time from the campaign's sources, so the shared bro/src is never edited for MP.

  mp_translate.py --src bro/src --config bro/config --matches MATCHES_SP.tsv --addrs ADDRS_WANTED.tsv
                  --sp-funcs SP_GEN/recomp_funcs.h --out OUT_DIR

What it changes, per file (comments are read but never decide anything):
  - sub_<SP>, sub_<SP>_lifted -> sub_<MP>, sub_<MP>_lifted, by matches_sp.tsv (the most-voted MP function);
  - 0x00<SP> that is a campaign function's start -> its MP function's start;
  - 0x00<SP> in the SP data sections (.rdata 0x007B2FE0 through .XTLID 0x009A0D78) -> its MP address from mp_addrs_wanted.py (voted or between).
A file whose code (not its comments) still names something without an MP counterpart is left out; OUT/excluded.tsv
says what and why. The tables (stand_in_functions.tsv, ngl_functions.tsv) keep the rows whose function maps, with the
MP address; the others are listed in OUT/excluded.tsv. Everything else is copied as it is. Deterministic: the same
inputs give the same bytes."""
import argparse, collections, os, re, shutil, sys

HEX = re.compile(r"\b0x00([0-9A-Fa-f]{6})(u?)\b")
SUB = re.compile(r"\bsub_([0-9A-Fa-f]{8})(_lifted)?\b")
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)


def load_funcs(matches, sp_funcs_h):
    votes = collections.defaultdict(collections.Counter)
    for line in open(matches).read().splitlines()[1:]:
        f = line.split("\t")
        votes[f[1].upper()][f[0].upper()] += int(f[4]) if len(f) > 4 and f[4].isdigit() else 1
    fmap = {sp: c.most_common(1)[0][0] for sp, c in votes.items()}
    starts = set(m.upper() for m in re.findall(r"void sub_([0-9A-Fa-f]{8})\(void\);", open(sp_funcs_h).read()))
    return fmap, starts


def load_addrs(path):
    out = {}
    for line in open(path).read().splitlines()[1:]:
        sp, mp, how, _ = line.split("\t")
        if how != "unknown":
            out[sp.upper()] = mp.upper()
    return out


MARK = re.compile(r"^#if !defined\(BRO_MP\).*?(?:^#else /\* BRO_MP \*/[^\n]*\n(.*?))?^#endif /\* BRO_MP \*/[^\n]*\n", re.S | re.M)


def translate_text(text, fmap, starts, amap):
    missing = set()
    # the campaign-only parts (#if !defined(BRO_MP) ... [#else /* BRO_MP */ ...] #endif /* BRO_MP */) are left out
    text = MARK.sub(lambda m: m.group(1) or "", text)

    def code_only(t):
        return COMMENT.sub(" ", t)

    def sub_repl(m):
        a = m.group(1).upper()
        if a in fmap:
            return "sub_" + fmap[a] + (m.group(2) or "")
        missing.add("sub_" + a)
        return m.group(0)

    def hex_repl(m):
        a = "00" + m.group(1).upper()
        if a in amap:                       # an address found by hand wins over everything else
            return "0x" + amap[a] + m.group(2)
        if a in starts:
            if a in fmap:
                return "0x" + fmap[a] + m.group(2)
            missing.add("0x" + a)
            return m.group(0)
        if a in amap:
            return "0x" + amap[a] + m.group(2)
        if 0x00011000 <= int(a, 16) < 0x007B2FE0 and int(a, 16) & 0xFFF:   # inside the campaign's code, not a start
            missing.add("0x" + a)
            return m.group(0)
        if 0x007B2FE0 <= int(a, 16) < 0x009A0D78:      # default.xbe .rdata through .XTLID
            if a in amap:
                return "0x" + amap[a] + m.group(2)
            missing.add("0x" + a)
        return m.group(0)

    # what is missing is decided on the code alone; the whole text (comments too) is rewritten
    probe = code_only(text)
    SUB.sub(sub_repl, probe)
    HEX.sub(hex_repl, probe)
    code_missing = set(missing)
    missing.clear()
    out = HEX.sub(hex_repl, SUB.sub(sub_repl, text))
    return out, code_missing


def translate_table(src, dst, fmap, excluded):
    lines = open(src).read().splitlines()
    out = []
    for line in lines:
        if not line or line.startswith("#") or line.startswith("address"):
            out.append(line)
            continue
        f = line.split("\t")
        a = f[0].upper()
        if a in fmap:
            f[0] = fmap[a]
            out.append("\t".join(f))
        else:
            excluded.append((os.path.basename(src), f"row {a} {f[1]}", "no MP function"))
    with open(dst, "w") as o:
        o.write("\n".join(out) + "\n")


def main():
    ap = argparse.ArgumentParser()
    for k in ("src", "config", "matches", "addrs", "sp-funcs", "out"):
        ap.add_argument("--" + k, required=True)
    ap.add_argument("--extra", help="sp, mp, how: pairs found by hand or by mp_by_shape/mp_by_data (they win)")
    ap.add_argument("--addr-extra", help="the same for data addresses")
    a = ap.parse_args()
    fmap, starts = load_funcs(a.matches, a.sp_funcs)
    if a.extra:
        for line in open(a.extra).read().splitlines()[1:]:
            sp, mp = line.split("\t")[:2]
            fmap[sp.upper()] = mp.upper()
    amap = load_addrs(a.addrs)
    if a.addr_extra:
        for line in open(a.addr_extra).read().splitlines()[1:]:
            sp, mp = line.split("\t")[:2]
            amap[sp.upper()] = mp.upper()
    excluded = []
    out_src = os.path.join(a.out, "src")
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    for root, _, files in os.walk(a.src):
        for name in sorted(files):
            if ".bak" in name or ".orig" in name:
                continue
            path = os.path.join(root, name)
            rel = os.path.relpath(path, a.src)
            dst = os.path.join(out_src, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            # bro_xnet.*, bro_mp_*: written for the multiplayer program, its addresses are codmp_xboxf.xbe's already
            if name.startswith(("bro_xnet.", "bro_mp_")) or not name.endswith((".c", ".cpp", ".h", ".hpp", ".inc")):
                shutil.copyfile(path, dst)
                continue
            text, missing = translate_text(open(path, errors="replace").read(), fmap, starts, amap)
            with open(dst, "w") as o:
                o.write(text)
            if missing:
                excluded.append((rel, " ".join(sorted(missing)), "no MP counterpart"))
    os.makedirs(os.path.join(a.out, "config"), exist_ok=True)
    for t in ("stand_in_functions.tsv", "ngl_functions.tsv"):
        translate_table(os.path.join(a.config, t), os.path.join(a.out, "config", t), fmap, excluded)
    with open(os.path.join(a.out, "excluded.tsv"), "w") as o:
        o.write("what\tnames\twhy\n")
        for row in excluded:
            o.write("\t".join(row) + "\n")
    files = sum(1 for r in excluded if not r[1].startswith("row "))
    rows = len(excluded) - files
    print(f"mp_translate: {len(fmap)} functions, {len(amap)} data addresses; files with misses {files}, rows dropped {rows}")


if __name__ == "__main__":
    sys.exit(main())
