"""The odd cases of docs/formats/camos_and_arms.md ("Edge cases") that lie in finding and opening the player's files.

Each puts something odd beside a good camo. Whatever it is: the good camo arrives, nothing in the player's folder
changes, and what the player should know is said in words."""
import hashlib
import io
import os
import struct
import sys
import tempfile
import tracemalloc
import unittest
import zipfile
from pathlib import Path
from typing import Dict, Optional

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.safety_limits import SafetyLimits

from converter_test_files import TestDds, TestIwi, TestPixels, TestPng


def zipped(files: Dict[str, bytes]) -> bytes:
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    return packed.getvalue()


def picture(shade: int, side: int = 8) -> bytes:
    """Pictures of different shades are different camos."""
    return TestPng.of_pixels(side, side, bytes((shade, 90, 60, 255, 30, shade, 90, 255)) * (side * side // 2))


class OddCase(unittest.TestCase):
    def setUp(self):
        place = tempfile.TemporaryDirectory()
        self.addCleanup(place.cleanup)
        self.source, self.game = Path(place.name) / "source", Path(place.name) / "game"
        self.source.mkdir()
        self.said = []
        self.put("Good/good.png", picture(200))

    def put(self, path: str, data: bytes) -> Path:
        file = self.source / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(data)
        return file

    def names(self, picked: Optional[Path] = None, take: Take = Take.ALL):
        """Imports the player's folder and gives the names of the camos made. The good one is always among them."""
        before = self._state()
        self.said.clear()
        library = CamoLibrary.in_game_folder(self.game)
        report = CamoConverter(library).convert([picked or self.source], take, say=self.said.append)
        self.assertEqual(self._state(), before, "the player's folder has changed")
        names = [built.name for built in report.stored]
        if picked is None:
            self.assertIn("Good", " ".join(names), self.said)
        return [name for name in names if "Good" not in name]

    def said_about(self, what: str) -> str:
        return " ".join(line for line in self.said if what in line)

    def _state(self) -> dict:
        """Every file with its bytes and its time."""
        return {path: (path.lstat().st_mtime_ns, path.is_file() and hashlib.sha1(path.read_bytes()).digest())
                for path in self.source.rglob("*") if not path.is_symlink() and os.access(path, os.R_OK)}


class NamesTest(OddCase):
    def test_letters_of_any_language(self):
        for number, name in enumerate(("Золото", "迷彩", "Größe é", "Ice & 'Fire' #1", "🔥")):
            self.put(f"{name}/camo.png", picture(number))
        self.assertEqual(len(self.names()), 5)

    def test_capitals(self):
        self.put("MAIN/IW_07.IWD", zipped({"IMAGES/WEAPON_CAMO_GOLD.IWI": TestIwi.file(
            6, 1, 8, 8, [TestPixels.rgba(8, 8)])}))
        self.assertEqual(len(self.names()), 1, self.said)

    def test_long_paths(self):
        folder = "/".join(["a rather long name of a folder in a pack"] * 8)
        self.put(f"{folder}/camo.png", picture(1))
        self.assertEqual(len(self.names()), 1)

    def test_a_folder_with_a_files_name(self):
        self.put("camo.png/ice.png", picture(1))
        self.put("pack.zip/fire.png", picture(2))
        self.assertEqual(len(self.names()), 2)


class LyingNamesTest(OddCase):
    def test_a_name_that_lies(self):
        dds = TestDds.four_cc(b"DXT1", 8, 8, [TestPixels.colour_blocks(8, 8, 8)])
        self.put("a/one.png", dds)                                   # a picture of another kind
        self.put("b/two.dat", picture(2))                            # no picture's ending at all
        self.put("c/three", picture(3))                              # none
        self.put("d/four.rar", zipped({"in/four.png": picture(4)}))  # a .zip
        self.put("e/five.bin", zipped({"in/five.png": picture(5)}))
        self.assertEqual(len(self.names()), 5, self.said)

    def test_what_is_something_else_altogether(self):
        page = b"<!DOCTYPE html><html><body>Please log in</body></html>"
        self.put("page.png", page)
        self.put("page.iwd", page)
        self.put("program.zip", b"MZ" + bytes(500))
        self.put("save.dat", bytes(range(200)))
        self.assertEqual(self.names(), [])
        self.assertIn("not a picture", self.said_about("page"))
        for name in ("page.iwd", "program.zip"):
            self.assertIn("get it again", self.said_about(name))

    def test_a_picture_without_an_ending_in_an_archive(self):
        self.put("pack.zip", zipped({"Ice/camo": picture(1), "Ice/readme": b"hello", "maps/x.d3dbsp": b"IBSP"}))
        self.assertEqual(len(self.names()), 1)


class DamagedTest(OddCase):
    def test_empty_and_cut_off(self):
        whole = picture(5, 64)
        archive = zipped({"in/camo.png": picture(6, 64)})
        for name, data in (("empty.png", b""), ("cut.png", whole[:len(whole) // 2]), ("empty.zip", b""),
                           ("cut.zip", archive[:len(archive) // 2]), ("empty.iwi", b""), ("cut.iwi", b"IWi\x06"),
                           ("cut.dds", b"DDS " + bytes(20)), ("empty.xpak", b""), ("empty.semodel", b"")):
            self.put(name, data)
        self.assertEqual(self.names(), [])
        for name in ("empty", "cut"):
            self.assertTrue(self.said_about(name))

    def test_an_archive_in_which_one_file_is_damaged(self):
        data = bytearray(zipped({"a.png": picture(1, 32), "b.png": picture(2, 32)}))
        data[60] ^= 0xFF                                             # in the first file's bytes
        self.put("pack.zip", bytes(data))
        self.assertEqual(len(self.names()), 1, self.said)
        self.assertIn("can't be unpacked", " ".join(self.said))

    @unittest.skipIf(os.name == "nt" or os.geteuid() == 0, "everybody may read everything here")
    def test_a_file_that_may_not_be_read(self):
        locked = self.put("locked.png", picture(1))
        locked.chmod(0)
        self.addCleanup(locked.chmod, 0o600)
        self.assertEqual(self.names(), [])
        self.assertIn("can't be read", self.said_about("locked"))

    def test_a_file_that_goes_away(self):
        gone = self.put("gone.png", picture(1))
        library = CamoLibrary.in_game_folder(self.game)

        def say(line: str) -> None:
            self.said.append(line)
            if gone.exists() and "found" in line:
                gone.unlink()

        report = CamoConverter(library).convert([self.source], Take.ALL, say=say)
        self.assertEqual((len(report.stored), len(report.failed)), (1, 1), self.said)


    def test_a_small_file_takes_little_memory(self):
        """Python takes memory for all that it is told to read, so nothing may be told to read more than there is."""
        self.put("cut.iwi", TestIwi.file(6, 1, 8, 8, [TestPixels.rgba(8, 8)])[:90])
        self.put("pack.iwd", zipped({"images/a.iwi": b"IWi"}))
        tracemalloc.start()
        self.addCleanup(tracemalloc.stop)
        self.names()
        self.assertLess(tracemalloc.get_traced_memory()[1], 32 << 20)


class UnfinishedDownloadTest(OddCase):
    """Seen on a real PC: four Ghosts packs, each an empty .zip beside a growing .zip.part."""
    WHOLE = zipped({"Lava/lava.png": picture(120)})

    def told(self):
        return [line for line in self.said if "still being downloaded" in line]

    def test_the_names_of_browsers_and_download_programs(self):
        for ending in (".part", ".crdownload", ".download", ".partial", ".opdownload", ".!ut", ".!qB"):
            file = self.put("Lava.zip" + ending, self.WHOLE[:-30])
            self.assertEqual(self.names(), [])
            self.assertEqual(len(self.told()), 1, ending)
            self.assertIn("Lava.zip not read", self.told()[0])
            file.unlink()

    def test_the_empty_file_beside_it_is_told_once(self):
        self.put("Lava.zip", b"")
        self.put("Lava.zip.part", self.WHOLE[:-30])
        self.assertEqual(self.names(), [])
        self.assertEqual(len(self.told()), 1)

    def test_a_note_beside_it(self):
        self.put("Lava.zip", self.WHOLE[:60] + bytes(400))
        note = self.put("Lava.zip.aria2", b"\0\1")
        self.assertEqual(self.names(), [])
        self.assertEqual(len(self.told()), 1)
        note.unlink()
        self.put("Lava.zip", self.WHOLE)
        self.assertEqual(self.names(), ["source / Lava / Lava"])

    def test_safaris_folder(self):
        self.put("Lava.zip.download/Lava.zip", self.WHOLE[:-30])
        self.assertEqual(self.names(), [])
        self.assertEqual(len(self.told()), 1)

    def test_what_is_whole_is_used_though_an_old_part_lies_beside_it(self):
        self.put("Lava.zip", self.WHOLE)
        self.put("Lava.zip.part", self.WHOLE[:-30])
        self.assertEqual(self.names(), ["source / Lava / Lava"])

    def test_nothing_is_said_of_other_downloads(self):
        self.put("setup.exe.part", b"MZ")
        self.assertEqual(self.names(), [])
        self.assertEqual(self.told(), [])


class ArchiveCasesTest(OddCase):
    def test_a_password(self):
        data = bytearray(zipped({"a.png": picture(1)}))
        data[6] |= 1                                                 # the mark of a locked file, in both lists
        data[data.index(b"PK\x01\x02") + 8] |= 1
        self.put("locked.zip", bytes(data))
        self.assertEqual(self.names(), [])
        self.assertIn("password", " ".join(self.said))

    def test_a_bomb(self):
        """A small archive that says it unpacks to far too much, and one that lies about it."""
        most, SafetyLimits.LARGEST_SOURCE_BYTES = SafetyLimits.LARGEST_SOURCE_BYTES, 1 << 20
        self.addCleanup(setattr, SafetyLimits, "LARGEST_SOURCE_BYTES", most)
        honest = zipped({"huge.png": bytes(4 << 20)})
        lying = bytearray(honest)
        for mark, at in ((b"PK\x03\x04", 22), (b"PK\x01\x02", 24)):
            struct.pack_into("<I", lying, lying.index(mark) + at, 1000)
        self.put("honest.zip", honest)
        self.put("lying.zip", bytes(lying))
        self.assertEqual(self.names(), [])
        self.assertIn("over 1 MB", self.said_about("huge"))

    def test_archives_deeper_than_anyone_needs(self):
        data = picture(1)
        for depth in range(12):
            data = zipped({f"{depth}.zip" if depth else "camo.png": data})
        self.put("deep.zip", data)
        self.assertEqual(self.names(), [])
        self.assertIn("too deep", self.said_about("deep.zip"))


class PictureCasesTest(OddCase):
    def test_impossible_sizes(self):
        for name, width, height in (("none", 0, 8), ("huge", 60000, 60000), ("larger", 16384, 4)):
            header = bytearray(TestPng.of_pixels(8, 8))
            struct.pack_into(">II", header, 16, width, height)
            self.put(f"{name}.png", bytes(header))
            self.put(f"{name}.dds", TestDds.four_cc(b"DXT1", width, height, [bytes(64)]))
            self.put(f"{name}.iwi", TestIwi.file(6, 1, width & 0xFFFF, height & 0xFFFF, [bytes(64)]))
        self.assertEqual(self.names(), [])

    def test_odd_sizes(self):
        for number, (width, height) in enumerate(((300, 17), (1, 1), (3, 5), (257, 1))):
            pixels = bytes((40 * number + 10, 80, 120, 255)) * (width * height)
            self.put(f"{width} by {height}/camo.png", TestPng.of_pixels(width, height, pixels))
        self.assertEqual(len(self.names()), 4, self.said)


class PlacesTest(OddCase):
    @unittest.skipIf(os.name == "nt", "a link needs special rights there")
    def test_links_in_a_circle(self):
        (self.source / "round").symlink_to(self.source, target_is_directory=True)
        (self.source / "self.png").symlink_to("self.png")
        (self.source / "nowhere.zip").symlink_to("nothing.zip")
        self.assertEqual(self.names(), [])

    @unittest.skipIf(os.name == "nt", "folders are not made read-only so there")
    def test_a_source_that_is_read_only(self):
        self.put("pack.zip", zipped({"Ice/camo.png": picture(1)}))
        folders = [self.source, self.source / "Good"]
        for folder in folders:
            folder.chmod(0o500)
            self.addCleanup(folder.chmod, 0o700)
        self.assertEqual(len(self.names()), 1)

    def test_a_game_nobody_knows(self):
        """Its program is in no list, its picture archives have names of their own."""
        self.put("codnew_mp.exe", b"MZ")
        self.put("newpaks/pak_01.zip", zipped({"images/weapon_camo_new.iwi": TestIwi.file(
            6, 1, 8, 8, [TestPixels.rgba(8, 8)]), "images/wall_c.iwi": TestIwi.file(6, 1, 8, 8, [bytes(256)])}))
        library = CamoLibrary.in_game_folder(self.game)
        report = CamoConverter(library).convert([self.source / "newpaks"], Take.NAMED, say=self.said.append)
        self.assertEqual(len(report.stored), 1, self.said)

    def test_any_language(self):
        for number, language in enumerate(("english", "german", "russian", "polish")):
            self.put(f"zone/{language}/{language}.iwd", zipped({"images/weapon_camo_%s.iwi" % language: TestIwi.file(
                6, 1, 8, 8, [bytes((number * 50, 9, 99, 255)) * 64])}))
        self.assertEqual(len(self.names()), 4, self.said)


if __name__ == "__main__":
    sys.exit(unittest.main())
