"""CoD3 ConfigStringBank (.cfgstrb / CFGS 1.0) parser, builder, and weapon schema tool.

Format verified against default.xex FUN_82525698 / FUN_820e7938 / FUN_820e78e0 / FUN_820e79a8
and dev/agents/acct2-decomp/NOTES.md:
- Big-endian binary block starting with magic b"CFGS" and float 1.0.
- Relocatable self-relative pointer words packed with shift bits (default 11 -> 20-bit signed
  target offset from field + 11-bit chain step to the next pointer field, or bit 31 for long
  offsets that end their chain).
- Contains WEAPONFILE:*, MPLOCDMGTABLE:*, LOCDMGTABLE:*, VEHICLEFILE:*, VEHICLEPHYSICSFILE:*,
  INTERACTIONFILE:*, INTERACTSTATEFILE:* config dictionaries.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from ..archive_bridge import cod3_name_hash


CFGS_MAGIC = b"CFGS"
CFGS_VERSION = 1.0
DEFAULT_SHIFT = 11  # uVar2 = 31 - 11 = 20 signed offset bits; 11 chain delta bits (0..2047)


class CfgsError(ValueError):
    """Raised when reading or encoding an invalid CFGS block."""


def _align_up(val: int, align: int = 4) -> int:
    return (val + align - 1) & ~(align - 1)


def _next_pow2(n: int) -> int:
    p = 1
    while p < n:
        p <<= 1
    return p


def decode_reloc_word(word: int, shift: int = DEFAULT_SHIFT) -> Tuple[int, int]:
    """Exact mirror of FUN_820e79a8: return (signed_rel_offset, next_chain_delta)."""
    if word & 0x80000000:
        if (word & 0x40000000) == 0:
            word &= 0x7FFFFFFF
        signed = word - 0x100000000 if (word & 0x80000000) else word
        return signed, 0
    off_bits = (31 - shift) & 0x3F
    sign_bit = 1 << ((30 - shift) & 0x3F)
    mask = (1 << off_bits) - 1
    rel = word & mask
    if rel & sign_bit:
        rel -= 1 << off_bits
    next_delta = (word & 0x7FFFFFFF) >> off_bits
    return rel, next_delta


def encode_reloc_word(signed_rel: int, next_delta: int = 0, shift: int = DEFAULT_SHIFT) -> int:
    """Inverse of FUN_820e79a8 for CFGS/STRT relocation chains."""
    off_bits = 31 - shift
    min_rel = -(1 << (off_bits - 1))
    max_rel = (1 << (off_bits - 1)) - 1
    if min_rel <= signed_rel <= max_rel and 0 <= next_delta < (1 << shift):
        return (next_delta << off_bits) | (signed_rel & ((1 << off_bits) - 1))
    # Fallback 30-bit long reloc (ends chain, next_delta = 0).
    if -(1 << 30) <= signed_rel < (1 << 30):
        return 0x80000000 | (signed_rel & 0x7FFFFFFF)
    raise CfgsError(f"relocation offset out of range: {signed_rel}")


@dataclass
class CfgsFile:
    """One named config entry inside a CFGS bank (e.g. 'WEAPONFILE:mp_garand')."""

    name: str
    kv: Dict[str, str] = field(default_factory=dict)


@dataclass
class CfgsBank:
    """Parsed or constructed CFGS ConfigStringBank."""

    files: List[CfgsFile] = field(default_factory=list)
    shift: int = DEFAULT_SHIFT

    def find(self, name: str) -> Optional[CfgsFile]:
        low = name.lower()
        for f in self.files:
            if f.name.lower() == low:
                return f
        return None

    def upsert(self, name: str, kv: Dict[str, str]) -> CfgsFile:
        existing = self.find(name)
        if existing is not None:
            existing.kv = dict(kv)
            return existing
        cf = CfgsFile(name=name, kv=dict(kv))
        self.files.append(cf)
        return cf


def _read_cstr(data: bytes, offset: int) -> str:
    if offset < 0 or offset >= len(data):
        raise CfgsError(f"string offset out of bounds: {offset:#x}")
    end = data.find(b"\x00", offset)
    if end < 0:
        raise CfgsError(f"unterminated string at {offset:#x}")
    return data[offset:end].decode("latin-1")


def _detect_shift(data: bytes, reloc_off: int) -> int:
    if 0x20 <= reloc_off + 8 <= len(data):
        count, desc_off = struct.unpack_from(">II", data, reloc_off)
        if count >= 1 and 0x20 <= desc_off + 4 <= len(data):
            shift = struct.unpack_from(">I", data, desc_off)[0]
            if 1 <= shift <= 20:
                return shift
    return DEFAULT_SHIFT


def _resolve_ref(data: bytes, field_off: int, shift: int) -> Optional[int]:
    if field_off < 0 or field_off + 4 > len(data):
        raise CfgsError(f"ref field out of bounds: {field_off:#x}")
    word = struct.unpack_from(">I", data, field_off)[0]
    if word == 0:
        return None
    rel, _ = decode_reloc_word(word, shift)
    target = field_off + rel
    if target < 0 or target >= len(data):
        raise CfgsError(f"resolved ref at {field_off:#x} -> {target:#x} out of bounds")
    return target


def parse_cfgs(data: bytes) -> CfgsBank:
    """Parse a binary CFGS (ConfigStringBank) blob into structured CfgsFile objects."""
    if len(data) < 0x1C or data[:4] != CFGS_MAGIC:
        raise CfgsError("not a CFGS binary bank")
    version = struct.unpack_from(">f", data, 4)[0]
    if abs(version - CFGS_VERSION) > 0.01:
        raise CfgsError(f"unsupported CFGS version: {version}")
    _name_cap, _name_tbl_ref, file_count, file_tbl_ref_off, reloc_off = (
        struct.unpack_from(">I", data, 8)[0],
        0x0C,
        struct.unpack_from(">I", data, 0x10)[0],
        0x14,
        struct.unpack_from(">I", data, 0x18)[0],
    )
    shift = _detect_shift(data, reloc_off) if reloc_off else DEFAULT_SHIFT
    file_tbl = _resolve_ref(data, file_tbl_ref_off, shift)
    if file_count == 0:
        return CfgsBank(files=[], shift=shift)
    if file_tbl is None:
        raise CfgsError("missing file table reference")

    files: List[CfgsFile] = []
    for i in range(file_count):
        rec_ref_off = file_tbl + i * 4
        rec_off = _resolve_ref(data, rec_ref_off, shift)
        if rec_off is None:
            continue
        fname_off = _resolve_ref(data, rec_off, shift)
        if fname_off is None:
            raise CfgsError(f"file record {i} missing name pointer")
        fname = _read_cstr(data, fname_off)
        key_count, slot_count = struct.unpack_from(">II", data, rec_off + 4)
        slots_off = _resolve_ref(data, rec_off + 0x0C, shift)
        kv: Dict[str, str] = {}
        if slots_off is not None and slot_count > 0:
            for s in range(slot_count):
                k_field = slots_off + s * 8
                v_field = k_field + 4
                k_off = _resolve_ref(data, k_field, shift)
                if k_off is None:
                    continue
                k_str = _read_cstr(data, k_off)
                v_off = _resolve_ref(data, v_field, shift)
                v_str = _read_cstr(data, v_off) if v_off is not None else ""
                kv[k_str] = v_str
        elif key_count > 0:
            raise CfgsError(f"{fname}: non-zero key count {key_count} without slot table")
        files.append(CfgsFile(name=fname, kv=kv))
    return CfgsBank(files=files, shift=shift)


def _pack_reloc_chains(
    buf: bytearray,
    pointer_links: List[Tuple[int, int]],
    shift: int = DEFAULT_SHIFT,
) -> None:
    """Encode all pointer fields and append FUN_820e7938 relocation table at end of `buf`."""
    # Sort pointer fields in ascending offset order so chain steps are strictly positive.
    sorted_links = sorted(pointer_links, key=lambda pair: pair[0])
    chains: List[int] = []
    max_step = (1 << shift) - 1
    off_bits = 31 - shift
    min_rel = -(1 << (off_bits - 1))
    max_rel = (1 << (off_bits - 1)) - 1

    idx = 0
    while idx < len(sorted_links):
        chains.append(sorted_links[idx][0])
        while idx < len(sorted_links):
            field_off, target_off = sorted_links[idx]
            rel = target_off - field_off
            long_mode = not (min_rel <= rel <= max_rel)
            next_delta = 0
            if not long_mode and idx + 1 < len(sorted_links):
                cand = sorted_links[idx + 1][0] - field_off
                if 0 < cand <= max_step:
                    next_delta = cand
            word = encode_reloc_word(rel, next_delta, shift=shift)
            struct.pack_into(">I", buf, field_off, word)
            idx += 1
            if next_delta == 0:
                break

    # Layout expected by FUN_820e7938:
    # Header at reloc_hdr_off: u32 (1 + len(chains)), u32 desc_off
    # Descriptor at desc_off:  u32 shift, followed by u32 chain_start[0..N-1]
    while len(buf) % 4:
        buf.append(0)
    desc_off = len(buf)
    buf.extend(struct.pack(">I", shift))
    for ch_off in chains:
        buf.extend(struct.pack(">I", ch_off))
    reloc_hdr_off = len(buf)
    buf.extend(struct.pack(">II", 1 + len(chains), desc_off))
    struct.pack_into(">I", buf, 0x18, reloc_hdr_off)


def build_cfgs(bank: CfgsBank) -> bytes:
    """Compile a CfgsBank into a CoD3-compatible big-endian CFGS 1.0 binary block."""
    shift = bank.shift
    # Deterministic string pool (longest strings first to enable clean suffix sharing!).
    raw_strings: set[str] = set()
    for f in bank.files:
        raw_strings.add(f.name)
        for k, v in f.kv.items():
            raw_strings.add(k)
            if v != "":
                raw_strings.add(v)

    sorted_strs = sorted(raw_strings, key=lambda s: (-len(s), s))
    str_blob = bytearray()
    str_offsets: Dict[str, int] = {}
    # Reserve strings later once structural tables size is known; compute relative offsets first.
    encoded_cache: Dict[str, bytes] = {s: s.encode("latin-1", errors="replace") + b"\x00" for s in sorted_strs}
    for s in sorted_strs:
        b = encoded_cache[s]
        pos = bytes(str_blob).find(b)
        if pos >= 0:
            str_offsets[s] = pos
        else:
            str_offsets[s] = len(str_blob)
            str_blob.extend(b)

    file_count = len(bank.files)
    name_cap = _next_pow2(max(8, file_count * 2))

    # Measure layout:
    # 0x00..0x1B: CFGS header (28 bytes)
    # 0x1C: name_table (name_cap * 8 bytes: ref->name, u32 file_idx)
    # next: file_table (file_count * 4 bytes: ref->record)
    # next: records (each 16 bytes: ref->name, u32 key_count, u32 slot_count, ref->slots) + slot tables
    # next: string pool
    # next: reloc descriptor + header
    buf = bytearray(0x1C)
    buf[0:4] = CFGS_MAGIC
    struct.pack_into(">fI", buf, 4, CFGS_VERSION, name_cap)

    links: List[Tuple[int, int]] = []
    name_tbl_off = _align_up(len(buf), 4)
    if name_cap:
        links.append((0x0C, name_tbl_off))
    buf.extend(b"\x00" * (name_cap * 8))

    file_tbl_off = len(buf)
    if file_count:
        links.append((0x14, file_tbl_off))
    struct.pack_into(">I", buf, 0x10, file_count)
    buf.extend(b"\x00" * (file_count * 4))

    # Place records and open-addressed hash slots per file
    file_records: List[Tuple[int, CfgsFile, int, List[Tuple[int, Optional[Tuple[str, str]]]]]] = []
    name_slots_taken = [False] * name_cap
    pending_string_links: List[Tuple[int, str]] = []

    for idx, cf in enumerate(bank.files):
        rec_off = len(buf)
        buf.extend(b"\x00" * 16)
        links.append((file_tbl_off + idx * 4, rec_off))
        pending_string_links.append((rec_off, cf.name))

        # Place into name hash table (open addressing with CoD3 DJB-33 hash)
        h = cod3_name_hash(cf.name) % name_cap
        while name_slots_taken[h]:
            h = (h + 1) % name_cap
        name_slots_taken[h] = True
        slot_off = name_tbl_off + h * 8
        pending_string_links.append((slot_off, cf.name))
        struct.pack_into(">I", buf, slot_off + 4, idx)

        keys = list(cf.kv.items())
        slot_cap = _next_pow2(max(4, len(keys) * 2)) if keys else 0
        struct.pack_into(">II", buf, rec_off + 4, len(keys), slot_cap)
        if slot_cap:
            slots_off = len(buf)
            links.append((rec_off + 0x0C, slots_off))
            buf.extend(b"\x00" * (slot_cap * 8))
            occ = [False] * slot_cap
            for k_str, v_str in keys:
                kh = cod3_name_hash(k_str) % slot_cap
                while occ[kh]:
                    kh = (kh + 1) % slot_cap
                occ[kh] = True
                ks_off = slots_off + kh * 8
                pending_string_links.append((ks_off, k_str))
                if v_str != "":
                    pending_string_links.append((ks_off + 4, v_str))

    str_base = len(buf)
    buf.extend(str_blob)
    for field_off, s in pending_string_links:
        links.append((field_off, str_base + str_offsets[s]))

    _pack_reloc_chains(buf, links, shift=shift)
    return bytes(buf)
