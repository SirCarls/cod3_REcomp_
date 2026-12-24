#!/usr/bin/env python3
"""state_hash_compare.py A.log B.log - line two runs' cod3_debug_state_hash lines up by server frame (level.time).

[rexglue-native thread2 helper widescreen] 2026-12-07. A frame counts only when both runs logged it and the
player's origin and view angles (the p= words, raw float bits) are equal in both: two real-time runs are not
frame-locked and no fixed-step mode exists, so only frames in the same player state can be compared. On those
frames the drawn-bit hash (drawn=, n=) and the eye hash (eye=, m=) must be equal. Exit 0: every counted frame
equal; 1: a difference (the first ten listed); 2: no frame could be counted."""
import re, sys

LINE = re.compile(r"state hash: t=(-?\d+) drawn=([0-9a-f]{16}) n=(\d+) eye=([0-9a-f]{16}) m=(\d+) p=((?:[0-9a-f]{8} ?){6})")

def read(path):
    frames = {}
    with open(path, errors="replace") as f:
        for line in f:
            m = LINE.search(line)
            if m:
                t, drawn, n, eye, mm, p = m.groups()
                frames[int(t)] = ((drawn, int(n)), (eye, int(mm)), p.split())
    return frames

a, b = read(sys.argv[1]), read(sys.argv[2])
both = sorted(set(a) & set(b))
counted = [t for t in both if a[t][2] == b[t][2]]
diff = [t for t in counted if a[t][:2] != b[t][:2]]
print(f"frames: {len(a)} and {len(b)}; in both {len(both)}; same player place and view {len(counted)}; "
      f"different drawn or eye hashes {len(diff)}")
for t in diff[:10]:
    print(f"  t={t}: drawn {a[t][0]} vs {b[t][0]}; eye {a[t][1]} vs {b[t][1]}")
sys.exit(2 if not counted else (1 if diff else 0))
