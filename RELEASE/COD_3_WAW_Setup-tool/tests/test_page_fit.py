"""Pages fit the window: texts wrap, fields get shorter, buttons take more rows, and all come back in a wide window."""
import tkinter.font as tkfont
import unittest
from tkinter import ttk

from window_case import WindowCase

from c3w import widgets
from c3w.page_fit import Look
from c3w.window_size import Area, Screens, WindowSize


class PageFitTests(WindowCase):
    LONG = "Nur die Dateien, die du auswählst, werden gelesen, und nichts davon wird verändert. " * 3

    def test_a_long_text_wraps_and_comes_back(self):
        page = self.page()
        label = ttk.Label(page.inner, text="Dieser Satz passt nur in ein breites Fenster auf eine einzige Zeile.")
        label.grid(sticky="w")
        self.resize(1200)
        one_line = label.winfo_height()
        self.resize(320)
        self.assertGreater(label.winfo_height(), one_line)
        self.assertFalse(page.hbar.winfo_ismapped())
        self.resize(1200)
        self.assertEqual(label.winfo_height(), one_line)

    def test_a_text_that_comes_later_finds_its_width_ready(self):
        page = self.page()
        status = widgets.hint(page.inner, "", wrap=640)
        status.grid(sticky="w")
        self.resize(420)
        status.configure(text=self.LONG)
        status.update_idletasks()                # before the page looks at itself again
        self.assertLessEqual(status.winfo_reqwidth(), 420)

    def test_a_text_is_measured_in_its_own_font(self):
        named = tkfont.Font(self.root, name="PageFitCase", family="DejaVu Sans", size=-31)
        label = ttk.Label(self.root, text="WORLD AT WAR", font="PageFitCase")
        measured = Look(self.root).text_width(label, "WORLD AT WAR")
        self.assertEqual(measured, named.measure("WORLD AT WAR"))
        named.configure(size=-47)                # the same font, not a copy of what it was
        self.assertEqual(Look(self.root).text_width(label, "WORLD AT WAR"), named.measure("WORLD AT WAR"))

    def test_a_long_checkbox_wraps_without_changing_another(self):
        page = self.page()
        long, short = (ttk.Checkbutton(page.inner, text=text) for text in (self.LONG, "Kurz"))
        for row, box in enumerate((long, short)):
            box.grid(row=row, sticky="w")
        self.resize(420)
        self.assertLessEqual(long.winfo_reqwidth(), 420)
        self.assertGreater(long.winfo_height(), 2 * short.winfo_height())
        self.assertEqual(str(short.cget("style")), "")

    def test_a_field_gets_shorter_beside_its_button(self):
        page = self.page()
        field = ttk.Combobox(page.inner, width=60, values=["a"])
        field.grid(row=0, column=0, sticky="w")
        button = ttk.Button(page.inner, text="Durchsuchen...")
        button.grid(row=0, column=1)
        self.resize(320)
        self.assertLess(int(field.cget("width")), 60)
        self.assertLessEqual(button.winfo_rootx() + button.winfo_width(), self.root.winfo_rootx() + 320)
        self.resize(900)
        self.assertEqual(int(field.cget("width")), 60)

    def test_the_label_column_gives_way_before_the_page_grows_sideways(self):
        page = self.page()
        ttk.Label(page.inner, text="Karte").grid(row=0, column=0, sticky="w")
        ttk.Button(page.inner, text="Durchsuchen...", width=20).grid(row=0, column=1)
        page.inner.columnconfigure(0, minsize=250)
        self.resize(300)
        self.assertFalse(page.hbar.winfo_ismapped())
        self.resize(900)
        self.assertEqual(int(page.inner.columnconfigure(0)["minsize"]), 250)

    def test_a_new_width_from_the_page_is_kept(self):
        page = self.page()
        field = ttk.Combobox(page.inner, width=60, values=["a"])
        field.grid()
        self.resize(320)
        widgets.fit_list_width(field, ["twenty letters a row"])
        self.resize(900)
        self.assertEqual(int(field.cget("width")), 22)

    def test_a_packed_row_of_buttons_takes_more_rows_and_comes_back(self):
        page = self.page()
        bar = ttk.Frame(page.inner)
        bar.grid(sticky="w")
        buttons = widgets.button_row(bar, [(f"Schaltfläche {i}", lambda: None, "") for i in range(6)])
        self.resize(400)
        self.assertGreater(len({button.winfo_rooty() for button in buttons}), 1)
        self.assertTrue(all(button.winfo_rootx() + button.winfo_width() <= self.root.winfo_rootx() + 400
                            for button in buttons))
        self.resize(1200)
        self.assertEqual(len({button.winfo_rooty() for button in buttons}), 1)

    def test_a_long_button_does_not_push_the_row_above_apart(self):
        bar = ttk.Frame(self.root)
        bar.pack()
        short, other, long = (ttk.Button(bar, text=text, width=0) for text in ("A", "B", "Eine lange Schaltfläche"))
        widgets.flow(bar, gap=4)
        self.settle()
        bar.c3w_flow.place(long.winfo_reqwidth())
        self.settle()
        self.assertGreater(long.winfo_rooty(), short.winfo_rooty())
        self.assertEqual(other.winfo_rootx() - short.winfo_rootx(), short.winfo_width() + widgets.px(4))

    def test_the_place_on_the_page_stays_when_the_window_changes(self):
        page = self.page()
        labels = [widgets.autowrap(ttk.Label(page.inner, text=self.LONG)) for _ in range(30)]
        for label in labels:
            label.grid(sticky="w", pady=6)
        self.resize(900)
        page.canvas.yview_moveto(0.5)
        self.settle(0.6)                 # the last resize is over

        def at_the_top():
            top = page.canvas.winfo_rooty()
            return next(number for number, label in enumerate(labels)
                        if label.winfo_rooty() + label.winfo_height() > top)
        before = at_the_top()
        for width in (700, 500, 380):
            self.resize(width)
        self.assertEqual(at_the_top(), before)


class WindowSizeTests(unittest.TestCase):
    def test_never_more_than_the_screen_has(self):
        self.assertEqual(WindowSize.that_fits((3000, 2000), Area(0, 0, 1280, 720)), "1216x633")
        self.assertEqual(WindowSize.that_fits((900, 600), Area(0, 0, 1280, 720)), "900x600")

    def test_last_times_size_follows_the_desktops_scaling(self):
        self.addCleanup(widgets.set_scale, widgets.ui_scale())
        widgets.set_scale(2.0)
        kept = WindowSize.to_save(2000, 1400)
        widgets.set_scale(1.0)
        self.assertEqual(WindowSize.saved(kept), (1000, 700))

    def test_an_older_or_broken_setting(self):
        self.assertEqual(WindowSize.saved({"ui_geometry": "900x600"}), (900, 600))
        for broken in ("", None, "900", "axb"):
            self.assertIsNone(WindowSize.saved({"ui_geometry": broken}))

    def test_each_monitor_is_a_screen_of_its_own(self):
        said = ("Monitors: 2\n 0: +*DP-1 2560/597x1440/336+0+0  DP-1\n"
                " 1: +HDMI-1 1920/527x1080/296+2560+180  HDMI-1\n")
        first, second = Screens.read(said)
        self.assertEqual(second, Area(2560, 180, 1920, 1080))
        self.assertTrue(second.holds(2600, 200) and not first.holds(2600, 200))


if __name__ == "__main__":
    unittest.main()
