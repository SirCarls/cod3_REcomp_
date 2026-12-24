"""Gloves: finding the joints of any game's arms, fitting them to the game, their file, their pictures, the import."""
import random
import struct
import shutil
import tempfile
import unittest
import zlib
from pathlib import Path

from c3w.converters.camos.camo_file import CamoFile
from c3w.converters.converter import Take
from c3w.converters.errors import ConversionError
from c3w.converters.gloves.arm_bone_name import ArmBoneName
from c3w.converters.gloves.arm_joint import ArmJoint
from c3w.converters.gloves.arm_joints import ArmJoints, NotArmsError
from c3w.converters.gloves.arms_file import ArmsFile
from c3w.converters.gloves.arms_fitter import ArmsFitter
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.gloves.glove_pictures import GlovePictures
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Mesh, Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.model_finder import ModelFinder
from c3w.converters.models.skeleton import Skeleton
from c3w.converters.sources.source_index import SourceIndex

from arms_test_models import TestArms
from converter_test_files import TestGif, TestPixels, TestPng
from model_test_files import TestCast, TestSemodel, TestXmodelExport


class ArmBoneNameTest(unittest.TestCase):
    def test_both_ways_of_naming_are_read(self):
        for name, expected in (("j_shoulder_le", ("le", "shoulder")), ("J_Wrist_RI", ("ri", "wrist")),
                               ("j_ring_ri_1", ("ri", "ring")), ("j_middle_le_2", ("le", "mid")),
                               ("bip01 l upperarm", ("le", "shoulder")), ("Bip01 R Hand", ("ri", "wrist")),
                               ("bip01 r finger0", ("ri", "thumb")), ("bip01 l finger42", ("le", "pinky"))):
            read = ArmBoneName.read(name)
            self.assertEqual((read.side, read.part), expected, name)

    def test_what_is_no_joint_is_left_out(self):
        for name in ("tag_weapon", "j_ringpalm_le", "j_sleave_reshape_top_le_1", "j_metaindex_le_1", "j_index_le",
                     "j_wrist_le_1", "bip01 head", "bip01 l finger9", "j_wristtwist_le", ""):
            self.assertIsNone(ArmBoneName.read(name), name)


class ArmJointsTest(unittest.TestCase):
    def test_every_way_of_numbering_gives_the_same_joints(self):
        for style in TestArms.STYLES:
            arms = TestArms(style, capitals=style == "knuckle")
            joints = ArmJoints(Skeleton(arms.bones))
            place_of = {bone.name: bone.position for bone in arms.bones}
            self.assertEqual(len(arms.joints), ArmJoint.COUNT)
            self.assertEqual(joints.places, [place_of[arms.joints[joint]] for joint in range(ArmJoint.COUNT)], style)

    def test_a_joint_an_arm_does_not_have_is_left_open(self):
        arms = TestArms()
        for bone in arms.bones:
            bone.name = bone.name.replace("j_pinky_le", "tag_no_finger")
        places = ArmJoints(Skeleton(arms.bones)).places
        missing = [joint for joint, place in enumerate(places) if place is None]
        self.assertEqual(missing, [ArmJoint.number("le", "pinky", joint) for joint in (1, 2, 3)])

    def test_other_bones_go_with_the_joint_above_them(self):
        for style, bone, expected in (("knuckle", "j_index_le_3", ("le", "index", 3)),
                                      ("palm", "j_index_ri_0", ("ri", "wrist")),
                                      ("knuckle", "j_ringpalm_le", ("le", "wrist")), ("knuckle", "tag_torso", None),
                                      ("knuckle", "j_sleave_reshape_top_ri_1", ("ri", "elbow")),
                                      ("knuckle", "j_index_le_1", ("le", "index", 2)),
                                      ("palm", "j_index_le_1", ("le", "index", 1))):
            arms = TestArms(style)
            joint = ArmJoints(Skeleton(arms.bones)).of_every_bone()[arms.number(bone)]
            self.assertEqual(joint, expected and ArmJoint.number(*expected), (style, bone))

    def test_a_collar_bone_goes_with_its_shoulder(self):
        arms = TestArms()
        shoulder = arms.bones[arms.number("j_shoulder_ri")]
        arms.add("j_clavicle_ri", "tag_torso", (-3, -3, -5))
        shoulder.parent = arms.number("j_clavicle_ri")
        first = ("tag_view", "tag_torso", "j_clavicle_ri")
        order = sorted(range(len(arms.bones)), key=lambda n: (*(arms.bones[n].name != name for name in first), n))
        bones = [arms.bones[number] for number in order]
        for bone in bones:
            bone.parent = -1 if bone.parent == -1 else order.index(bone.parent)
        joints = ArmJoints(Skeleton(bones))
        collar_bone = next(number for number, bone in enumerate(bones) if bone.name == "j_clavicle_ri")
        self.assertEqual(joints.of_every_bone()[collar_bone], ArmJoint.number("ri", "shoulder"))
        self.assertEqual(joints.places[ArmJoint.number("ri", "shoulder")], shoulder.position)

    def test_what_is_no_pair_of_arms_is_refused(self):
        arms = TestArms()
        with self.assertRaisesRegex(ConversionError, "no left shoulder"):
            ArmJoints(Skeleton(arms.bones[:1]))
        one_arm = arms.bones[:next(n for n, bone in enumerate(arms.bones) if bone.name == "j_shoulder_ri")]
        with self.assertRaisesRegex(ConversionError, "no right shoulder"):
            ArmJoints(Skeleton(one_arm))
        for bone in arms.bones:
            bone.name = bone.name.replace("j_index", "tag_i").replace("j_mid", "tag_m").replace("j_ring", "tag_r")
        with self.assertRaisesRegex(ConversionError, "2 fingers that bend"):
            ArmJoints(Skeleton(arms.bones))


class ArmsFitterTest(unittest.TestCase):
    def test_a_corner_keeps_its_four_strongest_bones(self):
        arms = TestArms()
        model = arms.model()
        names = ("j_shoulder_le", "j_elbow_le", "j_wrist_le", "j_index_le_0", "j_mid_le_0", "j_ring_le_0")
        shares = (0.05, 0.1, 0.15, 0.3, 0.2, 0.2)
        model.meshes[0].vertices[0].weights = Vertex.shares(zip(map(arms.number, names), shares))
        weights = ArmsFitter().fit(model).surfaces[0].corners[0].weights
        self.assertEqual(len(weights), 4)
        self.assertAlmostEqual(sum(share for _, share in weights), 1.0)
        self.assertEqual(weights[0][0], ArmJoint.number("le", "index", 1))
        self.assertAlmostEqual(weights[0][1], 0.3 / 0.85)

    def test_what_is_on_no_arm_goes_with_the_nearer_shoulder(self):
        arms = TestArms()
        model = arms.model()
        corner = model.meshes[0].vertices[0]                                       # of the camera's bone
        for side, across in (("le", 6.0), ("ri", -6.0)):
            corner.position = (0.0, across, -4.0)
            weights = ArmsFitter().fit(model).surfaces[0].corners[0].weights
            self.assertEqual(weights, [(ArmJoint.number(side, "shoulder"), 1.0)])

    def test_surfaces_that_look_the_same_become_one(self):
        colour, cut_out = {Material.COLOUR: "a.png"}, Material.CUT_OUT
        materials = [Material("cloth", colour), Material("skin", colour), Material("net", colour, cut_out),
                     Material("net too", colour, cut_out, both_sides=True),
                     Material("bumps", {**colour, Material.NORMAL: "n.png"}),
                     Material("bare"), Material("bare too")]
        model = TestArms().model(materials=materials)
        fitted = ArmsFitter().fit(model)
        self.assertEqual([surface.material.name for surface in fitted.surfaces],
                         ["cloth", "net", "net too", "bumps", "bare", "bare too"])
        self.assertEqual(fitted.triangle_count, model.triangle_count)
        self.assertEqual(fitted.corner_count, model.vertex_count)

    def test_triangles_run_counter_clockwise_seen_from_the_front(self):
        """Exporters and games wind them either way; the corners' normals say where the front is."""
        for wound_the_other_way in (False, True):
            model = TestArms().model()
            if wound_the_other_way:
                model.meshes[0].triangles = [(a, c, b) for a, b, c in model.meshes[0].triangles]
            surface = ArmsFitter().fit(model).surfaces[0]
            for triangle in surface.triangles:
                a, b, c = (surface.corners[number].position for number in triangle)
                self.assertGreater((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]), 0)      # normals: +z

    def test_a_whole_body_is_refused(self):
        model = TestArms().model()
        corners = [Vertex((float(n), 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0), [(1, 1.0)]) for n in range(300)]
        model.meshes.append(Mesh(corners, [(n, n + 1, n + 2) for n in range(298)], 0))
        with self.assertRaisesRegex(NotArmsError, "whole body"):
            ArmsFitter().fit(model)

    def test_a_stand_in_without_a_shape_is_refused(self):
        model = TestArms().model()
        model.meshes[0].triangles = model.meshes[0].triangles[:2]
        with self.assertRaisesRegex(NotArmsError, "stand-in"):
            ArmsFitter().fit(model)


class ArmsFileTest(unittest.TestCase):
    def setUp(self):
        hands = {Material.COLOUR: "hands_c", Material.NORMAL: "hands_n", Material.SPECULAR: "hands_s"}
        materials = [Material("skin", hands),
                     Material("net", {Material.COLOUR: "net"}, Material.CUT_OUT, both_sides=True), Material("bare")]
        self.arms = ArmsFitter().fit(TestArms("no tips").model(materials=materials))

    def test_reads_back_what_was_written(self):
        read = ArmsFile().read(ArmsFile().write(self.arms))
        self.assertEqual((read.name, len(read.surfaces)), (self.arms.name, 3))
        for got, expected in zip(read.joints, self.arms.joints):
            self.assertEqual(got is None, expected is None)
            for one, other in zip(got or (), expected or ()):
                self.assertAlmostEqual(one, other, delta=1e-5)
        for got, expected in zip(read.surfaces, self.arms.surfaces):
            for part in ("pictures", "look", "both_sides"):
                self.assertEqual(getattr(got.material, part), getattr(expected.material, part))
            self.assertEqual(got.triangles, expected.triangles)
            self.assertEqual([corner.weights for corner in got.corners],
                             [corner.weights for corner in expected.corners])

    def test_a_damaged_file_is_refused(self):
        data = ArmsFile().write(self.arms)
        chance = random.Random(3)
        for cut in range(0, len(data), 97):
            with self.assertRaises(ConversionError):
                ArmsFile().read(data[:cut])
        for _ in range(300):
            changed = bytearray(data)
            place = chance.choice((*range(28), *range(64, len(data))))            # not in its name
            changed[place] ^= 1 << chance.randrange(8)
            with self.assertRaises(ConversionError):
                ArmsFile().read(bytes(changed))

    def test_what_a_right_checksum_cannot_vouch_for(self):
        """A file made wrong rather than damaged: every rule of the reader, one by one."""
        first_corner = ArmsFile.HEADER.size + ArmJoint.COUNT * ArmsFile.JOINT.size + ArmsFile.SURFACE.size
        surface = first_corner - ArmsFile.SURFACE.size
        for at, value, why in ((ArmsFile.HEADER.size, struct.pack("<I", 2), "joint out of place"),
                               (ArmsFile.HEADER.size, struct.pack("<I", 0), "wrong shares"),
                               (ArmsFile.HEADER.size + 4, struct.pack("<f", 2e4), "joint out of place"),
                               (surface, b"../x\0", "picture's name"), (surface, b"A", "picture's name"),
                               (surface + 192, struct.pack("<I", 3), "surface out of bounds"),
                               (surface + 196, struct.pack("<I", 2), "surface out of bounds"),
                               (first_corner, struct.pack("<f", float("nan")), "corner out of place"),
                               (first_corner + 32, b"\x24", "wrong shares"),
                               (first_corner + 36, struct.pack("<f", 0.5), "wrong shares")):
            data = bytearray(ArmsFile().write(self.arms))
            data[at:at + len(value)] = value
            data[24:28] = struct.pack("<I", zlib.crc32(bytes(data[ArmsFile.HEADER.size:])))
            with self.assertRaisesRegex(ConversionError, why, msg=str((at, value))):
                ArmsFile().read(bytes(data))

    def test_an_older_file_asks_for_a_new_import(self):
        with self.assertRaisesRegex(ConversionError, "import the arms again"):
            ArmsFile().read(ArmsFile.OLDER_MAGIC + bytes(100))


class PictureFolderTest(unittest.TestCase):
    def test_nothing_is_written_through_a_link(self):
        with tempfile.TemporaryDirectory() as folder:
            game, elsewhere = Path(folder) / "game", Path(folder) / "elsewhere"
            elsewhere.mkdir()
            library = ArmsLibrary.in_game_folder(game)
            picture_folder = library._picture_folder("arms_0123456789ab")
            picture_folder.parent.mkdir(parents=True)
            picture_folder.symlink_to(elsewhere, target_is_directory=True)
            arms = ArmsFitter().fit(TestArms("no tips").model(materials=[Material("bare")]))
            with self.assertRaisesRegex(ConversionError, "is a link"):
                library.store("arms_0123456789ab", "Arms", arms, {})
            self.assertEqual([], list(elsewhere.iterdir()))


class ImportTest(unittest.TestCase):
    """A folder of exported files, and a game to import them into."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.exports, self.game = Path(folder.name) / "exports", Path(folder.name) / "game"
        self.exports.mkdir()
        self.said = []

    def put(self, path: str, data: bytes) -> None:
        file = self.exports / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(data)

    def convert(self, *picked, **options):
        self.said.clear()
        converter = GloveConverter(ArmsLibrary.in_game_folder(self.game))
        return converter.convert(picked or [self.exports], say=self.said.append, **options)

    def stored(self, arms_id: str):
        folder = self.game / "data" / "cod3" / "arms"
        arms = ArmsFile().read((folder / f"{arms_id}.c3arms").read_bytes())
        pictures = {path.stem: CamoFile().read(path.read_bytes()) for path in (folder / arms_id).glob("*.c3camo")}
        return arms, pictures

    @staticmethod
    def arms_wearing(picture: str, style: str = "knuckle") -> Model:
        return TestArms(style).model(materials=[Material("skin", {Material.COLOUR: picture})])


class GloveConverterTest(ImportTest):
    def test_an_exported_model_and_the_picture_beside_it(self):
        self.put("vh/vh_lod0.semodel", TestSemodel.file(self.arms_wearing("_images\\skin\\~-ghands_c.png")))
        self.put("vh/_images/skin/~-ghands_c.png", TestPng.of_pixels(64, 32, TestPixels.rgba(64, 32)))
        report = self.convert(take=Take.ALL)
        self.assertEqual(len(report.stored), 1, self.said)
        arms, pictures = self.stored(report.stored[0])
        self.assertEqual(arms.surfaces[0].material.colour_picture, "hands_c")
        picture = pictures["hands_c"].maps[0].picture
        self.assertEqual((picture.width, picture.height), (64, 32))
        index = (self.game / "data/cod3/arms/index.tsv").read_text()
        self.assertIn(f"{report.stored[0]}\tvh\t", index)

    def test_what_an_exporter_writes_beside_a_model_is_no_model(self):
        """OpenAssetTools: "xmodel/hands.json" says which files the model is in. (Call of Duty 1 and 2 keep their own
        models in a folder of that name.)"""
        self.put("model_export/hands_lod0.xmodel_export", TestXmodelExport.file(self.arms_wearing("skin.png")))
        self.put("xmodel/hands.json", b'{\n    "lods": [{"file": "model_export/hands_lod0.xmodel_export"}]\n}')
        report = self.convert()
        self.assertEqual((report.found, len(report.stored)), (1, 1), self.said)
        self.assertFalse(any("json" in line for line in self.said), self.said)

    def test_the_finest_detail_is_taken_once(self):
        for level in range(3):
            self.put(f"hands_LOD{level}.semodel", TestSemodel.file(self.arms_wearing(f"level_{level}.png")))
        self.put("hands_LOD0.cast", TestCast.file(self.arms_wearing("cast.png")))
        self.put("hands_lod0.xmodel_export", TestXmodelExport.file(self.arms_wearing("text.png")))
        report = self.convert()
        self.assertEqual((report.found, len(report.stored)), (1, 1), self.said)
        self.assertTrue(any("level_0.png isn't in the folder" in line for line in self.said), self.said)

    def test_the_same_arms_under_two_names_are_made_once(self):
        for name, picture in (("arms_a", "one.png"), ("arms_b", "one.png"), ("arms_c", "two.png")):
            self.put(f"{name}.semodel", TestSemodel.file(self.arms_wearing(picture)))
        report = self.convert()                                    # neither picture is there: still two different pairs
        self.assertEqual((len(report.stored), report.doubles), (2, 1), self.said)

    def test_a_picture_kept_elsewhere_is_found_by_its_name(self):
        self.put("models/arms.cast", TestCast.file(self.arms_wearing("viewmodel_arms_c.tga")))
        self.put("other/images/~-gviewmodel_arms_c.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.put("models/images/viewmodel_arms_c.png", TestPng.of_pixels(16, 16, TestPixels.rgba(16, 16)))
        _arms, pictures = self.stored(self.convert().stored[0])
        self.assertEqual(pictures["viewmodel_arms_c"].maps[0].picture.width, 16)      # the one nearest to the model

    def test_pictures_can_be_in_a_second_folder(self):
        other = self.exports.parent / "game files"
        (other / "images").mkdir(parents=True)
        (other / "images" / "viewmodel_arms_c.png").write_bytes(TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.put("arms.xmodel_export", TestXmodelExport.file(self.arms_wearing("viewmodel_arms_c.tga")))
        _arms, pictures = self.stored(self.convert(self.exports, other).stored[0])
        self.assertEqual(list(pictures), ["viewmodel_arms_c"])

    def test_an_animated_picture_moves_on_the_glove_too(self):
        gif = TestGif(8, 8, [(200, 0, 0), (0, 200, 0), (0, 0, 200), (90, 90, 90)])
        for frame in range(3):
            gif.add(bytes([frame]) * 64, 8, 8)
        self.put("arms.semodel", TestSemodel.file(self.arms_wearing("glow.gif")))
        self.put("glow.gif", gif.file())
        _arms, pictures = self.stored(self.convert().stored[0])
        self.assertEqual(pictures["glow"].animation.frame_count, 3)

    def test_without_its_picture_the_arms_are_still_made(self):
        self.put("arms.semodel", TestSemodel.file(self.arms_wearing("hands_c.jpg")))
        self.put("hands_c.jpg", b"\xff\xd8\xff")
        report = self.convert()
        arms, pictures = self.stored(report.stored[0])
        self.assertEqual((arms.surfaces[0].material.pictures, pictures), ({}, {}))
        self.assertTrue(any("one plain colour" in line for line in self.said), self.said)

    def dressed(self, material: Material):
        """The first surface of arms that wear this material, as stored, and the stored pictures."""
        self.put("arms.semodel", TestSemodel.file(TestArms().model(materials=[material])))
        report = self.convert()
        self.assertEqual(len(report.stored), 1, self.said)
        arms, pictures = self.stored(report.stored[0])
        return arms.surfaces[0].material, {name: camo.maps[0].picture for name, camo in pictures.items()}

    def test_bumps_and_shine_come_along(self):
        for name in ("skin_c", "skin_n", "skin_s"):
            self.put(f"{name}.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        named = {Material.COLOUR: "skin_c.png", Material.NORMAL: "skin_n.png", Material.SPECULAR: "skin_s.png"}
        material, pictures = self.dressed(Material("skin", named))
        self.assertEqual(material.pictures, {use: name[:-4] for use, name in named.items()})
        colour, normal = pictures["skin_c"].levels[0], pictures["skin_n"].levels[0]
        self.assertEqual(normal[3::4], colour[0::4])    # to the right: from red into alpha, where the game has it
        self.assertEqual(normal[1::4], colour[1::4])           # down: in green in both

    def test_a_picture_can_be_colour_and_bumps_at_once(self):
        self.put("odd.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        material, pictures = self.dressed(Material("odd", {Material.COLOUR: "odd.png", Material.NORMAL: "odd.png"}))
        self.assertEqual(material.pictures, {Material.COLOUR: "odd", Material.NORMAL: "odd_2"})
        self.assertNotEqual(pictures["odd"].levels, pictures["odd_2"].levels)

    def test_bumps_and_shine_can_be_missing(self):
        self.put("skin_c.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.put("skin_s.png", TestPng.of_pixels(8, 8, bytes((0, 0, 0, 255)) * 64))
        material, _pictures = self.dressed(Material("skin", {Material.COLOUR: "skin_c.png", Material.NORMAL: "gone.png",
                                                            Material.SPECULAR: "skin_s.png"}))
        self.assertEqual(material.pictures, {Material.COLOUR: "skin_c"})
        self.assertTrue(any("gone.png isn't in the folder: drawn without its bumps" in line for line in self.said))
        self.assertFalse(any("skin_s" in line for line in self.said), self.said)      # black: nothing to say about it
        # as the levels of a console name the engine's own, and as a ripper writes a row without a picture
        for name in ("$identitynormalmap", "images/$identitynormalmap", "../images/.dds"):
            with self.subTest(name):
                self.dressed(Material("skin", {Material.COLOUR: "skin_c.png", Material.NORMAL: name}))
                self.assertFalse(any("identitynormalmap" in line for line in self.said), self.said)

    def test_a_shine_picture_that_holds_no_colour_is_left_out(self):
        self.put("skin_c.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.put("packed.png", TestPng.of_pixels(8, 8, bytes((239, 255, 0, 246)) * 64))
        skin = Material("skin", {Material.COLOUR: "skin_c.png", Material.SPECULAR: "packed.png"})
        material, _pictures = self.dressed(skin)
        self.assertEqual(material.pictures, {Material.COLOUR: "skin_c"})
        self.assertTrue(any("not a colour): drawn without its shine" in line for line in self.said), self.said)

    def test_a_black_glove_is_a_glove(self):
        """Unlike a camo: the game weighs a camo by its mean colour, but shows a glove's picture as it is."""
        self.put("leather.png", TestPng.of_pixels(8, 8, bytes((1, 1, 1, 255)) * 64))
        material, _pictures = self.dressed(Material("leather", {Material.COLOUR: "leather.png"}))
        self.assertEqual(material.colour_picture, "leather")

    def test_models_that_are_no_arms_are_told_apart(self):
        gun = Model("gun", Skeleton(TestArms().bones[:2]), TestArms().model().meshes[:0], [])
        self.put("handgun.semodel", TestSemodel.file(gun))
        self.put("weapon_m16.semodel", TestSemodel.file(self.arms_wearing("x.png")))
        report = self.convert()
        self.assertEqual((report.no_arms, report.stored, report.failed), (1, [], []))
        self.assertEqual(sum(report.unsure_from.values()), 1)         # named like a gun, but it has two hands
        self.assertIn("1 other models with such names are no arms", self.said[-1])
        # Picked by hand a model is opened whatever its name, and the player is told what is wrong with it.
        self.assertEqual(len(self.convert(self.exports / "weapon_m16.semodel").stored), 1)
        self.assertIn("not a pair of arms", self.convert(self.exports / "handgun.semodel").failed[0][1])

    def test_a_model_picked_itself_finds_the_pictures_beside_it(self):
        self.put("arms.semodel", TestSemodel.file(self.arms_wearing("_images\\skin\\skin_c.png")))
        self.put("_images/skin/skin_c.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.put("other_hands.semodel", TestSemodel.file(self.arms_wearing("x.png")))
        report = self.convert(self.exports / "arms.semodel")
        self.assertEqual((report.found, len(report.stored)), (1, 1))
        self.assertEqual(list(self.stored(report.stored[0])[1]), ["skin_c"])

    def test_the_same_arms_again_take_the_place_of_the_first(self):
        self.put("arms.semodel", TestSemodel.file(self.arms_wearing("a.png")))
        self.put("a.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        first = self.convert().stored
        self.put("arms.semodel", TestSemodel.file(self.arms_wearing("b.png")))
        self.put("b.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        self.assertEqual(self.convert().stored, first)
        self.assertEqual(list(self.stored(first[0])[1]), ["b"])

    def test_the_same_model_from_two_places_is_there_once_and_the_log_says_so(self):
        for place in ("one", "two"):
            self.put(f"{place}/arms.semodel", TestSemodel.file(self.arms_wearing(f"{place}.png")))
            self.put(f"{place}/{place}.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        report = self.convert(self.exports / "one", self.exports / "two")
        self.assertEqual(len(set(report.stored)), 1, self.said)
        self.assertEqual(list(self.stored(report.stored[0])[1]), ["two"])
        self.assertTrue(any("takes the place of the same model from" in line for line in self.said), self.said)

    def test_removing_arms_removes_their_pictures(self):
        self.put("arms.semodel", TestSemodel.file(self.arms_wearing("a.png")))
        self.put("a.png", TestPng.of_pixels(8, 8, TestPixels.rgba(8, 8)))
        arms_id = self.convert().stored[0]
        library = ArmsLibrary.in_game_folder(self.game)
        self.assertEqual(library.ids(), [arms_id])
        library.remove(arms_id)
        library.save_index()
        self.assertEqual([path.name for path in (self.game / "data/cod3/arms").iterdir()], ["index.tsv"])


class GloveSkinsTest(ImportTest):
    """New pictures for arms that the game has already."""
    OWN, NEW = TestPixels.rgba(8, 8), bytes((200, 30, 30, 255)) * 64

    def setUp(self):
        super().setUp()
        self.pack = self.exports.parent / "My pack"
        worn = {Material.COLOUR: "viewarm_rus_c.png", Material.NORMAL: "viewarm_rus_n.png",
                Material.SPECULAR: "viewarm_rus_s.png"}
        self.put("viewmodel_rus_arms.semodel", TestSemodel.file(TestArms().model(materials=[Material("skin", worn)])))
        for name in worn.values():
            self.put(name, TestPng.of_pixels(8, 8, self.OWN))

    def put_in_pack(self, path: str, pixels: bytes = NEW) -> None:
        self.put(f"../My pack/{path}.png", TestPng.of_pixels(8, 8, pixels))

    def colour_in(self, arms_id: str) -> bytes:
        return self.stored(arms_id)[1]["viewarm_rus_c"].colour_frames[0].levels[0]

    def test_a_skin_becomes_another_pair_of_the_same_arms(self):
        arms_id, = self.convert().stored
        self.put_in_pack("Red gloves/~-gviewarm_rus_c")
        report = self.convert(self.pack)
        self.assertEqual(report.summary(), "1 pair of arms made from 1 skin, 0 not usable")
        skin_id, = report.stored
        (own, own_pictures), (new, new_pictures) = self.stored(arms_id), self.stored(skin_id)
        self.assertEqual(self.colour_in(arms_id), self.OWN)
        self.assertEqual(self.colour_in(skin_id), self.NEW)
        self.assertEqual(set(new_pictures), set(own_pictures))
        self.assertEqual(new_pictures["viewarm_rus_n"].maps[0].picture.levels,
                         own_pictures["viewarm_rus_n"].maps[0].picture.levels)
        self.assertEqual((new.joints, new.triangle_count), (own.joints, own.triangle_count))
        names = {entry.asset_id: entry.name for entry in ArmsLibrary.in_game_folder(self.game).entries()}
        self.assertEqual(names, {arms_id: "rus", skin_id: "My pack / Red gloves / rus"})
        # the same pack again changes nothing, and no skin is made from a skin
        self.assertEqual(self.convert(self.pack).stored, [skin_id])
        self.assertEqual(len(ArmsLibrary.in_game_folder(self.game).ids()), 2)

    def test_a_picture_left_in_the_arms_folder_does_no_harm(self):
        arms_id, = self.convert().stored
        folder = ArmsLibrary.in_game_folder(self.game).folder / arms_id
        worn = next(folder.rglob("viewarm_rus_c*"))
        shutil.copy(worn, worn.with_name(worn.name.replace("rus_c", "old_c")))
        self.put_in_pack("Red gloves/viewarm_rus_c")
        self.put_in_pack("Red gloves/viewarm_old_c")
        report = self.convert(self.pack)
        self.assertEqual((1, []), (len(report.stored), report.failed))

    def test_arms_and_their_skins_can_come_together(self):
        self.put("Red/viewarm_rus_c.png", TestPng.of_pixels(8, 8, self.NEW))
        report = self.convert()
        self.assertEqual(report.summary(), "2 pairs of arms made from 1 model and 1 skin, 0 not usable")

    def test_the_arms_own_pictures_are_no_skin(self):
        self.convert()
        self.put_in_pack("Backup of the game's own/viewarm_rus_c", self.OWN)
        report = self.convert(self.pack)
        self.assertEqual((report.found, report.stored, report.failed), (0, [], []))

    def test_a_skin_for_arms_that_are_not_there_says_what_to_do(self):
        self.put_in_pack("Red gloves/viewarm_vtn_c")
        self.put_in_pack("A wall/brick_c")
        report = self.convert(self.pack)
        self.assertEqual(report.found, 0)
        self.assertEqual(len(report.advice), 1)
        self.assertIn("1 skin left out", report.advice[0])

    def test_a_games_own_pictures_are_not_taken_for_skins(self):
        """Two games can use one name for the pictures of different arms."""
        self.convert()
        self.put_in_pack("main/viewarm_rus_c")
        program = self.pack / "BlackOps.exe"
        program.touch()
        self.assertEqual(self.convert(self.pack).found, 0)
        program.unlink()
        self.assertEqual(self.convert(self.pack).found, 1)

    def test_the_arms_named_like_the_picture_are_meant(self):
        first, = self.convert().stored
        library = ArmsLibrary.in_game_folder(self.game)
        pictures = {name: library.read_picture(first, name) for name in library.picture_names(first)}
        library.store("viewmodel_cub_arms_00000000", "cub", library.read(first), pictures)
        library.save_index()
        self.put_in_pack("Red gloves/viewarm_rus_c")
        self.convert(self.pack)
        self.assertTrue(any(f"new pictures for {first}" in line for line in self.said), self.said)

    def test_a_damaged_picture(self):
        self.convert()
        self.put("../My pack/One/viewarm_rus_c.png", b"no picture")
        self.put_in_pack("Two/viewarm_rus_c")
        self.put("../My pack/Two/viewarm_rus_n.png", b"no picture")
        report = self.convert(self.pack)
        self.assertEqual((len(report.stored), len(report.failed)), (1, 1))
        self.assertTrue(any("the arms keep their own" in line for line in self.said), self.said)

    def test_a_black_shine_takes_the_shine_away(self):
        self.convert()
        self.put_in_pack("Dull/viewarm_rus_c")
        self.put_in_pack("Dull/viewarm_rus_s", bytes((0, 0, 0, 255)) * 64)
        arms, pictures = self.stored(self.convert(self.pack).stored[0])
        self.assertEqual(set(pictures), {"viewarm_rus_c", "viewarm_rus_n"})
        self.assertFalse(arms.surfaces[0].material.pictures.get(Material.SPECULAR))


class GlovePicturesTest(unittest.TestCase):
    def test_netting_without_its_picture_is_left_out(self):
        """It is a flat sheet around the arm, and its picture says where the holes are."""
        materials = [Material("skin", {}), Material("net", {Material.COLOUR: "net.png"}, Material.CUT_OUT),
                     Material("glass", {}, Material.SEE_THROUGH)]
        arms = ArmsFitter().fit(TestArms().model(materials=materials))
        with tempfile.TemporaryDirectory() as folder:
            model = Path(folder) / "arms.semodel"
            model.write_bytes(TestSemodel.file(TestArms().model()))
            index = SourceIndex([Path(folder)], lambda path: True)
            pictures = GlovePictures(index, next(iter(ModelFinder().find(index))))
            pictures.dress(arms)
            self.assertEqual([surface.material.name for surface in arms.surfaces], ["skin"])
            self.assertEqual(pictures.notes, ["its material skin names no picture: drawn in one plain colour",
                                              "its picture net.png isn't in the folder: left out, as cut-out",
                                              "its material glass names no picture: left out, as see-through"])
            arms.surfaces = ArmsFitter().fit(TestArms().model(materials=materials[1:])).surfaces
            with self.assertRaisesRegex(ConversionError, "nothing of it can be drawn"):
                GlovePictures(index, next(iter(ModelFinder().find(index)))).dress(arms)


if __name__ == "__main__":
    unittest.main()
