#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 iface_direct.py [--check] FILE...: level script calls into the engine, made direct.

The engine hands each level a table of functions at 0x00922140 (the script interface). G_LoadLevelScriptModule
(0x0030B960) fills it with the same constants for every level, before any level code runs, and nothing else writes it.
So a level's "call [0x00922140 + slot]" always reaches one known function, and the recompiled C can call it by name
instead of reading its 32-bit address from the game's memory and looking it up.

The slots' values are read from the seven setup functions' own recompiled C, so every chunk file must be given. A slot
with no value, or more than one (0x814-0x850 are the level's own key readers), keeps its indirect call. The files are
rewritten in place; --check only counts. Running it again changes nothing."""
import re, sys

TABLE, TABLE_BYTES, POINTER = 0x922140, 0xD1C, "MEM32(0x95F49C)"     # 839 slots
SETUP = {"sub_" + a for a in ("0030ADB0", "003094A0", "00309030", "00302360", "003088B0", "00301DF0", "00303BB0")}
FILLER = 0xBFBFBFBF             # what 0x0030ADB0 puts in slot 0 first
DEFINITION = re.compile(r"void (sub_[0-9A-F]{8})(?:_lifted)?\(void\)\s*$")
STORE = re.compile(r"\s*MEM32\((e\w\w)(?: ?\+ ?(0x[0-9A-Fa-f]+|\d+))?\) = (.*?);")
ASSIGN = re.compile(r"\s*(e\w\w) = (.*?);")
NUMBER = re.compile(r"(0x[0-9A-Fa-f]+|\d+)u?")
CALL = re.compile(r"\{ uint32_t _icall_target = MEM32\((0x[0-9A-Fa-f]+)u?\); (PUSH32\(esp, 0x[0-9A-Fa-f]+u\);) "
                  r"RECOMP_ICALL_SAFE_AT(?:_CC)?\(_icall_target, _icall_esp, 0x[0-9A-Fa-f]+u\); \}")


def slot_values(texts):
    values, seen = {}, set()
    for text in texts:
        name = None
        for line in text.splitlines():
            m = DEFINITION.match(line)
            if m:
                name, holds_table, constant = m[1], set(), {}
                if name in SETUP:
                    seen.add(name)
                continue
            if name not in SETUP:
                continue
            m = STORE.match(line)
            if m and m[1] in holds_table:
                value = m[3].strip()
                number = NUMBER.fullmatch(value)
                value = int(number[1], 0) if number else constant.get(value)
                values.setdefault(int(m[2] or "0", 0), set()).add(value)
            m = ASSIGN.match(line)
            if m:
                holds_table.discard(m[1]); constant.pop(m[1], None)
                number = NUMBER.fullmatch(m[2].strip())
                if POINTER in m[2]:
                    holds_table.add(m[1])
                elif number:
                    constant[m[1]] = int(number[1], 0)
    if seen != SETUP:
        sys.exit(f"iface_direct: setup functions not found in the files given: {sorted(SETUP - seen)}")
    fixed = {}
    for slot, found in values.items():
        found = found - {FILLER}
        if len(found) == 1 and None not in found:
            fixed[slot] = found.pop()
    return fixed


def main():
    check = "--check" in sys.argv
    paths = [a for a in sys.argv[1:] if a != "--check"]
    texts = {p: open(p, errors="surrogateescape", newline="").read() for p in paths}
    defined = {int(m[1], 16) for t in texts.values() for m in re.finditer(r"^void sub_([0-9A-F]{8})(?:_lifted)?\(void\)\s*$", t, re.M)}
    fixed = slot_values(texts.values())
    count = {"direct": 0, "kept": 0}

    def direct(m):
        slot = int(m[1], 0) - TABLE
        if not 0 <= slot < TABLE_BYTES:
            return m[0]
        target = fixed.get(slot)
        if target is None or target not in defined:
            count["kept"] += 1
            return m[0]
        count["direct"] += 1
        return f"{{ {m[2]} sub_{target:08X}(); }}"

    changed = 0
    for path, text in texts.items():
        new = CALL.sub(direct, text)
        if new != text:
            changed += 1
            if not check:
                open(path, "w", errors="surrogateescape", newline="").write(new)
    print(f"iface_direct: {len(fixed)} slots with one function, {count['direct']} calls made direct, "
          f"{count['kept']} kept indirect, {changed} files {'would change' if check else 'changed'}")


main()
