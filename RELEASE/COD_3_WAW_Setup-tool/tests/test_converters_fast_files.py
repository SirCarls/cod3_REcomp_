"""Models straight from the games' fast files."""
import random
import struct
import tempfile
import unittest
import zlib
from pathlib import Path

from c3w.converters.byte_stream import ByteStream
from c3w.converters.errors import ConversionError
from c3w.converters.format_tables import FormatTables
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.arms_name import ArmsName
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.models.fast_files.fast_file import FastFile
from c3w.converters.models.fast_files.format_finder import FormatFinder
from c3w.converters.models.fast_files.memory_plan import MemoryPlan
from c3w.converters.models.fast_files.model_reader import ZoneModelReader
from c3w.converters.models.fast_files.packed_numbers import PackedNumbers
from c3w.converters.models.fast_files.shared_part_finder import SharedPartFinder
from c3w.converters.models.fast_files.signed_blocks import SignedBlocks
from c3w.converters.models.fast_files.zone import Zone
from c3w.converters.models.fast_files.zone_format import ZoneFormat, ZoneFormats
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Mesh, Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.model_finder import ModelFinder
from c3w.converters.sources.source_file import SourceFile
from c3w.converters.sources.source_index import SourceIndex

from arms_test_models import TestArms
from converter_test_files import TestIwi, TestPixels
from fast_file_test_files import TestFastFile
from first_games_test_files import TestFirstGames
from model_test_files import TestModels

CALL_OF_DUTY_4, WORLD_AT_WAR = map(ZoneFormats.of_game, ("Call of Duty 4", "World at War"))
MODERN_WARFARE_2, MODERN_WARFARE_3 = map(ZoneFormats.of_game, ("Modern Warfare 2", "Modern Warfare 3"))
BLACK_OPS = ZoneFormats.of_game("Black Ops")
GAMES = (CALL_OF_DUTY_4, WORLD_AT_WAR, MODERN_WARFARE_2, BLACK_OPS, MODERN_WARFARE_3)


class FastFileCase(unittest.TestCase):
    """What the tests below share."""

    @staticmethod
    def made_up(name: str, seed: int = 1, materials=None, **options) -> Model:
        """A model whose numbers a fast file can keep, with its materials' pictures named as the games name them."""
        model = TestModels.made_up(seed=seed, **options)
        for mesh in model.meshes:
            for number, corner in enumerate(mesh.vertices):
                across, down = corner.uv
                mesh.vertices[number] = Vertex(corner.position, (0.0, 0.0, 1.0), (round(across * 256) / 256, round(
                    down * 256) / 256), corner.weights)
        materials = materials or [Material(f"mc/{name}_{number}", {
            Material.COLOUR: f"{name}_{number}_c", Material.NORMAL: f"{name}_{number}_n"})
            for number in range(len(model.meshes))]
        return Model(name, model.skeleton, model.meshes, materials)

    @staticmethod
    def fast_file(form, *models: Model, words=None) -> TestFastFile:
        return TestFastFile(form, [bone.name for model in models for bone in model.skeleton.bones], words)

    @staticmethod
    def read(data: bytes):
        """Every model in a fast file's bytes, by its name."""
        form = FastFile.known_format(data)
        zone = Zone(FastFile(data, form).zone, form)
        models = [ZoneModelReader(zone, place) for place in zone.models()]
        SharedPartFinder.fill_in_all(zone, models)
        return {model.name: model for model in models}

    def assert_same(self, found: Model, expected: Model) -> None:
        self.assertEqual([(bone.name, bone.parent) for bone in found.skeleton.bones],
                         [(bone.name, bone.parent) for bone in expected.skeleton.bones])
        for one, other in zip(found.skeleton.bones, expected.skeleton.bones):
            self.assert_close(one.position + one.rotation.as_tuple(), other.position + other.rotation.as_tuple())
        self.assertEqual(len(found.meshes), len(expected.meshes))
        for one, other in zip(found.meshes, expected.meshes):
            self.assertEqual(len(one.triangles), len(other.triangles))
            for mine, theirs in zip(one.triangles, other.triangles):
                for a, b in zip(mine, theirs):
                    self.assert_same_corner(one.vertices[a], other.vertices[b])

    def assert_same_corner(self, one: Vertex, other: Vertex) -> None:
        self.assert_close(one.position + one.normal + one.uv, other.position + other.normal + other.uv)
        self.assertEqual({joint for joint, _share in one.weights}, {joint for joint, _share in other.weights})
        self.assert_close([share for _joint, share in sorted(one.weights)],
                          [share for _joint, share in sorted(other.weights)])

    def assert_close(self, numbers, others) -> None:
        for one, other in zip(numbers, others):
            self.assertAlmostEqual(one, other, places=4)


class ZoneTest(FastFileCase):
    def test_a_model_comes_back_as_it_was_written(self):
        for form in GAMES:
            for ties, in_one_list in ((1, False), (1, True), (2, False), (3, False), (4, True)):
                with self.subTest(form.game, ties=ties, in_one_list=in_one_list):
                    model = self.made_up("rifle", bone_count=7, ties=ties)
                    file = self.fast_file(form, model)
                    file.add_something_else(500)
                    file.add_model(model, in_one_list)
                    found = self.read(file.file())["rifle"]
                    self.assert_same(found.read(), model)
                    self.assertEqual([material.pictures for material in found.materials], [
                        {use: f"images/{name}" for use, name in material.pictures.items()}
                        for material in model.materials])
                    self.assertTrue(all(material.is_known for material in found.materials))

    def test_a_signed_file(self):
        """With enough in it that the packed zone needs a second block of check sums."""
        model, chance = self.made_up("rifle"), random.Random(5)
        for form in (MODERN_WARFARE_2, MODERN_WARFARE_3):
            for size in (1000, SignedBlocks.BLOCK_BYTES * (SignedBlocks.IN_A_GROUP + 10)):
                with self.subTest(form.game, size=size):
                    file = self.fast_file(form, model)
                    file.add_something_else(size, noise=chance)
                    file.add_model(model)
                    self.assert_same(self.read(file.file(signed=True))["rifle"].read(), model)

    def test_a_signed_file_without_its_signature_is_refused(self):
        whole = self.fast_file(MODERN_WARFARE_2, self.made_up("rifle")).file(signed=True)
        with self.assertRaisesRegex(ConversionError, "without its signature"):
            self.read(whole.replace(b"IWffs100", b"IWffs101"))

    def test_how_a_material_is_drawn(self):
        for form in GAMES:
            for look, both_sides in TestFastFile.LIT:
                with self.subTest(form.game, look=look, both_sides=both_sides):
                    model = self.made_up("netting", 1, [Material("mc/plain"), Material("mc/own", {}, look, both_sides)])
                    file = self.fast_file(form, model)
                    file.add_model(model)
                    found = self.read(file.file())["netting"].materials
                    self.assertEqual([(material.look, material.both_sides) for material in found],
                                     [(Material.SOLID, False), (look, both_sides)])

    def test_which_picture_is_for_what(self):
        """A close-up weave is a normal map too, but not the material's own, wherever it stands in the list."""
        weave = TestFastFile.WEAVE_CLOSE_UP
        for words in (TestFastFile.WORDS, TestFastFile.OTHER_WORDS):
            model = self.made_up("glove", 1, [
                Material("mc/a", {weave: "weave_n", Material.NORMAL: "a_n", Material.COLOUR: "a_c",
                                  Material.SPECULAR: "a_s"}),
                Material("mc/b", {Material.COLOUR: "b_c", weave: "weave_n"})])
            file = self.fast_file(BLACK_OPS, model, words=words)
            file.add_model(model)
            self.assertEqual([material.pictures for material in self.read(file.file())["glove"].materials], [
                {Material.NORMAL: "images/a_n", Material.COLOUR: "images/a_c", Material.SPECULAR: "images/a_s"},
                {Material.COLOUR: "images/b_c"}])

    def test_a_material_whose_only_picture_has_a_word_of_its_own(self):
        """Black Ops' watches: no "colorMap", but one picture of the kind that has colours."""
        model = self.made_up("watch", 1, [Material("mc/a", {Material.COLOUR: "sw4"}), Material("mc/b")])
        file = self.fast_file(BLACK_OPS, model, words={Material.COLOUR: TestFastFile.OF_A_WATCH})
        file.add_model(model)
        self.assertEqual(self.read(file.file())["watch"].materials[0].colour_picture, "images/sw4")

    def test_what_models_have_in_common_is_found(self):
        """The second one has the first one's joints and surfaces, the third one only its materials."""
        for form in GAMES:
            with self.subTest(form.game):
                first = self.made_up("viewmodel_first")
                second = Model("viewmodel_second", first.skeleton, first.meshes, first.materials)
                third = self.made_up("viewmodel_third", 2, [Material("mc/own", {Material.COLOUR: "own_c"}),
                                                            first.materials[1]])
                file = self.fast_file(form, first, third)
                file.add_model(first)
                file.add_something_else(3000)
                file.add_something_else(700, in_memory=True)
                file.add_model(second)
                file.add_model(third)
                found = self.read(file.file())
                for model in (first, second, third):
                    self.assertTrue(found[model.name].has_all_numbers)
                    self.assert_same(found[model.name].read(), model)
                    self.assertEqual([material.colour_picture for material in found[model.name].materials],
                                     [f"images/{material.colour_picture}" for material in model.materials])

    def test_a_whole_list_of_materials_in_common(self):
        first, second = self.made_up("first"), self.made_up("second", 2, self.made_up("first").materials)
        file = self.fast_file(BLACK_OPS, first, second)
        file.add_model(first)
        file.add_model(second, whole_material_list=True)
        self.assertEqual([material.name for material in self.read(file.file())["second"].materials],
                         ["mc/first_0", "mc/first_1"])

    def test_a_picture_that_two_materials_share(self):
        shared = {Material.COLOUR: "shared_c", Material.NORMAL: "shared_n"}
        first = self.made_up("first", 1, [Material("mc/a", shared), Material("mc/b", shared)])
        file = self.fast_file(WORLD_AT_WAR, first)
        file.add_model(first)
        self.assertEqual([material.colour_picture for material in self.read(file.file())["first"].materials],
                         ["images/shared_c"] * 2)

    def test_a_model_between_that_would_fit_too_is_not_taken(self):
        """Where the last model points is never behind it, and models lie in memory in the order of the file. Without
        that the ones in the middle, which have lists of the same sizes, would do as well as the first."""
        for form in GAMES:
            with self.subTest(form.game):
                first = self.made_up("first", 1)
                between = [self.made_up(f"between_{number}", number + 10) for number in range(6)]
                last = Model("last", first.skeleton, first.meshes, first.materials)
                file = self.fast_file(form, first)
                file.add_something_else(400_000)
                file.add_model(first)
                file.add_something_else(5000, in_memory=True)
                for model in between:
                    file.add_something_else(300_000)
                    file.add_model(model)
                file.add_model(last)
                file.add_something_else(400_000)
                found = self.read(file.file())
                self.assertEqual([material.name for material in found["last"].materials], ["mc/first_0", "mc/first_1"])
                self.assert_same(found["last"].read(), first)

    def test_a_glove_and_its_sleeve_with_the_same_pictures(self):
        """The sleeve only has the addresses of the glove's pictures. Where the next arms are made the same way, their
        addresses would fit the first arms as well: a model's own addresses come before a later model's."""
        def arms(name: str, seed: int) -> Model:
            pictures = {Material.COLOUR: f"{name}_c", Material.NORMAL: f"{name}_n"}
            return self.made_up(name, seed, [Material(f"mc/{name}_glove", pictures),
                                             Material(f"mc/{name}_sleeve", pictures)])

        for form in GAMES:
            with self.subTest(form.game):
                both = [arms("marine", 1), arms("sniper", 2)]
                file = self.fast_file(form, *both)
                for model in both:
                    file.add_something_else(400_000)
                    file.add_something_else(5000, in_memory=True)
                    file.add_model(model)
                file.add_something_else(400_000)
                found = self.read(file.file())
                for name in ("marine", "sniper"):
                    self.assertEqual([material.colour_picture for material in found[name].materials],
                                     [f"images/{name}_c"] * 2)

    def test_what_is_nowhere_in_the_file_stays_unknown(self):
        """The first of these models is cut out of the file, so nothing says what the second one points at."""
        first = self.made_up("first")
        second = Model("second", first.skeleton, first.meshes, first.materials)
        file = self.fast_file(WORLD_AT_WAR, first)
        file.add_model(first)
        file.add_model(second)
        whole = file.zone()
        broken = whole.replace(b"first\0", b"\1\2\3\4\5\0", 1)
        self.assertEqual(len(whole), len(broken))
        found = self.read(TestFiles.packed(WORLD_AT_WAR.version, broken))
        self.assertEqual(list(found), ["second"])
        self.assertFalse(found["second"].has_all_numbers)
        self.assertEqual([material.name for material in found["second"].materials], ["", ""])
        with self.assertRaisesRegex(ConversionError, "an earlier model's, and that one was not found"):
            found["second"].read()

    def test_a_damaged_file_never_does_more_than_say_so(self):
        first = self.made_up("first")
        file = self.fast_file(BLACK_OPS, first)
        file.add_model(first)
        file.add_model(Model("second", first.skeleton, first.meshes, first.materials))
        whole, chance = file.zone(), random.Random(3)
        for _ in range(400):
            data = bytearray(whole)
            for _ in range(chance.choice((1, 1, 3, 20))):
                data[chance.randrange(len(data))] = chance.choice((0, 1, 0x7F, 0xFF, chance.randrange(256)))
            data = bytes(data[:chance.choice((len(data), len(data), chance.randrange(len(data))))])
            try:
                for model in self.read(TestFiles.packed(BLACK_OPS.version, data)).values():
                    model.read()
            except ConversionError:
                pass


class TestFiles:
    @staticmethod
    def source(data: bytes, path: str = "zone/a.ff") -> SourceFile:
        return SourceFile(path, len(data), lambda: data)

    @staticmethod
    def packed(version: int, zone: bytes, magic: bytes = b"IWffu100") -> bytes:
        return magic + struct.pack("<I", version) + zlib.compress(zone, 1)


class FastFileTest(unittest.TestCase):
    def test_other_games_are_refused(self):
        with self.assertRaisesRegex(ConversionError, "another game or another console .version 147.*Export the models"):
            FormatFinder().open(TestFiles.source(TestFiles.packed(147, b"")))
        with self.assertRaisesRegex(ConversionError, "a game whose files this tool can't open"):
            FormatFinder().open(TestFiles.source(TestFiles.packed(1, b"", b"S2ffu100")))

    def test_a_cut_or_damaged_one_is_refused(self):
        whole = TestFiles.packed(387, bytes(range(256)) * 40)
        self.assertEqual(len(FastFile(whole, WORLD_AT_WAR).zone), 256 * 40)
        with self.assertRaisesRegex(ConversionError, "cut short"):
            FastFile(whole[:-20], WORLD_AT_WAR)
        with self.assertRaisesRegex(ConversionError, "damaged"):
            FastFile(whole[:20] + b"\xff\xff\xff\xff" + whole[24:], WORLD_AT_WAR)


class FormatFinderTest(FastFileCase):
    """Files with numbers in their heads that no list has: those of another edition, or of a patch to come."""
    UNKNOWN = 4242

    def file_of(self, form, *models: Model, version: int = UNKNOWN) -> SourceFile:
        file = self.fast_file(form, *models)
        for model in models:
            file.add_model(model)
        data = file.file()
        return TestFiles.source(data[:8] + struct.pack("<I", version) + data[12:])

    def test_an_unknown_number_is_read_by_the_layout_that_fits(self):
        for form in GAMES:
            with self.subTest(form.game):
                model, finder = self.made_up("viewmodel_arms"), FormatFinder()
                zone = finder.open(self.file_of(form, model))
                self.assertEqual((zone.format.game, zone.format.version), (form.game, self.UNKNOWN))
                (place,) = zone.models()
                self.assertEqual(ZoneModelReader(zone, place).name, "viewmodel_arms")
                self.assertEqual(len(finder.notes), 1)
                self.assertIn(f"doesn't know (4242). It is laid out like those of {form.game}", finder.notes[0])
                finder.open(self.file_of(form))          # one without models: its number is known by now
                self.assertEqual(len(finder.notes), 1)

    def test_a_known_number_needs_no_note(self):
        for form in GAMES:
            finder = FormatFinder()
            self.assertIs(finder.open(self.file_of(form, version=form.version)).format, form)
            self.assertEqual(finder.notes, [])

    def test_files_that_tell_nothing_are_tried_only_so_often(self):
        finder, reads = FormatFinder(), []
        data = self.file_of(WORLD_AT_WAR).read()
        for _ in range(FormatFinder.MOST_TRIED + 3):
            with self.assertRaisesRegex(ConversionError, "version 4242"):
                finder.open(SourceFile("a.ff", len(data), lambda: reads.append(1) or data,
                                       lambda count: data[:count]))
        self.assertEqual(len(reads), FormatFinder.MOST_TRIED)

    def test_the_number_is_compared_in_the_order_of_its_own_format(self):
        """So a console's files, whose numbers have the highest byte first, can have a row of their own."""
        row = dict(FormatTables.read("fast_files")["games"][0], byte_order="highest first")
        console = ZoneFormat.from_table(row)
        self.assertEqual((console.version_bytes, CALL_OF_DUTY_4.version_bytes), (b"\0\0\0\5", b"\5\0\0\0"))
        self.assertEqual(console.for_version(b"\0\0\1\0").version, 256)
        self.assertEqual(ByteStream(b"\0\1\0\2", "a test", 0, console.byte_order).take("2H"), (1, 2))
        self.assertEqual([ZoneFormat.from_table(dict(row, pointer_bytes=size)).pointer for size in (4, 8)], ["I", "Q"])


class PackedNumbersTest(unittest.TestCase):
    def test_the_place_on_the_picture_has_how_far_down_in_the_low_bits(self):
        self.assertEqual(PackedNumbers.place_on_picture(struct.unpack("<I", struct.pack("<2e", 0.75, 0.25))[0]),
                         (0.25, 0.75))

    def test_a_direction(self):
        for direction in ((1, 0, 0), (0, -1, 0), (0, 0, 1)):
            word = int.from_bytes(bytes(127 * part + 127 for part in direction) + b"\x3f", "little")
            for one, other in zip(PackedNumbers.direction(word), direction):
                self.assertAlmostEqual(one, other)


class MemoryPlanTest(unittest.TestCase):
    def test_things_start_on_round_addresses(self):
        plan = MemoryPlan()
        self.assertEqual([plan.place(3, 2), plan.place(4, 4), plan.place(1), plan.place(16, 16)], [0, 1, 2, 3])
        self.assertEqual(plan.addresses(10), [10, 16, 20, 32, 48])
        self.assertEqual(list(plan.starts_in_a_round()), list(range(0, 16, 2)))


class GameFolderTest(FastFileCase):
    """A made-up game folder with fast files and archives in it."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name) / "game"
        self.game = Path(folder.name) / "cod3"

    def put(self, path: str, form, *models: Model) -> None:
        file = self.fast_file(form, *models)
        for model in models:
            file.add_model(model)
        (self.folder / path).parent.mkdir(parents=True, exist_ok=True)
        (self.folder / path).write_bytes(file.file())

    def put_pictures(self, *names: str) -> None:
        picture = TestIwi.file(13, 1, 4, 4, [TestPixels.rgba(4, 4)])
        TestFirstGames.put(self.folder, [("main/iw_00.iwd", {f"images/{name}.iwi": picture for name in names})])

    @staticmethod
    def arms(name: str, *materials: Material) -> Model:
        return TestArms().model(name, materials)

    def find(self, **options):
        index = SourceIndex([self.folder], ModelFinder.wants)
        return {found.name: found for found in ModelFinder(**options).find(index)}

    def test_a_model_is_taken_once_from_a_file_that_has_all_of_it(self):
        """The first file only has the material's name, with a comma: another file has the material itself."""
        self.put("zone/english/a.ff", WORLD_AT_WAR, self.arms("viewmodel_arms", Material(",mc/skin")))
        self.put("zone/english/b.ff", WORLD_AT_WAR, self.arms("viewmodel_arms", Material("mc/skin", {
            Material.COLOUR: "~-gskin_c"}, Material.CUT_OUT, both_sides=True)))
        self.put("zone/english/c.ff", WORLD_AT_WAR, self.arms("viewmodel_arms", Material("mc/skin", {
            Material.COLOUR: "~-gskin_c"})))
        found = self.find()
        self.assertEqual([(one.place, one.game) for one in found.values()],
                         [("zone/english/b.ff/viewmodel_arms", "World at War")])
        skin = found["viewmodel_arms"].read().materials[0]
        self.assertEqual((skin.colour_picture, skin.look, skin.both_sides), ("images/~-gskin_c", "cut-out", True))

    def test_what_no_file_has_all_of_is_put_together(self):
        """One file has the arms without the picture, another one the material on another model."""
        self.put("a.ff", BLACK_OPS, self.arms("viewmodel_arms", Material(",mc/skin")))
        self.put("b.ff", BLACK_OPS, self.arms("viewmodel_other_arms", Material("mc/skin", {Material.COLOUR: "skin_c"})))
        found = self.find()
        self.assertEqual(list(found), ["viewmodel_other_arms", "viewmodel_arms"])
        self.assertEqual(found["viewmodel_arms"].read().materials[0].colour_picture, "images/skin_c")

    def test_only_what_is_wanted_is_found(self):
        self.put("a.ff", BLACK_OPS, self.arms("viewmodel_arms", Material("mc/a", {Material.COLOUR: "a_c"})),
                 self.arms("defaultvehicle", Material("mc/b", {Material.COLOUR: "b_c"})))
        self.assertEqual(list(self.find(wants_of_game=lambda name: "arms" in name)), ["viewmodel_arms"])

    def test_a_file_that_cant_be_opened_is_told(self):
        self.put("a.ff", BLACK_OPS, self.arms("viewmodel_arms", Material("mc/a", {Material.COLOUR: "a_c"})))
        for name in ("b.ff", "c.ff"):
            (self.folder / name).write_bytes(TestFiles.packed(5, b""))
        finder = ModelFinder()
        self.assertEqual(len(list(finder.find(SourceIndex([self.folder], ModelFinder.wants)))), 1)
        self.assertEqual([what for what, _why in finder.refused], ["b.ff and 1 more"])

    def test_arms_with_any_name_in_a_mod_are_put_before_the_player(self):
        """Not in a known game's own folder: there the names can be relied on."""
        skin = Material("mc/skin", {Material.COLOUR: "skin_c"})
        soldier = TestArms().model("soldier")
        soldier.meshes[0].vertices[:] = [Vertex(corner.position, corner.normal, corner.uv, [(0, 1.0)])
                                         for corner in soldier.meshes[0].vertices]
        soldier.materials[:] = [skin]
        self.put("mod/zone/a.ff", BLACK_OPS, self.arms("iron_man", skin), soldier)
        self.put_pictures("skin_c")
        library = ArmsLibrary.in_game_folder(self.game)
        report = GloveConverter(library).convert([self.folder])
        self.assertEqual((report.stored, report.no_arms, list(report.unsure_from.values())), ([], 1, [1]))
        (self.folder / "mod" / "BlackOps.exe").write_bytes(b"")
        report = GloveConverter(library).convert([self.folder])
        self.assertEqual((report.found, report.unsure_from), (0, {}))

    def test_gloves_from_a_whole_game(self):
        """The Cubans' two kits have the same arms; one is enough."""
        skin = Material("mc/skin", {Material.COLOUR: "~-gviewarm_cuba_c"})
        self.put("zone/a.ff", BLACK_OPS, self.arms("viewmodel_cub_rebels_camo_arms", skin),
                 self.arms("viewmodel_cub_rebels_flak_arms", skin), self.arms("rifle_with_hands", skin))
        (self.folder / "BlackOps.exe").write_bytes(b"")
        self.put_pictures("~-gviewarm_cuba_c")
        library = ArmsLibrary.in_game_folder(self.game)
        report = GloveConverter(library).convert([self.folder])
        self.assertEqual((len(report.stored), report.doubles, report.failed), (1, 1, []))
        self.assertIn("1 pair of arms made from 2 models, 1 the same as another, 0 not usable", report.summary())
        (entry,) = library.entries()
        self.assertRegex(entry.asset_id, "viewmodel_cub_rebels_camo_arms_[0-9a-f]{8}")
        self.assertEqual(entry.name, "cub rebels camo, Black Ops")
        self.assertRegex(entry.about, "^[0-9]+ triangles, 1 picture$")


class MaterialTest(unittest.TestCase):
    def test_what_two_files_know_of_one_material(self):
        nothing, only_a_name = Material(""), Material("mc/a", {Material.COLOUR: ""})
        half = Material("mc/a", {Material.COLOUR: "a_c", Material.NORMAL: ""}, Material.CUT_OUT)
        whole = Material("mc/a", {Material.COLOUR: "a_c", Material.NORMAL: "a_n"}, Material.CUT_OUT)
        other = Material("mc/b", {Material.COLOUR: "b_c"})
        self.assertEqual([one.is_known for one in (nothing, only_a_name, half, whole)], [False, False, False, True])
        self.assertIs(nothing.with_what_is_known_of(other), other)
        self.assertIs(only_a_name.with_what_is_known_of(half), half)
        self.assertIs(half.with_what_is_known_of(other), half)
        self.assertIs(whole.with_what_is_known_of(half), whole)
        for one, another in ((half, whole), (half, Material("mc/a", {Material.NORMAL: "a_n"}))):
            together = one.with_what_is_known_of(another)
            self.assertEqual((together.pictures, together.look), (whole.pictures, Material.CUT_OUT))


class ArmsNameTest(unittest.TestCase):
    def test_names_a_player_can_read(self):
        for model, game, shown in (("viewmodel_usa_marine_arms", "World at War", "usa marine, World at War"),
                                   ("viewhands_usmc", "", "usmc"), ("viewmodel_hands", "World at War",
                                                                    "hands, World at War"),
                                   ("viewmodel_base_viewhands", "Black Ops", "base, Black Ops"),
                                   ("viewmodel_arms", "", "arms"), ("My Gloves", "", "My Gloves"), ("__", "", "arms")):
            self.assertEqual(ArmsName(model, game).shown, shown)


if __name__ == "__main__":
    unittest.main()
