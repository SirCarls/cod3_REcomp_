"""Tests for the one choice about the Nazi flags and insignia (c3w/symbol_choice.py, c3w/gui_symbol_choice.py). Made-up
files only; no game data. The window's part needs a display and is skipped without one."""
import contextlib
import sys
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import test_disc_needs as made_up  # noqa: E402  its small discs and games
from c3w import censor_builtin, censored, common  # noqa: E402
from c3w.symbol_choice import SymbolChoice, SymbolState  # noqa: E402

SHOWN, COVERED, GERMAN = SymbolChoice.SHOWN, SymbolChoice.COVERED, SymbolChoice.GERMAN_PICTURES
COVER = censor_builtin.Settings(flags="trans", insignia="custom", insignia_color="#123456")


class Case(unittest.TestCase):
    setUp, tearDown, game = (made_up.DiscNeeds.setUp, made_up.DiscNeeds.tearDown, made_up.DiscNeeds.game)

    def add_disc(self, game: Path, release: str) -> None:
        censored.add(self.game(release, "disc of " + release) / "assets", game, common.Log(sinks=[]))


class StateTests(Case):
    def test_nothing_built(self):
        for output in (None, self.tmp / "nothing"):
            state = SymbolState.of_game(output)
            self.assertEqual((state.choice, state.is_built), (SHOWN, False))
            self.assertIn("Build the game first", state.why_not(COVERED))

    def test_a_usa_game(self):
        game = self.game("usa_europe")
        state = SymbolState.of_game(game)
        self.assertEqual(state.choice, SHOWN)
        self.assertEqual(state.discs_needed(GERMAN), ("germany",))
        self.assertEqual(state.discs_needed(SHOWN), ())
        self.assertEqual([state.why_not(choice) for choice in SymbolChoice], ["", "", ""])
        censor_builtin.save_settings(SymbolState.data_folder(game), COVER)
        self.assertEqual(SymbolState.of_game(game).choice, COVERED)

    def test_the_german_pictures_win_over_the_covers(self):
        game = self.game("usa_europe")
        censor_builtin.save_settings(SymbolState.data_folder(game), COVER)
        self.add_disc(game, "germany")
        self.assertEqual(SymbolState.of_game(game).discs_needed(GERMAN), ())
        censored.set_censored(game, True, common.Log(sinks=[]))
        self.assertEqual(SymbolState.of_game(game).choice, GERMAN)

    def test_a_german_game_only_offers_what_works(self):
        state = SymbolState.of_game(self.game("germany"))
        self.assertEqual(state.choice, GERMAN)
        self.assertEqual(state.discs_needed(SHOWN), ("usa_europe", "europe_fr_es_it"))
        self.assertIn("German disc", state.why_not(COVERED))
        self.assertEqual((state.why_not(SHOWN), state.why_not(GERMAN)), ("", ""))

    def test_a_japanese_game_cant_take_the_german_pictures(self):
        state = SymbolState.of_game(self.game("japan"))
        self.assertTrue(state.why_not(GERMAN))
        self.assertEqual(state.why_not(COVERED), "")


class PanelTests(Case):
    """The panel with a stand-in for the window, whose jobs run at once."""

    def setUp(self):
        super().setUp()
        try:
            import tkinter
            self.root = tkinter.Tk()
        except Exception as error:  # noqa: BLE001 - tkinter.TclError without a display
            made_up.DiscNeeds.tearDown(self)
            self.skipTest(f"no display here ({error})")
        self.addCleanup(self.root.destroy)
        self.discs = {}
        self.failed = []
        self.app = SimpleNamespace(
            root=self.root, my_games=SimpleNamespace(cod3_discs=lambda: self.discs, add_files=lambda: None,
                                                      readable_disc=contextlib.nullcontext),
            q=SimpleNamespace(put=lambda message: message[1]()), log=common.Log(sinks=[]), running=False,
            _out_path=lambda: self.output, _job_running=lambda: self.app.running,
            _user_textures_note=lambda output, turn_on: "", _info=lambda *args, **more: self.failed.append(args),
            _start_task=self.run_job)
        self.output = self.game("usa_europe")

    def run_job(self, name, work, actions):
        try:
            work(common.Runner(self.app.log, threading.Event()))
        except common.SetupError as error:
            self.failed.append(error)
        self.panel.refresh()

    def open_panel(self):
        from tkinter import ttk

        from c3w.gui_symbol_choice import SymbolChoicePanel
        self.panel = SymbolChoicePanel(self.app, ttk.Frame(self.root))
        return self.panel

    def states(self) -> list:
        return [str(self.panel._buttons[choice].cget("state")) for choice in (SHOWN, COVERED, GERMAN)]

    def pick(self, choice: SymbolChoice) -> None:
        self.panel._buttons[choice].invoke()

    def test_covering_and_back(self):
        self.open_panel()
        self.assertEqual(self.states(), ["normal", "normal", "disabled"])      # no German disc yet
        self.pick(COVERED)
        saved = censor_builtin.load_settings(SymbolState.data_folder(self.output))
        self.assertEqual((saved.flags, saved.insignia), ("rainbow", "blend"))
        self.pick(SHOWN)
        self.assertFalse(censor_builtin.load_settings(SymbolState.data_folder(self.output)).on)

    def test_the_german_disc_that_was_found_is_used(self):
        self.discs["germany"] = self.game("germany", "german disc") / "assets"
        self.open_panel()
        self.pick(GERMAN)
        self.assertEqual(self.failed, [])
        state = SymbolState.of_game(self.output)
        self.assertEqual((state.choice, state.cover.on), (GERMAN, True))       # multiplayer stays covered
        self.panel._multiplayer.invoke()
        self.assertFalse(SymbolState.of_game(self.output).cover.on)
        self.pick(SHOWN)
        self.assertEqual(SymbolState.of_game(self.output).choice, SHOWN)

    def test_a_wrong_disc_changes_nothing(self):
        self.discs["germany"] = self.game("japan", "wrong disc") / "assets"
        self.open_panel()
        self.pick(GERMAN)
        self.assertEqual(len(self.failed), 1)
        self.assertEqual(SymbolState.of_game(self.output).choice, SHOWN)
        self.assertEqual(self.panel._chosen.get(), SHOWN.value)

    def test_a_german_game(self):
        self.output = self.game("germany", "german game")
        self.discs["usa_europe"] = self.game("usa_europe", "usa disc") / "assets"
        self.open_panel()
        self.assertEqual(self.states(), ["normal", "disabled", "normal"])
        self.pick(SHOWN)
        self.assertEqual(self.failed, [])
        self.assertEqual(SymbolState.of_game(self.output).choice, SHOWN)
        self.assertFalse(SymbolState.of_game(self.output).cover.on)
        self.pick(GERMAN)
        self.assertFalse(SymbolState.of_game(self.output).cover.on)

    def test_nothing_can_be_picked_while_a_job_runs_or_before_a_build(self):
        self.open_panel()
        self.panel.allow(False)
        self.assertEqual(self.states(), ["disabled"] * 3)
        self.output = self.tmp / "nothing"
        self.panel.refresh()
        self.assertEqual(self.states(), ["disabled"] * 3)

    def test_another_folder_without_covers_shows_the_first_designs(self):
        censor_builtin.save_settings(SymbolState.data_folder(self.output), COVER)
        self.open_panel()
        self.assertEqual(self.panel._designs.settings(), COVER)
        self.output = self.game("usa_europe", "second")
        self.panel.refresh()
        self.assertEqual(self.panel._designs.settings(), censor_builtin.Settings("rainbow", "blend"))


if __name__ == "__main__":
    unittest.main()
