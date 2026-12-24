"""The type of the titles in the setup tool's window: fonts that come with the tool (menu_lettering.py says which game has
which), so a title looks the same on every PC. (Until 2026-12-22 it took the first font of a list that the system happened to have.)

Only this program sees the fonts; nothing is installed into the system."""
from __future__ import annotations

import ctypes
import os
import struct
from pathlib import Path
from typing import Dict, List, NamedTuple, Optional, Sequence, Tuple

from .common import IS_WINDOWS


class FontFace(NamedTuple):
    """One font as Tk is asked for it: family, weight, and how tall its capitals are."""
    family: str
    weight: str                     # "normal" or "bold", as Tk takes it
    capital_height: float = 0.7     # beside the font's size; 0.7 is about what the usual UI fonts have


class FontFile:
    """What Tk doesn't tell about a font: how tall its capitals are, and which letters it has. Read from the file's own
    tables."""
    TABLES_START, TABLE_ENTRY = 12, 16
    UNITS_PER_EM_AT = 18            # in the "head" table
    CAPITAL_HEIGHT_AT = 88          # in the "OS/2" table, from its version 2 on
    LETTER_RANGES = 4               # the kind of list in the "cmap" table that every font has

    def __init__(self, path: Path) -> None:
        self._data = path.read_bytes()

    def capital_height(self) -> float:
        units = struct.unpack_from(">H", self._data, self._table(b"head") + self.UNITS_PER_EM_AT)[0]
        return struct.unpack_from(">h", self._data, self._table(b"OS/2") + self.CAPITAL_HEIGHT_AT)[0] / units

    def lacks(self, text: str) -> str:
        """The letters of the text that aren't in it."""
        ranges = self._letter_ranges()
        return "".join(letter for letter in dict.fromkeys(text)
                       if not any(first <= ord(letter) <= last for first, last in ranges))

    def _letter_ranges(self) -> List[Tuple[int, int]]:
        letters = self._table(b"cmap")
        for number in range(struct.unpack_from(">H", self._data, letters + 2)[0]):
            start = letters + struct.unpack_from(">I", self._data, letters + 4 + 8 * number + 4)[0]
            if struct.unpack_from(">H", self._data, start)[0] == self.LETTER_RANGES:
                count = struct.unpack_from(">H", self._data, start + 6)[0] // 2
                last = struct.unpack_from(f">{count}H", self._data, start + 14)
                first = struct.unpack_from(f">{count}H", self._data, start + 16 + 2 * count)
                return list(zip(first, last))
        raise ValueError("no list of letters")

    def _table(self, name: bytes) -> int:
        count = struct.unpack_from(">H", self._data, 4)[0]
        for entry in range(self.TABLES_START, self.TABLES_START + count * self.TABLE_ENTRY, self.TABLE_ENTRY):
            if self._data[entry:entry + 4] == name:
                return struct.unpack_from(">I", self._data, entry + 8)[0]
        raise ValueError(f"no {name.decode()} table")


class ShippedFont:
    """A font file in data/fonts/, with its licence beside it."""
    FOLDER = Path(__file__).resolve().parent.parent / "data" / "fonts"
    WINDOWS_ONLY_THIS_PROGRAM = 0x10                     # AddFontResourceExW's FR_PRIVATE
    FONTCONFIG = ("libfontconfig.so.1", "libfontconfig.so")

    def __init__(self, file: str, family: str, weight: str) -> None:
        self.path = self.FOLDER / file
        self.family = family
        self.weight = weight

    def load(self, root) -> Optional[FontFace]:
        """The font as Tk knows it in this window; None when the system doesn't take it."""
        import tkinter.font as tkfont
        try:
            if not self.path.is_file() or not self._register():
                return None
            there = {family.lower(): family for family in tkfont.families(root)}
            family = there.get(self.family.lower())
            return FontFace(family, self.weight, FontFile(self.path).capital_height()) if family else None
        except Exception:  # noqa: BLE001 - whatever is wrong with fonts here, the window opens without this one
            return None

    def has(self, letters: str) -> bool:
        return self.path.is_file() and not FontFile(self.path).lacks(letters)

    def _register(self) -> bool:
        if IS_WINDOWS:
            return ctypes.windll.gdi32.AddFontResourceExW(str(self.path), self.WINDOWS_ONLY_THIS_PROGRAM, 0) > 0
        library = self._fontconfig()
        if library is None:
            return False
        add_file = library.FcConfigAppFontAddFile
        add_file.argtypes, add_file.restype = [ctypes.c_void_p, ctypes.c_char_p], ctypes.c_int
        return bool(add_file(None, os.fsencode(str(self.path))))

    @classmethod
    def _fontconfig(cls) -> Optional[ctypes.CDLL]:
        for name in cls.FONTCONFIG:
            try:
                return ctypes.CDLL(name)
            except OSError:
                continue
        return None


class TitleFonts:
    """Which font each game's titles have in one window. A font that lacks a letter of the language the window speaks isn't used
    at all: a title half in another font looks broken. Then the next one in line takes its place."""

    def __init__(self, root, shared: Sequence[ShippedFont], by_game: Dict[str, Sequence[ShippedFont]],
                 otherwise: FontFace, letters: str = "") -> None:
        """Each game's fonts, best first. `otherwise`: the system's own, for a language none of them has and for a system
        that takes no fonts from a program. `letters`: those of the window's language besides A to Z."""
        self._root = root
        self._by_game = by_game
        self._letters = letters
        self._loaded: Dict[str, FontFace] = {}
        self.shared = self._first_that_works(shared) or otherwise

    def of_game(self, game_id: str) -> FontFace:
        if game_id not in self._loaded:
            self._loaded[game_id] = self._first_that_works(self._by_game.get(game_id, ())) or self.shared
        return self._loaded[game_id]

    def _first_that_works(self, fonts: Sequence[ShippedFont]) -> Optional[FontFace]:
        for font in fonts:
            face = font.load(self._root) if font.has(self._letters) else None
            if face is not None:
                return face
        return None
