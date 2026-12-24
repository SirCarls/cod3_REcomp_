"""The mark that goes with a title: the lines under it, drawn on a Tk canvas."""
from __future__ import annotations

from typing import List, NamedTuple, Tuple

from . import theme


class TitlePlace(NamedTuple):
    """Where a title stands on its canvas."""
    left: float
    right: float
    baseline: float
    capital: float               # how tall its capitals are


class TitleMark:
    """The header's own: a line as long as the title, with a small diamond."""
    BELOW = 0.14                 # beside the canvas's height, as is all here
    THICK = 1 / 60
    DIAMOND = 1 / 32

    def depth(self, capital: float, header_height: float) -> float:
        """How far under the letters' feet it reaches."""
        return header_height * (self.BELOW + self.DIAMOND)

    def draw_in_header(self, canvas, title: TitlePlace, color: str) -> None:
        height = canvas.winfo_height()
        y, size = title.baseline + height * self.BELOW, max(3.0, height * self.DIAMOND)
        end = title.right
        canvas.create_line(title.left, y, end, y, fill=color, width=max(2, int(height * self.THICK)))
        canvas.create_polygon(end + size * 2, y - size, end + size * 3, y, end + size * 2, y + size, end + size, y,
                              fill=color, outline="")


class Row(NamedTuple):
    """One line of an underline, beside the height of the title's capitals."""
    below: float                # from the letters' feet to its upper edge
    thick: float
    strength: float             # how much of what lies behind it covers, at most


class MenuUnderline(TitleMark):
    """Lines a game's menus draw under a title, from one edge of the page to the other. Each game says how they look."""
    ROWS: Tuple[Row, ...] = ()
    TITLE_STARTS = 0.0           # how far along the line the title begins; here that much lies before the page's edge
    THINNEST = 1                 # pixels
    PIECE = 8                    # Tk has no gradients: the line is made of pieces this many pixels long

    def depth(self, capital: float, header_height: float = 0) -> float:
        return self.gap(capital) + self.thickness(capital)

    def draw_in_header(self, canvas, title: TitlePlace, color: str) -> None:
        self.draw(canvas, title.baseline + self.gap(title.capital), title.left, title.capital)

    def gap(self, capital: float) -> int:
        return max(1, round(capital * self.ROWS[0].below))

    def thickness(self, capital: float) -> int:
        """Of all its lines together."""
        return max(bottom for _top, bottom, _strength in self._rows(capital))

    def draw(self, canvas, top: float, title_left: float, capital: float) -> None:
        width = canvas.winfo_width()
        length = (width - title_left) / (1 - self.TITLE_STARTS)
        begins = title_left - length * self.TITLE_STARTS
        color = self._color()
        middle = top + self.thickness(capital) / 2
        pieces = [(x, self._behind(canvas, x + self.PIECE / 2, middle)) for x in range(0, width, self.PIECE)]
        for x, behind in pieces:
            cover = self._cover((x + self.PIECE / 2 - begins) / length)
            for upper, lower, strength in self._rows(capital):
                canvas.create_rectangle(x, top + upper, x + self.PIECE, top + lower, outline="",
                                        fill=theme.mix(behind, color, strength * cover))

    def _rows(self, capital: float) -> List[Tuple[int, int, float]]:
        """Upper edge, lower edge and strength of each line, in pixels from the first one's upper edge."""
        rows = []
        for row in self.ROWS:
            upper = round(capital * (row.below - self.ROWS[0].below))
            rows.append((upper, upper + max(self.THINNEST, round(capital * row.thick)), row.strength))
        return rows

    def _cover(self, along: float) -> float:
        """How strong the line is there, from 0 to 1. `along`: 0 at its beginning, 1 at its end."""
        raise NotImplementedError

    @staticmethod
    def _behind(canvas, x: float, y: float) -> str:
        for item in reversed(canvas.find_overlapping(x, y, x, y)):
            if canvas.type(item) != "text" and canvas.itemcget(item, "fill"):
                return canvas.itemcget(item, "fill")
        return canvas.cget("background")

    def _color(self) -> str:
        return theme.current["accent"]


class GoldUnderline(MenuUnderline):
    """Call of Duty 3's menus: a dark gold line right under the title, across the whole screen, strongest in the middle
    and gone at both edges.

    Measured on 1280x720 pictures of the game's menus: the capitals are 32 pixels tall, the line begins 3 pixels under
    them and is 3 thick. In the middle nine tenths of what lies behind is covered. The title starts at pixel 236 of 1280."""
    ROWS = (Row(3 / 32, 3 / 32, 0.9),)
    THINNEST = 2
    TITLE_STARTS = 236 / 1280
    COLOR = "#4c3c09"

    def _cover(self, along: float) -> float:
        return 1 - abs(along * 2 - 1)

    def _color(self) -> str:
        """The game's own gold; the theme's accent where the player chose other colors."""
        own = theme.colors(theme.DEFAULT_THEME)
        return self.COLOR if theme.current["accent"] == own["accent"] else theme.current["accent"]


class DoubleUnderline(MenuUnderline):
    """Big Red One's menus: two lines under the title, the lower one fainter, both fading out at their ends.

    Measured on a 1920x1080 picture of its profile page: the capitals are 40 pixels tall; the lines begin 23 and 32 pixels
    under them, are 4 thick, and cover nine and five tenths. They run from pixel 585 to 1335, the title starts at 727, and
    the last 60 pixels on each side fade. There they are black on paper; these pages are dark, so they get the theme's color."""
    ROWS = (Row(23 / 40, 4 / 40, 0.9), Row(32 / 40, 4 / 40, 0.5))
    TITLE_STARTS = 142 / 750
    FADES = 60 / 750

    def _cover(self, along: float) -> float:
        return max(0.0, min(1.0, along / self.FADES, (1 - along) / self.FADES))


class PaleUnderline(MenuUnderline):
    """Call of Duty 2's menus: a pale line under the title from one edge of the screen to the other, the same all along.

    Measured on 1280x720 pictures of its mission and options pages: the capitals are 22 pixels tall, the line begins 7
    pixels under them, is 3 thick and two thirds as bright as the letters. The title starts at pixel 228 of 1280."""
    ROWS = (Row(7 / 22, 3 / 22, 0.67),)
    TITLE_STARTS = 228 / 1280

    def _cover(self, along: float) -> float:
        return 1.0

    def _color(self) -> str:
        return theme.current["text"]
