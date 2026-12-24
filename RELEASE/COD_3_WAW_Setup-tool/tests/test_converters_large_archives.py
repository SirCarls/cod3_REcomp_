"""Disc images and console packages in archives, as they are downloaded, and packages in many parts."""
from __future__ import annotations

import io
import os
import tempfile
import unittest
import zipfile
from pathlib import Path
from typing import Dict
from unittest import mock

from c3w.converters.safety_limits import SafetyLimits
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.disc_images.package_parts import PackageParts
from c3w.converters.sources.source_finder import SourceFinder
from c3w.converters.sources.unpacked_to_disk import UnpackedToDisk
from disc_image_test_files import MadeUpPackageParts, MadeUpXboxDisc, MadeUpXboxPackage
from test_converters_archives import MadeUpArchive, MadeUpSevenZip


def zipped(files: Dict[str, bytes]) -> bytes:
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    return packed.getvalue()


class LargeCase(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.source, self.work = Path(folder.name) / "source", Path(folder.name) / "work"
        self.source.mkdir()
        for held in (mock.patch.object(SafetyLimits, "LARGEST_HELD_BYTES", 1000),
                     mock.patch.object(SafetyLimits, "LEAST_FREE_ON_DISK", 0)):
            held.start()
            self.addCleanup(held.stop)

    def put(self, files: Dict[str, bytes]) -> None:
        for name, data in files.items():
            (self.source / name).parent.mkdir(parents=True, exist_ok=True)
            (self.source / name).write_bytes(data)

    def found(self, seven_zip=None, should_stop=None) -> Dict[str, bytes]:
        """All .ff files, by their paths. The place for unpacking is empty afterwards."""
        with ArchiveOpener(lambda: seven_zip, should_stop, self.work) as archives:
            finder = SourceFinder(self.source, lambda path: path.endswith(".ff"), archives=archives)
            files = list(finder.files())
            found = {file.path: file.read() for file in files + files[::-1]}         # in any order
        self.refused = dict(finder.refused)
        self.assertEqual(list(self.work.glob("*")), [])
        return found


class UnpackedToDiskTest(LargeCase):
    ONE, TWO = (MadeUpXboxDisc({"maps/level.ff": word * 700}).data for word in (b"one", b"two"))

    def test_disc_images_in_archives(self) -> None:
        self.put({"one.zip": zipped({"One.iso": self.ONE}), "both.zip": zipped({"One.iso": self.ONE, "Two.iso": self.TWO})})
        self.assertEqual(self.found(), {"one.zip/One.iso/maps/level.ff": b"one" * 700,
                                        "both.zip/One.iso/maps/level.ff": b"one" * 700,
                                        "both.zip/Two.iso/maps/level.ff": b"two" * 700})

    def test_an_image_in_an_archive_in_an_archive(self) -> None:
        self.put({"all.zip": zipped({"one.zip": zipped({"One.iso": self.ONE, "readme": os.urandom(2000)})})})
        self.assertEqual(self.found(), {"all.zip/one.zip/One.iso/maps/level.ff": b"one" * 700})

    def test_seven_zip_gets_a_file_of_its_own(self) -> None:
        seven_zip = MadeUpSevenZip(MadeUpArchive({"level.ff": b"level"}))
        inner = b"Rar!" + os.urandom(3000)
        self.put({"all.zip": zipped({"part/pack.rar": inner})})
        self.assertEqual(self.found(seven_zip), {"all.zip/part/pack.rar/level.ff": b"level"})
        self.assertEqual(set(seven_zip.opened), {inner})

    def test_room_for_only_one(self) -> None:
        """The one that isn't read makes room, and is unpacked again when it is."""
        self.put({"both.zip": zipped({"One.iso": self.ONE, "Two.iso": self.TWO})})

        def room(disk: UnpackedToDisk) -> int:
            used = sum(path.stat().st_size for path in self.work.rglob("*.iso"))
            return len(self.ONE) + 100 - used
        with mock.patch.object(UnpackedToDisk, "_room", room):
            self.assertEqual(len(self.found()), 2)

    def test_no_room_at_all(self) -> None:
        self.put({"both.zip": zipped({"One.iso": self.ONE, "level.ff": b"beside"})})
        with mock.patch.object(SafetyLimits, "LEAST_FREE_ON_DISK", 1 << 60):
            self.assertEqual(self.found(), {"both.zip/level.ff": b"beside"})
        self.assertRegex(self.refused["both.zip/One.iso"], "GB of free room .* unpack One.iso yourself")

    def test_an_archive_that_ends_early_or_lies_about_its_size(self) -> None:
        whole = zipped({"One.iso": self.ONE, "level.ff": b"beside"})
        damaged = bytearray(whole)
        damaged[60:80] = bytes(20)
        self.put({"damaged.zip": bytes(damaged)})
        self.assertEqual(self.found(), {"damaged.zip/level.ff": b"beside"})
        self.assertIn("damaged", self.refused["damaged.zip/One.iso"])

    def test_what_an_import_left_behind_goes_a_day_later(self) -> None:
        old, new = self.work / "unpacking-old", self.work / "unpacking-new"
        for folder in (old, new):
            folder.mkdir(parents=True)
        os.utime(old, (0, 0))
        self.put({"one.zip": zipped({"One.iso": self.ONE})})
        with self.assertRaises(AssertionError):              # (the new one is still there)
            self.found()
        self.assertEqual(list(self.work.iterdir()), [new])


class PackagePartsTest(LargeCase):
    RUN, RUNS = 0x14000, 2
    NAME = "41560000/00007000/0123456789ABCDEF0123456789ABCDEF01234567"

    def setUp(self) -> None:
        super().setUp()
        for size in (mock.patch.multiple(PackageParts, RUN=self.RUN, RUNS_IN_PART=self.RUNS,
                                         DATA_IN_PART=self.RUN * self.RUNS),):
            size.start()
            self.addCleanup(size.stop)
        self.level = os.urandom(self.RUN * self.RUNS * 3)
        self.disc = MadeUpXboxDisc({"small.ff": b"small", "maps/level.ff": self.level}).data

    def parts(self, starts_at: int = 0) -> Dict[str, bytes]:
        return MadeUpPackageParts(self.disc, self.RUN, self.RUNS, starts_at).files(self.NAME)

    def test_loose_and_in_an_archive_with_and_without_the_empty_start(self) -> None:
        inside = {"Data0000/maps/level.ff": self.level, "Data0000/small.ff": b"small"}
        for starts_at in (0, 0x10000):
            files = self.parts(starts_at)
            self.assertGreater(len(files), 4)
            self.put(files)
            self.put({"game.zip": zipped(files)})
            self.assertEqual(self.found(), {
                **{f"{self.NAME}.data/{path}": data for path, data in inside.items()},
                **{f"game.zip/{self.NAME}.data/{path}": data for path, data in inside.items()}})
            self.assertIn(".data at its end", self.refused[self.NAME])

    def test_a_missing_part_costs_only_what_is_in_it(self) -> None:
        files = self.parts()
        self.put({name: data for name, data in files.items() if not name.endswith("Data0002")})
        with ArchiveOpener(lambda: None, None, self.work) as archives:
            found = {file.name: file for file in
                     SourceFinder(self.source, lambda path: path.endswith(".ff"), archives=archives).files()}
            self.assertEqual(found["small.ff"].read(), b"small")
            with self.assertRaisesRegex(Exception, "Data0002 of 0123456789ABCDEF.* is missing"):
                found["level.ff"].read()

    def test_a_link_among_the_parts_is_not_followed(self) -> None:
        self.put(self.parts())
        folder = self.source / f"{self.NAME}.data"
        part = folder / "Data0002"
        part.rename(self.source / "elsewhere")
        part.symlink_to(self.source / "elsewhere")
        self.assertNotIn(2, PackageParts.together_with(folder / "Data0000"))
        self.assertIn(1, PackageParts.together_with(folder / "Data0000"))

    def test_a_folder_that_only_has_such_names(self) -> None:
        self.put({"My.data/Data0000": b"notes", "My.data/Data0001": b"notes", "level.ff": b"level"})
        self.assertEqual(self.found(), {"level.ff": b"level"})
        self.assertEqual(self.refused, {})


class PackageKindTest(LargeCase):
    def test_what_has_no_guns_is_passed_over_with_a_word_why(self) -> None:
        package = bytearray(MadeUpXboxPackage({"asset_v2.bin": b"shirt"}).data)
        package[0x344:0x348] = bytes.fromhex("00009000")
        self.put({"41560000/00009000/0123456789ABCDEF": bytes(package), "level.ff": b"level"})
        self.assertEqual(self.found(), {"level.ff": b"level"})
        self.assertIn("clothes for an Xbox avatar", self.refused["41560000/00009000/0123456789ABCDEF"])


if __name__ == "__main__":
    unittest.main()
