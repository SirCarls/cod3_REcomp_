"""Archives and disc images that were cut into several files."""
from __future__ import annotations

import os
import random
import unittest
import zipfile
from pathlib import Path
from typing import Dict, List, Sequence

from c3w.converters.sources.archive_parts import ArchiveParts
from c3w.converters.sources.joined_files import JoinedFiles
from c3w.converters.sources.source_finder import SourceFinder
from c3w.seven_zip import SevenZip
from disc_image_test_files import MadeUpXboxDisc
from test_converters_archives import MadeUpArchive, MadeUpSevenZip
from test_converters_large_archives import LargeCase, zipped


def cut(name: str, data: bytes, pieces: int) -> Dict[str, bytes]:
    """name.001, name.002 and so on, each a different size."""
    places = [len(data) * number * number // (pieces * pieces) for number in range(pieces + 1)]
    return {f"{name}.{number + 1:03}": data[places[number]:places[number + 1]] for number in range(pieces)}


class SevenZipThatLooksBeside(MadeUpSevenZip):
    """Notes the names in the folder of what it is told to open: 7-Zip finds the other parts by them."""

    def __init__(self, *arguments) -> None:
        super().__init__(*arguments)
        self.beside: List[List[str]] = []

    def open(self, path: Path) -> MadeUpArchive:
        self.beside.append([path.name] + sorted(other.name for other in path.parent.iterdir() if other != path))
        return super().open(path)


class ArchivePartsTest(unittest.TestCase):
    def test_every_way_to_cut_in_order(self) -> None:
        for first, later in (("a/Pack.part1.rar", ("a/pack.part2.RAR", "a/Pack.part10.rar")),
                             ("a/pack.part001.rar", ("a/pack.part002.rar",)),
                             ("pack.7z.001", ("pack.7z.002", "pack.7z.003")),
                             ("Game.iso.001", ("Game.iso.002",)),
                             ("pack.rar", ("pack.r00", "pack.r01")),
                             ("pack.zip", ("pack.z01", "pack.z02"))):
            with self.subTest(first):
                self.assertFalse(ArchiveParts.is_a_later_one(first))
                self.assertTrue(all(map(ArchiveParts.is_a_later_one, later)))
                if "10" not in later[-1]:
                    others = reversed((first, *later, "x.r00", "pack.part2.rar"))
                    self.assertEqual(ArchiveParts.together_with(first, others), [first, *later])

    def test_after_the_hundredth(self) -> None:
        names = ["pack.rar"] + [f"pack.{letter}{number:02}" for letter in "rs" for number in range(100)]
        mixed = random.Random(1).sample(names, len(names))
        self.assertEqual(ArchiveParts.together_with("pack.rar", mixed), names)

    def test_what_is_whole_or_no_archive(self) -> None:
        for name in ("pack.rar", "pack.7z", "pack.zip", "gun.002", "gun.part2.png", "mp_dome.d3dbsp", "a.b/c", ".rar"):
            self.assertEqual(ArchiveParts.together_with(name, ["other.r00", "pack2.z01", "b/pack.r00"]), [name])
            self.assertFalse(ArchiveParts.is_a_later_one(name))

    def test_the_names_they_have_in_common(self) -> None:
        names = ("My.Pack.part01.rar", "My.Pack.7z.001", "My.Pack.zip", "My.Pack.pk3")
        self.assertEqual([ArchiveParts.title_of(Path(name)) for name in names], ["My.Pack"] * 4)


class JoinedFilesTest(LargeCase):
    def test_every_place_and_length(self) -> None:
        data = os.urandom(300)
        self.put({**cut("a", data, 4), "empty": b""})
        paths = [self.source / name for name in ("a.001", "a.002", "empty", "a.003", "a.004")]
        with JoinedFiles.opened(paths) as joined:
            for start in range(0, 310, 7):
                for count in (0, 1, 50, 299, 1000):
                    joined.seek(start)
                    self.assertEqual(joined.read(count), data[start:start + count])
            joined.seek(-5, os.SEEK_END)
            self.assertEqual((joined.read(), joined.tell()), (data[-5:], 300))


class SweepTest(LargeCase):
    ZIP = zipped({"level.ff": os.urandom(5000)})
    DISC = MadeUpXboxDisc({"maps/level.ff": b"disc" * 700}).data

    def paths(self, **more) -> Sequence[str]:
        return sorted(self.found(**more))

    def test_cut_plainly(self) -> None:
        self.put({**cut("pack.zip", self.ZIP, 3), **cut("Game.iso", self.DISC, 3)})
        self.assertEqual(self.paths(), ["Game.iso.001/maps/level.ff", "pack.zip.001/level.ff"])
        self.assertEqual(self.refused, {})

    def test_cut_plainly_in_an_archive(self) -> None:
        self.put({"all.zip": zipped({**cut("a/pack.zip", self.ZIP, 3), **cut("Game.iso", self.DISC, 2)})})
        self.assertEqual(self.paths(), ["all.zip/Game.iso.001/maps/level.ff", "all.zip/a/pack.zip.001/level.ff"])

    def test_seven_zip_finds_all_parts_beside_each_other(self) -> None:
        for names in (("My Pack.part1.rar", "My Pack.part2.rar"), ("My Pack.rar", "My Pack.r00", "My Pack.r01"),
                      ("My Pack.7z.001", "My Pack.7z.002")):
            start = b"7z\xbc\xaf\x27\x1c" if "7z" in names[0] else b"Rar!\x1a\x07"
            files = {name: start + os.urandom(40) for name in names}
            with self.subTest(names[0]):
                seven_zip = SevenZipThatLooksBeside(MadeUpArchive({"level.ff": b"level"}))
                self.put({"all.zip": zipped({"parts/" + name: data for name, data in files.items()})})
                self.assertEqual(self.paths(seven_zip=seven_zip), [f"all.zip/parts/{names[0]}/level.ff"])
                self.assertEqual(seven_zip.beside, [[name.replace("My Pack", "archive") for name in names]])
                self.assertEqual(seven_zip.opened, [files[names[0]]])

    def test_which_names_seven_zip_finds_by_itself(self) -> None:
        for names, alike in ((("a.part1.rar", "a.part2.rar"), True), (("a.rar", "a.r00"), True),
                             (("a.7z.001", "a.7z.002"), True), (("A.RAR", "A.R00"), True),
                             (("a.7Z.001", "a.7z.002"), False), (("a.7z.001", "A.7z.002"), False)):
            with self.subTest(names):
                self.assertEqual(ArchiveParts.are_spelled_alike([Path(name) for name in names]), alike)

    def test_a_zip_with_its_parts_beside_it_goes_to_seven_zip(self) -> None:
        seven_zip = SevenZipThatLooksBeside(MadeUpArchive({"level.ff": b"level"}))
        self.put({"pack.z01": b"PK\x07\x08" + self.ZIP[:900], "pack.zip": self.ZIP[900:], "other.zip": self.ZIP})
        self.assertEqual(self.paths(seven_zip=seven_zip), ["other.zip/level.ff", "pack.zip/level.ff"])
        self.assertEqual(len(seven_zip.opened), 1)

    def test_what_is_missing_is_named(self) -> None:
        parts = cut("pack.zip", self.ZIP, 4)
        del parts["pack.zip.003"]
        lost = cut("lost.7z", b"7z\xbc\xaf\x27\x1c" + os.urandom(90), 3)
        del lost["lost.7z.001"]
        self.put({**parts, **lost, "all.zip": zipped({"a/old.r00": b"Rar!", "a/old.r01": b"", "good.ff": b"good"})})
        self.assertEqual(self.paths(seven_zip=MadeUpSevenZip(MadeUpArchive({}))), ["all.zip/good.ff"])
        self.assertRegex(self.refused.pop("pack.zip.001"), r"between pack\.zip\.002 and pack\.zip\.004 is missing")
        self.assertEqual(set(self.refused), {"lost.7z.002", "all.zip/a/old.r00"})
        self.assertRegex(self.refused["lost.7z.002"], "the first of them isn't here")

    def test_a_later_part_that_was_picked(self) -> None:
        self.put(cut("My Pack.zip", self.ZIP, 3))
        for number in "123":
            finder = SourceFinder(self.source / f"My Pack.zip.00{number}", lambda path: path.endswith(".ff"))
            self.assertEqual([(file.path, file.pack, file.picked.name[-1]) for file in finder.files()],
                             [("level.ff", "My Pack", number)])
        (self.source / "My Pack.zip.001").unlink()
        finder = SourceFinder(self.source / "My Pack.zip.002", lambda path: path.endswith(".ff"))
        self.assertEqual((list(finder.files()), [name for name, _why in finder.refused]), ([], ["My Pack.zip.002"]))


@unittest.skipUnless(SevenZip.installed(), "this computer has no 7-Zip")
class RealSevenZipTest(LargeCase):
    """7-Zip itself cuts, and opens what was cut."""

    def test_parts_that_are_spelled_in_different_ways(self) -> None:
        import subprocess
        seven_zip = SevenZip.installed()
        level = os.urandom(5000)
        (self.source / "level.ff").write_bytes(level)
        subprocess.run([str(seven_zip.program), "a", "-v2k", "Pack.7z", "level.ff"], cwd=self.source, check=True,
                       stdout=subprocess.DEVNULL)
        (self.source / "level.ff").unlink()
        (self.source / "Pack.7z.001").rename(self.source / "Pack.7Z.001")
        (self.source / "Pack.7z.002").rename(self.source / "pack.7z.002")
        self.assertEqual(self.found(seven_zip=seven_zip), {"Pack.7Z.001/level.ff": level})
        self.assertEqual({path.name for path in self.source.iterdir()}, {"Pack.7Z.001", "pack.7z.002", "Pack.7z.003"})

    def test_its_own_parts(self) -> None:
        import subprocess
        seven_zip = SevenZip.installed()
        level = os.urandom(5000)
        (self.source / "level.ff").write_bytes(level)
        for kind in ("7z", "zip"):
            subprocess.run([str(seven_zip.program), "a", f"-t{kind}", "-v2k", f"pack.{kind}", "level.ff"],
                           cwd=self.source, check=True, stdout=subprocess.DEVNULL)
        self.assertEqual(self.found(seven_zip=seven_zip), {name: level for name in (
            "level.ff", "pack.7z.001/level.ff", "pack.zip.001/level.ff")})


if __name__ == "__main__":
    unittest.main()
