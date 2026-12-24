"""Tests for OOP Forge models/physics, Blank Maps, Base-Map Variants (mp_merv/ederdam), Save-As & CLI."""
from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cod3_modtools.__main__ import main as cli_main
from cod3_modtools.archive_bridge import cod3_fourcc, load_apkf, load_kapf
from cod3_modtools.compilers.cfgs import CfgsBank, build_cfgs
from cod3_modtools.compilers.map_format import MapEntity, RadiantMap
from cod3_modtools.compilers.scnb import SceneEntity, build_scnb
from cod3_modtools.forge.engine import ForgeSession
from cod3_modtools.forge.models import ForgeObject, Transform3D
from cod3_modtools.forge.physics import ForgeBudgetCalculator, ForgePhysicsSolver, ForgeRaycaster
from cod3_modtools.maps.catalog import StockMapCatalog
from cod3_modtools.maps.variant_builder import CodArchiveSceneExtractor, MapVariantService
from cod3_modtools.paths import ModWorkspacePaths, PathSafetyError


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _write_synthetic_stock_cod(cod_path: Path, map_id: str, entities: list[SceneEntity], cfg_key: str) -> None:
    cod_path.parent.mkdir(parents=True, exist_ok=True)
    kapf = load_kapf()
    apkf = load_apkf()
    chunk = apkf.new(areas=2)
    scnb_type = chunk.add_type(cod3_fourcc("SCNB"), 1, 1, [16])
    cfgs_type = chunk.add_type(0xBA3C96CB, 1, 1, [16])

    chunk.add_item(scnb_type, f"{map_id}.scnb", build_scnb(entities))
    bank = CfgsBank()
    bank.upsert(cfg_key, {"weaponType": "bullet", "damage": "40", "damageMP": "35"})
    chunk.add_item(cfgs_type, f"{map_id}.cfgstrb", build_cfgs(bank))

    apkf_bytes = apkf.build(chunk)
    arc = kapf.Archive(
        sections=[
            kapf.Section(
                name="",
                chunks=[kapf.Chunk(data=apkf_bytes, slot=max(0x40000, len(apkf_bytes) + 0x1000), flags=0x82)],
            )
        ],
        builder="COD3_STOCK_SYNTH",
        align=kapf.SMALL_ALIGN,
    )
    kapf.write(arc, str(cod_path))


class TestMapVariantsAndOopForge(unittest.TestCase):
    def test_oop_forge_models_raycaster_solver_and_budget(self) -> None:
        t = Transform3D(origin=(13.0, 29.0, 5.0), angles=(0.0, 90.0, 0.0))
        t.snap_origin(16.0)
        self.assertEqual(t.origin, (16.0, 32.0, 0.0))

        obj = ForgeObject(object_id=1, palette_id="block_1x1", origin=(200.0, 0.0, 96.0), physics_mode="normal")
        self.assertEqual(obj.rules().physics_mode, "normal")

        hit = ForgeRaycaster.pick_nearest([obj], (0.0, 0.0, 96.0), (1.0, 0.0, 0.0))
        self.assertIsNotNone(hit)
        self.assertEqual(hit.object_id, 1)

        solver = ForgePhysicsSolver(magnet_threshold=18.0)
        solver.drop_to_surface(obj, [obj], [((-500.0, -500.0, -16.0), (500.0, 500.0, 0.0))])
        self.assertGreaterEqual(obj.origin[2], 0.0)

        budget = ForgeBudgetCalculator()
        rep = budget.evaluate([obj], extra_brush_count=2)
        self.assertEqual(rep.entity_count, 1)
        self.assertEqual(rep.total_objects, 3)

    def test_blank_and_variant_maps_with_readonly_stock_archives_and_save_as(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=root / "ws")
            game_dir = root / "cod3_game"

            merv_cod = game_dir / "assets" / "mp" / "mp_merv" / "mp_merv.cod"
            eder_cod = game_dir / "assets" / "sp" / "ederdam" / "ederdam.cod"
            _write_synthetic_stock_cod(
                merv_cod,
                "mp_merv",
                [
                    SceneEntity("worldspawn", kv={"message": "Merville Battery"}),
                    SceneEntity("spawn_tdm_allies", origin=(-320.0, 64.0, 16.0), angles=(0.0, 0.0, 0.0)),
                    SceneEntity("spawn_tdm_axis", origin=(320.0, -64.0, 16.0), angles=(0.0, 180.0, 0.0)),
                ],
                "WEAPONFILE:mp_garand",
            )
            merv_zn01 = merv_cod.parent / "zn01.cod"
            _write_synthetic_stock_cod(
                merv_zn01,
                "zn01",
                [SceneEntity("spawn_dm", origin=(480.0, -240.0, 32.0), angles=(0.0, 0.0, 0.0))],
                "WEAPONFILE:mp_bar",
            )
            _write_synthetic_stock_cod(
                eder_cod,
                "ederdam",
                [
                    SceneEntity("worldspawn", kv={"message": "Eder Dam"}),
                    SceneEntity("info_player_start", origin=(120.0, 240.0, 64.0), angles=(0.0, 90.0, 0.0)),
                ],
                "WEAPONFILE:enfield",
            )

            merv_sha_before = _sha256(merv_cod)
            zn01_sha_before = _sha256(merv_zn01)
            eder_sha_before = _sha256(eder_cod)

            discovered = StockMapCatalog.discover_from_game_dir(game_dir)
            ids = {d.map_id: d for d in discovered}
            self.assertIn("mp_merv", ids)
            self.assertIn("ederdam", ids)
            self.assertNotIn("zn01", ids)
            self.assertEqual(ids["mp_merv"].mode, "mp")
            self.assertEqual(ids["ederdam"].mode, "sp")

            ents, cfgs, _bounds = CodArchiveSceneExtractor.extract_entities_and_bounds(merv_cod)
            self.assertTrue(any(e.classname == "spawn_tdm_allies" for e in ents))
            self.assertTrue(any(e.classname == "spawn_dm" for e in ents))
            self.assertIn("WEAPONFILE:mp_garand", cfgs)
            self.assertEqual(_sha256(merv_zn01), zn01_sha_before)

            # Reject overwriting base map with identical ID
            with self.assertRaises(PathSafetyError):
                MapVariantService.create_variant_project(
                    ws, new_map_id="mp_merv", display_name="Bad", base_map_id="mp_merv", game_dir=game_dir
                )

            # 1. Create blank MP map
            blank_proj = MapVariantService.create_blank_project(
                ws, map_id="mp_blank_box", display_name="Blank Box Arena", mode="mp"
            )
            self.assertEqual(blank_proj.validate(), [])
            blank_map = RadiantMap.load_c3map(blank_proj.root / "map_source" / "mp_blank_box.c3map")
            self.assertEqual(blank_map.base_map, "")
            self.assertEqual(blank_map.mode, "mp")

            # 2. Create MP variant from mp_merv + add Forge objects + Save As separate playable map
            merv_var = MapVariantService.create_variant_project(
                ws,
                new_map_id="mp_merv_forged",
                display_name="Merville Battery (Forged)",
                base_map_id="mp_merv",
                mode="mp",
                game_dir=game_dir,
            )
            merv_map_path = merv_var.root / "map_source" / "mp_merv_forged.c3map"
            merv_map = RadiantMap.load_c3map(merv_map_path)
            self.assertEqual(merv_map.base_map, "mp_merv")
            self.assertTrue(any(e.classname == "spawn_tdm_axis" for e in merv_map.entities))

            forge = ForgeSession()
            forge.objects = merv_map.forge_objects
            forge.spawn_from_palette("wall_double", (0.0, 0.0, 64.0), grab=False)
            forge.spawn_from_palette("gad_tele_two", (128.0, 0.0, 32.0), grab=False)
            merv_map.forge_objects = list(forge.objects)

            v2_proj, v2_rep = MapVariantService.save_as_separate_map(
                ws,
                merv_var,
                merv_map,
                new_map_id="mp_merv_v2",
                new_display_name="Merville Forged V2",
                build_playable=True,
                install_game_dir=game_dir,
            )
            self.assertIsNotNone(v2_rep)
            self.assertGreaterEqual(v2_rep.forge_objects_count, 2)
            deployed_v2 = game_dir / "userdata" / "addons" / "mp_merv_v2"
            self.assertTrue((deployed_v2 / "mp_merv_v2.cod").is_file())
            self.assertTrue((deployed_v2 / "overrides" / "mp_merv_v2.ents").is_file())
            self.assertTrue((deployed_v2 / "mp_merv_v2.c3world").is_file())
            self.assertTrue((deployed_v2 / "scripts" / "forge_mp_merv_v2.c3sir").is_file())

            dlmaps_line = (deployed_v2 / "mp" / "dlmaps.txt").read_text(encoding="utf-8").strip()
            self.assertIn("mp_merv_v2", dlmaps_line)
            self.assertIn("Variant (mp_merv)", dlmaps_line)
            mjson = json.loads((deployed_v2 / "mod.json").read_text(encoding="utf-8"))
            self.assertEqual(mjson["playable_map_id"], "mp_merv_v2")
            self.assertEqual(mjson["base_map"], "mp_merv")
            self.assertTrue(mjson["is_map_variant"])
            self.assertEqual(mjson["map_mode"], "mp")

            # 3. Create SP variant from ederdam + Save As + build SP custom_levels.json
            eder_var = MapVariantService.create_variant_project(
                ws,
                new_map_id="ederdam_forged",
                display_name="Eder Dam (Forged)",
                base_map_id="ederdam",
                mode="sp",
                game_dir=game_dir,
            )
            eder_map = RadiantMap.load_c3map(eder_var.root / "map_source" / "ederdam_forged.c3map")
            self.assertEqual(eder_map.base_map, "ederdam")
            self.assertEqual(eder_map.mode, "sp")
            eder_v2, eder_rep = MapVariantService.save_as_separate_map(
                ws,
                eder_var,
                eder_map,
                new_map_id="ederdam_forged_v2",
                new_display_name="Eder Dam Forged V2",
                build_playable=True,
                install_game_dir=game_dir,
            )
            self.assertIsNotNone(eder_rep)
            sp_json = json.loads(
                (game_dir / "userdata" / "addons" / "ederdam_forged_v2" / "sp" / "custom_levels.json").read_text(encoding="utf-8")
            )
            self.assertEqual(sp_json["levels"][0]["id"], "ederdam_forged_v2")
            self.assertEqual(sp_json["levels"][0]["base_map"], "ederdam")

            # Stock base .cod files remain 100% untouched!
            self.assertEqual(_sha256(merv_cod), merv_sha_before)
            self.assertEqual(_sha256(eder_cod), eder_sha_before)

    def test_cli_blank_variant_and_save_as(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ws_dir = root / "cli_ws"
            game_dir = root / "game"
            _write_synthetic_stock_cod(
                game_dir / "assets" / "mp" / "mp_merv" / "mp_merv.cod",
                "mp_merv",
                [SceneEntity("worldspawn", kv={"message": "Merville"})],
                "WEAPONFILE:mp_garand",
            )
            self.assertEqual(cli_main(["--workspace", str(ws_dir), "list-base-maps", "--game-dir", str(game_dir)]), 0)
            self.assertEqual(
                cli_main(["--workspace", str(ws_dir), "new-blank", "mp_cli_blank", "--name", "CLI Blank", "--mode", "mp"]),
                0,
            )
            self.assertEqual(
                cli_main([
                    "--workspace", str(ws_dir),
                    "new-variant", "mp_merv_cli",
                    "--base", "mp_merv",
                    "--name", "Merv CLI",
                    "--game-dir", str(game_dir),
                ]),
                0,
            )
            self.assertEqual(
                cli_main([
                    "--workspace", str(ws_dir),
                    "save-as", str(ws_dir / "mods" / "mp_merv_cli"),
                    "mp_merv_cli_v2",
                    "--name", "Merv CLI V2",
                    "--build",
                    "--game-dir", str(game_dir),
                ]),
                0,
            )
            self.assertTrue((game_dir / "userdata" / "addons" / "mp_merv_cli_v2" / "mp_merv_cli_v2.cod").is_file())


if __name__ == "__main__":
    unittest.main()
