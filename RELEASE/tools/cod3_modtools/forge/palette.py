"""Halo 3-style Forge Palette, CoD3 Budget Tracker, Prefabs & Metadata definitions."""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple


FORGE_CATEGORIES: Tuple[str, ...] = (
    "Structures",
    "Weapons",
    "Vehicles",
    "Spawns & Objectives",
    "Gadgets & FX",
)

PHYSICS_MODES: Tuple[str, ...] = ("normal", "fixed", "phased")
SYMMETRY_MODES: Tuple[str, ...] = ("both", "symmetrical", "asymmetrical")
TEAM_MODES: Tuple[str, ...] = ("neutral", "allies", "axis")
SNAP_ANGLES: Tuple[float, ...] = (0.0, 15.0, 45.0, 90.0)


@dataclass(frozen=True)
class PrefabBrushBox:
    """Relative AABB piece inside a structural Forge prefab (half-extents around object origin)."""

    name_suffix: str
    material: str
    rel_min: Tuple[float, float, float]
    rel_max: Tuple[float, float, float]


@dataclass(frozen=True)
class ForgePaletteItem:
    """Single spawnable entry in the CoD3 Halo 3 Forge Palette."""

    item_id: str
    display_name: str
    category: str
    classname: str
    cost: int
    max_allowed: int
    default_physics: str = "fixed"
    default_respawn_sec: int = 30
    half_extents: Tuple[float, float, float] = (24.0, 24.0, 24.0)
    color_hex: str = "#5BC0BE"
    brush_boxes: Tuple[PrefabBrushBox, ...] = ()
    default_kv: Dict[str, str] = field(default_factory=dict)

    @property
    def is_structural(self) -> bool:
        return bool(self.brush_boxes)


FORGE_PALETTE: Tuple[ForgePaletteItem, ...] = (
    # --- Structures & Cover (multi-brush prefabs compiled directly to CSG geometry) ---
    ForgePaletteItem(
        item_id="block_1x1",
        display_name="Forge Block 1x1",
        category="Structures",
        classname="forge_structure",
        cost=15,
        max_allowed=64,
        default_physics="fixed",
        half_extents=(64.0, 64.0, 32.0),
        color_hex="#6E8898",
        brush_boxes=(PrefabBrushBox("blk", "forge_concrete_mat", (-64.0, -64.0, -32.0), (64.0, 64.0, 32.0)),),
    ),
    ForgePaletteItem(
        item_id="wall_single",
        display_name="Wall Single",
        category="Structures",
        classname="forge_structure",
        cost=20,
        max_allowed=64,
        default_physics="fixed",
        half_extents=(96.0, 16.0, 64.0),
        color_hex="#7D98A1",
        brush_boxes=(PrefabBrushBox("wall", "forge_concrete_mat", (-96.0, -16.0, 0.0), (96.0, 16.0, 128.0)),),
    ),
    ForgePaletteItem(
        item_id="wall_double",
        display_name="Wall Double",
        category="Structures",
        classname="forge_structure",
        cost=30,
        max_allowed=40,
        default_physics="fixed",
        half_extents=(192.0, 16.0, 64.0),
        color_hex="#7D98A1",
        brush_boxes=(PrefabBrushBox("dwall", "forge_concrete_mat", (-192.0, -16.0, 0.0), (192.0, 16.0, 128.0)),),
    ),
    ForgePaletteItem(
        item_id="bridge_span",
        display_name="Bridge Span",
        category="Structures",
        classname="forge_structure",
        cost=35,
        max_allowed=24,
        default_physics="fixed",
        half_extents=(160.0, 64.0, 16.0),
        color_hex="#8C9A9E",
        brush_boxes=(
            PrefabBrushBox("deck", "forge_metal_mat", (-160.0, -64.0, 0.0), (160.0, 64.0, 20.0)),
            PrefabBrushBox("rail_l", "forge_metal_mat", (-160.0, -64.0, 20.0), (160.0, -56.0, 48.0)),
            PrefabBrushBox("rail_r", "forge_metal_mat", (-160.0, 56.0, 20.0), (160.0, 64.0, 48.0)),
        ),
    ),
    ForgePaletteItem(
        item_id="bunker_box",
        display_name="Concrete Pillbox",
        category="Structures",
        classname="forge_structure",
        cost=50,
        max_allowed=16,
        default_physics="normal",
        half_extents=(96.0, 96.0, 64.0),
        color_hex="#778DA9",
        brush_boxes=(
            PrefabBrushBox("floor", "forge_concrete_mat", (-96.0, -96.0, 0.0), (96.0, 96.0, 16.0)),
            PrefabBrushBox("roof", "forge_concrete_mat", (-96.0, -96.0, 112.0), (96.0, 96.0, 128.0)),
            PrefabBrushBox("pillar_sw", "forge_concrete_mat", (-96.0, -96.0, 16.0), (-64.0, -64.0, 112.0)),
            PrefabBrushBox("pillar_se", "forge_concrete_mat", (64.0, -96.0, 16.0), (96.0, -64.0, 112.0)),
            PrefabBrushBox("pillar_nw", "forge_concrete_mat", (-96.0, 64.0, 16.0), (-64.0, 96.0, 112.0)),
            PrefabBrushBox("pillar_ne", "forge_concrete_mat", (64.0, 64.0, 16.0), (96.0, 96.0, 112.0)),
        ),
    ),
    ForgePaletteItem(
        item_id="crate_stack",
        display_name="Supply Crate",
        category="Structures",
        classname="forge_structure",
        cost=10,
        max_allowed=64,
        default_physics="normal",
        half_extents=(24.0, 24.0, 24.0),
        color_hex="#B08968",
        brush_boxes=(PrefabBrushBox("crate", "forge_wood_mat", (-24.0, -24.0, 0.0), (24.0, 24.0, 48.0)),),
    ),
    ForgePaletteItem(
        item_id="sandbag_wall",
        display_name="Sandbag Barrier",
        category="Structures",
        classname="forge_structure",
        cost=12,
        max_allowed=48,
        default_physics="normal",
        half_extents=(64.0, 18.0, 22.0),
        color_hex="#C2A878",
        brush_boxes=(PrefabBrushBox("sandbag", "forge_sandbag_mat", (-64.0, -18.0, 0.0), (64.0, 18.0, 44.0)),),
    ),
    ForgePaletteItem(
        item_id="watchtower",
        display_name="Guard Watchtower",
        category="Structures",
        classname="forge_structure",
        cost=65,
        max_allowed=12,
        default_physics="fixed",
        half_extents=(80.0, 80.0, 96.0),
        color_hex="#5C7A89",
        brush_boxes=(
            PrefabBrushBox("deck", "forge_wood_mat", (-80.0, -80.0, 128.0), (80.0, 80.0, 144.0)),
            PrefabBrushBox("leg_sw", "forge_wood_mat", (-76.0, -76.0, 0.0), (-56.0, -56.0, 128.0)),
            PrefabBrushBox("leg_se", "forge_wood_mat", (56.0, -76.0, 0.0), (76.0, -56.0, 128.0)),
            PrefabBrushBox("leg_nw", "forge_wood_mat", (-76.0, 56.0, 0.0), (-56.0, 76.0, 128.0)),
            PrefabBrushBox("leg_ne", "forge_wood_mat", (56.0, 56.0, 0.0), (76.0, 76.0, 128.0)),
            PrefabBrushBox("parapet_n", "forge_wood_mat", (-80.0, 68.0, 144.0), (80.0, 80.0, 180.0)),
        ),
    ),
    ForgePaletteItem(
        item_id="platform_4x4",
        display_name="Forge Platform 4x4",
        category="Structures",
        classname="forge_structure",
        cost=45,
        max_allowed=24,
        default_physics="fixed",
        half_extents=(256.0, 256.0, 16.0),
        color_hex="#637B8C",
        brush_boxes=(PrefabBrushBox("deck", "forge_concrete_mat", (-256.0, -256.0, -16.0), (256.0, 256.0, 16.0)),),
    ),
    ForgePaletteItem(
        item_id="ramp_steps",
        display_name="Stepped Ramp",
        category="Structures",
        classname="forge_structure",
        cost=25,
        max_allowed=32,
        default_physics="fixed",
        half_extents=(96.0, 48.0, 48.0),
        color_hex="#8D99AE",
        brush_boxes=(
            PrefabBrushBox("step1", "forge_concrete_mat", (-96.0, -48.0, 0.0), (-32.0, 48.0, 32.0)),
            PrefabBrushBox("step2", "forge_concrete_mat", (-32.0, -48.0, 0.0), (32.0, 48.0, 64.0)),
            PrefabBrushBox("step3", "forge_concrete_mat", (32.0, -48.0, 0.0), (96.0, 48.0, 96.0)),
        ),
    ),

    # --- Weapons & Gear ---
    ForgePaletteItem("wep_garand", "M1 Garand Spawn", "Weapons", "forge_weapon_spawn", 15, 16, "fixed", 30, (18, 18, 12), "#E09F3E", default_kv={"weapon": "m1garand"}),
    ForgePaletteItem("wep_thompson", "Thompson SMG Spawn", "Weapons", "forge_weapon_spawn", 15, 16, "fixed", 30, (18, 18, 12), "#E09F3E", default_kv={"weapon": "thompson"}),
    ForgePaletteItem("wep_kar98k", "Kar98k Rifle Spawn", "Weapons", "forge_weapon_spawn", 15, 16, "fixed", 45, (18, 18, 12), "#E09F3E", default_kv={"weapon": "kar98k"}),
    ForgePaletteItem("wep_mp40", "MP40 SMG Spawn", "Weapons", "forge_weapon_spawn", 15, 16, "fixed", 30, (18, 18, 12), "#E09F3E", default_kv={"weapon": "mp40"}),
    ForgePaletteItem("wep_bar", "BAR Heavy Spawn", "Weapons", "forge_weapon_spawn", 25, 8, "fixed", 60, (18, 18, 12), "#F4A261", default_kv={"weapon": "bar"}),
    ForgePaletteItem("wep_stg44", "StG44 Assault Spawn", "Weapons", "forge_weapon_spawn", 25, 8, "fixed", 60, (18, 18, 12), "#F4A261", default_kv={"weapon": "mp44"}),
    ForgePaletteItem("wep_bazooka", "Bazooka Power Spawn", "Weapons", "forge_weapon_spawn", 45, 4, "fixed", 120, (20, 20, 14), "#E76F51", default_kv={"weapon": "bazooka"}),
    ForgePaletteItem("wep_ammo_box", "Resupply Ammo Pad", "Weapons", "forge_ammo_crate", 20, 12, "normal", 45, (20, 16, 16), "#E9C46A", default_kv={"ammo_fill": "1.0"}),

    # --- Vehicles ---
    ForgePaletteItem("veh_jeep", "Allied Jeep", "Vehicles", "script_vehicle", 75, 6, "normal", 60, (48, 84, 32), "#52B788", default_kv={"vehicletype": "v_jeep", "gametypes": "war ctf dom"}),
    ForgePaletteItem("veh_kubel", "Axis Kubelwagen", "Vehicles", "script_vehicle", 75, 6, "normal", 60, (48, 84, 32), "#52B788", default_kv={"vehicletype": "v_kubel", "gametypes": "war ctf dom"}),
    ForgePaletteItem("veh_halftrack", "Halftrack", "Vehicles", "script_vehicle", 110, 4, "normal", 90, (56, 110, 42), "#40916C", default_kv={"vehicletype": "v_halftrack", "gametypes": "war ctf"}),
    ForgePaletteItem("veh_tank", "Heavy Tank", "Vehicles", "script_vehicle", 160, 2, "normal", 120, (72, 130, 52), "#2D6A4F", default_kv={"vehicletype": "v_tank", "gametypes": "war"}),

    # --- Spawns & Objectives ---
    ForgePaletteItem("spn_pstart", "SP/Split-Screen Start", "Spawns & Objectives", "info_player_start", 5, 16, "fixed", 0, (16, 16, 36), "#4CC9F0", default_kv={"splitscreen_slot": "0"}),
    ForgePaletteItem("spn_dm", "FFA / DM Spawn Point", "Spawns & Objectives", "spawn_dm", 5, 32, "fixed", 0, (16, 16, 36), "#4CC9F0", default_kv={"gametypes": "dm"}),
    ForgePaletteItem("spn_allies", "Allies Team Spawn", "Spawns & Objectives", "spawn_tdm_allies", 5, 32, "fixed", 0, (16, 16, 36), "#4895EF", default_kv={"gametypes": "tdm war dom ctf hq"}),
    ForgePaletteItem("spn_axis", "Axis Team Spawn", "Spawns & Objectives", "spawn_tdm_axis", 5, 32, "fixed", 0, (16, 16, 36), "#F72585", default_kv={"gametypes": "tdm war dom ctf hq"}),
    ForgePaletteItem("obj_war_flag", "WAR Neutral Flag", "Spawns & Objectives", "war_flag", 30, 8, "fixed", 0, (24, 24, 64), "#FFD166", default_kv={"gametypes": "war", "script_label": "war_point"}),
    ForgePaletteItem("obj_ctf_allies", "Allies CTF Flag", "Spawns & Objectives", "ctf_flag_allies", 35, 2, "fixed", 0, (20, 20, 64), "#4895EF", default_kv={"gametypes": "ctf"}),
    ForgePaletteItem("obj_ctf_axis", "Axis CTF Flag", "Spawns & Objectives", "ctf_flag_axis", 35, 2, "fixed", 0, (20, 20, 64), "#F72585", default_kv={"gametypes": "ctf"}),
    ForgePaletteItem("obj_hq", "HQ Radio Point", "Spawns & Objectives", "hq_point", 30, 8, "fixed", 0, (24, 24, 48), "#FFD166", default_kv={"gametypes": "hq", "radius": "128"}),
    ForgePaletteItem("obj_dom", "Domination Flag", "Spawns & Objectives", "dom_flag", 30, 6, "fixed", 0, (24, 24, 64), "#FFD166", default_kv={"gametypes": "dom", "label": "A"}),

    # --- Halo 3-style Gadgets, Volumes & FX ---
    ForgePaletteItem("gad_tele_send", "Teleporter Sender", "Gadgets & FX", "forge_teleporter", 40, 16, "fixed", 0, (28, 28, 40), "#B5179E", default_kv={"role": "sender", "channel": "1", "radius": "42"}),
    ForgePaletteItem("gad_tele_recv", "Teleporter Receiver", "Gadgets & FX", "forge_teleporter", 40, 16, "fixed", 0, (28, 28, 40), "#7209B7", default_kv={"role": "receiver", "channel": "1", "radius": "42"}),
    ForgePaletteItem("gad_tele_two", "Two-Way Teleporter", "Gadgets & FX", "forge_teleporter", 55, 16, "fixed", 0, (28, 28, 40), "#9D4EDD", default_kv={"role": "twoway", "channel": "1", "radius": "42"}),
    ForgePaletteItem("gad_mancannon", "Man Cannon Boost Pad", "Gadgets & FX", "forge_launch_pad", 45, 12, "fixed", 0, (32, 32, 16), "#06D6A0", default_kv={"launch_speed": "820", "launch_pitch": "38", "radius": "56"}),
    ForgePaletteItem("gad_grav_lift", "Portable Grav Lift", "Gadgets & FX", "forge_launch_pad", 35, 12, "normal", 30, (24, 24, 12), "#00F5D4", default_kv={"launch_speed": "640", "launch_pitch": "88", "radius": "48"}),
    ForgePaletteItem("gad_kill_zone", "Kill Boundary Volume", "Gadgets & FX", "trigger_hurt", 15, 24, "fixed", 0, (64, 64, 48), "#EF476F", default_kv={"dmg": "999", "radius": "128"}),
    ForgePaletteItem("gad_safe_zone", "Soft Safe Boundary", "Gadgets & FX", "trigger_multiple", 15, 16, "fixed", 0, (64, 64, 48), "#FFA62B", default_kv={"targetname": "forge_safe_boundary", "countdown_sec": "10", "radius": "192"}),
    ForgePaletteItem("fx_light", "Dynamic Light Node", "Gadgets & FX", "light", 20, 32, "fixed", 0, (16, 16, 16), "#F4D35E", default_kv={"light": "400", "color": "1.0 0.92 0.80"}),
    ForgePaletteItem("fx_smoke", "Battlefield Smoke FX", "Gadgets & FX", "forge_fx_emitter", 25, 16, "fixed", 0, (20, 20, 20), "#ADB5BD", default_kv={"fx": "fx_smoke_plume"}),
)


PALETTE_BY_ID: Dict[str, ForgePaletteItem] = {item.item_id: item for item in FORGE_PALETTE}


@dataclass(frozen=True)
class ForgeBudgetLimits:
    """Halo 3 Forge-style map resource caps scaled for CoD3 engine limits."""

    max_budget_points: int = 2500
    max_entities: int = 512
    max_lights: int = 32
    max_vehicles: int = 12
    max_triggers: int = 64


@dataclass
class ForgeBudgetReport:
    total_points: int
    max_points: int
    total_objects: int
    entity_count: int
    light_count: int
    vehicle_count: int
    trigger_count: int
    per_item_counts: Dict[str, int] = field(default_factory=dict)
    warnings: List[str] = field(default_factory=list)

    @property
    def over_budget(self) -> bool:
        return self.total_points > self.max_points or self.entity_count > 512 or bool(self.warnings)


def get_palette_items(category: Optional[str] = None) -> List[ForgePaletteItem]:
    if not category or category == "All":
        return list(FORGE_PALETTE)
    return [p for p in FORGE_PALETTE if p.category == category]
