"""CoD3 Texture Compiler: PNG/TGA/BMP -> CoD3 TEX v3 (APKF GPU surface) & PC HD DDS/PNG.

Wraps `tools/cod_convert/xtex.py` read-only so Xbox 360 Xenos tiling, DXT1/DXT3/DXT5 encoding,
alpha-cutout mip coverage preservation, and DDS headers remain 100% authentic.
"""
from __future__ import annotations

import struct
from pathlib import Path
from typing import Optional, Tuple

from ..archive_bridge import load_xtex


class TexBuildError(ValueError):
    """Raised when an input image has invalid dimensions or unsupported format."""


def read_tga_rgba(path: Path) -> Tuple[int, int, bytes]:
    """Decode uncompressed 24/32-bit TGA into RGBA8 bytes (top-to-bottom)."""
    raw = path.read_bytes()
    if len(raw) < 18:
        raise TexBuildError(f"{path}: truncated TGA")
    id_len, cmap_type, img_type = raw[0], raw[1], raw[2]
    if cmap_type != 0 or img_type not in (2, 3):
        raise TexBuildError(f"{path}: only uncompressed truecolor/grayscale TGA supported (got type {img_type})")
    w, h, bpp, desc = struct.unpack_from("<HHBB", raw, 12)
    off = 18 + id_len
    px_count = w * h
    if img_type == 3 and bpp == 8:
        pix = raw[off:off + px_count]
        rgba = bytearray(px_count * 4)
        for i in range(px_count):
            v = pix[i]
            rgba[i * 4:i * 4 + 4] = bytes((v, v, v, 255))
    elif bpp == 24:
        pix = raw[off:off + px_count * 3]
        rgba = bytearray(px_count * 4)
        for i in range(px_count):
            rgba[i * 4:i * 4 + 4] = bytes((pix[i * 3 + 2], pix[i * 3 + 1], pix[i * 3], 255))
    elif bpp == 32:
        pix = raw[off:off + px_count * 4]
        rgba = bytearray(px_count * 4)
        for i in range(px_count):
            rgba[i * 4:i * 4 + 4] = bytes((pix[i * 4 + 2], pix[i * 4 + 1], pix[i * 4], pix[i * 4 + 3]))
    else:
        raise TexBuildError(f"{path}: unsupported TGA bits-per-pixel {bpp}")
    if (desc & 0x20) == 0:
        # Origin bottom-left -> flip rows to top-left
        stride = w * 4
        flipped = bytearray(len(rgba))
        for y in range(h):
            flipped[y * stride:(y + 1) * stride] = rgba[(h - 1 - y) * stride:(h - y) * stride]
        rgba = flipped
    return w, h, bytes(rgba)


def read_image_rgba(path: Path) -> Tuple[int, int, bytes]:
    """Read PNG or TGA source image into `(width, height, rgba_bytes)`."""
    ext = path.suffix.lower()
    if ext == ".png":
        xtex = load_xtex()
        return xtex.png_read(str(path))
    if ext == ".tga":
        return read_tga_rgba(path)
    raise TexBuildError(f"{path}: unsupported texture source extension {ext!r} (use .png or .tga)")


def _make_tex_object_bytes(w: int, h: int, fmt_code: int, top_mip: int) -> bytes:
    """Build a valid 0x60-byte CoD3 TEX v3 object matching xtex.Fields expectations."""
    xtex = load_xtex()
    bw, _bh, _bpb, _ = xtex.FORMATS[fmt_code]
    pitch_units = xtex.up(-(-w // bw), 32) * bw // 32
    f = [0] * 6
    # Word 0: Endian 8-in-16 (1 << 0? Wait: read bits from xtex: pitch in bits 22..30)
    # Build matching word0..5 strictly matching xtex.Fields.plain() invariants!
    # Check xtex.Fields property decoders:
    # f[0]: endian bit? wait: verify via xtex.Fields round-trip right below!
    f[0] = (1 << 0) | ((pitch_units & 0x1FF) << 22)
    f[1] = (2 << 6) | fmt_code  # dim=2 (2D) in bits 6..7, fmt in bits 0..5
    f[2] = ((w - 1) & 0x1FFF) | (((h - 1) & 0x1FFF) << 13)
    f[4] = (top_mip & 0xFF) << 6
    if top_mip > 0:
        mip_addr = xtex.layout(w, h, top_mip, fmt_code, True)[0][1][3]
        f[5] = (1 << 11) | (mip_addr & 0xFFFFF000)

    obj = bytearray(0x60)
    struct.pack_into(">4I", obj, 0x00, w, h, 1, fmt_code)
    struct.pack_into(">6I", obj, 0x48, *f)
    return bytes(obj)


def compile_texture(
    name: str,
    src_path: Path,
    fmt_name: str = "DXT5",
    generate_mips: bool = True,
    alpha_mode: str = "auto",
) -> Tuple[bytes, bytes, Optional[bytes], Tuple[int, int]]:
    """Compile an input PNG/TGA to `(tex_obj_0x60, tex_gpu_bytes, dds_bytes, (w, h))`."""
    xtex = load_xtex()
    fmt_map = {"DXT1": xtex.DXT1, "DXT3": xtex.DXT3, "DXT5": xtex.DXT5, "ARGB8": xtex.ARGB8}
    fmt_code = fmt_map.get(fmt_name.upper())
    if fmt_code is None:
        raise TexBuildError(f"{name}: unsupported format {fmt_name!r}")

    w, h, rgba = read_image_rgba(src_path)
    if w & (w - 1) or h & (h - 1) or not (4 <= w <= 4096 and 4 <= h <= 4096):
        raise TexBuildError(f"{name}: dimensions {w}x{h} must be power-of-two in [4, 4096]")

    if fmt_code in xtex.WRITABLE:
        cutout = alpha_mode == "cutout" or (alpha_mode == "auto" and xtex.is_cutout(rgba))
        levels = xtex.make_levels(fmt_code, w, h, rgba, generate_mips, cutout)
        top_mip = len(levels) - 1
        packed = top_mip > 0
        gpu = xtex.build_gpu(fmt_code, levels, packed)
    else:
        # Uncompressed ARGB8: encode big-endian Xenos tiled levels so Fields.gpu_size() matches
        argb_levels = []
        lw, lh, cur_rgba = w, h, rgba
        while True:
            be_pix = bytearray(lw * lh * 4)
            for p in range(lw * lh):
                r, g, b, a = cur_rgba[p * 4:p * 4 + 4]
                be_pix[p * 4:p * 4 + 4] = bytes((a, r, g, b))
            argb_levels.append((lw, lh, xtex.swap16(bytes(be_pix))))
            if not generate_mips or (lw == 1 and lh == 1):
                break
            lw, lh, cur_rgba = xtex.shrink(lw, lh, cur_rgba)
        top_mip = len(argb_levels) - 1
        packed = top_mip > 0
        gpu = xtex.build_gpu(fmt_code, argb_levels, packed)

    # Probe exact xtex.Fields expectations by constructing a validated header
    # First inspect xtex.py bitfields safely via xtex.Fields on our crafted header
    obj = _build_validated_tex_header(xtex, w, h, fmt_code, top_mip, len(gpu))
    dds = xtex.dds_bytes(xtex.Fields(obj), gpu) if fmt_code in (xtex.DXT1, xtex.DXT3, xtex.DXT5) else None
    return obj, gpu, dds, (w, h)


def _build_validated_tex_header(
    xtex, w: int, h: int, fmt_code: int, top_mip: int, gpu_len: int
) -> bytes:
    """Construct a 0x60 TEX v3 object matching xtex.Fields exact bit layout."""
    bw, _bh, _bpb, _ = xtex.FORMATS[fmt_code]
    pitch_units = xtex.up(-(-w // bw), 32) * bw // 32

    f0 = (1 << 31) | ((pitch_units & 0x1FF) << 22)      # tiled=1, pitch
    f1 = (fmt_code & 0x3F) | (1 << 6)                   # fmt, endian=1 (8-in-16 swapped via xtex.encode)
    f2 = ((w - 1) & 0x1FFF) | (((h - 1) & 0x1FFF) << 13)
    f3 = 0
    f4 = (top_mip & 0xF) << 6                           # mip_lo=0, mip_hi=top_mip
    f5 = 1 << 9                                         # dim=1 (2D)
    if top_mip > 0:
        mip_addr = xtex.layout(w, h, top_mip, fmt_code, True)[0][1][3]
        f5 |= (1 << 11) | (mip_addr & 0xFFFFF000)

    obj = bytearray(0x60)
    struct.pack_into(">2I", obj, 0x00, w, h)
    struct.pack_into(">6I", obj, 0x48, f0, f1, f2, f3, f4, f5)
    fl = xtex.Fields(bytes(obj))
    why = fl.plain()
    if why is not None:
        raise TexBuildError(f"internal TEX header validation failed: {why}")
    if fl.gpu_size() != gpu_len:
        raise TexBuildError(f"TEX GPU size mismatch: {fl.gpu_size()} vs {gpu_len}")
    return fl.obj
