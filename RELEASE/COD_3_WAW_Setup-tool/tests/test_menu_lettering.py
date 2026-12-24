"""The titles written as in each game's own menus: capitals, and Call of Duty 3's gold line under them."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import fonts, games, theme  # noqa: E402
from c3w.menu_lettering import MenuLettering, MenuLetterings  # noqa: E402
from c3w.title_marks import DoubleUnderline, GoldUnderline, MenuUnderline, PaleUnderline, TitlePlace  # noqa: E402


class LetteringTests(unittest.TestCase):
    def test_titles_are_in_capitals_only_where_the_menus_are(self):
        self.assertEqual(MenuLetterings.of_game("cod3").written("Camos & gloves"), "CAMOS & GLOVES")
        self.assertEqual(MenuLetterings.of_game("bro").written("Set up"), "Set up")    # its page says "Profile Manager"

    def test_the_games_whose_menus_have_lines(self):
        self.assertEqual([game for game in games.GAME_ORDER
                          if isinstance(MenuLetterings.of_game(game).mark, MenuUnderline)], ["cod3", "bro", "cod2"])

    def test_a_game_without_a_pick_has_the_shared_lettering(self):
        self.assertIs(MenuLetterings.of_game("coduo"), MenuLetterings.SHARED)


class LanguageTests(unittest.TestCase):
    """The letters of the languages these games came out in, besides A to Z."""
    LETTERS = {"German": "äöüß", "French": "àâæçéèêëîïôœùûüÿ", "Spanish": "áéíñóúü¿¡", "Italian": "àèéìòù",
               "Polish": "ąćęłńóśźż", "Czech": "áčďéěíňóřšťúůýž"}
    LIST_OF_TABLES = 700             # bytes at a font file's start; more than any of ours needs for it
    RUSSIAN = "абвгдеёжзийклмнопрстуфхцчшщъыьэюя"

    def test_every_page_has_a_font_with_them(self):
        for lettering in (MenuLetterings.SHARED, *MenuLetterings.BY_GAME.values()):
            for language, letters in self.LETTERS.items():
                both = letters + letters.replace("ß", "").upper()
                self.assertTrue(any(font.has(both) for font in lettering.fonts), (lettering.font.family, language))

    def test_a_games_own_font_has_the_languages_of_most_discs(self):
        for lettering in MenuLetterings.BY_GAME.values():
            for language in ("German", "French", "Spanish", "Italian"):
                letters = self.LETTERS[language]
                both = letters + letters.replace("ß", "").upper()
                self.assertEqual(fonts.FontFile(lettering.font.path).lacks(both), "", (lettering.font.family, language))

    def test_every_title_font_keeps_its_letters_widths(self):
        """A font that says nothing about hints is measured with other widths than it is drawn with (Wine)."""
        for path in sorted(fonts.ShippedFont.FOLDER.rglob("*.ttf")):
            with self.subTest(path.name):
                self.assertIn(b"prep", path.read_bytes()[:self.LIST_OF_TABLES])

    def test_russian_has_a_font_on_every_page(self):
        both = self.RUSSIAN + self.RUSSIAN.upper()
        for lettering in (MenuLetterings.SHARED, *MenuLetterings.BY_GAME.values()):
            self.assertTrue(any(font.has(both) for font in lettering.fonts), lettering.font.family)

    def test_missing_letters_are_noticed(self):
        self.assertEqual(fonts.FontFile(MenuLetterings.SHARED.font.path).lacks("AдBй"), "дй")


class WindowTests(unittest.TestCase):
    def setUp(self):
        import tkinter as tk
        try:
            self.root = tk.Tk()
        except tk.TclError as error:
            self.skipTest(f"no display: {error}")
        self.addCleanup(self.root.destroy)
        theme.setup_fonts(self.root)
        theme.apply(self.root, theme.DEFAULT_THEME)
        self.root.geometry("1280x400")


class FallbackTests(WindowTests):
    def _titles(self, letters):
        return fonts.TitleFonts(self.root, MenuLetterings.SHARED.fonts,
                                {game: own.fonts for game, own in MenuLetterings.BY_GAME.items()},
                                fonts.FontFace("Plain", "bold"), letters)

    def test_a_language_the_font_lacks_changes_the_whole_title(self):
        titles = self._titles(LanguageTests.RUSSIAN)
        if titles.shared.family == "Plain":
            self.skipTest("this system takes no fonts from a program")
        self.assertEqual((titles.shared.family, titles.of_game("cod3").family, titles.of_game("cod4").family),
                         ("Jost", "Ysabeau", "Setup Menu Sans"))

    def test_a_language_none_of_them_has(self):
        self.assertEqual(self._titles("日本語").of_game("waw").family, "Plain")


class UnderlineTests(WindowTests):
    def setUp(self):
        super().setUp()
        import tkinter as tk
        self.canvas = tk.Canvas(self.root, background="#19170f", highlightthickness=0)
        self.canvas.pack(fill="both", expand=True)
        self.root.update()

    def _pieces(self):
        """(left, top, bottom, color) of every piece, from left to right."""
        found = []
        for item in self.canvas.find_withtag("all"):
            left, top, _, bottom = self.canvas.coords(item)
            found.append((left, top, bottom, self.canvas.itemcget(item, "fill")))
        return sorted(found)

    def test_it_is_the_menus_line_at_the_menus_size(self):
        # The menu at 1280x720: the title at pixel 236, 32 pixel capitals that end at 177, the line on 180 to 182.
        GoldUnderline().draw_in_header(self.canvas, TitlePlace(236, 456, 177, 32), "#ffffff")
        pieces = self._pieces()
        self.assertEqual({piece[1:3] for piece in pieces}, {(180.0, 183.0)})
        brightness = [theme.luminance(piece[3]) for piece in pieces]
        self.assertAlmostEqual(pieces[brightness.index(max(brightness))][0], 640, delta=24)
        red, green, blue = theme.parse(pieces[len(pieces) // 2][3])
        for measured, drawn in zip((76, 61, 10), (red, green, blue)):
            self.assertAlmostEqual(measured, drawn, delta=10)
        self.assertEqual(pieces[0][3], "#19170f")           # gone at the edge

    def test_big_red_ones_two_lines_at_the_menus_size(self):
        # Its profile page at 1920x1080: 40 pixel capitals that end at 244, the lines on 267 to 270 and 276 to 279.
        DoubleUnderline().draw_in_header(self.canvas, TitlePlace(100, 540, 244, 40), "#ffffff")
        pieces = self._pieces()
        self.assertEqual({piece[1:3] for piece in pieces}, {(267.0, 271.0), (276.0, 280.0)})
        middle = {piece[1]: theme.luminance(piece[3]) for piece in pieces[:len(pieces) // 2]}
        self.assertGreater(middle[267.0], middle[276.0])     # the lower one is fainter

    def test_call_of_duty_2s_line_at_the_menus_size(self):
        # Its mission page at 1280x720: 22 pixel capitals that end at 89, the line on 96 to 98, as bright at both edges.
        PaleUnderline().draw_in_header(self.canvas, TitlePlace(228, 500, 89, 22), "#ffffff")
        pieces = self._pieces()
        self.assertEqual({piece[1:3] for piece in pieces}, {(96.0, 99.0)})
        self.assertEqual(len({piece[3] for piece in pieces}), 1)

    def test_it_takes_the_color_of_what_it_crosses(self):
        self.canvas.create_rectangle(1200, 0, 1280, 400, fill="#804020", outline="")
        GoldUnderline().draw(self.canvas, 100, 236, 32)
        last = max(self.canvas.find_overlapping(1277, 101, 1277, 101))
        for there, drawn in zip(theme.parse("#804020"), theme.parse(self.canvas.itemcget(last, "fill"))):
            self.assertAlmostEqual(there, drawn, delta=6)


class PageTitleTests(WindowTests):
    def setUp(self):
        super().setUp()
        from tkinter import ttk
        from c3w import widgets
        page = ttk.Frame(self.root)
        page.pack(fill="both", expand=True)
        page.columnconfigure(0, weight=1)
        self.head = widgets.page_header(page, "Set up", "What this page does.")
        self.button = ttk.Button(self.head, text="Open")
        self.button.pack(side="right")
        self.title = page.c3w_page_title
        self.face = fonts.FontFace(theme.ui_family(self.root), "bold")
        self.root.update()

    def _show(self, lettering: MenuLettering) -> None:
        self.title.show(lettering, self.face)
        self.root.update()

    def test_the_line_comes_and_goes_with_the_game(self):
        self._show(MenuLetterings.of_game("cod3"))
        self.assertEqual(self.title._label.cget("text"), "SET UP")
        self.assertTrue(self.title._line.winfo_ismapped())
        self.assertGreater(self.title._line.winfo_width(), self.head.winfo_width() * 0.9)
        self._show(MenuLetterings.of_game("coduo"))
        self.assertEqual(self.title._label.cget("text"), "Set up")
        self.assertFalse(self.title._line.winfo_ismapped())

    def test_buttons_stay_in_front_of_the_line(self):
        self._show(MenuLetterings.of_game("cod3"))
        siblings = [str(child) for child in self.root.tk.splitlist(self.root.tk.call("winfo", "children", self.head))]
        self.assertLess(siblings.index(str(self.title._line)), siblings.index(str(self.button)))

    def test_the_lines_never_touch_the_text_below(self):
        for game in ("cod3", "bro", "cod2"):
            self._show(MenuLetterings.of_game(game))
            lines = self.title._line
            self.assertLessEqual(lines.winfo_rooty() + lines.winfo_height(),
                                 self.title.winfo_rooty() + self.title.winfo_height() + 2, game)

    def test_the_line_takes_no_room_from_the_text(self):
        self.assertLessEqual(self.title._line.winfo_reqwidth(), 1)


if __name__ == "__main__":
    unittest.main()
