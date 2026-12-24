"""End-to-end tests for cod3_linker, CLI commands, Radiant camera/history, and optional GUI."""
from __future__ import annotations

import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cod3_modtools.__main__ import main as cli_main
from cod3_modtools.archive_bridge import load_apkf, load_kapf, load_nslb
from cod3_modtools.compilers.linker import link_project
from cod3_modtools.compilers.map_format import RadiantMap
from cod3_modtools.gui.radiant_gui import Camera3D, MapEditHistory
from cod3_modtools.paths import ModWorkspacePaths
from cod3_modtools.project import ModProject, create_project, list_projects


class TestLinkerAndWorkflow(unittest.TestCase):
    def test_end_to_end_project_create_validate_link_and_deploy(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=root / "ws")
            proj = create_project(ws, mod_id="mp_custom_dock", display_name="Custom Dock", kind="mp_map")
            self.assertEqual(proj.validate(), [])
            self.assertEqual(len(list_projects(ws)), 1)

            fake_game = root / "game"
            addons_dir = fake_game / "userdata" / "addons"
            utex_dir = fake_game / "userdata" / "user_textures"

            rep = link_project(
                proj,
                install_addons_dir=addons_dir,
                install_user_textures_dir=utex_dir,
            )
            self.assertTrue(rep.cod_path.is_file())
            self.assertGreaterEqual(rep.textures_count, 1)
            self.assertGreaterEqual(rep.materials_count, 2)
            self.assertGreaterEqual(rep.models_count, 1)
            self.assertGreaterEqual(rep.weapons_count, 1)
            self.assertGreaterEqual(rep.waves_count, 1)
            self.assertGreaterEqual(rep.entities_count, 10)

            # Verify linked KAPF .cod and APKF chunk integrity
            kapf = load_kapf()
            apkf = load_apkf()
            arc = kapf.read(str(rep.cod_path), unpack=True)
            self.assertGreaterEqual(len(arc.sections), 2)
            parsed_chunk = apkf.parse(arc.sections[0].chunks[0].data)
            self.assertTrue(parsed_chunk.relocatable)

            # Verify built NSLB sound bank inside deployed addons dir
            deployed_wbk = addons_dir / "mp_custom_dock" / "sounds" / "mp_custom_dock_snd.wbk"
            self.assertTrue(deployed_wbk.is_file())
            bank = load_nslb().read_bank(deployed_wbk)
            self.assertEqual(bank.problems, [])

            # Verify user_textures DDS exported
            dds_file = utex_dir / "mp_custom_dock" / "mp_custom_dock_grid.dds"
            self.assertTrue(dds_file.is_file())
            self.assertEqual(dds_file.read_bytes()[:4], b"DDS ")

            # Verify MP mod.json manifest & dlmaps.txt
            mod_json = json.loads((addons_dir / "mp_custom_dock" / "mod.json").read_text(encoding="utf-8"))
            self.assertEqual(mod_json["max_local_players"], 4)
            self.assertTrue(mod_json["fps_independent"])
            self.assertEqual(mod_json["mp_compat_sha256"], rep.mp_compat_sha256)
            dlmaps = (addons_dir / "mp_custom_dock" / "mp" / "dlmaps.txt").read_text(encoding="utf-8")
            self.assertEqual(len(dlmaps.strip().splitlines()), 1)
            self.assertEqual(len(dlmaps.strip().split("\t")), 7)

    def test_cli_commands_and_radiant_math(self) -> None:
        cam = Camera3D(x=-200.0, y=0.0, z=100.0, yaw_deg=0.0, pitch_deg=0.0)
        p = cam.project((100.0, 0.0, 100.0), 800, 600)
        self.assertIsNotNone(p)
        self.assertAlmostEqual(p[0], 400.0, places=2)
        self.assertAlmostEqual(p[1], 300.0, places=2)
        self.assertIsNone(cam.project((-300.0, 0.0, 100.0), 800, 600))

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ws_dir = root / "cli_ws"
            self.assertEqual(cli_main(["--workspace", str(ws_dir), "new", "mod_cli_test", "--name", "CLI Test"]), 0)
            pdir = ws_dir / "mods" / "mod_cli_test"
            self.assertEqual(cli_main(["--workspace", str(ws_dir), "validate", str(pdir)]), 0)
            self.assertEqual(cli_main(["--workspace", str(ws_dir), "link", str(pdir)]), 0)

            map_src = pdir / "map_source" / "mod_cli_test.c3map"
            rmap = RadiantMap.load_c3map(map_src)
            hist = MapEditHistory()
            orig_count = len(rmap.brushes)
            hist.push(rmap)
            rmap.brushes.pop()
            self.assertEqual(len(rmap.brushes), orig_count - 1)
            restored = hist.undo(rmap)
            self.assertIsNotNone(restored)
            self.assertEqual(len(restored.brushes), orig_count)
            self.assertIsNotNone(hist.redo(restored))

            qmap = root / "export.map"
            self.assertEqual(cli_main(["--workspace", str(ws_dir), "convert-map", str(map_src), str(qmap)]), 0)
            self.assertTrue(qmap.is_file())
            self.assertEqual(cli_main(["--workspace", str(ws_dir), "convert-map", str(qmap), str(root / "re.c3map")]), 0)

    @unittest.skipIf(not os.environ.get("DISPLAY"), "headless environment without X11/Wayland DISPLAY")
    def test_tkinter_windows_open_and_close(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            ws = ModWorkspacePaths(repo_root=Path(__file__).resolve().parents[3], workspace_root=Path(td) / "ws")
            proj = create_project(ws, mod_id="ui_smoke", display_name="UI Smoke")
            from cod3_modtools.gui.launcher_gui import LauncherWindow
            from cod3_modtools.gui.ape_gui import ApeWindow
            from cod3_modtools.gui.radiant_gui import RadiantWindow

            app = LauncherWindow(workspace=ws)
            app.update_idletasks()
            ape = ApeWindow(app, proj)
            ape.update_idletasks()
            rad = RadiantWindow(app, proj, workspace=ws)
            rad.update_idletasks()
            rad.destroy()
            ape.destroy()
            app.destroy()


if __name__ == "__main__":
    unittest.main()
