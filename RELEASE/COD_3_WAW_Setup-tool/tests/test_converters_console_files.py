"""Fast files of the Xbox 360's games: their models, and the pictures that are in them."""
from __future__ import annotations

import random
import tempfile
import unittest
from pathlib import Path
from typing import Dict, List

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.errors import ConversionError
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.models.fast_files.console_picture import ConsolePicture
from c3w.converters.models.fast_files.fast_file import FastFile
from c3w.converters.models.fast_files.model_reader import ZoneModelReader
from c3w.converters.models.fast_files.packed_numbers import PackedNumbers
from c3w.converters.models.fast_files.zone_format import ZoneFormat, ZoneFormats
from c3w.converters.models.fast_files.zone_pictures import ZonePictures
from c3w.converters.models.material import Material
from c3w.converters.models.model import Model

from arms_test_models import TestArms
from console_file_test_files import TestConsoleFile
from disc_image_test_files import MadeUpXboxDisc
from test_converters_fast_files import FastFileCase

CALL_OF_DUTY_4, WORLD_AT_WAR, MODERN_WARFARE_2 = GAMES = [
    ZoneFormats.of_game(game, ZoneFormat.XBOX_360) for game in ("Call of Duty 4", "World at War", "Modern Warfare 2")]


class ConsoleFileCase(FastFileCase):
    @staticmethod
    def console_file(form: ZoneFormat, *models: Model, in_parts=()) -> TestConsoleFile:
        file = TestConsoleFile(form, [bone.name for model in models for bone in model.skeleton.bones],
                               in_parts=in_parts)
        for model in models:
            file.add_something_else(99)
            file.add_model(model)
        return file


class ConsoleZoneTest(ConsoleFileCase):
    def test_the_head_names_the_game_and_the_console(self):
        for form in GAMES:
            data = self.console_file(form, self.made_up("rifle")).file()
            self.assertIs(FastFile.known_format(data), form)
            self.assertTrue(FastFile.may_be_opened(data[:FastFile.PEEK_BYTES]))
        self.assertEqual(WORLD_AT_WAR.full_name, "World at War for the Xbox 360")

    def test_models_come_back_as_they_were_written(self):
        for form in GAMES:
            for signed in (False, True):
                with self.subTest(form.game, signed=signed):
                    models = [self.made_up("rifle"), self.made_up("pistol", seed=7)]
                    models.append(Model("rifle_2", models[0].skeleton, models[0].meshes, models[0].materials))
                    found = self.read(self.console_file(form, *models).file(signed))
                    for model in models:
                        self.assert_same(found[model.name].read(), model)
                        self.assertEqual([material.pictures for material in found[model.name].materials], [
                            {use: f"images/{name}" for use, name in material.pictures.items()}
                            for material in model.materials])

    def test_a_direction_in_ten_bits(self):
        for direction, word in (((1, 0, 0), 511), ((0, -1, 0), (1024 - 511) << 10), ((0, 0, 1), 511 << 20)):
            self.assertEqual(PackedNumbers.direction_of_ten_bits(word), direction)
        self.assertEqual(PackedNumbers.direction_of_ten_bits(512), (-1.0, 0.0, 0.0))   # the lowest number of all

    def test_damage_never_does_more_than_say_so(self):
        chance = random.Random(3)
        for form in GAMES:
            zone = self.console_file(form, self.made_up("rifle"), in_parts=("rifle_0_c",)).zone()
            for _ in range(60):
                damaged = bytearray(zone)
                for _ in range(chance.randint(1, 8)):
                    damaged[chance.randrange(len(damaged))] = chance.choice((0, 1, 255, chance.randrange(256)))
                damaged = bytes(damaged[:chance.randint(1, len(damaged))] if chance.random() < 0.3 else damaged)
                try:
                    opened = FastFile.open(self.packed(form, damaged), form)
                    for place in opened.models():
                        ZoneModelReader(opened, place).read()
                    ZonePictures(opened).names()
                except ConversionError:
                    pass

    def packed(self, form: ZoneFormat, zone: bytes) -> bytes:
        """A file with this zone, whatever it is."""
        file = self.console_file(form)
        file.zone = lambda: zone
        return file.file()


class PicturesInZoneTest(ConsoleFileCase):
    NAMES = ["rifle_0_c", "rifle_0_n", "rifle_1_c", "rifle_1_n"]

    def pictures(self, form: ZoneFormat, change=None, **options) -> ZonePictures:
        file = self.console_file(form, self.made_up("rifle", surfaces=2), **options)
        zone = FastFile.open(file.file(), form)
        if change:
            zone = change(zone)
        self.file = file
        self.zone = zone
        return ZonePictures(zone)

    def test_every_picture_is_found_with_its_pixels(self):
        for form in GAMES:
            with self.subTest(form.game):
                pictures = self.pictures(form)
                self.assertEqual(sorted(pictures.names()), sorted(self.file.textures))
                self.assertEqual(pictures.note, "")
                for name, texture in self.file.textures.items():
                    found = pictures.named(name)
                    self.assertEqual(self.zone.data[found.pixels_at:found.pixels_at + found.pixel_bytes],
                                     texture.tiled())

    def test_a_picture_without_a_name_of_its_own_counts_too(self):
        """Its pixels are among the others', so that without it all behind it would be taken from the wrong place."""
        file = self.console_file(WORLD_AT_WAR, self.made_up("rifle", surfaces=2))
        file.add_picture_with_an_earlier_name()
        file.add_model(self.made_up("tank", surfaces=1))
        zone = FastFile.open(file.file(), WORLD_AT_WAR)
        pictures = ZonePictures(zone)
        self.assertEqual((pictures.note, "" in pictures.names()), ("", False))
        for name in ("rifle_0_c", "tank_0_c"):
            found = pictures.named(name)
            self.assertEqual(zone.data[found.pixels_at:found.pixels_at + found.pixel_bytes],
                             file.textures[name].tiled(), name)

    def test_late_pixels_need_all_pictures(self):
        """The block for them says how much there is. If a picture was missed, none of them is taken for another."""
        for size in (-4096, 4096):
            def change(zone):
                sizes = list(zone.block_sizes)
                sizes[TestConsoleFile.LATE_BLOCK] += size
                zone.block_sizes = tuple(sizes)
                return zone
            pictures = self.pictures(WORLD_AT_WAR, change)
            self.assertIn("can't be told apart", pictures.note)
            self.assertTrue(all(name.endswith("_n") for name in pictures.names()))


class ConsoleGameTest(ConsoleFileCase):
    """Whole folders of a console game."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder, self.game = Path(folder.name) / "disc", Path(folder.name) / "cod3"

    SKIN = Material("mc/skin", {Material.COLOUR: "~-gskin_c", Material.NORMAL: "skin_n"})

    def convert(self, form: ZoneFormat, others: Dict[str, bytes] = None, in_parts=()) -> List[str]:
        """Returns what the log says about the one pair of arms."""
        arms = TestArms().model("viewhands_marine", (self.SKIN,))
        file = self.console_file(form, arms, in_parts=in_parts)
        files = {"maps/mp_town.ff": file.file(), **(others or {})}
        if in_parts:
            files.setdefault("imagefile1.pak", bytes(file.pak))
        for path, data in files.items():
            if data is not None:
                (self.folder / path).parent.mkdir(parents=True, exist_ok=True)
                (self.folder / path).write_bytes(data)
        lines: List[str] = []
        self.report = GloveConverter(ArmsLibrary.in_game_folder(self.game)).convert([self.folder], say=lines.append)
        self.assertEqual((len(self.report.stored), self.report.failed), (1, []), lines)
        return [line for line in lines if "viewhands_marine" in line]

    def test_gloves_with_the_pictures_from_the_level(self):
        for form in GAMES:
            with self.subTest(form.game):
                line, *notes = self.convert(form)
                self.assertIn("2 pictures", line)
                self.assertIn("64x64", line)
                self.assertNotIn("128x128", line)
                self.assertEqual(notes, [])

    def test_the_larger_size_in_a_file_of_its_own(self):
        for folder in ("highmip", "highmip/h0", "highmip/2"):
            with self.subTest(folder=folder):
                line, *notes = self.convert(WORLD_AT_WAR, {
                    f"{folder}/~-gskin_c.hi": TestConsoleFile.larger_size("~-gskin_c")})
                self.assertIn("128x128", line)
                self.assertEqual(notes, [])

    def test_a_larger_size_that_is_cut_short(self):
        line, note = self.convert(WORLD_AT_WAR, {
            "highmip/~-gskin_c.hi": TestConsoleFile.larger_size("~-gskin_c")[:5000]})
        self.assertNotIn("128x128", line)
        self.assertIn("a smaller size of it is used (a picture that is cut short)", note)

    def test_pictures_in_parts(self):
        self.assertIn("128x128", self.convert(MODERN_WARFARE_2, in_parts=("~-gskin_c",))[0])

    def test_a_missing_file_with_the_parts(self):
        line, note, _without_it = self.convert(MODERN_WARFARE_2, {"imagefile1.pak": None}, in_parts=("~-gskin_c",))
        self.assertIn("1 picture", line)
        self.assertRegex(note, "imagefile1.pak.* is missing: pick the whole disc")

    CAMO = Material("mc/gun", {Material.COLOUR: "weapon_camo_digital"})
    UNIFORM = Material("mc/coat", {Material.COLOUR: "coat_c"})

    def levels(self, form: ZoneFormat, *materials: Material, **options) -> TestConsoleFile:
        return self.console_file(form, *(TestArms().model(f"gun_{number}", (material,))
                                         for number, material in enumerate(materials)), **options)

    def camos(self, files: Dict[str, bytes]) -> List[str]:
        for path, data in files.items():
            (self.folder / path).parent.mkdir(parents=True, exist_ok=True)
            (self.folder / path).write_bytes(data)
        lines: List[str] = []
        library = CamoLibrary.in_game_folder(self.game)
        self.report = CamoConverter(library).convert([self.folder], Take.FITTING, say=lines.append)
        self.names = [entry.name for entry in library.entries()]
        return lines

    def test_a_camo_that_is_in_every_level_is_taken_once(self):
        for form in (CALL_OF_DUTY_4, MODERN_WARFARE_2):
            with self.subTest(form.game):
                level = self.levels(form, self.CAMO, self.UNIFORM).file()
                lines = self.camos({"mp_town.ff": level, "mp_farm.ff": level})
                self.assertEqual((len(self.report.stored), self.report.failed), (1, []), lines)
                self.assertEqual(self.names, ["disc / weapon_camo_digital"])

    def test_a_camo_in_its_largest_size(self):
        self.camos({"mp_town.ff": self.levels(CALL_OF_DUTY_4, self.CAMO).file(),
                    "highmip/weapon_camo_digital.hi": TestConsoleFile.larger_size("weapon_camo_digital")})
        self.assertEqual(self.report.stored[0].camo.looks.width, 128)
        parts = self.levels(MODERN_WARFARE_2, self.CAMO, in_parts=("weapon_camo_digital",))
        self.camos({"mp_town.ff": parts.file(), "imagefile1.pak": bytes(parts.pak)})
        self.assertEqual(self.report.stored[0].camo.looks.width, 128)

    def test_a_game_without_camos_is_not_opened_for_them(self):
        lines = self.camos({"mp_town.ff": self.levels(WORLD_AT_WAR, self.CAMO).file()})
        self.assertEqual(self.report.found, 0, lines)

    def test_a_whole_disc(self):
        """The same out of a disc image."""
        parts = self.levels(MODERN_WARFARE_2, self.CAMO, in_parts=("weapon_camo_digital",))
        disc = MadeUpXboxDisc({"mp_town.ff": parts.file(), "imagefile1.pak": bytes(parts.pak)}).data
        self.camos({"game.iso": disc})
        self.assertEqual([built.camo.looks.width for built in self.report.stored], [128])

    def test_which_files_hold_larger_sizes(self):
        self.assertTrue(ConsolePicture.may_be_in("highmip/a.hi") and ConsolePicture.may_be_in("d/imagefile12.pak"))
        self.assertFalse(ConsolePicture.may_be_in("maps/other.pak"))


if __name__ == "__main__":
    unittest.main()
