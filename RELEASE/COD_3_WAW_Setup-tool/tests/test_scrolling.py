"""What a turn of the wheel moves, the keys that scroll, and the lists drop-downs open."""
import tkinter as tk
import unittest
from tkinter import ttk
from unittest import mock

from window_case import WindowCase

from c3w import widgets
from c3w.drop_down import DropDownList
from c3w.scrolling import WheelTarget, WindowScrolling


class ScrollingTests(WindowCase):
    def setUp(self):
        super().setUp()
        self.long_page = self.page()
        self.field = ttk.Combobox(self.long_page.inner, values=[f"Choice {i}" for i in range(30)], state="readonly")
        self.number = ttk.Spinbox(self.long_page.inner, from_=1, to=9)
        self.list = tk.Listbox(self.long_page.inner, height=4)
        self.last = ttk.Entry(self.long_page.inner)
        for row, widget in enumerate((self.field, self.number, self.list, self.last)):
            widget.grid(row=row, pady=(0, 400))
        self.field.current(3)
        self.number.set(5)
        self.long_page.relayout()
        self.settle()
        self.scrolling = WindowScrolling.of(self.root)

    def _page_top(self):
        return self.long_page.canvas.canvasy(0)

    def _wheel(self, widget, notches=1):
        """As Windows and Tk 9 report it."""
        widget.event_generate("<MouseWheel>", delta=int(-notches * WindowScrolling.NOTCH))
        self.settle(0.03)

    def test_over_a_closed_field_the_page_moves_and_the_value_stays(self):
        for field in (self.field, self.number):
            before, value = self._page_top(), field.get()
            self._wheel(field)
            self.assertEqual(self._page_top() - before, widgets.px(WheelTarget.PAGE))
            self.assertEqual(field.get(), value)

    def test_the_old_wheel_buttons_of_linux(self):
        self.field.event_generate("<Button-5>")
        self.settle(0.03)
        self.assertEqual(self._page_top(), widgets.px(WheelTarget.PAGE))

    def test_a_touchpads_small_turns_add_up(self):
        for _ in range(8):
            self._wheel(self.field, 1 / 8)
        self.assertEqual(self._page_top(), widgets.px(WheelTarget.PAGE))

    def test_a_list_with_more_than_it_shows_moves_alone(self):
        for number in range(20):
            self.list.insert("end", number)
        self.settle()
        self._wheel(self.list)
        self.assertEqual(self.list.index("@0,0"), WheelTarget.LINES)
        self.assertEqual(self._page_top(), 0)

    def test_over_a_short_list_the_page_moves(self):
        self.list.insert("end", "only one")
        self._wheel(self.list)
        self.assertGreater(self._page_top(), 0)

    def test_with_an_open_drop_down_only_its_list_moves(self):
        self.root.tk.call("ttk::combobox::Post", self.field)
        self.settle(0.2)
        opened = f"{self.field}.popdown.f.l"
        self.assertTrue(DropDownList.is_open(self.root))
        self.root.tk.call(opened, "yview", "moveto", 0)
        self.scrolling.turn(opened, "y", 1)
        self.assertEqual(int(self.root.tk.call(opened, "index", "@0,0")), WheelTarget.LINES)
        self.scrolling.turn(self.number, "y", 1)
        self.assertEqual(self._page_top(), 0)
        self.root.tk.call("ttk::combobox::Unpost", self.field)

    def test_the_keys(self):
        self.root.focus_force()
        for key, moved in (("<Next>", True), ("<Home>", False), ("<Down>", True), ("<Up>", False), ("<End>", True)):
            self.root.event_generate(key)
            self.settle(0.03)
            self.assertEqual(self._page_top() > 0, moved, key)

    def test_the_arrows_stay_with_the_field_that_has_the_focus(self):
        self.number.focus_force()
        self.number.event_generate("<Up>")
        self.settle(0.03)
        self.assertEqual(self._page_top(), 0)

    def test_tab_brings_what_it_reaches_into_view(self):
        self.list.focus_force()
        self.settle()
        self.list.event_generate("<Tab>")
        self.settle(0.05)
        top = self.last.winfo_rooty() - self.long_page.canvas.winfo_rooty()
        self.assertTrue(0 <= top < self.long_page.canvas.winfo_height(), top)


class DropDownTests(WindowCase):
    def _opened(self, combo):
        self.root.tk.call("ttk::combobox::Post", combo)
        self.settle(0.2)
        window = f"{combo}.popdown"
        left, width = (int(self.root.tk.call("winfo", what, window)) for what in ("rootx", "width"))
        list_width = int(self.root.tk.call("winfo", "width", window + ".f.l"))
        self.root.tk.call("ttk::combobox::Unpost", combo)
        return left, width, list_width

    def test_a_short_field_opens_a_list_that_shows_every_choice_whole(self):
        import tkinter.font as tkfont
        choices = ["Kurz", "Native Auflösung: das Spiel zeichnet jeden Bildpunkt selbst"] + ["x"] * 20
        combo = ttk.Combobox(self.root, values=choices, width=10)
        combo.pack(anchor="w")
        DropDownList.of(combo)
        self.settle()
        self.assertGreaterEqual(self._opened(combo)[2],
                                tkfont.nametofont("TkDefaultFont", root=self.root).measure(choices[1]))

    def test_at_the_screens_edge_the_list_moves_inwards(self):
        combo = ttk.Combobox(self.root, values=["Eine Auswahl, die länger als ihr Feld ist"], width=8)
        combo.pack(anchor="w")
        self.settle()
        edge = combo.winfo_rootx() + combo.winfo_width() + 5
        with mock.patch.object(DropDownList, "_screen_right", return_value=edge):
            DropDownList.of(combo)
            left, width, _ = self._opened(combo)
        self.assertLessEqual(left + width, edge)


if __name__ == "__main__":
    unittest.main()
