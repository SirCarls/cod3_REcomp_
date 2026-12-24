"""Tests for user-friendly GUI helpers (live map ID validation, palette search, starter arena)."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cod3_modtools.compilers.map_format import RadiantMap
from cod3_modtools.gui.editor_controller import RadiantDocumentController
from cod3_modtools.gui.forge_panels import describe_palette_item, filter_palette_items
from cod3_modtools.gui.map_dialogs import validate_map_id
from cod3_modtools.gui.viewport3d import _material_rgb
from cod3_modtools.maps.variant_builder import MapVariantService
from cod3_modtools.paths import ModWorkspacePaths


class TestGuiHelpersAndUx(unittest.TestCase):
    def test_document_controller_csg_symmetry_telepair_and_resize(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=Path(td) / "ws")
            proj = MapVariantService.create_blank_project(ws, map_id="mp_ctrl_test", display_name="Ctrl Test", mode="mp")
            ctrl = RadiantDocumentController(proj, workspace=ws)

            # 1. Add box, resize in 2D XY ortho via corner handle, and hollow into 6 walls
            box = ctrl.add_box()
            orig_max_x = box.bounds[1][0]
            self.assertTrue(ctrl.resize_brush_in_ortho("xy", "u1v1", 64.0, 32.0))
            self.assertAlmostEqual(box.bounds[1][0], orig_max_x + 64.0)
            shells = ctrl.hollow_selected()
            self.assertEqual(len(shells), 6)

            # 2. Mirror brush cleanly across origin & undo/redo
            res = ctrl.mirror_selected_symmetry()
            self.assertIsNotNone(res)
            self.assertEqual(res[0], "brush")
            self.assertTrue(ctrl.undo())
            self.assertTrue(ctrl.redo())

            # 3. Auto-paired teleporters get consecutive channels
            s1, r1, ch1 = ctrl.spawn_teleporter_pair()
            s2, r2, ch2 = ctrl.spawn_teleporter_pair()
            self.assertEqual(ch1, 1)
            self.assertEqual(ch2, 2)
            self.assertEqual(s1.channel, r1.channel)
            self.assertEqual(s2.channel, r2.channel)

            # 4. Symmetry mirror on Forge object flips coordinates, yaw & allies <-> axis
            fobj = ctrl.spawn_forge_item("spn_allies", grab=False)
            fobj.origin = (-256.0, -128.0, 16.0)
            fobj.angles = (0.0, 45.0, 0.0)
            fobj.team = "allies"
            m_res = ctrl.mirror_selected_symmetry()
            self.assertIsNotNone(m_res)
            mir = ctrl.forge.get_object(m_res[1])
            self.assertEqual(mir.origin, (256.0, 128.0, 16.0))
            self.assertEqual(mir.angles[1], 225.0)
            self.assertEqual(mir.team, "axis")

            # 5. Save & reload .c3map cleanly
            ctrl.save_map()
            reloaded = RadiantMap.load_c3map(ctrl.map_path)
            self.assertEqual(len(reloaded.forge_objects), len(ctrl.rmap.forge_objects))
            self.assertTrue(ctrl.audit().playable)

    def test_validate_map_id_live_rules(self) -> None:
        ok, _ = validate_map_id("mp_merv_forged", base_map_id="mp_merv")
        self.assertTrue(ok)

        bad_empty, msg_empty = validate_map_id("")
        self.assertFalse(bad_empty)
        self.assertIn("Enter a map ID", msg_empty)

        bad_chars, _ = validate_map_id("mp-merv v2")
        self.assertFalse(bad_chars)

        bad_same, msg_same = validate_map_id("ederdam", base_map_id="ederdam")
        self.assertFalse(bad_same)
        self.assertIn("separate ID", msg_same)

    def test_palette_search_and_item_descriptions(self) -> None:
        teles = filter_palette_items("All", "teleporter")
        self.assertGreaterEqual(len(teles), 3)
        self.assertTrue(all("teleporter" in it.display_name.lower() for it in teles))

        weapons = filter_palette_items("Weapons", "garand")
        self.assertEqual([w.item_id for w in weapons], ["wep_garand"])

        desc = describe_palette_item("gad_tele_send")
        self.assertIn("Teleporter Channel", desc)
        self.assertIn("Structures", describe_palette_item("watchtower"))
        self.assertNotEqual(_material_rgb("forge_wood_mat"), _material_rgb("forge_concrete_mat"))

    def test_blank_starter_cover_arena_creation(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=Path(td) / "ws")
            proj = MapVariantService.create_blank_project(
                ws,
                map_id="mp_blank_arena",
                display_name="Blank Arena Starter",
                mode="mp",
                starter_cover=True,
            )
            rmap = RadiantMap.load_c3map(proj.root / "map_source" / "mp_blank_arena.c3map")
            self.assertGreaterEqual(len(rmap.forge_objects), 4)
            pids = {o.palette_id for o in rmap.forge_objects}
            self.assertIn("bunker_box", pids)
            self.assertIn("platform_4x4", pids)


if __name__ == "__main__":
    unittest.main()
