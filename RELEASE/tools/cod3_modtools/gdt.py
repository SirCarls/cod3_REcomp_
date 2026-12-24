"""BO3 APE-style Asset Property Database (GDT JSON) for Call of Duty 3.

Supports all CoD3 moddable asset types with schema metadata, grouped fields, multi-player
twin synchronization hints, validation, search/filtering, and clean JSON persistence.
"""
from __future__ import annotations

import copy
import json
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional, Tuple


ASSET_TYPES: Tuple[str, ...] = (
    "weapon",
    "vehicle",
    "lochit",
    "interaction",
    "ximage",
    "material",
    "xmodel",
    "soundbank",
    "stringtable",
    "scene",
    "script",
)

# Organized property groups shown in APE tabs. Any additional keys imported from a real
# .cfgstrb (all 356 weapon keys, vehicle keys, etc.) are preserved in "custom_keys".
SCHEMA_DEFS: Dict[str, Dict[str, Any]] = {
    "weapon": {
        "display": "Weapon Definition (CFGS WEAPONFILE)",
        "groups": {
            "Identity": {
                "displayName": {"type": "str", "default": "MOD_WEAPON", "desc": "Localized display key"},
                "weaponType": {"type": "enum", "choices": ["bullet", "grenade", "projectile", "turret", "melee"], "default": "bullet"},
                "weaponClass": {"type": "enum", "choices": ["rifle", "smg", "mg", "sniper", "pistol", "spread", "grenade", "rocketlauncher", "turret", "item"], "default": "rifle"},
                "offhandClass": {"type": "enum", "choices": ["None", "Frag Grenade", "Smoke Grenade"], "default": "None"},
                "fireType": {"type": "enum", "choices": ["Full Auto", "Single Shot", "2-Round Burst", "3-Round Burst"], "default": "Full Auto"},
                "inventoryType": {"type": "enum", "choices": ["primary", "altmode", "item", "offhand"], "default": "primary"},
            },
            "Damage & Range": {
                "damage": {"type": "int", "default": 40, "min": 0, "max": 10000},
                "damageMP": {"type": "int", "default": 35, "min": 0, "max": 10000},
                "minDamage": {"type": "int", "default": 25, "min": 0, "max": 10000},
                "minDamageMP": {"type": "int", "default": 22, "min": 0, "max": 10000},
                "maxDamageRange": {"type": "float", "default": 1200.0},
                "minDamageRange": {"type": "float", "default": 2400.0},
                "meleeDamage": {"type": "int", "default": 135},
                "playerDamage": {"type": "int", "default": 40},
                "locNone": {"type": "float", "default": 1.0},
                "locHead": {"type": "float", "default": 1.4},
                "locNeck": {"type": "float", "default": 1.2},
                "locTorsoUpper": {"type": "float", "default": 1.0},
                "locTorsoLower": {"type": "float", "default": 1.0},
            },
            "Timing & Firing": {
                "fireTime": {"type": "float", "default": 0.095, "desc": "Seconds between shots (SP)"},
                "fireTimeMP": {"type": "float", "default": 0.095, "desc": "Seconds between shots (MP)"},
                "reloadTime": {"type": "float", "default": 2.1},
                "reloadEmptyTime": {"type": "float", "default": 2.6},
                "reloadAddTime": {"type": "float", "default": 0.0},
                "dropTime": {"type": "float", "default": 0.45},
                "raiseTime": {"type": "float", "default": 0.55},
                "firstRaiseTime": {"type": "float", "default": 0.75},
                "fireDelay": {"type": "float", "default": 0.0},
            },
            "Ammo & Magazines": {
                "ammoName": {"type": "str", "default": "mod_ammo"},
                "clipName": {"type": "str", "default": "mod_clip"},
                "clipSize": {"type": "int", "default": 30, "min": 1, "max": 999},
                "maxAmmo": {"type": "int", "default": 240, "min": 0, "max": 9999},
                "startAmmo": {"type": "int", "default": 120, "min": 0, "max": 9999},
                "shotCount": {"type": "int", "default": 1, "min": 1, "max": 64},
            },
            "ADS & Movement": {
                "adsZoomFov": {"type": "float", "default": 55.0},
                "adsZoomInFrac": {"type": "float", "default": 0.5},
                "adsZoomOutFrac": {"type": "float", "default": 0.4},
                "adsTransInTime": {"type": "float", "default": 0.2},
                "adsTransOutTime": {"type": "float", "default": 0.2},
                "adsAimPitch": {"type": "float", "default": 0.0},
                "moveSpeedScale": {"type": "float", "default": 0.95},
                "adsMoveSpeedScale": {"type": "float", "default": 0.65},
            },
            "Spread & Recoil": {
                "hipSpreadStandMin": {"type": "float", "default": 2.0},
                "hipSpreadDuckedMin": {"type": "float", "default": 1.5},
                "hipSpreadProneMin": {"type": "float", "default": 1.0},
                "hipSpreadMax": {"type": "float", "default": 8.0},
                "hipSpreadDecayRate": {"type": "float", "default": 4.0},
                "hipSpreadFireAdd": {"type": "float", "default": 0.65},
                "adsSpread": {"type": "float", "default": 0.1},
                "viewKickPitchMin": {"type": "float", "default": 0.2},
                "viewKickPitchMax": {"type": "float", "default": 0.9},
                "viewKickYawMin": {"type": "float", "default": -0.4},
                "viewKickYawMax": {"type": "float", "default": 0.4},
                "gunKickPitchMin": {"type": "float", "default": 0.15},
                "gunKickPitchMax": {"type": "float", "default": 0.65},
            },
            "Visuals, Sound & FX": {
                "gunModel": {"type": "str", "default": "viewmodel_mod_rifle"},
                "worldModel": {"type": "str", "default": "weapon_mod_rifle"},
                "handModel": {"type": "str", "default": "viewmodel_hands_default"},
                "fireSound": {"type": "str", "default": "weap_mod_fire"},
                "fireSoundPlayer": {"type": "str", "default": "weap_mod_fire_plr"},
                "reloadSound": {"type": "str", "default": "weap_mod_reload"},
                "viewFlashEffect": {"type": "str", "default": "fx_muzzleflash"},
                "worldFlashEffect": {"type": "str", "default": "fx_muzzleflash_world"},
                "reticleCenter": {"type": "str", "default": "reticle_center"},
            },
        },
    },
    "vehicle": {
        "display": "Vehicle Config (CFGS VEHICLEFILE / VEHICLEPHYSICSFILE)",
        "groups": {
            "Core": {
                "type": {"type": "enum", "choices": ["tank", "4wheel", "halftrack", "boat"], "default": "4wheel"},
                "model": {"type": "str", "default": "v_mod_jeep"},
                "health": {"type": "int", "default": 1000},
                "maxSpeed": {"type": "float", "default": 32.0},
                "accel": {"type": "float", "default": 14.0},
                "turnRate": {"type": "float", "default": 90.0},
            },
            "Damage Multipliers": {
                "bulletDamageScale": {"type": "float", "default": 0.15},
                "grenadeDamageScale": {"type": "float", "default": 0.6},
                "projectileDamageScale": {"type": "float", "default": 1.0},
                "mineDamageScale": {"type": "float", "default": 1.25},
                "collisionDamageScale": {"type": "float", "default": 0.35},
            },
        },
    },
    "lochit": {
        "display": "Hit Location Table (CFGS MPLOCDMGTABLE / LOCDMGTABLE)",
        "groups": {
            "Multipliers": {
                "none": {"type": "float", "default": 1.0},
                "helmet": {"type": "float", "default": 1.5},
                "head": {"type": "float", "default": 1.5},
                "neck": {"type": "float", "default": 1.2},
                "torso_upper": {"type": "float", "default": 1.0},
                "torso_lower": {"type": "float", "default": 0.9},
                "right_arm_upper": {"type": "float", "default": 0.8},
                "left_arm_upper": {"type": "float", "default": 0.8},
                "right_arm_lower": {"type": "float", "default": 0.65},
                "left_arm_lower": {"type": "float", "default": 0.65},
                "right_hand": {"type": "float", "default": 0.55},
                "left_hand": {"type": "float", "default": 0.55},
                "right_leg_upper": {"type": "float", "default": 0.8},
                "left_leg_upper": {"type": "float", "default": 0.8},
                "right_leg_lower": {"type": "float", "default": 0.65},
                "left_leg_lower": {"type": "float", "default": 0.65},
                "right_foot": {"type": "float", "default": 0.55},
                "left_foot": {"type": "float", "default": 0.55},
                "gun": {"type": "float", "default": 0.0},
            },
        },
    },
    "interaction": {
        "display": "Interaction / Object State (CFGS INTERACTIONFILE)",
        "groups": {
            "Interaction": {
                "promptString": {"type": "str", "default": "HINT_USE"},
                "holdDuration": {"type": "float", "default": 0.25},
                "radius": {"type": "float", "default": 64.0},
                "fovScale": {"type": "float", "default": 1.0},
            },
        },
    },
    "ximage": {
        "display": "Texture / Image (TEX v3 & HD user_textures)",
        "groups": {
            "Image": {
                "source_file": {"type": "path", "default": ""},
                "format": {"type": "enum", "choices": ["DXT1", "DXT3", "DXT5", "ARGB8"], "default": "DXT5"},
                "generate_mips": {"type": "bool", "default": True},
                "alpha_mode": {"type": "enum", "choices": ["auto", "cutout", "plain"], "default": "auto"},
                "export_user_texture": {"type": "bool", "default": True},
                "target_pack": {"type": "str", "default": "mod_textures"},
            },
        },
    },
    "material": {
        "display": "Material Definition (APKF MAT v2)",
        "groups": {
            "Shader": {
                "material_class": {"type": "enum", "choices": ["fx", "cdsimple", "cdgunsight"], "default": "fx"},
                "effect": {"type": "str", "default": "p_test_spec1_norm1_detail0"},
                "diffuse_texture": {"type": "str", "default": "none"},
                "normal_texture": {"type": "str", "default": "none"},
                "specular_texture": {"type": "str", "default": "none"},
                "specular_power": {"type": "float", "default": 16.0},
                "tint_color": {"type": "str", "default": "1.0 1.0 1.0 1.0"},
            },
        },
    },
    "xmodel": {
        "display": "3D Model / Mesh (MLTI v100 / MESH v2)",
        "groups": {
            "Model": {
                "source_file": {"type": "path", "default": ""},
                "up_axis": {"type": "enum", "choices": ["z_up", "y_up_gltf"], "default": "y_up_gltf"},
                "scale": {"type": "float", "default": 1.0},
                "default_material": {"type": "str", "default": "mod_default_mat"},
                "lod1_source": {"type": "path", "default": ""},
                "lod1_distance": {"type": "float", "default": 450.0},
            },
        },
    },
    "soundbank": {
        "display": "Sound Asset (NSLB PCM16 .wbk Entry)",
        "groups": {
            "Audio": {
                "bank_name": {"type": "str", "default": "mod_sounds"},
                "source_wav": {"type": "path", "default": ""},
                "category": {"type": "str", "default": "weapons"},
                "streamed": {"type": "bool", "default": False},
                "looped": {"type": "bool", "default": False},
                "is_3d": {"type": "bool", "default": True},
                "volume": {"type": "float", "default": 1.0},
                "pitch": {"type": "float", "default": 1.0},
                "min_distance": {"type": "float", "default": 4.0},
                "max_distance": {"type": "float", "default": 120.0},
                "priority_quiet": {"type": "float", "default": 64.0},
                "priority_loud": {"type": "float", "default": 128.0},
            },
        },
    },
    "stringtable": {
        "display": "Localized String Table (STRT / .loc)",
        "groups": {
            "Localization": {
                "source_csv": {"type": "path", "default": ""},
                "language": {"type": "enum", "choices": ["en", "fr", "de", "it", "es", "ja", "all"], "default": "en"},
                "entries_json": {"type": "str", "default": "{}"},
            },
        },
    },
    "scene": {
        "display": "Level / Map Scene (.c3map / SCNB / dlmaps)",
        "groups": {
            "Map": {
                "source_map": {"type": "path", "default": ""},
                "mode": {"type": "enum", "choices": ["mp", "sp"], "default": "mp"},
                "display_name": {"type": "str", "default": "Custom Arena"},
                "supported_gametypes": {"type": "str", "default": "dm tdm dom ctf hq war"},
                "pack_id": {"type": "str", "default": "custom_maps"},
                "supports_splitscreen_4p": {"type": "bool", "default": True},
            },
        },
    },
    "script": {
        "display": "Mod Gameplay Script (.c3s)",
        "groups": {
            "Script": {
                "source_file": {"type": "path", "default": ""},
                "scope": {"type": "enum", "choices": ["both", "sp", "mp"], "default": "both"},
                "entry_point": {"type": "str", "default": "level_init"},
                "fixed_step_hz": {"type": "int", "default": 60},
                "splitscreen_aware": {"type": "bool", "default": True},
            },
        },
    },
}


@dataclass
class GdtAsset:
    """Single asset entry inside a CoD3 GDT file."""

    name: str
    asset_type: str
    properties: Dict[str, Any] = field(default_factory=dict)
    notes: str = ""
    enabled: bool = True

    def get_str(self, key: str, default: str = "") -> str:
        val = self.properties.get(key, default)
        return "" if val is None else str(val)

    def sync_mp_twins(self) -> int:
        """For weapons: copy SP base key values into matching `<key>MP` slots where missing/changed."""
        if self.asset_type != "weapon":
            return 0
        updated = 0
        for key in list(self.properties.keys()):
            if not key.endswith("MP"):
                mp_key = f"{key}MP"
                if mp_key in self.properties or key in (
                    "damage", "minDamage", "fireTime",
                    "hipSpreadStandMin", "hipSpreadDuckedMin", "hipSpreadProneMin",
                    "hipSpreadMax", "hipSpreadDecayRate", "hipSpreadFireAdd",
                ):
                    if self.properties.get(mp_key) != self.properties[key]:
                        self.properties[mp_key] = self.properties[key]
                        updated += 1
        return updated


class GdtDatabase:
    """Manages a BO3 APE-style `.gdt` asset collection for CoD3."""

    FORMAT_VERSION = 1

    def __init__(self, name: str = "assets") -> None:
        self.name = name
        self.assets: Dict[str, GdtAsset] = {}

    @staticmethod
    def default_properties(asset_type: str) -> Dict[str, Any]:
        if asset_type not in SCHEMA_DEFS:
            raise ValueError(f"unknown asset type: {asset_type!r}")
        props: Dict[str, Any] = {}
        for group in SCHEMA_DEFS[asset_type]["groups"].values():
            for key, meta in group.items():
                props[key] = copy.deepcopy(meta.get("default", ""))
        return props

    def add_asset(
        self,
        name: str,
        asset_type: str,
        properties: Optional[Dict[str, Any]] = None,
        notes: str = "",
        overwrite: bool = False,
    ) -> GdtAsset:
        clean_name = name.strip()
        if not clean_name:
            raise ValueError("asset name cannot be empty")
        if asset_type not in SCHEMA_DEFS:
            raise ValueError(f"unsupported CoD3 asset type: {asset_type!r}")
        key = clean_name.lower()
        if key in self.assets and not overwrite:
            raise ValueError(f"duplicate asset in GDT: {clean_name!r}")
        merged = self.default_properties(asset_type)
        if properties:
            merged.update(properties)
        asset = GdtAsset(name=clean_name, asset_type=asset_type, properties=merged, notes=notes)
        self.assets[key] = asset
        return asset

    def remove_asset(self, name: str) -> bool:
        return self.assets.pop(name.strip().lower(), None) is not None

    def get(self, name: str) -> Optional[GdtAsset]:
        return self.assets.get(name.strip().lower())

    def by_type(self, asset_type: str) -> List[GdtAsset]:
        return sorted(
            (a for a in self.assets.values() if a.asset_type == asset_type),
            key=lambda a: a.name.lower(),
        )

    def search(self, query: str = "", asset_type: Optional[str] = None) -> List[GdtAsset]:
        q = query.strip().lower()
        out: List[GdtAsset] = []
        for a in self.assets.values():
            if asset_type and a.asset_type != asset_type:
                continue
            if not q or q in a.name.lower() or q in a.notes.lower():
                out.append(a)
        return sorted(out, key=lambda a: (a.asset_type, a.name.lower()))

    def validate(self) -> List[str]:
        issues: List[str] = []
        seen_names: dict[str, str] = {}
        for a in self.assets.values():
            low = a.name.lower()
            if low in seen_names and seen_names[low] != a.name:
                issues.append(f"case conflict: {seen_names[low]!r} vs {a.name!r}")
            seen_names[low] = a.name
            if a.asset_type == "weapon":
                ft = float(a.properties.get("fireTime", 0.1) or 0.1)
                if ft <= 0.0:
                    issues.append(f"{a.name}: fireTime must be > 0 (got {ft})")
            elif a.asset_type == "soundbank":
                vol = float(a.properties.get("volume", 1.0) or 0.0)
                if vol < 0.0 or vol > 4.0:
                    issues.append(f"{a.name}: volume out of [0, 4] range ({vol})")
        return issues

    def to_dict(self) -> Dict[str, Any]:
        return {
            "gdt_format": "cod3_gdt",
            "version": self.FORMAT_VERSION,
            "name": self.name,
            "assets": [
                {
                    "name": a.name,
                    "type": a.asset_type,
                    "enabled": a.enabled,
                    "notes": a.notes,
                    "properties": a.properties,
                }
                for a in sorted(self.assets.values(), key=lambda x: (x.asset_type, x.name.lower()))
            ],
        }

    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> "GdtDatabase":
        if data.get("gdt_format") != "cod3_gdt":
            raise ValueError("not a cod3_gdt file")
        db = cls(name=str(data.get("name", "assets")))
        for raw in data.get("assets", []):
            a = db.add_asset(
                name=str(raw["name"]),
                asset_type=str(raw["type"]),
                properties=dict(raw.get("properties", {})),
                notes=str(raw.get("notes", "")),
                overwrite=True,
            )
            a.enabled = bool(raw.get("enabled", True))
        return db

    def save(self, path: Path) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(self.to_dict(), indent=2, sort_keys=True) + "\n", encoding="utf-8")

    @classmethod
    def load(cls, path: Path) -> "GdtDatabase":
        return cls.from_dict(json.loads(path.read_text(encoding="utf-8")))
