#!/usr/bin/env python3
"""The multiplayer program's source tree and recompiled C, from the campaign's sources (bromp is the same port built
on the disc's other program, codmp_xboxf.xbe).

mp_tree.py --project DIR --sp-funcs recomp_funcs.h --mp-gen DIR --out DIR

  --project   the folder holding bro/ and the shared folders beside it (ngl_vk, xplat, ...)
  --sp-funcs  the campaign lift's recomp_funcs.h (which functions exist there)
  --mp-gen    the lift of codmp_xboxf.xbe, as the recompiler wrote it
  --out       gets tree/ (what CMake builds), gen/ (the recompiled C with the native stand-ins' functions renamed)
              and work/ (tables made on the way)

Steps: the campaign's addresses in bro/src and bro/config are put into multiplayer's (mp_addrs_wanted.py,
mp_translate.py, with the tables in bro/config/mp), the rows only multiplayer has are added (mp_add_rows.py), and the
recompiled C is made to call the stand-ins (mp_gen.py). Remade in place: a file that didn't change keeps its time, so
a build after it compiles only what changed. Works the same on Windows and Linux. [bro1-native1] 2026-12-15"""
import argparse
import filecmp
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True   # no __pycache__ in the project's folder
sys.path.insert(0, str(Path(__file__).resolve().parent))   # (-I leaves the script's own folder out)
import mp_move  # noqa: E402

HERE = Path(__file__).resolve().parent
# What bro/CMakeLists.txt reads beside bro/ (nothing else of the project folder belongs in the tree)
SHARED = ("ngl_vk", "xplat", "inputkit", "tools/bro_decomp", "COD_3_WAW_Setup-tool/recomp/src")


def run(script: str, *args) -> None:
    subprocess.run([sys.executable, "-I", str(HERE / script), *map(str, args)], check=True)


def is_backup(path: Path) -> bool:
    return ".bak" in path.name or path.name == "__pycache__"


def copy_changed(src: Path, dst: Path) -> None:
    if not dst.is_file() or dst.is_symlink() or not filecmp.cmp(src, dst, shallow=False):
        dst.parent.mkdir(parents=True, exist_ok=True)
        if dst.is_symlink():
            dst.unlink()
        shutil.copyfile(src, dst)


def sync(src: Path, dst: Path, delete: bool, skip=()) -> None:
    """src's files into dst, only the changed ones; with `delete`, files src doesn't have go."""
    wanted = {p.relative_to(src) for p in src.rglob("*")
              if p.is_file() and p.name not in skip and not any(is_backup(q) for q in [p, *p.parents])}
    for rel in sorted(wanted):
        copy_changed(src / rel, dst / rel)
    if delete and dst.is_dir():
        for p in sorted(dst.rglob("*")):
            if p.is_file() and p.relative_to(dst) not in wanted and p.name not in skip:
                p.unlink()


def bring(src: Path, dst: Path) -> None:
    """src at dst: a link where the system allows one (Windows often doesn't), else a copy of what changed."""
    if dst.is_symlink() and Path(os.readlink(dst)) == src:
        return
    if dst.is_symlink():
        dst.unlink()
    if not dst.exists():
        try:
            dst.symlink_to(src, target_is_directory=src.is_dir())
        except OSError:
            pass
        if dst.exists():        # (Wine's Python reports a link it didn't make)
            return
    sync(src, dst, delete=True) if src.is_dir() else copy_changed(src, dst)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    for name in ("project", "sp-funcs", "mp-gen", "out"):
        ap.add_argument("--" + name, type=Path, required=True)
    ap.add_argument("--moves", type=Path, help="another disc's moves table (mp_move.py); its lift goes in --mp-gen")
    a = ap.parse_args()
    moves = mp_move.read_moves(a.moves) if a.moves else None
    project, out = a.project.resolve(), a.out.resolve()
    bro, work, tree = project / "bro", out / "work", out / "tree"
    tables = bro / "config" / "mp"
    work.mkdir(parents=True, exist_ok=True)
    (tree / "bro").mkdir(parents=True, exist_ok=True)

    wanted = work / "addrs_wanted.tsv"
    run("mp_addrs_wanted.py", tables / "datamap.tsv", bro / "src", wanted)
    run("mp_translate.py", "--src", bro / "src", "--config", bro / "config", "--matches", tables / "matches_sp.tsv",
        "--addrs", wanted, "--sp-funcs", a.sp_funcs.resolve(), "--extra", tables / "func_extra.tsv",
        "--addr-extra", tables / "addr_extra.tsv", "--out", work / "translated")

    for name in SHARED:
        (tree / name).parent.mkdir(parents=True, exist_ok=True)
        bring(project / name, tree / name)
    for p in sorted(bro.iterdir()):
        if p.name in ("src", "config") or is_backup(p):
            continue
        if p.name == "CMakeLists.txt":         # a real file: CMake takes paths from where it really lies
            copy_changed(p, tree / "bro" / p.name)
        else:
            bring(p, tree / "bro" / p.name)
    if moves:
        mp_move.move_tree(work / "translated" / "src", moves)
    sync(work / "translated" / "src", tree / "bro" / "src", delete=True)
    translated = ("stand_in_functions.tsv", "ngl_functions.tsv")
    sync(bro / "config", tree / "bro" / "config", delete=True, skip=translated)
    rows = work / "translated" / "config" / "stand_in_functions.tsv"
    run("mp_add_rows.py", bro / "config" / "mp_only_rows.tsv", rows)
    if moves:
        for name in translated:
            mp_move.move_table(work / "translated" / "config" / name, moves)
    sync(work / "translated" / "config", tree / "bro" / "config", delete=False)
    run("mp_gen.py", a.mp_gen.resolve(), tree / "bro" / "config" / "stand_in_functions.tsv", out / "gen")
    return 0


if __name__ == "__main__":
    sys.exit(main())
