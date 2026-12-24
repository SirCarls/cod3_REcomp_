"""The Calls of Duty for the PC: how a game's folder is told apart, and what the converters get out of it.

This is only for telling the player what to expect of the folder they picked, and what to do about a game that keeps
its files locked. The readers never ask which game a file is from: each looks at the file itself, so a pack or a mod
of a game that isn't in this list is read all the same."""
from __future__ import annotations

from enum import Enum
from typing import Dict, Iterable, Optional, Tuple


class Getting(Enum):
    """How the converters get one kind of thing out of a game."""
    DIRECTLY = 1          # from the game's own files
    AFTER_EXPORT = 2      # the game keeps them packed in a way this tool doesn't open; an exporter does
    NEVER = 3             # the game has none


class KnownGame:
    """One Call of Duty for the PC."""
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
    }

    def __init__(self, title: str, programs: Iterable[str], gloves: Getting, camos: Getting) -> None:
        """programs: the game's .exe files, in small letters. One of them is enough to know the game by."""
        self.title = title
        self.programs = frozenset(programs)
        self._getting = {"gloves": gloves, "camos": camos}

    def advice(self, kind: str) -> str:
        """What to tell a player who wants this kind of thing ("camos", "gloves") from this game."""
        return f"{self.title}: {self.WORDS[kind, self._getting[kind]]}."

    def gives(self, kind: str) -> bool:
        """True when the converters read this kind of thing from the game's own files."""
        return self._getting[kind] is Getting.DIRECTLY

    def has_none(self, kind: str) -> bool:
        return self._getting[kind] is Getting.NEVER


class KnownGames:
    """Program names: the ones marked * were seen in real game folders; the others are those that the exporter
    Greyhound (github.com/Scobalula/Greyhound) looks for."""
    _FIRST = dict(gloves=Getting.DIRECTLY, camos=Getting.NEVER)
    _MIDDLE = dict(gloves=Getting.DIRECTLY, camos=Getting.DIRECTLY)
    _PACKED = dict(gloves=Getting.AFTER_EXPORT, camos=Getting.AFTER_EXPORT)

    # United Offensive is installed into the first game's folder, so it has to be asked for first.
    ALL = (
        KnownGame("Call of Duty: United Offensive", ("coduosp.exe", "coduomp.exe"), **_FIRST),                      # *
        KnownGame("Call of Duty", ("codsp.exe", "codmp.exe"), **_FIRST),                                            # *
        KnownGame("Call of Duty 2", ("cod2sp_s.exe", "cod2mp_s.exe"), **_FIRST),                                    # *
        KnownGame("Call of Duty 4: Modern Warfare", ("iw3sp.exe", "iw3mp.exe"), **_MIDDLE),                         # *
        KnownGame("Call of Duty: World at War", ("codwaw.exe", "codwawmp.exe"), **_FIRST),                          # *
        KnownGame("Call of Duty: Modern Warfare 2", ("iw4sp.exe", "iw4mp.exe"), **_MIDDLE),                         # *
        KnownGame("Call of Duty: Black Ops", ("blackops.exe", "blackopsmp.exe"), **_MIDDLE),                        # *
        KnownGame("Call of Duty: Modern Warfare 3", ("iw5sp.exe", "iw5mp.exe"), **_MIDDLE),                         # *
        KnownGame("Call of Duty: Black Ops II", ("t6sp.exe", "t6mp.exe", "t6zm.exe"), **_PACKED),                   # *
        KnownGame("Call of Duty: Ghosts", ("iw6sp64_ship.exe", "iw6mp64_ship.exe"), **_PACKED),
        KnownGame("Call of Duty: Advanced Warfare", ("s1_sp64_ship.exe", "s1_mp64_ship.exe"), **_PACKED),
        KnownGame("Call of Duty: Black Ops III", ("blackops3.exe",), **_PACKED),
        KnownGame("Call of Duty: Infinite Warfare", ("iw7_ship.exe",), **_PACKED),
        KnownGame("Call of Duty: Modern Warfare Remastered", ("h1_sp64_ship.exe", "h1_mp64_ship.exe"), **_PACKED),  # *
        KnownGame("Call of Duty: WWII", ("s2_sp64_ship.exe", "s2_mp64_ship.exe"), **_PACKED),                       # *
        KnownGame("Call of Duty: Black Ops 4", ("blackops4.exe",), **_PACKED),
        KnownGame("Call of Duty: Modern Warfare 2 Campaign Remastered", ("mw2cr.exe",), **_PACKED),
        KnownGame("Call of Duty: Black Ops Cold War", ("blackopscoldwar.exe",), **_PACKED),                         # *
    )

    @classmethod
    def with_program_among(cls, file_names: Iterable[str]) -> Optional[KnownGame]:
        """The game that a folder with these files is of; None when it is of none of them."""
        names = {name.lower() for name in file_names}
        return next((game for game in cls.ALL if game.programs & names), None)
