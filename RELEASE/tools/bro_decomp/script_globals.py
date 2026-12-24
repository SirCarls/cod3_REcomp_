#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 script_globals.py [--check] FILE...: level script globals out of the game's memory.

Two kinds of fixed address the compiled level scripts read all the time, in the campaign's recompiled C:
- each level's state pointer (14 levels, one address each): set by the level's main, set to 0 by its shutdown, reached
  in no other way. It becomes bro_level_state[level], a C variable (bro/src/runtime/bro_script_globals.h);
- the "undefined" values the scripts compare with: each has one store, from a start-up initializer that runs before the
  game does (the list at 0x008975C0, in an order that sets every value before it is copied). A read becomes the value.
  The store stays. Values also handed on by address (0x922EBC, 0x922EA4, 0x922EC4-ECC) are left alone.

Stops if a file uses one of these addresses in a way it doesn't know. Running it again changes nothing."""
import re, sys

LEVEL_STATE = (0x921CBC, 0x921D04, 0x921D6C, 0x921DBC, 0x921E04, 0x921E54, 0x921EBC, 0x921F04, 0x921F4C, 0x921F94,
               0x921FDC, 0x922030, 0x922078, 0x9220D8)
CONSTANTS = {0x922EC0: "0xFEFEFEFEu", 0x922EB4: "0xFEFEFEFEu", 0x922EB0: "0xFEFEFEFEu", 0x922E88: "0xFEFEFEFEu",
             0x922EE8: "0xFEFEFEFEu", 0x922ED0: "((uint8_t)0)", 0x922EB8: None, 0x922EAC: None}   # None: 1.0f / 0.0f
WIDTH = {a: ("MEM32",) for a in (*LEVEL_STATE, *CONSTANTS)}
WIDTH.update({0x922ED0: ("MEM8",), 0x922EB8: ("MEM32", "MEMF"), 0x922EAC: ("MEM32", "MEMF")})
USE = re.compile(r"(MEM\w*)\(0x(?:00)?(92[12][0-9A-Fa-f]{3})u?\)(\s*[-+*/|&^]?=(?!=))?")
ANY = re.compile(r"0x(?:00)?(92[12][0-9A-Fa-f]{3})u?\b")
INCLUDE, AFTER = '#include "bro_script_globals.h"\n', '#include "recomp_funcs.h"\n'


def main():
    check = "--check" in sys.argv
    count = {"level state": 0, "constant": 0, "store kept": 0}
    stores = dict.fromkeys(WIDTH, 0)
    out = {}
    for path in (a for a in sys.argv[1:] if a != "--check"):
        text = open(path, errors="surrogateescape", newline="").read()

        def new(m):
            address, store = int(m[2], 16), m[3]
            if address not in WIDTH:
                return m[0]
            if m[1] not in WIDTH[address]:
                sys.exit(f"script_globals: {path}: {m[0]} isn't a width this knows")
            if store:
                stores[address] += 1
            if address in LEVEL_STATE:
                count["level state"] += 1
                return f"bro_level_state[{LEVEL_STATE.index(address)}]{store or ''}"
            if store:
                count["store kept"] += 1
                return m[0]
            count["constant"] += 1
            value = CONSTANTS[address]
            return value or ("BRO_SCRIPT_UNDEFINED_FLOAT" if m[1] == "MEMF" else "0x7F800000u")

        changed = USE.sub(new, text)
        for m in ANY.finditer(changed):
            address = int(m[1], 16)
            if address in WIDTH and not (address in CONSTANTS and USE.match(changed, changed.rfind("MEM", 0, m.start()))):
                sys.exit(f"script_globals: {path}: 0x{address:X} is used as a plain number")
        if changed != text:
            if changed.count(AFTER) != 1:
                sys.exit(f"script_globals: {path}: no place for the include")
            out[path] = changed if INCLUDE in changed else changed.replace(AFTER, AFTER + INCLUDE)
    wrong = [hex(a) for a in CONSTANTS if stores[a] != 1]
    if wrong:
        sys.exit(f"script_globals: not stored exactly once: {wrong}")
    if not check:
        for path, text in out.items():
            open(path, "w", errors="surrogateescape", newline="").write(text)
    print(f"script_globals: {count['level state']} level state uses, {count['constant']} constant reads, "
          f"{count['store kept']} stores kept, {len(out)} files {'would change' if check else 'changed'}")


main()
