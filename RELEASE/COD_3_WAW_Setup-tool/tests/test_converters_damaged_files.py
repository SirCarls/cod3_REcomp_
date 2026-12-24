"""Files that were damaged, or made to be so, in a way that once cost the tool minutes, much memory or a crash."""
import io
import json
import struct
import unittest
import zlib
from contextlib import contextmanager
from pathlib import Path
from types import SimpleNamespace
from typing import Dict, List, Optional
from unittest import mock

from c3w.converters.camos.camo_list import CamoList
from c3w.converters.camos.camo_set import CamoSetFinder
from c3w.converters.errors import ConversionError
from c3w.converters.gloves.arms_fitter import ArmsFitter
from c3w.converters.models.material import Material
from c3w.converters.models.model import Model
from c3w.converters.models.readers.material_file import MaterialFile
from c3w.converters.models.readers.model_reader import ModelReader
from c3w.converters.pictures.readers.gif_canvas import GifCanvas
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.safety_limits import SafetyLimits
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.disc_images.disc_images import DiscImages
from c3w.converters.sources.disc_images.iso9660_disc import Iso9660Disc
from c3w.converters.sources.file_holder import FileHolder
from c3w.converters.sources.packed_source import PackedSource
from c3w.converters.sources.source_file import SourceFile
from c3w.converters.sources.unpacked_files import UnpackedFiles
from c3w import xiso
from c3w.seven_zip import PackedEntry, SevenZipArchive, SevenZipError, SevenZipStopped

from arms_test_models import TestArms
from converter_test_files import TestGif, TestPixels, TestPng
from disc_image_test_files import SECTOR, MadeUpDvd, MadeUpXboxDisc
from model_test_files import TestCast, TestModels, TestSemodel, TestXmodelExport
from test_converters_archives import MadeUpArchive


class SevenZipOfBytes:
    """Prints for each file what a 7-Zip would: all of it, or less where the archive is damaged."""

    def __init__(self, files: Dict[str, bytes], comes_out_as: Dict[str, bytes]) -> None:
        self._files, self._comes_out_as = files, comes_out_as
        self.runs: List[List[str]] = []

    def archive(self) -> SevenZipArchive:
        archive = SevenZipArchive(self, Path("made up.7z"))
        archive._entries = [PackedEntry(name, len(data), zlib.crc32(data), False)
                            for name, data in self._files.items()]
        return archive

    @contextmanager
    def run(self, _command: str, *switches: str, archive: Path):
        names = Path(switches[-1][len("-i@"):]).read_text("utf-8").splitlines()
        self.runs.append([name.strip('"') for name in names])
        yield io.BytesIO(b"".join(self._comes_out_as.get(name, self._files[name]) for name in self.runs[-1]))


class DamagedArchiveTest(unittest.TestCase):
    FILES = {f"{number:03}.png": bytes([number + 1]) * (10 + number) for number in range(100)}

    def unpacked(self, comes_out_as: Dict[str, bytes]):
        seven_zip = SevenZipOfBytes(self.FILES, comes_out_as)
        archive = seven_zip.archive()
        found = {entry.name: data for entry, data in archive.unpack(self.FILES)}
        self.assertEqual(list(self.FILES), list(found))                   # each comes, whole or not
        return found, len(seven_zip.runs)

    def test_a_file_with_changed_bytes_costs_no_new_run(self) -> None:
        damaged = {name: b"x" * len(self.FILES[name]) for name in ("003.png", "050.png", "099.png")}
        found, runs = self.unpacked(damaged)
        self.assertEqual(({**self.FILES, **dict.fromkeys(damaged)}, 1), (found, runs))

    def test_behind_a_file_that_ends_early_a_new_run_starts(self) -> None:
        found, runs = self.unpacked({"003.png": b"xx", "050.png": b""})
        self.assertEqual(({**self.FILES, "003.png": None, "050.png": None}, 3), (found, runs))

    def test_an_archive_that_was_cut_off_is_not_gone_through_for_every_file(self) -> None:
        behind = list(self.FILES)[40:]
        found, runs = self.unpacked(dict.fromkeys(behind, b""))
        self.assertEqual({**self.FILES, **dict.fromkeys(behind)}, found)
        self.assertLessEqual(runs, 1 + SevenZipArchive.MOST_RUNS_IN_VAIN)

    def test_after_a_run_that_broke_off_the_next_file_is_still_asked_for(self) -> None:
        archive = MadeUpArchive({"a.png": b"a", "b.png": b"b"})
        whole_unpack, errors = archive.unpack, [SevenZipError("doesn't start")]

        def unpack(names):
            if errors:
                raise errors.pop()
            yield from whole_unpack(names)
        archive.unpack = unpack
        files = UnpackedFiles(archive)
        with self.assertRaises(SevenZipError):
            files.read(archive.entries[0], ["a.png", "b.png"])
        self.assertEqual(b"b", files.read(archive.entries[1], ["b.png"]))

    def test_a_file_that_never_comes_out_is_damaged(self) -> None:
        archive = MadeUpArchive({"a.png": b"a"})
        archive.unpack = lambda names: (row for row in ())
        self.assertIsNone(UnpackedFiles(archive).read(archive.entries[0], ["a.png"]))

    def test_one_too_large_for_the_memory_is_left_out_of_the_run_and_its_head_read_alone(self) -> None:
        archive = MadeUpArchive({"a.ff": b"a" * 5, "level.ff": b"level" * 100, "z.ff": b"z" * 5})
        archive.pieces_of = lambda entry, most: iter([b"lev", b"el", b"never asked for"])
        unpacked = UnpackedFiles(archive)
        with mock.patch.object(SafetyLimits, "LARGEST_SOURCE_BYTES", 100):
            small, large, last = PackedSource("pack.rar", lambda: unpacked).files(lambda _path: True)
            self.assertEqual((b"aaaaa", b"leve", b"zzzzz"), (small.read(), large.read_head(4), last.read()))
            with self.assertRaisesRegex(ConversionError, "500 bytes, over"):
                large.read()
        self.assertEqual([["a.ff", "z.ff"]], archive.starts)

    def test_a_seven_zip_that_does_not_start_is_no_fault_of_this_tool(self) -> None:
        class Broken(SimpleNamespace):
            @property
            def unpacks_rar(self) -> bool:
                raise SevenZipError("7-Zip (7z) doesn't start: no such file")
        with ArchiveOpener(Broken) as archives, self.assertRaisesRegex(ConversionError, "7-Zip .* doesn't start"):
            archives._seven_zip_for(FileHolder.RAR)


class DamagedDiscTest(unittest.TestCase):
    FILES = {"a/one.ff": b"one", "b/two.ff": b"two"}

    def files(self, data: bytes) -> list:
        image = io.BytesIO(data)
        try:
            return DiscImages.kind_of(image).files(image)
        finally:
            self.assertFalse(image.closed)                    # it belongs to whoever opened it

    def test_a_dvd_whose_names_are_longer_than_their_rows(self) -> None:
        data = bytearray(MadeUpDvd(self.FILES).data)
        data[data.index(b"ONE.FF;1") - 1] = 200
        with self.assertRaisesRegex(ConversionError, "damaged"):
            self.files(bytes(data))

    def test_a_dvd_with_more_folders_than_there_can_be(self) -> None:
        with mock.patch.object(Iso9660Disc, "MOST_TABLE_BYTES", 2 * SECTOR), \
                self.assertRaisesRegex(ConversionError, "larger than any disc's"):
            self.files(MadeUpDvd(self.FILES).data)

    def test_a_dvd_with_very_many_files_is_cut_there(self) -> None:
        with mock.patch.object(SafetyLimits, "MOST_ARCHIVE_ENTRIES", 1):
            self.assertEqual(1, len(self.files(MadeUpDvd(self.FILES).data)))

    def test_an_xbox_disc_with_more_files_than_there_can_be(self) -> None:
        with mock.patch.object(xiso, "MAX_ENTRIES", 3), self.assertRaisesRegex(ConversionError, "more files than"):
            self.files(MadeUpXboxDisc(self.FILES).data)

    def test_an_xbox_disc_with_a_name_that_is_not_there(self) -> None:
        data = bytearray(MadeUpXboxDisc(self.FILES).data)
        data[data.index(b"one.ff") - 1] = 250
        self.assertEqual(["b/two.ff"], [file.path for file in self.files(bytes(data))])


class DamagedPictureTest(unittest.TestCase):
    def test_a_palette_of_more_than_256_colours(self) -> None:
        with self.assertRaisesRegex(ConversionError, "without a proper palette"):
            PictureReader().read_frames(TestPng.file(2, 1, 3, 8, [b"\0\1"], palette=bytes(900)))

    def test_a_huge_moving_gif_is_refused_before_it_is_drawn(self) -> None:
        colours = ((0, 0, 0), (255, 255, 255))
        moving = TestGif(8192, 8192, colours).add(b"\0", 1, 1).add(b"\1", 1, 1).file()
        with mock.patch.object(GifCanvas, "__init__", side_effect=AssertionError("drawn")), \
                self.assertRaisesRegex(ConversionError, "8192 x 8192.*make it smaller"):
            PictureReader().read_frames(moving)


class DamagedModelTest(unittest.TestCase):
    @staticmethod
    def arms() -> Model:
        return TestArms().model(materials=[Material("skin", {Material.COLOUR: "skin.png"})])

    def test_a_triangle_with_an_impossible_material(self) -> None:
        whole = TestXmodelExport.file(TestModels.made_up(surfaces=1))
        for number in (b"-1", b"999999999"):              # the second one once made as many empty materials
            with self.subTest(number), self.assertRaises(ConversionError):
                ModelReader().read(whole.replace(b"TRI 0 0 ", b"TRI 0 " + number + b" "), "x")

    def test_a_corner_tied_to_very_many_bones(self) -> None:
        """The file says so and ends there: nothing is made for the ties that it doesn't have."""
        whole = TestSemodel.file(TestModels.made_up(surfaces=1))
        for ties in (0, 200, 255):
            for at in range(len(whole)):
                changed = whole[:at] + bytes([ties]) + whole[at + 1:]
                try:
                    ModelReader().read(changed, "x")
                except ConversionError:
                    pass

    def test_a_node_with_more_values_than_it_has_room_for(self) -> None:
        value = TestCast.value(b"b\0", "x", "B", [1])
        node = struct.pack("<4sIQII", b"modl", 24, 0, 50, 0)
        with self.assertRaisesRegex(ConversionError, "ends inside its values"):
            ModelReader().read(struct.pack("<4s3I", b"cast", 1, 1, 0) + node + value * 50, "x")

    def test_nodes_that_reach_into_each_other_are_not_read_again_and_again(self) -> None:
        """Each pair of nodes here would have what lies behind it read twice as often."""
        pairs = 16
        nodes = b"".join(struct.pack("<4sIQII", b"node", 48, 0, 0, 1)
                         + struct.pack("<4sIQII", b"node", 48 * (pairs - pair) - 24, 0, 0, min(4, pairs - pair - 1))
                         for pair in range(pairs))
        with self.assertRaisesRegex(ConversionError, "wrong size"):
            ModelReader().read(struct.pack("<4s3I", b"cast", 1, 1, 0) + nodes, "x")

    def test_fractions_where_a_cast_file_counts_or_points(self) -> None:
        arms = self.arms()
        for name in ("wb", "f", "mi", "p"):
            with self.subTest(name), self.assertRaisesRegex(ConversionError, "no whole number"):
                ModelReader().read(CastWithOtherKind(name, b"f\0", "f").file(arms), "x")

    def test_numbers_that_the_game_would_refuse_are_refused_here(self) -> None:
        for name in ("vp", "vn", "u0"):
            for number in (1e5, 1e200):
                with self.subTest(name, number=number), self.assertRaisesRegex(ConversionError, "out of bounds"):
                    model = ModelReader().read(CastWithOtherKind(name, b"d\0", "d", number).file(self.arms()), "x")
                    ArmsFitter().fit(model)

    def test_a_list_of_camos_is_looked_up_quickly_and_a_huge_one_is_not_read(self) -> None:
        camos = [{"patternCamoImage": f"*camo_{number}", "solidCamoImage": f"plain_{number}"} for number in range(5000)]
        listed = CamoList()
        listed.add(json.dumps({"camoSets": camos, "patternBaseImage": "bare"}).encode())
        with mock.patch.object(MaterialFile, "name_in_files", side_effect=AssertionError("worked out again")):
            self.assertTrue(listed.has("_CAMO_4999"))
            self.assertRegex(listed.why_not("plain_7"), "only the plain colour")
            self.assertRegex(listed.why_not("bare"), "without a camo")
            self.assertIsNone(listed.why_not("wall"))

        def read() -> bytes:
            raise AssertionError("was read")

        sets = CamoSetFinder(take_every_picture=False)
        sets.find([SourceFile("game/camo/list.json", CamoList.LARGEST_BYTES + 1, read)])
        self.assertRegex(sets.skipped["game/camo/list.json"], "too large")


class CastWithOtherKind(TestCast):
    """Writes one named value as another kind of number, and can put another number in it."""

    def __init__(self, name: str, kind: bytes, layout: str, number: Optional[float] = None) -> None:
        self._changes = name, kind, layout, number

    def file(self, model: Model) -> bytes:
        name, kind, layout, number = self._changes
        plain = TestCast.value

        def value(own_kind: bytes, own_name: str, own_layout: str, numbers, in_one: int = 1) -> bytes:
            if own_name != name:
                return plain(own_kind, own_name, own_layout, numbers, in_one)
            numbers = list(numbers)
            if number is not None:
                numbers[4] = number
            return plain(kind, own_name, layout, numbers)

        with mock.patch.object(TestCast, "value", staticmethod(value)):
            return TestCast.file(model)


if __name__ == "__main__":
    unittest.main()
