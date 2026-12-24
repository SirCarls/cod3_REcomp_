"""The page "Camos & gloves" of Call of Duty 3's tab: the pool of places to take them from (gui_camos_pool.py), what
the tool isn't sure about, what the game has, and packs to begin with. What the buttons do is in camos_gloves.py; this
is only the window's part."""
from __future__ import annotations

import tkinter as tk
import webbrowser
from pathlib import Path
from tkinter import ttk
from typing import Callable, Dict, List, Optional, Type

from . import theme, widgets
from .camos_gloves import KINDS, Collection, TestedPacks, Unsure
from .gui_camos_pool import PoolPart
from .converters.asset_library import LibraryEntry
from .converters.unsure_shelf import UnsureThing
from .widgets import hint, px, section, tip


class CamosGlovesPage:
    """The setup tool's page "Camos & gloves": puts its parts below each other and runs their jobs."""

    def __init__(self, app, parent, lazy: bool = False) -> None:
        """app: the window (gui.App). Its tasks, messages and output folder are what every page uses."""
        parent.columnconfigure(0, weight=1)
        header = widgets.page_header(parent, "Camos & gloves", "Camos for your guns and first-person arms, made from "
                                                               "your other Call of Duty games.", columns=1)
        guide = app._doc_path("docs/CONVERTERS.md")
        if guide is not None:
            widgets.link(header, "How it works", lambda: app._open_file(guide)).pack(side="right", anchor="n")
        # a section takes two rows: its heading and its body
        self._parts: List[PagePart] = [PoolPart(app, parent, 1, lazy=lazy), UnsurePart(app, parent, 3, lazy=lazy)]
        self._parts += [CollectionPart(app, parent, kind, 5 + 2 * number, lazy=lazy)
                        for number, kind in enumerate(KINDS)]
        TestedPacksPart(parent, 5 + 2 * len(KINDS))

    def refresh(self) -> None:
        """Shows what the game in the output folder has now, and which buttons can be used."""
        for part in self._parts:
            part.refresh()

    def update_buttons(self) -> None:
        """Updates button enabled/disabled states without reading from disk."""
        for part in self._parts:
            part.update_buttons()


class ListBox:
    """A list with a bar beside it, in which several lines can be chosen."""

    def __init__(self, body, row: int, lines: int, on_choice: Callable[[], None],
                 on_delete: Callable[[], None]) -> None:
        frame = ttk.Frame(body)
        frame.grid(row=row, column=0, sticky="ew", pady=(px(8), 0))
        frame.columnconfigure(0, weight=1)
        self._box = tk.Listbox(frame, height=lines, borderwidth=0, highlightthickness=1, activestyle="none",
                               exportselection=False, selectmode="extended")
        self._box.grid(row=0, column=0, sticky="nsew")
        self._on_choice = on_choice
        theme.recolor(self._box)
        bar = ttk.Scrollbar(frame, orient="vertical", command=self._box.yview)
        bar.grid(row=0, column=1, sticky="ns")
        self._box.configure(yscrollcommand=bar.set)
        self._box.bind("<<ListboxSelect>>", lambda _event: on_choice())
        self._box.bind("<Delete>", lambda _event: on_delete())
        for keys in ("<Control-a>", "<Control-A>"):
            self._box.bind(keys, lambda _event: self._select_all())

    def show(self, lines: List[str]) -> None:
        self._box.delete(0, "end")
        self._box.insert("end", *lines)

    def chosen(self) -> List[int]:
        return list(self._box.curselection())

    def _select_all(self) -> str:
        self._box.selection_set(0, "end")
        self._on_choice()
        return "break"


class PagePart:
    """What the parts of the page have in common: they stand still while a job runs."""

    def __init__(self, app) -> None:
        self._app = app

    def refresh(self) -> None:
        raise NotImplementedError

    def update_buttons(self) -> None:
        raise NotImplementedError

    def _busy(self) -> str:
        return "A job is running: wait for it to finish, or cancel it." if self._app._job_running() else ""

    @staticmethod
    def _switch(button: ttk.Button, is_on: bool) -> None:
        button.configure(state="normal" if is_on else "disabled")


class PictureList:
    """A list with a small picture in front of each thing, in which several can be chosen."""
    STYLE = "Pictures.Treeview"
    PICTURE_SIDE = 64
    MOST_PICTURES = 200                                  # kept; there can be thousands of things
    ASKS_WIDTH = 420

    def __init__(self, body, lines: int, on_choice: Callable[[], None]) -> None:
        self.frame = ttk.Frame(body)
        self.frame.columnconfigure(0, weight=1)
        self.frame.rowconfigure(0, weight=1)
        row_height = max(self.PICTURE_SIDE + px(8), 3 * theme._linespace(body) + px(12))
        ttk.Style(body).configure(self.STYLE, rowheight=row_height)
        self._tree = ttk.Treeview(self.frame, height=lines, style=self.STYLE, columns=("details",),
                                  show="tree headings", selectmode="extended")
        self._tree.heading("#0", text="Item", anchor="w")
        self._tree.heading("details", text="Details", anchor="w")
        self._tree.column("#0", width=px(240), minwidth=px(140), stretch=True)
        self._tree.column("details", width=px(340), minwidth=px(180), stretch=True)
        self._tree.grid(row=0, column=0, sticky="nsew")
        self._bar = ttk.Scrollbar(self.frame, orient="vertical", command=self._tree.yview)
        self._bar.grid(row=0, column=1, sticky="ns")
        self._tree.configure(yscrollcommand=self._moved)
        self.frame.configure(width=px(self.ASKS_WIDTH), height=lines * row_height + px(28))
        self.frame.grid_propagate(False)
        self._pic_pending: Optional[str] = None
        self._shown_images: Dict[str, object] = {}       # row iid -> currently assigned PhotoImage or ""
        self._tree.bind("<<TreeviewSelect>>", lambda _event: on_choice())
        self._tree.bind("<Configure>", lambda _event: self._schedule_pictures())
        self.frame.bind("<Destroy>", self._on_destroy)
        for keys in ("<Control-a>", "<Control-A>"):
            self._tree.bind(keys, lambda _event: self._select_all(on_choice))
        self._id_by_row: Dict[str, str] = {}             # internal row iid -> asset_id (avoids shelf collisions)
        self._pictures_of: Dict[str, Path] = {}          # internal row iid -> picture path
        self._cache: Dict[Path, tk.PhotoImage] = {}      # LRU-bounded across searches; cleared on list change

    def _on_destroy(self, event) -> None:
        if event.widget is self.frame and self._pic_pending is not None:
            try:
                self.frame.after_cancel(self._pic_pending)
            except tk.TclError:
                pass
            self._pic_pending = None

    def _select_all(self, on_choice: Callable[[], None]) -> str:
        self._tree.selection_set(self._tree.get_children())
        on_choice()
        return "break"

    def clear_cache(self) -> None:
        self._cache.clear()
        self._shown_images.clear()

    def show(self, things: List[UnsureThing]) -> None:
        self._tree.delete(*self._tree.get_children())
        self._id_by_row.clear()
        self._pictures_of.clear()
        self._shown_images.clear()
        for index, thing in enumerate(things):
            row = f"u{index}"
            self._tree.insert("", "end", iid=row, text=f" {thing.name}", values=(f"{thing.about}\n{thing.why}",))
            self._id_by_row[row] = thing.asset_id
            if thing.picture is not None:
                self._pictures_of[row] = thing.picture
        self._tree.yview_moveto(0)
        self._schedule_pictures()

    def _moved(self, first: str, last: str) -> None:
        self._bar.set(first, last)
        self._schedule_pictures()

    def _schedule_pictures(self) -> None:
        if self._pic_pending is None and self._tree.winfo_exists():
            self._pic_pending = self.frame.after_idle(self._run_show_pictures)

    def _run_show_pictures(self) -> None:
        self._pic_pending = None
        if self._tree.winfo_exists():
            self._show_pictures()

    def _show_pictures(self) -> None:
        """Reads the pictures of the rows that can be seen, and lets go of those seen longest ago."""
        for line in range(0, max(self._tree.winfo_height(), 1), max(self.PICTURE_SIDE // 2, 1)):
            row = self._tree.identify_row(line)
            if row not in self._pictures_of or not self._tree.exists(row):
                continue
            path = self._pictures_of[row]
            picture = self._cache.pop(path, None)
            if picture is None:
                picture = self._picture_of(path)
            target = picture or ""
            if self._shown_images.get(row) is not target:
                self._tree.item(row, image=target)
                self._shown_images[row] = target
            if picture is not None:
                self._cache[path] = picture
        while len(self._cache) > self.MOST_PICTURES:
            old_path = next(iter(self._cache))
            for row, path in self._pictures_of.items():
                if path == old_path and self._tree.exists(row):
                    self._tree.item(row, image="")
                    self._shown_images[row] = ""
            del self._cache[old_path]

    def chosen(self) -> List[str]:
        return list(dict.fromkeys(self._id_by_row[row] for row in self._tree.selection() if row in self._id_by_row))

    def _picture_of(self, path: Path) -> Optional[tk.PhotoImage]:
        try:
            return tk.PhotoImage(master=self._tree, file=str(path))
        except (OSError, tk.TclError):
            return None                                  # it is shown without one


class UnsurePart(PagePart):
    """What the tool isn't sure about. Closed until the player opens it, and not there at all when there is nothing."""
    LINES_SHOWN = 6

    def __init__(self, app, parent, row: int, lazy: bool = False) -> None:
        super().__init__(app)
        self._list_state: tuple = ()
        self._things: List[UnsureThing] = []
        self._is_open = False
        self._search_after: Optional[str] = None
        self._body = section(parent, Unsure.TITLE, row, columns=1)
        self._body.columnconfigure(0, weight=1)
        self._open_button = widgets.link(self._body, "", self._open_or_close)
        self._open_button.grid(row=0, column=0, sticky="w")
        self._about = hint(self._body, Unsure.ABOUT)
        self._about.grid(row=1, column=0, sticky="w", pady=(px(4), 0))
        self._search = ttk.Frame(self._body)
        self._search.grid(row=2, column=0, sticky="w", pady=(px(8), 0))
        ttk.Label(self._search, text="Search").pack(side="left", padx=(0, px(8)))
        self._words = tk.StringVar()
        self._words_trace = self._words.trace_add("write", lambda *_: self._schedule_filter())
        ttk.Entry(self._search, textvariable=self._words, width=32).pack(side="left")
        self._clear_link = widgets.link(self._search, "Clear", lambda: self._words.set(""))
        self._clear_link.pack(side="left", padx=(px(6), 0))
        self._clear_link.pack_forget()
        self._fitting = tk.StringVar()
        hint(self._search, var=self._fitting).pack(side="left", padx=(px(10), 0))
        self._list = PictureList(self._body, self.LINES_SHOWN, self.update_buttons)
        self._list.frame.grid(row=3, column=0, sticky="ew", pady=(px(8), 0))
        self._body.bind("<Destroy>", self._on_destroy)
        self._buttons = ttk.Frame(self._body)
        self._buttons.grid(row=4, column=0, sticky="w", pady=(px(8), 0))
        self._add_button = ttk.Button(self._buttons, text="Add", command=self._add)
        self._drop_button = ttk.Button(self._buttons, text="Not wanted", command=self._drop)
        tip(self._add_button, "Puts the chosen ones in the game.", reason=self._reason)
        tip(self._drop_button, "Takes the chosen ones off this list. Your own files stay as they are.",
            reason=self._reason)
        widgets.flow(self._buttons, gap=6)
        if lazy:
            self._body.head.grid_remove()
            self._body.grid_remove()
        else:
            self.refresh()

    def refresh(self) -> None:
        unsure = self._unsure()
        if unsure.list_state() != self._list_state:
            self._list_state = unsure.list_state()
            self._list.clear_cache()
            self._show(unsure)
        self.update_buttons()

    def _on_destroy(self, event) -> None:
        if event.widget is self._body:
            if self._search_after is not None:
                try:
                    self._body.after_cancel(self._search_after)
                except tk.TclError:
                    pass
                self._search_after = None
            if self._words_trace:
                try:
                    self._words.trace_remove("write", self._words_trace)
                except tk.TclError:
                    pass
                self._words_trace = ""

    def _schedule_filter(self) -> None:
        if self._words.get():
            self._clear_link.pack(side="left", padx=(px(6), 0))
        else:
            self._clear_link.pack_forget()
        if self._search_after is not None:
            try:
                self._body.after_cancel(self._search_after)
            except tk.TclError:
                pass
        self._search_after = self._body.after(120, self._run_filter)

    def _run_filter(self) -> None:
        self._search_after = None
        self._show_fitting()

    def _show(self, unsure: Unsure) -> None:
        count = unsure.count()
        self._open_button.configure(text="Hide them" if self._is_open else f"Show them ({count})")
        for widget, is_shown in ((self._body.head, count), (self._body, count),
                                 *((widget, count and self._is_open)
                                   for widget in (self._about, self._search, self._list.frame, self._buttons))):
            if is_shown:
                widget.grid()
            else:
                widget.grid_remove()
        self._things = unsure.things() if self._is_open else []
        self._show_fitting()

    def _show_fitting(self) -> None:
        """Those with the words of the search in them; Ctrl+A and Add then take these and no others."""
        fitting = Unsure.fitting(self._things, self._words.get())
        self._fitting.set(f"{len(fitting)} of {len(self._things)}")
        self._list.show(fitting)
        self.update_buttons()

    def _open_or_close(self) -> None:
        self._is_open = not self._is_open
        self._show(self._unsure())
        self.update_buttons()

    def update_buttons(self) -> None:
        for button in (self._add_button, self._drop_button):
            self._switch(button, not self._reason())

    _update_buttons = update_buttons

    def _unsure(self) -> Unsure:
        return Unsure(self._app._out_path())

    def _reason(self) -> str:
        """Why the buttons are off; "" when they are on."""
        return (self._busy() or self._unsure().why_not()
                or ("" if self._list.chosen() else "Choose some in the list first."))

    def _add(self) -> None:
        unsure, chosen = self._unsure(), self._list.chosen()
        if not chosen or self._reason():
            return
        self._app._start_task("Adding to the game", lambda _runner: unsure.add(chosen), actions=None)

    def _drop(self) -> None:
        unsure, chosen = self._unsure(), self._list.chosen()
        if not chosen or self._reason():
            return
        self._app._start_task("Taking off the list", lambda _runner: unsure.drop(chosen), actions=None)


class TestedPacksPart:
    """Links to packs that work. The player opens them; the tool loads nothing from there."""

    def __init__(self, parent, row: int) -> None:
        body = section(parent, TestedPacks.TITLE, row, columns=1)
        body.columnconfigure(0, weight=1)
        hint(body, TestedPacks.ABOUT).grid(row=0, column=0, sticky="w")
        for number, pack in enumerate(TestedPacks.all(), 1):
            self._show(body, number, pack)

    @staticmethod
    def _show(body, row: int, pack) -> None:
        frame = ttk.Frame(body)
        frame.grid(row=row, column=0, sticky="ew", pady=(px(10), px(12)))
        frame.columnconfigure(0, weight=1)
        widgets.autowrap(ttk.Label(frame, text=pack.name)).grid(row=0, column=0, sticky="w")
        hint(frame, f"By {pack.by}. {pack.result} {pack.needs}").grid(row=1, column=0, sticky="w")
        links = ttk.Frame(frame)
        links.grid(row=2, column=0, sticky="w", pady=(px(4), 0))
        for text, address, about in (("The pack's page", pack.page, pack.page),
                                     ("Download folder", pack.download, TestedPacks.MOVED)):
            tip(widgets.link(links, text, lambda address=address: webbrowser.open(address)), about)
        widgets.flow(links, gap=6)


class CollectionPart(PagePart):
    """What the game has of one kind of thing, and Remove."""
    LINES_SHOWN = 7

    def __init__(self, app, parent, kind: Type[Collection], row: int, lazy: bool = False) -> None:
        super().__init__(app)
        self._kind = kind
        self._entries: List[LibraryEntry] = []
        self._filtered_entries: List[LibraryEntry] = []
        self._list_state: tuple = ()             # the game's list as it was when it was last read
        self._search_after: Optional[str] = None
        body = section(parent, kind.TITLE, row, columns=1)
        body.columnconfigure(0, weight=1)
        self._body = body
        hint(body, kind.ABOUT).grid(row=0, column=0, sticky="w")
        search = ttk.Frame(body)
        search.grid(row=1, column=0, sticky="w", pady=(px(8), 0))
        ttk.Label(search, text="Search").pack(side="left", padx=(0, px(8)))
        self._words = tk.StringVar()
        self._words_trace = self._words.trace_add("write", lambda *_: self._schedule_filter())
        ttk.Entry(search, textvariable=self._words, width=32).pack(side="left")
        self._clear_link = widgets.link(search, "Clear", lambda: self._words.set(""))
        self._clear_link.pack(side="left", padx=(px(6), 0))
        self._clear_link.pack_forget()
        self._fitting = tk.StringVar(value="")
        hint(search, var=self._fitting).pack(side="left", padx=(px(10), 0))
        self._list = ListBox(body, 2, self.LINES_SHOWN, self.update_buttons, self._remove)
        body.bind("<Destroy>", self._on_destroy)
        foot = ttk.Frame(body)                   # under the list: how many there are, and Remove
        foot.grid(row=3, column=0, sticky="ew", pady=(px(6), px(12)))
        foot.columnconfigure(0, weight=1)
        self._count = tk.StringVar()
        hint(foot, var=self._count).grid(row=0, column=0, sticky="w")
        self._remove_button = ttk.Button(foot, text="Remove", command=self._remove)
        self._remove_button.grid(row=0, column=1, sticky="e")
        tip(self._remove_button,
            "Takes the chosen ones out of the game. The files they were made from stay as they are.",
            reason=lambda: self._reason() or ("" if self._list.chosen() else "Choose some in the list first."))
        if not lazy:
            self.refresh()

    def _on_destroy(self, event) -> None:
        if event.widget is self._body:
            if self._search_after is not None:
                try:
                    self._body.after_cancel(self._search_after)
                except tk.TclError:
                    pass
                self._search_after = None
            if self._words_trace:
                try:
                    self._words.trace_remove("write", self._words_trace)
                except tk.TclError:
                    pass
                self._words_trace = ""

    def _schedule_filter(self) -> None:
        if self._words.get():
            self._clear_link.pack(side="left", padx=(px(6), 0))
        else:
            self._clear_link.pack_forget()
        if self._search_after is not None:
            try:
                self._body.after_cancel(self._search_after)
            except tk.TclError:
                pass
        self._search_after = self._body.after(100, self._run_filter)

    def _run_filter(self) -> None:
        self._search_after = None
        self._show_filtered()

    def _show_filtered(self) -> None:
        words = self._words.get().strip().lower().split()
        if words:
            self._filtered_entries = [
                entry for entry in self._entries
                if all(word in f"{entry.name} {entry.about}".lower() for word in words)
            ]
            self._fitting.set(f"{len(self._filtered_entries)} of {len(self._entries)}")
        else:
            self._filtered_entries = list(self._entries)
            self._fitting.set("")
        self._list.show([f"{entry.name}    ({entry.about})" for entry in self._filtered_entries])
        self.update_buttons()

    def refresh(self) -> None:
        collection = self._collection()
        if collection.list_state() != self._list_state:
            self._list_state = collection.list_state()
            self._entries = collection.entries()
            self._show_filtered()
        self._count.set(f"{collection.count(len(self._entries))} in the game." if self._entries
                        else f"No {self._kind.NAME} in the game yet.")
        self.update_buttons()

    def update_buttons(self) -> None:
        self._switch(self._remove_button, bool(self._list.chosen()) and not self._reason())

    _update_button = update_buttons

    def _collection(self) -> Collection:
        return self._kind(self._app._out_path())

    def _reason(self) -> str:
        """Why nothing can be removed; "" when it can."""
        return self._busy() or self._collection().why_not()

    def _remove(self) -> None:
        chosen = [self._filtered_entries[line] for line in self._list.chosen()
                  if 0 <= line < len(self._filtered_entries)]
        if not chosen or self._reason():
            return
        collection, ids = self._collection(), [entry.asset_id for entry in chosen]
        what = chosen[0].name if len(chosen) == 1 else collection.count(len(chosen))
        if not widgets.ask_yes_no(self._app.root, f"Remove {self._kind.NAME}",
                                  f"Remove {what} from the game?\nYour own files are not touched. To get it back, "
                                  "take its place off the list above and add it again.",
                                  yes="Remove", no="Keep", danger=True):
            return
        self._app._start_task(f"Removing {self._kind.NAME}", lambda _runner: collection.remove(ids), actions=None)
