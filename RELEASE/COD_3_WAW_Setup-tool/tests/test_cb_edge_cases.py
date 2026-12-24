"""Severe edge-case tests for PC/console extraction, fastfile recovery, and QuickExtract discovery."""
from __future__ import annotations

import os
import struct
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.errors import ConversionError
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.models.fast_files.fast_file import FastFile
from c3w.converters.models.fast_files.format_finder import FormatFinder
from c3w.converters.models.fast_files.model_reader import ZoneModelReader
from c3w.converters.models.fast_files.shared_part_finder import SharedPartFinder
from c3w.converters.models.fast_files.zone import Zone
from c3w.converters.models.fast_files.zone_format import ZoneFormats
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.rotation import Rotation
from c3w.converters.models.skeleton import Bone, Skeleton
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.quick_extract import QuickExtract
from c3w.converters.sources.source_file import SourceFile

from arms_test_models import TestArms
from converter_test_files import TestIwi, TestPixels, TestPng
from disc_image_test_files import MadeUpXboxDisc, made_up_title, made_up_xex
from fast_file_test_files import TestFastFile
from first_games_test_files import TestFirstGames
from model_test_files import TestModels

COD4 = ZoneFormats.of_game("Call of Duty 4")
MW2 = ZoneFormats.of_game("Modern Warfare 2")
MW3 = ZoneFormats.of_game("Modern Warfare 3")
BO1 = ZoneFormats.of_game("Black Ops")


def _make_model(name: str, seed: int = 1, materials=None, bone_count: int = 4, ties: int = 1) -> Model:
    model = TestModels.made_up(seed=seed, bone_count=bone_count, ties=ties)
    for mesh in model.meshes:
        for i, v in enumerate(mesh.vertices):
            u, vv = v.uv
            mesh.vertices[i] = Vertex(v.position, (0.0, 0.0, 1.0),
                                      (round(u * 256) / 256, round(vv * 256) / 256), v.weights)
    mats = materials or [Material(f"mc/{name}_{i}", {Material.COLOUR: f"{name}_{i}_c"})
                         for i in range(len(model.meshes))]
    return Model(name, model.skeleton, model.meshes, mats)


def _read_zone(data: bytes):
    form = FastFile.known_format(data)
    zone = Zone(FastFile(data, form).zone, form)
    models = []
    for place in zone.models():
        try:
            models.append(ZoneModelReader(zone, place))
        except ConversionError:
            continue
    SharedPartFinder.fill_in_all(zone, models)
    return {m.name: m for m in models}


def _zero_joint_in_zone(zone_bytes: bytes, form, joint_index: int, *,
                        turn=(0.0, 0.0, 0.0, 0.0), pos=(0.0, 0.0, 0.0), twice: float = 2.0) -> bytes:
    """Patches one joint's 32-byte rest pose inside a single-model zone buffer."""
    zone = Zone(zone_bytes, form)
    (place,) = list(zone.models())
    reader = ZoneModelReader(zone, place)
    from c3w.converters.models.fast_files.model_joints import ModelJoints
    at_rest = reader._joints._lists[ModelJoints.AT_REST].known()
    buf = bytearray(zone_bytes)
    struct.pack_into(form.byte_order + "8f", buf, at_rest + 32 * joint_index, *turn, *pos, twice)
    return bytes(buf)


class ZeroedTagJointTest(unittest.TestCase):
    def _model_with_extra_tag(self, weighted: bool) -> Model:
        base = TestModels.made_up(seed=3, bone_count=3, ties=1)
        bones = list(base.skeleton.bones) + [Bone("tag_weapon_left", 0, (0.0, 0.0, 0.0), Rotation(0.0, 0.0, 0.0, 1.0))]
        meshes = list(base.meshes)
        if weighted:
            v0 = meshes[0].vertices[0]
            meshes[0].vertices[0] = Vertex(v0.position, v0.normal, v0.uv, [(len(bones) - 1, 1.0)])
        mats = [Material(f"mc/m{i}", {Material.COLOUR: f"m{i}_c"}) for i in range(len(meshes))]
        return Model("viewhands_tag", Skeleton(bones), meshes, mats)

    def test_unweighted_zeroed_origin_joint_is_normalized_to_identity(self):
        model = self._model_with_extra_tag(weighted=False)
        ff = TestFastFile(MW2, [b.name for b in model.skeleton.bones])
        ff.add_model(model)
        patched = _zero_joint_in_zone(ff.zone(), MW2, 3, turn=(0.0, 0.0, 0.0, 0.0), pos=(0.0, 0.0, 0.0), twice=1.9999)
        zone = Zone(patched, MW2)
        (place,) = list(zone.models())
        reader = ZoneModelReader(zone, place)
        full = reader.read()
        self.assertEqual(full.skeleton.bones[3].rotation.as_tuple(), (0.0, 0.0, 0.0, 1.0))
        # Direct ModelJoints.skeleton() remains strict by default.
        with self.assertRaisesRegex(ConversionError, "not turned like a joint"):
            reader._joints.skeleton()

    def test_weighted_or_corrupt_zeroed_joint_is_still_refused(self):
        # Weighted zeroed joint must be rejected.
        weighted = self._model_with_extra_tag(weighted=True)
        ff_w = TestFastFile(MW2, [b.name for b in weighted.skeleton.bones])
        ff_w.add_model(weighted)
        patched_w = _zero_joint_in_zone(ff_w.zone(), MW2, 3)
        z_w = Zone(patched_w, MW2)
        (place_w,) = list(z_w.models())
        with self.assertRaisesRegex(ConversionError, "not turned like a joint"):
            ZoneModelReader(z_w, place_w).read()

        # Unweighted joint with non-zero position or bad twice or bad quaternion must be rejected.
        unweighted = self._model_with_extra_tag(weighted=False)
        ff_u = TestFastFile(MW2, [b.name for b in unweighted.skeleton.bones])
        ff_u.add_model(unweighted)
        base_zone = ff_u.zone()
        for kwargs in (
            dict(turn=(0.0, 0.0, 0.0, 0.0), pos=(1.0, 0.0, 0.0), twice=2.0),
            dict(turn=(0.0, 0.0, 0.0, 0.0), pos=(0.0, 0.0, 0.0), twice=0.0),
            dict(turn=(0.5, 0.0, 0.0, 0.0), pos=(0.0, 0.0, 0.0), twice=2.0),
        ):
            with self.subTest(kwargs=kwargs):
                z_bad = Zone(_zero_joint_in_zone(base_zone, MW2, 3, **kwargs), MW2)
                (p_bad,) = list(z_bad.models())
                with self.assertRaisesRegex(ConversionError, "not turned like a joint"):
                    ZoneModelReader(z_bad, p_bad).read()


class SharedSurfaceSetTest(unittest.TestCase):
    def _build_shared_set_zone(self, form, drop_first: bool = False) -> bytes:
        first = _make_model("first", 1, [Material("mc/first_m0", {Material.COLOUR: "f0_c"}),
                                         Material("mc/first_m1", {Material.COLOUR: "f1_c"})])
        second_mats = [Material("mc/second_m0", {Material.COLOUR: "s0_c"}),
                       Material("mc/second_m1", {Material.COLOUR: "s1_c"})]
        ff = TestFastFile(form, [b.name for b in first.skeleton.bones])
        ff.add_model(first)
        # Capture the exact XModelSurfs kept-pointer slot address of `first`'s LOD0.
        first_zone = Zone(ff.zone(), form)
        (first_place,) = list(first_zone.models())
        first_reader = ZoneModelReader(first_zone, first_place)
        ss_parts = [p for p in first_reader.parts if isinstance(p.kind, tuple) and p.kind[0] == "surface_set"]
        self.assertTrue(ss_parts)
        near_step = ss_parts[0].step
        # Compute memory address of the first model's LOD0 kept slot from TestFastFile's lists block.
        # Add second model reusing first's surface_set pointer while carrying its own materials.
        first_raw = ff.zone()
        z_reader = Zone(first_raw, form)
        lists_size = z_reader.block_sizes[form.blocks.lists]
        # Start of `first`'s lists data in memory is right after the joint names list.
        # Build second model directly using TestFastFile internals.
        names_end = len(ff._list_of_names())
        plan = first_reader.plans[form.blocks.lists]
        set_addr = (form.blocks.lists << ff._address_bits | plan.addresses(names_end)[near_step]) + 1
        second = Model("second", first.skeleton, first.meshes, second_mats)
        meshes = [m for d in (second.meshes, [ff._seen_from_afar(second.meshes[0])]) for m in d]
        roots = sum(b.parent == Bone.NO_PARENT for b in second.skeleton.bones)
        joints = ff._joint_lists(second)
        materials = [second.materials[m.material] for m in meshes]
        ff._data += ff._struct(
            form.model, name=ff.FOLLOWS, joints=len(second.skeleton), roots=roots, surfaces=len(meshes),
            joint_parts=tuple(ff._pointer(one) for one in joints), surfaces_part=ff.FOLLOWS,
            materials_part=ff.FOLLOWS, near_surfaces=(len(second.meshes), 0),
            distances=[dict(surfaces=len(second.meshes), set_part=set_addr),
                       dict(surfaces=1, set_part=ff.FOLLOWS_AND_IS_KEPT)])
        ff._put(second.name.encode() + b"\0")
        for one in joints:
            if one is not None and one not in ff._address:
                ff._write(one)
        ff._write_list_of_materials(materials, None)
        ff._write_set("second_lod1", [ff._seen_from_afar(second.meshes[0])], False)
        raw = ff.zone()
        if drop_first:
            raw = raw.replace(b"first\0", b"\1\2\3\4\5\0", 1)
        return ff._numbers("I", form.version) + raw

    def test_shared_surface_set_keeps_model_and_materials_in_mw2_and_mw3(self):
        for form in (MW2, MW3):
            with self.subTest(form.game):
                packed_body = self._build_shared_set_zone(form)
                version_bytes, zone_bytes = packed_body[:4], packed_body[4:]
                file_bytes = b"IWffu100" + version_bytes + TestFastFile.DATE + zlib.compress(zone_bytes, 1)
                found = _read_zone(file_bytes)
                self.assertIn("second", found)
                self.assertEqual([m.name for m in found["second"].materials], ["mc/second_m0", "mc/second_m1"])
                self.assertTrue(all(m.is_known for m in found["second"].materials))

    def test_shared_surface_set_without_owner_still_preserves_materials(self):
        packed_body = self._build_shared_set_zone(MW2, drop_first=True)
        version_bytes, zone_bytes = packed_body[:4], packed_body[4:]
        file_bytes = b"IWffu100" + version_bytes + TestFastFile.DATE + zlib.compress(zone_bytes, 1)
        found = _read_zone(file_bytes)
        self.assertEqual(list(found), ["second"])
        self.assertFalse(found["second"].has_all_numbers)
        self.assertEqual([m.name for m in found["second"].materials], ["mc/second_m0", "mc/second_m1"])
        with self.assertRaisesRegex(ConversionError, "an earlier model's, and that one was not found"):
            found["second"].read()

    def test_unresolved_shared_set_copy_is_dropped_when_complete_copy_exists(self):
        from c3w.converters.models.fast_files.fast_file_models import FastFileModels
        from c3w.converters.sources.source_index import SourceIndex

        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            # a.ff has `second` with unresolved shared surface_set (shape=()).
            bad_body = self._build_shared_set_zone(MW2, drop_first=True)
            bad_ff = b"IWffu100" + bad_body[:4] + TestFastFile.DATE + zlib.compress(bad_body[4:], 1)
            (folder / "a.ff").write_bytes(bad_ff)
            # b.ff has `second` complete.
            good_model = _make_model("second", 1, [Material("mc/second_m0", {Material.COLOUR: "s0_c"}),
                                                   Material("mc/second_m1", {Material.COLOUR: "s1_c"})])
            ff = TestFastFile(MW2, [b.name for b in good_model.skeleton.bones])
            ff.add_model(good_model)
            (folder / "b.ff").write_bytes(ff.file())

            index = SourceIndex([folder], FastFileModels.wants)
            models = FastFileModels(index)
            found = []
            for sf in models.files:
                found.extend(models.in_file(sf, lambda name: name == "second"))
            found.extend(models.the_rest())
            self.assertEqual(len(found), 1)
            self.assertEqual(len(found[0].read().meshes), len(good_model.meshes))


class UniqueListAndCertaintyTest(unittest.TestCase):
    def test_unique_triangles_list_with_wider_slack_is_resolved(self):
        first = _make_model("supplier", 1)
        second = Model("consumer", first.skeleton, first.meshes, first.materials)
        ff = TestFastFile(COD4, [b.name for b in first.skeleton.bones])
        ff.add_model(first)
        # Small non-memory padding widens [lowest, highest] past best.certain while keeping one unique supplier.
        ff.add_something_else(128, in_memory=False)
        ff.add_model(second)
        found = _read_zone(ff.file())
        self.assertTrue(found["consumer"].has_all_numbers)
        self.assertEqual(len(found["consumer"].read().meshes), len(first.meshes))

    def test_identical_early_props_do_not_steal_later_addresses(self):
        props = [_make_model(f"prop_{i}", 10 + i, bone_count=1) for i in range(6)]
        late = Model("late_prop", props[-1].skeleton, props[-1].meshes, props[-1].materials)
        ff = TestFastFile(MW2, [b.name for b in props[0].skeleton.bones])
        for i, p in enumerate(props):
            ff.add_something_else(20_000)
            ff.add_something_else(400, in_memory=True)
            ff.add_model(p)
        ff.add_model(late)
        found = _read_zone(ff.file())
        self.assertIn("late_prop", found)
        self.assertTrue(all(m.name for m in found["late_prop"].materials))


class FastFileEdgeCaseTest(unittest.TestCase):
    def test_encrypted_or_unsigned_iwff0100_and_truncated_files_fail_cleanly(self):
        finder = FormatFinder()
        cases = [
            ("empty.ff", b""),
            ("tiny.ff", b"IWff0100\x3f\x01"),
            ("short_signed.ff", b"IWff0100" + struct.pack("<I", 276) + TestFastFile.DATE + b"IWffs100" + b"\0" * 100),
            ("custom_encrypted.ff", b"IWff0100" + struct.pack("<I", 319) + TestFastFile.DATE + bytes(range(256)) * 16),
            ("shader_only_unknown.ff", b"IWffu100" + struct.pack("<I", 277) + TestFastFile.DATE + zlib.compress(b"\0" * 64)),
        ]
        for name, data in cases:
            with self.subTest(name=name):
                sf = SourceFile(name, len(data), lambda d=data: d, lambda n, d=data: d[:n])
                with self.assertRaises(ConversionError):
                    finder.open(sf)

    def test_disguised_jpg_and_corrupt_archive_alongside_valid_game(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = root / "cod4_copy"
            out = root / "out"
            (game / "iw3mp.exe").parent.mkdir(parents=True)
            (game / "iw3mp.exe").write_bytes(b"")

            # Case-mixed Linux paths: Main/, zone/English/
            skin = Material("mc/skin", {Material.COLOUR: "hands_c"})
            arms = TestArms().model("viewhands_test", [skin])
            ff = TestFastFile(COD4, [b.name for b in arms.skeleton.bones])
            ff.add_model(arms)
            (game / "zone" / "English").mkdir(parents=True)
            (game / "zone" / "English" / "test.ff").write_bytes(ff.file())
            (game / "zone" / "English" / "broken.ff").write_bytes(b"IWff0100" + struct.pack("<I", 360) + b"\x99" * 64)

            pic = TestIwi.file(13, 1, 4, 4, [TestPixels.rgba(4, 4)])
            camo = TestIwi.file(5, 11, 16, 16, [TestPixels.colour_blocks(16, 16, 8)])
            TestFirstGames.put(game, [("Main/iw_00.iwd", {
                "Images/hands_c.iwi": pic,
                "Images/weapon_camo_gold_c.iwi": camo,
                "Images/fake_png.png": b"\xff\xd8\xff\xe0" + bytes(64),
            })])
            (game / "Main" / "corrupt.iwd").write_bytes(b"not a zip at all")

            logs = []
            gr = GloveConverter(ArmsLibrary.in_game_folder(out)).convert([game], Take.NAMED, say=logs.append)
            cr = CamoConverter(CamoLibrary.in_game_folder(out)).convert([game], Take.FITTING, say=logs.append)
            self.assertEqual(len(gr.stored), 1, logs)
            self.assertEqual(len(cr.stored), 1, logs)
            self.assertTrue(any("corrupt.iwd" in w or "broken.ff" in w for w, _ in gr.not_read), gr.not_read)

            with self.assertRaisesRegex(ConversionError, "whatever its name says, a .jpg picture"):
                PictureReader().read(b"\xff\xd8\xff\xe0" + bytes(64))


class QuickExtractEdgeCaseTest(unittest.TestCase):
    def test_stray_exe_does_not_hide_nested_games_and_symlinks_dedup(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            out = root / "game"
            pack = root / "pack"
            pack.mkdir()
            (pack / "random_installer.exe").write_bytes(b"MZ")
            cod4 = pack / "cod4_install"
            cod4.mkdir()
            (cod4 / "iw3mp.exe").write_bytes(b"")
            bo4 = pack / "bo4_install"
            bo4.mkdir()
            (bo4 / "BlackOps4.exe").write_bytes(b"")
            bo2 = pack / "bo2_install"
            bo2.mkdir()
            (bo2 / "t6mp.exe").write_bytes(b"")
            # Symlink duplicate of cod4_install.
            try:
                os.symlink(cod4, pack / "cod4_link")
            except OSError:
                pass
            # Loose export folder with no exe/zone/main.
            loose = root / "loose_camo_dir"
            loose.mkdir()
            (loose / "camo_test_c.png").write_bytes(TestPng.of_pixels(16, 16))
            # Empty folder and missing path.
            empty = root / "empty_dir"
            empty.mkdir()
            missing = root / "does_not_exist"

            items = QuickExtract(out).discover([pack, cod4, loose, empty, missing])
            by_name = {}
            for item in items:
                by_name.setdefault(Path(item.path).name, []).append(item)
            self.assertEqual(len(by_name["cod4_install"]), 1)
            self.assertEqual(by_name["cod4_install"][0].action, "extract")
            self.assertEqual(by_name["bo2_install"][0].action, "extract")
            self.assertEqual(by_name["bo4_install"][0].action, "skip")
            self.assertEqual(by_name["loose_camo_dir"][0].action, "extract")
            self.assertEqual(by_name["empty_dir"][0].action, "extract")
            self.assertEqual(by_name["does_not_exist"][0].action, "skip")
            self.assertNotIn("pack", by_name)

    def test_duplicate_isos_and_broken_symlink_handled_cleanly(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            out = root / "game"
            src = root / "isos"
            (src / "a").mkdir(parents=True)
            (src / "b").mkdir(parents=True)
            mw2_bytes = MadeUpXboxDisc({"default.xex": made_up_xex(made_up_title(0x41560817, 1, 1, 1, 1))}).data
            (src / "a" / "mw2.iso").write_bytes(mw2_bytes)
            (src / "b" / "mw2_renamed_copy.iso").write_bytes(mw2_bytes)
            try:
                os.symlink(src / "missing_target.iso", src / "broken.iso")
            except OSError:
                pass
            with zipfile.ZipFile(src / "bad.zip", "w") as zf:
                zf.writestr("notes.txt", "hello")
            (src / "corrupt.zip").write_bytes(b"not a zip")

            items = QuickExtract(out).discover([src])
            actions = {Path(i.path).name: i.action for i in items}
            self.assertEqual(actions["mw2.iso"], "extract")
            self.assertEqual(actions["mw2_renamed_copy.iso"], "skip")
            if "broken.iso" in actions:
                self.assertEqual(actions["broken.iso"], "skip")
            # Does not crash on corrupt/non-STFS zip.
            self.assertIn("corrupt.zip", actions)


if __name__ == "__main__":
    unittest.main()
