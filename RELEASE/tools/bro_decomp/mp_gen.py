#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_gen.py SRC_GEN TABLE_TSV OUT_GEN: the multiplayer program's recompiled C with every
function of the stand-in table renamed sub_<ADDR> -> sub_<ADDR>_lifted (what mkgen.sh does for the campaign), so the
table's stand-ins take sub_<ADDR> and can still call the game's own code. The recompiler was run with no manual
functions, so each row must be defined exactly once; a row that isn't is reported. Files that change are written, the
rest are links (copies where the system makes none, as Windows often does), and files of an earlier run that the
recompiled C no longer has go. A file whose text is unchanged keeps its time (incremental builds)."""
import filecmp, os, re, shutil, sys

src, table, out = sys.argv[1:4]
rows = [l.split("\t")[0].upper() for l in open(table).read().splitlines()[1:] if l and not l.startswith("#")]
want = set(rows)
os.makedirs(out, exist_ok=True)
defs = re.compile(r"^void sub_([0-9A-F]{8})\(void\)$", re.M)
found = {}


def put(name, text):
    path = os.path.join(out, name)
    if os.path.islink(path):
        os.unlink(path)
    if not os.path.exists(path) or open(path, errors="surrogateescape").read() != text:
        open(path, "w", errors="surrogateescape").write(text)


def link(name):
    path, to = os.path.join(out, name), os.path.join(src, name)
    if os.path.islink(path) and os.readlink(path) == to:
        return
    if os.path.islink(path):
        os.unlink(path)
    if not os.path.exists(path):
        try:
            os.symlink(to, path)
        except OSError:
            pass
        if os.path.exists(path):        # (Wine's Python reports a link it didn't make)
            return
    if not os.path.exists(path) or not filecmp.cmp(to, path, shallow=False):
        shutil.copyfile(to, path)


for name in sorted(os.listdir(src)):
    if not re.fullmatch(r"recomp_0\d+\.c", name):
        if name != "recomp_funcs.h":
            link(name)
        continue
    text = open(os.path.join(src, name), errors="surrogateescape").read()

    def repl(m):
        if m.group(1) not in want:
            return m.group(0)
        found[m.group(1)] = found.get(m.group(1), 0) + 1
        return f"void sub_{m.group(1)}_lifted(void)"
    new = defs.sub(repl, text)
    put(name, new) if new != text else link(name)
h = open(os.path.join(src, "recomp_funcs.h")).read()
declared = set(re.findall(r"^void sub_([0-9A-F]{8})\(void\);$", h, re.M))
extra = [f"void sub_{a}_lifted(void);" for a in sorted(found)] + [f"void sub_{a}(void);" for a in sorted(want - declared)]
i = h.rfind("#endif")
put("recomp_funcs.h", h[:i] + "\n".join(extra) + "\n" + h[i:] if i > 0 else h + "\n".join(extra) + "\n")
for name in set(os.listdir(out)) - set(os.listdir(src)):
    os.unlink(os.path.join(out, name))
missing = [a for a in rows if a not in found]
twice = [a for a, n in found.items() if n > 1]
print(f"mp_gen: {len(rows)} rows, {len(found)} renamed, not in the recompiled C: {missing}, defined twice: {twice}")
sys.exit(1 if twice else 0)
