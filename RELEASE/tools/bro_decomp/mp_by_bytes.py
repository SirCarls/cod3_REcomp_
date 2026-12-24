#!/usr/bin/env python3
"""[bro1-native1] 2026-12-15 mp_by_bytes.py SP_XBE MP_XBE ADDR[:LEN]...: where constant data (float tables, a gamma
ramp) sits in the multiplayer program: the LEN bytes (default 16) at the SP address are searched for in the MP
image's initialized sections. Prints every MP address that holds them (unique = found)."""
import struct, sys


def image(path):
    d = open(path, "rb").read()
    base, = struct.unpack_from("<I", d, 0x104)
    n, sh = struct.unpack_from("<II", d, 0x11C)
    return d, [struct.unpack_from("<IIIII", d, sh - base + i * 56) for i in range(n)]


def read(img, va, n):
    d, secs = img
    for _, v, vs, r, rs in secs:
        if v <= va < v + rs:
            return d[r + va - v:r + va - v + n]
    return None


sp, mp = image(sys.argv[1]), image(sys.argv[2])
for arg in sys.argv[3:]:
    a, _, n = arg.partition(":")
    va, n = int(a, 16), int(n or "16")
    want = read(sp, va, n)
    hits = []
    for _, v, vs, r, rs in mp[1]:
        blob = mp[0][r:r + rs]
        i = blob.find(want)
        while i >= 0 and len(hits) < 6:
            hits.append(v + i)
            i = blob.find(want, i + 1)
    print("%08X" % va, want.hex() if want else None, [("%08X" % h) for h in hits])
