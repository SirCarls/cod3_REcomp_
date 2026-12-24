"""Unit tests for paths, GDT, CFGS, STRT, NSLB, TEX, MESH/MAT/MLTI, SCNB, c3map, and c3s."""
from __future__ import annotations

import json
import os
import struct
import sys
import tempfile
import unittest
import wave
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cod3_modtools.archive_bridge import cod3_fourcc, load_apkf, load_nslb, load_xtex
from cod3_modtools.compilers.cfgs import (
    CfgsBank,
    CfgsFile,
    build_cfgs,
    decode_reloc_word,
    encode_reloc_word,
    parse_cfgs,
)
from cod3_modtools.compilers.map_format import (
    BrushPlane,
    MapBrush,
    MapEntity,
    RadiantMap,
    compile_map_geometry,
    export_quake_cod_map,
    parse_quake_cod_map,
    triangulate_brush,
)
from cod3_modtools.compilers.mesh_builder import (
    MaterialSpec,
    add_material_to_apkf,
    add_model_to_apkf,
    export_model_to_gltf,
    parse_gltf_or_glb,
    parse_mesh_from_apkf,
    parse_obj,
)
from cod3_modtools.compilers.nslb_builder import WaveInput, build_nslb
from cod3_modtools.compilers.scnb import (
    SceneEntity,
    build_scnb,
    format_dlmaps_line,
    parse_scnb_records,
)
from cod3_modtools.compilers.strt import StringTable, build_strt, load_csv_strings, parse_strt
from cod3_modtools.compilers.tex_builder import compile_texture
from cod3_modtools.gdt import ASSET_TYPES, GdtDatabase
from cod3_modtools.paths import PathSafetyError, resolve_under, safe_relpath, unique_case_folded
from cod3_modtools.project import _make_starter_png_rgba, _make_starter_wav
from cod3_modtools.script_lang import ScriptCompileError, compile_c3s


class TestPathsAndGdt(unittest.TestCase):
    def test_traversal_and_symlink_blocking(self) -> None:
        with self.assertRaises(PathSafetyError):
            safe_relpath("../secret.cod")
        with self.assertRaises(PathSafetyError):
            safe_relpath("/abs/path")
        with self.assertRaises(PathSafetyError):
            safe_relpath("C:\\evil")
        with self.assertRaises(PathSafetyError):
            safe_relpath("foo\x00bar")
        self.assertEqual(safe_relpath("textures/sub/tex.png"), Path("textures/sub/tex.png"))

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            base = root / "mod"
            outside = root / "outside"
            base.mkdir()
            outside.mkdir()
            (outside / "secret.txt").write_text("no", encoding="utf-8")
            esc = base / "link.txt"
            try:
                esc.symlink_to(outside / "secret.txt")
            except (OSError, NotImplementedError):
                return
            with self.assertRaises(PathSafetyError):
                resolve_under(base, "link.txt")

    def test_case_conflict_detection(self) -> None:
        dups = unique_case_folded(["Textures/Wall.png", "textures/wall.png", "sounds/ok.wav"])
        self.assertEqual(len(dups), 1)

    def test_gdt_all_types_and_mp_sync(self) -> None:
        db = GdtDatabase("test_db")
        for idx, atype in enumerate(ASSET_TYPES):
            db.add_asset(f"asset_{idx}_{atype}", atype)
        wep = db.add_asset("custom_smg", "weapon", {"damage": 48, "fireTime": 0.08})
        changed = wep.sync_mp_twins()
        self.assertGreaterEqual(changed, 2)
        self.assertEqual(wep.properties["damageMP"], 48)
        self.assertEqual(wep.properties["fireTimeMP"], 0.08)

        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "test.gdt"
            db.save(p)
            loaded = GdtDatabase.load(p)
            self.assertEqual(len(loaded.assets), len(ASSET_TYPES) + 1)
            self.assertEqual(loaded.validate(), [])


class TestBinaryCompilers(unittest.TestCase):
    def test_cfgs_reloc_and_roundtrip(self) -> None:
        for rel, delta in ((-128, 8), (512, 16), (0, 0), (-300000, 12)):
            w = encode_reloc_word(rel, delta)
            got_rel, got_delta = decode_reloc_word(w)
            self.assertEqual((got_rel, got_delta), (rel, delta))
        long_w = encode_reloc_word(1_500_000, 8)
        got_rel, got_delta = decode_reloc_word(long_w)
        self.assertEqual((got_rel, got_delta), (1_500_000, 0))

        bank = CfgsBank(files=[
            CfgsFile("WEAPONFILE:mod_rifle", {
                "damage": "45", "damageMP": "35", "fireTime": "0.1", "emptyKey": "",
                "gunModel": "viewmodel_mod_rifle",
            }),
            CfgsFile("MPLOCDMGTABLE:mp_lochit", {"head": "1.5", "torso_upper": "1.0"}),
        ])
        blob = build_cfgs(bank)
        parsed = parse_cfgs(blob)
        self.assertEqual(len(parsed.files), 2)
        self.assertEqual(parsed.find("WEAPONFILE:mod_rifle").kv["damage"], "45")
        self.assertEqual(parsed.find("WEAPONFILE:mod_rifle").kv["emptyKey"], "")
        self.assertEqual(parsed.find("MPLOCDMGTABLE:mp_lochit").kv["head"], "1.5")

    def test_strt_and_csv_roundtrip(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            csv_p = Path(td) / "loc.csv"
            csv_p.write_text("key,en,fr\nHUD_HI,Hello,Bonjour\n", encoding="utf-8")
            per_lang = load_csv_strings(csv_p, language="all")
            self.assertEqual(per_lang["fr"]["HUD_HI"], "Bonjour")

            blob = build_strt(StringTable(name="str", language="en", entries=per_lang["en"]))
            back = parse_strt(blob)
            self.assertEqual(back.entries["HUD_HI"], "Hello")

    def test_nslb_pcm16_bank_passes_nslb_checker(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            w1 = root / "shot.wav"
            w2 = root / "music_loop.wav"
            _make_starter_wav(w1, 330.0, 0.1)
            # Stereo WAV for streamed test
            with wave.open(str(w2), "wb") as wf:
                wf.setnchannels(2)
                wf.setsampwidth(2)
                wf.setframerate(22050)
                wf.writeframes(b"\x01\x00\xff\x7f" * 1000)

            wbk = root / "mod_test.wbk"
            build_nslb("mod_test", [
                WaveInput(name="weap_fire", wav_path=w1, category="weapons", streamed=False, is_3d=True),
                WaveInput(name="amb_loop", wav_path=w2, category="ambience", streamed=True, looped=True, is_3d=False),
            ], wbk)
            bank = load_nslb().read_bank(wbk)
            self.assertEqual(bank.problems, [])
            self.assertEqual(len(bank.waves), 2)
            self.assertEqual(bank.waves[0].codec, 0x11)

    def test_tex_builder_dxt5_dxt1_argb8_and_tga(self) -> None:
        xtex = load_xtex()
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            png = root / "tile.png"
            _make_starter_png_rgba(png, 32, 32)
            for fmt in ("DXT5", "DXT1", "ARGB8"):
                obj, gpu, dds, dim = compile_texture("tile", png, fmt_name=fmt, generate_mips=True)
                self.assertEqual(dim, (32, 32))
                fl = xtex.Fields(obj)
                self.assertIsNone(fl.plain())
                self.assertEqual(len(gpu), fl.gpu_size())
                if fmt != "ARGB8":
                    self.assertIsNotNone(dds)
                    self.assertEqual(dds[:4], b"DDS ")

            # Uncompressed 32-bit TGA test
            tga = root / "icon.tga"
            w, h = 16, 16
            hdr = struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, w, h, 32, 0x20)
            tga.write_bytes(hdr + (b"\x10\x20\x80\xff" * (w * h)))
            obj_tga, gpu_tga, _, dim_tga = compile_texture("icon", tga, fmt_name="DXT5")
            self.assertEqual(dim_tga, (16, 16))
            self.assertIsNone(xtex.Fields(obj_tga).plain())

    def test_mesh_mat_mlti_apkf_and_gltf_roundtrip(self) -> None:
        apkf = load_apkf()
        obj_txt = (
            "v -10 -10 0\nv 10 -10 0\nv 10 10 0\nv -10 10 0\n"
            "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
            "vn 0 0 1\n"
            "f 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n"
        )
        geom = parse_obj(obj_txt, name="test_quad", default_material="quad_mat")
        a = apkf.new(areas=2)
        mat_t = a.add_type(cod3_fourcc("MAT "), 2, 1, [16])
        mesh_t = a.add_type(cod3_fourcc("MESH"), 2, 2, [16, 16])
        mlti_t = a.add_type(cod3_fourcc("MLTI"), 100, 1, [4])

        mat_it = add_material_to_apkf(a, mat_t, MaterialSpec(name="quad_mat", diffuse_texture="tile"))
        mesh_it, mlti_it = add_model_to_apkf(a, mat_t, mesh_t, mlti_t, geom, {"quad_mat": mat_it})
        raw_apkf = apkf.build(a)
        parsed = apkf.parse(raw_apkf)
        self.assertTrue(parsed.relocatable)
        mesh_items = [it for t, _, it in parsed.items() if t.type == cod3_fourcc("MESH")]
        self.assertEqual(len(mesh_items), 1)
        decoded = parse_mesh_from_apkf(parsed, mesh_items[0])
        self.assertEqual(len(decoded.surfaces), 1)
        self.assertEqual(len(decoded.surfaces[0].indices), 6)
        self.assertEqual(decoded.surfaces[0].material_name, "quad_mat")

        with tempfile.TemporaryDirectory() as td:
            gltf_path = export_model_to_gltf(decoded, Path(td) / "quad.gltf")
            reimported = parse_gltf_or_glb(gltf_path)
            self.assertEqual(len(reimported.surfaces[0].indices), 6)

    def test_scnb_dlmaps_csg_map_and_c3s_script(self) -> None:
        ents = [
            SceneEntity("worldspawn", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), {"gametypes": "dm tdm war"}),
            SceneEntity("war_flag", (10.0, 20.0, 30.0), (0.0, 90.0, 0.0), {"gametypes": "war"}),
        ]
        scnb_blob = build_scnb(ents)
        runs = parse_scnb_records(scnb_blob)
        flat = [dict(r) for r in runs]
        self.assertTrue(any(d.get("classname") == "war_flag" for d in flat))

        row = format_dlmaps_line("custom_pack", "mp_arena", "Custom Arena", "mp_arena.cod")
        self.assertEqual(len(row.split("\t")), 7)

        rmap = RadiantMap(
            name="csg_test",
            brushes=[
                MapBrush(1, "box1", "mat_wall", bounds=((-64.0, -64.0, 0.0), (64.0, 64.0, 128.0))),
                # Convex wedge brush using explicit half-space planes
                MapBrush(2, "wedge", "mat_wall", planes=[
                    BrushPlane((1.0, 0.0, 0.0), 32.0, "mat_wall"),
                    BrushPlane((-1.0, 0.0, 0.0), 32.0, "mat_wall"),
                    BrushPlane((0.0, 1.0, 0.0), 32.0, "mat_wall"),
                    BrushPlane((0.0, -1.0, 0.0), 32.0, "mat_wall"),
                    BrushPlane((0.0, 0.0, -1.0), 0.0, "mat_wall"),
                    BrushPlane((0.0, 0.70710678, 0.70710678), 32.0, "mat_wall"),
                ]),
            ],
            entities=[
                MapEntity(1, "worldspawn", kv={"message": "CSG Test"}),
                MapEntity(2, "spawn_dm", (0.0, 0.0, 32.0)),
            ],
        )
        self.assertEqual(len(triangulate_brush(rmap.brushes[0])), 6)
        self.assertGreaterEqual(len(triangulate_brush(rmap.brushes[1])), 5)
        surfs, c3world = compile_map_geometry(rmap)
        self.assertEqual(len(surfs), 1)
        self.assertGreater(len(surfs[0].indices), 0)
        self.assertEqual(len(c3world["collision_brushes"]), 2)

        dot_map = export_quake_cod_map(rmap)
        re_map = parse_quake_cod_map(dot_map, name="re_csg")
        self.assertEqual(len(re_map.brushes), 2)
        self.assertEqual(len(re_map.entities), 2)

        ir = compile_c3s('on level_init(m, g) { if (g == "war") { hud_print(0, "War!"); } }')
        self.assertEqual(ir["fixed_step_hz"], 60)
        self.assertEqual(ir["hooks"][0]["body"][0]["op"], "if")
        with self.assertRaises(ScriptCompileError):
            compile_c3s('on level_init() { system("rm -rf /"); }')


if __name__ == "__main__":
    unittest.main()
