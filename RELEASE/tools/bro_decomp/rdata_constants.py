#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 rdata_constants.py --xbe default.xbe [--keep 0xADDRESS]... [--check] FILE...: reads of the
game's read-only data become the values themselves in the recompiled C.

MEMF(0x83EB20) is 1.0f in every copy of this game: it lies in the program's .rdata section, which the console maps
read-only, so the game itself can't change it. The value comes from the player's own xbe, as a hexadecimal float
(exact) or an integer. Left alone: the import table at the section's start (the loader fills it in), an address the C
stores to, a float that is a NaN or an infinity, everything read through a pointer or as a vector, and --keep's
addresses, which are those our own code changes at run time (a setting). Running it again changes nothing."""
import argparse, math, re, struct, sys

SIZES = {"MEM8": ("<B", "((uint8_t)0x{:02X}u)"), "MEM16": ("<H", "((uint16_t)0x{:04X}u)"), "MEM32": ("<I", "0x{:08X}u"),
         "SMEM8": ("<b", "((int8_t){})"), "SMEM16": ("<h", "((int16_t){})"), "MEMF": ("<f", "f"), "MEMD": ("<d", "")}
USE = re.compile(r"(&\s*)?\b(" + "|".join(SIZES) + r")\((0x[0-9A-Fa-f]{5,8})u?\)(\s*(?:<<|>>|[-+*/|&^%])?=(?!=)|\s*(?:\+\+|--))?")
RETAIL, DEBUG = 0x5B6D40B6, 0xEFB1F152


def rdata(xbe):
    """The read-only data section after its import table: its first address and its bytes."""
    data = open(xbe, "rb").read()
    if data[:4] != b"XBEH":
        sys.exit(f"rdata_constants: {xbe} isn't an xbe")
    base, = struct.unpack_from("<I", data, 0x104)
    count, headers = struct.unpack_from("<II", data, 0x11C)
    thunk, = struct.unpack_from("<I", data, 0x158)
    for i in range(count):
        flags, address, _, raw, size, name = struct.unpack_from("<6I", data, headers - base + i * 56)
        if data[name - base:name - base + 7] != b".rdata\0":
            continue
        if flags & 1:
            sys.exit("rdata_constants: .rdata is writable")
        block, start = data[raw:raw + size], [t for t in (thunk ^ RETAIL, thunk ^ DEBUG) if address <= t < address + size]
        if len(start) != 1:
            sys.exit("rdata_constants: the import table isn't in .rdata")
        end = start[0] - address
        while struct.unpack_from("<I", block, end)[0]:
            end += 4
        if start[0] != address:
            sys.exit("rdata_constants: the import table isn't at the start of .rdata")
        return address + end + 4, block[end + 4:]
    sys.exit("rdata_constants: no .rdata section")


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--xbe", required=True)
    args.add_argument("--keep", action="append", default=[], type=lambda a: int(a, 16))
    args.add_argument("--check", action="store_true")
    args.add_argument("files", nargs="+")
    args = args.parse_args()
    first, block = rdata(args.xbe)
    texts = {path: open(path, errors="surrogateescape", newline="").read() for path in args.files}
    size = lambda kind: struct.calcsize(SIZES[kind][0])
    written = set(args.keep)
    for text in texts.values():
        for m in USE.finditer(text):
            if (m[1] or m[4]) and first <= int(m[3], 16) < first + len(block):
                written.update(range(int(m[3], 16), int(m[3], 16) + size(m[2])))
    written.update(a + i for a in args.keep for i in range(4))
    count = {"made": 0, "left": 0}

    def new(m):
        kind, address = m[2], int(m[3], 16)
        if not first <= address <= first + len(block) - size(kind):
            return m[0]
        if m[1] or m[4] or written.intersection(range(address, address + size(kind))):
            count["left"] += 1
            return m[0]
        value, = struct.unpack_from(SIZES[kind][0], block, address - first)
        if isinstance(value, float):
            if not math.isfinite(value):
                count["left"] += 1
                return m[0]
            text = value.hex() + SIZES[kind][1]
            text = f"({text})" if math.copysign(1.0, value) < 0 else text
        else:
            text = SIZES[kind][1].format(value)
        count["made"] += 1
        return text

    changed = 0
    for path, text in texts.items():
        out = USE.sub(new, text)
        if out != text:
            changed += 1
            if not args.check:
                open(path, "w", errors="surrogateescape", newline="").write(out)
    print(f"rdata_constants: {count['made']} reads made values, {count['left']} left, {changed} files "
          f"{'would change' if args.check else 'changed'}")


main()
