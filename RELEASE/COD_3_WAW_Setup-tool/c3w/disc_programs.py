"""Which edition of a game's disc a program file comes from, and which editions hold the same code.
[portable-1221] 2026-12-22

A port's C is translated from the program on one disc, and it only runs with that program's files. The table
disc_programs.tsv names the program of every edition this project has read. Two things use it:

- before a build, the message about a disc the port doesn't build from names the edition (other_edition);
- after the translation, record() writes <program>_disc_program.inc beside the translated C: which program it was made
  from, the other editions with the same code, and the ones with other code. The game reads it (xplat/disc_program.h)
  and stops with a plain message when the program in its folder doesn't fit.

    python3 -m c3w.disc_programs record PROGRAM FOLDER FILE     the .inc for C that was translated by hand
    python3 -m c3w.disc_programs name FILE...                   which edition a file is from
"""
from __future__ import annotations

import sys
import threading
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path
from typing import List, Optional, Tuple

from .common import Log, SetupError, copy_tree, sha1_file
from .xiso import MAIN_PROGRAMS, XisoImage

TABLE = Path(__file__).resolve().with_name("disc_programs.tsv")
COLUMNS = ("program", "file", "code", "builds", "sha1", "edition")


@dataclass(frozen=True)
class Edition:
    program: str      # "cod3", "bromp", ...
    file: str         # "default.xex"
    code: str         # the same letter: the same code
    builds: bool      # the setup tool builds the port from it
    sha1: str
    name: str         # "Call of Duty 3 (Germany)"

    def same_code_as(self, other: "Edition") -> bool:
        return (self.program, self.code) == (other.program, other.code)


@lru_cache(maxsize=None)
def editions() -> Tuple[Edition, ...]:
    found: List[Edition] = []
    for number, line in enumerate(TABLE.read_text(encoding="utf-8").splitlines(), 1):
        cells = line.split("\t")
        if not line.strip() or line.startswith("#") or tuple(cells) == COLUMNS:
            continue
        if len(cells) != len(COLUMNS) or len(cells[4]) != 40 or cells[3] not in ("yes", "no"):
            raise SetupError(f"{TABLE.name}, line {number}: not '{' '.join(COLUMNS)}'")
        found.append(Edition(cells[0], cells[1], cells[2], cells[3] == "yes", cells[4], cells[5]))
    return tuple(found)


def editions_of(program: str) -> Tuple[Edition, ...]:
    return tuple(e for e in editions() if e.program == program)


def edition_by_sha1(sha1: str, program: Optional[str] = None) -> Optional[Edition]:
    """The edition whose program has this SHA-1; with `program`, only among that program's."""
    wanted = (sha1 or "").lower()
    return next((e for e in editions() if e.sha1 == wanted and program in (None, e.program)), None)


def other_edition(program: str, file: str, sha1: str) -> str:
    """Why a disc isn't one the port `program` builds from, in plain words: what it is, and what builds."""
    known = editions_of(program)
    found = edition_by_sha1(sha1)
    if found is None:
        what = f"Its {file} isn't from an edition this tool knows, or it was changed or damaged."
    elif found.program == program:
        what = f"This is {found.name}. It holds another version of the program, which this port isn't made for."
    else:
        what = f"This is {found.name}, another game."
    builds = [e.name for e in known if e.builds]
    return f"{what} The port builds from: {'; '.join(builds)}. ({file} SHA-1: {sha1})"


# ---------------------------------------------------------------------------
# The disc's files in the game folder
# ---------------------------------------------------------------------------
def holds_another_disc(folder: Path, main_program: str, sha1: str) -> bool:
    """Whether the files in `folder` can't be taken for this disc's: its main program is another one, or isn't there
    though other files are. The discs of one game share many names and sizes, so sizes can't tell."""
    folder = Path(folder)
    program = folder / main_program
    if program.is_file():
        return sha1_file(program) != sha1
    return folder.is_dir() and any(p.is_file() for p in folder.rglob("*"))


def take_files(source: Path, folder: Path, log: Log, cancel: threading.Event, label: str, again: bool) -> None:
    """The files of a disc image or a copied disc into `folder`. A file there at the same size is kept, so a copy
    that was cut off goes on. `again`: the folder holds another disc's files, so every file is written, the main
    program last: until all the others are there, the folder still says it isn't this disc's."""
    def main_program(path) -> bool:
        return Path(path).as_posix().lower() in MAIN_PROGRAMS

    parts = [lambda p: not main_program(p), main_program] if again else [lambda p: True]
    if Path(source).is_dir():
        for part in parts:
            copy_tree(source, folder, log, cancel, label, hardlink=True, skip=lambda p, part=part: not part(p),
                      overwrite=again)
        return
    with XisoImage(source) as image:
        for part in parts:
            image.extract(folder, log, cancel, only=part, overwrite=again)


# ---------------------------------------------------------------------------
# What the game reads
# ---------------------------------------------------------------------------
def include_name(program: str) -> str:
    return f"{program}_disc_program.inc"


def _c_text(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def include_text(program: str, file: str, sha1: str) -> str:
    """The C for xplat/disc_program.h: the edition the code was made from first, then the program's other editions."""
    made_from = edition_by_sha1(sha1, program)
    rows = [(sha1, made_from.name if made_from else f"a disc this tool doesn't know (SHA-1 {sha1})", 1)]
    for other in editions_of(program):
        if other.sha1 != sha1:
            rows.append((other.sha1, other.name, int(made_from is not None and other.same_code_as(made_from))))
    lines = [f"/* Written by the setup tool (c3w/disc_programs.py): the disc's {file} that this code was translated from,",
             "   then the game's other editions; 1: the same code, so its file fits too. Read by xplat/disc_program.h. */",
             "static const xplat_disc_edition xplat_this_disc_editions[] = {"]
    lines += [f"    {{{_c_text(s)}, {_c_text(name)}, {fits}}}," for s, name, fits in rows]
    lines += ["};",
              "static const xplat_disc_program xplat_this_disc_program = {",
              f"    {_c_text(file)}, xplat_this_disc_editions,",
              "    sizeof xplat_this_disc_editions / sizeof xplat_this_disc_editions[0]};"]
    return "\n".join(lines) + "\n"


def record(program: str, folder: Path, program_file: Path) -> Path:
    """Writes the .inc for the C in `folder`, translated from `program_file`. A file that would stay the same is left
    alone, so nothing is compiled again for it."""
    text = include_text(program, Path(program_file).name, sha1_file(Path(program_file))).encode("utf-8")
    path = Path(folder) / include_name(program)
    if not path.is_file() or path.read_bytes() != text:
        path.write_bytes(text)
    return path


def main(arguments: List[str]) -> int:
    if len(arguments) == 4 and arguments[0] == "record":
        print(record(arguments[1], Path(arguments[2]), Path(arguments[3])))
        return 0
    if len(arguments) > 1 and arguments[0] == "name":
        for file in arguments[1:]:
            sha1 = sha1_file(Path(file))
            found = edition_by_sha1(sha1)
            print(f"{file}: {found.name if found else 'not in the table'} (SHA-1 {sha1})")
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
