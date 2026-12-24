"""[portable-1221] 2026-12-22 c3w/window_picture.py: the launcher's and the setup tool's windows show the picture that
the build took from the player's disc."""
from __future__ import annotations

import os
import sys
import tempfile
import tkinter as tk
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOL))

from c3w import packaging, window_picture  # noqa: E402
from c3w.pipeline import make_icon_png  # noqa: E402
from c3w.window_picture import WindowPicture  # noqa: E402


def disc_picture(width: int = 64, height: int = 64) -> bytes:
    """A picture with a different color in every pixel, as a disc's would hardly be: a mix-up shows."""
    pixels = bytearray()
    for y in range(height):
        for x in range(width):
            pixels += bytes((x * 4 % 256, y * 4 % 256, (x + y) % 256, 255))
    return packaging.Image(width, height, bytes(pixels)).to_png()


class RecordingWindow:
    """Takes the place of the Tk window: keeps what it is given."""

    def __init__(self, refuses: bool = False):
        self.refuses, self.calls = refuses, []

    def iconphoto(self, default, *images):
        if self.refuses:
            raise tk.TclError("can't use this picture")
        self.calls.append((default, list(images)))


class WindowPictureTests(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp(prefix="c3w window picture "))
        self.addCleanup(lambda: __import__("shutil").rmtree(self.folder, ignore_errors=True))
        self.window = RecordingWindow()
        self.picture = WindowPicture(self.window, make_photo=lambda png: png)

    def test_the_game_folders_picture_is_shown_on_every_window_at_each_size(self):
        png = disc_picture()
        (self.folder / "cod3.png").write_bytes(png)
        self.assertEqual(self.picture.show(str(self.folder)), "cod3.png")
        (default, images), = self.window.calls
        self.assertTrue(default)        # for the dialogs too, not only this window
        shown = [packaging.Image.from_png(image) for image in images]
        self.assertEqual([(i.width, i.height) for i in shown], [(64, 64), (48, 48), (32, 32), (16, 16)])
        disc = packaging.Image.from_png(png)
        self.assertEqual(shown[0].rgba, disc.rgba)
        self.assertEqual(shown[2].rgba, disc.resized(32).rgba)

    def test_before_a_build_the_tools_own_icon_is_shown(self):
        self.assertEqual(self.picture.show(str(self.folder)), WindowPicture.OWN_ICON)
        own = packaging.Image.from_png(make_icon_png())
        self.assertEqual(packaging.Image.from_png(self.window.calls[0][1][0]).rgba, own.resized(64).rgba)

    def test_the_picture_changes_when_a_build_ends_there(self):
        self.picture.show(str(self.folder))
        (self.folder / "cod3.png").write_bytes(disc_picture())
        self.assertEqual(self.picture.show(str(self.folder)), "cod3.png")
        self.assertEqual(len(self.window.calls), 2)
        self.picture.show(str(self.folder))
        self.assertEqual(len(self.window.calls), 2)     # nothing new: the window is left alone

    def test_a_damaged_picture_is_not_shown(self):
        (self.folder / "cod3.png").write_bytes(b"\x89PNG\r\n\x1a\nnot a picture")
        self.assertEqual(self.picture.show(str(self.folder)), WindowPicture.OWN_ICON)

    def test_no_output_folder_does_not_mean_the_folder_the_program_was_started_in(self):
        (self.folder / "cod3.png").write_bytes(disc_picture())
        before = os.getcwd()
        self.addCleanup(os.chdir, before)
        os.chdir(self.folder)
        for nothing in ("", "  "):
            self.assertEqual(self.picture.show(nothing), WindowPicture.OWN_ICON)

    def test_a_window_that_refuses_pictures_still_opens(self):
        self.assertEqual(WindowPicture(RecordingWindow(refuses=True), make_photo=lambda png: png)
                         .show(str(self.folder)), "")

    def test_a_real_hidden_window_takes_it(self):
        (self.folder / "cod3.png").write_bytes(disc_picture())
        try:
            root = tk.Tk()
        except tk.TclError as e:
            self.skipTest(f"no window can be opened here: {e}")
        self.addCleanup(root.destroy)
        root.withdraw()
        self.assertEqual(WindowPicture(root).show(str(self.folder)), "cod3.png")
        root.update_idletasks()

    def test_the_program_names_itself_only_on_windows(self):
        window_picture.name_this_program()     # nothing to do, and no error, on the other systems


if __name__ == "__main__":
    unittest.main()
