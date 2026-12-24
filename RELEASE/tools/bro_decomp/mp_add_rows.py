#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_add_rows.py ROWS TABLE: adds the stand-in rows only the multiplayer program has (ROWS,
with its own addresses) to its translated TABLE, replacing a translated row of the same address. In place."""
import sys

rows = [l for l in open(sys.argv[1], encoding="utf-8").read().splitlines()[1:] if l and not l.startswith("#")]
table = open(sys.argv[2], encoding="utf-8").read().splitlines()
mine = {r.split("\t")[0].upper() for r in rows}
kept = [l for l in table if l.split("\t")[0].upper() not in mine]
open(sys.argv[2], "w", encoding="utf-8").write("\n".join(kept + rows) + "\n")
print(f"mp_add_rows: {len(rows)} rows added, {len(table) - len(kept)} translated rows replaced")
