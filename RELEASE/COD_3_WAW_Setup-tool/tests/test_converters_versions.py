"""The same pack in another version, and the same pack on another system, have to give the same camos."""
import tempfile
import unicodedata
import unittest
from pathlib import Path
from typing import Dict, List

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.format_tables import FormatTables

from converter_test_files import TestIwi, TestPixels, TestPng


class Pack:
    """A made-up pack: one still camo with every map, one with a glow that slides, one flip book."""

    def __init__(self, iwi_version: int, number_in_the_files: int = 0, folder: str = "Pack v1.0") -> None:
        """number_in_the_files: what the .iwi files say their version is, if that is another one."""
        self._iwi_version = iwi_version
        self._number = number_in_the_files or iwi_version
        self._folder = folder

    def files(self) -> Dict[str, bytes]:
        return {f"{self._folder}/Dragon Café/images/dragon_c.iwi": self._iwi(8),
                f"{self._folder}/Dragon Café/images/dragon_s.iwi": self._iwi(16),
                f"{self._folder}/Dragon Café/images/dragon_env.iwi": self._iwi(4),
                f"{self._folder}/Lava/images/lava_c.iwi": self._iwi(32),
                f"{self._folder}/Lava/images/lava_scroll.iwi": self._iwi(8),
                f"{self._folder}/Fire/fire_4x2_c.png": TestPng.of_pixels(16, 8)}

    def _iwi(self, side: int) -> bytes:
        data = bytearray(TestIwi.file(self._iwi_version, 11, side, side, [TestPixels.colour_blocks(side, side, 8)]))
        data[3] = self._number
        return bytes(data)


class VersionsTest(unittest.TestCase):
    def convert(self, files: Dict[str, bytes]) -> "List[Path]":
        """The camo files that come out of a folder with these files."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        for path, data in files.items():
            file = Path(folder.name, "picked", path)
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(data)
        library = CamoLibrary.in_game_folder(Path(folder.name, "game"))
        report = CamoConverter(library).convert([Path(folder.name, "picked")], Take.ALL)
        self.assertEqual((len(report.stored), report.failed), (3, []))
        return sorted(library.files_of(camo_id)[0] for camo_id in library.ids())

    def contents(self, files: Dict[str, bytes]) -> List[bytes]:
        return sorted(file.read_bytes() for file in self.convert(files))

    def test_another_version_of_a_pack_gives_the_same_camos(self):
        first = self.contents(Pack(13).files())
        for name, changed in (("made for another game", Pack(27)), ("a number to come", Pack(13, 99)),
                              ("other folders", Pack(13, folder="Pack 2.1 (new)/sorted/by name"))):
            with self.subTest(name):
                self.assertEqual(self.contents(changed.files()), first)
        with self.subTest("more files in it"):
            more = Pack(13).files()
            more["Pack v1.0/Lava/read me (new).txt"] = b"hello"
            more["Pack v1.0/tool.exe"] = b"MZ"
            self.assertEqual(self.contents(more), first)

    def test_a_macs_spelling_of_a_name_gives_the_same_ids(self):
        """A Mac's disk can give "é" as an "e" and an accent. The ids are made from the names."""
        files = Pack(13).files()
        as_on_a_mac = {unicodedata.normalize("NFD", path): data for path, data in files.items()}
        self.assertNotEqual(set(files), set(as_on_a_mac))
        self.assertEqual([file.name for file in self.convert(as_on_a_mac)],
                         [file.name for file in self.convert(files)])


class FormatTablesTest(unittest.TestCase):
    def test_every_table_says_what_it_is_for(self):
        folder = Path(FormatTables.FOLDER)
        names = sorted(path.stem for path in folder.glob("*.json"))
        self.assertEqual(names, ["camos", "fast_files", "file_kinds", "games", "names", "pictures", "rippers",
                                 "tested_packs", "valve_finishes"])
        for name in names:
            self.assertTrue(FormatTables.read(name)["about"], name)


if __name__ == "__main__":
    unittest.main()
