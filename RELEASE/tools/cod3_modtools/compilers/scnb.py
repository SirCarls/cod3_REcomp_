"""CoD3 Scene (.scnb) KV-ref parser/builder, `.ents` override generator, & `mp/dlmaps.txt` / STFS header compiler.

Format details verified from dev/agents/acct2-decomp/wip/scene_kv.py,
COD_3_WAW_Setup-tool/c3w/addons.py, and dev/waw-decomp/cod3/mp/decomp/82390000.c:
- Scene key/value records use big-endian (name_hash(key), ref) pairs where
  `ref = (type_tag << 24) | (signed_21bit_offset & 0x1FFFFF)` relative to `(ref_field_offset + 4)`.
- Type 1 references point to NUL-terminated latin-1 strings.
- CoD3 multiplayer maps read 7 tab-separated fields per row from `mp\\dlmaps.txt`.
"""
from __future__ import annotations

import json
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

from ..archive_bridge import cod3_name_hash


SCNB_COMMON_KEYS = (
    "origin", "angles", "classname", "targetname", "target", "model",
    "script_noteworthy", "script_label", "script_gameobjectname",
    "radius", "height", "spawnflags", "gametypes", "auto_thread",
    "script_team", "team", "script_flag", "script_parameters",
    "script_vehicle", "vehicletype", "_color", "light", "lightcolor",
    "speed", "delay", "wait", "count", "dmg", "message", "hintstring",
    "angle", "yaw", "pitch", "roll", "scale", "fx", "soundalias",
    "triggertype", "label",
)

SCNB_HASH_TO_KEY: Dict[int, str] = {cod3_name_hash(k): k for k in SCNB_COMMON_KEYS}


@dataclass
class SceneEntity:
    """One entity record compiled into .scnb / .ents."""

    classname: str
    origin: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    angles: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    kv: Dict[str, str] = field(default_factory=dict)

    def all_pairs(self) -> List[Tuple[str, str]]:
        pairs: List[Tuple[str, str]] = [
            ("classname", self.classname),
            ("origin", f"{self.origin[0]:.3f} {self.origin[1]:.3f} {self.origin[2]:.3f}"),
            ("angles", f"{self.angles[0]:.3f} {self.angles[1]:.3f} {self.angles[2]:.3f}"),
        ]
        for k in sorted(self.kv.keys()):
            if k in ("classname", "origin", "angles"):
                continue
            v = str(self.kv[k])
            if v != "":
                pairs.append((k, v))
        return pairs


def _encode_scnb_ref(type_tag: int, target_off: int, ref_field_off: int) -> int:
    rel = target_off - (ref_field_off + 4)
    if not -(1 << 20) <= rel < (1 << 20):
        raise ValueError(f"scnb ref delta out of signed 21-bit range: {rel}")
    return ((type_tag & 0x7F) << 24) | (rel & 0x1FFFFF)


def _decode_scnb_ref(word: int, ref_field_off: int) -> Tuple[int, int]:
    off = word & 0x1FFFFF
    if off & 0x100000:
        off -= 0x200000
    return word >> 24, ref_field_off + 4 + off


def build_scnb(entities: List[SceneEntity]) -> bytes:
    """Build a big-endian CoD3 `.scnb` entity & KV-ref scene block.

    Layout:
    - +0x00: magic b'SCNB', u32 version=1, u32 entity_count, u32 table_off
    - entity_table: entity_count * (u32 kv_offset, u32 kv_count)
    - aligned KV pair runs: for each entity, N * (u32 name_hash(key), u32 type1_ref->string)
    - shared NUL-terminated latin-1 string pool
    """
    header_size = 0x10
    ent_table_off = header_size
    buf = bytearray(ent_table_off + len(entities) * 8)
    buf[0:4] = b"SCNB"
    struct.pack_into(">III", buf, 4, 1, len(entities), ent_table_off)

    pending_refs: List[Tuple[int, str]] = []
    for idx, ent in enumerate(entities):
        pairs = ent.all_pairs()
        while len(buf) % 4:
            buf.append(0)
        kv_off = len(buf)
        struct.pack_into(">II", buf, ent_table_off + idx * 8, kv_off, len(pairs))
        for k, v in pairs:
            rec_off = len(buf)
            buf.extend(struct.pack(">II", cod3_name_hash(k), 0))
            pending_refs.append((rec_off + 4, v))
        # Null terminator word separates consecutive entity runs for scanner clarity
        buf.extend(b"\x00\x00\x00\x00")

    str_offs: Dict[str, int] = {}
    for _, val in pending_refs:
        if val not in str_offs:
            str_offs[val] = len(buf)
            buf.extend(val.encode("latin-1", errors="replace") + b"\x00")

    for ref_off, val in pending_refs:
        word = _encode_scnb_ref(1, str_offs[val], ref_off)
        struct.pack_into(">I", buf, ref_off, word)

    while len(buf) % 4:
        buf.append(0)
    return bytes(buf)


def parse_scnb_records(data: bytes) -> List[List[Tuple[str, str]]]:
    """Scan any big-endian CoD3 `.scnb` (retail or mod-built) for decoded entity KV runs."""
    runs: List[List[Tuple[str, str]]] = []
    cur: List[Tuple[str, str]] = []
    last_pos = -999
    for pos in range(0, len(data) - 7, 4):
        k_hash, ref_word = struct.unpack_from(">II", data, pos)
        t_tag, tgt = _decode_scnb_ref(ref_word, pos + 4)
        val: Optional[str] = None
        if 1 <= t_tag <= 0x7F and 0 <= tgt < len(data):
            if t_tag == 1:
                end = data.find(b"\x00", tgt, tgt + 256)
                if end > tgt:
                    raw_s = data[tgt:end]
                    if all(0x20 <= b <= 0x7E for b in raw_s):
                        val = raw_s.decode("latin-1")
            else:
                val = f"t{t_tag:x}@{tgt:x}"
        k_name = SCNB_HASH_TO_KEY.get(k_hash)
        if val is not None and (k_name or t_tag == 1):
            if t_tag != 1 and not k_name:
                continue
            if cur and pos - last_pos > 8:
                runs.append(cur)
                cur = []
            cur.append((k_name or f"#{k_hash:08x}", val))
            last_pos = pos
    if cur:
        runs.append(cur)
    return [r for r in runs if any(not k.startswith("#") for k, _ in r)]


def build_ents_override(map_id: str, entities: List[SceneEntity]) -> str:
    """Emit a CoD3 `.ents` JSON override document compatible with runtime entity replacement."""
    return json.dumps(
        {
            "format": "cod3_ents_v1",
            "map": map_id,
            "entities": [
                {
                    "classname": e.classname,
                    "origin": list(e.origin),
                    "angles": list(e.angles),
                    "kv": e.kv,
                }
                for e in entities
            ],
        },
        indent=2,
    ) + "\n"


def format_dlmaps_line(
    pack_id: str,
    map_id: str,
    display_name: str,
    pak_name: str,
    title: str = "CoD3 Custom Map",
    location: str = "Mod Sector",
    language: str = "en",
) -> str:
    """Format one 7-column tab-delimited CoD3 `mp\\dlmaps.txt` row (matches c3w/addons.py MapRow)."""
    fields = [
        pack_id.replace("\t", " "),
        map_id.replace("\t", " "),
        display_name.replace("\t", " "),
        pak_name.replace("\t", " "),
        title.replace("\t", " "),
        location.replace("\t", " "),
        language.replace("\t", " "),
    ]
    return "\t".join(fields)


def build_stfs_content_header(package_name: str, display_name: str, title_id: int = 0x415607E1) -> bytes:
    """Emit the 0x1000-byte STFS/CON header wrapper metadata matching c3w/addons.py::content_header."""
    buf = bytearray(0x1000)
    buf[0:4] = b"CON "
    struct.pack_into(">I", buf, 0x360, title_id)
    struct.pack_into(">I", buf, 0x344, 0x00000002)  # CONTENT_MARKETPLACE
    pkg_utf16 = package_name.encode("utf-16-be")[:0x80]
    disp_utf16 = display_name.encode("utf-16-be")[:0x100]
    buf[0x411:0x411 + len(disp_utf16)] = disp_utf16
    buf[0x1691 & 0xFFF: (0x1691 & 0xFFF) + min(len(pkg_utf16), 0x80)] = pkg_utf16[:min(len(pkg_utf16), 0x80)]
    return bytes(buf)
