"""Dark BO3-Mod-Tools / CoD3 Radiant UI theme constants & Tkinter helpers."""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Optional


BG_DARK = "#171A1F"
BG_PANEL = "#1F242C"
BG_INPUT = "#282E38"
BG_HEADER = "#121519"
FG_TEXT = "#E5E9F0"
FG_MUTED = "#9AA4B2"
ACCENT = "#D9822B"
ACCENT_HOVER = "#EA9640"
VIEWPORT_BG = "#14181E"
GRID_MINOR = "#232933"
GRID_MAJOR = "#323B49"
ENTITY_COLOR = "#5BC0BE"
LIGHT_COLOR = "#F4D35E"
SELECTED_COLOR = "#FF6B35"
BRUSH_FILL = "#3A506B"
BRUSH_EDGE = "#8FB3D9"


def apply_dark_theme(root: tk.Misc) -> None:
    """Configure ttk styles for a cohesive dark CoD3 Mod Tools appearance."""
    style = ttk.Style(root)
    try:
        style.theme_use("clam")
    except tk.TclError:
        pass

    root.configure(background=BG_DARK)  # type: ignore[call-arg]
    style.configure(".", background=BG_PANEL, foreground=FG_TEXT, fieldbackground=BG_INPUT, borderwidth=1)
    style.configure("TFrame", background=BG_PANEL)
    style.configure("Dark.TFrame", background=BG_DARK)
    style.configure("Header.TFrame", background=BG_HEADER)
    style.configure("Status.TFrame", background=BG_HEADER)
    style.configure("TLabelframe", background=BG_PANEL, foreground=FG_TEXT, bordercolor=GRID_MAJOR)
    style.configure("TLabelframe.Label", background=BG_PANEL, foreground=ACCENT, font=("TkDefaultFont", 9, "bold"))
    style.configure("TRadiobutton", background=BG_PANEL, foreground=FG_TEXT)
    style.configure("TLabel", background=BG_PANEL, foreground=FG_TEXT)
    style.configure("Muted.TLabel", background=BG_PANEL, foreground=FG_MUTED)
    style.configure("Status.TLabel", background=BG_HEADER, foreground=FG_TEXT, font=("TkDefaultFont", 9))
    style.configure("Header.TLabel", background=BG_HEADER, foreground=ACCENT, font=("TkDefaultFont", 11, "bold"))
    style.configure("TButton", background=BG_INPUT, foreground=FG_TEXT, padding=(8, 4))
    style.map("TButton", background=[("active", "#363E4B")])
    style.configure("Accent.TButton", background=ACCENT, foreground="#111111", font=("TkDefaultFont", 9, "bold"), padding=(10, 5))
    style.map("Accent.TButton", background=[("active", ACCENT_HOVER)])
    style.configure("Treeview", background=BG_DARK, fieldbackground=BG_DARK, foreground=FG_TEXT, rowheight=22)
    style.configure("Treeview.Heading", background=BG_HEADER, foreground=FG_TEXT)
    style.map("Treeview", background=[("selected", ACCENT)], foreground=[("selected", "#111111")])
    style.configure("TNotebook", background=BG_DARK, tabmargins=2)
    style.configure("TNotebook.Tab", background=BG_INPUT, foreground=FG_MUTED, padding=(10, 4))
    style.map("TNotebook.Tab", background=[("selected", BG_PANEL)], foreground=[("selected", ACCENT)])
    style.configure("TEntry", fieldbackground=BG_INPUT, foreground=FG_TEXT, insertcolor=FG_TEXT)
    style.configure("TCombobox", fieldbackground=BG_INPUT, foreground=FG_TEXT)
    style.configure("TCheckbutton", background=BG_PANEL, foreground=FG_TEXT)
    style.configure("TSeparator", background=GRID_MAJOR)


class ToolTip:
    """Lightweight OOP hover tooltip card for Tkinter/ttk controls."""

    def __init__(self, widget: tk.Misc, text: str, delay_ms: int = 380) -> None:
        self.widget = widget
        self.text = text
        self.delay_ms = delay_ms
        self._after_id: Optional[str] = None
        self._tip_win: Optional[tk.Toplevel] = None
        widget.bind("<Enter>", self._on_enter, add="+")
        widget.bind("<Leave>", self._on_leave, add="+")
        widget.bind("<ButtonPress>", self._on_leave, add="+")

    def _on_enter(self, _evt=None) -> None:
        self._cancel()
        self._after_id = self.widget.after(self.delay_ms, self._show)

    def _on_leave(self, _evt=None) -> None:
        self._cancel()
        if self._tip_win is not None:
            try:
                self._tip_win.destroy()
            except tk.TclError:
                pass
            self._tip_win = None

    def _cancel(self) -> None:
        if self._after_id is not None:
            try:
                self.widget.after_cancel(self._after_id)
            except tk.TclError:
                pass
            self._after_id = None

    def _show(self) -> None:
        if self._tip_win is not None or not self.text:
            return
        try:
            x = self.widget.winfo_rootx() + 14
            y = self.widget.winfo_rooty() + self.widget.winfo_height() + 6
        except tk.TclError:
            return
        win = tk.Toplevel(self.widget)
        win.wm_overrideredirect(True)
        win.wm_geometry(f"+{x}+{y}")
        lbl = tk.Label(
            win,
            text=self.text,
            background=BG_HEADER,
            foreground=FG_TEXT,
            relief="solid",
            borderwidth=1,
            padx=8,
            pady=4,
            justify="left",
            font=("TkDefaultFont", 8),
        )
        lbl.pack()
        self._tip_win = win


def attach_tooltip(widget: tk.Misc, text: str) -> ToolTip:
    """Attach a hover tooltip card cleanly to any button, label, or entry."""
    return ToolTip(widget, text)
