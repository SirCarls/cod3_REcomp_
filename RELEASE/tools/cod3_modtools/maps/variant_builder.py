"""OOP Blank Map, Base-Map Variant (ederdam / mp_merv), and Save-As-Separate-Map Service."""
from __future__ import annotations

import shutil
from pathlib import Path
from typing import List, Optional, Tuple

from .. import SUPPORTED_MP_GAMETYPES
from ..archive_bridge import cod3_fourcc, load_apkf, load_kapf
from ..compilers.cfgs import parse_cfgs
from ..compilers.linker import LinkReport, link_project
from ..compilers.map_format import MapBrush, MapEntity, RadiantMap
from ..compilers.scnb import parse_scnb_records
from ..gdt import GdtDatabase
from ..paths import ModWorkspacePaths, PathSafetyError, safe_relpath
from ..project import ModProject, _make_starter_png_rgba, _make_starter_wav, _starter_c3s
from .catalog import StockMapCatalog


TYPE_SCNB = cod3_fourcc("SCNB")
TYPE_MESH = cod3_fourcc("MESH")
TYPE_CFGS = 0xBA3C96CB


def _parse_vec3(raw: str, default: Tuple[float, float, float] = (0.0, 0.0, 0.0)) -> Tuple[float, float, float]:
    parts = raw.replace(",", " ").split()
    if len(parts) >= 3:
        try:
            return (float(parts[0]), float(parts[1]), float(parts[2]))
        except ValueError:
            return default
    return default


class CodArchiveSceneExtractor:
    """Strictly read-only extractor converting stock `.cod` `SCNB`/`CFGS` metadata into `.c3map` entities."""

    @staticmethod
    def _scan_cod_archive(
        cod_path: Path,
        kapf,
        apkf,
        extracted: List[MapEntity],
        config_names: List[str],
        mesh_spheres: List[Tuple[float, float, float, float]],
        limit: int,
    ) -> None:
        import math
        import struct

        arc = kapf.read(str(cod_path), unpack=True)
        for sec in arc.sections:
            if sec.name:
                continue
            for chunk in sec.chunks:
                if not chunk.data.startswith(b"APKF"):
                    continue
                parsed = apkf.parse(chunk.data)
                for typ, _idx, item in parsed.items():
                    if typ.type == TYPE_SCNB and len(extracted) < limit:
                        for run in parse_scnb_records(item.obj):
                            kv = dict(run)
                            cls_name = kv.pop("classname", "")
                            if not cls_name:
                                continue
                            orig = _parse_vec3(kv.pop("origin", "0 0 0"))
                            ang = _parse_vec3(kv.pop("angles", "0 0 0"))
                            extracted.append(MapEntity(
                                entity_id=len(extracted) + 1,
                                classname=cls_name,
                                origin=orig,
                                angles=ang,
                                kv=kv,
                            ))
                            if len(extracted) >= limit:
                                break
                    elif typ.type == TYPE_MESH and len(item.obj) >= 0x30:
                        cx, cy, cz, rad = struct.unpack_from(">4f", item.obj, 0x20)
                        if all(math.isfinite(v) for v in (cx, cy, cz, rad)) and 0.0 < rad <= 1e5:
                            mesh_spheres.append((cx, cy, cz, rad))
                    elif typ.type == TYPE_CFGS:
                        try:
                            bank = parse_cfgs(item.obj)
                            config_names.extend(cf.name for cf in bank.files)
                        except ValueError:
                            pass

    @classmethod
    def extract_entities_and_bounds(
        cls,
        cod_path: Path,
        limit: int = 256,
        include_zones: bool = True,
    ) -> Tuple[List[MapEntity], List[str], Tuple[Tuple[float, float, float], Tuple[float, float, float]]]:
        """Inspect a `.cod` (plus optional sibling `zn*.cod` zones) read-only for entities, CFGS, and bounds."""
        kapf = load_kapf()
        apkf = load_apkf()

        extracted: List[MapEntity] = []
        config_names: List[str] = []
        mesh_spheres: List[Tuple[float, float, float, float]] = []

        cls._scan_cod_archive(cod_path, kapf, apkf, extracted, config_names, mesh_spheres, limit)
        if include_zones and cod_path.parent.is_dir():
            zone_files = sorted(cod_path.parent.glob("zn*.cod"), key=lambda p: p.name.lower())[:4]
            for zcod in zone_files:
                try:
                    cls._scan_cod_archive(zcod, kapf, apkf, extracted, config_names, mesh_spheres, limit)
                except Exception:
                    continue

        xs = [e.origin[0] for e in extracted]
        ys = [e.origin[1] for e in extracted]
        for cx, cy, _cz, rad in mesh_spheres:
            xs.extend((cx - rad, cx + rad))
            ys.extend((cy - rad, cy + rad))
        if xs and ys:
            bmin = (min(min(xs) - 256.0, -1024.0), min(min(ys) - 256.0, -1024.0), -32.0)
            bmax = (max(max(xs) + 256.0, 1024.0), max(max(ys) + 256.0, 1024.0), 0.0)
        else:
            bmin, bmax = (-1024.0, -1024.0, -32.0), (1024.0, 1024.0, 0.0)
        return extracted, sorted(set(config_names)), (bmin, bmax)


class MapBuilderFactory:
    """Constructs clean OOP `RadiantMap` instances for blank maps and base-map variants."""

    @staticmethod
    def build_blank_map(
        map_id: str,
        display_name: str,
        mode: str = "mp",
        gametypes: Optional[List[str]] = None,
        starter_cover: bool = False,
    ) -> RadiantMap:
        gts = [g for g in (gametypes or ["dm", "tdm", "dom", "ctf", "hq", "war"]) if g in SUPPORTED_MP_GAMETYPES]
        gt_str = " ".join(gts)
        rmap = RadiantMap(
            name=map_id,
            display_name=display_name,
            base_map="",
            mode=mode,
            grid_size=16,
            camera_origin=(-450.0, -450.0, 280.0),
            camera_yaw=45.0,
            camera_pitch=-22.0,
        )
        rmap.brushes = [
            MapBrush(
                brush_id=1,
                name="blank_floor",
                material=f"{map_id}_floor_mat",
                bounds=((-1024.0, -1024.0, -32.0), (1024.0, 1024.0, 0.0)),
            ),
        ]
        rmap.entities = [
            MapEntity(1, "worldspawn", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), {
                "message": display_name, "gametypes": gt_str, "ambient": "0.28 0.28 0.30",
            }),
            MapEntity(2, "info_player_start", (0.0, 0.0, 16.0), (0.0, 0.0, 0.0), {"splitscreen_slot": "0"}),
            MapEntity(3, "light", (0.0, 0.0, 520.0), (0.0, 0.0, 0.0), {"light": "900", "color": "1.0 0.95 0.88"}),
        ]
        if mode == "mp":
            rmap.entities.extend([
                MapEntity(4, "spawn_tdm_allies", (-640.0, -128.0, 16.0), (0.0, 0.0, 0.0), {"gametypes": gt_str}),
                MapEntity(5, "spawn_tdm_allies", (-640.0, 128.0, 16.0), (0.0, 0.0, 0.0), {"gametypes": gt_str}),
                MapEntity(6, "spawn_tdm_axis", (640.0, -128.0, 16.0), (0.0, 180.0, 0.0), {"gametypes": gt_str}),
                MapEntity(7, "spawn_tdm_axis", (640.0, 128.0, 16.0), (0.0, 180.0, 0.0), {"gametypes": gt_str}),
                MapEntity(8, "spawn_dm", (0.0, -640.0, 16.0), (0.0, 90.0, 0.0), {"gametypes": "dm"}),
                MapEntity(9, "spawn_dm", (0.0, 640.0, 16.0), (0.0, -90.0, 0.0), {"gametypes": "dm"}),
            ])
        if starter_cover:
            from ..forge.models import ForgeObject
            rmap.forge_objects.extend([
                ForgeObject(1, "bunker_box", (-320.0, 0.0, 0.0), (0.0, 0.0, 0.0), physics_mode="fixed"),
                ForgeObject(2, "bunker_box", (320.0, 0.0, 0.0), (0.0, 180.0, 0.0), physics_mode="fixed"),
                ForgeObject(3, "platform_4x4", (0.0, 0.0, 96.0), (0.0, 0.0, 0.0), physics_mode="fixed"),
                ForgeObject(4, "wep_garand", (0.0, 0.0, 114.0), (0.0, 0.0, 0.0), physics_mode="fixed", respawn_time=30),
            ])
        return rmap

    @staticmethod
    def build_variant_from_base(
        new_map_id: str,
        display_name: str,
        base_map_id: str,
        mode: str = "mp",
        game_dir: Optional[Path] = None,
        source_c3map: Optional[Path] = None,
        gametypes: Optional[List[str]] = None,
    ) -> RadiantMap:
        """Create a separate `RadiantMap` forked from another map (e.g. `mp_merv` or `ederdam`)."""
        clean_base = str(safe_relpath(base_map_id)).replace("/", "_")
        clean_new = str(safe_relpath(new_map_id)).replace("/", "_")
        if clean_base.lower() == clean_new.lower():
            raise PathSafetyError(
                f"separate variant map ID {clean_new!r} must differ from base map {clean_base!r} "
                "so the stock map is never overwritten"
            )

        if source_c3map is not None and source_c3map.is_file():
            rmap = RadiantMap.load_c3map(source_c3map)
            rmap.name = clean_new
            rmap.display_name = display_name
            rmap.base_map = rmap.base_map or clean_base
            rmap.mode = mode
            return rmap

        rmap = MapBuilderFactory.build_blank_map(clean_new, display_name, mode=mode, gametypes=gametypes)
        rmap.base_map = clean_base

        base_cod = StockMapCatalog.find_base_cod(game_dir, clean_base)
        if base_cod is not None:
            extracted_ents, cfg_keys, (bmin, bmax) = CodArchiveSceneExtractor.extract_entities_and_bounds(base_cod)
            if extracted_ents:
                rmap.entities = extracted_ents
                ws = next((e for e in rmap.entities if e.classname == "worldspawn"), None)
                if ws is None:
                    rmap.entities.insert(0, MapEntity(rmap.next_entity_id(), "worldspawn", kv={"message": display_name}))
                else:
                    ws.kv["message"] = display_name
                    ws.kv["base_map"] = clean_base
            rmap.brushes = [
                MapBrush(1, f"{clean_base}_ref_ground", f"{clean_new}_floor_mat", bounds=(bmin, bmax))
            ]
            if cfg_keys and rmap.entities:
                rmap.entities[0].kv["base_cfg_count"] = str(len(cfg_keys))
        else:
            for e in rmap.entities:
                if e.classname == "worldspawn":
                    e.kv["base_map"] = clean_base
                    break
        return rmap


class MapVariantService:
    """High-level OOP service creating separate playable projects from blank canvases or base maps."""

    @staticmethod
    def _init_project_skeleton(
        workspace: ModWorkspacePaths,
        map_id: str,
        display_name: str,
        mode: str,
        rmap: RadiantMap,
        author: str,
        gametypes: Optional[List[str]],
        overwrite: bool,
    ) -> ModProject:
        clean_id = str(safe_relpath(map_id)).replace("/", "_")
        workspace.ensure_dirs()
        proj_dir = workspace.mod_dir(clean_id)
        if proj_dir.exists() and not overwrite:
            raise FileExistsError(f"map project already exists: {proj_dir}")
        if proj_dir.exists() and overwrite:
            shutil.rmtree(proj_dir)

        for sub in ("gdt", "map_source", "scripts", "textures", "models", "sounds", "localized", "build"):
            (proj_dir / sub).mkdir(parents=True, exist_ok=True)

        _make_starter_png_rgba(proj_dir / "textures" / f"{clean_id}_grid.png", 64, 64)
        _make_starter_wav(proj_dir / "sounds" / "mod_click.wav", 660.0, 0.15)
        (proj_dir / "scripts" / f"{clean_id}.c3s").write_text(_starter_c3s(clean_id), encoding="utf-8")
        (proj_dir / "localized" / f"{clean_id}_strings.csv").write_text(
            f"key,en,fr,de,it,es,ja\n"
            f"MAP_{clean_id.upper()}_TITLE,{display_name},{display_name},{display_name},{display_name},{display_name},{display_name}\n",
            encoding="utf-8",
        )

        map_rel = f"map_source/{clean_id}.c3map"
        rmap.save_c3map(proj_dir / map_rel)

        gts = list(gametypes or ["dm", "tdm", "dom", "ctf", "hq", "war"])
        db = GdtDatabase(name=clean_id)
        db.add_asset(f"{clean_id}_grid", "ximage", {
            "source_file": f"textures/{clean_id}_grid.png",
            "format": "DXT5",
            "generate_mips": True,
            "export_user_texture": True,
            "target_pack": clean_id,
        })
        db.add_asset(f"{clean_id}_floor_mat", "material", {
            "material_class": "fx",
            "diffuse_texture": f"{clean_id}_grid",
        })
        db.add_asset(f"{clean_id}_wall_mat", "material", {
            "material_class": "fx",
            "diffuse_texture": f"{clean_id}_grid",
        })
        db.add_asset("mod_click", "soundbank", {
            "bank_name": f"{clean_id}_snd",
            "source_wav": "sounds/mod_click.wav",
            "category": "ui",
        })
        db.add_asset(f"{clean_id}_strings", "stringtable", {
            "source_csv": f"localized/{clean_id}_strings.csv",
            "language": "all",
        })
        db.add_asset(clean_id, "scene", {
            "source_map": map_rel,
            "mode": mode,
            "display_name": display_name,
            "supported_gametypes": " ".join(gts),
            "pack_id": clean_id,
            "base_map": rmap.base_map,
            "supports_splitscreen_4p": True,
        })
        db.add_asset(f"{clean_id}_main_script", "script", {
            "source_file": f"scripts/{clean_id}.c3s",
            "scope": mode,
            "entry_point": "level_init",
            "fixed_step_hz": 60,
            "splitscreen_aware": True,
        })
        db.save(proj_dir / "gdt" / "assets.gdt")

        kind = "mp_map" if mode == "mp" else "sp_level"
        proj = ModProject(
            root=proj_dir.resolve(),
            mod_id=clean_id,
            display_name=display_name,
            kind=kind,
            author=author,
            description=(
                f"CoD3 Forge variant based on {rmap.base_map}" if rmap.base_map else f"CoD3 blank {mode.upper()} Forge map"
            ),
            supports_sp=True,
            supports_mp=(mode == "mp"),
            max_local_players=4,
            gametypes=gts,
        )
        proj.save_manifest()
        return proj

    @classmethod
    def create_blank_project(
        cls,
        workspace: ModWorkspacePaths,
        map_id: str,
        display_name: str,
        mode: str = "mp",
        gametypes: Optional[List[str]] = None,
        author: str = "Modder",
        overwrite: bool = False,
        starter_cover: bool = False,
    ) -> ModProject:
        rmap = MapBuilderFactory.build_blank_map(
            map_id,
            display_name,
            mode=mode,
            gametypes=gametypes,
            starter_cover=starter_cover,
        )
        return cls._init_project_skeleton(workspace, map_id, display_name, mode, rmap, author, gametypes, overwrite)

    @classmethod
    def create_variant_project(
        cls,
        workspace: ModWorkspacePaths,
        new_map_id: str,
        display_name: str,
        base_map_id: str,
        mode: str = "mp",
        game_dir: Optional[Path] = None,
        source_c3map: Optional[Path] = None,
        gametypes: Optional[List[str]] = None,
        author: str = "Modder",
        overwrite: bool = False,
    ) -> ModProject:
        rmap = MapBuilderFactory.build_variant_from_base(
            new_map_id=new_map_id,
            display_name=display_name,
            base_map_id=base_map_id,
            mode=mode,
            game_dir=game_dir,
            source_c3map=source_c3map,
            gametypes=gametypes,
        )
        return cls._init_project_skeleton(workspace, new_map_id, display_name, mode, rmap, author, gametypes, overwrite)

    @classmethod
    def save_as_separate_map(
        cls,
        workspace: ModWorkspacePaths,
        source_project: ModProject,
        rmap: RadiantMap,
        new_map_id: str,
        new_display_name: str,
        mode: Optional[str] = None,
        overwrite: bool = False,
        build_playable: bool = False,
        install_game_dir: Optional[Path] = None,
    ) -> Tuple[ModProject, Optional[LinkReport]]:
        """Fork the current map & Forge edits into an independent playable ModProject under `new_map_id`."""
        clean_new = str(safe_relpath(new_map_id)).replace("/", "_")
        target_mode = mode or rmap.mode or ("mp" if source_project.kind == "mp_map" else "sp")

        cloned_map = RadiantMap.from_dict(rmap.to_dict())
        cloned_map.name = clean_new
        cloned_map.display_name = new_display_name
        cloned_map.mode = target_mode

        proj = cls._init_project_skeleton(
            workspace=workspace,
            map_id=clean_new,
            display_name=new_display_name,
            mode=target_mode,
            rmap=cloned_map,
            author=source_project.author,
            gametypes=source_project.gametypes,
            overwrite=overwrite,
        )
        for sub in ("textures", "models", "sounds"):
            src_sub = source_project.root / sub
            dst_sub = proj.root / sub
            if src_sub.is_dir():
                for item in src_sub.iterdir():
                    if item.is_file() and not (dst_sub / item.name).exists():
                        shutil.copy2(item, dst_sub / item.name)

        report: Optional[LinkReport] = None
        if build_playable:
            addons_dir = (install_game_dir / "userdata" / "addons") if install_game_dir else None
            utex_dir = (install_game_dir / "userdata" / "user_textures") if install_game_dir else None
            report = link_project(proj, install_addons_dir=addons_dir, install_user_textures_dir=utex_dir)
        return proj, report
