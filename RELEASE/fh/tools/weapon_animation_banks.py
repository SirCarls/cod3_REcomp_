#!/usr/bin/env python3
"""Writes fh/src/fh_weapon_banks.h: for each weapon, the animation bank on the disc that holds the player's animations for it.

Usage: weapon_animation_banks.py COD.PAK MEMORY_FILE HEADER

The weapon data (which animations a weapon uses) is filled in while the game runs, so it is read from MEMORY_FILE, the game's
64 MB of memory saved during any level. Of the banks that hold the most of a weapon's animations, the smallest is taken: it
is loaded beside the level's own banks (fh_weapon_animations.c). Banks without a file name on record can't be asked for and
are left out, and so are banks too large for a place. Reads only, apart from HEADER.
"""
import mmap
import re
import struct
import sys

WEAPON_DATA, WEAPON_DATA_SIZE, WEAPONS = 0x3BE348, 0x550, 39
FIRST_ANIMATION, LAST_ANIMATION = 0x28, 0xC0                    # the animation codes' place in a weapon's data
NAMES = {0: "Bazooka", 1: "Panzershreck", 2: "BAR", 4: "DP", 7: "MP40", 8: "PPSH", 13: "G43", 14: "Mosin Nagant",
         15: "M1 Garand", 16: "Kar98", 17: "Nagant with scope", 18: "Springfield", 29: "T34's gun", 35: "Sherman's gun"}
PLACE_SIZE = 0x100000                                           # the game's room for a bank, unless a level gives another
BANK_START = b"\xa1\x42"
ANIMATION_NAME = re.compile(rb"[A-Z][A-Z0-9_]{5,60}")


def name_code(text):
    """The game's code for a name: FNV-1 of its capital letters."""
    code = 0x811C9DC5
    for letter in text.upper().encode():
        code = (code * 0x01000193 & 0xFFFFFFFF) ^ letter
    return code


class Bank:
    def __init__(self, name, content):
        self.name, self.size = name, len(content)
        self.animations = {name_code(text.decode()) for text in ANIMATION_NAME.findall(content)}


def banks_on_disc(data):
    level_names = {name_code("LVL_%d%d%s" % (country, level, letter)): "Lvl_%d%d%s" % (country, level, letter)
                   for country in (1, 2, 3) for level in range(1, 7) for letter in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"}
    files = struct.unpack_from("<I", data, 0x7C)[0]
    for index in range(files):
        size, place = struct.unpack_from("<II", data, 0x80 + 16 * index)
        if data[place:place + 2] == BANK_START and size < PLACE_SIZE:
            name = level_names.get(struct.unpack_from("<I", data, place + 0x14)[0])
            if name:
                yield Bank(name, data[place:place + size])


def best_bank(banks, wanted):
    held = {bank: len(wanted & bank.animations) for bank in banks}
    most = max(held.values())
    return min((bank for bank in banks if held[bank] == most), key=lambda bank: bank.size) if most else None


def main():
    pak_path, memory_path, header_path = sys.argv[1:]
    with open(memory_path, "rb") as stream:
        memory = stream.read()
    with open(pak_path, "rb") as pak:
        banks = list(banks_on_disc(mmap.mmap(pak.fileno(), 0, access=mmap.ACCESS_READ)))
    known = set().union(*(bank.animations for bank in banks))
    rows = []
    for weapon in range(WEAPONS):
        start = WEAPON_DATA + WEAPON_DATA_SIZE * weapon
        codes = struct.unpack_from("<%dI" % ((LAST_ANIMATION - FIRST_ANIMATION) // 4), memory, start + FIRST_ANIMATION)
        if codes[0] not in known:               # no weapon, or no bank that can be asked for
            continue
        wanted = set(codes) & known
        bank = best_bank([bank for bank in banks if codes[0] in bank.animations], wanted)
        rows.append('    {%2d, "%s.ads"},   /* %s: %d of its %d animations, %d KB */' % (
            weapon, bank.name, NAMES.get(weapon, "-"), len(wanted & bank.animations), len(wanted), bank.size // 1024))
    with open(header_path, "w") as header:
        header.write("/* Written by fh/tools/weapon_animation_banks.py from the disc: don't edit by hand.\n"
                     " * For each weapon, the animation bank that holds the player's animations for it. */\n"
                     "#ifndef FH_WEAPON_BANKS_H\n#define FH_WEAPON_BANKS_H\n\n"
                     "struct weapon_bank {\n    int weapon;\n    const char *file;\n};\n\n"
                     "static const struct weapon_bank WEAPON_BANKS[] = {\n%s\n};\n\n#endif\n" % "\n".join(rows))


main()
