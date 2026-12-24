"""The big title in a game's header: its letters and the line under it keep their places on every system."""
import tkinter as tk
import tkinter.font as tkfont
import unittest

from window_case import WindowCase

from c3w import fonts, games, gui_art, theme
from c3w.menu_lettering import MenuLetterings
from c3w.title_marks import TitleMark


class RememberingMark(TitleMark):
    """Draws nothing, and remembers where it would go."""

    def __init__(self, own: TitleMark) -> None:
        self._own = own
        self.title = None

    def depth(self, capital: float, header_height: float) -> float:
        return self._own.depth(capital, header_height)

    def draw_in_header(self, canvas, title, color: str) -> None:
        self.title = title


class TallLinesCanvas(tk.Canvas):
    """Says that every text begins above the header, as Windows can: a font's line is taller there than on Linux."""

    def bbox(self, *items):
        left, _top, right, bottom = super().bbox(*items)
        return left, -16, right, bottom


class HeaderTitleTests(WindowCase):
    def setUp(self):
        super().setUp()
        self.canvas = TallLinesCanvas(self.root, highlightthickness=0)
        self.canvas.pack()
        self.titles = fonts.TitleFonts(self.root, MenuLetterings.SHARED.fonts,
                                       {game: own.fonts for game, own in MenuLetterings.BY_GAME.items()},
                                       fonts.FontFace(theme.ui_family(self.root), "bold"))

    def _draw(self, game: str, height: int) -> TitleMark:
        mark = RememberingMark(MenuLetterings.of_game(game).mark)
        self.canvas.configure(width=1100, height=height)
        self.root.update()
        gui_art.draw_hero(self.canvas, game, games.game(game).wordmark, "Tagline", theme.colors(theme.DEFAULT_THEME),
                          self.titles.of_game(game), theme.ui_family(self.root), mark)
        return mark

    def _feet(self) -> list:
        """The height at which the letters of each text stand."""
        texts = [item for item in self.canvas.find_all() if self.canvas.type(item) == "text"]
        return [self.canvas.coords(item)[1]
                - tkfont.Font(font=self.canvas.itemcget(item, "font")).metrics("descent") for item in texts]

    def test_the_line_is_measured_from_where_the_letters_stand(self):
        for game in games.GAME_ORDER:
            for height in (60, 107, 214):
                with self.subTest(game=game, height=height):
                    title = self._draw(game, height).title
                    self.assertTrue(any(abs(foot - title.baseline) < 0.6 for foot in self._feet()), title.baseline)

    def test_the_letters_stay_inside_the_header(self):
        for game in games.GAME_ORDER:
            for height in (60, 107, 214):
                title = self._draw(game, height).title
                self.assertGreater(title.baseline - 1.25 * 1.08 * title.capital, 0, (game, height))


if __name__ == "__main__":
    unittest.main()
