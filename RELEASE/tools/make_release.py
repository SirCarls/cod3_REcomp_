#!/usr/bin/env python3
"""Makes RELEASE/: everything a new user needs to start, and nothing else.

    python3 tools/make_release.py

RELEASE/ (next to tools/) gets the files git would publish: the setup tool
with the recomp template and the SDK patches, the Rust engine's source, the
docs, the tools, the licence and the start scripts, plus START-HERE.txt.
It never contains game files or anything extracted from a game: the same
check as tools/check_repo.py runs over the copy, and the script fails if it
finds game data, an oversized file or a personal path.

Not copied: dev/, input/, output/, work/, config/ (your own builds, discs, logs, settings),
build output (engine/target, __pycache__), the recomp's generated C++, and
RELEASE/ itself. Run it again after every change; it starts the folder over.
"""
from __future__ import annotations

import fnmatch
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RELEASE = ROOT / "RELEASE"
sys.path.insert(0, str(ROOT / "tools"))
import check_repo  # noqa: E402

# Never copied, at any depth (besides what .gitignore keeps out of git).
# [win-builds] 2026-11-24 input/ and data/ are the user's discs and the setup tool's data only at the top;
# deeper down they are source (bro/src/input/, COD_3_WAW_Setup-tool/data/input/gamecontrollerdb.txt), which
# the any-depth rule left out of every release. They are skipped at the top only (TOP_ONLY_DIRS); the other
# game-data folders (assets/, build/, logs/, ...) stay skipped at any depth.
TOP_ONLY_DIRS = {"input", "data"}
SKIP_DIRS = {".git", "target", "__pycache__", "RELEASE", "Claude outputs", ".vscode", ".idea"} | \
    (check_repo.FORBIDDEN_DIRS - TOP_ONLY_DIRS)
SKIP_FILES = {"*.pyc", "*.swp", ".DS_Store", "Thumbs.db", "desktop.ini", "*.AppImage", "*.iso", "*.zip",
              "*.rar"}
# Made by the setup tool on each machine.
SKIP_PATHS = ["config/*",   # the setup tool's own settings (not recomp/config/, which is source)
              "COD_3_WAW_Setup-tool/recomp/generated/*", "COD_3_WAW_Setup-tool/recomp/assets/*",
              "COD_3_WAW_Setup-tool/recomp/out/*", "engine/bin/*",
              # [glyph-align-1221] 2026-12-22 glyphkit/ ships its library, its tests and the tool that draws the preview
              # sheets. Not shipped: the sheets that tool makes (25 MB), the run scripts and the CoD3 copy they patch
              # (test tools of the PC they were written on), and the working notes.
              "glyphkit/sheets/*", "glyphkit/run/*", "glyphkit/cod3/*", "glyphkit/HANDOFF*.md",
              "glyphkit/ART-BRIEF.md",
              # [cod3-release] 2026-12-22 pages for work on this project only: how to ask its own consoles, and the
              # classes of the setup tool and the developer tools; the plan for swapping levels without a break, and
              # the audit of the clocks
              "docs/ORACLES.md", "docs/CLASSES-TOOLS.md", "docs/SEAMLESS-SWAP.md", "docs/CLOCK_EFFECTS_AUDIT.md"]
KEEP_PATHS = ["COD_3_WAW_Setup-tool/recomp/generated/rexglue.cmake"]
# [acct2-main] 2026-11-27 What a release holds at its top (the release protocol, AGENTS.md "Releases"). Anything else at
# the top of the project folder stays out: agent settings (.claude/, .gemini/, .mcp.json), notes (HANDOFF.md), players'
# logs, test results, local scripts. Outside a git checkout every file was a candidate, and those would have shipped.
# A new top folder of source goes here, and tools/check_release.py names top folders that aren't listed.
RELEASE_TOP_DIRS = {"COD_3_WAW_Setup-tool", "engine", "tools", "docs", "bro", "fh", "ngl_vk", "inputkit", "xplat",
                    "glyphkit"}
# AGENTS.md and CLAUDE.md are the agents' working rules for this folder (the board, the work drive, the owner's
# notes); they stay here and are not published (owner 2026-11-27 11:13).
RELEASE_TOP_FILES = {".gitattributes", ".gitignore", "LICENSE", "README.md", "setup.bat", "setup.sh"}
# Built programs are made on the player's machine, never shipped (a stray one sat in tools/ since 10-06).
PROGRAM_MAGIC = (b"\x7fELF", b"MZ", b"\xcf\xfa\xed\xfe")


def _is_program(path: Path) -> bool:
    try:
        with open(path, "rb") as f:
            head = f.read(4)
    except OSError:
        return False
    return head.startswith(PROGRAM_MAGIC) and path.suffix.lower() not in (".png", ".ico", ".bmp")

START_HERE = """Call of Duty 3 (Xbox 360) for PC, with World at War content
==============================================================

This folder is the whole project, without any game files. You bring your
own game:

  - your Call of Duty 3 disc image (Xbox 360, .iso), required;
  - your Call of Duty: World at War installation, optional.

Start:

  Windows:  double-click setup.bat
  Linux:    sh setup.sh

The setup tool (COD3-setup-tool) asks for your disc image and an output
folder. Before it downloads or installs anything, it lists each item, where
it comes from and the folder it goes into, and waits for your approval.
Then it extracts the game data from your disc and builds the playable game
in the output folder. It takes 30 to 120 minutes the first time.

Everything it makes stays in this folder: input/ (your discs), output/
(the game, saves, logs), work/ (build files; work/tools keeps the
downloaded tools) and config/ (its settings). Only Linux system packages go
where their own installer puts them; on Windows nothing is installed.
"Where things go" in the setup tool lists every folder.

Read README.md for the details, docs/ for how everything works, and
LICENSE for the terms. Nothing in this folder comes from a game disc.
"""


def _not_ignored(paths: list[Path]) -> list[Path]:
    """[acct2-main] 2026-11-27 Outside a git checkout: leave out what .gitignore keeps out of git (when git is
    installed; without git, every file is kept and the checks after the copy still run)."""
    import tempfile
    rels = [p.relative_to(ROOT).as_posix() for p in paths]
    try:
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["git", "init", "-q", tmp], check=True, capture_output=True)
            out = subprocess.run(["git", "--git-dir", str(Path(tmp) / ".git"), "--work-tree", str(ROOT),
                                  "check-ignore", "--no-index", "--stdin"], input="\n".join(rels),
                                 capture_output=True, text=True, cwd=ROOT).stdout
    except (OSError, subprocess.CalledProcessError):
        return paths
    ignored = set(out.splitlines())
    return [p for p, r in zip(paths, rels) if r not in ignored]


def files_to_copy() -> list[Path]:
    try:
        out = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, capture_output=True, check=True).stdout
        tracked = [ROOT / p for p in out.decode("utf-8", "replace").split("\0") if p]
    except (OSError, subprocess.CalledProcessError):
        # [acct2-main] 2026-11-27 Only the release's own folders are walked (not the builds, discs and work files).
        tracked = [ROOT / f for f in RELEASE_TOP_FILES if (ROOT / f).is_file()]
        tracked += [p for d in sorted(RELEASE_TOP_DIRS) if (ROOT / d).is_dir() for p in (ROOT / d).rglob("*")
                    if p.is_file()]
        tracked = _not_ignored(tracked)
    picked = []
    for path in tracked:
        if not path.is_file():
            continue
        rel = path.relative_to(ROOT)
        posix = rel.as_posix()
        if (len(rel.parts) == 1 and rel.name not in RELEASE_TOP_FILES) or \
                (len(rel.parts) > 1 and rel.parts[0] not in RELEASE_TOP_DIRS):
            continue  # [acct2-main] not release content (RELEASE_TOP_DIRS, RELEASE_TOP_FILES)
        if _is_program(path):
            print(f"left out (a built program): {posix}")
            continue
        if set(rel.parts[:-1]) & SKIP_DIRS or rel.parts[0] in SKIP_DIRS or rel.parts[0] in TOP_ONLY_DIRS:
            continue
        if any(fnmatch.fnmatch(rel.name, pat) for pat in SKIP_FILES):
            continue
        if any(fnmatch.fnmatch(posix, pat) for pat in SKIP_PATHS) and posix not in KEEP_PATHS:
            continue
        picked.append(path)
    return sorted(picked)


def main() -> int:
    files = files_to_copy()
    if RELEASE.exists():
        shutil.rmtree(RELEASE)
    for src in files:
        dst = RELEASE / src.relative_to(ROOT)
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
    (RELEASE / "START-HERE.txt").write_text(START_HERE, encoding="utf-8")
    copied = [p for p in RELEASE.rglob("*") if p.is_file()]
    problems = check_repo.check_files(RELEASE, copied)
    if problems:
        print("RELEASE/ would contain things that must not be published:")
        for p in problems:
            print("  " + p)
        return 1
    # [acct2-main] 2026-11-27 The release protocol (AGENTS.md "Releases"): everything the copy names for the Windows
    # and the Linux build is in it, made by the build or fetched by the setup tool.
    import check_release
    report = check_release.check(check_release.folder_tree(RELEASE), check_release.Tree(ROOT, files))
    for line in report.warnings:
        print("warning: " + line)
    if report.errors:
        print("RELEASE/ is missing what the Windows or the Linux build needs (tools/check_release.py):")
        for line in report.errors:
            print("  " + line)
        return 1
    size = sum(p.stat().st_size for p in copied)
    print(f"RELEASE/: {len(copied)} files, {size / (1024 * 1024):.1f} MB, no game data or personal paths.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
