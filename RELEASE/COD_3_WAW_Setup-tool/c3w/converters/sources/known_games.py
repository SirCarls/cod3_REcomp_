"""The Calls of Duty for the PC and the Xbox 360: how a game's folder is told apart, and what the converters get out of
it.

This is only for telling the player what to expect of the folder they picked, and what to do about a game that keeps
its files locked. The readers never ask which game a file is from: each looks at the file itself, so a pack or a mod
of a game that isn't in this list is read all the same."""
from __future__ import annotations

import posixpath
from enum import Enum
from fnmatch import fnmatchcase
from typing import Dict, Iterable, Optional, Tuple

from ..format_tables import FormatTables


class Getting(Enum):
    """How the converters get one kind of thing out of a game."""
    DIRECTLY = "directly"             # from the game's own files
    AFTER_EXPORT = "after_export"     # the game keeps them packed in a way this tool doesn't open; an exporter does
    NEVER = "never"                   # the game has none
    ON_PC = "on_pc"                   # not from the console's files, but from the PC version's
    NOTHING_TO_ADD = "nothing_to_add"             # it is the game that this tool adds camos and arms to


class KnownGame:
    """One Call of Duty, for the PC or for an Xbox 360."""
    WORDS: Dict[Tuple[str, Getting], str] = {
        ("gloves", Getting.DIRECTLY): "its first-person arms are read from the game's own files",
        ("gloves", Getting.AFTER_EXPORT):
            "its models are packed in a way this tool doesn't open. Export its first-person arms with a model exporter "
            "(.semodel, .cast or XMODEL_EXPORT files, with their pictures) and pick the folder they were saved in",
        ("camos", Getting.DIRECTLY): "its camo pictures are read from the game's own files",
        ("camos", Getting.AFTER_EXPORT):
            "its pictures are packed in a way this tool doesn't open. Export its camo pictures (.dds, .png, .tga, .bmp "
            "or .iwi files) and pick the folder they were saved in",
        ("camos", Getting.NEVER):
            "it has no camos for its guns. A mod of it may have some: pick the mod's folder. Any picture can be made "
            "one too: pick the picture itself",
        ("gloves", Getting.ON_PC):
            "its models are packed for the console in a way this tool doesn't open. If you have the game for the PC, "
            "pick that one's folder",
        ("camos", Getting.ON_PC):
            "its pictures are packed for the console in a way this tool doesn't open. If you have the game for the "
            "PC, pick that one's folder",
        ("gloves", Getting.NOTHING_TO_ADD): "it is the game that the arms are for, and has its own already",
        ("camos", Getting.NOTHING_TO_ADD): "it is the game that the camos are for, and has none of its own",
    }

    def __init__(self, title: str, programs: Iterable[str], gloves: Getting, camos: Getting) -> None:
        """programs: the names of the game's programs, in small letters and without their ending; "*" stands for
        anything. One of them is enough to know the game by. For an Xbox 360's, Microsoft's numbers of it instead."""
        self.title = title
        self.programs = tuple(programs)
        self._getting = {"gloves": gloves, "camos": camos}

    def has_program(self, name: str) -> bool:
        return any(fnmatchcase(name, program) for program in self.programs)

    def advice(self, kind: str) -> str:
        """What to tell a player who wants this kind of thing ("camos", "gloves") from this game."""
        return f"{self.title}: {self.WORDS[kind, self._getting[kind]]}."

    def gives(self, kind: str) -> bool:
        """True when the converters read this kind of thing from the game's own files."""
        return self._getting[kind] is Getting.DIRECTLY

    def is_locked_for(self, kind: str) -> bool:
        """True when only a ripper, or an exporter that the player uses, gets this kind of thing out of it."""
        return self._getting[kind] is Getting.AFTER_EXPORT

    def has_none(self, kind: str) -> bool:
        return self._getting[kind] is Getting.NEVER

    def is_this_game(self) -> bool:
        """True for Call of Duty 3 itself, which the converter imports into."""
        return all(how is Getting.NOTHING_TO_ADD for how in self._getting.values())


class KnownGames:
    """The list in tables/games.json."""
    _TABLE = FormatTables.read("games")
    PROGRAM_ENDINGS = tuple(_TABLE["program_endings"])
    ALL: Tuple[KnownGame, ...] = tuple(
        KnownGame(row["title"], row["programs"], Getting(row["gloves"]), Getting(row["camos"]))
        for row in _TABLE["games"])
    XBOX_360: Tuple[KnownGame, ...] = tuple(
        KnownGame(row["title"] + " (Xbox 360)", row["numbers"], Getting(row["gloves"]), Getting(row["camos"]))
        for row in _TABLE["xbox_360"])

    @classmethod
    def with_program_among(cls, names: Iterable[str]) -> Optional[KnownGame]:
        """The game that a folder with these files and folders is of (a Mac's program is a folder); None when it is of
        none of them."""
        programs = {stem for stem, ending in map(posixpath.splitext, map(str.lower, names))
                    if ending in cls.PROGRAM_ENDINGS}
        return next((game for game in cls.ALL if any(map(game.has_program, programs))), None)

    @classmethod
    def with_number(cls, number: str) -> Optional[KnownGame]:
        """The Xbox 360 game with Microsoft's number ("415607e6")."""
        return next((game for game in cls.XBOX_360 if game.has_program(number)), None)
