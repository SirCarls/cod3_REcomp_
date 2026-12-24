#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_ret_check.py GEN TABLE: each stand-in row's argument bytes against the "ret N" of the
multiplayer function it replaces (esp += 4 + N in the recompiled C). A row that differs would corrupt the stack."""
import glob, re, sys
rets, name = {}, None
for p in sorted(glob.glob(sys.argv[1] + "/recomp_0*.c")):
    for line in open(p, errors="replace"):
        m = re.match(r"void sub_([0-9A-F]{8})(_lifted)?\(void\)$", line)
        if m:
            name = m.group(1); rets[name] = [set(), False]
        elif name:
            for n in re.findall(r"esp \+= (\d+|0x[0-9A-F]+); return; /\* ret", line):
                rets[name][0].add(int(n, 0) - 4)
            if "tail jmp" in line:
                rets[name][1] = True
bad = 0
for line in open(sys.argv[2]).read().splitlines()[1:]:
    f = line.split("\t")
    if len(f) < 4 or f[0].startswith("#"):
        continue
    r, tail = rets.get(f[0].upper(), (set(), False))
    n = int(f[3] or 0)
    if r and r != {n}:
        bad += 1; print("DIFFERS", f[0], f[1], "table", n, "MP ret", sorted(r))
    elif not r:
        print("no ret seen", f[0], f[1], "tail jump" if tail else "")
print("rows that differ:", bad)
