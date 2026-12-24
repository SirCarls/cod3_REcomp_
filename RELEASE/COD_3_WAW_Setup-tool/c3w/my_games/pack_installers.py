"""Puts found map packs into the games that can load them, and takes them out again."""
from __future__ import annotations

import threading
from pathlib import Path
from typing import Dict, FrozenSet, List, Optional

from .. import addons, disc_needs, x360_ports
from ..common import Log, SetupError
from .catalog import Game, GameCatalog
from .content_store import ContentStore
from .findings import FoundPack
from .waw_packages import WawPackages


class PackInstaller:
    """What the window asks of each game's installer. `output` is the output folder all games share."""

    def is_built(self, output: Path) -> bool:
        """Whether the game is there to take packs."""
        raise NotImplementedError

    def installed(self, output: Path) -> FrozenSet[str]:
        """The content ids of the packs that are in the game."""
        raise NotImplementedError

    def add(self, packs: List[FoundPack], output: Path, scratch: Path, cancel: threading.Event, log: Log) -> None:
        """SetupError says in plain words which file was refused and why."""
        raise NotImplementedError

    def remove(self, content_id: str, output: Path, log: Log) -> None:
        raise NotImplementedError

    def why_no_use(self, output: Path) -> str:
        """Why the packs in the game do nothing there, or ""."""
        return ""


class Cod3PackInstaller(PackInstaller):
    """Call of Duty 3's packs, through addons.py, which the command line uses too."""

    BUILT_MARK = "cod3_waw.json"

    def is_built(self, output: Path) -> bool:
        return (output / self.BUILT_MARK).is_file()

    def installed(self, output: Path) -> FrozenSet[str]:
        # An installed folder's last two letters are the drive number the game expects, not the package's own.
        return frozenset(self._content_id(addon) for addon in addons.read_registry(output) if addon.present)

    def add(self, packs: List[FoundPack], output: Path, scratch: Path, cancel: threading.Event, log: Log) -> None:
        addons.add(list(dict.fromkeys(pack.path for pack in packs)), output, scratch, cancel, log)

    def remove(self, content_id: str, output: Path, log: Log) -> None:
        for addon in addons.read_registry(output):
            if self._content_id(addon) == content_id:
                addons.remove(output, addon.id, log)

    def why_no_use(self, output: Path) -> str:
        """Multiplayer uses the packs, and a game built from some discs has none."""
        disc = disc_needs.release(disc_needs.game_disc(output))
        if disc is None or disc.multiplayer:
            return ""
        return f"Only multiplayer uses them, and a game built from {disc.short} has none."

    @staticmethod
    def _content_id(addon: "addons.Addon") -> str:
        return addon.id[:ContentStore.CONTENT_ID_LETTERS]


class WawPackInstaller(PackInstaller):
    """World at War's packs. Its program finds them through recomp_waw/src/waw_addons.cpp."""

    LIST_NAME = "addons_waw.json"

    def __init__(self) -> None:
        self._port = x360_ports.WAW
        self._packages = WawPackages()

    def is_built(self, output: Path) -> bool:
        return x360_ports.installed(self._port, output) is not None

    def installed(self, output: Path) -> FrozenSet[str]:
        there = self._store(output).installed()
        return frozenset(pack.content_id for pack in GameCatalog.WAW.packs if pack.kept_as in there)

    def add(self, packs: List[FoundPack], output: Path, scratch: Path, cancel: threading.Event, log: Log) -> None:
        store, refused = self._store(output), []
        for path in dict.fromkeys(pack.path for pack in packs):
            with self._packages.in_file(path, scratch, cancel, log) as packages:
                for file, checksum in packages:
                    try:
                        package = self._packages.check(file, checksum, path.name)
                        store.put(file, package.package_name, package.name, cancel, log)
                    except SetupError as error:
                        refused.append(str(error))
        if refused:
            raise SetupError("\n".join(refused))

    def remove(self, content_id: str, output: Path, log: Log) -> None:
        pack = GameCatalog.WAW.pack(content_id)
        if pack is not None:
            self._store(output).take_out(pack.kept_as, log)

    def _store(self, output: Path) -> ContentStore:
        return ContentStore(output / self._port.subdir, GameCatalog.WAW.title_id, self.LIST_NAME)


class PackInstallers:
    """Which game's packs can be added, and by what."""

    def __init__(self) -> None:
        self._by_game: Dict[str, PackInstaller] = {GameCatalog.COD3.id: Cod3PackInstaller(),
                                                   GameCatalog.WAW.id: WawPackInstaller()}

    def for_game(self, game: Game) -> Optional[PackInstaller]:
        return self._by_game.get(game.id)
