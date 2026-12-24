#!/usr/bin/env python3
"""Makes "Setup Block Sans", the setup tool's title font on Black Ops' pages.

    python3 tools/fonts/make_block_sans.py Quantico-Bold.ttf BlockSans-Bold.ttf

It is Quantico Bold with round corners where that font cuts them off, and with more room between the letters: the lettering
of that game's menus has both. Quantico's licence allows changed versions under another name. Needs fontTools; the tool itself
doesn't (the finished font lies in COD_3_WAW_Setup-tool/data/fonts/block_sans/)."""
from __future__ import annotations

import sys
from pathlib import Path
from typing import List, Optional, Tuple

from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

from letter_widths import LetterWidths

Point = Tuple[int, int]


class CutCorner:
    """A corner that a slanted line cuts off, between a level and an upright side."""
    LARGEST = 0.2                    # of the capitals' height; a longer slant is part of the letter

    def __init__(self, capital: int) -> None:
        self._largest = capital * self.LARGEST

    def tip(self, before: Point, start: Point, end: Point, after: Point) -> Optional[Point]:
        """Where the two sides would meet; None when this isn't such a corner."""
        if start[0] == end[0] or start[1] == end[1] or max(abs(start[0] - end[0]), abs(start[1] - end[1])) > self._largest:
            return None
        if before[1] == start[1] and end[0] == after[0]:
            return end[0], start[1]
        if before[0] == start[0] and end[1] == after[1]:
            return start[0], end[1]
        return None


class BlockSans:
    """Quantico Bold, rounded and spaced, saved under its own name."""
    FAMILY = "Setup Block Sans"
    # Measured on a 1280x720 picture of the game's mission page: "MISSION SELECT" is 12.2 capitals long there, and 11.3 in
    # Quantico, with 13 letters. The space between the words is right as it is.
    MORE_SPACE = (12.2 - 11.3) / 13

    def __init__(self, source: Path) -> None:
        self._font = TTFont(source)
        self._glyphs = self._font["glyf"]
        self._capital = self._glyphs["H"].yMax
        self._corner = CutCorner(self._capital)

    def make(self, target: Path) -> None:
        for name in self._font.getGlyphOrder():
            if self._glyphs[name].numberOfContours > 0:
                self._round(name)
        self._space()
        for table in ("DSIG", "FFTM"):               # the signature is the unchanged font's
            if table in self._font:
                del self._font[table]
        LetterWidths.keep(self._font)
        self._rename()
        self._font["OS/2"].version = max(self._font["OS/2"].version, 2)
        self._font["OS/2"].sCapHeight = self._capital
        self._font["OS/2"].sxHeight = self._glyphs["x"].yMax
        self._font["OS/2"].usDefaultChar, self._font["OS/2"].usBreakChar, self._font["OS/2"].usMaxContext = 0, 32, 2
        self._font.save(target)

    def _round(self, name: str) -> None:
        glyph = self._glyphs[name]
        points, ends, on_line = glyph.getCoordinates(self._glyphs)
        if not all(on_line):                         # it has curves of its own
            return
        pen, first = TTGlyphPen(None), 0
        for last in ends:
            self._draw(pen, [tuple(point) for point in points[first:last + 1]])
            first = last + 1
        self._glyphs[name] = pen.glyph()
        self._glyphs[name].recalcBounds(self._glyphs)

    def _draw(self, pen: TTGlyphPen, outline: List[Point]) -> None:
        pen.moveTo(outline[0])
        count = len(outline)
        for number in range(count):
            start, end = outline[number], outline[(number + 1) % count]
            tip = self._corner.tip(outline[number - 1], start, end, outline[(number + 2) % count])
            if tip:
                pen.qCurveTo(tip, end)
            elif number + 1 < count:
                pen.lineTo(end)
        pen.closePath()

    def _space(self) -> None:
        more = round(self.MORE_SPACE * self._capital)
        widths = self._font["hmtx"]
        for name in self._font.getGlyphOrder():
            width, left = widths[name]
            if width and name != "space":            # an accent that stands on another letter has none
                widths[name] = (width + more, left)

    def _rename(self) -> None:
        names = self._font["name"]
        copyright_line = names.getDebugName(0)
        names.names = []
        texts = {0: f"{copyright_line}\nChanged by the cod_3_static_recomp project: round corners, more space.",
                 1: self.FAMILY, 2: "Bold", 3: f"{self.FAMILY} Bold 1.0", 4: f"{self.FAMILY} Bold", 5: "Version 1.0",
                 6: self.FAMILY.replace(" ", "") + "-Bold", 13: "SIL Open Font License 1.1, see OFL.txt beside this file."}
        for number, text in texts.items():
            names.setName(text, number, 3, 1, 0x409)
            names.setName(text, number, 1, 0, 0)


if __name__ == "__main__":
    BlockSans(Path(sys.argv[1])).make(Path(sys.argv[2]))
