"""The weapon finishes ("skins") in the archive of CS:GO or Counter-Strike 2, each as a picture that is ready to be a
camo. The game's own list says which there are, so nothing is guessed by the names of its files."""
from __future__ import annotations

import struct
from collections import Counter, defaultdict
from typing import Dict, List, Optional, Tuple

from ...errors import ConversionError
from ...format_tables import FormatTables
from ...pictures import pixel_format
from ...pictures.frame_sequence import FrameSequence
from ...pictures.picture import Picture
from ..source_file import SourceFile
from .finish_look import CsgoLooks, Cs2Looks, FinishLook, FinishLooks
from .game_files import ValveGameFiles
from .key_values import KeyValues
from .paint_kit import PaintKit
from .vpk_archive import VpkArchive


class FinishPicture(SourceFile):
    """The pattern of one finish, and how it is put on a gun."""

    def __init__(self, path: str, look: FinishLook) -> None:
        super().__init__(path, look.pattern.size if look.pattern else 4, self._bytes)
        self._look = look
        self.known_use = SourceFile.COLOUR
        self.known_scale = look.scale
        self.is_a_guns_camo = True

    def _bytes(self) -> bytes:
        """Two finishes with one pattern differ in the numbers behind it."""
        look = self._look
        return ((look.pattern.read() if look.pattern else b"") + repr((look.colour, look.finish.numbers)).encode()
                + struct.pack("<f", look.scale))

    def read_frames(self, picture_reader) -> FrameSequence:
        return self._finished(lambda data: picture_reader.read_frames(data))

    def read_small_frames(self, picture_reader, side: int) -> FrameSequence:
        return self._finished(lambda data: picture_reader.read_small_frames(data, side))

    def _finished(self, read) -> FrameSequence:
        look = self._look
        if look.pattern is None:
            frames = FrameSequence.still(Picture(pixel_format.RGBA8, 1, 1, [bytes((*look.colour, 255))],
                                                 read_as="one colour"))
        else:
            frames = read(look.pattern.read())
        if not look.finish.changes_nothing:
            for picture in frames.frames:
                picture.finish = look.finish
        return frames


Refused = List[Tuple[str, str]]                  # (what, why)


class WeaponFinishes:
    """Looks for them in archives. What was left out is told once for each reason, for there can be hundreds."""
    _TABLE = FormatTables.read("valve_finishes")
    LIST, NAMES = _TABLE["list"], _TABLE["names"]
    ENDINGS = (".vtf", ".vtex_c", ".vmat_c", ".vcompmat_c")

    def in_archive(self, archive: VpkArchive) -> Optional[Tuple[List[SourceFile], Refused]]:
        """(the finishes, what was left out); None for an archive of another game."""
        refused: Refused = []
        files = ValveGameFiles(archive, lambda path: path in (self.LIST, self.NAMES))
        try:
            items = files.read(self.LIST)
            kits = PaintKit.all_in(KeyValues.read(items)) if items is not None else []
        except ConversionError as error:
            return [], [(self.LIST, str(error))]
        if not kits:
            return None
        titles = self._titles(files, refused)
        files = ValveGameFiles(archive, lambda path: path.endswith(self.ENDINGS))
        looks = Cs2Looks(files) if any(kit.text("composite_material_path") for kit in kits) else CsgoLooks(files)
        return self._pictures(kits, looks, titles, archive.shown_as, refused), refused

    def _titles(self, files: ValveGameFiles, refused: Refused) -> Dict[str, str]:
        """What the players call things, by the game's keys. Without them a finish goes by its name in the files."""
        try:
            texts = KeyValues.read(files.read(self.NAMES) or b"")
        except ConversionError as error:
            refused.append((self.NAMES, str(error)))
            return {}
        language = texts.get("lang")
        tokens = language.get("tokens") if isinstance(language, dict) else None
        return {key: text for key, text in tokens.items() if isinstance(text, str)} if isinstance(tokens, dict) else {}

    def _pictures(self, kits: List[PaintKit], looks: FinishLooks, titles: Dict[str, str], shown_as: str,
                  refused: Refused) -> List[SourceFile]:
        found: List[Tuple[PaintKit, FinishLook]] = []
        left_out: Dict[str, List[str]] = defaultdict(list)
        for kit in kits:
            try:
                found.append((kit, looks.of(kit)))
            except ConversionError as error:
                left_out[str(error)].append(titles.get(kit.title_key) or kit.name)
        for why, names in left_out.items():
            refused.append((f"{looks.TITLE}: {self._as_one(names)}", why))
        with_title = Counter(titles.get(kit.title_key) for kit, _look in found)
        return [self._picture(kit, look, looks.TITLE, self._title(kit, titles, with_title), shown_as)
                for kit, look in found]

    @staticmethod
    def _title(kit: PaintKit, titles: Dict[str, str], with_title: Counter) -> str:
        """Several finishes can have one title: the phases of "Doppler" do."""
        title: Optional[str] = titles.get(kit.title_key)
        return kit.name if not title else title if with_title[title] == 1 else f"{title} ({kit.name})"

    @staticmethod
    def _as_one(names: List[str]) -> str:
        first = ", ".join(sorted(names)[:3])
        return first if len(names) <= 3 else f"{len(names)} finishes ({first} and so on)"

    @staticmethod
    def _picture(kit: PaintKit, look: FinishLook, game: str, title: str, shown_as: str) -> SourceFile:
        name = kit.name.replace("/", "_").replace("\\", "_").replace(".", "_")
        picture = FinishPicture(f"{shown_as}/finishes/{name}" if shown_as else f"finishes/{name}", look)
        picture.known_identity = f"{game}/{kit.name}"
        picture.known_name = f"{game} / {title}"
        return picture
