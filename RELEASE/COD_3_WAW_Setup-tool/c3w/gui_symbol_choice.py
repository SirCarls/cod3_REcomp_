"""The Textures & censoring page's part about the Nazi flags and insignia: one choice out of three
(symbol_choice.py)."""
from __future__ import annotations

import tkinter as tk
from pathlib import Path
from tkinter import colorchooser, ttk
from typing import Callable, Dict, Optional

from . import censor_builtin, censored, common, disc_needs, game_settings, widgets
from .common import SetupError
from .symbol_choice import SymbolChoice, SymbolState
from .widgets import hint, px, tip


class CoverDesigns:
    """The two lists: what is drawn over the flags and what over the insignia."""

    FIRST = {"flags": "rainbow", "insignia": "blend"}
    FIRST_COLOR = "#808080"

    def __init__(self, parent, changed: Callable[[], None]) -> None:
        self.frame = ttk.Frame(parent)
        self._changed = changed
        self._designs = dict(self.FIRST)
        self._colors = {part: self.FIRST_COLOR for part in self.FIRST}
        self._lists: Dict[str, ttk.Combobox] = {
            "flags": self._list("Flags", "flags", 0, "The whole flag or banner."),
            "insignia": self._list("Insignia", "insignia", 2, "Only where the symbol is. Blend in paints it out.")}

    def _list(self, title: str, part: str, column: int, help_text: str) -> ttk.Combobox:
        ttk.Label(self.frame, text=title).grid(row=0, column=column, sticky="w",
                                               padx=(px(16) if column else 0, px(6)))
        chosen = ttk.Combobox(self.frame, state="readonly", width=26,
                              values=[label for _, label in censor_builtin.DESIGNS])
        chosen.grid(row=0, column=column + 1, sticky="w")
        chosen.bind("<<ComboboxSelected>>", lambda _event: self._pick(part))
        tip(chosen, lambda: help_text + (f" Colour {self._colors[part]}." if self._designs[part] == "custom" else ""))
        return chosen

    def show(self, saved: censor_builtin.Settings) -> None:
        """The saved designs, or the first ones while nothing is covered."""
        self._designs = {"flags": saved.flags, "insignia": saved.insignia} if saved.on else dict(self.FIRST)
        self._colors = {"flags": saved.flags_color, "insignia": saved.insignia_color} if saved.on else \
            {part: self.FIRST_COLOR for part in self.FIRST}
        for part, chosen in self._lists.items():
            chosen.set(censor_builtin.LABELS[self._designs[part]])

    def settings(self) -> censor_builtin.Settings:
        return censor_builtin.Settings(self._designs["flags"], self._designs["insignia"], self._colors["flags"],
                                       self._colors["insignia"])

    def allow(self, allowed: bool) -> None:
        for chosen in self._lists.values():
            chosen.configure(state="readonly" if allowed else "disabled")

    def _pick(self, part: str) -> None:
        chosen = self._lists[part]
        design = censor_builtin.DESIGN_KEYS[chosen.current()]
        if design == "custom":
            color = colorchooser.askcolor(color=self._colors[part], parent=self.frame,
                                          title="The colour for the " + part)[1]
            if not color:
                chosen.set(censor_builtin.LABELS[self._designs[part]])
                return
            self._colors[part] = color
        self._designs[part] = design
        self._changed()


class SymbolChoicePanel:
    """The three choices for flags and insignia, with what each one still needs."""
    SAVED = "Saved. Used from the next Play (or press Build texture pack)."

    def __init__(self, app, parent) -> None:
        self._app = app
        self._state = SymbolState.of_game(None)
        self._chosen = tk.StringVar(app.root, SymbolChoice.SHOWN.value)
        self._cover_multiplayer = tk.BooleanVar(app.root, True)
        self._unpacked_change = False        # a cover was chosen and no texture pack was built since
        self._buttons: Dict[SymbolChoice, ttk.Radiobutton] = {}
        self._notes: Dict[SymbolChoice, ttk.Label] = {}
        self._first_row: Dict[SymbolChoice, int] = {}
        body = ttk.Frame(parent)
        body.pack(fill="x", anchor="w")
        self._add_choice(body, 0, SymbolChoice.SHOWN, "Show them, as on the original disc")
        self._add_choice(body, 3, SymbolChoice.COVERED, "Cover them")
        self._add_choice(body, 6, SymbolChoice.GERMAN_PICTURES, "Use the German release's pictures")
        self._multiplayer = ttk.Checkbutton(body, text="Also cover them in multiplayer, with these designs",
                                            variable=self._cover_multiplayer, command=self._save_cover)
        self._designs = CoverDesigns(body, self._save_cover)
        self._disc_link = widgets.link(body, "Add the disc...", app.my_games.add_files)
        self._said = hint(body, style="Accent.TLabel")
        self._said.grid(row=12, column=0, sticky="w", pady=(px(6), 0))
        self.refresh()

    def _add_choice(self, body, row: int, choice: SymbolChoice, text: str) -> None:
        """Three rows each: the choice, its note, and room for its own settings."""
        button = ttk.Radiobutton(body, text=text, value=choice.value, variable=self._chosen,
                                 command=lambda: self._choose(choice))
        button.grid(row=row, column=0, sticky="w", pady=(px(4), 0))
        note = hint(body)
        note.grid(row=row + 1, column=0, sticky="w", padx=(px(26), 0))
        self._buttons[choice], self._notes[choice], self._first_row[choice] = button, note, row

    # ------------------------------------------------------------------ showing
    def refresh(self) -> None:
        """As the game's files and the saved designs are."""
        self._state = SymbolState.of_game(self._app._out_path())
        self._chosen.set(self._state.choice.value)
        self._cover_multiplayer.set(self._state.cover.on)
        self._designs.show(self._state.cover)
        if not self._unpacked_change:
            self._say(self._said, self._app._user_textures_note(self._state.output, turn_on=False)
                      if self._state.cover.on else "")
        self._show_settings_of(self._state.choice)
        self.allow(not self._app._job_running())

    def texture_pack_is_built(self) -> None:
        self._unpacked_change = False

    def allow(self, allowed: bool) -> None:
        """Nothing here can change while a job may be writing the same files."""
        for choice, button in self._buttons.items():
            possible = not self._state.why_not(choice) and (not self._needs_disc(choice) or
                                                            self._disc_for(choice) is not None)
            button.configure(state="normal" if allowed and possible else "disabled")
            self._say(self._notes[choice], self._note_for(choice))
        self._multiplayer.configure(state="normal" if allowed else "disabled")
        self._designs.allow(allowed)
        self._show_disc_link()

    @staticmethod
    def _say(note: ttk.Label, text: str) -> None:
        """A note without words takes no room."""
        note.configure(text=text)
        note.grid() if text else note.grid_remove()

    def _needs_disc(self, choice: SymbolChoice) -> bool:
        return bool(self._state.discs_needed(choice))

    def _disc_for(self, choice: SymbolChoice) -> Optional[Path]:
        discs = self._app.my_games.cod3_discs()
        return next((discs[release] for release in self._state.discs_needed(choice) if release in discs), None)

    def _note_for(self, choice: SymbolChoice) -> str:
        why_not = self._state.why_not(choice)
        if why_not:
            return why_not
        said = {SymbolChoice.SHOWN: "",
                SymbolChoice.COVERED: "In the campaign and in multiplayer. Needs no other disc.",
                SymbolChoice.GERMAN_PICTURES: "In the campaign only. Text and voices stay as they are."}[choice]
        if not self._needs_disc(choice):
            return said
        needed = " or ".join(disc_needs.RELEASES[release].short for release in self._state.discs_needed(choice))
        disc = self._disc_for(choice)
        found = f"it was found, about 1.2 GB is copied from {disc.name}" if disc else "it isn't added yet"
        return f"{said} Needs {needed} once: {found}.".strip()

    def _show_disc_link(self) -> None:
        """Beside the choice that lacks its disc; no game lacks two."""
        lacking = next((choice for choice in self._buttons if not self._state.why_not(choice) and
                        self._needs_disc(choice) and self._disc_for(choice) is None), None)
        if lacking is None:
            self._disc_link.grid_remove()
        else:
            self._disc_link.grid(row=self._first_row[lacking] + 2, column=0, sticky="w", padx=(px(22), 0))

    def _show_settings_of(self, choice: SymbolChoice) -> None:
        """The designs belong to the choice that uses them."""
        self._multiplayer.grid_remove()
        self._designs.frame.grid_remove()
        inside = {"column": 0, "sticky": "w", "padx": (px(26), 0), "pady": (px(4), 0)}
        if choice is SymbolChoice.COVERED:
            self._designs.frame.grid(row=5, **inside)
        elif choice is SymbolChoice.GERMAN_PICTURES and not self._state.built_from_german_disc:
            self._multiplayer.grid(row=9, **inside)
            if self._cover_multiplayer.get():
                self._designs.frame.grid(row=10, **inside)

    # ------------------------------------------------------------------ changing
    def _choose(self, choice: SymbolChoice) -> None:
        wants_german = choice is SymbolChoice.GERMAN_PICTURES
        covers = choice is SymbolChoice.COVERED or (wants_german and not self._state.built_from_german_disc)
        if self._state.files is None or wants_german == self._state.has_german_pictures:
            self._save_cover(covers)
        elif self._app._job_running():
            self.refresh()
        elif self._game_runs():
            self.refresh()
            self._app._info("Close the game first", "Call of Duty 3 has these files open: close it, then choose "
                                                    "again.", kind="warning")
        else:
            self._switch_files(choice, covers)

    def _switch_files(self, choice: SymbolChoice, covers: bool) -> None:
        output, wants_german = self._state.output, choice is SymbolChoice.GERMAN_PICTURES
        disc, releases = self._disc_for(choice), self._state.discs_needed(choice)

        def work(runner: common.Runner) -> str:
            if disc is not None:
                with self._app.my_games.readable_disc(str(disc)) as readable:
                    disc_needs.check_choice(Path(readable), releases, "This choice")
                    censored.add(Path(readable), output, runner.log, runner.cancel)
            if self._game_runs():            # it can be started while the disc's files are copied
                raise SetupError("Call of Duty 3 was started meanwhile: close it, then choose again. Nothing was "
                                 "switched.")
            switched = censored.set_censored(output, wants_german, runner.log, runner.cancel)
            if switched["lacking"] or switched["changed"]:
                raise SetupError(censored.status(output).summary())
            self._app.q.put(("call", lambda: self._save_cover(covers) if self._state.output == output else None))
            return ("The campaign now uses the German release's pictures." if wants_german else
                    "The campaign now uses the original pictures.") + " From the next level you load."
        self._app._start_task("Changing the campaign's pictures", work, actions=[])

    def _save_cover(self, covers: Optional[bool] = None) -> None:
        """Saves what the next texture pack draws. Without `covers`: as the boxes on the page are."""
        if covers is None:
            covers = self._chosen.get() == SymbolChoice.COVERED.value or self._cover_multiplayer.get()
        settings = self._designs.settings() if covers else censor_builtin.Settings()
        if settings == self._state.cover:
            self.refresh()
            return
        try:
            censor_builtin.save_settings(SymbolState.data_folder(self._state.output), settings)
        except (OSError, SetupError) as error:
            self.refresh()
            self._say(self._said, f"Not saved: {error}")
            return
        self._unpacked_change = True
        extra = self._app._user_textures_note(self._state.output, turn_on=True) if settings.on else ""
        self.refresh()
        self._say(self._said, f"{self.SAVED} {extra}".strip())

    def _game_runs(self) -> bool:
        try:
            return self._state.output is not None and game_settings.game_running(self._state.output)
        except Exception:  # noqa: BLE001 - a system that can't tell must not block the choice
            return False
