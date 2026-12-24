"""The ground floor for models: rotations, bones, surfaces, and the readers of the model files exporters write."""
import math
import random
import unittest

from c3w.converters.errors import ConversionError
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Mesh, Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.readers.model_reader import ModelReader
from c3w.converters.models.rotation import Rotation
from c3w.converters.models.skeleton import Bone, Skeleton

from model_test_files import TestCast, TestModels, TestSemodel, TestXmodelExport


class CloseNumbers(unittest.TestCase):
    def assert_close(self, got, expected, within=1e-5, what=None) -> None:
        self.assertEqual(len(got), len(expected), what)
        for one, other in zip(got, expected):
            self.assertAlmostEqual(one, other, delta=within, msg=what)

    def assert_same_turn(self, got: Rotation, expected: Rotation, what=None) -> None:
        """A quaternion and its negative turn the same way."""
        along = sum(a * b for a, b in zip(got.as_tuple(), expected.as_tuple()))
        self.assertAlmostEqual(abs(along), 1.0, delta=1e-5, msg=what)


class RotationTest(CloseNumbers):
    QUARTER = math.sqrt(0.5)

    def test_a_quarter_turn_about_z_takes_x_to_y(self):
        turn = Rotation(0, 0, self.QUARTER, self.QUARTER)
        self.assert_close(turn.turn((1, 0, 0)), (0, 1, 0))
        self.assert_close(turn.turn((0, 1, 0)), (-1, 0, 0))
        self.assert_close(turn.turn((0, 0, 1)), (0, 0, 1))

    def test_one_inside_another_is_the_inner_turn_first(self):
        outer, inner, vector = Rotation(1, 2, 3, 4), Rotation(-3, 1, 0.5, 2), (0.3, -7, 2)
        self.assert_close(outer.combined_with(inner).turn(vector), outer.turn(inner.turn(vector)))

    def test_axes_give_the_rotation_back_whichever_part_is_largest(self):
        for parts in ((9, 1, 2, 1), (1, 9, 2, 1), (1, 2, 9, 1), (1, 2, 1, 9), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0)):
            turn = Rotation(*parts)
            axes = [turn.turn(axis) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1))]
            self.assert_same_turn(Rotation.from_axes(*axes), turn, parts)

    def test_no_rotation_at_all_is_refused(self):
        for parts in ((0, 0, 0, 0), (math.nan, 0, 0, 1), (math.inf, 0, 0, 1)):
            with self.assertRaises(ConversionError):
                Rotation(*parts)


class SkeletonTest(CloseNumbers):
    @staticmethod
    def bone(name, parent, position=(0, 0, 0), rotation=None) -> Bone:
        return Bone(name, parent, position, rotation or Rotation.none())

    def test_parents_are_put_first_and_the_new_numbers_told(self):
        skeleton, new_numbers = Skeleton.sorted_by_parent([self.bone("finger", 2), self.bone("root", -1),
                                                           self.bone("hand", 1)])
        self.assertEqual([(bone.name, bone.parent) for bone in skeleton.bones],
                         [("root", -1), ("hand", 0), ("finger", 1)])
        self.assertEqual(new_numbers, [2, 0, 1])

    def test_bones_in_order_keep_their_numbers(self):
        skeleton, new_numbers = Skeleton.sorted_by_parent(TestModels.made_up(bone_count=30).skeleton.bones)
        self.assertEqual(new_numbers, list(range(30)))
        self.assertEqual(skeleton.number_of("BONE_7"), 7)
        self.assertIsNone(skeleton.number_of("bone_30"))

    def test_impossible_bones_are_refused(self):
        with self.assertRaisesRegex(ConversionError, "ring"):
            Skeleton.sorted_by_parent([self.bone("a", 1), self.bone("b", 0)])
        with self.assertRaisesRegex(ConversionError, "isn't there"):
            Skeleton.sorted_by_parent([self.bone("a", 5)])
        with self.assertRaisesRegex(ConversionError, "nowhere"):
            Skeleton([self.bone("a", -1, (math.nan, 0, 0))])

    def test_places_in_parents_become_places_in_the_model(self):
        skeleton = TestModels.made_up(bone_count=40).skeleton
        inside = [Bone(bone.name, bone.parent, position, rotation) for bone, (position, rotation)
                  in zip(skeleton.bones, TestModels.places_in_parents(skeleton))]
        for got, expected in zip(Skeleton(inside).taken_as_local().bones, skeleton.bones):
            self.assert_close(got.position, expected.position, 1e-3)
            self.assert_same_turn(got.rotation, expected.rotation)


class ModelTest(unittest.TestCase):
    def test_weights_are_made_tidy(self):
        self.assertEqual(Vertex.shares([(4, 1.0), (2, 2.0), (4, 1.0), (9, 0.0), (7, 4.0)]),
                         [(7, 0.5), (2, 0.25), (4, 0.25)])
        self.assertEqual(Vertex.shares([]), [(0, 1.0)])
        self.assertEqual(Vertex.shares([(3, math.inf)]), [(0, 1.0)])

    def test_numbers_that_do_not_fit_are_refused(self):
        def model(triangle=(0, 0, 0), material=0, position=(0, 0, 0), weights=((0, 1.0),)) -> Model:
            corner = Vertex(position, (0, 0, 1), (0, 0), list(weights))
            bone = Bone("root", -1, (0, 0, 0), Rotation.none())
            return Model("m", Skeleton([bone]), [Mesh([corner], [triangle], material)], [Material("skin")])

        self.assertEqual(model().describe(), "1 bones, 1 surfaces, 1 corners, 1 triangles, 1 materials")
        for wrong in ({"triangle": (0, 0, 1)}, {"triangle": (0, -1, 0)}, {"material": 1},
                      {"position": (0, math.nan, 0)}, {"weights": ((1, 1.0),)}, {"weights": ((0, math.nan),)}):
            with self.assertRaises(ConversionError, msg=wrong):
                model(**wrong)


class ModelReaderTest(CloseNumbers):
    def assert_same_model(self, got: Model, expected: Model, what: str) -> None:
        self.assertEqual(got.describe(), expected.describe(), what)
        for bone, wanted in zip(got.skeleton.bones, expected.skeleton.bones):
            self.assertEqual((bone.name, bone.parent), (wanted.name, wanted.parent), what)
            self.assert_close(bone.position, wanted.position, 1e-3, what)
            self.assert_same_turn(bone.rotation, wanted.rotation, what)
        for mesh, wanted in zip(got.meshes, expected.meshes):
            corners, wanted_corners = self._corners_drawn(mesh), self._corners_drawn(wanted)
            for part, within in ((0, 1e-5), (1, 1e-5), (2, 1e-5), (3, 0), (4, 1e-5)):
                numbers, wanted_numbers = corners[part], wanted_corners[part]
                self.assertEqual(len(numbers), len(wanted_numbers), what)
                self.assertLessEqual(max(map(abs, map(float.__sub__, numbers, wanted_numbers))), within, (what, part))
            material, wanted_material = got.materials[mesh.material], expected.materials[wanted.material]
            self.assertEqual(material.name, wanted_material.name, what)
            self.assertEqual(material.colour_picture.replace("\\", "/"),
                             wanted_material.colour_picture.replace("\\", "/"), what)

    @staticmethod
    def _corners_drawn(mesh: Mesh):
        """Every number of the corners in the order the triangles use them: places, normals, uvs, bones, shares."""
        drawn = [mesh.vertices[corner] for triangle in mesh.triangles for corner in triangle]
        return ([float(number) for corner in drawn for number in corner.position],
                [float(number) for corner in drawn for number in corner.normal],
                [float(number) for corner in drawn for number in corner.uv],
                [float(bone) for corner in drawn for bone, _ in corner.weights],
                [share for corner in drawn for _, share in corner.weights])

    def test_semodel(self):
        for what, model, options in (
                ("plain", TestModels.made_up(), {}),
                ("places in the parents only", TestModels.made_up(seed=2), {"in_model": False}),
                ("places in the model only", TestModels.made_up(seed=3), {"in_parent": False}),
                ("two uv layers, colours, scales", TestModels.made_up(seed=4),
                 {"uv_layers": 2, "colours": True, "scales": True}),
                ("300 bones, 700 corners, 6 bones a corner", TestModels.made_up(300, 700, 6), {}),
                ("more corners than two bytes count", TestModels.made_up(3, 66000, 1, 1), {})):
            self.assert_same_model(ModelReader().read(TestSemodel.file(model, **options), "x"), model, what)

    def test_cast(self):
        for what, model, options in (
                ("plain", TestModels.made_up(), {}),
                ("places in the parents only", TestModels.made_up(seed=2), {"in_model": False}),
                ("300 corners", TestModels.made_up(9, 300, 4, 3), {"in_parent": False}),
                ("behind an animation", TestModels.made_up(seed=5),
                 {"extra_roots": (TestCast.node(b"root", children=[TestCast.node(b"anim")]),)})):
            self.assert_same_model(ModelReader().read(TestCast.file(model, **options), "x"), model, what)

    def test_xmodel_export(self):
        for what, model, options in (
                ("as the Call of Duty 4 tools write it", TestModels.made_up(), {}),
                ("as the oldest tools write it", TestModels.made_up(seed=2), {"commas": True}),
                ("as the Black Ops III tools write it", TestModels.made_up(6, 40, 3), {"wide": True}),
                ("two uv layers", TestModels.made_up(seed=3), {"uv_layers": 2})):
            self.assert_same_model(ModelReader().read(TestXmodelExport.file(model, **options), "x"), model, what)

    def test_a_surface_without_a_material_gets_an_empty_one(self):
        model = TestModels.made_up(surfaces=1)
        model.meshes[0].material = -1
        read = ModelReader().read(TestSemodel.file(model), "x")
        self.assertEqual(read.materials[read.meshes[0].material].pictures, {})

    def test_other_files_are_refused_by_name(self):
        for data in (b"", b"Kaydara FBX Binary  \0", b"# a wavefront file\nv 0 0 0\n", bytes(500)):
            with self.assertRaisesRegex(ConversionError, "not a model this tool reads"):
                ModelReader().read(data, "x")

    def test_damaged_files_end_in_a_reason_not_a_crash(self):
        """Every reader, given files cut short or with bytes changed, reads something or says why not."""
        chance = random.Random(7)
        model = TestModels.made_up(corner_count=6)
        for data in (TestSemodel.file(model), TestCast.file(model), TestXmodelExport.file(model)):
            damaged = [data[:cut] for cut in range(0, len(data), max(1, len(data) // 150))]
            for _ in range(400):
                changed = bytearray(data)
                for _ in range(chance.randint(1, 4)):
                    changed[chance.randrange(len(changed))] = chance.randrange(256)
                damaged.append(bytes(changed))
            for file in damaged:
                try:
                    ModelReader().read(file, "x")
                except ConversionError:
                    pass


if __name__ == "__main__":
    unittest.main()
