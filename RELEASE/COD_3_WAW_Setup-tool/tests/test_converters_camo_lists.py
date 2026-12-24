"""A game's own list of its guns' camos: what it says, what the search makes of it, and how it gets out of the game."""
from __future__ import annotations

import json
import os
import unittest

from c3w.converters.camos.camo_list import CamoList
from c3w.converters.camos.camo_set import CamoSetFinder
from c3w.converters.errors import ConversionError
from c3w.converters.sources.source_file import SourceFile
from test_converters_locked_games import LockedGameTest


class MadeUpList:
    """As OpenAssetTools writes one."""

    @staticmethod
    def of(*camos, bare=("neutral_pat", "neutral")) -> bytes:
        """camos: (pattern, plain colour) of each, None for one that isn't there."""
        def named(**names):
            return {key: name for key, name in names.items() if name is not None}
        rows = [{**named(patternCamoImage=pattern, solidCamoImage=plain), "patternScale": 1.0}
                for pattern, plain in camos]
        return json.dumps({"_type": "weaponCamo", **named(patternBaseImage=bare[0], solidBaseImage=bare[1]),
                           "camoSets": rows, "camoMaterials": []}).encode()


class CamoListTest(unittest.TestCase):
    def camo_list(self, *files: bytes) -> CamoList:
        together = CamoList()
        for data in files:
            together.add(data)
        return together

    def test_the_pattern_is_the_camo_and_its_plain_colour_is_none(self):
        camos = self.camo_list(MadeUpList.of(("Ice_Pat", "ice_alt")), MadeUpList.of(("sand_pat", "sand_alt")))
        self.assertEqual(camos.pictures, {"ice_pat", "sand_pat"})
        self.assertTrue(camos.has("ice_pat") and camos.has("SAND_pat") and not camos.has("ice_alt"))
        self.assertIn("plain colour", camos.why_not("Ice_Alt"))
        self.assertIsNone(camos.why_not("ice_pat"))
        self.assertIsNone(camos.why_not("wall"))

    def test_a_camo_of_one_colour_only_is_that_colour(self):
        camos = self.camo_list(MadeUpList.of((None, "gold"), ("neutral_pat", "silver"), ("neutral_pat", "neutral")))
        self.assertEqual(camos.pictures, {"gold", "silver"})
        self.assertIn("without a camo", camos.why_not("neutral"))

    def test_a_colour_that_is_a_camo_in_one_list_stays_one(self):
        camos = self.camo_list(MadeUpList.of(("ice_pat", "white")), MadeUpList.of((None, "white")))
        self.assertTrue(camos.has("white"))
        self.assertIsNone(camos.why_not("white"))

    def test_a_star_in_a_name_is_a_line_in_the_file(self):
        self.assertTrue(self.camo_list(MadeUpList.of(("ice*7", None))).has("ice_7"))

    def test_what_is_no_list_is_refused_with_the_reason(self):
        for data, why in ((b"", "no whole list"), (b"\xff\xfe", "no whole list"), (b'{"camoSets": [', "no whole list"),
                          (b"[" * 100_000, "no whole list"), (b"[]", "something else"),
                          (b'{"camoSets": 7}', "something else"), (b'{"name": "x"}', "something else")):
            with self.subTest(data=data[:12]), self.assertRaisesRegex(ConversionError, why):
                self.camo_list(data)

    def test_rows_with_other_things_in_them_are_passed_over(self):
        rows = [None, 3, [], {}, {"patternCamoImage": ["a"]}, {"solidCamoImage": "gold"}]
        data = {"patternBaseImage": 5, "camoSets": rows}
        self.assertEqual(self.camo_list(json.dumps(data).encode()).pictures, {"gold"})
        self.assertFalse(self.camo_list(b'{"camoSets": []}'))

    def test_only_what_lies_in_the_ripper_s_folder_for_them_is_one(self):
        self.assertTrue(CamoList.wants("camo/an94.json") and CamoList.wants("export/camo/an94.json"))
        self.assertFalse(any(map(CamoList.wants, ("camo.json", "camo/pack/x.json", "camo/x.dds"))))


class CamosOfAListTest(unittest.TestCase):
    PICTURES = ("camo_ice_pat", "camo_ice_alt", "camo_humvee", "neutral", "tiger_pat", "wall")

    def find(self, take_every_picture=False, **lists: bytes):
        files = [self.file(f"game/images/{name}.dds", b"") for name in self.PICTURES]
        files += [self.file(f"game/camo/{name}.json", data) for name, data in lists.items()]
        files.append(self.file("other/images/camo_ice_alt.dds", b""))
        finder = CamoSetFinder(take_every_picture)
        found = finder.find(files)
        return ({camo_set.identity: camo_set.doubt for camo_set in found}, finder.skipped)

    @staticmethod
    def file(path: str, data: bytes) -> SourceFile:
        return SourceFile(path, len(data), lambda: data)

    def test_the_list_says_what_is_a_camo_whatever_it_is_called(self):
        found, skipped = self.find(mp=MadeUpList.of(("camo_ice_pat", "camo_ice_alt"), ("tiger_pat", None)))
        self.assertEqual(sorted(found), ["game/images/camo_humvee", "game/images/camo_ice_pat", "game/images/tiger_pat",
                                         "other/images/camo_ice_alt"])
        self.assertEqual([name for name, doubt in found.items() if doubt], ["game/images/camo_humvee"])
        self.assertEqual(list(skipped), ["game/images/camo_ice_alt.dds", "game/images/neutral.dds"])

    def test_without_a_list_or_with_a_damaged_one_the_names_say_it(self):
        by_name = ["game/images/camo_humvee", "game/images/camo_ice_alt", "game/images/camo_ice_pat",
                   "other/images/camo_ice_alt"]
        self.assertEqual(sorted(self.find()[0]), by_name)
        found, skipped = self.find(mp=MadeUpList.of(("tiger_pat", None))[:-9])
        self.assertEqual(sorted(found), by_name)
        self.assertIn("no whole list", skipped["game/camo/mp.json"])

    def test_who_says_that_all_are_camos_gets_them_all(self):
        found, _skipped = self.find(True, mp=MadeUpList.of(("camo_ice_pat", "camo_ice_alt")))
        self.assertEqual(len(found), len(self.PICTURES) + 1)
        self.assertFalse(any(found.values()))


@unittest.skipIf(os.name == "nt", "a made-up program is a script here")
class ListedCamosOfALockedGameTest(LockedGameTest):
    """The same game once more, and now its ripper gives a list too. All that held without one holds with it."""
    LIST = MadeUpList.of(("camo_gold_c", None), ("camo_ice_c", None), ("wall_c", "camo_gold_plain")).decode()
    RIPPER = """
        import sys
        from pathlib import Path
        words = sys.argv[1:]
        level = Path(words[-1]).stem
        if level == "broken":
            sys.exit("Failed to load zone")
        pictures = ["camo_gold_c", "wall_c"] + (["camo_ice_c"] if level == "mp_town" else [])
        if "--list" in words:
            print("camo,camo_mp")
            for name in pictures:
                print("image," + name)
        else:
            kind = words[words.index("--include-assets") + 1]
            folder = Path(words[words.index("--output-folder") + 1], {"image": "images", "camo": "camo"}[kind])
            folder.mkdir(parents=True)
            if kind == "camo":
                (folder / "camo_mp.json").write_text('LIST')
            for name in pictures if kind == "image" else ():
                (folder / (name + ".png")).write_bytes((Path(__file__).parent / (name + ".png")).read_bytes())
        """.replace("LIST", LIST)
    CAMOS = ("camo_gold", "camo_ice", "wall")


del LockedGameTest             # it has run in its own file


if __name__ == "__main__":
    unittest.main()
