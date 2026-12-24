"""The pool on the page "Camos & gloves": what the player dropped or added, what each would give, and the button that
converts it. What the buttons do is in camos_gloves.py and converters/pool/; this is only the window's part."""
from __future__ import annotations

import textwrap
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, ttk
from typing import Callable, Dict, List, Optional

from . import theme, widgets
from .camos_gloves import PoolText, Sources
from .common import NotApproved, SetupError
from .converters.pool.found_thing import FoundThing
from .converters.pool.pool_contents import PlaceContents, PoolContents
from .converters.pool.pool_look import PoolLook
from .drag_and_drop import DropDownload, FileDrops
from .question_from_job import QuestionFromJob
from .setup_tool_rippers import SetupToolRippers
from .setup_tool_seven_zip import SetupToolSevenZip
from .widgets import hint, px, section, tip


class PoolRows:
    """The tree of places and what is in them, with a small picture in front of each thing."""
    STYLE = "Pool.Treeview"                  # its own: a style's row height holds for every list that uses it
    PICTURE_SIDE = 64                        # as large as they are made
    MOST_PICTURES = 200                      # kept; there can be thousands of things
    LINES = 8                                # tall enough to browse pools comfortably
    EMPTY = "empty"                          # the row that stands in an empty pool
    LINE_LETTERS = 46                        # what fits on one line of a column
    ASKS_WIDTH = 420

    def __init__(self, body, on_choice: Callable[[], None], on_delete: Callable[[], None]) -> None:
        # A tree asks for as much width as its columns were last stretched to, and the page would never get narrower
        # again. So the frame asks for a size of its own and the tree fills what it gets.
        self.frame = ttk.Frame(body)
        self.frame.columnconfigure(0, weight=1)
        self.frame.rowconfigure(1, weight=1)
        self._filter_after: Optional[str] = None
        self._pic_pending: Optional[str] = None
        self._pool: PoolContents = PoolContents([])
        self._shown_images: Dict[str, object] = {}       # row iid -> currently assigned PhotoImage or ""

        bar = ttk.Frame(self.frame)
        bar.grid(row=0, column=0, columnspan=2, sticky="ew", pady=(0, px(6)))
        ttk.Label(bar, text="Filter").pack(side="left", padx=(0, px(6)))
        self._filter_var = tk.StringVar()
        self._filter_trace = self._filter_var.trace_add("write", lambda *_: self._schedule_filter())
        self._filter_entry = ttk.Entry(bar, textvariable=self._filter_var, width=26)
        self._filter_entry.pack(side="left")
        self._clear_link = widgets.link(bar, "Clear", lambda: self._filter_var.set(""))
        self._clear_link.pack(side="left", padx=(px(6), 0))
        self._clear_link.pack_forget()
        self._match_var = tk.StringVar(value="")
        hint(bar, var=self._match_var).pack(side="left", padx=(px(10), 0))
        widgets.link(bar, "Collapse all", lambda: self._set_all_open(False)).pack(side="right", padx=(px(10), 0))
        widgets.link(bar, "Expand all", lambda: self._set_all_open(True)).pack(side="right")

        row_height = max(self.PICTURE_SIDE + px(8), 3 * theme._linespace(body) + px(12))
        ttk.Style(body).configure(self.STYLE, rowheight=row_height)
        self.tree = ttk.Treeview(self.frame, height=self.LINES, style=self.STYLE, columns=("about",),
                                 show="tree headings", selectmode="extended")
        self.tree.heading("#0", text="Source / item", anchor="w")
        self.tree.heading("about", text="Status / details", anchor="w")
        self.tree.column("#0", width=px(340), minwidth=px(200), stretch=True)
        self.tree.column("about", width=px(300), minwidth=px(160), stretch=True)
        self.tree.grid(row=1, column=0, sticky="nsew")
        self._bar = ttk.Scrollbar(self.frame, orient="vertical", command=self.tree.yview)
        self._bar.grid(row=1, column=1, sticky="ns")
        self.tree.configure(yscrollcommand=self._moved)
        # Avoid update_idletasks() here: it flushes every pending widget built during startup.
        self.frame.configure(width=px(self.ASKS_WIDTH), height=self.LINES * row_height + px(60))
        self.frame.grid_propagate(False)
        self.tree.bind("<<TreeviewSelect>>", lambda _event: on_choice())
        self.tree.bind("<<TreeviewOpen>>", lambda _event: self._schedule_pictures())
        self.tree.bind("<Configure>", lambda _event: self._schedule_pictures())
        self.tree.bind("<Double-1>", self._toggle_on_detail_double_click)
        self.tree.bind("<Delete>", lambda _event: on_delete())
        self.frame.bind("<Destroy>", self._on_destroy)
        for keys in ("<Control-a>", "<Control-A>"):
            self.tree.bind(keys, lambda _event: self._select_all(on_choice))
        self._places: Dict[str, Path] = {}               # a row's id -> the place it is or is in
        self._pictures_of: Dict[str, Path] = {}          # a row's id -> its picture's file
        self._cache: Dict[Path, tk.PhotoImage] = {}      # decoded thumbnails, LRU-bounded
        self._pool_key: Optional[tuple] = None           # skip full rebuild when nothing changed
        self._closed: set = set()                        # places the player folded up

    def _on_destroy(self, event) -> None:
        if event.widget is not self.frame:
            return
        for pending in (self._filter_after, self._pic_pending):
            if pending is not None:
                try:
                    self.frame.after_cancel(pending)
                except tk.TclError:
                    pass
        self._filter_after = self._pic_pending = None
        if self._filter_trace:
            try:
                self._filter_var.trace_remove("write", self._filter_trace)
            except tk.TclError:
                pass
            self._filter_trace = ""

    def _toggle_on_detail_double_click(self, event) -> None:
        if self.tree.identify_column(event.x) != "#1":
            return
        row = self.tree.identify_row(event.y)
        if row and row != self.EMPTY and not self.tree.parent(row):
            self.tree.item(row, open=not self.tree.item(row, "open"))
            self._schedule_pictures()

    def _set_all_open(self, is_open: bool) -> None:
        for row in self.tree.get_children():
            if row in self._places:
                self.tree.item(row, open=is_open)
                if is_open:
                    self._closed.discard(self._places[row])
                else:
                    self._closed.add(self._places[row])
        if is_open:
            self._schedule_pictures()

    def _schedule_filter(self) -> None:
        if self._filter_var.get():
            self._clear_link.pack(side="left", padx=(px(6), 0))
        else:
            self._clear_link.pack_forget()
        if self._filter_after is not None:
            try:
                self.frame.after_cancel(self._filter_after)
            except tk.TclError:
                pass
        self._filter_after = self.frame.after(100, self._run_filter)

    def _run_filter(self) -> None:
        self._filter_after = None
        self._render(self._pool, remember_closed=False)

    def _select_all(self, on_choice: Callable[[], None]) -> str:
        rows = [row for row in self.tree.get_children() if row != self.EMPTY]
        if rows:
            self.tree.selection_set(rows)
            on_choice()
        return "break"

    @staticmethod
    def _key_of(pool: PoolContents) -> tuple:
        return tuple(
            (str(c.place), c.state, c.opened_later,
             tuple((t.kind, t.name, t.state, t.why, t.moves, str(t.picture) if t.picture else "") for t in c.things),
             c.problems, c.notes)
            for c in pool.places
        )

    @staticmethod
    def _matches(query: str, *parts: str) -> bool:
        if not query:
            return True
        hay = " ".join(parts).lower()
        return all(word in hay for word in query.split())

    def show(self, pool: PoolContents) -> None:
        key = self._key_of(pool)
        if key == self._pool_key:
            return
        self._pool_key = key
        self._pool = pool
        self._render(pool, remember_closed=True)

    def _render(self, pool: PoolContents, remember_closed: bool) -> None:
        selected = set(self.tree.selection())
        top = self.tree.yview()[0] if self.tree.get_children() else 0.0
        query = self._filter_var.get().strip().lower()
        if remember_closed and not query:
            self._closed = {self._places[row] for row in self.tree.get_children()
                            if row in self._places and not self.tree.item(row, "open")}
        self.tree.delete(*self.tree.get_children())
        self._places.clear()
        self._pictures_of.clear()
        self._shown_images.clear()
        shown_places = 0
        for number, contents in enumerate(pool.places):
            if self._add_place(f"p{number}", contents, query):
                shown_places += 1
        if not pool.places:
            self.tree.insert("", "end", iid=self.EMPTY, text="Nothing in the pool yet.",
                             values=(self._wrapped("Add games, folders or packs with the buttons below."),))
            self._match_var.set("")
        elif query and not shown_places:
            self.tree.insert("", "end", iid=self.EMPTY, text="No matches for that filter.",
                             values=(self._wrapped("Try another word or clear the filter."),))
            self._match_var.set(f"0 of {len(pool.places)} sources")
        elif query:
            self._match_var.set(f"{shown_places} of {len(pool.places)} sources")
        else:
            self._match_var.set(f"{len(pool.places)} source(s)")
        keep = [row for row in selected if row != self.EMPTY and self.tree.exists(row)]
        if keep:
            self.tree.selection_set(keep)
        if top > 0.0 and not query:
            self.tree.yview_moveto(top)
        self._schedule_pictures()

    def scroll_to(self, place: Path) -> None:
        """Brings a place's row to the top, so that what was just put in is in sight."""
        if not self.tree.winfo_exists():
            return
        for row in self.tree.get_children():
            if self._places.get(row) == place:
                self.tree.yview_moveto(1.0)                      # from below, "see" stops with the row at the top
                self.tree.see(row)

    def chosen_places(self) -> List[Path]:
        """The places of the chosen rows: a chosen camo stands for the place it is from."""
        return list(dict.fromkeys(self._places[row] for row in self.tree.selection() if row in self._places))

    def _add_place(self, row: str, contents: PlaceContents, query: str = "") -> bool:
        place = contents.place                  # its name first: a long path is cut at the end
        label = f"{place.name}  (in {place.parent})" if place.name else str(place)
        place_about = PoolText.place(contents)
        place_hit = self._matches(query, label, place_about, str(place))
        things = contents.things if (not query or place_hit) else [
            t for t in contents.things if self._matches(query, t.name, PoolText.thing(t), t.kind)]
        problems = contents.problems if (not query or place_hit) else [
            (what, why) for what, why in contents.problems if self._matches(query, what, why)]
        notes = contents.notes if (not query or place_hit) else [
            note for note in contents.notes if self._matches(query, note)]
        if query and not (place_hit or things or problems or notes):
            return False
        is_open = True if query else (contents.place not in self._closed)
        self.tree.insert("", "end", iid=row, text=label, values=(place_about,), open=is_open)
        self._places[row] = contents.place
        for number, thing in enumerate(things):
            self._add_below(row, f"{row}t{number}", thing.name, self._wrapped(PoolText.thing(thing)), thing)
        for number, (what, why) in enumerate(problems):
            self._add_below(row, f"{row}w{number}", what, self._wrapped(f"can't be read: {why}"))
        for number, note in enumerate(notes):
            self._add_below(row, f"{row}n{number}", self._wrapped(note), "")
        return True

    def _wrapped(self, words: str) -> str:
        """A row is tall enough for three lines; a column doesn't wrap by itself."""
        return textwrap.fill(words, self.LINE_LETTERS, max_lines=3, placeholder=" ...")

    def _add_below(self, place_row: str, row: str, name: str, about: str,
                   thing: Optional[FoundThing] = None) -> None:
        self.tree.insert(place_row, "end", iid=row, text=f" {name}", values=(about,))
        self._places[row] = self._places[place_row]
        if thing is not None and thing.picture is not None:
            self._pictures_of[row] = thing.picture

    def _moved(self, first: str, last: str) -> None:
        self._bar.set(first, last)
        self._schedule_pictures()

    def _schedule_pictures(self) -> None:
        if self._pic_pending is None and self.tree.winfo_exists():
            self._pic_pending = self.frame.after_idle(self._run_show_pictures)

    def _run_show_pictures(self) -> None:
        self._pic_pending = None
        if self.tree.winfo_exists():
            self._show_pictures()

    def _show_pictures(self) -> None:
        """Reads the pictures of the rows that can be seen, and lets go of those seen longest ago."""
        for line in range(0, max(self.tree.winfo_height(), 1), max(self.PICTURE_SIDE // 2, 1)):
            row = self.tree.identify_row(line)
            if row not in self._pictures_of or not self.tree.exists(row):
                continue
            path = self._pictures_of[row]
            picture = self._cache.pop(path, None)
            if picture is None:
                picture = self._picture_in(path)
            target = picture or ""
            if self._shown_images.get(row) is not target:
                self.tree.item(row, image=target)
                self._shown_images[row] = target
            if picture is not None:
                self._cache[path] = picture
        while len(self._cache) > self.MOST_PICTURES:
            old_path = next(iter(self._cache))
            for row, path in self._pictures_of.items():
                if path == old_path and self.tree.exists(row):
                    self.tree.item(row, image="")
                    self._shown_images[row] = ""
            del self._cache[old_path]

    def _picture_in(self, file: Path) -> Optional[tk.PhotoImage]:
        """The picture, no larger than a row."""
        try:
            picture = tk.PhotoImage(master=self.tree, file=str(file))
            longest = max(picture.width(), picture.height())
            if longest > self.PICTURE_SIDE:
                picture = picture.subsample(-(-longest // self.PICTURE_SIDE))
            return picture
        except (tk.TclError, OSError):
            return None                                  # it is shown without one


class DropLine:
    """The line that says whether files can be dropped, and turns that on."""

    def __init__(self, app, body, row: int, drop_onto: List[tk.Misc],
                 on_files: Callable[[List[Path]], None]) -> None:
        self._app = app
        self._drop_onto: List[tk.Misc] = list(drop_onto)
        self._registered: set = set()
        self._on_files = on_files
        self._drops = FileDrops(app.root)
        self._words = tk.StringVar()
        self._tools_dir: Optional[Path] = None
        self.frame = ttk.Frame(body)
        self.frame.grid(row=row, column=0, sticky="w", pady=(px(8), 0))
        hint(self.frame, var=self._words).pack(side="left")
        self._button = ttk.Button(self.frame, text="Turn on dropping", command=self._fetch)
        tip(self._button, "Downloads a small part once, after asking you. It lets this window take files that are "
                          "dragged onto it.", reason=self._busy)
        self._download: Optional[DropDownload] = None
        self._sync_download()

    def add_targets(self, widgets_list: List[tk.Misc]) -> None:
        self._drop_onto.extend(widgets_list)
        if self._drops.is_on:
            self._register_targets()

    def _sync_download(self) -> None:
        tools = self._app._tools_dir()
        if tools == self._tools_dir:
            return
        self._tools_dir = tools
        try:
            self._download = DropDownload(tools)
        except (SetupError, KeyError):
            self._download = None
            self._say("Dropping files is off: the setup tool's list of downloads doesn't have it. "
                      "The Add buttons do the same.")
            return
        if self._drops.is_on:
            return
        if self._download.is_there():
            self._turn_on()
        else:
            self._say(f"Dropping files needs a download first ({self._download.about()}).", offer=True)

    def refresh(self) -> None:
        self._sync_download()
        self._button.configure(state="disabled" if self._busy() else "normal")

    def _busy(self) -> str:
        return "A job is running: wait for it to finish, or cancel it." if self._app._job_running() else ""

    def _say(self, words: str, offer: bool = False) -> None:
        self._words.set(words)
        if offer:
            self._button.pack(side="left", padx=(px(10), 0))
        else:
            self._button.pack_forget()

    def _fetch(self) -> None:
        self._sync_download()
        download, app = self._download, self._app
        if download is None:
            return

        def work(_runner) -> str:
            try:
                download.fetch(app.log, app.cancel)
            except NotApproved:
                return "Nothing was downloaded. The Add buttons do the same as dropping."
            app.q.put(("call", self._turn_on))
            return "Files can be dropped onto the page now."

        app._start_task("Getting the part for dropping files", work, actions=None)

    def _register_targets(self) -> None:
        for widget in self._drop_onto:
            if widget._w not in self._registered:
                self._drops.take(widget, self._on_files)
                self._registered.add(widget._w)

    def _turn_on(self) -> None:
        if self._download is None:
            return
        why_not = self._drops.turn_on(self._download)
        if why_not:
            self._say(f"Dropping files is off: {why_not}. The Add buttons do the same.")
            return
        self._register_targets()
        self._say("Drag games, folders, disc images, packs or pictures from your file manager onto this page.")


class PoolPart:
    """The pool, its buttons, and the button that converts it."""

    def __init__(self, app, parent, row: int, lazy: bool = False) -> None:
        self._app = app
        self._look: Optional[PoolLook] = None
        self._look_worker = None                 # the job that looks into the pool, while it runs
        self._note = ""                          # about the last drop or add: what was left out
        self._newest: Optional[Path] = None      # the place put in last, which the pool is scrolled to once
        self._last_pool: PoolContents = PoolContents([])
        self._last_free_bytes: int = 0
        self._free_for: Optional[Path] = None
        body = section(parent, Sources.TITLE, row, columns=1)
        body.columnconfigure(0, weight=1)
        hint(body, Sources.ABOUT).grid(row=0, column=0, sticky="w")
        self._why_not = tk.StringVar()
        self._why_not_label = hint(body, var=self._why_not, style="Warn.TLabel")
        self._why_not_label.grid(row=1, column=0, sticky="w", pady=(px(4), 0))
        self._drop_line = DropLine(app, body, 2, [parent, parent.master], self._put_in)
        self._rows = PoolRows(body, self.update_buttons, self._take_out)
        self._rows.frame.grid(row=3, column=0, sticky="ew", pady=(px(8), 0))
        self._drop_line.add_targets([body, self._rows.frame, self._rows.tree])
        theme.recolor(self._rows.tree)
        self._totals = tk.StringVar()
        hint(body, var=self._totals).grid(row=4, column=0, sticky="w", pady=(px(4), 0))
        self._buttons(body)
        if not lazy:
            self.refresh()

    def _buttons(self, body) -> None:
        buttons = ttk.Frame(body)
        buttons.grid(row=5, column=0, sticky="w", pady=(px(8), 0))
        self._add_folder_button = ttk.Button(buttons, text="Add a folder...", command=self._add_folder)
        self._add_files_button = ttk.Button(buttons, text="Add files...", command=self._add_files)
        self._take_out_button = ttk.Button(buttons, text="Take out", command=self._take_out)
        self._look_button = ttk.Button(buttons, text="Look inside", command=self._look_inside)
        self._quick_button = ttk.Button(buttons, text="Quick extract", command=self._quick_extract)
        tip(self._add_folder_button, "A game, a mod, a pack or exported models. The folder that holds several of them "
                                     "(Steam's \"common\") works too.", reason=self._reason_not_to_add)
        tip(self._add_files_button, "Packs as you downloaded them, disc images, pictures or exported models, as many "
                                    "as you like.", reason=self._reason_not_to_add)
        tip(self._take_out_button, "Takes it out of the pool. What was converted from it stays in the game.",
            reason=lambda: self._reason() or ("" if self._rows.chosen_places() else "Choose some in the pool first."))
        tip(self._look_button, "Shows what each would give. Nothing is converted.", reason=self._reason)
        tip(self._quick_button, "Hashes and deduplicates discs, skips unsupported Xbox 360 discs and redundant .7z "
                                "archives, and extracts camos and gloves in one fast pass.",
            reason=lambda: self._reason() or ("" if self._last_pool.places else "Add folders or files first."))
        widgets.flow(buttons, gap=6)
        hint(body, "Quick extract skips duplicate or unsupported discs and extracts directly in one fast pass; "
                   f"\"{Sources.BUTTON}\" converts what \"Look inside\" lists as new.").grid(
            row=6, column=0, sticky="w", pady=(px(4), 0))
        self._go_button = ttk.Button(body, text=Sources.BUTTON, command=self._convert, style="Big.Accent.TButton")
        self._go_button.grid(row=7, column=0, sticky="w", pady=(px(10), px(4)))
        tip(self._go_button, "Converts what the pool shows as new.",
            reason=lambda: self._busy() or self._go_reason(self._last_pool))

    def _go_reason(self, pool: PoolContents) -> str:
        return self._sources().why_no_job(pool, self._last_free_bytes)

    def refresh(self, force_free: bool = True) -> None:
        sources = self._sources()
        # Only what the player has to do first stands on the page; a running job shows in the bottom bar.
        self._why_not.set(sources.why_not())
        if self._why_not.get():
            self._why_not_label.grid()
        else:
            self._why_not_label.grid_remove()
        pool = self._contents()
        self._last_pool = pool
        if sources.why_not():
            self._last_free_bytes = 0
            self._free_for = None
        elif force_free or self._free_for != sources.output_folder:
            self._last_free_bytes = sources.free_bytes()
            self._free_for = sources.output_folder
        self._rows.show(pool)
        if self._newest is not None:
            newest, self._newest = self._newest, None
            self._rows.tree.after_idle(lambda p=newest: self._rows.scroll_to(p))
        self._totals.set(" ".join(filter(None, (self._note, PoolText.totals(pool, self._last_free_bytes)))))
        self._drop_line.refresh()
        self.update_buttons()

    def update_buttons(self) -> None:
        pool = self._last_pool
        go_why = self._sources().why_no_job(pool, self._last_free_bytes)
        for button, is_on in ((self._add_folder_button, not self._reason_not_to_add()),
                              (self._add_files_button, not self._reason_not_to_add()),
                              (self._take_out_button, bool(self._rows.chosen_places()) and not self._reason()),
                              (self._look_button, not self._reason() and not pool.is_all_looked_at),
                              (self._quick_button, not self._reason() and bool(pool.places)),
                              (self._go_button, not self._busy() and not go_why)):
            button.configure(state="normal" if is_on else "disabled")

    _update_buttons = update_buttons

    def _sources(self) -> Sources:
        return Sources(self._app._out_path())

    def _pool_look(self) -> Optional[PoolLook]:
        """One for each output folder; None while there is none to look for."""
        sources = self._sources()
        if sources.why_not():
            return None
        if self._look is None or self._look.game_folder != sources.output_folder:
            self._look = PoolLook(sources.output_folder)
        return self._look

    def _contents(self) -> PoolContents:
        look = self._pool_look()
        return look.contents() if look else PoolContents([])

    def _busy(self) -> str:
        return "A job is running: wait for it to finish, or cancel it." if self._app._job_running() else ""

    def _reason(self) -> str:
        """Why the pool can't be changed; "" when it can."""
        return self._busy() or self._sources().why_not()

    def _is_looking(self) -> bool:
        return self._app._job_running() and self._app.worker is self._look_worker

    def _reason_not_to_add(self) -> str:
        """While the pool is being looked into, more can still go in: the look gets to it."""
        return self._sources().why_not() if self._is_looking() else self._reason()

    def _add_folder(self) -> None:
        folder = filedialog.askdirectory(title="Add a folder", parent=self._app.root, mustexist=True)
        self._put_in([Path(folder)] if folder else [])

    def _add_files(self) -> None:
        picked = filedialog.askopenfilenames(title="Add files", parent=self._app.root,
                                             filetypes=Sources.files_to_pick())
        self._put_in([Path(one) for one in picked])

    def _put_in(self, places: List[Path]) -> None:
        """What was added or dropped: into the pool, and looked into."""
        if not places:
            return
        if self._reason_not_to_add():            # a drop doesn't know which buttons are off
            self._app.v_status.set(self._reason_not_to_add())
            return
        try:
            added, self._note = self._sources().take_in(places)
        except SetupError as problem:
            self._app.v_status.set(str(problem))
            return
        if not added:
            self.refresh()                       # the line under the pool says why
            return
        self._newest = added[0]
        if not self._is_looking():
            self._pool_look().forget(added)
        self.refresh()
        self._look_inside()                      # does nothing while it is looking already

    def _take_out(self) -> None:
        chosen = self._rows.chosen_places()
        if chosen and not self._reason():
            self._note, self._newest = "", None
            self._sources().remove(chosen)
            self._pool_look().forget(chosen)
            self.refresh()

    def _helpers(self, runner, tools: Path):
        """What a job may need to get: 7-Zip, and the programs that open locked games. Each is asked for first."""
        app = self._app
        question = QuestionFromJob(lambda show: app.q.put(("call", show)), self._ask, app.cancel)
        rippers = SetupToolRippers(tools, app.log, app.cancel, question.ask)
        return SetupToolSevenZip(tools, runner, app.log, app.cancel).get, rippers.folder_of

    def _look_inside(self) -> None:
        app, sources, look = self._app, self._sources(), self._pool_look()
        if look is None or app._job_running():
            return
        tools = app._tools_dir()

        def show_what_is_known() -> None:
            app.q.put(("call", lambda: self.refresh(force_free=False)))   # the window's own thread draws it

        def work(runner) -> str:
            sources.look(look, app.log, app.cancel, *self._helpers(runner, tools), place_done=show_what_is_known,
                         status=lambda text: app.log.progress(None, text))
            return "Looked into the pool. Nothing has been converted."

        app._start_task("Looking into the pool", work, actions=None)
        self._look_worker = app.worker
        self._update_buttons()

    def _convert(self) -> None:
        app, sources, look = self._app, self._sources(), self._pool_look()
        if look is None or app._job_running():
            return
        tools = app._tools_dir()

        def work(runner) -> str:
            try:
                return sources.convert(app.log, app.cancel, *self._helpers(runner, tools))
            finally:
                look.note_converted()

        app._start_task("Adding camos and gloves", work, actions=[("Show log", lambda: app.show_page("log"))])

    def _quick_extract(self) -> None:
        app, sources, look = self._app, self._sources(), self._pool_look()
        if look is None or app._job_running():
            return
        places = sources.places()
        if not places:
            return
        tools = app._tools_dir()

        def work(runner) -> str:
            from .converters.quick_extract import QuickExtract
            try:
                extractor = QuickExtract(sources.output_folder, *self._helpers(runner, tools))
                items, reports = extractor.run(
                    places,
                    say=app.log.info,
                    progress=lambda frac: app.log.progress(frac, "Quick extracting camos and gloves..."),
                    should_stop=app.cancel.is_set,
                )
                skipped = sum(1 for item in items if item.action == "skip")
                parts = [rep.summary() for rep in reports]
                return f"Quick extract done ({skipped} skipped): " + ("; ".join(parts) or "nothing new to extract")
            finally:
                look.note_converted()

        app._start_task("Quick extracting camos and gloves", work,
                        actions=[("Show log", lambda: app.show_page("log"))])

    def _ask(self, question: str) -> bool:
        return widgets.ask_yes_no(self._app.root, "Use a newer version?", question, yes="Use it", no="Don't use it")
