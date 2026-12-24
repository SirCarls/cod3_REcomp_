"""Models straight from the files of Call of Duty, United Offensive and Call of Duty 2."""
import math
import random
import tempfile
import unittest
from pathlib import Path

from c3w.converters.byte_stream import ByteStream
from c3w.converters.errors import ConversionError
from c3w.converters.gloves.arm_joints import ArmJoints
from c3w.converters.gloves.arms_file import ArmsFile
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.models.first_games.animation_file import AnimationFile
from c3w.converters.models.first_games.bones_file import BonesFile
from c3w.converters.models.first_games.material_file import MaterialFile
from c3w.converters.models.first_games.model_file import ModelFile
from c3w.converters.models.first_games.surfaces_file import SurfacesFile
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.model_finder import ModelFinder
from c3w.converters.models.rotation import Rotation
from c3w.converters.sources.source_index import SourceIndex

from arms_test_models import TestArms
from converter_test_files import TestPixels, TestPng
from first_games_test_files import TestFirstGames
from model_test_files import TestModels, TestSemodel

FIRST, SECOND = TestFirstGames.FIRST, TestFirstGames.SECOND


class ByteStreamTest(unittest.TestCase):
    def test_reads_in_order_and_never_past_the_end(self):
        stream = ByteStream(b"\1\2\0hand\0\xff", "a test file")
        self.assertEqual((stream.number("B"), stream.take("H"), stream.text(), stream.left), (1, (2,), "hand", 1))
        with self.assertRaisesRegex(ConversionError, "cut off in a test file"):
            stream.number("H")
        with self.assertRaisesRegex(ConversionError, "without an end"):
            stream.text()
        with self.assertRaises(ConversionError):
            stream.skip(2)
        stream.skip(1)
        self.assertEqual(stream.left, 0)


class FirstGamesFolder(unittest.TestCase):
    """A folder with made-up games in it."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name) / "games"
        self.folder.mkdir()

    def put(self, path: str, *files) -> None:
        together = {}
        for more in files:
            together.update(more)
        TestFirstGames.put(self.folder, [(path, together)])

    def find(self):
        return list(ModelFinder().find(SourceIndex([self.folder], ModelFinder.wants)))

    def read_only_model(self) -> Model:
        found = self.find()
        self.assertEqual(len(found), 1, [model.file.path for model in found])
        return found[0].read()

    def assert_same_shape(self, got: Model, expected: Model, delta: float) -> None:
        self.assertEqual(got.describe(), expected.describe())
        for mesh, original in zip(got.meshes, expected.meshes):
            self.assertEqual(sorted(sorted(triangle) for triangle in mesh.triangles),
                             sorted(sorted(triangle) for triangle in original.triangles))
            for vertex, wanted in zip(mesh.vertices, original.vertices):
                self.assertLess(math.dist(vertex.position, wanted.position), delta)
                self.assertLess(math.dist(vertex.normal, wanted.normal), 0.001)
                shares, wanted_shares = dict(vertex.weights), dict(wanted.weights)
                self.assertEqual(sorted(shares), sorted(wanted_shares))
                for bone, share in shares.items():
                    self.assertAlmostEqual(share, wanted_shares[bone], delta=0.01)


class PlainModelTest(FirstGamesFolder):
    """Models whose bones file says where the joints are: everything but arms and guns."""

    # The joints reach 40 inches out, one from another, and a turn is kept to 1/32768.
    PLACE_TO_SPARE = 0.05

    @staticmethod
    def made_up(ties: int = 3, surfaces: int = 2) -> Model:
        model = TestModels.made_up(bone_count=6, corner_count=40, ties=ties, surfaces=surfaces)
        root = model.skeleton.bones[0]
        root.position = (0.0, 0.0, 0.0)                       # the format keeps nothing for the root
        root.rotation = Rotation.none()
        for mesh in model.meshes:
            for vertex in mesh.vertices:
                length = math.sqrt(sum(number * number for number in vertex.normal))
                vertex.normal = tuple(number / length for number in vertex.normal)
        return model

    def test_reads_back_what_was_written(self):
        for version in (FIRST, SECOND):
            for ties in (1, 3):
                model = self.made_up(ties)
                self.put("main/pak0.pk3", TestFirstGames.files(model, version))
                self.assert_same_shape(self.read_only_model(), model, self.PLACE_TO_SPARE)

    def test_a_surface_that_one_joint_moves(self):
        for version in (FIRST, SECOND):
            model = self.made_up(ties=1, surfaces=1)
            for vertex in model.meshes[0].vertices:
                vertex.weights = [(4, 1.0)]
            self.put("main/pak0.pk3", TestFirstGames.files(model, version))
            self.assert_same_shape(self.read_only_model(), model, self.PLACE_TO_SPARE)

    def test_every_triangle_keeps_its_front(self):
        """Strips turn every other triangle round; the reader has to turn it back."""
        def turned(triangle):
            start = triangle.index(min(triangle))
            return tuple(triangle[start:] + triangle[:start])
        for version in (FIRST, SECOND):
            model = self.made_up()
            surfaces = SurfacesFile(TestFirstGames.surfaces_file(model, version)).surfaces
            for surface, mesh in zip(surfaces, model.meshes):
                self.assertEqual(sorted(map(turned, surface.triangles)), sorted(map(turned, mesh.triangles)))

    def test_the_pictures_of_the_materials(self):
        model = self.made_up(surfaces=1)
        model.materials = [Material("cloth.tga", {Material.COLOUR: "cloth_c", Material.NORMAL: "cloth_n"})]
        self.put("main/pak0.pk3", TestFirstGames.files(model, FIRST))
        self.assertEqual(self.read_only_model().materials[0].pictures, {Material.COLOUR: "skins/cloth.tga"})
        self.put("main/pak0.pk3", TestFirstGames.files(model, SECOND))
        self.assertEqual(self.read_only_model().materials[0].pictures,
                         {Material.COLOUR: "images/cloth_c", Material.NORMAL: "images/cloth_n"})


class WhichFileTest(FirstGamesFolder):
    """Which of several files of one name a model is put together from."""

    def model(self, corners: int) -> Model:
        model = PlainModelTest.made_up(ties=1, surfaces=1)
        mesh = model.meshes[0]
        mesh.vertices, mesh.triangles = mesh.vertices[:corners], [(0, 1, 2)]
        return model

    def test_a_later_archive_replaces_the_files_of_an_earlier_one(self):
        old, new = (TestFirstGames.files(self.model(corners), SECOND) for corners in (10, 20))
        self.put("main/iw_01.iwd", old)
        self.put("main/iw_05.iwd", {path: data for path, data in new.items() if path.startswith("xmodelsurfs")})
        self.assertEqual(self.read_only_model().vertex_count, 20)
        self.put("main/iw_09.iwd", old)
        self.assertEqual(self.read_only_model().vertex_count, 10)

    def test_two_games_in_one_folder_are_kept_apart(self):
        self.put("Call of Duty/Main/pak0.pk3", TestFirstGames.files(self.model(10), FIRST))
        self.put("Call of Duty 2/main/iw_00.iwd", TestFirstGames.files(self.model(20), SECOND))
        self.assertEqual(sorted(found.read().vertex_count for found in self.find()), [10, 20])

    def test_a_missing_part_is_named(self):
        files = TestFirstGames.files(self.model(10), FIRST)
        del files["xmodelparts/made_up_parts"]
        self.put("main/pak0.pk3", files)
        with self.assertRaisesRegex(ConversionError, "xmodelparts/made_up_parts isn't in the folder"):
            self.read_only_model()

    def test_an_exported_model_in_a_folder_of_that_name_is_no_game_file(self):
        (self.folder / "xmodel").mkdir()
        (self.folder / "xmodel" / "crate.semodel").write_bytes(TestSemodel.file(self.model(10)))
        (self.folder / "xmodel" / "crate.fbx").write_bytes(b"not read")
        self.assertEqual([found.name for found in self.find()], ["crate"])
        self.read_only_model()

    def test_newer_files_are_refused_in_plain_words(self):
        files = TestFirstGames.files(self.model(10), SECOND)
        files["xmodel/made_up"] = b"\x19\0" + files["xmodel/made_up"][2:]
        self.put("main/iw_00.iwd", files)
        with self.assertRaisesRegex(ConversionError, "version 25 .Call of Duty 4's"):
            self.read_only_model()


class FirstPersonArmsTest(FirstGamesFolder):
    """Arms: their bones files have every joint at 0, 0, 0."""

    PLACE_TO_SPARE = 0.02         # inches

    @staticmethod
    def arms(version: int, held_together: bool = True) -> Model:
        """held_together: with corners that a joint and the one above it move together, as skin has them."""
        arms = TestArms("first games" if version == FIRST else "knuckle")
        model = arms.model(name="viewmodel_hands_test")
        model.skeleton.bones[0].rotation = Rotation.none()
        mesh = model.meshes[0]
        wrists = {number for number, bone in enumerate(model.skeleton.bones) if bone.name.endswith(" hand")
                  or bone.name.startswith("j_wrist")}
        for number, bone in enumerate(model.skeleton.bones):
            # A sleeve and a hand are separate pieces: no corner is moved by the forearm and the wrist together.
            if held_together and bone.parent > 1 and number not in wrists:
                first = len(mesh.vertices)
                for step in range(3):
                    place = tuple(value + 0.1 * step * (axis + 1) for axis, value in enumerate(bone.position))
                    mesh.vertices.append(Vertex(place, (0.0, 0.0, 1.0), (0.5, 0.5),
                                                [(bone.parent, 0.75), (number, 0.25)]))
                mesh.triangles.append((first, first + 1, first + 2))
        return model

    def distances(self, model: Model):
        """Every joint's distance to the one above it."""
        joints, bones = ArmJoints(model.skeleton), model.skeleton.bones
        return {joint: math.dist(bone.position, bones[bone.parent].position)
                for bone, joint in zip(bones, joints.of_every_bone())
                if joint is not None and joints.places[joint] is bone.position}

    def assert_arms_are_right(self, version: int, model: Model) -> None:
        expected = self.distances(self.arms(version))
        for joint, distance in self.distances(model).items():
            self.assertAlmostEqual(distance, expected[joint], delta=self.PLACE_TO_SPARE, msg=joint)

    def test_the_animations_say_where_the_joints_are(self):
        for version in (FIRST, SECOND):
            for held_together in (True, False):
                model = self.arms(version, held_together)
                self.put("main/pak0.pk3", TestFirstGames.files(model, version, places=False),
                         {"xanim/viewmodel_rifle_idle": TestFirstGames.animation_for(model)})
                read = self.read_only_model()
                self.assert_arms_are_right(version, read)
                self.assert_same_shape(read, model, self.PLACE_TO_SPARE)

    def test_shared_corners_are_believed_over_an_animation_made_for_other_hands(self):
        for version in (FIRST, SECOND):
            model = self.arms(version)
            places = {bone.name: place for bone, (place, _) in
                      zip(model.skeleton.bones, TestModels.places_in_parents(model.skeleton))}
            for name in places:
                if "index" in name or "finger1" in name:
                    places[name] = tuple(1.4 * number for number in places[name])
            self.put("main/pak0.pk3", TestFirstGames.files(model, version, places=False),
                     {"xanim/viewmodel_rifle_idle": TestFirstGames.animation_file(places)})
            self.assert_arms_are_right(version, self.read_only_model())

    def test_one_odd_animation_is_outvoted(self):
        model = self.arms(SECOND, held_together=False)
        odd = {bone.name: (50.0, 50.0, 50.0) for bone in model.skeleton.bones}
        usual = TestFirstGames.animation_for(model)
        self.put("main/iw_00.iwd", TestFirstGames.files(model, SECOND, places=False),
                 {"xanim/viewmodel_a_idle": TestFirstGames.animation_file(odd), "xanim/viewmodel_b_idle": usual,
                  "xanim/viewmodel_c_idle": usual, "xanim/viewmodel_d_idle": b"damaged",
                  "xanim/viewmodel_e_fire": TestFirstGames.animation_file(odd),
                  "xanim/viewmodel_f_fire": TestFirstGames.animation_file(odd)})
        self.assert_arms_are_right(SECOND, self.read_only_model())

    def test_without_animations_the_player_is_told_what_to_pick(self):
        self.put("main/iw_00.iwd", TestFirstGames.files(self.arms(SECOND), SECOND, places=False))
        with self.assertRaisesRegex(ConversionError, "pick the whole game folder"):
            self.read_only_model()

    def test_gloves_from_a_whole_game_folder(self):
        """The arms, their picture and the animation each in another archive."""
        picture = TestPng.of_pixels(32, 16, TestPixels.rgba(32, 16))
        other = TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8))
        for version, folder, ending in ((FIRST, "skins", "pk3"), (SECOND, "images", "iwd")):
            model = self.arms(version)
            model.materials = [Material("cloth@sleeve.tga" if version == FIRST else "mtl_sleeve",
                                        {Material.COLOUR: "sleeve_c"})]
            name = "cloth@sleeve" if version == FIRST else "sleeve_c"
            self.put(f"game{version}/main/a.{ending}", TestFirstGames.files(model, version, places=False))
            self.put(f"game{version}/main/b.{ending}", {f"{folder}/{name}.png": picture, f"gfx/{name}.png": other,
                                                        "xanim/viewmodel_x_idle": TestFirstGames.animation_for(model)})
            game = self.folder.parent / f"cod3 for {version}"
            said = []
            report = GloveConverter(ArmsLibrary.in_game_folder(game)).convert([self.folder / f"game{version}"],
                                                                              say=said.append)
            self.assertEqual(len(report.stored), 1, said)
            folder_of_arms = game / "data" / "cod3" / "arms"
            arms = ArmsFile().read((folder_of_arms / f"{report.stored[0]}.c3arms").read_bytes())
            self.assertEqual(arms.triangle_count, model.triangle_count)
            self.assertTrue(any("32x16" in line for line in said), said)
            self.assertEqual(len(list((folder_of_arms / report.stored[0]).glob("*.c3camo"))), 1)


class AnimationFileTest(unittest.TestCase):
    PLACES = {f"joint_{number}": (float(number), 2.0, -3.5) for number in range(1, 20)}

    def test_every_way_of_keeping_keys(self):
        for frames in (1, 2, 3, 9, 256, 257, 700):
            read = AnimationFile(TestFirstGames.animation_file(self.PLACES, frames)).places
            self.assertEqual(read, self.PLACES, frames)

    def test_animations_of_whole_characters_are_refused(self):
        with self.assertRaisesRegex(ConversionError, "not a first-person animation"):
            AnimationFile(TestFirstGames.animation_file(self.PLACES, flags=2))


class DamagedFileTest(unittest.TestCase):
    def test_a_damaged_file_is_read_or_refused_but_never_breaks_the_tool(self):
        model = PlainModelTest.made_up()
        chance = random.Random(5)
        for version in (FIRST, SECOND):
            files = [(ModelFile, TestFirstGames.model_file(model, version, "parts")),
                     (BonesFile, TestFirstGames.bones_file(model, version)),
                     (SurfacesFile, TestFirstGames.surfaces_file(model, version)),
                     (MaterialFile, TestFirstGames.material_file(model.materials[0])),
                     (AnimationFile, TestFirstGames.animation_for(model))]
            for reader, data in files:
                reader(data)
                damaged = [data[:cut] for cut in range(0, len(data), max(1, len(data) // 60))]
                for _ in range(120):
                    changed = bytearray(data)
                    changed[chance.randrange(len(changed))] = chance.randrange(256)
                    damaged.append(bytes(changed))
                for one in damaged:
                    try:
                        reader(one)
                    except ConversionError:
                        pass

    def test_corners_and_joints_that_are_not_there_are_refused(self):
        model = PlainModelTest.made_up()
        surfaces = SurfacesFile(TestFirstGames.surfaces_file(model, SECOND))
        surfaces.check(len(model.skeleton))
        with self.assertRaisesRegex(ConversionError, "joint that isn't there"):
            surfaces.check(2)


if __name__ == "__main__":
    unittest.main()
