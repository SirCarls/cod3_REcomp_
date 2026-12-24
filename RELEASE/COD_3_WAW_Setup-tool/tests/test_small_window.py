"""The main window made as small as it lets itself be made: every page fits its width and shows something, every page's name can be
clicked, and the buttons under the page are level."""
import os
import tempfile
import time
import unittest
from unittest import mock

from window_case import WindowCase

from c3w import games, gui, scaling, theme
from c3w.small_window import SmallestWindow
from c3w.window_size import Area


class SmallestWindowTests(unittest.TestCase):
    def test_never_more_than_the_screen_has(self):
        self.assertEqual(SmallestWindow.on(Area(0, 0, 1920, 1080)), (600, 400))
        width, height = SmallestWindow.on(Area(0, 0, 500, 360))
        self.assertLess(width, 500)
        self.assertLess(height, 360)


class WholeWindow:
    """The setup tool's own window at one scaling of the desktop."""
    SCALE = 1.0
    LINES = 5                    # of text that a page shows at least

    def setUp(self):
        super().setUp()
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        folders = {name: home.name for name in ("HOME", "XDG_CONFIG_HOME", "APPDATA", "LOCALAPPDATA")}
        for change in (mock.patch.dict(os.environ, folders), mock.patch.object(gui.App, "_updates_on_start", lambda _: None)):
            change.start()
            self.addCleanup(change.stop)
        before = scaling.ui_scale()
        self.addCleanup(lambda: scaling.set_scale(before))
        scaling.set_scale(self.SCALE)
        self.root.tk.call("tk", "scaling", 96 * self.SCALE / 72)
        theme.setup_fonts(self.root)
        self.app = gui.App(self.root, False)
        self.resize(*self.root.minsize())

    def _wait(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.root.update()

    def test_every_page(self):
        import tkinter.font as tkfont
        line = tkfont.nametofont("TkDefaultFont", root=self.root).metrics("linespace")
        for game in games.GAME_ORDER:
            self.app.show_game(game)
            for page in self.app.page_lists[game]:
                self.app.show_page(page)
                self._wait(0.3)
                shown = self.app.pages[page]["scroll"]
                with self.subTest(game=game, page=page):
                    self.assertFalse(shown.hbar.winfo_ismapped(), "a sideways bar")
                    self.assertGreaterEqual(shown.canvas.winfo_height(), self.LINES * line)
            with self.subTest(game=game):
                self._page_names_are_whole(game)
                self._buttons_are_level(game)

    def _page_names_are_whole(self, game):
        last = self.app.nav_items[(game, self.app.page_lists[game][-1])][0]
        self.assertLessEqual(last.winfo_rooty() + last.winfo_height(), self.root.winfo_rooty() + self.root.winfo_height())
        self.assertGreaterEqual(last.winfo_height(), last.winfo_reqheight())

    def _buttons_are_level(self, game):
        buttons = [*self.app.action_frames[game].winfo_children(), self.app.btn_cancel]
        self.assertEqual(len({button.winfo_height() for button in buttons}), 1)
        first = buttons[0].winfo_rooty()
        for button in buttons[1:]:
            below = button.winfo_rooty() - first
            self.assertTrue(below == 0 or below >= button.winfo_height(), f"{button.cget('text')} is {below} px lower")


class AtTheUsualSizeTests(WholeWindow, WindowCase):
    pass


class AtOneAndAHalfTests(WholeWindow, WindowCase):
    SCALE = 1.5


class AtTwiceTheSizeTests(WholeWindow, WindowCase):
    SCALE = 2.0


if __name__ == "__main__":
    unittest.main()
