"""A game that only a ripper opens, from the player's folder to the camos made. The ripper is a made-up one."""
from __future__ import annotations

import json
import os
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path
from unittest import mock

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.gloves.arms_file import ArmsFile
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.import_lock import ImportLock
from c3w.converters.models.material import Material
from c3w.converters.one_press import OnePress
from c3w.converters.rippers.ripper_folders import RipperFolders
from c3w.converters.rippers.ripper_program import RipperProgram
from c3w.converters.sources.source_list import SourceList
from arms_test_models import TestArms
from converter_test_files import TestDds, TestPixels, TestPng
from model_test_files import TestCast, TestXmodelExport


@unittest.skipIf(os.name == "nt", "a made-up program is a script here")
class LockedGameTest(unittest.TestCase):
    CAMOS = ("camo_gold", "camo_ice")
    RIPPER = """
        import sys
        from pathlib import Path
        words = sys.argv[1:]
        level = Path(words[-1]).stem
        if level == "broken":
            sys.exit("Failed to load zone")
        if "--list" in words:
            print("image,camo_gold_c\\nimage,wall_c" + ("\\nimage,camo_ice_c" if level == "mp_town" else ""))
        else:
            images = Path(words[words.index("--output-folder") + 1], "images")
            images.mkdir(parents=True)
            for name in ("camo_gold_c", "wall_c", "camo_ice_c")[:3 if level == "mp_town" else 2]:
                (images / (name + ".png")).write_bytes((Path(__file__).parent / (name + ".png")).read_bytes())
        """

    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.game, self.cod3 = self.folder / "Games" / "Black Ops 2", self.folder / "CoD3"
        for level in ("common_mp", "mp_town", "broken"):
            path = self.game / "zone" / "all" / f"{level}.ff"
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"TAff0100" + bytes(8) + b"PHEEBs71")
        (self.game / "t6mp.exe").write_bytes(b"MZ")
        self.rippers = self.folder / "rippers"
        self.said = []

    def put_ripper(self) -> None:
        program = self.rippers / "OpenAssetTools" / "Unlinker"
        program.parent.mkdir(parents=True)
        program.write_text(f"#!{sys.executable}\n" + textwrap.dedent(self.RIPPER), "utf-8")
        program.chmod(0o755)
        for shade, name in enumerate(("camo_gold_c", "wall_c", "camo_ice_c"), 1):
            pixels = bytes(place * shade % 251 for place in range(256))
            (program.parent / f"{name}.png").write_bytes(TestPng.of_pixels(8, 8, pixels))

    def convert(self, picked: Path):
        library = CamoLibrary.in_game_folder(self.cod3)
        converter = CamoConverter(library, get_ripper=RipperFolders([self.rippers]).folder_of)
        report = converter.convert([picked], Take.NAMED, say=self.said.append)
        left = {path.name for path in library.folder.parent.iterdir()} - {library.folder.name, ImportLock.FILE}
        self.assertEqual(left, set())                                                # the ripper's folder is gone
        return report

    def test_its_camos_arrive_and_a_level_that_does_not_open_costs_only_itself(self) -> None:
        self.put_ripper()
        report = self.convert(self.game)
        self.assertEqual(sorted(camo.name for camo in report.stored),
                         [f"Call of Duty: Black Ops II / {name}" for name in self.CAMOS])
        self.assertIn("OpenAssetTools", report.advice[0])
        self.assertTrue(any("broken" in line and "Failed to load zone" in line for line in self.said), self.said)

    def test_nothing_is_said_of_level_files_that_the_ripper_has_opened(self) -> None:
        self.put_ripper()
        get_ripper = RipperFolders([self.rippers]).folder_of
        for make in (CamoConverter(CamoLibrary.in_game_folder(self.cod3), get_ripper=get_ripper),
                     GloveConverter(ArmsLibrary.in_game_folder(self.cod3), get_ripper=get_ripper)):
            make.convert([self.game], Take.NAMED, say=self.said.append)
        self.assertEqual([line for line in self.said if ".ff" in line], [])

    def test_the_same_from_the_folder_around_it_and_the_second_time(self) -> None:
        self.put_ripper()
        first = self.convert(self.game.parent)
        again = self.convert(self.game.parent)
        self.assertEqual(len(first.stored), len(self.CAMOS))
        self.assertEqual(*([camo.camo_set.camo_id for camo in report.stored] for report in (first, again)))

    def test_a_ripper_that_failed_at_everything_is_tried_again_the_next_time(self) -> None:
        for level in ("common_mp", "mp_town"):
            (self.game / "zone" / "all" / f"{level}.ff").unlink()
        self.put_ripper()
        sources = SourceList.in_game_folder(self.cod3)
        sources.add([self.game])
        for _press in range(2):
            one_press = OnePress(self.cod3, get_ripper=RipperFolders([self.rippers]).folder_of)
            report = one_press.run(sources, say=self.said.append)
            self.assertEqual((report.added, report.unchanged, report.tried), (0, [], [self.game]))

    def test_without_the_ripper_the_player_is_told_and_it_is_tried_again_the_next_time(self) -> None:
        sources = SourceList.in_game_folder(self.cod3)
        sources.add([self.game])

        def press():
            one_press = OnePress(self.cod3, get_ripper=RipperFolders([self.rippers]).folder_of)
            return one_press.run(sources, say=self.said.append)
        self.assertEqual(press().added, 0)
        self.assertTrue(any("Export its camo pictures" in line for line in self.said), self.said)
        self.put_ripper()
        self.assertEqual(press().added, len(self.CAMOS))
        self.assertEqual(press().unchanged, [self.game])


@unittest.skipIf(os.name == "nt", "a made-up program is a script here")
class LockedGameArmsTest(unittest.TestCase):
    """OpenAssetTools gives a model without what it wears. Here the arms, their material and their pictures are each in
    another level file, and the arms are in two of them."""
    RIPPER = """
        import shutil, sys
        from pathlib import Path
        words, here = sys.argv[1:], Path(__file__).parent
        level = here / Path(words[-1]).stem
        if "--list" in words:
            for path in sorted(level.rglob("*.*")):
                kind, name = path.relative_to(level).with_suffix("").as_posix().split("/", 1)
                kinds = {"model_export": "xmodel", "materials": "material", "images": "image"}
                print(kinds[kind] + ", " + name.replace("_lod0", ""))
        else:
            with open(here / "started.txt", "a") as started:
                print(level.name, words[words.index("--include-assets") + 1], file=started)
            folder = {"xmodel": "model_export", "material": "materials", "image": "images"}[
                words[words.index("--include-assets") + 1]]
            shutil.copytree(level / folder, Path(words[words.index("--output-folder") + 1], folder))
        """
    MATERIAL = {"textures": [{"semantic": "colorMap", "image": "~-ghands_c"},
                             {"semantic": "normalMap", "image": "hands_n"},
                             {"semantic": "colorMap", "image": "dirt_on_top"}],
                "stateBitsEntry": [1, 1, -1, 0],
                "stateBits": [{"alphaTest": "disabled", "blendOpRgb": "disabled", "cullFace": "back"},
                              {"alphaTest": "ge128", "blendOpRgb": "disabled", "cullFace": "none"}]}

    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.game, self.cod3 = self.folder / "Black Ops 2", self.folder / "CoD3"
        self.programs = self.folder / "rippers" / "OpenAssetTools"
        self.programs.mkdir(parents=True)
        (self.programs / "Unlinker").write_text(f"#!{sys.executable}\n" + textwrap.dedent(self.RIPPER), "utf-8")
        (self.programs / "Unlinker").chmod(0o755)
        self.game.mkdir()
        (self.game / "t6mp.exe").write_bytes(b"MZ")
        arms = TestArms().model(materials=[Material("mc/hands", {Material.COLOUR: "../images/~-ghands_c.dds"})])
        for level in ("common_mp", "mp_town"):
            self.put(level, "model_export/viewhands_seal_lod0.xmodel_export", TestXmodelExport.file(arms))
            self.put(level, "model_export/tank_lod0.xmodel_export", b"never opened")
        self.put("common_mp", "materials/mc/hands.json", json.dumps(self.MATERIAL).encode())
        self.put("common_mp", "materials/wall.json", b"{}")
        self.put("mp_snow", "images/~-ghands_c.png", TestPng.of_pixels(16, 8, TestPixels.rgba(16, 8)))
        self.put("mp_snow", "images/hands_n.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.put("mp_snow", "images/wall.png", b"never opened")
        self.said = []

    def put(self, level: str, name: str, data: bytes) -> None:
        path = self.programs / level / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        (self.game / f"{level}.ff").write_bytes(b"TAff0100" + bytes(8) + b"PHEEBs71")

    def convert(self):
        library = ArmsLibrary.in_game_folder(self.cod3)
        converter = GloveConverter(library, get_ripper=RipperFolders([self.programs.parent]).folder_of)
        report = converter.convert([self.game], Take.NAMED, say=self.said.append)
        self.assertEqual([path for path in library.folder.parent.iterdir() if path.name.startswith("ripped")], [])
        return library, report

    def test_the_arms_arrive_dressed_and_no_level_is_opened_for_nothing(self) -> None:
        library, report = self.convert()
        self.assertEqual(len(report.stored), 1, self.said)
        arms = ArmsFile().read((library.folder / (report.stored[0] + ArmsFile.ENDING)).read_bytes())
        material = arms.surfaces[0].material
        self.assertEqual((material.look, material.both_sides), (Material.CUT_OUT, True))
        self.assertEqual(sorted(material.pictures), sorted((Material.COLOUR, Material.NORMAL)))
        self.assertEqual((self.programs / "started.txt").read_text().splitlines(),
                         ["common_mp xmodel", "common_mp material", "mp_snow image"])

    def test_a_damaged_material_costs_only_what_it_says(self) -> None:
        self.put("common_mp", "materials/mc/hands.json", b'{"textures": [')
        library, report = self.convert()
        self.assertEqual(len(report.stored), 1, self.said)
        arms = ArmsFile().read((library.folder / (report.stored[0] + ArmsFile.ENDING)).read_bytes())
        self.assertEqual(list(arms.surfaces[0].material.pictures), [Material.COLOUR])


if __name__ == "__main__":
    unittest.main()
