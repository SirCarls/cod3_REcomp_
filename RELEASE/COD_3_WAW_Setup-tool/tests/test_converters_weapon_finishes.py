"""Counter-Strike's weapon finishes as camos: from a made-up game folder to the camo files."""
import tempfile
import unittest
from pathlib import Path
from typing import Dict
from unittest import mock

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_file import Camo, CamoFile, CamoMap
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.errors import ConversionError
from c3w.converters.pictures import pixel_format
from c3w.converters.pictures.finish import Finish
from c3w.converters.pictures.picture import Picture
from c3w.converters.pictures.picture_colours import PictureColours
from c3w.converters.pictures.thumbnail import LevelPixels

from converter_test_files import TestPixels
from valve_test_files import TestKeyValues3, TestResource, TestVpk, TestVtex, TestVtf

FOUR = ((10, 20, 30), (200, 0, 0), (0, 200, 0), (0, 0, 200))


class MadeUpGame:
    """The rows and texts that both games have. Each finish: (name, title, style, more of its row)."""
    FINISHES = (("so_red", "Red", 1, ""), ("hy_wave", "Wave", 2, '"pattern" "wave" "pattern_scale" "2.5"'),
                ("am_doppler_1", "Doppler", 5, '"pattern" "wave"'), ("am_doppler_2", "Doppler", 5, '"pattern" "wave"'),
                ("aq_oiled", "Case Hardened", 8, '"pattern" "oiled"'), ("cu_dragon", "Dragon Lore", 7, ""),
                ("gs_print", "Printstream", 9, ""), ("aa_new", "New", 44, ""),
                ("hy_lost", "Lost", 2, '"pattern" "gone"'))
    COLOURS = " ".join(f'"color{number}" "{r} {g} {b}"' for number, (r, g, b) in enumerate(FOUR))

    @classmethod
    def items(cls, more_of_each) -> bytes:
        rows = "".join(f'"{number}" {{ "name" "{name}" "description_tag" "#PaintKit_{name}_Tag" "style" "{style}" '
                       f'{more} {more_of_each(name)} }}\n'
                       for number, (name, _title, style, more) in enumerate(cls.FINISHES, 2))
        return (f'"items_game" {{ "paint_kits" {{ "0" {{ "name" "default" "pattern_scale" "1.0" }} }}\n'
                f'"paint_kits" {{ {rows} }} }}').encode()

    @classmethod
    def names(cls) -> bytes:
        rows = "\n".join(f'"PaintKit_{name}_Tag" "{title}"' for name, title, _style, _more in cls.FINISHES)
        return f'"lang" {{ "Language" "English" "Tokens" {{ {rows} }} }}'.encode("utf-16")


class Csgo(MadeUpGame):
    PAINTS = "materials/models/weapons/customization/paints/"

    @classmethod
    def lay_out(cls, folder: Path) -> None:
        """The list and the names lie beside the archive."""
        pixels = TestVtf.file(4, 4, TestVtf.RGBA, [TestPixels.rgba(4, 4)])
        for path, data in (("scripts/items/items_game.txt", cls.items(lambda _name: cls.COLOURS)),
                           ("resource/csgo_english.txt", cls.names()),
                           ("pak01_dir.vpk", TestVpk.file({
                                cls.PAINTS + "hydrographic/wave.vtf": pixels,
                                cls.PAINTS + "anodized_multi/wave.vtf": pixels,
                                cls.PAINTS + "antiqued/oiled.vtf": pixels,
                                "materials/models/props/camo_net.vtf": pixels}))):
            (folder / path).parent.mkdir(parents=True, exist_ok=True)
            (folder / path).write_bytes(data)


class Cs2(MadeUpGame):
    PAINTS = "weapons/paints/"

    @classmethod
    def lay_out(cls, folder: Path) -> None:
        """All of it lies in the archive, and each finish has a material."""
        files: Dict[str, bytes] = {"scripts/items/items_game.txt": cls.items(
            lambda name: f'"composite_material_path" "{cls.PAINTS}{name}.vcompmat"'),
            "resource/csgo_english.txt": cls.names(), "materials/models/props/camo_net.vtex_c": b"not looked at",
            "paints/wave.vtex_c": TestVtex.file(4, 4, TestVtex.RGBA, [TestPixels.rgba(4, 4)], pack=True)}
        for name, _title, style, _more in cls.FINISHES:
            container = {"m_strSpecificContainerMaterial": f"vmats/{name}.vmat"}
            files[f"{cls.PAINTS}{name}.vcompmat_c"] = cls._packed(
                {"m_Points": [{"m_vecCompositeInputContainers": [container]}]})
            files[f"vmats/{name}.vmat_c"] = cls._packed({
                "m_shaderName": "csgo_customweapon.vfx",
                "m_floatParams": [{"m_name": "g_flPatternTexCoordScale", "m_flValue": 2.5},
                                  {"m_name": "g_flPaintRoughness", "m_flValue": 0.25}] if name == "hy_wave" else [],
                "m_vectorParams": [{"m_name": f"g_vColor{number}", "m_value": [share / 255 for share in colour] + [0.0]}
                                   for number, colour in enumerate(FOUR)],
                "m_textureParams": [{"m_name": "g_tPattern",
                                     "m_pValue": "paints/gone.vtex" if name == "hy_lost" else "paints/wave.vtex"}]})
        listed, part = TestVpk.with_part(files)
        (folder / "game" / "csgo").mkdir(parents=True)
        (folder / "game" / "csgo" / "pak01_dir.vpk").write_bytes(listed)
        (folder / "game" / "csgo" / "pak01_000.vpk").write_bytes(part)

    @staticmethod
    def _packed(value: dict) -> bytes:
        return TestResource.file({b"RERL": b"", b"DATA": TestKeyValues3.file(value)})


class WeaponFinishTest(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        switched_on = mock.patch.object(CamoConverter, "TAKES_WEAPON_FINISHES", True)
        switched_on.start()
        self.addCleanup(switched_on.stop)

    def converted(self, game: type, take: Take = Take.FITTING) -> tuple:
        source, target = self.folder / game.__name__, self.folder / f"out {game.__name__}"
        source.mkdir()
        game.lay_out(source)
        lines = []
        report = CamoConverter(CamoLibrary(target)).convert([source], take, say=lines.append)
        return {built.name: built.camo for built in report.stored}, "\n".join(lines), report

    def test_both_games_give_the_same_camos(self) -> None:
        for game, title in ((Csgo, "CS:GO"), (Cs2, "CS2")):
            with self.subTest(title):
                camos, log, report = self.converted(game)
                self.assertEqual(sorted(camos), [f"{title} / {name}" for name in (
                    "Case Hardened", "Doppler (am_doppler_1)", "Red", "Wave")], log)
                self.assertEqual(report.doubles, 1)             # both made-up Dopplers look the same
                wave, red = camos[f"{title} / Wave"], camos[f"{title} / Red"]
                self.assertEqual(wave.finish.colours, FOUR)
                self.assertEqual((wave.scale, wave.finish.metal), (2.5, 0.0))
                self.assertEqual(wave.finish.blur, 0.25 if game is Cs2 else 0.6)
                self.assertEqual(wave.colour_frames[0].levels, [TestPixels.rgba(4, 4)])      # the pattern, untouched
                self.assertEqual((red.finish, red.colour_frames[0].levels), (None, [bytes((*FOUR[0], 255))]))
                patina = camos[f"{title} / Case Hardened"]
                self.assertEqual((patina.finish.colours, patina.finish.metal), (None, 1.0))

    def test_what_is_left_out_is_told_with_its_reason(self) -> None:
        for game in (Csgo, Cs2):
            _camos, log, report = self.converted(game)
            self.assertIn("Dragon Lore, Printstream", log)
            for words in ("fit one gun", "style this tool doesn't know", "without its pattern"):
                self.assertIn(words, log)
            self.assertNotIn("camo_net", log)

    def test_one_that_is_damaged_costs_itself_alone(self) -> None:
        source = self.folder / "damaged"
        source.mkdir()
        Csgo.lay_out(source)
        archive = source / "pak01_dir.vpk"
        files = {Csgo.PAINTS + "hydrographic/wave.vtf": b"VTF\0 and then nothing",
                 Csgo.PAINTS + "antiqued/oiled.vtf": TestVtf.file(4, 4, TestVtf.RGBA, [TestPixels.rgba(4, 4)])}
        archive.write_bytes(TestVpk.file(files))
        report = CamoConverter(CamoLibrary(self.folder / "out")).convert([source], Take.FITTING)
        self.assertEqual(sorted(built.name for built in report.stored), ["CS:GO / Case Hardened", "CS:GO / Red"])
        self.assertEqual([name for name, _why in report.failed], ["CS:GO / Wave"])

    def test_a_damaged_list_gives_nothing_and_says_so(self) -> None:
        source = self.folder / "damaged"
        source.mkdir()
        Csgo.lay_out(source)
        (source / "scripts/items/items_game.txt").write_bytes(b'"items_game" { "paint_kits" {')
        lines = []
        report = CamoConverter(CamoLibrary(self.folder / "out")).convert([source], Take.FITTING, say=lines.append)
        self.assertFalse(report.stored)
        self.assertIn("items_game.txt", "\n".join(lines))


class FinishTest(unittest.TestCase):
    @staticmethod
    def pattern(finish: Finish, *pixels: tuple) -> Picture:
        picture = Picture(pixel_format.RGBA8, len(pixels), 1, [b"".join(bytes((*pixel, 255)) for pixel in pixels)])
        picture.finish = finish
        return picture

    def test_the_colours_lie_over_each_other(self) -> None:
        finish = Finish(FOUR)
        for pixel, seen in (((0, 0, 0), FOUR[0]), ((255, 0, 0), FOUR[1]), ((255, 255, 0), FOUR[2]),
                            ((255, 255, 255), FOUR[3]), ((0, 0, 255), FOUR[3]), ((51, 0, 0), (48, 16, 24))):
            self.assertEqual(finish.shown(pixel), seen)
        self.assertEqual(Finish().shown((1, 2, 3)), (1, 2, 3))

    def test_the_page_shows_the_finished_colours(self) -> None:
        picture = self.pattern(Finish(FOUR), (0, 0, 0), (255, 0, 0))
        pixels = LevelPixels(picture, 0)
        self.assertEqual((pixels.at(0, 0), pixels.at(1, 0)), FOUR[:2])
        self.assertAlmostEqual(PictureColours(picture).mean[0], 105 / 255)

    def test_a_file_of_version_5(self) -> None:
        for finish in (Finish(FOUR, 0.5, 0.25), Finish(None, 1.0, 0.5)):
            camo = Camo([CamoMap(CamoMap.COLOUR, self.pattern(finish, (0, 0, 0), (255, 0, 0)))], scale=2.0)
            data = CamoFile().write(camo)
            self.assertEqual(data[8:16], b"\5\0\0\0\x70\0\0\0")
            back = CamoFile().read(data)
            self.assertEqual((back.finish, back.scale), (finish, 2.0))
            self.assertEqual(CamoFile().write(back), data)
            self.assertTrue(CamoFile.would_be_the_same(camo, back))
        plain = Camo([CamoMap(CamoMap.COLOUR, self.pattern(None, (0, 0, 0)))])
        self.assertEqual(CamoFile().version_for(plain), 1)
        self.assertFalse(CamoFile.would_be_the_same(plain, camo))

    def test_a_finish_stands_alone(self) -> None:
        picture = self.pattern(Finish(FOUR), (0, 0, 0))
        with self.assertRaises(ConversionError):
            Camo([CamoMap(CamoMap.COLOUR, picture), CamoMap(CamoMap.SPECULAR, self.pattern(None, (0, 0, 0)))])


if __name__ == "__main__":
    unittest.main()
