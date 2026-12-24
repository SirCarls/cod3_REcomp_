"""CoD3 NSLB (.wbk / .w*) PCM16 sound bank compiler and WAV packager.

Treyarch's NSL runtime in CoD3 supports uncompressed PCM16 RIFF/WAVE natively (codec byte
0x11) alongside Xbox 360 XMA (docs/COD3_AUDIO.md and tools/x360_family/nslb.py), so custom
weapons, dialogue, UI, and ambient sounds compile directly from standard .wav files and pass
every structural & RIFF check of `nslb.py`.
"""
from __future__ import annotations

import audioop
import struct
import wave
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from ..archive_bridge import cod3_name_hash, load_nslb


NSLB_MAGIC = b"NSLB"
NSLB_VERSION = 1
CODEC_PCM16 = 0x11
PARAM_NAME_TO_BIT: Dict[str, int] = {
    "volume": 0,
    "pitch": 1,
    "volume_at_max_distance": 6,
    "priority_quiet": 7,
    "priority_loud": 8,
    "priority_gain_low": 9,
    "priority_gain_high": 10,
    "min_distance": 25,
    "max_distance": 26,
}


class NslbBuildError(ValueError):
    """Raised when WAV input or bank parameters are invalid."""


@dataclass
class WaveInput:
    """One sound asset to compile into an NSLB bank."""

    name: str
    wav_path: Optional[Path] = None
    pcm16_frames: Optional[bytes] = None
    rate: int = 22050
    channels: int = 1
    category: str = "weapons"
    streamed: bool = False
    looped: bool = False
    is_3d: bool = True
    params: Dict[int, float] = field(default_factory=lambda: {0: 1.0, 1: 1.0, 25: 4.0, 26: 120.0})


def _align16(n: int) -> int:
    return (n + 15) & ~15


def _align2048(n: int) -> int:
    return (n + 2047) & ~2047


def _load_wav_as_pcm16_riff(spec: WaveInput) -> Tuple[bytes, int, int, int]:
    """Read a standard PCM WAV file and emit a clean canonical RIFF/WAVE PCM16 chunk."""
    if spec.pcm16_frames is not None:
        raw = spec.pcm16_frames
        rate = spec.rate
        channels = spec.channels
        n_frames = len(raw) // max(1, 2 * channels)
    else:
        if spec.wav_path is None or not spec.wav_path.is_file():
            raise NslbBuildError(f"{spec.name}: missing WAV file {spec.wav_path}")
        try:
            with wave.open(str(spec.wav_path), "rb") as wf:
                channels = wf.getnchannels()
                sampwidth = wf.getsampwidth()
                rate = wf.getframerate()
                comptype = wf.getcomptype()
                if comptype != "NONE":
                    raise NslbBuildError(f"{spec.wav_path}: unsupported WAV compression {comptype}")
                n_frames = wf.getnframes()
                frames = wf.readframes(n_frames)
        except wave.Error as exc:
            raise NslbBuildError(f"{spec.wav_path}: invalid WAV file ({exc})") from exc

        if channels not in (1, 2):
            raise NslbBuildError(f"{spec.wav_path}: expected mono or stereo WAV, got {channels} channels")
        if sampwidth == 2:
            raw = frames
        elif sampwidth == 1:
            raw = audioop.lin2lin(frames, 1, 2)
        elif sampwidth in (3, 4):
            raw = audioop.lin2lin(frames, sampwidth, 2)
        else:
            raise NslbBuildError(f"{spec.wav_path}: unsupported sample width {sampwidth * 8} bits")

    byte_rate = rate * channels * 2
    block_align = channels * 2
    data_len = len(raw)
    riff_payload_size = 4 + (8 + 16) + (8 + data_len)
    riff = bytearray()
    riff.extend(b"RIFF")
    riff.extend(struct.pack("<I", riff_payload_size))
    riff.extend(b"WAVE")
    riff.extend(b"fmt ")
    riff.extend(struct.pack("<IHHIIHH", 16, 1, channels, rate, byte_rate, block_align, 16))
    riff.extend(b"data")
    riff.extend(struct.pack("<I", data_len))
    riff.extend(raw)
    return bytes(riff), rate, channels, n_frames


def build_nslb(bank_name: str, inputs: List[WaveInput], out_path: Path) -> Path:
    """Compile WaveInput items into an NSLB `.wbk` file verified against tools/x360_family/nslb.py."""
    header_size = 0x80
    bank_bytes = bank_name.encode("ascii", errors="replace")[:0x3E] + b"\x00"

    # Build deduplicated names pool (categories + wave names, C strings).
    names_pool = bytearray(b"\x00")
    name_offsets: Dict[str, int] = {"": 0}

    def intern_str(s: str) -> int:
        if s in name_offsets:
            return name_offsets[s]
        off = len(names_pool)
        names_pool.extend(s.encode("ascii", errors="replace") + b"\x00")
        name_offsets[s] = off
        return off

    prepared: List[Tuple[WaveInput, bytes, int, int, int, int, int]] = []
    for item in inputs:
        riff, rate, ch, n_frames = _load_wav_as_pcm16_riff(item)
        nm_off = intern_str(item.name)
        cat_off = intern_str(item.category) if item.category else 0
        prepared.append((item, riff, rate, ch, n_frames, nm_off, cat_off))

    n = len(prepared)
    name_table_off = header_size
    wave_table_off = name_table_off + _align16(4 * n)
    format_area_off = wave_table_off + _align16(16 * n)

    format_area = bytearray()
    format_offs: List[int] = []
    resident_blob = bytearray()
    stream_blob = bytearray()
    wave_entries: List[Tuple[int, int, int, int]] = []

    for item, riff, rate, ch, n_frames, nm_off, cat_off in prepared:
        fo = len(format_area)
        format_offs.append(fo)
        chmask = 0 if ch == 1 else 3
        f5 = (1 if item.streamed else 0) | (2 if item.looped else 0)
        f7 = 1 if (item.is_3d and chmask == 0) else 0
        sid = cod3_name_hash(item.name)

        mask = 0
        vals: List[float] = []
        for bit in sorted(item.params.keys()):
            if 0 <= bit < 64:
                mask |= 1 << bit
                vals.append(float(item.params[bit]))

        rec = bytearray(struct.pack(
            "<HHBBBBIIII",
            rate,
            rate,
            CODEC_PCM16,
            f5,
            chmask,
            f7,
            cat_off,
            sid,
            mask & 0xFFFFFFFF,
            (mask >> 32) & 0xFFFFFFFF,
        ))
        for val in vals:
            rec.extend(struct.pack("<f", val))
        while len(rec) % 16:
            rec.append(0)
        format_area.extend(rec)

        if item.streamed:
            while len(stream_blob) % 16:
                stream_blob.append(0)
            doff = len(stream_blob)
            stream_blob.extend(riff)
        else:
            while len(resident_blob) % 16:
                resident_blob.append(0)
            doff = len(resident_blob)
            resident_blob.extend(riff)
        wave_entries.append((fo, doff, len(riff), n_frames))

    names_off = format_area_off + len(format_area)
    names_padded = bytearray(names_pool)
    while len(names_padded) % 16:
        names_padded.append(0)

    metadata_end = names_off + len(names_padded)
    resident_off = _align2048(metadata_end) if resident_blob or not stream_blob else metadata_end
    resident_size = len(resident_blob)
    stream_off = _align2048(resident_off + resident_size) if stream_blob else (resident_off + resident_size)
    stream_size = len(stream_blob)

    header = bytearray(resident_off)
    header[0:4] = NSLB_MAGIC
    struct.pack_into(
        "<15I",
        header,
        4,
        NSLB_VERSION,
        metadata_end,
        0,
        n,
        0,
        name_table_off,
        wave_table_off,
        len(format_area),
        format_area_off,
        len(names_padded),
        names_off,
        resident_size,
        resident_off,
        stream_size,
        stream_off,
    )
    header[0x40:0x40 + len(bank_bytes)] = bank_bytes

    for i, (_, _, _, _, _, nm_off, _) in enumerate(prepared):
        struct.pack_into("<I", header, name_table_off + 4 * i, nm_off)
    for i, (fo, doff, dsize, samples) in enumerate(wave_entries):
        struct.pack_into("<4I", header, wave_table_off + 16 * i, fo, doff, dsize, samples)
    header[format_area_off:format_area_off + len(format_area)] = format_area
    header[names_off:names_off + len(names_padded)] = names_padded

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as fh:
        fh.write(header)
        if resident_blob:
            fh.write(resident_blob)
        if stream_blob:
            pad_to_stream = stream_off - (resident_off + resident_size)
            if pad_to_stream > 0:
                fh.write(b"\x00" * pad_to_stream)
            fh.write(stream_blob)

    # Verify with repository's own NSLB checker without altering nslb.py!
    nslb_mod = load_nslb()
    parsed = nslb_mod.read_bank(out_path)
    if parsed.problems:
        raise NslbBuildError(f"built NSLB failed nslb.py check: {parsed.problems}")
    return out_path
