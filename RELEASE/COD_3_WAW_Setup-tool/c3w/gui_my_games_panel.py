"""The "Your discs and map packs" part at the top of each game's Set up page."""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import TYPE_CHECKING, Callable, Dict, List, Tuple

from . import widgets
from .my_games.catalog import Game
from .my_games.findings import FoundDisc
from .my_games.wording import GOOD, WARN, GameWords, Line, counted
from .widgets import hint, px, tip

if TYPE_CHECKING:
    from .gui_my_games import MyGames


class MyGamesPanel:
    """Shows what was found for one game, and has the buttons that add files and take packs out."""
    STYLES = {GOOD: "Good.TLabel", WARN: "Warn.TLabel"}
    MOST_IN_LIST = 200

    def __init__(self, games: "MyGames", page, game: Game, row: int) -> None:
        self._games = games
        self._game = game
        title = "Your discs and map packs" if game.packs else "Your discs"
        self._body = widgets.section(page, title, row, columns=1)
        self._body.columnconfigure(1, weight=1)
        self._add_buttons(self._body)
        self._disc = self._line(2, "Disc")
        self._build_from = self._release_list(3)
        self._packs = self._line(4, "Map packs")
        self._update = self._line(5, "Title update")
        self._others = self._links_row(6, "Also found")
        self._not_usable = self._links_row(7, "Not usable")
        self.by_hand = self._by_hand_rows(8)
        self.refresh()

    # ------------------------------------------------------------------ making it
    def _add_buttons(self, body) -> None:
        bar = ttk.Frame(body)
        bar.grid(row=0, column=0, columnspan=3, sticky="ew")
        self._files = ttk.Button(bar, text="Add files...", command=self._games.add_files)
        self._folder = ttk.Button(bar, text="Add a folder...", command=self._games.add_folder)
        self._stop = ttk.Button(bar, text="Stop looking", command=self._games.stop)
        tip(self._files, "Disc images (.iso), map packs and updates, packed (.7z, .rar, .zip) or not, for any of the games.")
        tip(self._folder, "Everything in the folder is looked through. Nothing in it is changed or moved.")
        for button in (self._files, self._folder):
            button.pack(side="left", padx=(0, px(6)))
        hint(bar, var=self._games.note).pack(side="left", padx=(px(8), 0))
        hint(body, "Pick them all at once, for every game: each game takes what belongs to it.").grid(
            row=1, column=0, columnspan=3, sticky="w", pady=(px(4), px(8)))

    def _line(self, row: int, title: str) -> Dict[str, tk.Widget]:
        name = ttk.Label(self._body, text=title)
        text = hint(self._body)
        name.grid(row=row, column=0, sticky="nw", padx=(0, px(16)), pady=px(2))
        text.grid(row=row, column=1, sticky="w", pady=px(2))
        line = {"name": name, "text": text}
        if title == "Map packs":
            line["button"] = widgets.link(self._body, "Remove...", lambda: self._games.ask_to_remove(self._game))
            line["button"].grid(row=row, column=2, sticky="ne")
        return line

    def _release_list(self, row: int) -> Dict[str, tk.Widget]:
        name = ttk.Label(self._body, text="Build from")
        choice = ttk.Combobox(self._body, state="readonly")
        name.grid(row=row, column=0, sticky="w", padx=(0, px(16)), pady=px(2))
        choice.grid(row=row, column=1, sticky="w", pady=px(2))
        choice.bind("<<ComboboxSelected>>", lambda _event: self._pick_release())
        return {"name": name, "choice": choice}

    def _links_row(self, row: int, title: str) -> Dict[str, tk.Widget]:
        name = ttk.Label(self._body, text=title)
        name.grid(row=row, column=0, sticky="nw", padx=(0, px(16)), pady=px(2))
        links = ttk.Frame(self._body)
        links.grid(row=row, column=1, columnspan=2, sticky="ew")
        return {"name": name, "links": widgets.flow(links)}

    def _by_hand_rows(self, row: int) -> ttk.Frame:
        """The rows with a path to type or pick, out of the way until asked for."""
        rows = ttk.Frame(self._body)
        self._by_hand_link = widgets.link(self._body, "Choose the disc by hand", self._show_by_hand)
        self._by_hand_link.grid(row=row, column=0, columnspan=3, sticky="w", pady=(px(4), 0))
        rows.grid(row=row + 1, column=0, columnspan=3, sticky="ew", pady=(px(4), 0))
        rows.grid_remove()
        return rows

    def _show_by_hand(self) -> None:
        opened = bool(self.by_hand.winfo_manager())
        self.by_hand.grid_remove() if opened else self.by_hand.grid()
        self._by_hand_link.configure(text="Choose the disc by hand" if opened else "Hide the disc's path")

    # ------------------------------------------------------------------ showing what is there
    def refresh(self) -> None:
        words = GameWords(self._game, self._games.shelf)
        chosen = self._games.chosen(self._game)
        self._show_buttons()
        self._show_line(self._disc, words.disc(chosen, self._games.room_to_unpack()))
        self._show_releases(chosen)
        self._show_packs(words)
        self._show_line(self._update, words.update())
        self._show_other_games()
        self._show_not_usable()

    def _show_buttons(self) -> None:
        looking = self._games.is_looking
        for button in (self._files, self._folder):
            button.configure(state="disabled" if looking else "normal")
        if looking:
            self._stop.pack(side="left", after=self._folder)
        else:
            self._stop.pack_forget()

    def _show_line(self, line: Dict[str, tk.Widget], said: Line) -> None:
        """A line with nothing to say isn't there."""
        for widget in line.values():
            widget.grid() if said.text else widget.grid_remove()
        line["text"].configure(text=said.text, style=self.STYLES.get(said.tone, "TLabel"))

    def _show_releases(self, chosen) -> None:
        """Only a player with several discs of this game that work has something to choose."""
        self._releases: List[FoundDisc] = [disc for disc in self._games.shelf.discs(self._game) if disc.usable]
        for widget in self._build_from.values():
            widget.grid() if len(self._releases) > 1 else widget.grid_remove()
        choice = self._build_from["choice"]
        names = [f"{disc.release or 'Disc'}: {disc.path.name}" for disc in self._releases]
        choice.configure(values=names)
        widgets.fit_list_width(choice, names)
        current = next((number for number, disc in enumerate(self._releases)
                        if isinstance(chosen, FoundDisc) and disc.program == chosen.program), None)
        choice.set("") if current is None else choice.current(current)

    def _pick_release(self) -> None:
        self._games.choose(self._releases[self._build_from["choice"].current()])

    def _show_packs(self, words: GameWords) -> None:
        installer = self._games.installers.for_game(self._game)
        installed = self._games.installed_packs(self._game)
        said = words.packs(installed, installer is not None, self._games.packs_wait_for(self._game))
        why_no_use = installer.why_no_use(self._games.output()) if installed else ""
        self._show_line(self._packs, Line(f"{said.text} {why_no_use}", WARN) if why_no_use else said)
        if not installed:
            self._packs["button"].grid_remove()

    def _show_other_games(self) -> None:
        there = [(game, said) for game in self._games.catalog.games_in_the_tool() if game.id != self._game.id
                 if (said := GameWords(game, self._games.shelf).found_here())]
        self._show_links(self._others, [(said, lambda page=game.id: self._games.app.show_game(page))
                                        for game, said in there])

    def _show_not_usable(self) -> None:
        number = len(self._games.shelf.not_usable())
        self._show_links(self._not_usable, [(counted(number, "file: show why", "files: show why"),
                                             self._list_not_usable)] if number else [])

    @staticmethod
    def _show_links(row: Dict[str, tk.Widget], links: List[Tuple[str, Callable[[], None]]]) -> None:
        """A row without links isn't there."""
        for old in row["links"].winfo_children():
            old.destroy()
        for text, action in links:
            widgets.link(row["links"], text, action)
        widgets.flow_again(row["links"])
        for widget in row.values():
            widget.grid() if links else widget.grid_remove()

    def _list_not_usable(self) -> None:
        rows = [(finding.path.name, finding.what, finding.why)
                for finding in self._games.shelf.not_usable()[:self.MOST_IN_LIST]]
        self._games.app._table_window("Files that can't be used", "Found, but no use here", ["File", "What it is",
                                      "Why"], rows, "Your files stay as they are.", [("Close", None)])
