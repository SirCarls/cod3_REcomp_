"""Tells which game a disc is, and whether the tool can build from it."""
from __future__ import annotations

import hashlib
import re
from pathlib import Path
from typing import Callable, Dict, List, Tuple

from .. import bro, disc_files as cod3_discs, disc_needs, fh, x360_ports
from ..common import SetupError
from ..pipeline import KNOWN_XEX
from .catalog import Game, GameCatalog
from .disc_files import DiscFiles, DiscProgram
from .file_headers import NotThatKind, XexTitle
from .findings import Finding, FoundDisc, NotUsable
from .languages import LanguageNames, Languages


class DiscRecogniser:
    """Finds the program on a disc and asks the right console's part about it."""
    ANOTHER_GAME = "A disc of another game"

    def __init__(self, catalog: GameCatalog) -> None:
        self._consoles: Dict[str, Callable[[Path, DiscProgram], Finding]] = {
            "default.xex": Xbox360Discs(catalog).recognise, "default.xbe": XboxDiscs(catalog).recognise}

    def recognise(self, path: Path) -> Finding:
        """Raises SetupError or OSError when it isn't a disc or can't be read."""
        with DiscFiles(path) as disc:
            program = disc.program()
        return self.without_a_program(path) if program is None else self.by_program(path, program)

    def by_program(self, path: Path, program: DiscProgram) -> Finding:
        return self._consoles[program.name](path, program)

    @staticmethod
    def without_a_program(path: Path) -> Finding:
        return NotUsable(path, "A disc without a game", "It has no default.xex or default.xbe.")


class Xbox360Discs:
    """Knows the Xbox 360 releases by their program's checksum, and any other disc by its title id."""
    # Best first: only the USA/Europe disc has the multiplayer program the port knows.
    COD3_RELEASES = {disc_needs.USA: "USA/Europe", disc_needs.FR_ES_IT: "French, Spanish, Italian",
                     disc_needs.GERMANY: "German", disc_needs.JAPAN: "Japanese"}

    def __init__(self, catalog: GameCatalog) -> None:
        self._catalog = catalog

    def recognise(self, path: Path, program: DiscProgram) -> Finding:
        checksum = hashlib.sha1(program.data).hexdigest()
        cod3 = cod3_discs.disc_by_xex(checksum)
        if cod3 is not None:
            problem = "" if checksum in KNOWN_XEX else "The game can't be built from this release."
            return FoundDisc(path, self._catalog.COD3, checksum, self.COD3_RELEASES[cod3.key],
                             list(self.COD3_RELEASES).index(cod3.key), problem,
                             disc_needs.RELEASES[cod3.key].voices, disc_needs.GIVES[cod3.key])
        for port in x360_ports.PORTS.values():
            if checksum == port.programs[0].sha1:
                return FoundDisc(path, self._catalog.game(port.id), checksum, "",
                                 languages=LanguageNames.of_files(program.files))
        return self._by_title(path, program, checksum)

    def _by_title(self, path: Path, program: DiscProgram, checksum: str) -> Finding:
        try:
            game = self._catalog.by_title_id(XexTitle.read(program.data))
        except NotThatKind:
            game = None
        if game is None:
            return NotUsable(path, DiscRecogniser.ANOTHER_GAME, "None of this tool's games is on it.")
        if not self._catalog.in_the_tool(game):
            return NotUsable(path, f"A {game.name} disc", "That game isn't in this tool.")
        return FoundDisc(path, game, checksum, "other release", 99,
                         f"It's another release of {game.name} than the one the tool can build.",
                         LanguageNames.of_files(program.files))


class XboxDiscs:
    """Knows the original Xbox releases by their program's checksum, and any other disc by its title."""
    BIG_RED_ONE_RELEASES: Dict[str, str] = {
        "3b50372b121dc4e51b2b3dbda7cba19d": "Collector's Edition",
        "96b46e06c8181e31800c97aa0c73a62f": "World",
        "1eb034b61c1462328f95b2b65205df21": "French, Spanish, Italian",
        "43293b5fb91f7f3595a87af2a652474f": "German",
    }
    CERTIFICATE_AREA = 65536         # the program's name is in its first pages

    def __init__(self, catalog: GameCatalog) -> None:
        self._catalog = catalog
        self._finest_hour = fh.read_discs()

    def recognise(self, path: Path, program: DiscProgram) -> Finding:
        checksum = hashlib.md5(program.data).hexdigest()
        if checksum in bro.KNOWN_XBE:
            releases: List[str] = list(self.BIG_RED_ONE_RELEASES)
            return FoundDisc(path, self._catalog.BIG_RED_ONE, checksum, self.BIG_RED_ONE_RELEASES.get(checksum, ""),
                             releases.index(checksum) if checksum in releases else len(releases),
                             languages=LanguageNames.of_files(program.files))
        row = self._finest_hour.get(checksum)
        if row is not None:
            release = row.name.split(",")[0].split(" v")[0]       # "Europe v3 (En,Fr,Es,It), certificate ..."
            problem = "" if row.loader_back_edge else "The game can't be built from this release yet."
            return FoundDisc(path, self._catalog.FINEST_HOUR, checksum, release, 0 if not problem else 1, problem,
                             self._in_the_name(row.name) or LanguageNames.of_files(program.files))
        return self._by_name(path, program, checksum)

    @staticmethod
    def _in_the_name(release: str) -> Tuple[str, ...]:
        """"Europe v3 (En,Fr,Es,It), certificate version 3"."""
        return Languages.sorted(Languages.code(word) for word in re.findall(r"\b[A-Z][a-z]\b", release))

    def _by_name(self, path: Path, program: DiscProgram, checksum: str) -> Finding:
        try:
            title = bro.xbe_info(program.data[:self.CERTIFICATE_AREA]).title
        except SetupError:
            title = ""
        for game in (self._catalog.BIG_RED_ONE, self._catalog.FINEST_HOUR):
            if game.name.lower() in title.lower():
                return self._other_release(path, game, checksum, program)
        if title == self._catalog.COD3.name:
            return NotUsable(path, "Call of Duty 3 for the original Xbox", "The tool builds the Xbox 360 version: "
                             "it needs that disc.")
        return NotUsable(path, DiscRecogniser.ANOTHER_GAME, f"It's {title}." if title else
                         "None of this tool's games is on it.")

    def _other_release(self, path: Path, game: Game, checksum: str, program: DiscProgram) -> FoundDisc:
        problem = f"It's another release of {game.name} than the ones the tool can build."
        if game is self._catalog.FINEST_HOUR and not self._finest_hour:
            problem = "The tool's own list of its releases (fh/config/discs.tsv) is missing. Get the tool again."
        return FoundDisc(path, game, checksum, "other release", 99, problem, LanguageNames.of_files(program.files))
