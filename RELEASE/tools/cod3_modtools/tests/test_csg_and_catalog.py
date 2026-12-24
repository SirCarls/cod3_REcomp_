"""Tests for Radiant CSG tools, MapPlayabilityAuditor, real CoD3 layout discovery & Forge upgrades."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cod3_modtools.compilers.csg_tools import BrushCsgOperations, BrushFactory, MapPlayabilityAuditor
from cod3_modtools.compilers.linker import link_project
from cod3_modtools.compilers.map_format import MapBrush, MapEntity, RadiantMap, triangulate_brush
from cod3_modtools.forge.engine import ForgeSession
from cod3_modtools.forge.scriptgen import generate_forge_c3s
from cod3_modtools.maps.catalog import StockMapCatalog
from cod3_modtools.paths import ModWorkspacePaths
from cod3_modtools.project import create_project


class TestCsgAndRealCoD3Layouts(unittest.TestCase):
    def test_csg_primitives_hollow_carve_and_rotate(self) -> None:
        rmap = RadiantMap(name="csg_box_test", display_name="CSG Test", mode="mp")
        ramp = BrushFactory.make_wedge_ramp(rmap.next_brush_id(), "ramp_1", "mat", (0, 0, 0), (128, 64, 64), axis="+x")
        tris_ramp = triangulate_brush(ramp)
        self.assertGreaterEqual(len(tris_ramp), 5)

        pillar = BrushFactory.make_cylinder_prism(rmap.next_brush_id(), "pillar_1", "mat", (0.0, 0.0), 0.0, 128.0, 32.0, sides=8)
        tris_pillar = triangulate_brush(pillar)
        self.assertGreaterEqual(len(tris_pillar), 8)

        stairs = BrushFactory.make_staircase(rmap.next_brush_id, "stairs", "mat", (0.0, 0.0, 0.0), steps=5)
        self.assertEqual(len(stairs), 5)

        # CSG Hollow splits solid room box into 6 walls
        solid_room = BrushFactory.make_box(rmap.next_brush_id(), "room", "mat", (-256, -256, 0), (256, 256, 192))
        shells = BrushCsgOperations.hollow_brush(solid_room, rmap.next_brush_id, wall_thickness=16.0)
        self.assertEqual(len(shells), 6)

        # CSG Carve punches a doorway cleanly through a wall into 3 side/lintel pieces
        wall = BrushFactory.make_box(rmap.next_brush_id(), "wall", "mat", (-128, -16, 0), (128, 16, 128))
        carved = BrushCsgOperations.carve_subtract(wall, ((-32, -32, 0), (32, 32, 96)), rmap.next_brush_id)
        self.assertEqual(len(carved), 3)

        self.assertTrue(BrushCsgOperations.resize_brush(carved[0], axis=2, side=1, delta=32.0))
        self.assertTrue(BrushCsgOperations.rotate_brush_z90(carved[0]))

    def test_playability_auditor_and_forge_beam_upgrades(self) -> None:
        rmap = RadiantMap(name="audit_map", display_name="Audit Map", mode="mp")
        rmap.entities = [MapEntity(1, "worldspawn"), MapEntity(2, "spawn_tdm_allies")]
        bad_rep = MapPlayabilityAuditor.audit(rmap, ("tdm", "ctf"))
        self.assertFalse(bad_rep.playable)
        self.assertTrue(any("spawn_tdm_axis" in e for e in bad_rep.errors))

        rmap.brushes.append(BrushFactory.make_box(1, "floor", "mat", (-512, -512, -16), (512, 512, 0)))
        rmap.entities.append(MapEntity(3, "spawn_tdm_axis"))
        good_rep = MapPlayabilityAuditor.audit(rmap, ("tdm",))
        self.assertTrue(good_rep.playable)

        # Test ForgeSession carry distance adjust, upright reset, brush raycast, and scriptgen
        forge = ForgeSession()
        obj = forge.spawn_from_palette("watchtower", (240.0, 0.0, 64.0), grab=True)
        dist_before = forge.carry_distance
        forge.adjust_carry_distance(80.0, (0.0, 0.0, 64.0), (1.0, 0.0, 0.0))
        self.assertAlmostEqual(forge.carry_distance, dist_before + 80.0)
        obj.angles = (25.0, 47.0, 15.0)
        forge.reset_selected_upright()
        self.assertEqual(obj.angles[0], 0.0)
        self.assertEqual(obj.angles[2], 0.0)
        self.assertAlmostEqual(obj.angles[1], 45.0)

        hit_bid = forge.pick_brush_under_ray(
            [(42, (-64.0, -64.0, 0.0), (64.0, 64.0, 128.0))],
            (-200.0, 0.0, 64.0),
            (1.0, 0.0, 0.0),
        )
        self.assertEqual(hit_bid, 42)

        pad = forge.spawn_from_palette("gad_mancannon", (0.0, 0.0, 0.0), grab=False)
        kz = forge.spawn_from_palette("gad_kill_zone", (500.0, 0.0, -64.0), grab=False)
        c3s = generate_forge_c3s("audit_map", forge.objects)
        self.assertIn(f"forge_pad_{pad.object_id}", c3s)
        self.assertIn("launch_player", c3s)
        self.assertIn(f"forge_kill_{kz.object_id}", c3s)
        self.assertIn("damage_player", c3s)

    def test_real_extracted_cod3_disc_layout_discovery_and_forge_layout_json(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            game_dir = root / "cod3_disc"
            # Mimic real europe_fr_es_it.tsv disc layout: mp/ederdam/ederdam.cod + zone/loadscr files, sp/chambois/chambois.cod
            (game_dir / "mp" / "ederdam").mkdir(parents=True)
            (game_dir / "mp" / "ederdam" / "ederdam.cod").write_bytes(b"FAKE_EDER")
            (game_dir / "mp" / "ederdam" / "zn01.cod").write_bytes(b"ZONE")
            (game_dir / "mp" / "ederdam" / "loadscr.cod").write_bytes(b"LOAD")
            (game_dir / "sp" / "chambois").mkdir(parents=True)
            (game_dir / "sp" / "chambois" / "chambois.cod").write_bytes(b"FAKE_CHAMB")

            found = StockMapCatalog.discover_from_game_dir(game_dir)
            by_id = {x.map_id: x for x in found}
            self.assertIn("ederdam", by_id)
            self.assertIn("chambois", by_id)
            self.assertNotIn("zn01", by_id)
            self.assertNotIn("loadscr", by_id)
            self.assertEqual(by_id["ederdam"].mode, "mp")
            self.assertEqual(by_id["chambois"].mode, "sp")
            self.assertIsNotNone(StockMapCatalog.find_base_cod(game_dir, "ederdam"))

            # Verify linker emits cod3_forge_layout_v1 JSON & registers addon in userdata/mods_active.json
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=root / "ws")
            proj = create_project(ws, mod_id="mp_layout_test", display_name="Layout Test", kind="mp_map")
            rep = link_project(
                proj,
                install_addons_dir=game_dir / "userdata" / "addons",
                install_user_textures_dir=game_dir / "userdata" / "user_textures",
            )
            flayout = rep.output_dir / "forge_layout.json"
            self.assertTrue(flayout.is_file())
            data = json.loads(flayout.read_text(encoding="utf-8"))
            self.assertEqual(data["format"], "cod3_forge_layout_v1")
            self.assertEqual(data["map_id"], "mp_layout_test")
            reg = json.loads((game_dir / "userdata" / "mods_active.json").read_text(encoding="utf-8"))
            self.assertTrue(any(item["id"] == "mp_layout_test" for item in reg["active_mods"]))


if __name__ == "__main__":
    unittest.main()
