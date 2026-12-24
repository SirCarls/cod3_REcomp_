"""CoD3 Localized String Table compiler (STRT binary section + portable .loc / .csv)."""
from __future__ import annotations

import csv
import io
import json
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from ..archive_bridge import cod3_name_hash
from .cfgs import DEFAULT_SHIFT, _pack_reloc_chains, _read_cstr, _resolve_ref


STRT_MAGIC = b"STRT"
STRT_VERSION = 1.0


class StrtError(ValueError):
    """Raised on malformed STRT string table input."""


@dataclass
class StringTable:
    """Key -> text string map with optional multi-language support."""

    name: str = "mod_strings"
    language: str = "en"
    entries: Dict[str, str] = field(default_factory=dict)


def build_strt(table: StringTable) -> bytes:
    """Build a big-endian STRT binary string table with FUN_820e7938 relocation chain."""
    keys = sorted(table.entries.keys())
    cap = 1
    while cap < max(8, len(keys) * 2):
        cap <<= 1

    # Header 0x20 bytes:
    # +0x00 'STRT', +0x04 f32 version, +0x08 u32 count, +0x0C u32 capacity,
    # +0x10 ref->bucket_table, +0x14 ref->values_table, +0x18 u32 reloc_offset, +0x1C u32 hash_seed
    buf = bytearray(0x20)
    buf[0:4] = STRT_MAGIC
    struct.pack_into(">fII", buf, 4, STRT_VERSION, len(keys), cap)
    struct.pack_into(">I", buf, 0x1C, cod3_name_hash(table.language))

    links: List[Tuple[int, int]] = []
    bucket_off = len(buf)
    links.append((0x10, bucket_off))
    # Each bucket slot: u32 hash, u32 value_index (0xFFFFFFFF empty)
    buf.extend(b"\xFF" * (cap * 8))

    values_off = len(buf)
    if keys:
        links.append((0x14, values_off))
    # Each entry: ref->key, ref->value
    buf.extend(b"\x00" * (len(keys) * 8))

    str_base = len(buf)
    pending: List[Tuple[int, str]] = []
    occupied = [False] * cap

    for idx, k in enumerate(keys):
        v = table.entries[k]
        rec_off = values_off + idx * 8
        pending.append((rec_off, k))
        pending.append((rec_off + 4, v))

        kh = cod3_name_hash(k)
        slot = kh % cap
        while occupied[slot]:
            slot = (slot + 1) % cap
        occupied[slot] = True
        struct.pack_into(">II", buf, bucket_off + slot * 8, kh, idx)

    str_offs: Dict[str, int] = {}
    for _, text in pending:
        if text not in str_offs:
            str_offs[text] = len(buf)
            buf.extend(text.encode("utf-8", errors="replace") + b"\x00")
    for field_off, text in pending:
        links.append((field_off, str_offs[text]))

    _pack_reloc_chains(buf, links, shift=DEFAULT_SHIFT)
    return bytes(buf)


def parse_strt(data: bytes, name: str = "strings", language: str = "en") -> StringTable:
    """Parse a modtools-compiled STRT table back into key -> localized text."""
    if len(data) < 0x20 or data[:4] != STRT_MAGIC:
        raise StrtError("not a STRT binary table")
    count, cap, _, _, reloc_off = struct.unpack_from(">5I", data, 8)
    values_off = _resolve_ref(data, 0x14, DEFAULT_SHIFT)
    entries: Dict[str, str] = {}
    if values_off is not None and count > 0:
        for i in range(count):
            rec_off = values_off + i * 8
            k_off = _resolve_ref(data, rec_off, DEFAULT_SHIFT)
            v_off = _resolve_ref(data, rec_off + 4, DEFAULT_SHIFT)
            if k_off is None:
                continue
            k = _read_cstr(data, k_off)
            v = data[v_off:data.find(b"\x00", v_off)].decode("utf-8", errors="replace") if v_off is not None else ""
            entries[k] = v
    return StringTable(name=name, language=language, entries=entries)


def load_csv_strings(path: Path, language: str = "en") -> Dict[str, Dict[str, str]]:
    """Read `key,en,fr,de,...` CSV into per-language dictionaries."""
    per_lang: Dict[str, Dict[str, str]] = {}
    with path.open("r", encoding="utf-8", newline="") as fh:
        reader = csv.DictReader(fh)
        if not reader.fieldnames or "key" not in reader.fieldnames:
            raise StrtError(f"{path}: CSV must have a 'key' header column")
        langs = [c for c in reader.fieldnames if c != "key"] if language == "all" else [language]
        for lang in langs:
            per_lang[lang] = {}
        for row in reader:
            k = (row.get("key") or "").strip()
            if not k:
                continue
            for lang in langs:
                val = row.get(lang)
                if val is None or val == "":
                    val = row.get("en", "")
                per_lang[lang][k] = val or ""
    return per_lang


def write_loc_json(path: Path, per_lang: Dict[str, Dict[str, str]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(per_lang, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
