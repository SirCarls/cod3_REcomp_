"""What can go wrong or be different in the player's files, on the drive, and from one run to the next. The cases are
listed in docs/formats/camos_and_arms.md, "Edge cases"; every one has a test here or in the file named there.

COD3_DAMAGE_ROUNDS=20 python -m unittest ... damages twenty times as many files as usual."""
import errno
import itertools
import os
import shutil
import struct
import tempfile
import unittest
import zipfile
from pathlib import Path
from typing import Dict, List, Tuple
from unittest import mock

from arms_test_models import TestArms
from converter_test_files import TestDds, TestIwi, TestPixels, TestPng
from edge_case_files import Damage, FailingDrive, GoodFiles
from model_test_files import TestSemodel

from c3w.converters.camos.camo_builder import CamoBuilder
from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_file import CamoFile, CamoMap
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.camos.camo_settings_file import CamoSettingsFile
from c3w.converters.conversion_report import ConversionReport
from c3w.converters.converter import Take
from c3w.converters.errors import ConversionError
from c3w.converters.gloves.arms_file import ArmsFile
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.import_lock import ImportLock
from c3w.converters.models.material import Material
from c3w.converters.models.readers.material_file import MaterialFile
from c3w.converters.models.readers.model_reader import ModelReader
from c3w.converters.one_press import OnePress, OnePressReport
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.safety_limits import SafetyLimits
from c3w.converters.sources.source_list import SourceList

ROUNDS = int(os.environ.get("COD3_DAMAGE_ROUNDS", "1"))


class OnePressCase(unittest.TestCase):
    """A game's folder, and presses of the one button."""

    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder, self.game = Path(folder.name), Path(folder.name, "game")
        self.game.mkdir()
        self.lines: List[str] = []

    def put(self, files: Dict[str, bytes], folder: str = "pack") -> Path:
        for name, data in files.items():
            path = self.folder / folder / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        return self.folder / folder

    @staticmethod
    def shade(number: int, side: int = 4) -> bytes:
        """A picture that is like no other number's."""
        return TestPng.of_pixels(side, side, bytes((number % 256, number // 256, 20, 255)) * (side * side))

    def sources(self) -> SourceList:
        return SourceList.in_game_folder(self.game)

    def press(self, *places: Path, **options) -> OnePressReport:
        sources = self.sources()
        if places:
            sources.add(places)
        report = OnePress(self.game, lambda: None).run(sources, self.lines.append, **options)
        self.assert_the_game_can_read_all()
        return report

    def camos(self) -> CamoLibrary:
        return CamoLibrary.in_game_folder(self.game)

    def arms(self) -> ArmsLibrary:
        return ArmsLibrary.in_game_folder(self.game)

    def names(self) -> List[str]:
        return sorted(entry.name for entry in self.camos().entries())

    def assert_the_game_can_read_all(self) -> None:
        """Whatever happened: the lists name the files that are there, all of them are whole, none is half written, and
        no file met a fault of the tool itself."""
        for library, ending, read in ((self.camos(), CamoFile.ENDING, CamoFile().read),
                                      (self.arms(), ArmsFile.ENDING, ArmsFile().read)):
            if library.folder.is_dir():
                self.assertEqual(sorted(library.ids()), sorted(path.stem for path in library.folder.glob("*" + ending)))
                for path in library.folder.glob("*" + ending):
                    read(path.read_bytes())
        for path in (self.game / "data" / "cod3" / "arms").glob("*/*" + CamoFile.ENDING):
            CamoFile().read(path.read_bytes())
        self.assertEqual(list(self.game.rglob("*.tmp")), [])
        self.assertEqual([line for line in self.lines if ConversionReport.OWN_FAULT in line], [])


class DamagedFilesTest(OnePressCase):
    """Random damage to a good file of every kind. The tool may read what is left or refuse it, and nothing else."""

    def assert_only_refusals(self, files: Dict[str, bytes], read, count: int) -> None:
        for name, data in files.items():
            with self.subTest(name):
                read(data)                                       # the good one is good
                for number, damaged in enumerate(Damage(1).of(data, count * ROUNDS)):
                    try:
                        read(damaged)
                    except ConversionError as error:
                        self.assertTrue(str(error), f"damage {number}")

    def test_pictures(self):
        self.assert_only_refusals(GoodFiles.pictures(), PictureReader(normal_maps=True).read_frames, 150)

    def test_models(self):
        self.assert_only_refusals(GoodFiles.models(), lambda data: ModelReader().read(data, "x"), 100)
        self.assert_only_refusals(GoodFiles.materials(), lambda data: MaterialFile.read(data, "x"), 300)

    def test_the_good_files_of_a_console_are_good(self):
        place = self.put(GoodFiles.console_files())
        self.assertEqual(self.press(place).of(place), "2 camos and 2 pairs of gloves")

    def test_a_camos_settings(self):
        self.assert_only_refusals(GoodFiles.settings(), CamoSettingsFile.from_bytes, 300)

    def test_a_whole_press_with_damaged_files_of_every_kind(self):
        """A good one in the middle of them always arrives."""
        everything = {**GoodFiles.archives(), **GoodFiles.game_files(), **GoodFiles.console_files(),
                      **GoodFiles.valve_files(), **GoodFiles.models(), **GoodFiles.materials(),
                      **GoodFiles.pictures(), **GoodFiles.settings()}
        good = self.put({"good.png": self.shade(300)}, "good")
        places = []
        for number in range(4 * ROUNDS):
            files = {name: next(Damage(100 * number + kind).of(data, 1)) if number % 2
                     else list(Damage(100 * number + kind).of(data, 5))[-1]
                     for kind, (name, data) in enumerate(everything.items())}
            places.append(self.put(files, f"damaged {number}"))
            places += [places[-1] / name for name in files]
        report = self.press(*places[:len(places) // 2], good, *places[len(places) // 2:])
        self.assertEqual(report.of(good), "1 camo")
        self.assertEqual(report.ended_early, "")

    def test_many_files_with_one_reason_get_one_line(self):
        def not_read(count: int) -> List[str]:
            report = ConversionReport("camos")
            report.tell_not_read([("x", "cut short"), *((f"file {number}", "locked") for number in range(count))])
            return report.lines
        self.assertEqual(len(not_read(5)), 6)
        self.assertEqual(not_read(100), ["camos: x not read: cut short",
                                         "camos: file 0 and 99 others not read: locked"])

    def test_damage_inside_an_archive_costs_only_that_file(self):
        place = self.put({"packed.zip": GoodFiles.archives()["packed.zip"]})
        archive = bytearray((place / "packed.zip").read_bytes())
        with zipfile.ZipFile(place / "packed.zip") as opened:
            first = opened.infolist()[0]
        start = first.header_offset + 30 + len(first.filename)
        archive[start:start + 8] = b"\xff" * 8
        (place / "packed.zip").write_bytes(archive)
        report = self.press(place)
        self.assertGreater(report.added, 3)
        self.assertTrue(any("the archive may be damaged" in line for line in self.lines), self.lines)

    def test_a_locked_archive_says_so(self):
        place = self.put({"packed.zip": GoodFiles.archives()["packed.zip"]})
        data = bytearray((place / "packed.zip").read_bytes())
        at = 0
        while (at := data.find(b"PK\x01\x02", at)) >= 0:
            data[at + 8] |= 1
            at += 4
        (place / "packed.zip").write_bytes(data)
        self.assertEqual(self.press(place).added, 0)
        self.assertTrue(any("locked with a password" in line for line in self.lines), self.lines)

    def test_a_fault_of_the_tool_costs_one_camo(self):
        real_build = CamoBuilder.build
        for error in (KeyError("x"), MemoryError(), RecursionError("too deep")):
            with self.subTest(type(error).__name__):
                shutil.rmtree(self.game / "data", ignore_errors=True)
                place = self.put({f"{number}.png": self.shade(number) for number in range(3)})

                def build(builder, camo_set):
                    if camo_set.name.endswith("1"):
                        raise error
                    return real_build(builder, camo_set)

                with mock.patch.object(CamoBuilder, "build", build):
                    report = CamoConverter(self.camos()).convert([place], Take.ALL)
                self.assertEqual((len(report.stored), len(report.failed)), (2, 1))
                self.assertEqual(self.names(), ["pack / 0", "pack / 2"])


class PictureShapesTest(OnePressCase):
    SIDES = (1, 2, 3, 4, 5, 7, 12, 100, 257)

    def test_odd_sizes(self):
        """Neither square nor a power of two, down to one pixel, plain and in blocks. The game gets every pixel."""
        sizes: List[Tuple[int, int]] = [*itertools.product(self.SIDES, self.SIDES), (1, 2048), (2048, 3)]
        files = {}
        for width, height in sizes:
            blocks = TestPixels.colour_blocks(width, height, 8)
            files[f"plain_{width}x{height} ._c.png"] = TestPng.of_pixels(width, height)
            files[f"blocks_{width}x{height} ._c.dds"] = TestDds.four_cc(b"DXT1", width, height, [blocks])
        report = CamoConverter(self.camos()).convert([self.put(files)], Take.ALL)
        self.assertEqual(report.failed, [])
        self.assertEqual(len(report.stored) + report.doubles, len(files))
        self.assertGreater(len(report.stored), len(sizes))
        self.assert_the_game_can_read_all()
        for entry in self.camos().entries():
            (camo_file,) = self.camos().files_of(entry.asset_id)
            picture = CamoFile().read(camo_file.read_bytes()).maps[0].picture
            self.assertIn(f"_{picture.width}x{picture.height} ", entry.name)

    def test_impossible_sizes(self):
        too_long = SafetyLimits.LARGEST_SIDE + 1
        files = {"none_c.dds": TestDds.four_cc(b"DXT1", 0, 0, [b""]),
                 "flat_c.dds": TestDds.four_cc(b"DXT1", 64, 0, [b""]),
                 "long_c.dds": TestDds.four_cc(b"DXT1", too_long, 4, [bytes(8 * (too_long + 3) // 4)]),
                 "huge_c.dds": TestDds.four_cc(b"DXT1", 0x7FFFFFFF, 0x7FFFFFFF, [bytes(64)]),
                 "empty_c.png": b"", "good_c.png": self.shade(1)}
        report = CamoConverter(self.camos()).convert([self.put(files)], Take.ALL)
        self.assertEqual((len(report.stored), len(report.failed)), (1, 5))

    def test_every_mixture_of_maps(self):
        """A camo needs its colours or its shine; whatever else is missing, damaged or of another size may be."""
        endings = {"_c": CamoMap.COLOUR, "_s": CamoMap.SPECULAR, "_env": CamoMap.ENVIRONMENT, "_scroll": CamoMap.GLOW}
        states = ("missing", "damaged", "good")
        files, usable = {}, 0
        for number, mixture in enumerate(itertools.product(states, repeat=4)):
            there = dict(zip(endings, mixture))
            for place, (ending, state) in enumerate(there.items()):
                if state != "missing":
                    data = TestPng.of_pixels(2 << place, 8, bytes((number, 90, 200, 255)) * (16 << place))
                    files[f"mixture {number}/m{number}{ending}.png"] = data if state == "good" else data[:40]
            lone_glow = there["_c"] == "missing" and there["_scroll"] == "good"
            usable += (there["_c"] == "good" or lone_glow
                       or (there["_c"] == "missing" and there["_scroll"] == "missing" and there["_s"] == "good"))
        report = CamoConverter(self.camos()).convert([self.put(files)], Take.ALL)
        self.assertEqual([why for _name, why in report.failed if not why], [])
        self.assertEqual(len(report.stored) + report.doubles, usable, report.failed)
        self.assert_the_game_can_read_all()

    def test_names_of_every_kind(self):
        """Other languages, signs, a name with no letters, one as long as a drive allows, and two that differ only in
        capitals, which Windows takes for one."""
        names = ("камуфляж", "迷彩", "تمويه", "🐯 tiger", "%s {0} \\u0000 & 'quoted'", "...", "-", " ", "x" * 240, "nul",
                 "con", "Gold", "gold", "tab\there", "line\nbreak")
        place = self.put({f"{name}.png": self.shade(number) for number, name in enumerate(names)})
        report = self.press(place)
        listed = self.camos().entries()
        # "Gold" and "gold" are one camo, for on Windows they are one file; "..." is hidden by its first dot.
        self.assertEqual((report.added, len(listed)), (len(names) - 2, len(names) - 2))
        self.assertTrue(all(entry.name.isprintable() and entry.name for entry in listed))
        index = (self.camos().folder / CamoLibrary.INDEX_NAME).read_bytes()
        self.assertEqual(len(index.decode("utf-8").splitlines()), len(listed) + 1)


class OtherBonesTest(OnePressCase):
    """Arms from a game nobody has seen: other names, bones missing, turned round, more or fewer of them."""

    def convert(self, change) -> OnePressReport:
        arms = TestArms()
        change(arms)
        return self.press(self.put({"viewhands_new.semodel": TestSemodel.file(arms.model())}, "models"))

    def renamed(self, old: str, new: str):
        def change(arms) -> None:
            for bone in arms.bones:
                bone.name = bone.name.replace(old, new)
        return change

    def test_names_nobody_knows_are_refused(self):
        self.assertEqual(self.convert(self.renamed("", "bone_")).added, 0)

    def test_arms_with_one_hand_only(self):
        self.assertEqual(self.convert(self.renamed("_ri", "_gone")).added, 0)
        self.assertTrue(any("1 other models with such names are no arms" in line for line in self.lines), self.lines)

    def test_further_bones_do_no_harm(self):
        def change(arms) -> None:
            for number in range(200):
                arms.add(f"tag_strap_{number}", arms.bones[number % 20].name, (1.0, 0.0, 0.0))
        self.assertEqual(self.convert(change).added, 1)

    def test_broken_places(self):
        """Such arms are taken or refused, and what is taken can be read (see OnePressCase.press)."""
        arms = TestArms()
        arms.bones[3].position = (1234.5, 0.0, 0.0)
        good = TestSemodel.file(arms.model())
        self.assertIn(struct.pack("<f", 1234.5), good)
        for number in (float("nan"), float("inf"), 1e38):
            with self.subTest(number):
                broken = good.replace(struct.pack("<f", 1234.5), struct.pack("<f", number))
                self.press(self.put({"viewhands_new.semodel": broken}, "models"))

    def test_all_bones_in_one_place(self):
        def change(arms) -> None:
            for bone in arms.bones:
                bone.position = (0.0, 0.0, 0.0)
        self.convert(change)

    def test_a_model_without_corners_or_pictures(self):
        model = TestArms().model(materials=[Material("skin", {})])
        for mesh in model.meshes:
            mesh.triangles.clear()
        self.assertEqual(self.press(self.put({"viewhands_empty.semodel": TestSemodel.file(model)}, "empty")).added, 0)


class TwoImportsTest(OnePressCase):
    """The setup tool is open twice, or its page and the command line work on one game."""

    def test_the_second_at_the_same_time_ends_and_harms_nothing(self):
        first, second = self.put({"a.png": self.shade(1)}, "one"), self.put({"b.png": self.shade(2)}, "two")
        with ImportLock(self.game / "data" / "cod3"):
            report = self.press(first, second)
            self.assertEqual((report.ended_early, report.added), (ImportLock.HELD_BY_ANOTHER, 0))
        self.assertEqual(self.press().added, 2)       # the lock is free again, and nothing counted as done

    def test_one_after_the_other_keeps_what_both_made(self):
        """Both were opened before either wrote anything."""
        first, second = (CamoConverter(self.camos(), lambda: None) for _ in range(2))
        for number, converter in enumerate((first, second, first)):
            place = self.put({f"camo {number}.png": self.shade(number)}, f"pack {number}")
            self.assertEqual(len(converter.convert([place], Take.ALL).stored), 1)
        self.assertEqual(self.names(), [f"pack {number} / camo {number}" for number in range(3)])
        self.assert_the_game_can_read_all()

    def test_a_drive_without_locks(self):
        with mock.patch.object(ImportLock, "_take", side_effect=OSError(errno.ENOTSUP, "no locks here")):
            self.assertEqual(self.press(self.put({"a.png": self.shade(1)})).added, 1)


class CutOffTest(OnePressCase):
    """The power went, or the tool was closed by force, in the middle of an import."""

    def test_what_it_left_is_gone_after_the_next_press_and_nothing_else(self):
        data = self.game / "data" / "cod3"
        left = ["unpacking-ab/1/0.iso", "ripped-cd/x/y", "camos/index.tsv.tmp", "arms/arms_1.c3arms.tmp",
                "camo_and_glove_sources.json.tmp"]
        kept = ["my notes.txt", "unpacking-not a folder", "camos/my notes.txt"]
        outside = self.put({"elsewhere/a.tmp": b"the player's"}, "outside")
        for name in left + kept:
            path = data / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"half")
        if os.name != "nt":
            os.symlink(outside / "elsewhere", data / "ripped-link")
            os.symlink(outside / "elsewhere", data / "unsure")
        self.assertEqual(self.press(self.put({"a.png": self.shade(1)})).added, 1)
        self.assertEqual([name for name in left if (data / name).exists()], [])
        self.assertEqual([name for name in kept if not (data / name).exists()], [])
        self.assertEqual((outside / "elsewhere" / "a.tmp").read_bytes(), b"the player's")


class MissingPicturesTest(OnePressCase):
    """A game that isn't whole: its level files are there, the archives with their pictures are not."""

    def test_arms_whose_pictures_are_in_no_archive(self):
        level = GoodFiles.game_files()["level.ff"]
        report = self.press(self.put({"zone/english/common_mp.ff": level, "BlackOpsMP.exe": b"MZ"}, "a game"))
        self.assertEqual(report.added, 1, self.lines)
        self.assertTrue(any("~-gviewarm_c" in line for line in self.lines), self.lines)


class DriveTest(OnePressCase):
    """The drive is full, can't be written to, or a file is gone or held by another program while it is read."""

    def setUp(self) -> None:
        super().setUp()
        model = TestArms().model(materials=[Material("skin", {Material.COLOUR: "skin.png"})])
        self.exports = self.put({"viewhands_a.semodel": TestSemodel.file(model), "skin.png": self.shade(9)}, "exports")
        self.pack = self.put({f"{number}.png": self.shade(number) for number in range(3)})

    def test_it_fills_up_or_locks_at_every_single_file(self):
        """Every write fails once. What was made until then is kept, and the next press makes the rest."""
        for code in (errno.ENOSPC, errno.EACCES):
            for number in range(60):
                shutil.rmtree(self.game / "data", ignore_errors=True)
                self.sources().add([self.exports, self.pack])
                failing = FailingDrive(number, code)
                with failing:
                    report = OnePress(self.game, lambda: None).run(self.sources(), self.lines.append)
                if not failing.has_failed:
                    self.assertGreater(number, 6)                          # that many files are written
                    break
                with self.subTest(code=errno.errorcode[code], write=number):
                    said_so = any("will be gone through again" in line for line in self.lines[-2:])
                    self.assertTrue(report.ended_early or report.has_failures or said_so, self.lines[-5:])
                    self.press(self.exports, self.pack)
                    self.assertEqual((len(self.camos()), len(self.arms())), (3, 1))
            else:
                self.fail("there is no end to the files written")

    def test_files_that_go_while_the_import_runs(self):
        """A drive that is pulled out, or a program that holds a file."""
        def remove_one(_share: float) -> None:
            (self.pack / "1.png").unlink(missing_ok=True)
            shutil.rmtree(self.exports, ignore_errors=True)
        report = self.press(self.exports, self.pack, progress=remove_one)
        self.assertEqual(report.ended_early, "")
        self.assertEqual(self.names(), ["pack / 0", "pack / 2"])


class NextRunTest(OnePressCase):
    """Cancel, press again; add, change and lose places between two presses."""

    def everything(self) -> List[Path]:
        model = TestArms().model(materials=[Material("skin", {Material.COLOUR: "viewarm_skin_c.png"})])
        return [self.put({f"{number}.png": self.shade(number) for number in range(3)}),
                self.put({"viewarm_skin_c.png": self.shade(70), "viewarm_other_c.png": self.shade(71)}, "skins"),
                self.put({"viewhands_a.semodel": TestSemodel.file(model),
                          "viewarm_skin_c.png": self.shade(9)}, "exports"),
                self.put({"packed.zip": GoodFiles.archives()["packed.zip"]}, "archives")]

    def contents(self) -> Dict[str, bytes]:
        return {path.relative_to(self.game).as_posix(): path.read_bytes()
                for ending in (CamoFile.ENDING, ArmsFile.ENDING) for path in self.game.rglob("*" + ending)}

    def test_cancelled_at_every_moment_and_started_again(self):
        places = self.everything()
        self.press(*places)
        whole = self.contents()
        self.assertGreater(len(whole), 10)
        for moment in itertools.count():
            shutil.rmtree(self.game / "data")
            questions = itertools.count()
            report = self.press(*places, should_stop=lambda: next(questions) >= moment)
            if not report.ended_early:
                break
            self.press()                                                   # no place is added again
            self.assertEqual(self.contents(), whole, f"stopped at question {moment}")
        self.assertGreater(moment, 10)

    def test_a_second_press_reads_nothing_again(self):
        places = self.everything()
        self.press(*places)
        before = self.contents()
        report = self.press()
        self.assertEqual((report.unchanged, report.tried, report.added), (places, [], 0))
        self.assertEqual(self.contents(), before)

    def test_places_that_change(self):
        place = self.put({"a.png": self.shade(1), "b.png": self.shade(2)})
        changes = (("a picture is drawn anew", lambda: (place / "a.png").write_bytes(self.shade(50, 8)), 2, 2),
                   ("one is new", lambda: (place / "c.png").write_bytes(self.shade(3)), 3, 3),
                   ("one is gone: its camo stays", lambda: (place / "b.png").unlink(), 2, 3),
                   ("one has another name", lambda: (place / "c.png").rename(place / "d.png"), 1, 3),
                   ("all are damaged: their camos stay", lambda: [path.write_bytes(b"damaged") for path in
                                                                 list(place.iterdir())], 0, 3))
        self.press(place)
        for what, change, added, there in changes:
            with self.subTest(what):
                change()
                report = self.press()
                self.assertEqual((report.tried, report.added, len(self.camos())), ([place], added, there))

    def test_a_place_that_is_gone_comes_back(self):
        place, away = self.put({"a.png": self.shade(1)}), self.folder / "away"
        self.press(place)
        place.rename(away)
        report = self.press()
        self.assertEqual((report.of(place), len(self.camos())), ("not there now", 1))
        away.rename(place)
        self.assertEqual(self.press().unchanged, [place])
        shutil.rmtree(place)
        place.write_bytes(b"a file where the folder was")
        self.assertEqual(self.press().of(place), "nothing found that can be used")

    def test_a_folder_in_another_and_one_place_twice(self):
        place = self.put({"sorted/a.png": self.shade(1), "sorted/b.png": self.shade(2)})
        report = self.press(place, place / "sorted", place / "sorted" / "a.png", place)
        self.assertEqual((len(self.camos()), len(report.tried)), (2, 3))
        self.press(self.folder)                        # and again from the folder around the pack
        self.assertEqual(len(self.camos()), 2)

    def test_the_games_own_folder_is_picked(self):
        """What the tool made itself is no source."""
        self.press(self.put({"a.png": self.shade(1)}))
        self.assertEqual(self.press(self.game).of(self.game), "nothing found that can be used")
        self.assertEqual(len(self.camos()), 1)


class OtherLibrariesTest(OnePressCase):
    """The game's folder was filled by an older or a newer version of this tool, or by hand."""
    OLD = "camo_0123456789ab"

    def setUp(self) -> None:
        super().setUp()
        self.pack = self.put({"a.png": self.shade(1)})
        self.press(self.pack)
        self.index = self.camos().folder / CamoLibrary.INDEX_NAME
        (self.camo_id,) = self.camos().ids()
        (self.camo_file,) = self.camos().files_of(self.camo_id)
        self.old_file = self.camos().folder / (self.OLD + CamoFile.ENDING)

    def add_another(self) -> None:
        report = self.sources()
        report.add([self.put({"b.png": self.shade(2)}, "second")])
        OnePress(self.game, lambda: None).run(report, self.lines.append)

    def test_a_list_with_fewer_or_more_columns(self):
        self.old_file.write_bytes(self.camo_file.read_bytes())
        for line in (self.OLD, f"{self.OLD}\t", f"{self.OLD}\tOld", f"{self.OLD}\tOld\tc\t4x4",
                     f"{self.OLD}\tNew\tc\t4x4\t0\tstill\tand\tmore\tto\tcome"):
            with self.subTest(line):
                self.index.write_text(f"# a heading of another version\n\n{line}\nnonsense\n../../etc\tx\n", "utf-8")
                self.assertEqual(self.camos().ids(), [self.OLD])
                self.assertEqual(len(self.camos().entries()), 1)
                self.add_another()
                self.assertIn(line, self.index.read_text("utf-8").splitlines())     # kept as it was
                self.assertEqual(len(self.camos()), 2)

    def test_a_list_that_is_gone_or_damaged(self):
        for data in (None, b"", b"\0" * 100, b"\xff\xfe\x00", os.urandom(300)):
            with self.subTest(data):
                self.index.unlink(missing_ok=True)
                if data is not None:
                    self.index.write_bytes(data)
                self.sources().add([self.pack])
                self.assertEqual(OnePress(self.game, lambda: None).run(self.sources()).added, 1)
                self.assertEqual(self.camos().ids(), [self.camo_id])

    def test_a_list_longer_than_four_megabytes_is_kept(self):
        """A full list of the game is far larger than that; a smaller limit here would write it over."""
        self.old_file.write_bytes(self.camo_file.read_bytes())
        long_line = f"{self.OLD}\tOld\tc\t4x4\t0\tstill\t" + "x" * 400
        self.index.write_text(self.index.read_text("utf-8") + "# " + "-" * (5 * 1024 * 1024) + "\n" + long_line + "\n",
                              "utf-8")
        self.assertEqual(len(self.camos()), 2)
        self.add_another()
        self.assertEqual(len(self.camos()), 3)

    def test_a_list_that_cannot_be_read_is_never_written_over(self):
        kept = self.index.read_bytes()

        def is_a_folder():
            self.index.unlink()
            self.index.mkdir()

        def is_too_large():
            self.index.write_bytes(kept)

        cases = {"is larger than any list": (is_too_large, mock.patch.object(CamoLibrary, "LARGEST_INDEX_BYTES", 8)),
                 "is a link or a folder": (is_a_folder, mock.patch.object(CamoLibrary, "LARGEST_INDEX_BYTES",
                                                                          CamoLibrary.LARGEST_INDEX_BYTES))}
        for why, (make, limit) in cases.items():
            with self.subTest(why), limit:
                make()
                self.lines.clear()
                sources = self.sources()
                sources.add([self.put({"b.png": self.shade(2)}, "second")])
                report = OnePress(self.game, lambda: None).run(sources, self.lines.append)
                self.assertEqual(report.added, 0)
                self.assertTrue(any(why in line and "left as it is" in line for line in self.lines), self.lines)
                self.assertEqual(len(list(self.camos().folder.glob("*" + CamoFile.ENDING))), 1)
                with self.assertRaisesRegex(Exception, "left as it is"):
                    self.camos().save_index()
                if self.index.is_file():
                    self.assertEqual(self.index.read_bytes(), kept)

    def test_a_full_list_takes_no_more_and_says_so(self):
        with mock.patch.object(CamoLibrary, "MOST_ENTRIES", 1):
            self.lines.clear()
            sources = self.sources()
            sources.add([self.put({"b.png": self.shade(2)}, "second")])
            OnePress(self.game, lambda: None).run(sources, self.lines.append)
            self.assertTrue(any("the list is full" in line for line in self.lines), self.lines)
            self.assertEqual(self.camos().ids(), [self.camo_id])

    def test_a_camo_of_a_version_to_come_is_left_alone(self):
        newer = bytearray(self.camo_file.read_bytes())
        struct.pack_into("<I", newer, 4, 99)
        self.old_file.write_bytes(newer)
        self.index.write_text(f"{self.index.read_text('utf-8')}{self.OLD}\tFrom later\tc\t4x4\t0\tstill\n", "utf-8")
        self.add_another()
        self.assertEqual(self.old_file.read_bytes(), newer)
        self.assertIn("From later", [entry.name for entry in self.camos().entries()])

    def test_listed_files_that_are_gone(self):
        self.camo_file.unlink()
        self.assertEqual(self.camos().ids(), [])
        self.sources().add([self.pack])
        self.assertEqual(self.press().added, 1)

    def test_a_list_of_places_from_another_version(self):
        file = self.sources()._file
        file.write_text('{"version": 9, "sources": [{"place": "/a", "done": 3, "kind": "disc"}, {"where": "/b"}, 7, '
                        '{"place": "/c"}]}', "utf-8")
        self.assertEqual([str(place) for place in self.sources().places()], [str(Path("/a")), str(Path("/c"))])


if __name__ == "__main__":
    unittest.main()
