"""Importing straight from a disc image or a map pack, as the player picks it."""
from __future__ import annotations

import io
import tempfile
import unittest
import zipfile
from pathlib import Path
from typing import Dict

from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.source_finder import SourceFinder
from disc_image_test_files import MadeUpXboxDisc, MadeUpXboxPackage

FILES = {"default.xex": b"program", "maps/made_up.ff": b"a fast file", "main/iw_00.iwd": b""}


class DiscSourcesTest(unittest.TestCase):
    def setUp(self) -> None:
        self._folder = tempfile.TemporaryDirectory()
        self.addCleanup(self._folder.cleanup)
        self.folder = Path(self._folder.name)
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, "w") as archive:
            archive.writestr("images/weapon_camo_made_up.iwi", b"picture")
        self.files = dict(FILES, **{"main/iw_00.iwd": packed.getvalue()})

    def _found(self, picked: Path) -> Dict[str, bytes]:
        with ArchiveOpener(lambda: None) as archives:
            finder = SourceFinder(picked, lambda path: path.endswith((".ff", ".iwi")), archives=archives)
            found = {file.path: file.read() for file in finder.files()}
        self.assertEqual(finder.refused, [])
        return found

    def test_a_disc_image_picked_alone_or_in_its_folder(self) -> None:
        disc = self.folder / "Made up game.iso"
        disc.write_bytes(MadeUpXboxDisc(self.files, 0x2080000).data)
        inside = {"maps/made_up.ff": b"a fast file", "main/iw_00.iwd/images/weapon_camo_made_up.iwi": b"picture"}
        self.assertEqual(self._found(disc), inside)
        self.assertEqual(self._found(self.folder), {f"Made up game.iso/{path}": data for path, data in inside.items()})

    def test_a_map_pack_as_a_console_keeps_it_and_in_a_download(self) -> None:
        package = MadeUpXboxPackage(self.files, scattered=True).data
        place = "41560000/00000002/0123456789ABCDEF0123456789ABCDEF0123456741"
        inside = {f"{place}/maps/made_up.ff": b"a fast file",
                  f"{place}/main/iw_00.iwd/images/weapon_camo_made_up.iwi": b"picture"}
        loose = self.folder / "console" / place
        loose.parent.mkdir(parents=True)
        loose.write_bytes(package)
        self.assertEqual(self._found(self.folder / "console"), inside)
        download = self.folder / "Made up map pack.zip"
        with zipfile.ZipFile(download, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr(place, package)
        self.assertEqual(self._found(download), inside)

    def test_other_files_without_an_ending_are_left_alone(self) -> None:
        loose = self.folder / "41560000" / "00000002" / "notes"
        loose.parent.mkdir(parents=True)
        loose.write_bytes(b"no package")
        self.assertEqual(self._found(self.folder), {})


if __name__ == "__main__":
    unittest.main()
