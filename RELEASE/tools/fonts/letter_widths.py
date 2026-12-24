"""The widths of a title font's letters, the same at every size and on every system."""
from __future__ import annotations

from fontTools.ttLib import TTFont, newTable
from fontTools.ttLib.tables import ttProgram


class LetterWidths:
    """Says in a font without hints that its letters are to be drawn as they are.

    Without that the system makes up hints of its own, and can then measure a text with other widths than it draws: Wine
    cut off a title's end. Google Fonts puts the same three marks into its fonts."""
    SMOOTH_AT_EVERY_SIZE = 0x000F
    HINTS_MAY_CHANGE_THEM = 0b10100

    @classmethod
    def keep(cls, font: TTFont) -> None:
        program = ttProgram.Program()
        program.fromAssembly(["PUSHW[]", "511", "SCANCTRL[]", "PUSHB[]", "4", "SCANTYPE[]"])
        font["prep"] = newTable("prep")
        font["prep"].program = program
        font["gasp"] = newTable("gasp")
        font["gasp"].version = 1
        font["gasp"].gaspRange = {0xFFFF: cls.SMOOTH_AT_EVERY_SIZE}
        font["head"].flags &= ~cls.HINTS_MAY_CHANGE_THEM
