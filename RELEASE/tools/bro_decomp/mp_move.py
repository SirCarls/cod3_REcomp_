#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_move.py: the multiplayer port's addresses for another disc's codmp_xboxf.xbe.

Every address the port names for multiplayer is the Collector's Edition's. The World disc has the same code with those
addresses in the same places. The European and the German disc share one other build of the same code, most of it 0x20
or 0x30 further on. A moves table (bro/config/mp/moves_*.tsv: start, end, shift, in hex; found by walking both
programs' instructions side by side) says where each part went.

  moves = read_moves(FILE);  move_tree(FOLDER, moves);  move_table(FILE, moves)
  mp_move.py --moves FILE --seeds IN OUT     the disassembly's seeds (seed_functions.json) for that disc

An address the table doesn't cover stops the build: a wrong address would only show in the game."""
import argparse
import bisect
import json
import re
import sys
from pathlib import Path

SUB = re.compile(r"\bsub_([0-9A-Fa-f]{8})")
HEX = re.compile(r"\b0x00([0-9A-Fa-f]{6})(?=u?\b)")
CODE = {".c", ".cpp", ".h", ".hpp", ".inc"}
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
# 0x00...... numbers below and above the program's own addresses, and these, are no addresses
PROGRAM = range(0x00011000, 0x00514000)
NUMBERS = {0x00400100}


class Moves:
    def __init__(self, rows):
        self.rows = sorted(rows)
        self.starts = [r[0] for r in self.rows]

    def __call__(self, address):
        """Where `address` is on the other disc; None when the table doesn't say."""
        i = bisect.bisect_right(self.starts, address) - 1
        if i < 0 or address > self.rows[i][1]:
            return None
        return address + self.rows[i][2]


def read_moves(path):
    rows = []
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        if line and not line.startswith(("#", "start")):
            start, end, shift = line.split("\t")[:3]
            rows.append((int(start, 16), int(end, 16), int(shift, 16)))
    return Moves(rows)


def move_text(text, moves, missing):
    """`text` with its addresses moved; one in the code (not in a comment) that can't be goes into `missing`."""
    def found(address, whole):
        to = moves(address)
        if to is None:
            unknown.add(whole)
        return to

    def sub(m):
        to = found(int(m.group(1), 16), m.group(0))
        return m.group(0) if to is None else f"sub_{to:08X}"

    def number(m):
        address = int(m.group(1), 16)
        if address not in PROGRAM or address in NUMBERS:
            return m.group(0)
        to = found(address, m.group(0))
        return m.group(0) if to is None else f"0x{to:08X}"

    unknown = set()
    HEX.sub(number, SUB.sub(sub, COMMENT.sub(" ", text)))
    missing |= unknown
    return HEX.sub(number, SUB.sub(sub, text))


def move_tree(folder, moves):
    missing = set()
    for path in sorted(Path(folder).rglob("*")):
        if path.is_file() and path.suffix in CODE:
            with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f:
                text = f.read()
            new = move_text(text, moves, missing)
            if new != text:
                with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
                    f.write(new)
    if missing:
        sys.exit("mp_move: the moves table doesn't cover " + ", ".join(sorted(missing)))


def move_table(path, moves):
    """A table whose first column is an address (stand_in_functions.tsv, ngl_functions.tsv)."""
    path, out = Path(path), []
    for line in path.read_text(encoding="utf-8").splitlines():
        cells = line.split("\t")
        if re.fullmatch(r"[0-9A-Fa-f]{8}", cells[0]):
            to = moves(int(cells[0], 16))
            if to is None:
                sys.exit(f"mp_move: the moves table doesn't cover {cells[0]} ({path.name})")
            cells[0] = f"{to:08X}"
        out.append("\t".join(cells))
    path.write_bytes(("\n".join(out) + "\n").encode())   # LF on both systems (write_text's newline= needs Python 3.10)


def move_seeds(source, dest, moves):
    out = []
    for entry in json.loads(Path(source).read_text(encoding="utf-8")):
        to = moves(int(entry["start"], 16))
        if to is None:
            sys.exit(f"mp_move: the moves table doesn't cover the seed {entry['start']}")
        out.append(json.dumps({**entry, "start": f"0x{to:08X}"}))
    Path(dest).write_bytes(("[\n" + ",\n".join(out) + "\n]\n").encode())


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--moves", required=True)
    ap.add_argument("--seeds", nargs=2, metavar=("IN", "OUT"), required=True)
    a = ap.parse_args()
    move_seeds(*a.seeds, read_moves(a.moves))


if __name__ == "__main__":
    main()
