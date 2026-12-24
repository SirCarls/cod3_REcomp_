#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_row_shapes.py SP_GEN SP_TABLE MP_GEN MP_TABLE: the stand-in rows whose game function
doesn't have the same shape in both programs. The two were linked with their own whole-program register choices, so a
row with another shape may take its arguments elsewhere: for those, what each version reads before it writes."""
import glob, re, sys
HEX = re.compile(r"0x[0-9A-Fa-f]+u?\b|\bsub_[0-9A-Fa-f]{8}\b|\bloc_[0-9A-Fa-f]{8}\b")


def bodies(gen, want):
    out, name = {}, None
    for p in sorted(glob.glob(gen + "/recomp_0*.c")):
        for line in open(p, errors="replace"):
            m = re.match(r"void sub_([0-9A-F]{8})(_lifted)?\(void\)$", line)
            if m:
                name = m.group(1) if m.group(1) in want else None
                if name: out[name] = []
            elif name and line.strip() and not re.search(r"bgr_|RECOMP_FP_PC|g_seh_ebp|g_ebp|\* |_fas|_fa|^ \*|^/\*|^}", line.strip()[:200] if False else line):
                out[name].append(line.strip())
    return out


def rows(p):
    return [l.split("\t") for l in open(p).read().splitlines()[1:] if l and l[0] != "#"]


def reads(lines):
    seen, r, s = set(), [], set()
    for l in lines[:60]:
        body = l.split("/*")[0]
        m = re.match(r"(eax|ecx|edx|esi|edi|ebx) = (.*)", body)
        rhs = m.group(2) if m else body
        push = re.match(r"PUSH32\(esp, (esi|edi|ebx|ebp)\)", body)
        if not push:
            for g in re.findall(r"\b(eax|ecx|edx|esi|edi|ebx)\b", rhs):
                if g not in seen: r.append(g); seen.add(g)
        if m: seen.add(m.group(1))
        if "ABI_CALL" in body or "goto" in body: break
    return r


spn = {r[1]: r for r in rows(sys.argv[2])}
mpr = rows(sys.argv[4])
sp = bodies(sys.argv[1], {r[0] for r in spn.values()})
mp = bodies(sys.argv[3], {r[0] for r in mpr})
same = 0
for r in mpr:
    s = spn.get(r[1])
    if not s: continue
    a, b = sp.get(s[0]), mp.get(r[0])
    if a is None: print("no SP body", s[0], r[1], r[6]); continue
    if [HEX.sub("#", x) for x in a] == [HEX.sub("#", x) for x in b]: same += 1; continue
    print(f"{s[0]} -> {r[0]} {r[1][:44]} [{r[6][:40]}] lines {len(a)}/{len(b)} reads SP {reads(a)} MP {reads(b)}")
print("same shape:", same, "of", len(mpr))
