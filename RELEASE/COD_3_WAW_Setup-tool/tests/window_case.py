"""A window for the tests that need one. Skipped where no display is."""
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import theme, widgets  # noqa: E402


class WindowCase(unittest.TestCase):
    SIZE = "700x500"

    def setUp(self):
        import tkinter as tk
        try:
            self.root = tk.Tk()
        except tk.TclError as error:
            self.skipTest(f"no display: {error}")
        self.addCleanup(self.root.destroy)
        theme.setup_fonts(self.root)
        theme.apply(self.root, theme.DEFAULT_THEME)
        self.root.geometry(self.SIZE + "+0+0")

    def page(self):
        page = widgets.ScrollFrame(self.root)
        page.pack(fill="both", expand=True)
        page.inner.columnconfigure(0, weight=1)
        self.settle()
        return page

    def settle(self, seconds=0.1):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.root.update()

    def resize(self, width, height=500):
        self.root.geometry(f"{width}x{height}")
        self.settle(0.3)
