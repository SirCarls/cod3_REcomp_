"""The page "Camos & gloves" of Call of Duty 3's tab: what the game has, and buttons to add and remove. What the
buttons do is in camos_gloves.py; this is only the window's part."""
from __future__ import annotations

import tkinter as tk
from pathlib import Path
from tkinter import filedialog, ttk
from typing import List, Type

from . import theme, widgets
from .camos_gloves import KINDS, Collection, WayToAdd
from .converters.asset_library import LibraryEntry
from .widgets import hint, px, section, tip


class CamosGlovesPage:
    def __init__(self, app, parent) -> None:
        """app: the window (gui.App). Its tasks, messages and output folder are what every page uses."""
        parent.columnconfigure(0, weight=1)
        header = widgets.page_header(parent, "Camos & gloves", "Camos for your guns and first-person arms, made from "
                                                               "your other Call of Duty games.", columns=1)
        guide = app._doc_path("docs/CONVERTERS.md")
        if guide is not None:
            widgets.link(header, "How it works", lambda: app._open_file(guide)).pack(side="right", anchor="n")
        # a section takes two rows: its heading and its body
        self._parts = [CollectionPart(app, parent, kind, 1 + 2 * number) for number, kind in enumerate(KINDS)]

    def refresh(self) -> None:
        """Shows what the game in the output folder has now, and which buttons can be used."""
        for part in self._parts:
            part.refresh()


class CollectionPart:
    """One kind of thing on the page: its list and its buttons."""
    LINES_SHOWN = 7

    def __init__(self, app, parent, kind: Type[Collection], row: int) -> None:
        self._app = app
        self._kind = kind
        self._entries: List[LibraryEntry] = []
        self._list_state: tuple = ()             # the game's list as it was when it was last read
        body = section(parent, kind.TITLE, row, columns=1)
        body.columnconfigure(0, weight=1)
        hint(body, kind.ABOUT).grid(row=0, column=0, sticky="w")
        self._buttons = self._make_buttons(body)
        self._why_not = tk.StringVar()
        self._why_not_label = hint(body, var=self._why_not, style="Warn.TLabel")
        self._why_not_label.grid(row=2, column=0, sticky="w", pady=(px(4), 0))
        self._list = self._make_list(body)
        self._remove_button = self._make_foot(body)
        self.refresh()

    # ------------------------------------------------------------------ the widgets
    def _make_buttons(self, body) -> List[ttk.Button]:
        row = ttk.Frame(body)
        row.grid(row=1, column=0, sticky="w", pady=(px(8), 0))
        buttons = [ttk.Button(row, text=way.button, command=lambda way=way: self._add(way)) for way in self._kind.WAYS]
        for button, way in zip(buttons, self._kind.WAYS):
            tip(button, way.help, reason=self._reason)
        widgets.flow(row, gap=6)
        return buttons

    def _make_list(self, body) -> tk.Listbox:
        frame = ttk.Frame(body)
        frame.grid(row=3, column=0, sticky="ew", pady=(px(8), 0))
        frame.columnconfigure(0, weight=1)
        box = tk.Listbox(frame, height=self.LINES_SHOWN, borderwidth=0, highlightthickness=1, activestyle="none",
                         exportselection=False, selectmode="extended")
        box.grid(row=0, column=0, sticky="nsew")
        theme.recolor(box)
        bar = ttk.Scrollbar(frame, orient="vertical", command=box.yview)
        bar.grid(row=0, column=1, sticky="ns")
        box.configure(yscrollcommand=bar.set)
        box.bind("<<ListboxSelect>>", lambda _event: self._update_remove_button())
        box.bind("<Delete>", lambda _event: self._remove())
        for keys in ("<Control-a>", "<Control-A>"):
            box.bind(keys, lambda _event: self._select_all())
        for wheel, lines in (("<Button-4>", -3), ("<Button-5>", 3), ("<MouseWheel>", 0)):
            box.bind(wheel, lambda event, lines=lines: self._turn_wheel(event, lines))
        return box

    def _make_foot(self, body) -> ttk.Button:
        """Under the list: how many there are, and Remove."""
        foot = ttk.Frame(body)
        foot.grid(row=4, column=0, sticky="ew", pady=(px(6), px(12)))
        foot.columnconfigure(0, weight=1)
        self._count = tk.StringVar()
        hint(foot, var=self._count).grid(row=0, column=0, sticky="w")
        button = ttk.Button(foot, text="Remove", command=self._remove)
        button.grid(row=0, column=1, sticky="e")
        tip(button, "Takes the chosen ones out of the game. The files they were made from stay as they are.",
            reason=lambda: self._reason() or ("" if self._list.curselection() else "Choose some in the list first."))
        return button

    def _turn_wheel(self, event, lines: int):
        """Over a list with more lines than it shows, the wheel turns the list and not the page as well."""
        if self._list.yview() == (0.0, 1.0):
            return None
        self._list.yview_scroll(lines or (-3 if event.delta > 0 else 3), "units")
        return "break"

    # ------------------------------------------------------------------ what it shows
    def refresh(self) -> None:
        collection = self._collection()
        # Only what the player has to do first stands on the page; a running job shows in the bottom bar.
        self._why_not.set(collection.why_not())
        if self._why_not.get():
            self._why_not_label.grid()
        else:
            self._why_not_label.grid_remove()
        for button in self._buttons:
            button.configure(state="disabled" if self._reason() else "normal")
        if collection.list_state() != self._list_state:
            self._list_state = collection.list_state()
            self._entries = collection.entries()
            self._list.delete(0, "end")
            self._list.insert("end", *(f"{entry.name}    ({entry.about})" for entry in self._entries))
        self._count.set(f"{collection.count(len(self._entries))} in the game." if self._entries
                        else f"No {self._kind.NAME} in the game yet.")
        self._update_remove_button()

    def _update_remove_button(self) -> None:
        usable = self._list.curselection() and not self._reason()
        self._remove_button.configure(state="normal" if usable else "disabled")

    def _select_all(self) -> str:
        self._list.selection_set(0, "end")
        self._update_remove_button()
        return "break"

    def _collection(self) -> Collection:
        return self._kind(self._app._out_path())

    def _reason(self) -> str:
        """Why the buttons are off; "" when they are on."""
        if self._app._job_running():
            return "A job is running: wait for it to finish, or cancel it."
        return self._collection().why_not()

    # ------------------------------------------------------------------ what the buttons do
    def _add(self, way: WayToAdd) -> None:
        picked = self._ask_for(way)
        if not picked:
            return
        app, collection = self._app, self._collection()
        app._start_task(f"Adding {self._kind.NAME}", lambda _runner: collection.add(picked, way, app.log, app.cancel),
                        actions=[("Show log", lambda: app.show_page("log"))])

    def _ask_for(self, way: WayToAdd) -> List[Path]:
        title = way.button.rstrip(".")
        if not way.files:
            folder = filedialog.askdirectory(title=title, parent=self._app.root, mustexist=True)
            return [Path(folder)] if folder else []
        patterns = " ".join(f"*{ending} *{ending.upper()}" for ending in way.endings)
        return [Path(file) for file in filedialog.askopenfilenames(title=title, parent=self._app.root,
                                                                   filetypes=[(way.files, patterns)])]

    def _remove(self) -> None:
        chosen = [self._entries[line] for line in self._list.curselection()]
        if not chosen or self._reason():
            return
        collection, ids = self._collection(), [entry.asset_id for entry in chosen]
        what = chosen[0].name if len(chosen) == 1 else collection.count(len(chosen))
        if not widgets.ask_yes_no(self._app.root, f"Remove {self._kind.NAME}",
                                  f"Remove {what} from the game?\nYour own files are not touched, so you can always "
                                  "add this again.", yes="Remove", no="Keep", danger=True):
            return
        self._app._start_task(f"Removing {self._kind.NAME}", lambda _runner: collection.remove(ids), actions=None)
