"""Archives and disc images that were cut into several files, as downloads often are: which files are parts of the same
one, which of them it is opened by, and which is missing."""
from __future__ import annotations

import posixpath
import re
from enum import Enum
from pathlib import Path
from typing import Dict, Iterable, List, NamedTuple, Optional, Sequence, Tuple

from ..errors import ConversionError


class Cut(Enum):
    """The ways to cut one, by the endings of the parts. In OLD_RAR and ZIP, the part that is opened has the name of an
    archive in one piece: any .rar and any .zip is taken for one with a single part."""
    RAR = r"\.part(?P<number>[0-9]{1,5})\.rar"                          # pack.part1.rar, pack.part2.rar
    PLAIN = r"\.(?:rar|7z|zip|iso|img|xiso)\.(?P<number>[0-9]{3})"      # pack.7z.001, pack.7z.002
    OLD_RAR = r"\.(?:rar|(?P<letter>[r-y])(?P<old>[0-9]{2}))"           # pack.rar, pack.r00 to pack.r99, pack.s00
    ZIP = r"\.(?:zip|z(?P<beside>[0-9]{2}))"                            # pack.zip (the last to be written), pack.z01
    VALVE = r"_(?:dir|(?P<behind>[0-9]{3}))\.vpk"                       # pak01_dir.vpk (their list), pak01_000.vpk


class PartName(NamedTuple):
    """What the name of a part says."""
    whole: Tuple[str, Cut]       # the same for all parts of one archive, and only for them
    number: int                  # 1 for the part that the archive is opened by
    ending: str                  # just as it is written: ".part2.rar", ".7z.002"

    @property
    def plain_name(self) -> str:
        """A name of our own that keeps the parts together: 7-Zip looks for the others beside the one it is given, and
        on Linux it doesn't find "pack.7z.002" from "pack.7Z.001"."""
        return "archive" + self.ending.lower()


class ArchiveParts:
    """Tells which files are parts of one archive, and which of them it is opened by."""
    ENDINGS_OF_A_FIRST = (".001",)                 # that no archive in one piece has
    _PATTERNS = {cut: re.compile(f"(?P<whole>.+)(?P<ending>{cut.value})", re.IGNORECASE | re.DOTALL) for cut in Cut}

    @classmethod
    def name_of(cls, path: str) -> Optional[PartName]:
        """None for a file whose name isn't one of a part."""
        for cut, pattern in cls._PATTERNS.items():
            found = pattern.fullmatch(path)
            if found is not None:
                whole = found["whole"] + (posixpath.splitext(found["ending"])[0] if cut is Cut.PLAIN else "")
                return PartName((whole.lower(), cut), cls._number(found.groupdict()), found["ending"])
        return None

    @staticmethod
    def _number(found: Dict[str, Optional[str]]) -> int:
        if found.get("number"):
            return int(found["number"])
        if found.get("old"):
            return 2 + 100 * (ord(found["letter"].lower()) - ord("r")) + int(found["old"])
        if found.get("behind"):
            return 2 + int(found["behind"])
        return 1 + int(found.get("beside") or 0)

    @classmethod
    def is_a_later_one(cls, path: str) -> bool:
        """True for a part that is no archive of its own."""
        part = cls.name_of(path)
        return part is not None and part.number != 1

    @classmethod
    def before_the_cut(cls, path: str) -> str:
        """The archive's own name: "pack.7z" for "pack.7z.001"."""
        part = cls.name_of(path)
        return posixpath.splitext(path)[0] if part is not None and part.whole[1] is Cut.PLAIN else path

    @classmethod
    def title_of(cls, path: Path) -> str:
        """The archive's name without its ending, whether it was cut or not: "pack" for "pack.part1.rar"."""
        part = cls.name_of(path.name)
        return path.stem if part is None else path.name[:-len(part.ending)]

    @classmethod
    def together_with(cls, first: str, others: Iterable[str]) -> List[str]:
        """The part that is opened and those of the others that belong to it, in their order; only `first` when it is an
        archive in one piece. Raises ConversionError when one between them is missing."""
        own = cls.name_of(first)
        if own is None:
            return [first]
        found = {own.number: first}
        for path in others:
            part = cls.name_of(path)
            if part is not None and part.whole == own.whole:
                found.setdefault(part.number, path)
        numbers = sorted(found)
        for before, number in zip(numbers, numbers[1:]):
            if number != before + 1:
                raise ConversionError("is an archive in several parts, and one between "
                                      f"{cls._file_name(found[before])} and {cls._file_name(found[number])} "
                                      "is missing: put all into one folder")
        return [found[number] for number in numbers]

    @classmethod
    def on_disk(cls, first: Path) -> List[Path]:
        """The same, for a file in a folder on the disk."""
        beside = {path.as_posix(): path for path in first.parent.iterdir()} if cls.name_of(first.name) else {}
        return [beside.get(path, first) for path in cls.together_with(first.as_posix(), beside)]

    @classmethod
    def are_spelled_alike(cls, parts: Sequence[Path]) -> bool:
        """Whether 7-Zip finds the other parts by the name of the first."""
        endings = [cls.name_of(part.name).ending for part in parts]
        stems = {part.name[:-len(ending)] for part, ending in zip(parts, endings)}
        return len(stems) == 1 and (all(map(str.islower, endings)) or all(map(str.isupper, endings)))

    @classmethod
    def opened_by(cls, picked: Path) -> Path:
        """The first part, when the player picked a later one; else the file they picked."""
        part = cls.name_of(picked.as_posix())
        if part is None or part.number == 1 or not picked.is_file():
            return picked
        for path in picked.parent.iterdir():
            other = cls.name_of(path.as_posix())
            if other is not None and other.number == 1 and other.whole == part.whole:
                return path
        return picked

    @classmethod
    def without_a_first(cls, paths: Iterable[str]) -> List[str]:
        """One part of each archive among these files that can't be opened, for the part it is opened by isn't there."""
        lowest: Dict[Tuple[str, Cut], Tuple[int, str]] = {}
        for path in paths:
            part = cls.name_of(path)
            if part is not None:
                lowest[part.whole] = min(lowest.get(part.whole, (part.number, path)), (part.number, path))
        return [path for number, path in lowest.values() if number != 1]

    @staticmethod
    def _file_name(path: str) -> str:
        return path.rsplit("/", 1)[-1]
