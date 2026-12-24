"""CoD3 Mod & Map Linker (`cod3_linker`): builds complete runnable CoD3 mod packages.

Compiles a `ModProject`'s GDT, `.c3map`, `.c3s`, textures, meshes, materials, CFGS weapon/vehicle
banks, NSLB sound banks, STRT localized strings, and `.scnb` scenes into a portable `.cod` KAPF
archive (`tools/cod_convert/{kapf,apkf}.py` read-only) + `user_textures/` DDS + `.c3sir` scripts +
`dlmaps.txt` + `mod.json` ready for `userdata/addons/<mod_id>/`.
"""
from __future__ import annotations

import hashlib
import json
import shutil
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional

from ..archive_bridge import cod3_fourcc, load_apkf, load_kapf
from ..gdt import GdtDatabase
from ..paths import ModWorkspacePaths, resolve_under
from ..project import ModProject, sha256_file
from ..script_lang import compile_c3s, compile_c3s_file
from ..forge.scriptgen import generate_forge_c3s
from .cfgs import CfgsBank, build_cfgs
from .map_format import RadiantMap, compile_map_geometry, parse_quake_cod_map
from .mesh_builder import (
    MaterialSpec,
    ModelGeometry,
    SurfaceGeometry,
    add_material_to_apkf,
    add_model_to_apkf,
    parse_gltf_or_glb,
    parse_obj,
)
from .nslb_builder import PARAM_NAME_TO_BIT, WaveInput, build_nslb
from .scnb import SceneEntity, build_ents_override, build_scnb, build_stfs_content_header, format_dlmaps_line
from .strt import StringTable, build_strt, load_csv_strings, write_loc_json
from .tex_builder import compile_texture


@dataclass
class LinkReport:
    mod_id: str
    output_dir: Path
    cod_path: Path
    files_built: List[str] = field(default_factory=list)
    warnings: List[str] = field(default_factory=list)
    mp_compat_sha256: str = ""
    textures_count: int = 0
    materials_count: int = 0
    models_count: int = 0
    weapons_count: int = 0
    waves_count: int = 0
    entities_count: int = 0
    forge_objects_count: int = 0


def link_project(
    project: ModProject,
    output_root: Optional[Path] = None,
    install_addons_dir: Optional[Path] = None,
    install_user_textures_dir: Optional[Path] = None,
) -> LinkReport:
    """Compile and package all project assets into a deployable CoD3 mod/custom-map bundle."""
    val_issues = project.validate()
    if val_issues:
        raise ValueError("project validation failed:\n  " + "\n  ".join(val_issues))

    out_dir = (output_root or (project.root / "build" / "package" / project.mod_id)).resolve()
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    gdt: GdtDatabase = project.load_merged_gdt()
    kapf = load_kapf()
    apkf = load_apkf()

    chunk = apkf.new(areas=2)
    tex_type = chunk.add_type(cod3_fourcc("TEX "), 3, 2, [16, 4096])
    mat_type = chunk.add_type(cod3_fourcc("MAT "), 2, 1, [16])
    mesh_type = chunk.add_type(cod3_fourcc("MESH"), 2, 2, [16, 16])
    mlti_type = chunk.add_type(cod3_fourcc("MLTI"), 100, 1, [4])
    cfgs_type = chunk.add_type(0xBA3C96CB, 1, 1, [16])
    scnb_type = chunk.add_type(cod3_fourcc("SCNB"), 1, 1, [16])

    report = LinkReport(mod_id=project.mod_id, output_dir=out_dir, cod_path=out_dir / f"{project.mod_id}.cod")
    stream_entries = []
    compiled_scripts: List[str] = []

    # 1. Compile Textures -> APKF TEX v3 + user_textures DDS
    tex_items: Dict[str, object] = {}
    user_tex_out = out_dir / "user_textures" / project.mod_id
    for asset in gdt.by_type("ximage"):
        if not asset.enabled:
            continue
        src_rel = asset.get_str("source_file")
        if not src_rel:
            report.warnings.append(f"ximage {asset.name}: empty source_file skipped")
            continue
        src_path = resolve_under(project.root, src_rel)
        obj, gpu, dds, _dim = compile_texture(
            asset.name,
            src_path,
            fmt_name=asset.get_str("format", "DXT5"),
            generate_mips=bool(asset.properties.get("generate_mips", True)),
            alpha_mode=asset.get_str("alpha_mode", "auto"),
        )
        item = chunk.add_item(tex_type, asset.name, obj, gpu=gpu)
        tex_items[asset.name] = item
        stream_entries.append((item, f"{asset.name}.xetex", src_rel))
        report.textures_count += 1
        if dds is not None and bool(asset.properties.get("export_user_texture", True)):
            user_tex_out.mkdir(parents=True, exist_ok=True)
            dds_file = user_tex_out / f"{asset.name}.dds"
            dds_file.write_bytes(dds)
            report.files_built.append(str(dds_file.relative_to(out_dir)))

    # 2. Compile Materials -> APKF MAT v2
    mat_items: Dict[str, object] = {}
    for asset in gdt.by_type("material"):
        if not asset.enabled:
            continue
        tint_parts = [float(x) for x in asset.get_str("tint_color", "1 1 1 1").split()[:4]]
        while len(tint_parts) < 4:
            tint_parts.append(1.0)
        spec = MaterialSpec(
            name=asset.name,
            material_class=asset.get_str("material_class", "fx"),
            effect=asset.get_str("effect", "p_test_spec1_norm1_detail0"),
            diffuse_texture=asset.get_str("diffuse_texture", "none"),
            normal_texture=asset.get_str("normal_texture", "none"),
            specular_texture=asset.get_str("specular_texture", "none"),
            specular_power=float(asset.properties.get("specular_power", 16.0)),
            tint_color=(tint_parts[0], tint_parts[1], tint_parts[2], tint_parts[3]),
        )
        m_it = add_material_to_apkf(chunk, mat_type, spec, tex_items=tex_items)
        mat_items[asset.name] = m_it
        stream_entries.append((m_it, f"{asset.name}.mat", f"gdt/{asset.name}"))
        report.materials_count += 1

    # 3. Compile 3D Models -> APKF MESH v2 + MLTI v100
    for asset in gdt.by_type("xmodel"):
        if not asset.enabled:
            continue
        src_rel = asset.get_str("source_file")
        if not src_rel:
            continue
        src_path = resolve_under(project.root, src_rel)
        scale = float(asset.properties.get("scale", 1.0))
        default_mat = asset.get_str("default_material", "mod_default_mat")
        if src_path.suffix.lower() in (".gltf", ".glb"):
            geom = parse_gltf_or_glb(src_path, default_material=default_mat, scale=scale)
            geom.name = asset.name
        else:
            y_up = asset.get_str("up_axis", "z_up") == "y_up_gltf"
            geom = parse_obj(
                src_path.read_text(encoding="utf-8"),
                name=asset.name,
                default_material=default_mat,
                y_up_to_z_up=y_up,
                scale=scale,
            )
        lod1_arg = None
        lod1_rel = asset.get_str("lod1_source")
        if lod1_rel:
            lod1_path = resolve_under(project.root, lod1_rel)
            lod1_geom = parse_obj(lod1_path.read_text(encoding="utf-8"), name=asset.name, default_material=default_mat, scale=scale)
            lod1_arg = (lod1_geom, float(asset.properties.get("lod1_distance", 450.0)))
        mesh_it, mlti_it = add_model_to_apkf(chunk, mat_type, mesh_type, mlti_type, geom, mat_items, lod1=lod1_arg)
        stream_entries.append((mesh_it, f"{asset.name}_lod0.mesh", src_rel))
        stream_entries.append((mlti_it, f"{asset.name}.xemesh", src_rel))
        report.models_count += 1

    # 4. Compile Config Strings (Weapons, Vehicles, Hit Tables, Interactions) -> CFGS .cfgstrb + overrides json
    cfgs_bank = CfgsBank()
    cfg_overrides: Dict[str, Dict[str, str]] = {}
    for asset in gdt.by_type("weapon"):
        if not asset.enabled:
            continue
        kv = {str(k): str(v) for k, v in asset.properties.items()}
        key = f"WEAPONFILE:{asset.name}"
        cfgs_bank.upsert(key, kv)
        cfg_overrides[key] = kv
        report.weapons_count += 1
    for asset in gdt.by_type("vehicle"):
        if asset.enabled:
            kv = {str(k): str(v) for k, v in asset.properties.items()}
            key = f"VEHICLEFILE:{asset.name}"
            cfgs_bank.upsert(key, kv)
            cfg_overrides[key] = kv
    for asset in gdt.by_type("lochit"):
        if asset.enabled:
            kv = {str(k): str(v) for k, v in asset.properties.items()}
            key = f"MPLOCDMGTABLE:{asset.name}"
            cfgs_bank.upsert(key, kv)
            cfg_overrides[key] = kv
    for asset in gdt.by_type("interaction"):
        if asset.enabled:
            kv = {str(k): str(v) for k, v in asset.properties.items()}
            key = f"INTERACTIONFILE:{asset.name}"
            cfgs_bank.upsert(key, kv)
            cfg_overrides[key] = kv

    if cfgs_bank.files:
        cfgs_blob = build_cfgs(cfgs_bank)
        cfgs_item = chunk.add_item(cfgs_type, f"{project.mod_id}.cfgstrb", cfgs_blob)
        stream_entries.append((cfgs_item, f"{project.mod_id}.cfgstrb", "gdt/cfgs"))
        cfgs_json = out_dir / "config_overrides.json"
        cfgs_json.write_text(json.dumps(cfg_overrides, indent=2) + "\n", encoding="utf-8")
        report.files_built.append("config_overrides.json")

    # 5. Compile Scenes / Radiant Maps (.c3map / .map -> world MESH, .c3world, .scnb, .ents, dlmaps.txt)
    dlmap_rows: List[str] = []
    sp_levels: List[Dict[str, Any]] = []
    primary_base_map: str = ""
    primary_mode: str = "mp" if project.kind == "mp_map" else "sp"
    all_scene_entities: List[SceneEntity] = []
    for asset in gdt.by_type("scene"):
        if not asset.enabled:
            continue
        map_rel = asset.get_str("source_map")
        if not map_rel:
            continue
        map_path = resolve_under(project.root, map_rel)
        if map_path.suffix.lower() == ".map":
            rmap = parse_quake_cod_map(map_path.read_text(encoding="utf-8"), name=asset.name)
        else:
            rmap = RadiantMap.load_c3map(map_path)

        base_map_id = asset.get_str("base_map", "") or rmap.base_map
        scene_mode = asset.get_str("mode", rmap.mode or "mp")
        if base_map_id and not primary_base_map:
            primary_base_map = base_map_id
        primary_mode = scene_mode

        world_surfs, c3world = compile_map_geometry(rmap)
        c3world_path = out_dir / f"{asset.name}.c3world"
        c3world_path.write_text(json.dumps(c3world, indent=2) + "\n", encoding="utf-8")
        report.files_built.append(c3world_path.name)

        if world_surfs:
            world_geom = ModelGeometry(
                name=f"{asset.name}_world",
                surfaces=[
                    SurfaceGeometry(
                        material_name=s.material,
                        positions=s.positions,
                        normals=s.normals,
                        uvs=s.uvs,
                        indices=s.indices,
                    )
                    for s in world_surfs
                ],
            )
            w_mesh, w_mlti = add_model_to_apkf(chunk, mat_type, mesh_type, mlti_type, world_geom, mat_items)
            stream_entries.append((w_mesh, f"{asset.name}_world.mesh", map_rel))
            stream_entries.append((w_mlti, f"{asset.name}_world.xemesh", map_rel))

        scene_ents = rmap.to_scene_entities()
        all_scene_entities.extend(scene_ents)
        report.entities_count += len(scene_ents)
        scnb_bytes = build_scnb(scene_ents)
        scnb_it = chunk.add_item(scnb_type, f"{asset.name}.scnb", scnb_bytes)
        stream_entries.append((scnb_it, f"{asset.name}.scnb", map_rel))

        ents_path = out_dir / "overrides" / f"{asset.name}.ents"
        ents_path.parent.mkdir(parents=True, exist_ok=True)
        ents_path.write_text(build_ents_override(asset.name, scene_ents), encoding="utf-8")
        report.files_built.append(f"overrides/{asset.name}.ents")

        forge_objects_payload = []
        for fobj in rmap.forge_objects:
            spec = fobj.palette_spec()
            forge_objects_payload.append({
                "id": fobj.object_id,
                "palette_id": fobj.palette_id,
                "classname": spec.classname if spec else "forge_object",
                "origin": [round(float(x), 3) for x in fobj.origin],
                "angles": [round(float(x), 3) for x in fobj.angles],
                "physics_mode": fobj.physics_mode,
                "cost": spec.cost if spec else 15,
                "respawn_time": fobj.respawn_time,
                "channel": fobj.channel,
                "team": fobj.team,
            })
        forge_layout_path = out_dir / "forge_layout.json"
        forge_layout_path.write_text(
            json.dumps(
                {
                    "format": "cod3_forge_layout_v1",
                    "map_id": asset.name,
                    "base_map": base_map_id,
                    "mode": scene_mode,
                    "objects": forge_objects_payload,
                },
                indent=2,
            ) + "\n",
            encoding="utf-8",
        )
        report.files_built.append("forge_layout.json")

        if rmap.forge_objects:
            report.forge_objects_count += len(rmap.forge_objects)
            forge_c3s = generate_forge_c3s(asset.name, rmap.forge_objects)
            forge_ir = compile_c3s(forge_c3s, script_name=f"forge_{asset.name}")
            forge_ir_rel = f"scripts/forge_{asset.name}.c3sir"
            forge_ir_path = out_dir / forge_ir_rel
            forge_ir_path.parent.mkdir(parents=True, exist_ok=True)
            forge_ir_path.write_text(json.dumps(forge_ir, indent=2) + "\n", encoding="utf-8")
            report.files_built.append(forge_ir_rel)
            compiled_scripts.append(forge_ir_rel)

        if scene_mode == "mp":
            location_label = f"Variant ({base_map_id})" if base_map_id else "Forge Map"
            dlmap_rows.append(format_dlmaps_line(
                pack_id=asset.get_str("pack_id", project.mod_id),
                map_id=asset.name,
                display_name=asset.get_str("display_name", project.display_name),
                pak_name=f"{project.mod_id}.cod",
                title=project.display_name,
                location=location_label,
                language="en",
            ))
        else:
            sp_levels.append({
                "id": asset.name,
                "display_name": asset.get_str("display_name", project.display_name),
                "base_map": base_map_id,
                "archive": f"{project.mod_id}.cod",
                "ents_override": f"overrides/{asset.name}.ents",
                "c3world": f"{asset.name}.c3world",
                "max_local_players": project.max_local_players,
            })

    if dlmap_rows:
        mp_dir = out_dir / "mp"
        mp_dir.mkdir(parents=True, exist_ok=True)
        dlmaps_path = mp_dir / "dlmaps.txt"
        dlmaps_path.write_text("\n".join(dlmap_rows) + "\n", encoding="utf-8")
        report.files_built.append("mp/dlmaps.txt")

    if sp_levels:
        sp_dir = out_dir / "sp"
        sp_dir.mkdir(parents=True, exist_ok=True)
        sp_path = sp_dir / "custom_levels.json"
        sp_path.write_text(json.dumps({"levels": sp_levels}, indent=2) + "\n", encoding="utf-8")
        report.files_built.append("sp/custom_levels.json")

    # 6. Compile Audio Banks (NSLB PCM16 .wbk)
    banks: Dict[str, List[WaveInput]] = {}
    for asset in gdt.by_type("soundbank"):
        if not asset.enabled:
            continue
        wav_rel = asset.get_str("source_wav")
        if not wav_rel:
            continue
        wav_path = resolve_under(project.root, wav_rel)
        bank_id = asset.get_str("bank_name", f"{project.mod_id}_snd")
        p_map: Dict[int, float] = {}
        for pname, pbit in PARAM_NAME_TO_BIT.items():
            if pname in asset.properties:
                p_map[pbit] = float(asset.properties[pname])
        banks.setdefault(bank_id, []).append(WaveInput(
            name=asset.name,
            wav_path=wav_path,
            category=asset.get_str("category", "weapons"),
            streamed=bool(asset.properties.get("streamed", False)),
            looped=bool(asset.properties.get("looped", False)),
            is_3d=bool(asset.properties.get("is_3d", True)),
            params=p_map,
        ))
        report.waves_count += 1

    audio_manifest: List[str] = []
    for bank_id, waves in sorted(banks.items()):
        wbk_rel = f"sounds/{bank_id}.wbk"
        wbk_path = out_dir / wbk_rel
        build_nslb(bank_id, waves, wbk_path)
        report.files_built.append(wbk_rel)
        audio_manifest.append(wbk_rel)

    # 7. Compile Localized String Tables -> STRT + STRING KAPF section + .loc JSON
    all_strt_blobs: List[Tuple[str, bytes, str]] = []
    merged_loc: Dict[str, Dict[str, str]] = {}
    for asset in gdt.by_type("stringtable"):
        if not asset.enabled:
            continue
        src_csv = asset.get_str("source_csv")
        lang = asset.get_str("language", "en")
        if src_csv:
            per_lang = load_csv_strings(resolve_under(project.root, src_csv), language=lang)
        else:
            raw_json = json.loads(asset.get_str("entries_json", "{}") or "{}")
            per_lang = {lang: {str(k): str(v) for k, v in raw_json.items()}}
        for lcode, entries in per_lang.items():
            merged_loc.setdefault(lcode, {}).update(entries)
            st_blob = build_strt(StringTable(name=asset.name, language=lcode, entries=entries))
            all_strt_blobs.append((f"{asset.name}_{lcode}.strt", st_blob, src_csv or "gdt"))
    if merged_loc:
        loc_path = out_dir / "localized" / "strings.loc"
        write_loc_json(loc_path, merged_loc)
        report.files_built.append("localized/strings.loc")

    # 8. Compile .c3s Mod Scripts -> .c3sir JSON bytecode
    for asset in gdt.by_type("script"):
        if not asset.enabled:
            continue
        src_rel = asset.get_str("source_file")
        if not src_rel:
            continue
        src_path = resolve_under(project.root, src_rel)
        ir_rel = f"scripts/{src_path.stem}.c3sir"
        compile_c3s_file(src_path, out_dir / ir_rel)
        compiled_scripts.append(ir_rel)
        report.files_built.append(ir_rel)

    # 9. Link KAPF 2.06 .cod Archive via tools/cod_convert/{kapf,apkf}.py
    apkf_bytes = apkf.build(chunk)
    apkf.parse(apkf_bytes)  # verify relocatable round-trip!
    dir_entries = [
        apkf.directory_entry(chunk, it, 0, ename, esrc, size_a=len(it.obj) + len(it.gpu or b"") if (len(it.obj) != 0x60) else None)
        for it, ename, esrc in stream_entries
    ]
    stream_chunk = kapf.Chunk(data=apkf_bytes, slot=max(0x40000, len(apkf_bytes) + 0x1000), flags=0x82)
    sections = [kapf.Section(name="", chunks=[stream_chunk], entries=dir_entries)]
    if all_strt_blobs:
        # Build STRING section cleanly using first STRT blob (named section rule)
        str_name, str_blob, str_src = all_strt_blobs[0]
        sections.append(kapf.new_named_section("STRING", [(str_name, str_src, str_blob)]))
    if audio_manifest:
        audio_ref = "\x00".join(audio_manifest).encode("latin-1") + b"\x00"
        sections.append(kapf.new_named_section("AUDIO", [(f"{project.mod_id}.audio", "gdt/audio", audio_ref)]))

    arc = kapf.Archive(sections=sections, builder="COD3MODTOOLS", align=kapf.SMALL_ALIGN)
    kapf.write(arc, str(report.cod_path))
    kapf.read(str(report.cod_path))  # verify archive integrity!
    report.files_built.append(report.cod_path.name)

    # Emit STFS wrapper header metadata compatible with c3w/addons.py if desired
    hdr_path = out_dir / "stfs_header.bin"
    hdr_path.write_bytes(build_stfs_content_header(project.mod_id, project.display_name))
    report.files_built.append("stfs_header.bin")

    # 10. Compute MP compatibility SHA-256 digest & write runtime mod.json
    hasher = hashlib.sha256()
    for rel in sorted(report.files_built):
        fp = out_dir / rel
        if fp.is_file():
            hasher.update(rel.encode("utf-8"))
            hasher.update(sha256_file(fp).encode("ascii"))
    report.mp_compat_sha256 = hasher.hexdigest()

    mod_manifest = {
        "schema": "cod3_mod_package_v1",
        "id": project.mod_id,
        "kind": "mod" if project.kind != "mp_map" else "map_pack",
        "mod_type": project.kind,
        "display_name": project.display_name,
        "author": project.author,
        "version": project.version,
        "description": project.description,
        "platforms": ["linux", "windows"],
        "supports_sp": project.supports_sp,
        "supports_mp": project.supports_mp,
        "max_local_players": project.max_local_players,
        "gametypes": list(project.gametypes),
        "archive": report.cod_path.name,
        "playable_map_id": project.mod_id,
        "base_map": primary_base_map,
        "is_map_variant": bool(primary_base_map),
        "map_mode": primary_mode,
        "sp_levels": "sp/custom_levels.json" if sp_levels else "",
        "forge_objects_count": report.forge_objects_count,
        "scripts": compiled_scripts,
        "sound_banks": audio_manifest,
        "dlmaps": "mp/dlmaps.txt" if dlmap_rows else None,
        "mp_compat_sha256": report.mp_compat_sha256,
        "fps_independent": True,
    }
    (out_dir / "mod.json").write_text(json.dumps(mod_manifest, indent=2) + "\n", encoding="utf-8")
    report.files_built.append("mod.json")

    # Optional non-destructive deploy into explicit game userdata folder
    if install_addons_dir is not None:
        dest = resolve_under(install_addons_dir, project.mod_id)
        if dest.exists():
            shutil.rmtree(dest)
        shutil.copytree(out_dir, dest)
        _register_in_mods_active(install_addons_dir.parent, project.mod_id, report.mp_compat_sha256)
    if install_user_textures_dir is not None and user_tex_out.is_dir():
        dest_tex = resolve_under(install_user_textures_dir, project.mod_id)
        if dest_tex.exists():
            shutil.rmtree(dest_tex)
        shutil.copytree(user_tex_out, dest_tex)

    return report


def _register_in_mods_active(userdata_root: Path, mod_id: str, digest: str) -> None:
    """Register or refresh `mod_id` in `userdata/mods_active.json` matching C++ ModLoader::LoadRegistry."""
    userdata_root.mkdir(parents=True, exist_ok=True)
    reg_path = userdata_root / "mods_active.json"
    entries: List[Dict[str, str]] = []
    if reg_path.is_file():
        try:
            raw = json.loads(reg_path.read_text(encoding="utf-8"))
            if isinstance(raw, dict) and isinstance(raw.get("active_mods"), list):
                for item in raw["active_mods"]:
                    if isinstance(item, dict) and item.get("id"):
                        entries.append({"id": str(item["id"]), "digest": str(item.get("digest", ""))})
        except Exception:
            entries = []
    entries = [e for e in entries if e["id"].lower() != mod_id.lower()]
    entries.append({"id": mod_id, "digest": digest})
    reg_path.write_text(json.dumps({"active_mods": entries}, indent=2) + "\n", encoding="utf-8")
