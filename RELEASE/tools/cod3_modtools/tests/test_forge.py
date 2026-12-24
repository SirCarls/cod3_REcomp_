"""Tests for Halo 3-style Forge system: Palette, Budgets, Monitor grab/drop, Magnets, Scripts & Linker."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cod3_modtools.__main__ import main as cli_main
from cod3_modtools.compilers.linker import link_project
from cod3_modtools.compilers.map_format import MapBrush, MapEntity, RadiantMap, compile_map_geometry
from cod3_modtools.forge.engine import ForgeSession
from cod3_modtools.forge.palette import FORGE_CATEGORIES, PALETTE_BY_ID, get_palette_items
from cod3_modtools.forge.scriptgen import generate_forge_c3s
from cod3_modtools.paths import ModWorkspacePaths
from cod3_modtools.project import create_project
from cod3_modtools.script_lang import compile_c3s


class TestHalo3ForgeSystem(unittest.TestCase):
    def test_palette_categories_and_budgets(self) -> None:
        self.assertGreaterEqual(len(PALETTE_BY_ID), 25)
        for cat in FORGE_CATEGORIES:
            self.assertGreater(len(get_palette_items(cat)), 0)

        sess = ForgeSession()
        # Verify tank cap (max_allowed == 2)
        sess.spawn_from_palette("veh_tank", (0.0, 0.0, 32.0), grab=False)
        sess.spawn_from_palette("veh_tank", (200.0, 0.0, 32.0), grab=False)
        ok, msg = sess.can_spawn("veh_tank")
        self.assertFalse(ok)
        self.assertIn("Maximum", msg)

        rep = sess.compute_budget()
        self.assertEqual(rep.vehicle_count, 2)
        self.assertEqual(rep.total_points, 320)
        self.assertFalse(rep.over_budget)

    def test_monitor_grab_carry_precision_rotate_clone_and_delete(self) -> None:
        sess = ForgeSession()
        obj = sess.spawn_from_palette("block_1x1", (100.0, 0.0, 64.0), yaw_deg=12.0, grab=False)
        # Angle snap default 45 deg -> 0.0
        self.assertAlmostEqual(obj.angles[1], 0.0)

        # Ray from origin looking down +X hits block_1x1
        hit = sess.grab_under_ray((0.0, 0.0, 64.0), (1.0, 0.0, 0.0))
        self.assertIsNotNone(hit)
        self.assertEqual(hit.object_id, obj.object_id)

        sess.update_held_from_camera((0.0, 0.0, 64.0), (0.0, 1.0, 0.0))
        self.assertAlmostEqual(obj.origin[1], sess.carry_distance, places=3)

        sess.rotate_held(dyaw=45.0)
        self.assertAlmostEqual(obj.angles[1], 45.0)

        sess.precision_mode = True
        self.assertAlmostEqual(sess.speed_scale(), 0.2)

        clone = sess.clone_selected()
        self.assertIsNotNone(clone)
        self.assertEqual(len(sess.objects), 2)

        removed = sess.delete_all_of_palette("block_1x1")
        self.assertEqual(removed, 2)
        self.assertEqual(len(sess.objects), 0)

    def test_normal_gravity_drop_and_magnet_snap(self) -> None:
        sess = ForgeSession()
        sess.angle_snap_deg = 90.0
        floor = [((-512.0, -512.0, -32.0), (512.0, 512.0, 0.0))]

        # Place first wall cleanly at x=[0, 192] (half-extents 96x16x64)
        w1 = sess.spawn_from_palette("wall_single", (96.0, 0.0, 150.0), yaw_deg=0.0, grab=True)
        w1.physics_mode = "normal"
        sess.drop_held(world_aabbs=floor)
        # Dropped onto Z=0 floor flush
        self.assertAlmostEqual(w1.origin[2], 0.0, places=2)

        # Place second wall slightly off X=288 edge (offset by +8 units) -> magnet snaps flush to w1!
        w2 = sess.spawn_from_palette("wall_single", (296.0, 0.0, 100.0), yaw_deg=0.0, grab=True)
        w2.physics_mode = "normal"
        sess.magnet_snap = True
        sess.drop_held(world_aabbs=floor)
        self.assertAlmostEqual(w2.origin[0], 288.0, places=2)
        self.assertAlmostEqual(w2.origin[2], 0.0, places=2)

    def test_forge_objects_compile_to_csg_scnb_c3s_and_linker(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=root / "ws")
            proj = create_project(ws, mod_id="mp_forge_arena", display_name="Forge Arena", kind="mp_map")
            map_path = proj.root / "map_source" / "mp_forge_arena.c3map"
            rmap = RadiantMap.load_c3map(map_path)

            sess = ForgeSession()
            sess.objects = rmap.forge_objects
            sess.spawn_from_palette("bunker_box", (0.0, 220.0, 0.0), yaw_deg=0.0, grab=False)
            sess.spawn_from_palette("wep_bazooka", (0.0, 220.0, 20.0), yaw_deg=0.0, grab=False)
            t1 = sess.spawn_from_palette("gad_tele_send", (-220.0, 0.0, 16.0), grab=False)
            t2 = sess.spawn_from_palette("gad_tele_recv", (220.0, 0.0, 16.0), grab=False)
            t1.channel = 3
            t2.channel = 3
            sess.spawn_from_palette("gad_mancannon", (0.0, -220.0, 16.0), grab=False)

            rmap.forge_objects = list(sess.objects)
            rmap.save_c3map(map_path)

            # Verify c3map roundtrip, CSG expansion & c3s teleporter/mancannon script compile
            reloaded = RadiantMap.load_c3map(map_path)
            self.assertEqual(len(reloaded.forge_objects), 5)
            surfs, c3world = compile_map_geometry(reloaded)
            self.assertGreater(len(c3world["collision_brushes"]), len(reloaded.brushes))
            self.assertGreater(len(surfs), 0)

            forge_c3s = generate_forge_c3s("mp_forge_arena", reloaded.forge_objects)
            self.assertIn("teleport_player", forge_c3s)
            self.assertIn("Forge Boost!", forge_c3s)
            ir = compile_c3s(forge_c3s, "forge_mp_forge_arena")
            self.assertEqual(ir["format"], "cod3_c3sir_v1")

            # Link end-to-end
            rep = link_project(proj)
            self.assertEqual(rep.forge_objects_count, 5)
            self.assertIn("scripts/forge_mp_forge_arena.c3sir", rep.files_built)
            mod_json = json.loads((rep.output_dir / "mod.json").read_text(encoding="utf-8"))
            self.assertIn("scripts/forge_mp_forge_arena.c3sir", mod_json["scripts"])
            self.assertEqual(mod_json["forge_objects_count"], 5)

            # CLI forge-budget smoke test
            self.assertEqual(cli_main(["forge-budget", str(map_path)]), 0)


if __name__ == "__main__":
    unittest.main()
