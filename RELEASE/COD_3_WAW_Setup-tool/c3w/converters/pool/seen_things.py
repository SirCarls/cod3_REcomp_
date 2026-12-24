"""Collects what a look finds: a name, a state, a size and a small picture for each thing."""
from __future__ import annotations

import hashlib
from pathlib import Path
from typing import TYPE_CHECKING, Dict, Iterable, List, Optional, Sequence, Set, Tuple

from ..errors import ConversionError
from ..models.fast_files.console_picture import ConsolePicture
from ..models.material import Material
from ..pictures.picture import Picture
from ..pictures.readers.picture_reader import PictureReader
from ..pictures.thumbnail import Thumbnail
from ..sources.source_file import SourceFile
from .found_thing import FoundThing
from .small_picture import SmallPicture
from .stored_size import StoredSize

if TYPE_CHECKING:
    from ..camos.camo_set import CamoSet
    from ..gloves.arms import Arms


class SeenThings:
    """Every file is read at most once here, and nothing is written but the small pictures."""
    BYTES_A_CORNER, BYTES_A_TRIANGLE = 48, 6

    def __init__(self, pictures_folder: Path) -> None:
        self.things: List[FoundThing] = []
        self.arms_to_come: Dict[str, Set[str]] = {}     # arms that would be new -> their pictures' names
        self.has_skins = False
        self._folder = pictures_folder
        self._small = SmallPicture()
        self._normal_reader = PictureReader(normal_maps=True)
        self._pictures_made = 0

    def camo(self, camo_set: "CamoSet", is_in_game: bool) -> None:
        from ..camos.camo_file import CamoMap           # (the camos' own modules import this one)
        digest, stored_bytes = hashlib.sha1(), 0
        picture, frames, unreadable = None, 1, ""
        for number, (kind, file) in enumerate(sorted(camo_set.maps.items())):       # the colour map comes first
            data, file_bytes, pic, file_error, file_frames = self._read_entry(file)
            if number == 0:
                if file_error:
                    picture, frames, unreadable = None, 1, file_error
                elif pic is not None:
                    picture, frames, unreadable = self._save_picture(Thumbnail().png_of(pic)), file_frames, ""
                else:
                    picture, frames, unreadable = self._picture_of(file, data)
            self._add_to(digest, str(kind), data)
            stored_bytes += file_bytes * (max(1, frames) if number == 0 else 1)    # only the colours move
        moves = (frames > 1 or CamoMap.GLOW in camo_set.files or bool(camo_set.name_grid)
                 or self._settings_move(camo_set))
        state, why = self._state(is_in_game, camo_set.doubt)
        if unreadable and CamoMap.COLOUR in camo_set.maps:         # without its colours there is no camo
            state, why = FoundThing.UNREADABLE, f"its colour map can't be read: {unreadable}"
        self._add(FoundThing.CAMO, camo_set.name, camo_set.picked, state, why, moves, stored_bytes, picture,
                  digest.hexdigest(), camo_set.camo_id, camo_set.doubt)

    def arms(self, arms_id: str, name: str, picked: Optional[Path], arms: "Arms",
             worn: Sequence[Tuple[str, int, SourceFile]], doubt: str, is_in_game: bool) -> None:
        """worn: see GlovePictures.files_worn."""
        entries = {file: self._read_entry(file, normal_maps=True) for _use, _triangles, file in worn}
        colours = [(triangles, file) for use, triangles, file in worn if use == Material.COLOUR]
        picture = None
        if colours:
            file = max(colours, key=lambda one: one[0])[1]
            picture = self._picture_for_entry(file, entries[file])
        geometry = sum(len(surface.corners) * self.BYTES_A_CORNER + len(surface.triangles) * self.BYTES_A_TRIANGLE
                       for surface in arms.surfaces)
        size = geometry + sum(entry[1] for entry in entries.values())
        state, why = self._state(is_in_game, doubt)
        self._add(FoundThing.ARMS, name, picked, state, why, False, size, picture,
                  self._digest([("id", arms_id.rsplit("_", 1)[-1].encode())]
                               + [(use, entries[file][0]) for use, _triangles, file in worn]), arms_id, doubt)

    def skin(self, skin_id: str, name: str, picked: Optional[Path], files: List[SourceFile],
             is_in_game: bool) -> None:
        self.has_skins = True
        entries = [(file, self._read_entry(file, normal_maps=True)) for file in files]
        picture = self._picture_for_entry(*entries[0]) if entries else None
        size = sum(entry[1] for _file, entry in entries)
        state, why = self._state(is_in_game, "")
        self._add(FoundThing.ARMS, name, picked, state, why, False, size, picture,
                  self._digest([("skin", skin_id.rsplit("_", 1)[0].encode())]
                               + [(file.stem.lower(), entry[0]) for file, entry in entries]), skin_id)

    @staticmethod
    def _state(is_in_game: bool, doubt: str) -> Tuple[str, str]:
        if is_in_game:
            return FoundThing.IN_GAME, ""
        return (FoundThing.UNSURE, doubt) if doubt else (FoundThing.NEW, "")

    def _add(self, kind: str, name: str, picked: Optional[Path], state: str, why: str, moves: bool, size: int,
             picture: Optional[Path], contents: str, asset_id: str, doubt: str = "") -> None:
        self.things.append(FoundThing(kind, name, picked, state, why, moves, size, picture, contents, asset_id, doubt))

    def _read_entry(self, file: SourceFile,
                    normal_maps: bool = False) -> Tuple[bytes, int, Optional[Picture], str, int]:
        """(digest_bytes, stored_bytes, decoded_picture_if_console, error_text, frame_count).
        ConsolePicture.read() returns b'' because its pixels live in a fastfile, .hi, or .pak part."""
        if isinstance(file, ConsolePicture):
            try:
                reader = self._normal_reader if normal_maps else self._small._reader
                sequence = file.read_frames(reader)
            except ConversionError as error:
                return b"", 0, None, str(error), 1
            pic = sequence.first
            identity = f"{pic.pixel_format.number}:{pic.width}x{pic.height}:".encode() + b"".join(pic.levels)
            return identity, pic.stored_bytes, pic, "", max(1, len(sequence.frames))
        data = file.read()
        return data, StoredSize.of(data), None, "", 1

    def _picture_for_entry(self, file: SourceFile,
                           entry: Tuple[bytes, int, Optional[Picture], str, int]) -> Optional[Path]:
        data, _size, pic, error, _frames = entry
        if error:
            return None
        if pic is not None:
            return self._save_picture(Thumbnail().png_of(pic))
        picture, _frames, _why = self._picture_of(file, data)
        return picture

    def _save_picture(self, small: bytes) -> Optional[Path]:
        if not small:
            return None
        self._pictures_made += 1
        path = self._folder / f"{self._pictures_made}.png"
        try:
            self._folder.mkdir(parents=True, exist_ok=True)
            path.write_bytes(small)
        except OSError:
            return None                                  # shown without its picture
        return path

    def _picture_of(self, file: SourceFile, data: bytes) -> Tuple[Optional[Path], int, str]:
        """(the picture's file, the frames, why it can't be read)."""
        try:
            small, frames = self._small.of(file, data)
        except ConversionError as error:
            return None, 1, str(error)
        return self._save_picture(small), frames, ""

    @staticmethod
    def _settings_move(camo_set: "CamoSet") -> bool:
        from ..camos.camo_settings_file import CamoSettingsFile
        for file in camo_set.settings_files:
            try:
                settings = CamoSettingsFile.from_bytes(file.read())
            except ConversionError:
                continue
            return bool(settings.grid or (settings.crawl and any(settings.crawl)))
        return False

    @classmethod
    def _digest(cls, parts: Iterable[Tuple[str, bytes]]) -> str:
        digest = hashlib.sha1()
        for label, data in parts:
            cls._add_to(digest, label, data)
        return digest.hexdigest()

    @staticmethod
    def _add_to(digest, label: str, data: bytes) -> None:
        digest.update(f"{label}:{len(data)}:".encode())
        digest.update(data)
