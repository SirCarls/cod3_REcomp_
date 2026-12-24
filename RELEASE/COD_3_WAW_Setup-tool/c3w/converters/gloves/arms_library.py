"""The game's folder of first-person arms (<game folder>/data/cod3/arms).

    index.tsv                      the list F2 shows
    <id>.c3arms                    a pair of arms: its shape and the names of its pictures
    <id>/<picture>.c3camo          those pictures, in the file the camos use, so they can move as camos do"""
from __future__ import annotations

from pathlib import Path
from typing import Dict, List, Sequence, Set

from ..asset_library import AssetLibrary
from ..camos.camo_file import Camo, CamoFile
from ..errors import ConversionError
from .arms import Arms
from .arms_file import ArmsFile


class ArmsLibrary(AssetLibrary):
    """The game's folder of first-person arms with their pictures, and the list of them."""
    FOLDER_PARTS = ("data", "cod3", "arms")
    INDEX_HEADING = "# first-person arms made from the player's own files: id, name, corners, triangles, pictures\n"

    def files_of(self, arms_id: str) -> List[Path]:
        pictures = self._picture_folder(arms_id).glob("*" + CamoFile.ENDING)
        return [self.folder / (arms_id + ArmsFile.ENDING)] + sorted(pictures)

    def _about(self, columns: Sequence[str]) -> str:
        _corners, triangles, pictures = (*columns, "?", "?", "?")[:3]
        return f"{triangles} triangles, {pictures} {'picture' if pictures == '1' else 'pictures'}"

    def store(self, arms_id: str, name: str, arms: Arms, pictures: Dict[str, Camo]) -> int:
        """Writes a pair of arms and lists it. Returns the size of all its files. Everything is read back by the
        game's rules first, and the pictures are written before the arms, so the game never finds arms whose pictures
        aren't there yet."""
        self._check_id(arms_id)
        arms_file, camo_file = ArmsFile(), CamoFile()
        arms_data = arms_file.write(arms)
        arms_file.read(arms_data)
        picture_data = {}
        for key, picture in pictures.items():
            self._check_id(key)
            picture_data[key] = camo_file.write(picture)
            camo_file.read(picture_data[key])
        if self._picture_folder(arms_id).is_symlink():
            raise ConversionError(f"the folder {self._picture_folder(arms_id)} is a link, and nothing is written there")
        self._check_room(len(arms_data) + sum(map(len, picture_data.values())))
        for path in self.files_of(arms_id)[1:]:
            if path.stem not in picture_data and not path.is_symlink():
                path.unlink()                                  # a picture an earlier import had and this one doesn't
        for key, data in picture_data.items():
            self.write_whole(self._picture_folder(arms_id) / (key + CamoFile.ENDING), data)
        self.write_whole(self.files_of(arms_id)[0], arms_data)
        self._list(arms_id, name, str(arms.corner_count), str(arms.triangle_count), str(len(pictures)))
        return len(arms_data) + sum(map(len, picture_data.values()))

    def picture_names(self, arms_id: str) -> Set[str]:
        return {path.stem for path in self.files_of(arms_id)[1:]}

    def read(self, arms_id: str) -> Arms:
        """Raises ConversionError or OSError when its file is gone or damaged."""
        return ArmsFile().read(self.files_of(arms_id)[0].read_bytes())

    def read_picture(self, arms_id: str, name: str) -> Camo:
        return CamoFile().read((self._picture_folder(arms_id) / (name + CamoFile.ENDING)).read_bytes())

    def remove(self, arms_id: str) -> None:
        super().remove(arms_id)
        if self.ID_PATTERN.fullmatch(arms_id):
            folder = self._picture_folder(arms_id)
            if folder.is_dir() and not folder.is_symlink() and not any(folder.iterdir()):
                folder.rmdir()

    def _picture_folder(self, arms_id: str) -> Path:
        return self.folder / arms_id
