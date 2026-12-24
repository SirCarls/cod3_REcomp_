"""One place to add discs and map packs: the player picks files or a folder on any game's Set up page, and every game
takes what belongs to it. The finding is in c3w/my_games/, the panel on each page in gui_my_games_panel.py; this runs
the look in the background and gives each game its disc."""
from __future__ import annotations

import contextlib
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import filedialog
from typing import Callable, Dict, FrozenSet, Iterable, Iterator, List, Optional, Tuple

from . import common, deps, disc_files, x360_ports
from .gui_my_games_panel import MyGamesPanel
from .gui_my_games_remove import RemovePacksWindow
from .gui_pages import clean_path_text
from .my_games.catalog import Game, GameCatalog, MapPack
from .my_games.file_recogniser import FileRecogniser
from .my_games.finder import Finder
from .my_games.findings import Finding, FoundDisc, FoundPack, NotUsable
from .my_games.known_archives import KnownArchives
from .my_games.pack_installers import PackInstallers
from .my_games.packed_file import SevenZipSource
from .my_games.shelf import Shelf
from .my_games.unpacked_files import UnpackedFiles, UnpackingFolder
from .my_games.wording import GameWords, LookWords, joined


class MyGames:
    """What the player has, for the whole window. Everything here runs on the window's thread but the work given to
    `_in_background`."""

    FILES_SETTING = "my_games_files"          # the found files, looked at again when the window opens
    REMOVED_SETTING = "my_games_removed_packs"   # packs the player took out, which only the player puts back
    ARCHIVES_SETTING = "my_games_archives"       # what was in packed files, so they aren't gone through again
    SECONDS_BETWEEN_NOTES = 0.15

    def __init__(self, app, saved: dict) -> None:
        self.app = app
        self.sources: Dict[str, tk.StringVar] = {     # where each game's disc to build from is kept
            GameCatalog.COD3.id: app.v_iso, GameCatalog.BIG_RED_ONE.id: app.v_bro_source,
            GameCatalog.FINEST_HOUR.id: app.v_fh_source,
            **{game_id: app.port_vars[game_id]["source"] for game_id in x360_ports.PORT_ORDER}}
        self._work = ""                           # the work folder's setting; jobs may not ask the window for it
        self._follow_work_folder()
        app.v_work.trace_add("write", lambda *_: self._follow_work_folder())
        self.catalog = GameCatalog(self.sources)
        self.shelf = Shelf()
        self.installers = PackInstallers()
        self.note = tk.StringVar(app.root)
        self._known_archives = KnownArchives(self.catalog, saved.get(self.ARCHIVES_SETTING))
        self._recogniser = FileRecogniser(self.catalog, SevenZipSource(self._find_seven_zip,
                                                                       self._download_seven_zip), self._known_archives)
        self.unpacked = UnpackedFiles(self._recogniser.archives)
        self._chosen: Dict[str, Optional[Finding]] = {}
        self._panels: List[MyGamesPanel] = []
        self._looking: Optional[threading.Event] = None
        self._adding_packs = False
        self._remembered = [Path(name) for name in self._saved_texts(saved, self.FILES_SETTING)]
        self._removed_packs = set(self._saved_texts(saved, self.REMOVED_SETTING))

    @staticmethod
    def _saved_texts(saved: dict, key: str) -> List[str]:
        """The settings file can be edited by hand, so anything but texts is left out."""
        texts = saved.get(key)
        return [text for text in texts if isinstance(text, str) and text] if isinstance(texts, list) else []

    # ------------------------------------------------------------------ the pages
    def panel(self, page, game_id: str, row: int) -> MyGamesPanel:
        panel = MyGamesPanel(self, page, self.catalog.game(game_id), row)
        self._panels.append(panel)
        return panel

    def refresh(self) -> None:
        for panel in self._panels:
            panel.refresh()

    def settings(self) -> dict:
        files = [str(path) for path in self.shelf.files_to_remember()] or [str(path) for path in self._remembered]
        return {self.FILES_SETTING: files, self.REMOVED_SETTING: sorted(self._removed_packs),
                self.ARCHIVES_SETTING: self._known_archives.to_save()}

    # ------------------------------------------------------------------ looking
    def start(self) -> None:
        """When the window opens: the discs chosen before, the files found before and the input folder."""
        for game_id, source in self.sources.items():
            source.trace_add("write", lambda *_, changed=game_id: self._check_chosen(changed))
            self._check_chosen(game_id)
        self._in_background(self._clear_after_a_crash)
        input_folder = [self.app.input_dir] if Path(self.app.input_dir).is_dir() else []
        self._look([path for path in self._remembered if path.exists()] + input_folder, asked=False)

    def add_files(self) -> None:
        chosen = filedialog.askopenfilenames(parent=self.app.root, title="Your discs, map packs and updates",
                                             filetypes=[("All files", "*")])
        self._look([Path(name) for name in chosen], asked=True)

    def add_folder(self) -> None:
        chosen = filedialog.askdirectory(parent=self.app.root, title="The folder with your discs and map packs",
                                         mustexist=True)
        self._look([Path(chosen)] if chosen else [], asked=True)

    @property
    def is_looking(self) -> bool:
        return self._looking is not None

    def stop(self) -> None:
        if self._looking is not None:
            self._looking.set()

    def _look(self, picked: List[Path], asked: bool) -> None:
        if not picked or self.is_looking:
            return
        stop = self._looking = threading.Event()
        finder = Finder(self._recogniser, stop, self._own_folders(), self._note_writer() if asked else
                        lambda path: None, may_ask=asked)

        def look() -> None:
            found: List[Finding] = []
            try:
                for finding in finder.look(picked):
                    found.append(finding)
            except common.Cancelled:
                pass                             # what was found until then still counts
            finally:
                self._on_window(lambda: self._looked(found, asked, stop.is_set()))

        self.note.set("Looking..." if asked else "")
        self.refresh()
        self._in_background(look)

    def _looked(self, found: List[Finding], asked: bool, stopped: bool) -> None:
        self._looking = None
        if asked:
            self.shelf.forget_not_usable()       # the list of unusable files is about the last look only
            self._removed_packs -= {pack.content_id for pack in found if isinstance(pack, FoundPack)}
        else:
            found = [finding for finding in found if self._worth_showing_at_start(finding)]
        new = self.shelf.add(found)
        self.note.set(("Stopped. " if stopped else "") + LookWords.after(new) if asked else "")
        for game in self.catalog.games_in_the_tool():
            self._give_a_disc(game)
        self._share_with_other_pages()
        self.refresh()
        self.add_packs()

    def _worth_showing_at_start(self, finding: Finding) -> bool:
        if isinstance(finding, FoundPack):
            return finding.content_id not in self._removed_packs
        return not isinstance(finding, NotUsable)

    def _own_folders(self) -> List[Path]:
        """What this tool made isn't something the player adds."""
        texts = (self.app.v_out.get(), self.app.v_work.get())
        return [Path(text.strip()).expanduser() for text in texts if text.strip()]

    def _note_writer(self) -> Callable[[Path], None]:
        """Shows the file being looked at, but not each of thousands."""
        last = [0.0, 0]

        def write(path: Path) -> None:
            last[1] += 1
            now = time.monotonic()
            if now - last[0] >= self.SECONDS_BETWEEN_NOTES:
                last[0] = now
                text = f"Looking... {last[1]} files, now {path.name}"
                self._on_window(lambda: self.note.set(text) if self.is_looking else None)
        return write

    # ------------------------------------------------------------------ the disc to build from
    def chosen(self, game: Game) -> Optional[Finding]:
        return self._chosen.get(game.id)

    def choose(self, disc: FoundDisc) -> None:
        self.sources[disc.game.id].set(str(disc.path))

    def _give_a_disc(self, game: Game) -> None:
        """A game without a disc that works gets the best one found; a choice that works stays."""
        chosen, best = self.chosen(game), self.shelf.best_disc(game)
        works = isinstance(chosen, FoundDisc) and chosen.usable and chosen.game.id == game.id
        if best is not None and not works:
            self.choose(best)

    def _check_chosen(self, game_id: str) -> None:
        """Finds out what the path in a game's disc setting is, whoever set it."""
        text = clean_path_text(self.sources[game_id].get())
        if not text:
            self._chosen[game_id] = None
            self.refresh()
            return

        def check() -> None:
            finding = next(iter(Finder(self._recogniser).look([Path(text)])), None)
            self._on_window(lambda: self._checked(game_id, text, finding))
        self._in_background(check)

    def _checked(self, game_id: str, text: str, finding: Optional[Finding]) -> None:
        if clean_path_text(self.sources[game_id].get()) != text:
            return                               # another disc was chosen meanwhile
        self._chosen[game_id] = finding
        if isinstance(finding, FoundDisc):
            self.shelf.add([finding])
        self._give_a_disc(self.catalog.game(game_id))
        self._share_with_other_pages()
        self.refresh()

    # ------------------------------------------------------------------ packed discs
    def _follow_work_folder(self) -> None:
        self._work = self.app.v_work.get().strip()

    def work_folder(self) -> Path:
        return Path(self._work or common.default_work_dir())

    def room_to_unpack(self) -> Optional[int]:
        try:
            return common.free_space(self.work_folder().parent)
        except OSError:
            return None

    @contextlib.contextmanager
    def readable_disc(self, source: str) -> Iterator[str]:
        """For a job: where the disc can be read from while the job runs. A packed one is unpacked for it."""
        if not source.strip():
            yield source
            return
        with self.unpacked.disc(Path(clean_path_text(source)), self.work_folder(), self.app.log,
                                self.app.cancel) as disc:
            yield str(disc)

    def check_packed(self, game_id: str, source: str) -> Optional[Tuple[Optional[FoundDisc], str]]:
        """For a page's own check of its disc: the disc if the game can be built from it, and what to say. None when
        the disc isn't packed, which the page then reads itself."""
        path = Path(clean_path_text(source))
        try:
            if not self.unpacked.is_packed(path):
                return None
        except OSError:
            return None
        finding = next(iter(Finder(self._recogniser).look([path])), None)
        said = GameWords(self.catalog.game(game_id), self.shelf).disc(finding, self.room_to_unpack()).text
        works = isinstance(finding, FoundDisc) and finding.usable and finding.game.id == game_id
        return (finding if works else None), said

    def _find_seven_zip(self) -> Optional[Path]:
        return deps.find_seven_zip(self.work_folder() / "tools")

    def _download_seven_zip(self) -> Optional[Path]:
        """Asks the player first, as for every download."""
        if not self.app._job_running():
            self.app.cancel.clear()              # an earlier job's Cancel is no answer to this question
        common.APPROVAL.ask = self.app._ask_approval
        stop = self._looking or threading.Event()
        try:
            deps.fetch_seven_zip(self.work_folder() / "tools", common.Runner(self.app.log, stop), self.app.log, stop)
        except common.SetupError as error:
            self.app.log.warn(str(error))
        return self._find_seven_zip()

    def _clear_after_a_crash(self) -> None:
        try:
            UnpackingFolder(self.work_folder()).clear_after_a_crash()
        except (common.SetupError, OSError) as error:
            self.app.log.debug(f"unpacked files of an earlier run stay: {error}")

    # ------------------------------------------------------------------ what other pages need
    def cod3_discs(self) -> Dict[str, Path]:
        """Call of Duty 3's discs by release (disc_files.Disc.key), for the voices and the German pictures."""
        found = {}
        for disc in self.shelf.discs(GameCatalog.COD3):
            release = disc_files.disc_by_xex(disc.program)
            if release is not None:
                found[release.key] = disc.path
        return found

    def _share_with_other_pages(self) -> None:
        self.app._input_cod3 = {disc.program: disc.path for disc in self.shelf.discs(GameCatalog.COD3)}
        images = [disc.path for disc in self.shelf.discs(GameCatalog.WAW)
                  if disc.path.is_file() and not disc.unpacks_to]
        if images and not self.app.v_xbox.get().strip():
            self.app.v_xbox.set(str(images[0]))
        patches = [str(patch.path) for patch in self.shelf.pc_patches() if str(patch.path) not in self.app.packs]
        if patches:
            self.app._set_packs(self.app.packs + patches)
        self.app._refresh_disc_needs()

    # ------------------------------------------------------------------ map packs
    def output(self) -> Optional[Path]:
        text = clean_path_text(self.app.v_out.get())
        return Path(text) if text else None

    def is_built(self, game: Game) -> bool:
        """Packs only go into a game that is there, so nothing is copied into some folder of the player's own."""
        output, installer = self.output(), self.installers.for_game(game)
        return output is not None and installer is not None and installer.is_built(output)

    def installed_packs(self, game: Game) -> FrozenSet[str]:
        return self.installers.for_game(game).installed(self.output()) if self.is_built(game) else frozenset()

    def packs_wait_for(self, game: Game) -> str:
        """When found packs get into the game, as the end of a sentence."""
        if not self.is_built(game):
            return "after the first Build"
        if self.app._job_running():
            return "when the running job ends"
        return "now"

    def add_packs(self) -> None:
        """Copies found packs into their games. Called again after each job and when the output folder changes."""
        if self.app._job_running() or self._adding_packs:
            return
        output = self.output()
        waiting = {game: packs for game in self.catalog.games_in_the_tool() if (packs := self._packs_to_add(game))}
        if not waiting:
            return
        work, stop = self.work_folder(), threading.Event()
        self._adding_packs = True

        def add() -> None:
            problems = []
            for game, packs in waiting.items():
                try:
                    with self.unpacked.packs(packs, work, self.app.log, stop) as ready:
                        self.installers.for_game(game).add(ready, output, work / "scratch" / "addons", stop,
                                                           self.app.log)
                except (common.SetupError, OSError) as error:
                    problems.append(str(error))
            self._on_window(lambda: self._added(list(waiting.values()), problems))

        self.app.v_status.set("Adding map packs...")
        self._in_background(add)

    def _packs_to_add(self, game: Game) -> List[FoundPack]:
        if not self.is_built(game):
            return []
        installed = self.installed_packs(game)
        return [pack for pack in self.shelf.packs(game) if pack.known and pack.content_id not in installed]

    def _added(self, packs: Iterable[List[FoundPack]], problems: List[str]) -> None:
        self._adding_packs = False
        self.app.v_status.set("Some map packs weren't added." if problems else "Map packs added.")
        if problems:
            self.shelf.take_away([pack for of_one_game in packs for pack in of_one_game])
            self.app._info("Map packs", "\n\n".join(problems), kind="warning")
        self.refresh()

    def ask_to_remove(self, game: Game) -> None:
        installed = self.installed_packs(game)
        RemovePacksWindow(self.app.root, game, [pack for pack in game.packs if pack.content_id in installed],
                          lambda packs: self._remove(game, packs))

    def _remove(self, game: Game, packs: List[MapPack]) -> None:
        if self.app._job_running() or self._adding_packs:
            self.app.v_status.set("Busy: wait for the job running now, or cancel it.")
            return
        output, installer = self.output(), self.installers.for_game(game)

        def remove() -> None:
            for pack in packs:
                installer.remove(pack.content_id, output, self.app.log)
            self._on_window(lambda: self._removed(game, packs))
        self.app._bg(remove, "Removing map packs...")

    def _removed(self, game: Game, packs: List[MapPack]) -> None:
        """A removed pack isn't put back from the file it came from, until the player adds that file again."""
        gone = {pack.content_id for pack in packs}
        self._removed_packs |= gone
        self.shelf.take_away([pack for pack in self.shelf.packs(game) if pack.content_id in gone])
        self.app.v_status.set(f"Removed {joined([pack.name for pack in packs])}.")
        self.refresh()

    # ------------------------------------------------------------------ threads
    def _on_window(self, action: Callable[[], None]) -> None:
        self.app.q.put(("call", action))

    @staticmethod
    def _in_background(work: Callable[[], None]) -> None:
        threading.Thread(target=work, daemon=True).start()
