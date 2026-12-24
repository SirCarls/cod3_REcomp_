#!/usr/bin/env python3
"""Makes "Setup Menu Sans", the setup tool's title font on Call of Duty 4's pages.

    python3 tools/fonts/make_menu_sans.py DejaVuSansCondensed.ttf MenuSans-Regular.ttf

It is DejaVu Sans Condensed with our own capital I and J: the lettering of that game's menu has serifs on both, and its J
stands on the line. DejaVu's licence allows changed versions under another name. Only the Latin and Cyrillic letters are
kept. Needs
fontTools; the tool itself doesn't (the finished font lies in COD_3_WAW_Setup-tool/data/fonts/menu_sans/)."""
from __future__ import annotations

import sys
from pathlib import Path

from fontTools import subset
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

from letter_widths import LetterWidths


class MenuSans:
    """DejaVu Sans Condensed with our own I and J, saved under its own name."""
    FAMILY = "Setup Menu Sans"
    KEPT = "U+0020-007E,U+00A0-024F,U+0400-045F,U+0490,U+0491,U+1E9E,U+2013,U+2014,U+2018-201E,U+2026,U+20AC,U+2116"

    # Measured on a 1280x720 picture of the game's menu, where a capital is 25 pixels tall; here as parts of that height.
    SERIF_WIDTH = 9 / 25             # of the I from end to end, and of the J's bar
    HOOK_REACH = 4 / 25              # how far the J's hook goes past the end of its bar
    HOOK_END = 4 / 25                # how high the hook's end is
    SIDE = 1.7 / 25                  # the free space beside the serifs

    def __init__(self, source: Path) -> None:
        self._font = TTFont(source)
        self._glyphs = self._font["glyf"]
        self._capital = self._glyphs["H"].yMax
        stem = self._glyphs["I"]
        self._stem = stem.xMax - stem.xMin
        self._bar = self._glyphs["hyphen"].yMax - self._glyphs["hyphen"].yMin

    def make(self, target: Path) -> None:
        self._draw_i()
        self._draw_j()
        self._keep_letters()
        LetterWidths.keep(self._font)
        self._rename()
        self._font["OS/2"].version = max(self._font["OS/2"].version, 2)
        self._font["OS/2"].sCapHeight = self._capital
        self._font["OS/2"].sxHeight = self._glyphs["x"].yMax
        self._font["OS/2"].usDefaultChar, self._font["OS/2"].usBreakChar, self._font["OS/2"].usMaxContext = 0, 32, 1
        self._font.save(target)

    def _draw_i(self) -> None:
        side, width = round(self.SIDE * self._capital), round(self.SERIF_WIDTH * self._capital)
        left, right, top, bar = side, side + width, self._capital, self._bar
        stem_left = left + (width - self._stem) // 2
        stem_right = stem_left + self._stem
        self._set("I", right + side, [
            ("line", (left, 0)), ("line", (left, bar)), ("line", (stem_left, bar)), ("line", (stem_left, top - bar)),
            ("line", (left, top - bar)), ("line", (left, top)), ("line", (right, top)), ("line", (right, top - bar)),
            ("line", (stem_right, top - bar)), ("line", (stem_right, bar)), ("line", (right, bar)),
            ("line", (right, 0))])

    def _draw_j(self) -> None:
        side, top, bar, stem = round(self.SIDE * self._capital), self._capital, self._bar, self._stem
        hook = round(self.HOOK_REACH * self._capital)
        end = round(self.HOOK_END * self._capital)
        bar_left = hook
        right = bar_left + round(self.SERIF_WIDTH * self._capital)
        inner = right - stem
        turn = round(self._capital * 0.29)       # where the straight stem goes over into the hook
        self._set("J", right + side + stem // 3, [
            ("line", (0, 0)), ("line", (0, end)), ("line", (round(bar * 0.35), end)),
            ("curve", (round(hook * 0.9), bar - 12), (hook + bar, bar - 12)),
            ("curve", (inner, bar - 12), (inner, turn + bar // 3)),
            ("line", (inner, top - bar)), ("line", (bar_left, top - bar)), ("line", (bar_left, top)),
            ("line", (right, top)), ("line", (right, turn + bar // 4)),
            ("curve", (right, -20), (hook + bar, -20)),
            ("curve", (round(hook * 0.8), -20), (0, 0))])

    def _set(self, letter: str, advance: int, outline: list) -> None:
        pen = TTGlyphPen(None)
        pen.moveTo(outline[0][1])
        for kind, *points in outline[1:]:
            pen.lineTo(points[0]) if kind == "line" else pen.qCurveTo(*points)
        pen.closePath()
        old_middle = self._middle(letter)
        glyph = pen.glyph()
        self._glyphs[letter] = glyph
        glyph.recalcBounds(self._glyphs)
        self._font["hmtx"][letter] = (advance, glyph.xMin)
        self._move_accents(letter, self._middle(letter) - old_middle)

    def _middle(self, letter: str) -> int:
        return (self._glyphs[letter].xMin + self._glyphs[letter].xMax) // 2

    def _move_accents(self, letter: str, distance: int) -> None:
        """The letters made of this one and an accent get its new width, and their accent stays over its middle."""
        for name in self._glyphs.keys():
            glyph = self._glyphs[name]
            if not glyph.isComposite() or glyph.components[0].glyphName != letter:
                continue
            for accent in glyph.components[1:]:
                accent.x += distance
            glyph.recalcBounds(self._glyphs)
            self._font["hmtx"][name] = (self._font["hmtx"][letter][0], glyph.xMin)

    def _keep_letters(self) -> None:
        options = subset.Options()
        options.hinting = False                  # the hints of the old I and J wouldn't fit the new ones
        options.layout_features = []
        options.name_IDs = ["*"]
        keep = subset.Subsetter(options)
        keep.populate(unicodes=subset.parse_unicodes(self.KEPT))
        keep.subset(self._font)
        self._glyphs = self._font["glyf"]

    def _rename(self) -> None:
        names = self._font["name"]
        copyright_line = names.getDebugName(0)
        names.names = []
        texts = {0: f"{copyright_line}\nChanged by the cod_3_static_recomp project: capital I and J.",
                 1: self.FAMILY, 2: "Regular", 3: f"{self.FAMILY} 1.0", 4: self.FAMILY, 5: "Version 1.0",
                 6: self.FAMILY.replace(" ", ""), 13: "See LICENSE.txt beside this file."}
        for number, text in texts.items():
            names.setName(text, number, 3, 1, 0x409)
            names.setName(text, number, 1, 0, 0)


if __name__ == "__main__":
    MenuSans(Path(sys.argv[1])).make(Path(sys.argv[2]))
