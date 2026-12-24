#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_row_disasm.py SP_XBE SP_TABLE MP_XBE MP_TABLE SP_FUNCS_H MP_FUNCS_H: the stand-in rows
compared in the two programs' machine code (objdump; addresses and big constants blanked), since the campaign's
recompiled C leaves its stand-in functions out. Prints the rows whose code differs, with the first registers each
version reads and the stack arguments it uses: those may take their arguments elsewhere in multiplayer."""
import bisect, re, struct, subprocess, sys, tempfile, os

BIG = re.compile(r"0x[0-9a-f]{4,8}|\b[0-9a-f]{5,8}\b")


def image(path):
    d = open(path, "rb").read()
    base, = struct.unpack_from("<I", d, 0x104)
    n, sh = struct.unpack_from("<II", d, 0x11C)
    return d, [struct.unpack_from("<IIIII", d, sh - base + i * 56) for i in range(n)]


def read(img, va, n):
    d, secs = img
    for _, v, vs, r, rs in secs:
        if v <= va < v + rs:
            return d[r + va - v:r + min(va - v + n, rs)]
    return b""


def starts(h):
    return sorted({int(a, 16) for a in re.findall(r"void sub_([0-9A-F]{8})\(void\);", open(h).read())})


def dis(img, va, st):
    i = bisect.bisect_right(st, va)
    n = min((st[i] if i < len(st) else va + 4096) - va, 6000)
    with tempfile.NamedTemporaryFile(delete=False) as f:
        f.write(read(img, va, n))
    out = subprocess.run(["objdump", "-D", "-b", "binary", "-m", "i386", "-M", "intel", "--no-show-raw-insn",
                          f"--adjust-vma={va}", f.name], capture_output=True, text=True).stdout
    os.unlink(f.name)
    lines = [re.sub(r"\s+", " ", l.split("\t", 1)[1].strip()) for l in out.splitlines() if re.match(r"\s*[0-9a-f]+:\t", l)]
    while lines and lines[-1] in ("nop", "int3", "xchg ax,ax") or (lines and lines[-1].startswith(("lea ecx,[ecx+", "mov edi,edi", "lea esp,[esp+"))):
        lines.pop()
    return lines


def entry(lines):
    seen, r, st = set(), [], set()
    for l in lines[:80]:
        st |= set(re.findall(r"\[e(?:sp|bp)\+0x[0-9a-f]+\]", l)) if len(st) < 6 else set()
        op, _, args = l.partition(" ")
        dst, _, src = args.partition(",")
        if op == "push": use = ""
        elif op in ("mov", "lea", "movzx", "movsx", "pop") and not dst.startswith(("DWORD", "BYTE", "WORD")): use = src
        elif op in ("xor", "sub") and dst == src: use = ""
        else: use = args
        for g in re.findall(r"\be?(ax|cx|dx|si|di|bx)\b|\b([acdb])[lh]\b", use):
            g = "e" + (g[0] or g[1] + "x")
            if g not in seen: r.append(g); seen.add(g)
        m = re.match(r"e?(ax|cx|dx|si|di|bx)$", dst)
        if m: seen.add("e" + m.group(1))
        if op == "call" or op.startswith("j"): break
    return r, sorted(st)


rows = lambda p: [l.split("\t") for l in open(p).read().splitlines()[1:] if l and l[0] != "#"]
a, b = image(sys.argv[1]), image(sys.argv[3])
sa, sb = starts(sys.argv[5]), starts(sys.argv[6])
spn = {}
for r in rows(sys.argv[2]): spn.setdefault(r[1], r[0])
same = differ = 0
for r in rows(sys.argv[4]):
    s = spn.get(r[1])
    if not s: continue
    x, y = dis(a, int(s, 16), sa), dis(b, int(r[0], 16), sb)
    if [BIG.sub("#", l) for l in x] == [BIG.sub("#", l) for l in y]: same += 1; continue
    ex, ey = entry(x), entry(y)
    differ += 1
    print(f"{'ENTRY' if ex != ey else 'body '} {s}->{r[0]} {r[1][:46]} [{r[6][:36]}] {len(x)}/{len(y)} insns SP {ex} MP {ey}" if ex != ey
          else f"body  {s}->{r[0]} {r[1][:46]} [{r[6][:36]}] {len(x)}/{len(y)} insns")
print("same code:", same, "differ:", differ)
