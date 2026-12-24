"""CoD3 Mod & Custom Map Project Manager (portable, Linux + Windows, SP + MP + 4P split-screen)."""
from __future__ import annotations

import hashlib
import json
import math
import struct
import wave
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

from . import SUPPORTED_MP_GAMETYPES, TOOL_VERSION
from .gdt import GdtDatabase
from .paths import ModWorkspacePaths, PathSafetyError, safe_relpath, unique_case_folded


PROJECT_KINDS = ("mod", "mp_map", "sp_level", "asset_pack")


def _make_starter_wav(path: Path, freq_hz: float = 440.0, duration_s: float = 0.25, rate: int = 22050) -> None:
    """Write a clean synthetic 16-bit mono PCM WAV click/tone for zero-dependency mod templates."""
    path.parent.mkdir(parents=True, exist_ok=True)
    n_frames = int(rate * duration_s)
    samples = bytearray()
    for i in range(n_frames):
        env = max(0.0, 1.0 - (i / max(1, n_frames)))
        val = int(12000 * env * math.sin(2.0 * math.pi * freq_hz * i / rate))
        samples.extend(struct.pack("<h", val))
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(rate)
        wf.writeframes(bytes(samples))


def _make_starter_png_rgba(path: Path, w: int = 64, h: int = 64) -> None:
    """Write a tiny valid RGBA PNG checkerboard using zlib (no external image libs needed)."""
    import zlib

    path.parent.mkdir(parents=True, exist_ok=True)
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for x in range(w):
            tile = ((x >> 3) ^ (y >> 3)) & 1
            c = (210, 145, 55, 255) if tile else (42, 48, 56, 255)
            rows.extend(c)

    def chunk(tag: bytes, payload: bytes) -> bytes:
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(rows))
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    path.write_bytes(data)


@dataclass
class ModProject:
    """Represents a self-contained CoD3 mod / custom map project directory."""

    root: Path
    mod_id: str
    display_name: str
    kind: str = "mp_map"
    author: str = "Modder"
    version: str = "1.0.0"
    description: str = ""
    platforms: List[str] = field(default_factory=lambda: ["linux", "windows"])
    supports_sp: bool = True
    supports_mp: bool = True
    max_local_players: int = 4
    gametypes: List[str] = field(default_factory=lambda: ["dm", "tdm", "dom", "ctf", "hq", "war"])
    dependencies: List[str] = field(default_factory=list)
    gdt_files: List[str] = field(default_factory=lambda: ["gdt/assets.gdt"])

    def validate(self) -> List[str]:
        issues: List[str] = []
        try:
            safe_relpath(self.mod_id)
        except PathSafetyError as exc:
            issues.append(str(exc))
        if self.kind not in PROJECT_KINDS:
            issues.append(f"invalid project kind: {self.kind!r}")
        if not 1 <= int(self.max_local_players) <= 4:
            issues.append(f"max_local_players must be 1..4 (split-screen rule), got {self.max_local_players}")
        for gt in self.gametypes:
            if gt not in SUPPORTED_MP_GAMETYPES:
                issues.append(f"unsupported MP gametype: {gt!r}")
        for p in ("linux", "windows"):
            if p not in self.platforms:
                issues.append(f"missing required platform target {p!r} (both Linux & Windows required)")
        rel_files: list[str] = []
        for f in self.root.rglob("*"):
            if f.is_file():
                rel_files.append(str(f.relative_to(self.root)).replace("\\", "/"))
        issues.extend(unique_case_folded(rel_files))
        for gdt_rel in self.gdt_files:
            gp = self.root / safe_relpath(gdt_rel)
            if not gp.is_file():
                issues.append(f"missing GDT file: {gdt_rel}")
            else:
                db = GdtDatabase.load(gp)
                issues.extend(db.validate())
        return issues

    def load_merged_gdt(self) -> GdtDatabase:
        merged = GdtDatabase(name=self.mod_id)
        for gdt_rel in self.gdt_files:
            gp = self.root / safe_relpath(gdt_rel)
            if gp.is_file():
                sub = GdtDatabase.load(gp)
                for a in sub.assets.values():
                    merged.assets[a.name.lower()] = a
        return merged

    def manifest_dict(self) -> Dict[str, Any]:
        return {
            "schema": "cod3_mod_project_v1",
            "tool_version": TOOL_VERSION,
            "id": self.mod_id,
            "display_name": self.display_name,
            "kind": self.kind,
            "author": self.author,
            "version": self.version,
            "description": self.description,
            "platforms": list(self.platforms),
            "supports_sp": self.supports_sp,
            "supports_mp": self.supports_mp,
            "max_local_players": self.max_local_players,
            "gametypes": list(self.gametypes),
            "dependencies": list(self.dependencies),
            "gdt_files": list(self.gdt_files),
            "updated_utc": datetime.now(timezone.utc).isoformat(),
        }

    def save_manifest(self) -> None:
        self.root.mkdir(parents=True, exist_ok=True)
        (self.root / "mod_project.json").write_text(
            json.dumps(self.manifest_dict(), indent=2) + "\n", encoding="utf-8"
        )

    @classmethod
    def load(cls, project_dir: Path) -> "ModProject":
        manifest_path = project_dir / "mod_project.json"
        if not manifest_path.is_file():
            raise FileNotFoundError(f"not a CoD3 mod project: {manifest_path}")
        raw = json.loads(manifest_path.read_text(encoding="utf-8"))
        return cls(
            root=project_dir.resolve(),
            mod_id=str(raw["id"]),
            display_name=str(raw.get("display_name", raw["id"])),
            kind=str(raw.get("kind", "mod")),
            author=str(raw.get("author", "Modder")),
            version=str(raw.get("version", "1.0.0")),
            description=str(raw.get("description", "")),
            platforms=list(raw.get("platforms", ["linux", "windows"])),
            supports_sp=bool(raw.get("supports_sp", True)),
            supports_mp=bool(raw.get("supports_mp", True)),
            max_local_players=int(raw.get("max_local_players", 4)),
            gametypes=list(raw.get("gametypes", ["dm", "tdm", "dom", "ctf", "hq", "war"])),
            dependencies=list(raw.get("dependencies", [])),
            gdt_files=list(raw.get("gdt_files", ["gdt/assets.gdt"])),
        )


def _starter_c3map(mod_id: str, display_name: str, gametypes: List[str]) -> Dict[str, Any]:
    """Generate a clean synthetic Radiant `.c3map` starter arena with SP/MP/4P split-screen entities."""
    gt_str = " ".join(gametypes)
    brushes = [
        # Floor slab: [-512, 512] x [-512, 512] x [-32, 0]
        {
            "id": 1,
            "name": "arena_floor",
            "material": f"{mod_id}_floor_mat",
            "bounds": [[-512.0, -512.0, -32.0], [512.0, 512.0, 0.0]],
        },
        # Center cover bunker block
        {
            "id": 2,
            "name": "center_cover",
            "material": f"{mod_id}_wall_mat",
            "bounds": [[-96.0, -96.0, 0.0], [96.0, 96.0, 96.0]],
        },
        # Perimeter walls
        {"id": 3, "name": "wall_north", "material": f"{mod_id}_wall_mat", "bounds": [[-512.0, 480.0, 0.0], [512.0, 512.0, 192.0]]},
        {"id": 4, "name": "wall_south", "material": f"{mod_id}_wall_mat", "bounds": [[-512.0, -512.0, 0.0], [512.0, -480.0, 192.0]]},
        {"id": 5, "name": "wall_east", "material": f"{mod_id}_wall_mat", "bounds": [[480.0, -480.0, 0.0], [512.0, 480.0, 192.0]]},
        {"id": 6, "name": "wall_west", "material": f"{mod_id}_wall_mat", "bounds": [[-512.0, -480.0, 0.0], [-480.0, 480.0, 192.0]]},
    ]
    entities = [
        {
            "id": 1,
            "classname": "worldspawn",
            "origin": [0.0, 0.0, 0.0],
            "angles": [0.0, 0.0, 0.0],
            "kv": {"message": display_name, "gametypes": gt_str, "ambient": "0.25 0.25 0.28"},
        },
        {"id": 2, "classname": "info_player_start", "origin": [-320.0, 0.0, 16.0], "angles": [0.0, 0.0, 0.0], "kv": {"splitscreen_slot": "0"}},
        {"id": 3, "classname": "spawn_tdm_allies", "origin": [-360.0, -120.0, 16.0], "angles": [0.0, 0.0, 0.0], "kv": {"gametypes": gt_str}},
        {"id": 4, "classname": "spawn_tdm_allies", "origin": [-360.0, 120.0, 16.0], "angles": [0.0, 0.0, 0.0], "kv": {"gametypes": gt_str}},
        {"id": 5, "classname": "spawn_tdm_axis", "origin": [360.0, -120.0, 16.0], "angles": [0.0, 180.0, 0.0], "kv": {"gametypes": gt_str}},
        {"id": 6, "classname": "spawn_tdm_axis", "origin": [360.0, 120.0, 16.0], "angles": [0.0, 180.0, 0.0], "kv": {"gametypes": gt_str}},
        {"id": 7, "classname": "spawn_dm", "origin": [0.0, -320.0, 16.0], "angles": [0.0, 90.0, 0.0], "kv": {"gametypes": "dm"}},
        {"id": 8, "classname": "spawn_dm", "origin": [0.0, 320.0, 16.0], "angles": [0.0, -90.0, 0.0], "kv": {"gametypes": "dm"}},
        {"id": 9, "classname": "hq_point", "origin": [0.0, 0.0, 100.0], "angles": [0.0, 0.0, 0.0], "kv": {"gametypes": "hq", "radius": "128"}},
        {"id": 10, "classname": "war_flag", "origin": [0.0, 0.0, 100.0], "angles": [0.0, 0.0, 0.0], "kv": {"gametypes": "war", "script_label": "flag_center"}},
        {"id": 11, "classname": "ctf_flag_allies", "origin": [-380.0, 0.0, 16.0], "angles": [0.0, 0.0, 0.0], "kv": {"gametypes": "ctf"}},
        {"id": 12, "classname": "ctf_flag_axis", "origin": [380.0, 0.0, 16.0], "angles": [0.0, 180.0, 0.0], "kv": {"gametypes": "ctf"}},
        {"id": 13, "classname": "dom_flag", "origin": [-220.0, -220.0, 16.0], "angles": [0.0, 0.0, 0.0], "kv": {"gametypes": "dom", "label": "A"}},
        {"id": 14, "classname": "light", "origin": [0.0, 0.0, 280.0], "angles": [0.0, 0.0, 0.0], "kv": {"light": "450", "color": "1.0 0.94 0.85"}},
        {"id": 15, "classname": "trigger_multiple", "origin": [0.0, 0.0, 112.0], "angles": [0.0, 0.0, 0.0], "kv": {"targetname": "center_zone", "wait": "1.0", "radius": "110"}},
    ]
    return {
        "format": "cod3_c3map",
        "version": 1,
        "name": mod_id,
        "display_name": display_name,
        "grid_size": 16,
        "camera": {"origin": [-420.0, -420.0, 260.0], "yaw": 45.0, "pitch": -25.0},
        "brushes": brushes,
        "patches": [],
        "entities": entities,
    }


def _starter_c3s(mod_id: str) -> str:
    return f"""// CoD3 Mod Script (.c3s) for {mod_id}
// Runs on fixed 60 Hz simulation ticks (FPS-independent across 30/60/144/uncapped)
// and tracks each split-screen player (player_index 0..3) independently.

on level_init(map_name, gametype) {{
    hud_print(0, "Loaded CoD3 mod: {mod_id}");
    set_cvar("g_modActive", "{mod_id}");
}}

on player_spawn(player_index) {{
    // Initialize per-player split-screen state for player_index in 0..3
    hud_print(player_index, "Mod active on local viewport");
}}

on trigger(trigger_id, player_index) {{
    if (trigger_id == "center_zone") {{
        play_sound("mod_click", player_index);
    }}
}}

on tick(dt_sec) {{
    // Fixed 60 Hz logic step (dt_sec = 1/60)
}}
"""


def create_project(
    workspace: ModWorkspacePaths,
    mod_id: str,
    display_name: str,
    kind: str = "mp_map",
    author: str = "Modder",
    gametypes: Optional[List[str]] = None,
    overwrite: bool = False,
) -> ModProject:
    """Create a complete BO3-Mod-Tools-style workspace folder for a new CoD3 mod/map."""
    clean_id = str(safe_relpath(mod_id)).replace("/", "_")
    if kind not in PROJECT_KINDS:
        raise ValueError(f"invalid project kind: {kind!r}")
    workspace.ensure_dirs()
    proj_dir = workspace.mod_dir(clean_id)
    if proj_dir.exists() and not overwrite:
        raise FileExistsError(f"mod project already exists: {proj_dir}")

    for sub in ("gdt", "map_source", "scripts", "textures", "models", "sounds", "localized", "build"):
        (proj_dir / sub).mkdir(parents=True, exist_ok=True)

    # Starter synthetic assets so a new project compiles and links immediately out of the box.
    _make_starter_png_rgba(proj_dir / "textures" / f"{clean_id}_grid.png", 64, 64)
    _make_starter_wav(proj_dir / "sounds" / "mod_click.wav", 660.0, 0.15)
    (proj_dir / "models" / f"{clean_id}_crate.obj").write_text(
        "# Starter crate mesh (CoD3 Mod Tools)\n"
        "o mod_crate\n"
        "v -16 -16 0\nv 16 -16 0\nv 16 16 0\nv -16 16 0\n"
        "v -16 -16 32\nv 16 -16 32\nv 16 16 32\nv -16 16 32\n"
        "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
        "vn 0 0 1\nvn 0 0 -1\nvn 0 -1 0\nvn 1 0 0\nvn 0 1 0\nvn -1 0 0\n"
        "f 5/1/1 6/2/1 7/3/1\nf 5/1/1 7/3/1 8/4/1\n"
        "f 1/1/2 4/4/2 3/3/2\nf 1/1/2 3/3/2 2/2/2\n"
        "f 1/1/3 2/2/3 6/3/3\nf 1/1/3 6/3/3 5/4/3\n"
        "f 2/1/4 3/2/4 7/3/4\nf 2/1/4 7/3/4 6/4/4\n"
        "f 3/1/5 4/2/5 8/3/5\nf 3/1/5 8/3/5 7/4/5\n"
        "f 4/1/6 1/2/6 5/3/6\nf 4/1/6 5/3/6 8/4/6\n",
        encoding="utf-8",
    )

    gts = list(gametypes or ["dm", "tdm", "dom", "ctf", "hq", "war"])
    map_data = _starter_c3map(clean_id, display_name, gts)
    map_rel = f"map_source/{clean_id}.c3map"
    (proj_dir / map_rel).write_text(json.dumps(map_data, indent=2) + "\n", encoding="utf-8")

    script_rel = f"scripts/{clean_id}.c3s"
    (proj_dir / script_rel).write_text(_starter_c3s(clean_id), encoding="utf-8")

    csv_rel = f"localized/{clean_id}_strings.csv"
    (proj_dir / csv_rel).write_text(
        f"key,en,fr,de,it,es,ja\n"
        f"MOD_{clean_id.upper()}_TITLE,{display_name},{display_name},{display_name},{display_name},{display_name},{display_name}\n"
        f"WEAPON_{clean_id.upper()}_CARBINE,Mod M1A1 Carbine,Carabine Mod M1A1,Mod M1A1 Karabiner,Carabina Mod M1A1,Carabina Mod M1A1,Mod Carbine\n",
        encoding="utf-8",
    )

    db = GdtDatabase(name=clean_id)
    db.add_asset(
        f"{clean_id}_grid",
        "ximage",
        {
            "source_file": f"textures/{clean_id}_grid.png",
            "format": "DXT5",
            "generate_mips": True,
            "export_user_texture": True,
            "target_pack": clean_id,
        },
        notes="Starter diffuse grid texture",
    )
    db.add_asset(
        f"{clean_id}_floor_mat",
        "material",
        {
            "material_class": "fx",
            "effect": "p_test_spec1_norm1_detail0",
            "diffuse_texture": f"{clean_id}_grid",
            "specular_power": 12.0,
        },
        notes="Starter floor material",
    )
    db.add_asset(
        f"{clean_id}_wall_mat",
        "material",
        {
            "material_class": "fx",
            "effect": "p_test_spec1_norm1_detail0",
            "diffuse_texture": f"{clean_id}_grid",
            "specular_power": 8.0,
        },
        notes="Starter wall material",
    )
    db.add_asset(
        f"{clean_id}_crate",
        "xmodel",
        {
            "source_file": f"models/{clean_id}_crate.obj",
            "up_axis": "z_up",
            "default_material": f"{clean_id}_wall_mat",
        },
        notes="Starter crate xmodel",
    )
    db.add_asset(
        f"mod_{clean_id}_carbine",
        "weapon",
        {
            "displayName": f"WEAPON_{clean_id.upper()}_CARBINE",
            "damage": 42,
            "damageMP": 36,
            "fireTime": 0.11,
            "fireTimeMP": 0.11,
            "clipSize": 15,
            "fireSound": "mod_click",
        },
        notes="Example modded weapon definition",
    )
    db.add_asset(
        "mod_click",
        "soundbank",
        {
            "bank_name": f"{clean_id}_snd",
            "source_wav": "sounds/mod_click.wav",
            "category": "ui",
            "streamed": False,
        },
        notes="Starter PCM16 sound effect",
    )
    db.add_asset(
        f"{clean_id}_strings",
        "stringtable",
        {"source_csv": csv_rel, "language": "all"},
        notes="Localized mod strings",
    )
    db.add_asset(
        clean_id,
        "scene",
        {
            "source_map": map_rel,
            "mode": "mp" if kind == "mp_map" else "sp",
            "display_name": display_name,
            "supported_gametypes": " ".join(gts),
            "pack_id": clean_id,
            "supports_splitscreen_4p": True,
        },
        notes="Main level/map scene",
    )
    db.add_asset(
        f"{clean_id}_main_script",
        "script",
        {
            "source_file": script_rel,
            "scope": "both",
            "entry_point": "level_init",
            "fixed_step_hz": 60,
            "splitscreen_aware": True,
        },
        notes="Main FPS-independent mod gameplay script",
    )
    db.save(proj_dir / "gdt" / "assets.gdt")

    proj = ModProject(
        root=proj_dir.resolve(),
        mod_id=clean_id,
        display_name=display_name,
        kind=kind,
        author=author,
        description=f"CoD3 {kind} created by CoD3 Mod Tools {TOOL_VERSION}",
        supports_sp=(kind != "mp_map" or True),
        supports_mp=(kind != "sp_level" or True),
        max_local_players=4,
        gametypes=gts,
    )
    proj.save_manifest()
    return proj


def list_projects(workspace: ModWorkspacePaths) -> List[ModProject]:
    """Return all valid mod projects discovered in `workspace.mods_root`."""
    if not workspace.mods_root.is_dir():
        return []
    found: List[ModProject] = []
    for child in sorted(workspace.mods_root.iterdir(), key=lambda p: p.name.lower()):
        if child.is_dir() and (child / "mod_project.json").is_file():
            try:
                found.append(ModProject.load(child))
            except (OSError, KeyError, ValueError):
                continue
    return found


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()
