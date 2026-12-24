"""Generates CoD3 `.c3s` runtime behavior hooks for Halo 3 Forge gadgets and timers.

Turns Forge Teleporters, Man-Cannons / Grav Lifts, Kill/Safe Boundaries, Weapon/Vehicle
Respawn rules, and split-screen (`player_index` 0..3) logic inside a `.c3map` into sandboxed
fixed-60Hz `.c3s` scripts ready for `cod3_linker`.
"""
from __future__ import annotations

from typing import Dict, List

from .engine import ForgeObject


def generate_forge_c3s(map_id: str, forge_objects: List[ForgeObject]) -> str:
    """Emit `.c3s` runtime logic for all active Forge gadgets & respawning pickups."""
    senders: Dict[int, List[ForgeObject]] = {}
    receivers: Dict[int, List[ForgeObject]] = {}
    launchers: List[ForgeObject] = []
    kill_zones: List[ForgeObject] = []
    safe_zones: List[ForgeObject] = []
    pickups: List[ForgeObject] = []

    for obj in forge_objects:
        spec = obj.palette_spec()
        if spec is None:
            continue
        if spec.classname == "forge_teleporter":
            role = obj.kv_overrides.get("role", "sender")
            if role in ("sender", "twoway"):
                senders.setdefault(obj.channel, []).append(obj)
            if role in ("receiver", "twoway"):
                receivers.setdefault(obj.channel, []).append(obj)
        elif spec.classname == "forge_launch_pad":
            launchers.append(obj)
        elif spec.classname == "trigger_hurt":
            kill_zones.append(obj)
        elif spec.classname == "trigger_multiple":
            safe_zones.append(obj)
        elif spec.classname in ("forge_weapon_spawn", "script_vehicle", "forge_ammo_crate"):
            pickups.append(obj)

    lines: List[str] = [
        f"// Auto-generated Halo 3 Forge runtime behaviors for {map_id}",
        "// Runs at fixed 60 Hz across Linux & Windows for 1-4 local split-screen players.",
        "",
        "on level_init(map_name, gametype) {",
        f'    set_cvar("g_forgeMap", "{map_id}");',
        f'    set_cvar("g_forgeObjects", "{len(forge_objects)}");',
        f'    set_cvar("g_forgePickups", "{len(pickups)}");',
        "}",
        "",
        "on trigger(trigger_id, player_index) {",
    ]

    for ch, srcs in sorted(senders.items()):
        dests = receivers.get(ch, [])
        if not dests:
            continue
        dst = dests[0]
        for s in srcs:
            if s.object_id == dst.object_id and len(dests) > 1:
                dst = dests[1]
            if s.object_id == dst.object_id:
                continue
            trig_name = f"forge_tele_{s.object_id}"
            lines.append(f'    if (trigger_id == "{trig_name}") {{')
            lines.append(
                f"        teleport_player(player_index, {dst.origin[0]:.1f}, {dst.origin[1]:.1f}, {dst.origin[2] + 8.0:.1f});"
            )
            lines.append('        play_sound("forge_teleport", player_index);')
            lines.append("    }")

    for lp in launchers:
        trig_name = f"forge_pad_{lp.object_id}"
        spd = lp.kv_overrides.get("launch_speed", "820")
        pitch = lp.kv_overrides.get("launch_pitch", "38")
        lines.append(f'    if (trigger_id == "{trig_name}") {{')
        lines.append(f"        launch_player(player_index, {spd}, {pitch}, {lp.angles[1]:.1f});")
        lines.append('        play_sound("forge_mancannon", player_index);')
        lines.append('        hud_print(player_index, "Forge Boost!");')
        lines.append("    }")

    for kz in kill_zones:
        trig_name = f"forge_kill_{kz.object_id}"
        dmg = kz.kv_overrides.get("dmg", "999")
        lines.append(f'    if (trigger_id == "{trig_name}") {{')
        lines.append(f"        damage_player(player_index, {dmg});")
        lines.append('        hud_print(player_index, "Out of Bounds!");')
        lines.append("    }")

    for sz in safe_zones:
        trig_name = f"forge_safe_{sz.object_id}"
        lines.append(f'    if (trigger_id == "{trig_name}") {{')
        lines.append('        hud_print(player_index, "Return to the Battlefield!");')
        lines.append("    }")

    lines.append("}")
    lines.append("")
    lines.append("on player_spawn(player_index) {")
    lines.append(f'    hud_print(player_index, "Forge Arena Ready ({len(forge_objects)} objects)");')
    lines.append("}")
    lines.append("")
    lines.append("on tick(dt_sec) {")
    lines.append("    // Fixed 60 Hz pickup/vehicle respawn timers handled in runtime ForgeSession")
    lines.append("}")
    lines.append("")
    return "\n".join(lines)
