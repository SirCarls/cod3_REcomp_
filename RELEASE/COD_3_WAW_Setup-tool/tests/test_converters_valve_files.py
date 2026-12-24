"""The files of Valve's games: archives, pictures, and lists of settings. All of them are made up here."""
import random
import tempfile
import unittest
from pathlib import Path

from c3w.converters.errors import ConversionError
from c3w.converters.pictures.packs.lz4_block import Lz4Block
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.source_finder import SourceFinder
from c3w.converters.sources.valve.key_values import KeyValues
from c3w.converters.sources.valve.key_values_3 import KeyValues3
from c3w.converters.sources.valve.resource_file import ResourceFile

from converter_test_files import TestPixels
from valve_test_files import (ListElsewhere, ShortList, TestKeyValues3, TestLz4, TestResource, TestVpk, TestVtex,
                              TestVtf)


class InAFolder(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def found(self, picked: Path) -> tuple:
        """({path: bytes or the reason}, what was refused)"""
        files = {}
        with ArchiveOpener() as archives:
            finder = SourceFinder(picked, lambda path: path.endswith((".tga", ".vtf")), archives=archives)
            for file in finder.files():
                try:
                    files[file.path] = file.read()
                except ConversionError as error:
                    files[file.path] = str(error)
        return files, dict(finder.refused)


class VpkTest(InAFolder):
    FILES = {"materials/a.tga": b"first file", "materials/b.tga": b"", "c.tga": b"in no folder",
             "materials/d.txt": b"-"}
    WANTED = {f"pak01_dir.vpk/{path}": data for path, data in FILES.items() if path.endswith(".tga")}

    def test_both_versions_in_one_file(self) -> None:
        for version in (1, 2):
            for first_bytes in (0, 4, 100):
                with self.subTest(version=version, first_bytes=first_bytes):
                    (self.folder / "pak01_dir.vpk").write_bytes(TestVpk.file(self.FILES, version, first_bytes))
                    self.assertEqual(self.found(self.folder), (self.WANTED, {}))

    def test_a_list_with_parts_beside_it(self) -> None:
        listed, part = TestVpk.with_part(self.FILES, first_bytes=3)
        (self.folder / "pak01_dir.vpk").write_bytes(listed)
        (self.folder / "pak01_000.vpk").write_bytes(part)
        self.assertEqual(self.found(self.folder), (self.WANTED, {}))
        for picked, shown_as in (("pak01_dir.vpk", ""), ("pak01_000.vpk", "")):      # whichever the player picks
            files, _refused = self.found(self.folder / picked)
            self.assertEqual(files["materials/a.tga"], b"first file", picked)

    def test_a_missing_part_is_named(self) -> None:
        (self.folder / "pak01_dir.vpk").write_bytes(TestVpk.with_part(self.FILES)[0])
        files, _refused = self.found(self.folder)
        self.assertIn("pak01_000.vpk", files["pak01_dir.vpk/materials/a.tga"])

    def test_a_part_without_its_list_is_told(self) -> None:
        (self.folder / "pak01_003.vpk").write_bytes(b"pixels")
        _files, refused = self.found(self.folder)
        self.assertIn("first of them isn't here", refused["pak01_003.vpk"])

    def test_a_damaged_file_is_not_given_out(self) -> None:
        whole = TestVpk.file(self.FILES).replace(b"first file", b"first fire")
        (self.folder / "pak01_dir.vpk").write_bytes(whole)
        self.assertIn("damaged", self.found(self.folder)[0]["pak01_dir.vpk/materials/a.tga"])

    def test_lists_that_are_not_read_say_why(self) -> None:
        whole = TestVpk.file(self.FILES)
        for name, data, words in (("titanfall", whole[:4] + b"\2\0\3\0" + whole[8:], "Titanfall"),
                                  ("newer", whole[:4] + b"\7\0\0\0" + whole[8:], "version 7"),
                                  ("short", whole[:60], "cut off"),
                                  ("huge", whole[:8] + b"\xff" * 4 + whole[12:], "too long")):
            with self.subTest(name):
                (self.folder / "mod.vpk").write_bytes(data)
                self.assertIn(words, self.found(self.folder)[1]["mod.vpk"])

    def test_names_that_lead_out_of_the_archive_are_left_alone(self) -> None:
        (self.folder / "mod.vpk").write_bytes(TestVpk.file({"../../evil.tga": b"x", "good.tga": b"y"}))
        self.assertEqual(list(self.found(self.folder)[0]), ["mod.vpk/good.tga"])


class Lz4Test(unittest.TestCase):
    def test_what_was_packed_comes_out(self) -> None:
        chance = random.Random(4)
        for data in (b"", b"abc", b"a" * 5000, bytes(range(256)) * 9, chance.randbytes(3000),
                     b"".join(chance.choice((b"camo", b"skin", b"\0" * 40)) for _ in range(900))):
            self.assertEqual(Lz4Block.unpack(TestLz4.block(data), len(data)), data)

    def test_damaged_blocks_are_refused(self) -> None:
        for name, packed, size in (("cut short", b"\x50abc", 5), ("before the start", b"\x10a\x05\0", 9),
                                   ("no distance", b"\x10a\0\0", 9), ("too small", b"\x30abc", 2),
                                   ("too large", b"\x30abc", 4), ("endless", b"\x1fa\1\0" + b"\xff" * 99, 50)):
            with self.subTest(name), self.assertRaises(ConversionError):
                Lz4Block.unpack(packed, size)


class ValvePictureTest(unittest.TestCase):
    def test_vtf_levels_and_formats(self) -> None:
        pixels = TestPixels.rgba(8, 4)
        for picture_format, stored in ((TestVtf.RGBA, pixels), (TestVtf.BGRA, TestPixels.reordered(pixels, "BGRA"))):
            picture = PictureReader().read(TestVtf.file(8, 4, picture_format, [b"\1" * 32, stored]))
            self.assertEqual((picture.width, picture.height, picture.levels), (8, 4, [pixels, b"\1" * 32]))
        blocks = TestPixels.colour_blocks(8, 8, 8)
        self.assertEqual(PictureReader().read(TestVtf.file(8, 8, TestVtf.BC1, [blocks])).levels, [blocks])

    def test_a_moving_vtf(self) -> None:
        frames = [bytes([number]) * 64 for number in range(3)]
        sequence = PictureReader().read_frames(TestVtf.file(4, 4, TestVtf.RGBA, [b"".join(frames)], frames=3))
        self.assertEqual([frame.levels[0] for frame in sequence.frames], frames)

    def test_vtex_packed_and_plain(self) -> None:
        levels = [TestPixels.rgba(16, 8), TestPixels.rgba(8, 4), TestPixels.rgba(4, 2)]
        for pack in (False, True):
            data = TestVtex.file(16, 8, TestVtex.RGBA, levels, pack)
            self.assertEqual(PictureReader().read(data).levels, levels)
            small = PictureReader().read_small_frames(data, 6).first      # the smallest level with 6 pixels a side
            self.assertEqual((small.width, small.height, small.levels), (8, 4, levels[1:]))

    def test_vtex_blocks_are_kept(self) -> None:
        for picture_format, block_bytes, name in ((TestVtex.BC1, 8, "BC1"), (TestVtex.BC3, 16, "BC3"),
                                                  (TestVtex.BC7, 16, "BC7")):
            blocks = TestPixels.colour_blocks(8, 8, block_bytes)
            picture = PictureReader().read(TestVtex.file(8, 8, picture_format, [blocks]))
            self.assertEqual((picture.pixel_format.name, picture.levels), (name, [blocks]))

    def test_what_is_no_colour_picture_is_refused(self) -> None:
        pixels = TestPixels.rgba(8, 8)
        for name, data in (("cube", TestVtex.file(8, 8, TestVtex.RGBA, [pixels], flags=0x10)),
                           ("volume", TestVtex.file(8, 8, TestVtex.RGBA, [pixels], depth=4)),
                           ("normal map", TestVtex.file(8, 8, TestVtex.TWO_CHANNELS, [b"\0" * 64])),
                           ("unknown", TestVtex.file(8, 8, 99, [pixels])),
                           ("cut short", TestVtex.file(8, 8, TestVtex.RGBA, [pixels])[:-1]),
                           ("vtf cube", TestVtf.file(8, 8, TestVtf.RGBA, [pixels], flags=0x4000)),
                           ("vtf cut short", TestVtf.file(8, 8, TestVtf.RGBA, [pixels])[:-1])):
            with self.subTest(name), self.assertRaises(ConversionError):
                PictureReader().read(data)


class SettingsTest(unittest.TestCase):
    VALUE = {"m_name": "a finish", "nothing": None, "yes": True, "no": False, "number": -7, "": "",
             "share": 0.25, "zero": 0.0, "one": 1.0, "path": "materials/a.vmat",
             "rows": [{"m_name": "g_vColor0", "m_value": [0.5, 0.0, 1.0, 0.0]}, {}, []]}

    def test_both_versions(self) -> None:
        for version in (4, 5):
            for pack in (False, True):
                with self.subTest(version=version, pack=pack):
                    self.assertEqual(KeyValues3.read(TestKeyValues3.file(self.VALUE, version, pack)), self.VALUE)
                    self.assertEqual(KeyValues3.read(TestKeyValues3.file({"a": 1, "b": "x"}, version, pack)),
                                     {"a": 1, "b": "x"})

    def test_lists_of_one_kind(self) -> None:
        value = {"near": ShortList([0.5, 2.0]), "far": ListElsewhere([4.0, 8.0, 16.0]), "after": 3}
        self.assertEqual(KeyValues3.read(TestKeyValues3.file(value)), value)

    def test_damaged_ones_are_refused(self) -> None:
        whole = TestKeyValues3.file(self.VALUE, pack=False)
        deep: list = []
        for _ in range(100):
            deep = [deep]
        for name, data in (("another version", b"\x09" + whole[1:]), ("cut short", whole[:-9]), ("empty", b""),
                           ("another packing", whole[:20] + b"\2" + whole[21:]),
                           ("too deep", TestKeyValues3.file(deep))):
            with self.subTest(name), self.assertRaises(ConversionError):
                KeyValues3.read(data)

    def test_plain_lists(self) -> None:
        text = ('// a comment\n"Items_Game" { "paint_kits" { "1" { name "a \\"b\\" // c" } }\n'
                '"color" "1 2 3" [$X360]\n"paint_kits"\n{ "2" { "Name" "two" } } }')
        expected = {"items_game": {"paint_kits": {"1": {"name": 'a "b" // c'}, "2": {"name": "two"}}, "color": "1 2 3"}}
        for data in (text.encode(), text.encode("utf-8-sig"), text.encode("utf-16")):
            self.assertEqual(KeyValues.read(data), expected)
        for damaged in ('"a" {', '"a" { } }', '{ }', '"a" { "b" }', '"a"', '"a" {' * 100):
            with self.subTest(damaged[:12]), self.assertRaises(ConversionError):
                KeyValues.read(damaged.encode())

    def test_blocks_of_a_resource(self) -> None:
        file = ResourceFile(TestResource.file({b"RERL": b"names", b"DATA": b"values"}, b"behind"))
        self.assertEqual((file.block(b"RERL"), file.main, file.block(b"NTRO"), file.behind_main),
                         (b"names", b"values", None, b"behind"))
        with self.assertRaises(ConversionError):
            ResourceFile(TestResource.file({b"DATA": b"values"})[:-1])


if __name__ == "__main__":
    unittest.main()
