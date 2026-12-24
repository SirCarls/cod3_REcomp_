"""The look into the pool (c3w/converters/pool/): what it says each place would give is what converting then adds, and
looking writes nothing into the game."""
import shutil
import unittest
import zipfile
from pathlib import Path
from unittest import mock

from arms_test_models import TestArms
from converter_test_files import TestPng
from model_test_files import TestSemodel
from test_camos_gloves import PageTest

from c3w.camos_gloves import Camos, Gloves, PoolText, Sources
from c3w.converters.models.material import Material
from c3w.converters.pool.found_thing import FoundThing
from c3w.converters.pool.pool_contents import PlaceContents
from c3w.converters.pool.pool_look import PoolLook
from c3w.converters.sources.source_list import SourceList


class PoolTest(PageTest):
    def add(self, *places) -> SourceList:
        sources = SourceList.in_game_folder(self.output)
        sources.add(places or [self.pack])
        return sources

    def look(self, _sources: SourceList = None, **options):
        self.pool = getattr(self, "pool", None) or PoolLook(self.output)
        return self.pool.run(say=self.log.info, **options)

    def game_data(self) -> dict:
        """Every file of the game's data folder, but for the pool's own list."""
        data = self.output / "data"
        return {path.relative_to(data).as_posix(): path.read_bytes() for path in data.rglob("*")
                if path.is_file() and path.name != "camo_and_glove_sources.json"}

    def names_of(self, contents, state: str = FoundThing.NEW) -> list:
        return sorted(thing.name for place in contents.places for thing in place.things if thing.state == state)


class LookTest(PoolTest):
    def test_says_what_converting_then_adds_and_writes_nothing_into_the_game(self) -> None:
        self.pictures("camo_gold", "camo_red", "camo_blue")
        self.model("viewhands_sas")
        sources = self.add()
        contents = self.look(sources)
        self.assertEqual({}, self.game_data())
        (place,) = contents.places
        self.assertEqual((PlaceContents.LOOKED, 3, 1),
                         (place.state, place.count(FoundThing.CAMO), place.count(FoundThing.ARMS)))
        for thing in place.things:
            if thing.kind == FoundThing.CAMO:
                self.assertTrue(thing.picture.is_file())
                self.assertEqual(4 * 4 * 4, thing.bytes_needed)
        self.assertGreater(contents.bytes_needed, 0)
        self.press()
        self.assertEqual(3, len(self.names(Camos)))
        self.assertEqual(1, len(self.names(Gloves)))

    def test_what_is_converted_is_said_so_and_not_read_again(self) -> None:
        self.pictures("camo_gold")
        self.press()
        contents = self.look(SourceList.in_game_folder(self.output))
        self.assertEqual([PlaceContents.CONVERTED], [place.state for place in contents.places])
        self.assertTrue(contents.is_all_looked_at)

    def test_one_that_the_game_has_from_elsewhere_is_marked(self) -> None:
        self.pictures("camo_gold")
        self.press()
        (self.pack / "camo_red.png").write_bytes(TestPng.of_pixels(4, 4, bytes((200, 0, 0, 255)) * 16))
        contents = self.look(self.add())
        self.assertEqual([1, 1], [contents.number_in(FoundThing.NEW), contents.number_in(FoundThing.IN_GAME)])

    def test_the_same_pack_twice_counts_once(self) -> None:
        self.pictures("camo_gold", "camo_red")
        twice = self.pack.with_name("My pack again")
        shutil.copytree(self.pack, twice)
        contents = self.look(self.add(self.pack, twice))
        self.assertEqual(2, contents.count(FoundThing.CAMO))
        self.assertEqual(2, contents.number_in(FoundThing.SAME))

    def test_a_pack_in_a_zip_is_looked_into_and_its_working_files_are_gone(self) -> None:
        self.pictures("camo_gold", "camo_red")
        zipped = self.pack.with_name("pack.zip")
        with zipfile.ZipFile(zipped, "w") as archive:
            for picture in self.pack.iterdir():
                archive.write(picture, picture.name)
        contents = self.look(self.add(zipped))
        self.assertEqual(2, contents.count(FoundThing.CAMO))
        self.assertEqual([], [path for path in (self.output / PoolLook.FOLDER / "work").rglob("*") if path.is_file()])
        self.assertEqual({}, self.game_data())

    def test_what_cant_be_read_is_told(self) -> None:
        self.pictures("camo_gold")
        (self.pack / "camo_broken.dds").write_bytes(b"DDS junk")
        broken = self.pack.with_name("broken.zip")
        broken.write_bytes(b"PK\x03\x04" + b"\0" * 40)
        contents = self.look(self.add(self.pack, broken))
        first, second = contents.places
        self.assertEqual(["My pack / camo_gold"], self.names_of(contents))
        self.assertEqual(1, first.number_in(FoundThing.UNREADABLE))
        self.assertTrue(second.problems, second)
        self.assertEqual(PlaceContents.LOOKED, second.state)

    def test_a_place_that_is_not_there(self) -> None:
        contents = self.look(self.add(self.pack.with_name("on a drive that is out")))
        self.assertEqual([PlaceContents.GONE], [place.state for place in contents.places])

    def test_a_stopped_look_leaves_the_place_to_be_looked_at(self) -> None:
        self.pictures("camo_gold", "camo_red")
        sources = self.add()
        asked = []
        contents = self.look(sources, should_stop=lambda: asked.append(1) or len(asked) > 2)
        self.assertEqual([PlaceContents.NOT_LOOKED], [place.state for place in contents.places])
        self.assertFalse(contents.is_all_looked_at)
        self.assertEqual(2, self.look(sources).count(FoundThing.CAMO))

    def test_a_changed_place_is_looked_at_again_and_a_removed_one_goes(self) -> None:
        self.pictures("camo_gold")
        sources = self.add()
        self.look(sources)
        (self.pack / "camo_red.png").write_bytes(TestPng.of_pixels(4, 4, bytes((200, 0, 0, 255)) * 16))
        self.assertEqual(2, self.look(sources).count(FoundThing.CAMO))
        self.pool.forget([self.pack])
        self.assertEqual([PlaceContents.NOT_LOOKED], [p.state for p in self.pool.contents().places])
        sources.remove([self.pack])
        self.assertEqual([], self.look(sources).places)

    def test_one_put_in_while_it_runs_is_looked_at_too(self) -> None:
        self.pictures("camo_gold")
        later = self.pack.with_name("Later pack")
        later.mkdir()
        (later / "camo_red.png").write_bytes(TestPng.of_pixels(4, 4, bytes((200, 0, 0, 255)) * 16))
        self.add()
        contents = self.look(progress=lambda _share: self.add(later))
        self.assertEqual(2, contents.count(FoundThing.CAMO))

    def test_each_place_can_be_shown_as_soon_as_it_is_done(self) -> None:
        self.pictures("camo_gold")
        second = self.pack.with_name("Second pack")
        second.mkdir()
        (second / "camo_red.png").write_bytes(TestPng.of_pixels(4, 4, bytes((200, 0, 0, 255)) * 16))
        self.add(self.pack, second)
        states: list = []
        self.pool = PoolLook(self.output)
        self.look(place_done=lambda: states.append([place.state for place in self.pool.contents().places]))
        self.assertEqual([[PlaceContents.LOOKED, PlaceContents.NOT_LOOKED], [PlaceContents.LOOKED] * 2], states)

    def test_a_skin_for_arms_in_a_later_place(self) -> None:
        skins, arms = self.pack, self.pack.with_name("Arms game")
        arms.mkdir()
        (arms / "viewhands_sas.semodel").write_bytes(TestSemodel.file(TestArms().model(
            materials=(Material("skin", {Material.COLOUR: "viewarm_sas_c.png"}),))))
        (arms / "viewarm_sas_c.png").write_bytes(TestPng.of_pixels(4, 4, bytes((1, 2, 3, 255)) * 16))
        (skins / "viewarm_sas_c.png").write_bytes(TestPng.of_pixels(4, 4, bytes((9, 99, 199, 255)) * 16))
        contents = self.look(self.add(skins, arms))
        self.assertEqual(1, contents.places[1].count(FoundThing.ARMS))
        self.assertEqual(1, contents.places[0].count(FoundThing.ARMS), contents.places[0])
        self.press(skins, arms)
        self.assertEqual(2, len(self.names(Gloves)))

    def test_clearing_takes_the_looks_folder_away(self) -> None:
        self.pictures("camo_gold")
        self.look(self.add())
        self.assertTrue((self.output / PoolLook.FOLDER).is_dir())
        reopened = PoolLook(self.output)
        self.assertTrue((self.output / PoolLook.FOLDER / PoolLook.CACHE_FILE).is_file())
        reopened.clear()
        self.assertFalse((self.output / PoolLook.FOLDER).exists())


class WordsAndButtonTest(PoolTest):
    def test_the_words_beside_a_place_and_under_the_pool(self) -> None:
        self.pictures("camo_gold", "camo_red")
        contents = self.look(self.add())
        self.assertEqual("2 camos to add", PoolText.place(contents.places[0]))
        self.assertEqual("new camo", PoolText.thing(contents.places[0].things[0]))
        self.assertEqual("To be added: 2 camos. Needs about 1 KB; 5 MB is free.",
                         PoolText.totals(contents, 5_000_000))

    def test_the_button_waits_for_the_look_and_for_room(self) -> None:
        self.pictures("camo_gold")
        self.add()
        sources = Sources(self.output)
        self.pool = PoolLook(self.output)
        self.assertEqual('Press "Look inside" first.', sources.why_no_job(self.pool.contents()))
        contents = self.look()
        self.assertEqual("", sources.why_no_job(contents))
        with mock.patch.object(Sources, "free_bytes", return_value=0):
            self.assertEqual("Make 1 KB of room on the output folder's drive first.", sources.why_no_job(contents))
        self.press()
        self.assertEqual("Nothing new is in there.", sources.why_no_job(self.look()))


if __name__ == "__main__":
    unittest.main()
