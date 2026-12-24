#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 native_data.py --list native_data.tsv [--check] FILE...: the game's plain variables out of
the emulated memory, in the campaign's recompiled C.

native_data.tsv names the .data addresses (address, bytes) that the code only ever uses directly: MEM32(0x0090259C)
becomes BRO_DATA32(0x0090259C), the same value in the C array bro_native_data (bro/src/runtime/bro_native_data.h). The
emulated memory keeps the value from the disc and nothing reads it.

An address is on the list only when all of this holds:
- every use has one size, and nothing in bro/src names it;
- it is 64 bytes or more above the nearest address that is used as a pointer or with an index, or that the program's
  data holds;
- it is in no block the code fills or copies whole, and at no offset that a function given any such address uses, in
  that function or in what it calls, three calls deep;
- a build that compared every direct read with the direct stores before it saw no other store to it, nor to anything
  else in the same stretch, in all 14 campaign levels, each with a restart and a loaded checkpoint;
- at least three of those levels read it; or it is a level script's variable, which one level alone reads: one routine
  sets it or hands back its value, always by the same code, and every other use reads it directly, in the port's C and
  in the setup tool's alike. Its address goes nowhere, so the code itself shows there is no other use.
BRO_NATIVE_DATA_CHECK=<the list> makes a test run look for uses left over (bro_native_data.c).

Stops if a listed address is used with another size, as a plain number, or inside another variable. Running it again
changes nothing."""
import re, sys
from bisect import bisect_left

NATIVE = {"MEM8": "BRO_DATA8", "SMEM8": "BRO_SDATA8", "MEM16": "BRO_DATA16", "SMEM16": "BRO_SDATA16",
          "MEM32": "BRO_DATA32", "SMEM32": "BRO_SDATA32", "MEMF": "BRO_DATAF", "MEMD": "BRO_DATAD"}
BYTES = {"MEM8": 1, "SMEM8": 1, "MEM16": 2, "SMEM16": 2, "MEM32": 4, "SMEM32": 4, "MEMF": 4, "MEMD": 8,
         "SMEM64": 8, "MEM64": 8}
USE = re.compile(r"\b(S?MEM(?:8|16|32|64|F|D))\((0x[0-9A-Fa-f]{6,8})u?\)")
DONE = re.compile(r"\bBRO_S?DATA(?:8|16|32|F|D)\(0x[0-9A-Fa-f]+\)")
NUMBER = re.compile(r"\b0x([0-9A-Fa-f]{6,8})[uU]?\b")
COMMENT = re.compile(r"/\*.*?\*/", re.S)
INCLUDE, AFTER = '#include "bro_native_data.h"\n', '#include "recomp_funcs.h"\n'


def read_list(path):
    listed = {}
    for line in open(path, encoding="utf-8"):
        if line.strip() and not line.startswith("#"):
            address, size = line.split("\t")[:2]
            listed[int(address, 16)] = int(size)
    return listed


def main():
    words = sys.argv[1:]
    check = "--check" in words
    if check:
        words.remove("--check")
    if len(words) < 3 or words[0] != "--list":
        sys.exit(__doc__)
    listed, count, out = read_list(words[1]), 0, {}
    order = sorted(listed)
    for path in words[2:]:
        text = open(path, errors="surrogateescape", newline="").read()

        def new(m):
            nonlocal count
            address, size = int(m[2], 16), BYTES[m[1]]
            if address not in listed:
                i = bisect_left(order, address - 7)
                for other in order[i:i + 16]:
                    if other < address + size and address < other + listed[other]:
                        sys.exit(f"native_data: {path}: {m[0]} overlaps 0x{other:X}")
                return m[0]
            if size != listed[address] or m[1] not in NATIVE:
                sys.exit(f"native_data: {path}: {m[0]} isn't {listed[address]} bytes")
            count += 1
            return f"{NATIVE[m[1]]}({m[2]})"

        changed = USE.sub(new, text)
        for m in NUMBER.finditer(DONE.sub("", USE.sub("", COMMENT.sub("", changed)))):
            if int(m[1], 16) in listed:
                sys.exit(f"native_data: {path}: {m[0]} is used as a plain number")
        if re.search(r"&\s*BRO_S?DATA", changed):
            sys.exit(f"native_data: {path}: takes the address of a native variable")
        if changed != text:
            if changed.count(AFTER) != 1:
                sys.exit(f"native_data: {path}: no place for the include")
            out[path] = changed if INCLUDE in changed else changed.replace(AFTER, AFTER + INCLUDE)
    if not check:
        for path, text in out.items():
            open(path, "w", errors="surrogateescape", newline="").write(text)
    print(f"native_data: {count} uses of {len(listed)} variables, {len(out)} files {'would change' if check else 'changed'}")


main()
