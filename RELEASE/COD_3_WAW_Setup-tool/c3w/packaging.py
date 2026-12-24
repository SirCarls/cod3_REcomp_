"""[pkg-1215] Each game as a program that stands on its own: a Windows .exe folder, a Linux AppImage or a Linux bin/
folder, with the game's own title picture from the player's disc as its icon.

Owner 2026-12-15 20:21 UTC: "each game we decomp will need exe, appimage, or bin options. Please be careful and make
sure each game can be play independent of having another game."; 20:21:52 "please make sure the setup-tool stays the
main tool"; 20:22:30 "when ripping the discs use the box art as the icon." (20:22:42 "for appimages and exes").

Every game's build (Call of Duty 3's pipeline.py, the Xbox 360 ports' x360_ports.py, Big Red One's bro.py, Finest
Hour's fh.py) uses these classes, so the four ways of packing a game are one way:

- TitleArt: the picture each disc carries for the console's dashboard. An Xbox 360 program (default.xex) has it in
  its XDBF resource; the SDK's own rexglue tool writes it out (`rexglue init achievements`, which reads the XEX the
  way the game's runtime does). An original Xbox program (default.xbe) has it in its $$XTIMAGE section, an XPR0
  texture (DXT1, 128x128 on the discs seen), decoded here. It also has a smaller save picture ($$XSIMAGE, 64x64),
  and each game's description says which of the two is its icon (XboxDiscPicture; xbox_package.XboxGame). Nothing is
  shipped: the picture is read from the player's own disc at build time. Without one, the setup tool's own drawn icon
  is used.
- Image: a small RGBA picture, read from and written to PNG with Python's zlib only, and resized for the icon sizes.
- IcoFile: a Windows .ico holding PNG pictures (256, 128, 64, 48, 32, 16).
- PeIcon: puts that icon into a built .exe (its resource section), so Explorer, the taskbar and shortcuts show it. No
  compiler or resource tool is needed (the Windows version is built on Linux too), so it works the same on both.
- AppImageMaker: one AppImage for one game, any number of programs inside (campaign, multiplayer), picked at start;
  the same appimagetool and runtime Call of Duty 3's AppImage has always used (deps.find_appimagetool).
The player's choice for the Linux version, AppImage or a plain bin/ folder, is the setup tool's one "appimage"
setting, shared by every tab (BuildOptions.appimage; the CLI's --appimage, or --bin-folder for Call of Duty 3).

Plain logic, no Tk, so the tests run without Tkinter.
"""
from __future__ import annotations

import os
import shutil
import struct
import subprocess
import tempfile
import time
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple

from .start_check import START_CHECK   # [missing-deps] why a Linux game can't start

ICON_SIZES = (256, 128, 64, 48, 32, 16)
PROGRAM_ARG = "--c3w-program="     # an AppImage's first argument that picks its program (AppRun takes it off)


# ---------------------------------------------------------------------------------------------------------------------
# Pictures
# ---------------------------------------------------------------------------------------------------------------------
class ImageError(ValueError):
    pass


@dataclass
class Image:
    """width x height pixels, RGBA, 8 bits each, rows top to bottom."""
    width: int
    height: int
    rgba: bytearray

    # -- PNG --------------------------------------------------------------------------------------------------------
    @classmethod
    def from_png(cls, data: bytes) -> "Image":
        """8-bit PNGs (grey, grey+alpha, RGB, RGBA, palette with or without tRNS), not interlaced: what the discs'
        title pictures are. Anything else raises ImageError."""
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            raise ImageError("not a PNG")
        pos, idat, plte, trns = 8, bytearray(), b"", b""
        w = h = depth = ctype = interlace = None
        while pos + 8 <= len(data):
            n, tag = struct.unpack_from(">I4s", data, pos)
            body = data[pos + 8:pos + 8 + n]
            pos += 12 + n
            if tag == b"IHDR":
                w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
            elif tag == b"PLTE":
                plte = body
            elif tag == b"tRNS":
                trns = body
            elif tag == b"IDAT":
                idat += body
            elif tag == b"IEND":
                break
        if w is None or not (0 < w <= 4096 and 0 < h <= 4096):
            raise ImageError("no usable IHDR")
        if depth != 8 or interlace != 0 or ctype not in (0, 2, 3, 4, 6):
            raise ImageError(f"PNG kind not read here (bit depth {depth}, colour type {ctype}, interlace {interlace})")
        channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
        stride = w * channels
        raw = zlib.decompress(bytes(idat))
        if len(raw) < h * (stride + 1):
            raise ImageError("PNG data cut short")
        rows: List[bytearray] = []
        prev = bytearray(stride)
        for y in range(h):
            f = raw[y * (stride + 1)]
            line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
            _unfilter(f, line, prev, channels)
            rows.append(line)
            prev = line
        out = bytearray(w * h * 4)
        for y, line in enumerate(rows):
            for x in range(w):
                o = (y * w + x) * 4
                if ctype == 6:
                    out[o:o + 4] = line[x * 4:x * 4 + 4]
                elif ctype == 2:
                    out[o:o + 3] = line[x * 3:x * 3 + 3]
                    out[o + 3] = 255
                elif ctype == 0:
                    g = line[x]
                    out[o:o + 4] = bytes((g, g, g, 255))
                elif ctype == 4:
                    g, a = line[x * 2], line[x * 2 + 1]
                    out[o:o + 4] = bytes((g, g, g, a))
                else:
                    i = line[x]
                    if 3 * i + 3 > len(plte):
                        raise ImageError("palette index outside the palette")
                    out[o:o + 3] = plte[3 * i:3 * i + 3]
                    out[o + 3] = trns[i] if i < len(trns) else 255
        return cls(w, h, out)

    def to_png(self) -> bytes:
        rows = bytearray()
        for y in range(self.height):
            rows.append(0)
            rows += self.rgba[y * self.width * 4:(y + 1) * self.width * 4]
        return (b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", struct.pack(">IIBBBBB", self.width, self.height, 8, 6, 0, 0, 0))
                + _chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + _chunk(b"IEND", b""))

    # -- BMP --------------------------------------------------------------------------------------------------------
    def to_bmp(self) -> bytes:
        """A 32-bit BMP that keeps the transparency (BITMAPV4HEADER with a mask for each channel): the picture format
        every SDL3 loads by itself (SDL_LoadBMP)."""
        file_header_size, info_header_size = 14, 108
        pixels_at = file_header_size + info_header_size
        pixels = bytearray(self.rgba)
        pixels[0::4], pixels[2::4] = self.rgba[2::4], self.rgba[0::4]   # stored blue, green, red, alpha
        bitfields, srgb = 3, 0x73524742
        info = struct.pack("<IiiHHIIiiII", info_header_size, self.width, -self.height, 1, 32, bitfields, len(pixels),
                           2835, 2835, 0, 0)   # a negative height: rows top to bottom
        info += struct.pack("<IIII", 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)   # red, green, blue, alpha
        info += struct.pack("<I48x", srgb)
        return (struct.pack("<2sIHHI", b"BM", pixels_at + len(pixels), 0, 0, pixels_at) + info + bytes(pixels))

    # -- size ------------------------------------------------------------------------------------------------------
    def resized(self, size: int) -> "Image":
        """A size x size copy (the picture centred, its shape kept): averaged when smaller, bilinear when larger."""
        if (self.width, self.height) == (size, size):
            return Image(size, size, bytearray(self.rgba))
        scale = size / max(self.width, self.height)
        tw, th = max(1, round(self.width * scale)), max(1, round(self.height * scale))
        src = self
        # Down by halves first (a box filter), so a big picture doesn't alias; then one bilinear step.
        while src.width >= 2 * tw and src.height >= 2 * th:
            src = src._half()
        fitted = src._bilinear(tw, th)
        out = bytearray(size * size * 4)
        ox, oy = (size - tw) // 2, (size - th) // 2
        for y in range(th):
            d = ((oy + y) * size + ox) * 4
            out[d:d + tw * 4] = fitted.rgba[y * tw * 4:(y + 1) * tw * 4]
        return Image(size, size, out)

    def _half(self) -> "Image":
        w, h = self.width // 2, self.height // 2
        out = bytearray(w * h * 4)
        s, sw = self.rgba, self.width
        for y in range(h):
            for x in range(w):
                acc = [0, 0, 0, 0]
                for dy in (0, 1):
                    for dx in (0, 1):
                        o = ((2 * y + dy) * sw + 2 * x + dx) * 4
                        for c in range(4):
                            acc[c] += s[o + c]
                o = (y * w + x) * 4
                out[o:o + 4] = bytes((a + 2) // 4 for a in acc)
        return Image(w, h, out)

    def _bilinear(self, tw: int, th: int) -> "Image":
        sw, sh, s = self.width, self.height, self.rgba
        out = bytearray(tw * th * 4)
        for y in range(th):
            fy = min(max((y + 0.5) * sh / th - 0.5, 0.0), sh - 1.0)
            y0 = int(fy)
            y1, wy = min(y0 + 1, sh - 1), fy - y0
            for x in range(tw):
                fx = min(max((x + 0.5) * sw / tw - 0.5, 0.0), sw - 1.0)
                x0 = int(fx)
                x1, wx = min(x0 + 1, sw - 1), fx - x0
                a, b = (y0 * sw + x0) * 4, (y0 * sw + x1) * 4
                c, d = (y1 * sw + x0) * 4, (y1 * sw + x1) * 4
                o = (y * tw + x) * 4
                for k in range(4):
                    top = s[a + k] + (s[b + k] - s[a + k]) * wx
                    bot = s[c + k] + (s[d + k] - s[c + k]) * wx
                    out[o + k] = int(top + (bot - top) * wy + 0.5)
        return Image(tw, th, out)


def _chunk(tag: bytes, body: bytes) -> bytes:
    return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)


def _unfilter(kind: int, line: bytearray, prev: bytearray, bpp: int) -> None:
    n = len(line)
    if kind == 0:
        return
    if kind == 1:
        for i in range(bpp, n):
            line[i] = (line[i] + line[i - bpp]) & 0xFF
    elif kind == 2:
        for i in range(n):
            line[i] = (line[i] + prev[i]) & 0xFF
    elif kind == 3:
        for i in range(n):
            left = line[i - bpp] if i >= bpp else 0
            line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
    elif kind == 4:
        for i in range(n):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            p = a + b - c
            pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            line[i] = (line[i] + pred) & 0xFF
    else:
        raise ImageError(f"unknown PNG filter {kind}")


# ---------------------------------------------------------------------------------------------------------------------
# The disc's own title picture
# ---------------------------------------------------------------------------------------------------------------------
class XprTexture:
    """An original Xbox XPR0 texture (the title picture in default.xbe's $$XTIMAGE, or titleimage.xbx): DXT1, DXT3,
    DXT5, or 32-bit ARGB (swizzled or linear)."""
    DXT1, DXT3, DXT5, ARGB_SWIZZLED, ARGB_LINEAR = 0x0C, 0x0E, 0x0F, 0x06, 0x12

    @classmethod
    def decode(cls, data: bytes) -> Image:
        if len(data) < 32 or data[:4] != b"XPR0":
            raise ImageError("not an XPR0 texture")
        total, header = struct.unpack_from("<II", data, 4)
        common_, offset, _lock, fmt, size = struct.unpack_from("<IIIII", data, 12)
        if (common_ & 0x70000) != 0x40000:   # D3DCOMMON_TYPE_TEXTURE
            raise ImageError("the XPR0's resource isn't a texture")
        code = (fmt >> 8) & 0xFF
        if size:   # a linear texture: its size field, (w-1) | (h-1) << 12
            w, h = (size & 0xFFF) + 1, ((size >> 12) & 0xFFF) + 1
        else:
            w, h = 1 << ((fmt >> 20) & 0xF), 1 << ((fmt >> 24) & 0xF)
        if not (0 < w <= 1024 and 0 < h <= 1024):
            raise ImageError(f"texture size {w}x{h}")
        pixels = data[header + offset:]
        if code == cls.DXT1:
            return _dxt(pixels, w, h, 8, _dxt1_block)
        if code == cls.DXT3:
            return _dxt(pixels, w, h, 16, _dxt3_block)
        if code == cls.DXT5:
            return _dxt(pixels, w, h, 16, _dxt5_block)
        if code in (cls.ARGB_SWIZZLED, cls.ARGB_LINEAR):
            if len(pixels) < w * h * 4:
                raise ImageError("texture data cut short")
            out = bytearray(w * h * 4)
            for y in range(h):
                for x in range(w):
                    i = _swizzle(x, y, w, h) if code == cls.ARGB_SWIZZLED else y * w + x
                    b, g, r, a = pixels[i * 4:i * 4 + 4]
                    o = (y * w + x) * 4
                    out[o:o + 4] = bytes((r, g, b, a))
            return Image(w, h, out)
        raise ImageError(f"texture format {code:#x} not read here")


def _swizzle(x: int, y: int, w: int, h: int) -> int:
    """The Xbox's Morton order for a power-of-two texture (x and y bits interleaved while both have them)."""
    out, bit, sx, sy = 0, 0, 1, 1
    while sx < w or sy < h:
        if sx < w:
            out |= ((x >> (sx.bit_length() - 1)) & 1) << bit
            bit += 1
            sx <<= 1
        if sy < h:
            out |= ((y >> (sy.bit_length() - 1)) & 1) << bit
            bit += 1
            sy <<= 1
    return out


def _rgb565(c: int) -> Tuple[int, int, int]:
    r, g, b = (c >> 11) & 31, (c >> 5) & 63, c & 31
    return (r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31


def _colours(c0: int, c1: int, four: bool) -> List[Tuple[int, int, int, int]]:
    a, b = _rgb565(c0), _rgb565(c1)
    if four:
        return [(*a, 255), (*b, 255), tuple((2 * p + q + 1) // 3 for p, q in zip(a, b)) + (255,),
                tuple((p + 2 * q + 1) // 3 for p, q in zip(a, b)) + (255,)]
    return [(*a, 255), (*b, 255), tuple((p + q) // 2 for p, q in zip(a, b)) + (255,), (0, 0, 0, 0)]


def _dxt1_block(b: bytes) -> List[Tuple[int, int, int, int]]:
    c0, c1, bits = struct.unpack_from("<HHI", b, 0)
    pal = _colours(c0, c1, c0 > c1)
    return [pal[(bits >> (2 * i)) & 3] for i in range(16)]


def _dxt3_block(b: bytes) -> List[Tuple[int, int, int, int]]:
    alpha, = struct.unpack_from("<Q", b, 0)
    c0, c1, bits = struct.unpack_from("<HHI", b, 8)
    pal = _colours(c0, c1, True)
    return [pal[(bits >> (2 * i)) & 3][:3] + ((((alpha >> (4 * i)) & 15) * 17),) for i in range(16)]


def _dxt5_block(b: bytes) -> List[Tuple[int, int, int, int]]:
    a0, a1 = b[0], b[1]
    abits = int.from_bytes(b[2:8], "little")
    if a0 > a1:
        al = [a0, a1] + [((6 - i) * a0 + (1 + i) * a1 + 3) // 7 for i in range(6)]
    else:
        al = [a0, a1] + [((4 - i) * a0 + (1 + i) * a1 + 2) // 5 for i in range(4)] + [0, 255]
    c0, c1, bits = struct.unpack_from("<HHI", b, 8)
    pal = _colours(c0, c1, True)
    return [pal[(bits >> (2 * i)) & 3][:3] + (al[(abits >> (3 * i)) & 7],) for i in range(16)]


def _dxt(data: bytes, w: int, h: int, block: int, decode: Callable[[bytes], list]) -> Image:
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    if len(data) < bw * bh * block:
        raise ImageError("texture data cut short")
    out = bytearray(w * h * 4)
    for by in range(bh):
        for bx in range(bw):
            px = decode(data[(by * bw + bx) * block:(by * bw + bx + 1) * block])
            for i, rgba in enumerate(px):
                x, y = bx * 4 + i % 4, by * 4 + i // 4
                if x < w and y < h:
                    o = (y * w + x) * 4
                    out[o:o + 4] = bytes(rgba)
    return Image(w, h, out)


@dataclass(frozen=True)
class XboxDiscPicture:
    """One of the two pictures an original Xbox disc carries for the console's dashboard."""
    name: str        # "title picture": what the build calls it
    section: str     # the section of the program (default.xbe) that holds it
    file_name: str   # the same texture as a file on the disc, beside the program


XBOX_TITLE_PICTURE = XboxDiscPicture("title picture", "$$XTIMAGE", "titleimage.xbx")   # shown for the game
XBOX_SAVE_PICTURE = XboxDiscPicture("save picture", "$$XSIMAGE", "saveimage.xbx")      # shown for its saves


class TitleArt:
    """The game's title picture from the player's own disc, as PNG bytes; None when the disc has none that reads."""

    @staticmethod
    def from_xbe(xbe: Path, picture: XboxDiscPicture = XBOX_TITLE_PICTURE) -> Optional[bytes]:
        """One of an original Xbox program's two pictures (its title picture when none is named), or None."""
        try:
            data = Path(xbe).read_bytes()
            section = _xbe_section(data, picture.section)
            return XprTexture.decode(section).to_png() if section else None
        except (OSError, ImageError, struct.error, zlib.error):
            return None

    @staticmethod
    def from_xbx(xbx: Path) -> Optional[bytes]:
        """An original Xbox disc's titleimage.xbx or saveimage.xbx (the same XPR0 texture as a file), or None."""
        try:
            return XprTexture.decode(Path(xbx).read_bytes()).to_png()
        except (OSError, ImageError, struct.error, zlib.error):
            return None

    @staticmethod
    def from_xex(rexglue: Path, xex: Path, scratch: Path, run: Callable[[List[str]], int]) -> Optional[bytes]:
        """An Xbox 360 program's title picture: the SDK's rexglue writes it with the achievements' pictures
        (`rexglue init achievements XEX OUT`: OUT/icons/title.png). `run(cmd)` runs a command and returns its exit
        code (the build's Runner). The parent `init` command asks for its own options even then; they are given
        and unused, pointing into `scratch`."""
        out = Path(scratch) / "title-art"
        try:
            if out.exists():
                shutil.rmtree(out)
            (out / "project").mkdir(parents=True)
            rc = run([str(rexglue), "init", "--project-name", "titleart", "--project-root", str(out / "project"),
                      "--xex-path", str(xex), "achievements", str(xex), str(out / "meta")])
            png = (out / "meta" / "icons" / "title.png").read_bytes() if rc == 0 else None
        except OSError:
            png = None
        finally:
            shutil.rmtree(out, ignore_errors=True)
        try:
            return Image.from_png(png).to_png() if png else None   # (checked: a picture that reads)
        except (ImageError, zlib.error, struct.error):
            return None


def _xbe_section(data: bytes, name: str) -> Optional[bytes]:
    if data[:4] != b"XBEH":
        return None
    base, = struct.unpack_from("<I", data, 0x104)
    count, headers = struct.unpack_from("<II", data, 0x11C)
    at = headers - base
    for i in range(min(count, 256)):
        _flags, _va, _vs, raw, size, name_va = struct.unpack_from("<IIIIII", data, at + i * 56)
        n = name_va - base
        end = data.find(b"\0", n, n + 64)
        if end > n and data[n:end].decode("latin-1") == name:
            return data[raw:raw + size]
    return None


# ---------------------------------------------------------------------------------------------------------------------
# Windows: the .ico and the program's own icon
# ---------------------------------------------------------------------------------------------------------------------
@dataclass
class IcoFile:
    """A Windows icon: one PNG picture per size (Windows Vista and later, and Wine, read PNG entries)."""
    images: List[Tuple[int, bytes]] = field(default_factory=list)   # (size, PNG bytes)

    @classmethod
    def from_png(cls, png: bytes, sizes: Sequence[int] = ICON_SIZES) -> "IcoFile":
        img = Image.from_png(png)
        return cls([(s, img.resized(s).to_png()) for s in sizes])

    def to_bytes(self) -> bytes:
        head = struct.pack("<HHH", 0, 1, len(self.images))
        entries, blobs, at = b"", b"", 6 + 16 * len(self.images)
        for size, png in self.images:
            entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(png), at)
            blobs += png
            at += len(png)
        return head + entries + blobs


class PeError(ValueError):
    pass


class PeIcon:
    """Gives a 64-bit Windows program (PE32+) an icon: RT_ICON pictures and an RT_GROUP_ICON that lists them, in a new
    resource section at the end of the file. Resources the program already has (a manifest, version text) are kept;
    only its old icons are replaced. The file is rewritten through a copy, so a failure leaves it as it was."""
    RT_ICON, RT_GROUP_ICON = 3, 14
    SCN_DATA_READ = 0x40000040   # IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ
    LANG = 0x0409

    @classmethod
    def apply(cls, exe: Path, ico: IcoFile) -> None:
        exe = Path(exe)
        data = bytearray(exe.read_bytes())
        new = cls._with_icon(data, ico)
        tmp = exe.with_name(exe.name + ".icon-new")
        tmp.write_bytes(new)
        try:
            shutil.copymode(exe, tmp)
        except OSError:
            pass
        os.replace(tmp, exe)

    @classmethod
    def icon_count(cls, exe: Path) -> int:
        """How many pictures the program's first icon group lists (0: none). For the checks and the tests."""
        data = Path(exe).read_bytes()
        pe = _Pe(bytearray(data))
        tree = pe.resources()
        groups = tree.get(cls.RT_GROUP_ICON) or {}
        if not groups:
            return 0
        first = sorted(groups, key=_res_key)[0]
        blob = next(iter(groups[first].values()))
        return struct.unpack_from("<H", blob, 4)[0]

    @classmethod
    def _with_icon(cls, data: bytearray, ico: IcoFile) -> bytes:
        pe = _Pe(data)
        tree = pe.resources()
        tree.pop(cls.RT_ICON, None)
        tree.pop(cls.RT_GROUP_ICON, None)
        icons: Dict[object, Dict[int, bytes]] = {}
        group = struct.pack("<HHH", 0, 1, len(ico.images))
        for n, (size, png) in enumerate(ico.images, start=1):
            icons[n] = {cls.LANG: png}
            group += struct.pack("<BBBBHHIH", size % 256, size % 256, 0, 0, 1, 32, len(png), n)
        tree[cls.RT_ICON] = icons
        tree[cls.RT_GROUP_ICON] = {1: {cls.LANG: group}}
        return pe.with_resources(tree)


def _res_key(k: object) -> tuple:
    # A directory's named entries come first (sorted by name), then the numbered ones (by number).
    return (0, str(k).upper(), 0) if isinstance(k, str) else (1, "", int(k))


class _Pe:
    def __init__(self, data: bytearray):
        self.data = data
        if data[:2] != b"MZ":
            raise PeError("not a Windows program (no MZ)")
        self.pe, = struct.unpack_from("<I", data, 0x3C)
        if data[self.pe:self.pe + 4] != b"PE\0\0":
            raise PeError("not a PE file")
        self.coff = self.pe + 4
        self.nsect, = struct.unpack_from("<H", data, self.coff + 2)
        opt_size, = struct.unpack_from("<H", data, self.coff + 16)
        self.opt = self.coff + 20
        magic, = struct.unpack_from("<H", data, self.opt)
        if magic != 0x20B:
            raise PeError("not a 64-bit (PE32+) program")
        self.sect_align, self.file_align = struct.unpack_from("<II", data, self.opt + 32)
        self.size_of_headers, = struct.unpack_from("<I", data, self.opt + 60)
        ndirs, = struct.unpack_from("<I", data, self.opt + 108)
        if ndirs <= 2:
            raise PeError("the program has no resource directory entry")
        self.res_dir = self.opt + 112 + 8 * 2
        self.sections_at = self.opt + opt_size
        self.sections = [struct.unpack_from("<8sIIII", data, self.sections_at + 40 * i) for i in range(self.nsect)]

    def _offset(self, rva: int) -> int:
        for _name, vsize, va, rawsize, raw in self.sections:
            if va <= rva < va + max(vsize, rawsize):
                return raw + rva - va
        raise PeError(f"address {rva:#x} is in no section")

    def resources(self) -> Dict[object, Dict[object, Dict[int, bytes]]]:
        rva, size = struct.unpack_from("<II", self.data, self.res_dir)
        if not rva or not size:
            return {}
        base = self._offset(rva)

        def entries(at: int) -> List[Tuple[object, int, bool]]:
            named, ids = struct.unpack_from("<HH", self.data, base + at + 12)
            out = []
            for i in range(named + ids):
                name, off = struct.unpack_from("<II", self.data, base + at + 16 + 8 * i)
                if name & 0x80000000:
                    sp = base + (name & 0x7FFFFFFF)
                    ln, = struct.unpack_from("<H", self.data, sp)
                    key: object = self.data[sp + 2:sp + 2 + 2 * ln].decode("utf-16-le")
                else:
                    key = name & 0xFFFF
                out.append((key, off & 0x7FFFFFFF, bool(off & 0x80000000)))
            return out

        tree: Dict[object, Dict[object, Dict[int, bytes]]] = {}
        for tkey, toff, tdir in entries(0):
            if not tdir:
                continue
            for nkey, noff, ndir in entries(toff):
                if not ndir:
                    continue
                for lkey, loff, ldir in entries(noff):
                    if ldir:
                        continue
                    drva, dsize = struct.unpack_from("<II", self.data, base + loff)
                    at = self._offset(drva)
                    tree.setdefault(tkey, {}).setdefault(nkey, {})[int(lkey)] = bytes(self.data[at:at + dsize])
        return tree

    def _drop_own_section(self) -> None:
        """A resource section this class added before (the last section, at the end of the file, the resource
        directory's own) is taken off again, so a second icon replaces the first instead of adding a section."""
        rva, _ = struct.unpack_from("<II", self.data, self.res_dir)
        last = max(self.sections, key=lambda s: s[2])
        name, _vsize, va, rawsize, raw = last
        if rva and va == rva and name.rstrip(b"\0") in (b".rsrc", b".rsrc2") and raw + rawsize >= len(self.data) \
                and self.sections.index(last) == self.nsect - 1 and raw >= self.size_of_headers:
            others = [s for s in self.sections if s is not last]
            # Only if no other section's resource data was the one in use (it is the newest: drop it).
            del self.data[raw:]
            self.data[self.sections_at + 40 * (self.nsect - 1):self.sections_at + 40 * self.nsect] = bytes(40)
            self.nsect -= 1
            self.sections = others
            struct.pack_into("<H", self.data, self.coff + 2, self.nsect)
            init, = struct.unpack_from("<I", self.data, self.opt + 8)
            struct.pack_into("<I", self.data, self.opt + 8, max(0, init - rawsize))

    def with_resources(self, tree: Dict[object, Dict[object, Dict[int, bytes]]]) -> bytes:
        self._drop_own_section()
        d = self.data
        last = max(self.sections, key=lambda s: s[2])
        va = _align(last[2] + max(last[1], last[3]), self.sect_align)
        body = _ResourceWriter(tree).build(va)
        header_end = self.sections_at + 40 * (self.nsect + 1)
        first_raw = min((s[4] for s in self.sections if s[4]), default=self.size_of_headers)
        if header_end > min(self.size_of_headers, first_raw):
            raise PeError("no room for another section header")
        raw = _align(len(d), self.file_align)
        rawsize = _align(len(body), self.file_align)
        names = {s[0].rstrip(b"\0") for s in self.sections}
        name = b".rsrc" if b".rsrc" not in names else b".rsrc2"
        out = bytearray(d) + bytes(raw - len(d))
        out += body + bytes(rawsize - len(body))
        struct.pack_into("<8sIIIIIIHHI", out, self.sections_at + 40 * self.nsect, name.ljust(8, b"\0"), len(body), va,
                         rawsize, raw, 0, 0, 0, 0, PeIcon.SCN_DATA_READ)
        struct.pack_into("<H", out, self.coff + 2, self.nsect + 1)
        struct.pack_into("<I", out, self.opt + 56, _align(va + len(body), self.sect_align))   # SizeOfImage
        init, = struct.unpack_from("<I", out, self.opt + 8)
        struct.pack_into("<I", out, self.opt + 8, init + rawsize)                              # SizeOfInitializedData
        struct.pack_into("<II", out, self.res_dir, va, len(body))
        # The certificate table (if any) points into the file, which only grew at its end; a signature no longer
        # matches anyway, so it is dropped rather than left to fail.
        struct.pack_into("<II", out, self.opt + 112 + 8 * 4, 0, 0)
        struct.pack_into("<I", out, self.opt + 64, 0)
        struct.pack_into("<I", out, self.opt + 64, _pe_checksum(out, self.opt + 64))
        return bytes(out)


def _align(n: int, a: int) -> int:
    return (n + a - 1) // a * a if a else n


def _pe_checksum(data: bytes, checksum_at: int) -> int:
    """The PE header's CheckSum (as imagehlp's CheckSumMappedFile): 16-bit words added with carries folded, the
    CheckSum field itself counted as 0, plus the file's length."""
    import array
    buf = bytearray(data)
    buf[checksum_at:checksum_at + 4] = b"\0\0\0\0"
    if len(buf) % 2:
        buf.append(0)
    words = array.array("H")
    words.frombytes(bytes(buf))
    if words.itemsize != 2:
        raise PeError("no 16-bit array type on this Python")
    if struct.pack("=H", 1) != b"\x01\x00":
        words.byteswap()
    total = sum(words)
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    return (total + len(data)) & 0xFFFFFFFF


class _ResourceWriter:
    """A resource section's bytes: the three directory levels, then the names, the data entries and the data."""

    def __init__(self, tree: Dict[object, Dict[object, Dict[int, bytes]]]):
        self.tree = tree

    def build(self, va: int) -> bytes:
        tree = self.tree
        dirs: List[Tuple[int, list]] = []   # (level, [(key, child)])
        # Sizes first, to place each part.
        types = sorted(tree, key=_res_key)
        dir_size = lambda n: 16 + 8 * n
        size = dir_size(len(types))
        for t in types:
            size += dir_size(len(tree[t]))
            for n in tree[t]:
                size += dir_size(len(tree[t][n]))
        strings_at = size
        strings = bytearray()
        string_off: Dict[str, int] = {}
        for t in types:
            for key in [t, *tree[t]]:
                if isinstance(key, str) and key not in string_off:
                    string_off[key] = strings_at + len(strings)
                    enc = key.encode("utf-16-le")
                    strings += struct.pack("<H", len(key)) + enc
        entries_at = _align(strings_at + len(strings), 4)
        leaves = [(t, n, lang) for t in types for n in sorted(tree[t], key=_res_key)
                  for lang in sorted(tree[t][n])]
        data_at = _align(entries_at + 16 * len(leaves), 8)
        out = bytearray(data_at)
        out[strings_at:strings_at + len(strings)] = strings
        # The data, each 8-aligned.
        pos, leaf_entry = data_at, {}
        for i, (t, n, lang) in enumerate(leaves):
            blob = tree[t][n][lang]
            out += bytes(_align(pos, 8) - pos)
            pos = _align(pos, 8)
            struct.pack_into("<IIII", out, entries_at + 16 * i, va + pos, len(blob), 0, 0)
            leaf_entry[(t, n, lang)] = entries_at + 16 * i
            out += blob
            pos += len(blob)
        # The directories.
        at = 0

        def key_field(key: object) -> int:
            return (0x80000000 | string_off[key]) if isinstance(key, str) else int(key)

        def directory(keys: list, at_: int) -> None:
            named = sum(1 for k in keys if isinstance(k, str))
            struct.pack_into("<IIHHHH", out, at_, 0, 0, 0, 0, named, len(keys) - named)

        top = at
        directory(types, top)
        at = dir_size(len(types))
        for i, t in enumerate(types):
            names = sorted(tree[t], key=_res_key)
            struct.pack_into("<II", out, top + 16 + 8 * i, key_field(t), 0x80000000 | at)
            ndir = at
            directory(names, ndir)
            at += dir_size(len(names))
            for j, n in enumerate(names):
                langs = sorted(tree[t][n])
                struct.pack_into("<II", out, ndir + 16 + 8 * j, key_field(n), 0x80000000 | at)
                ldir = at
                directory(langs, ldir)
                at += dir_size(len(langs))
                for k, lang in enumerate(langs):
                    struct.pack_into("<II", out, ldir + 16 + 8 * k, lang, leaf_entry[(t, n, lang)])
        return bytes(out)


# ---------------------------------------------------------------------------------------------------------------------
# Linux: the AppImage
# ---------------------------------------------------------------------------------------------------------------------
@dataclass
class AppImageSpec:
    """One game's AppImage. programs: the executables inside (the first is the one started by default); selector: the
    environment variable that may name another (Call of Duty 3's COD3_PROGRAM, which its campaign sets to start
    multiplayer); prelude: shell lines AppRun runs first, with $ROOT the folder the AppImage is in (Big Red One and
    Finest Hour: their settings file and saves are there, not inside the read-only image)."""
    file_name: str                  # "CoD3-x86_64.AppImage"
    app_id: str                     # "cod3": the .desktop file's and the icon's name
    title: str                      # "Call of Duty 3 (recomp)"
    programs: List[str]
    selector: str = "C3W_PROGRAM"
    prelude: str = ""
    default_args: str = ""          # shell words used when started with no arguments ("$ROOT/game" "$ROOT/saves")

    def apprun(self) -> str:
        names = "|".join(self.programs)
        lines = ["#!/bin/sh",
                 "# Made by the COD3 setup tool: starts this game's program from inside the AppImage.",
                 'HERE="$(dirname "$(readlink -f "$0")")"',
                 'ROOT="$(dirname "${APPIMAGE:-$HERE}")"',
                 f'prog="${{{self.selector}:-}}"',
                 f'case "${{1:-}}" in {PROGRAM_ARG}*) prog="${{1#{PROGRAM_ARG}}}"; shift;; esac',
                 f'case "$prog" in {names}) ;; *) prog={self.programs[0]};; esac',
                 f'[ -x "$HERE/usr/bin/$prog" ] || prog={self.programs[0]}']
        if self.prelude:
            lines.append(self.prelude.rstrip("\n"))
        if self.default_args:
            lines.append(f'if [ "$#" -eq 0 ]; then set -- {self.default_args}; fi')
        lines.append(START_CHECK.shell_function().rstrip("\n"))   # [missing-deps] why it can't start
        lines.append(START_CHECK.guarded_start('"$HERE/usr/bin/$prog"', self.title).rstrip("\n"))
        return "\n".join(lines) + "\n"

    def desktop(self) -> str:
        return (f"[Desktop Entry]\nType=Application\nName={self.title}\nExec={self.programs[0]}\nIcon={self.app_id}\n"
                "Categories=Game;\nTerminal=false\n")


class AppImageMaker:
    """Packs files into an AppImage with the pinned appimagetool, whose own runtime starts the image (so nothing more
    is fetched). False (and the reason in the log) when it can't: the caller then installs the plain bin/ folder."""

    def __init__(self, tool: Path, work: Path, run: Callable[..., int], warn: Callable[[str], None],
                 elf_section_end: Callable[[Path], int]):
        self.tool, self.work, self.run, self.warn = Path(tool), Path(work), run, warn
        self.elf_section_end = elf_section_end

    def make(self, spec: AppImageSpec, files: Sequence[Path], icon_png: bytes, target: Path,
             env: Optional[Dict[str, str]] = None, extra: Callable[[Path], object] = lambda d: None) -> bool:
        appdir = self.work / f"AppDir-{spec.app_id}"
        if appdir.exists():
            shutil.rmtree(appdir)
        bindir = appdir / "usr" / "bin"
        bindir.mkdir(parents=True)
        for f in files:
            shutil.copy2(f, bindir / Path(f).name)
        extra(bindir)
        write_window_icon(bindir, icon_png)
        (appdir / "AppRun").write_text(spec.apprun(), encoding="utf-8")
        (appdir / "AppRun").chmod(0o755)
        (appdir / f"{spec.app_id}.desktop").write_text(spec.desktop(), encoding="utf-8")
        (appdir / f"{spec.app_id}.png").write_bytes(icon_png)
        (appdir / ".DirIcon").write_bytes(icon_png)
        runtime = self.work / "appimage-runtime"
        with open(self.tool, "rb") as f:
            runtime.write_bytes(f.read(self.elf_section_end(self.tool)))
        # [portable-1221] 2026-12-21 appimagetool is an AppImage itself. It runs from its unpacked copy beside it in
        # the work folder, not with APPIMAGE_EXTRACT_AND_RUN, which left 36 MB in the temp folder after every build.
        tool = UnpackedAppImage(self.tool)
        if not tool.ensure():
            shutil.rmtree(appdir, ignore_errors=True)
            self.warn(f"{self.tool.name} could not be unpacked into {tool.folder}.")
            return False
        run_env = tool.environment(env)
        run_env["ARCH"] = "x86_64"
        target = Path(target)
        partial = target.with_name(target.name + ".part")
        partial.unlink(missing_ok=True)
        rc = self.run(tool.command(["--no-appstream", "--runtime-file", str(runtime), str(appdir), str(partial)]),
                      cwd=self.work, env=run_env, check=False)
        shutil.rmtree(appdir, ignore_errors=True)
        if rc != 0 or not partial.is_file():
            partial.unlink(missing_ok=True)
            self.warn(f"appimagetool failed (exit code {rc}) for {target.name}.")
            return False
        partial.chmod(0o755)
        os.replace(partial, target)
        UnpackedAppImage(target).remove()   # a copy unpacked from the AppImage this one replaces
        return True


FUSE_DEVICE = "/dev/fuse"


def fuse_usable() -> bool:
    """Whether an AppImage can mount itself on this PC: it needs the fusermount helper and the device the helper
    opens. A container, a sandbox or a system without the fuse module can have the helper and still no device, and
    the AppImage then stops with "Cannot mount AppImage"."""
    return bool(shutil.which("fusermount") or shutil.which("fusermount3")) and os.path.exists(FUSE_DEVICE)


class UnpackedAppImage:
    """An AppImage's files unpacked into "<its name>.unpacked" beside it, to start it without mounting it.

    [portable-1221] 2026-12-21. An AppImage normally mounts itself with FUSE. Told to unpack and run instead
    (APPIMAGE_EXTRACT_AND_RUN), its runtime unpacks into the temp folder at every start and leaves that copy there
    when the program ends: seen for Call of Duty 3 (410 MB still there after a clean quit, and no delete in the
    game's system-call record) and for appimagetool (36 MB after every build). So that switch is not used. The files
    are unpacked once with the runtime's own --appimage-extract, beside the AppImage, and started from there. The
    copy is made again only when the AppImage changes, and goes when a build writes a new AppImage. The launcher
    scripts do the same with the same folder and stamp (appimage_start_sh), so both use one copy."""

    FOLDER_SUFFIX = ".unpacked"
    STAMP_NAME = "stamp"            # "<size> <modification time, whole seconds>" of the AppImage the copy came from
    APPDIR_NAME = "squashfs-root"   # the folder --appimage-extract always makes
    UNFINISHED_MARK = ".new."       # "<folder>.new.<process id>": a copy being made; an old one is a killed start's
    UNFINISHED_IS_OLD_AFTER_MINUTES = 60

    def __init__(self, image: Path):
        self.image = Path(os.path.abspath(image))
        self.folder = self.image.with_name(self.image.name + self.FOLDER_SUFFIX)
        self.apprun = self.folder / self.APPDIR_NAME / "AppRun"

    def stamp(self) -> str:
        found = self.image.stat()
        return f"{found.st_size} {int(found.st_mtime)}"

    def is_current(self) -> bool:
        try:
            return (self.folder / self.STAMP_NAME).read_text(encoding="utf-8").strip() == self.stamp() \
                and self.apprun.is_file()
        except OSError:
            return False

    def ensure(self) -> bool:
        """Unpacks when there is no copy or the AppImage changed since. False when it can't (a folder that can't be
        written, a damaged AppImage); nothing half-made is left then."""
        if self.is_current():
            return True
        self._remove_old_unfinished()
        unfinished = self.folder.with_name(f"{self.folder.name}{self.UNFINISHED_MARK}{os.getpid()}")
        try:
            stamp = self.stamp()
            shutil.rmtree(unfinished, ignore_errors=True)
            unfinished.mkdir(parents=True)
            code = subprocess.run([str(self.image), "--appimage-extract"], cwd=unfinished, stdin=subprocess.DEVNULL,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False).returncode
            if code != 0 or not (unfinished / self.APPDIR_NAME / "AppRun").is_file():
                raise OSError(f"{self.image.name} --appimage-extract ended with exit code {code}")
            (unfinished / self.STAMP_NAME).write_text(stamp + "\n", encoding="utf-8")
            if self.is_current():       # another start finished the same job meanwhile: its copy is the one used
                shutil.rmtree(unfinished, ignore_errors=True)
            else:
                shutil.rmtree(self.folder, ignore_errors=True)
                os.replace(unfinished, self.folder)
            return True
        except OSError:
            shutil.rmtree(unfinished, ignore_errors=True)
            return False

    def _remove_old_unfinished(self) -> None:
        old = time.time() - self.UNFINISHED_IS_OLD_AFTER_MINUTES * 60
        for left in self.folder.parent.glob(glob_escape(self.folder.name) + self.UNFINISHED_MARK + "*"):
            try:
                if left.is_dir() and not left.is_symlink() and left.stat().st_mtime < old:
                    shutil.rmtree(left, ignore_errors=True)
            except OSError:
                pass

    def remove(self) -> None:
        """The copy goes: its AppImage was replaced or removed."""
        if self.folder.is_dir() and not self.folder.is_symlink():
            shutil.rmtree(self.folder, ignore_errors=True)

    def command(self, args: Sequence) -> List[str]:
        return [str(self.apprun), *[str(a) for a in args]]

    def environment(self, env: Optional[Dict[str, str]]) -> Dict[str, str]:
        """APPIMAGE as the runtime sets it: the programs find their game folder by it. APPDIR is left out on
        purpose: with it Call of Duty 3 starts its other program through the AppImage file
        (recomp/src/game/relaunch.cpp), which can't mount here; without it, it starts the program beside itself in
        this copy."""
        out = dict(env if env is not None else os.environ)
        out["APPIMAGE"] = str(self.image)
        out.pop("APPDIR", None)
        out.pop("APPIMAGE_EXTRACT_AND_RUN", None)
        return out


def glob_escape(name: str) -> str:
    """`name` as a glob pattern that matches only itself."""
    return "".join(f"[{c}]" if c in "*?[" else c for c in name)


def appimage_start_sh() -> str:
    """The shell function a launcher script starts its AppImage with (`start_appimage FILE ARGUMENTS...`, FILE with
    its whole path): appimage_start()'s rule and UnpackedAppImage's folder and stamp, in shell."""
    unpacked = UnpackedAppImage
    fuse_device = FUSE_DEVICE
    old_minutes = unpacked.UNFINISHED_IS_OLD_AFTER_MINUTES
    return (
        "# Starts the AppImage. A PC that can't mount it (no FUSE device or helper) gets its files unpacked once into\n"
        f'# "<its name>{unpacked.FOLDER_SUFFIX}" beside it and starts those, so nothing is left in the temp folder.\n'
        "start_appimage() {\n"
        '    image="$1"; shift\n'
        f"    if [ -e {fuse_device} ] && {{ command -v fusermount >/dev/null 2>&1 || "
        "command -v fusermount3 >/dev/null 2>&1; }; then\n"
        '        exec "$image" "$@"\n'
        "    fi\n"
        f'    unpacked="$image{unpacked.FOLDER_SUFFIX}"\n'
        """    stamp="$(stat -c '%s %Y' "$image")" || exit 1\n"""
        f'    if [ "$(cat "$unpacked/{unpacked.STAMP_NAME}" 2>/dev/null)" != "$stamp" ] || '
        f'[ ! -f "$unpacked/{unpacked.APPDIR_NAME}/AppRun" ]; then\n'
        f'        find "$(dirname "$image")" -maxdepth 1 -name "$(basename "$unpacked"){unpacked.UNFINISHED_MARK}*" '
        f"-mmin +{old_minutes} -exec rm -rf {{}} + 2>/dev/null\n"
        f'        unfinished="$unpacked{unpacked.UNFINISHED_MARK}$$"\n'
        '        rm -rf "$unfinished" && mkdir "$unfinished" \\\n'
        '            && (cd "$unfinished" && "$image" --appimage-extract >/dev/null 2>&1) \\\n'
        f'            && echo "$stamp" > "$unfinished/{unpacked.STAMP_NAME}" \\\n'
        '            || { rm -rf "$unfinished"; echo "$image could not be unpacked into $unpacked" >&2; exit 1; }\n'
        "        # Another start may have finished the same job meanwhile: then its copy is the one used.\n"
        f'        if [ "$(cat "$unpacked/{unpacked.STAMP_NAME}" 2>/dev/null)" = "$stamp" ]; then rm -rf "$unfinished"\n'
        '        else rm -rf "$unpacked" && mv "$unfinished" "$unpacked" || exit 1; fi\n'
        "    fi\n"
        '    APPIMAGE="$image"; export APPIMAGE; unset APPDIR APPIMAGE_EXTRACT_AND_RUN\n'
        f'    exec "$unpacked/{unpacked.APPDIR_NAME}/AppRun" "$@"\n'
        "}\n")


def appimage_start(cmd: Sequence, env: Optional[Dict[str, str]] = None,
                   cwd: Optional[Path] = None) -> Tuple[List, Optional[Dict[str, str]]]:
    """The command and environment that start `cmd`. An AppImage on a PC that can't mount it starts from its
    unpacked copy (UnpackedAppImage); every other command comes back as it was. Every Play button goes through this
    (common.start_and_collect, cod3_waw_setup.py's play commands); the launcher scripts use appimage_start_sh."""
    command = list(cmd)
    if not command or not str(command[0]).lower().endswith(".appimage") or fuse_usable():
        return command, env
    image = Path(str(command[0]))
    if not image.is_absolute() and cwd is not None:
        image = Path(cwd) / image
    unpacked = UnpackedAppImage(image)
    if not unpacked.ensure():
        return command, env     # started as it is: the AppImage's own message then says what this PC lacks
    return unpacked.command(command[1:]), unpacked.environment(env)


def brand_windows_programs(exes: Sequence[Path], icon_png: Optional[bytes],
                           warn: Callable[[str], None]) -> List[Path]:
    """The disc's picture as the icon of every .exe of a game, the campaign and the multiplayer program alike;
    returns the programs that got it. A program that can't take it keeps its own look, is named in a warning and the
    build goes on (it is only the icon)."""
    if not icon_png:
        return []
    try:
        ico = IcoFile.from_png(icon_png)
    except (ImageError, zlib.error, struct.error) as e:
        warn(f"The disc's picture couldn't be made into an icon ({e}).")
        return []
    with_icon: List[Path] = []
    for exe in exes:
        try:
            PeIcon.apply(Path(exe), ico)
            with_icon.append(Path(exe))
        except (OSError, PeError, struct.error) as e:
            warn(f"{Path(exe).name} keeps the plain program icon ({e}).")
    return with_icon


# The picture a Linux game's window, taskbar and Alt+Tab entry show. The games load it from their program's own folder
# when they open their window (xplat/include/xplat/window_icon.h; SDK patch 0368), so both sides keep this name.
# A Windows program's window takes the icon inside its .exe instead (PeIcon).
WINDOW_ICON_NAME = "window-icon.bmp"


def write_window_icon(program_folder: Path, icon_png: Optional[bytes]) -> List[str]:
    """WINDOW_ICON_NAME beside the Linux programs; the names written (none when the picture can't be read)."""
    if not icon_png:
        return []
    try:
        bmp = Image.from_png(icon_png).to_bmp()
    except (ImageError, zlib.error, struct.error):
        return []
    (Path(program_folder) / WINDOW_ICON_NAME).write_bytes(bmp)
    return [WINDOW_ICON_NAME]


def write_icon_files(folder: Path, app_id: str, icon_png: Optional[bytes]) -> List[str]:
    """<app_id>.png and <app_id>.ico next to the game (for a desktop shortcut or a launcher a player makes)."""
    if not icon_png:
        return []
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{app_id}.png").write_bytes(icon_png)
    try:
        (folder / f"{app_id}.ico").write_bytes(IcoFile.from_png(icon_png).to_bytes())
        return [f"{app_id}.png", f"{app_id}.ico"]
    except (ImageError, zlib.error, struct.error):
        return [f"{app_id}.png"]


def scratch_dir(work: Path) -> Path:
    Path(work).mkdir(parents=True, exist_ok=True)
    return Path(tempfile.mkdtemp(prefix="c3w-pkg-", dir=str(work)))


__all__ = ["PROGRAM_ARG", "Image", "ImageError",
           "XprTexture", "TitleArt", "IcoFile", "PeIcon", "PeError", "AppImageSpec", "AppImageMaker",
           "fuse_usable", "UnpackedAppImage", "appimage_start", "appimage_start_sh",
           "brand_windows_programs", "write_icon_files", "WINDOW_ICON_NAME", "write_window_icon",
           "scratch_dir"]
