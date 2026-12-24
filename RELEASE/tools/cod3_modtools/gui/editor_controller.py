"""Toolkit-agnostic OOP Document Controller for CoD3 Radiant + Halo 3 Forge Mode.

Encapsulates Camera3D, Undo/Redo History, CSG Brush Tools, Halo 3 Forge Monitor controls
(including Auto Teleporter Pairs and Symmetry Mirroring), 2D/3D Picking & Resizing, and Map Audit.
Zero GUI toolkit dependency so every workflow is cleanly testable and readable.
"""
from __future__ import annotations

import copy
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from ..compilers.csg_tools import BrushCsgOperations, BrushFactory, MapAuditReport, MapPlayabilityAuditor
from ..compilers.map_format import (
    MapBrush,
    MapEntity,
    RadiantMap,
    export_quake_cod_map,
    parse_quake_cod_map,
)
from ..forge.engine import ForgeSession
from ..forge.models import ForgeObject
from ..paths import ModWorkspacePaths
from ..project import ModProject


Vec3 = Tuple[float, float, float]


@dataclass
class Camera3D:
    """Interactive FPS / Forge Monitor fly camera in CoD3 Z-up space."""

    x: float = -420.0
    y: float = -420.0
    z: float = 260.0
    yaw_deg: float = 45.0
    pitch_deg: float = -22.0
    fov_deg: float = 70.0

    def basis(self) -> Tuple[Vec3, Vec3, Vec3]:
        yaw = math.radians(self.yaw_deg)
        pitch = math.radians(self.pitch_deg)
        cp, sp = math.cos(pitch), math.sin(pitch)
        cy, sy = math.cos(yaw), math.sin(yaw)
        fwd = (cp * cy, cp * sy, sp)
        right = (sy, -cy, 0.0)
        up = (
            right[1] * fwd[2] - right[2] * fwd[1],
            right[2] * fwd[0] - right[0] * fwd[2],
            right[0] * fwd[1] - right[1] * fwd[0],
        )
        return fwd, right, up

    def move_local(self, forward: float, strafe: float, climb: float) -> None:
        fwd, right, _ = self.basis()
        self.x += fwd[0] * forward + right[0] * strafe
        self.y += fwd[1] * forward + right[1] * strafe
        self.z += fwd[2] * forward + climb

    def project(self, p: Vec3, width: int, height: int) -> Optional[Tuple[float, float, float]]:
        fwd, right, up = self.basis()
        dx, dy, dz = p[0] - self.x, p[1] - self.y, p[2] - self.z
        depth = dx * fwd[0] + dy * fwd[1] + dz * fwd[2]
        if depth <= 4.0:
            return None
        rx = dx * right[0] + dy * right[1] + dz * right[2]
        uy = dx * up[0] + dy * up[1] + dz * up[2]
        scale = (height * 0.5) / math.tan(math.radians(self.fov_deg) * 0.5)
        sx = width * 0.5 + (rx / depth) * scale
        sy = height * 0.5 - (uy / depth) * scale
        return sx, sy, depth


class MapEditHistory:
    """Bounded deep-snapshot undo/redo stack covering Radiant + Forge edits."""

    def __init__(self, limit: int = 40) -> None:
        self.limit = limit
        self._undo: List[dict] = []
        self._redo: List[dict] = []

    def push(self, rmap: RadiantMap) -> None:
        self._undo.append(copy.deepcopy(rmap.to_dict()))
        if len(self._undo) > self.limit:
            self._undo.pop(0)
        self._redo.clear()

    def can_undo(self) -> bool:
        return bool(self._undo)

    def can_redo(self) -> bool:
        return bool(self._redo)

    def undo(self, current: RadiantMap) -> Optional[RadiantMap]:
        if not self._undo:
            return None
        self._redo.append(copy.deepcopy(current.to_dict()))
        return RadiantMap.from_dict(self._undo.pop())

    def redo(self, current: RadiantMap) -> Optional[RadiantMap]:
        if not self._redo:
            return None
        self._undo.append(copy.deepcopy(current.to_dict()))
        return RadiantMap.from_dict(self._redo.pop())


class RadiantDocumentController:
    """Stateful OOP Controller coordinating Radiant CSG, Halo 3 Forge, Camera, and Undo/Redo."""

    def __init__(
        self,
        project: ModProject,
        workspace: Optional[ModWorkspacePaths] = None,
    ) -> None:
        self.project = project
        self.workspace = workspace or ModWorkspacePaths.default()
        self.history = MapEditHistory()
        self.forge = ForgeSession()
        self.sel_kind: Optional[str] = None
        self.sel_id: Optional[int] = None
        self.load_project(project)

    def resolve_map_path(self, proj: Optional[ModProject] = None) -> Path:
        target = proj or self.project
        gdt = target.load_merged_gdt()
        scenes = gdt.by_type("scene")
        if scenes and scenes[0].get_str("source_map"):
            return target.root / scenes[0].get_str("source_map")
        return target.root / "map_source" / f"{target.mod_id}.c3map"

    def load_project(self, proj: ModProject) -> None:
        self.project = proj
        self.map_path = self.resolve_map_path(proj)
        self.rmap = (
            RadiantMap.load_c3map(self.map_path)
            if self.map_path.is_file()
            else RadiantMap(name=proj.mod_id, display_name=proj.display_name)
        )
        self.forge.objects = self.rmap.forge_objects
        self.history = MapEditHistory()
        self.camera = Camera3D(
            x=self.rmap.camera_origin[0],
            y=self.rmap.camera_origin[1],
            z=self.rmap.camera_origin[2],
            yaw_deg=self.rmap.camera_yaw,
            pitch_deg=self.rmap.camera_pitch,
        )
        self.sel_kind = None
        self.sel_id = None

    def snap(self, val: float) -> float:
        g = max(1, self.rmap.grid_size)
        return round(val / g) * g

    def world_aabbs(self) -> List[Tuple[Vec3, Vec3]]:
        return [b.bounds for b in self.rmap.brushes if b.bounds is not None]

    def move_camera(self, f: float, s: float, c: float, forge_mode: bool = False) -> None:
        scale = self.forge.speed_scale() if forge_mode else 1.0
        self.camera.move_local(f * scale, s * scale, c * scale)
        fwd, _, _ = self.camera.basis()
        self.forge.update_held_from_camera((self.camera.x, self.camera.y, self.camera.z), fwd)

    def look_delta(self, dx: float, dy: float, forge_mode: bool = False) -> None:
        sens = 0.08 if (forge_mode and self.forge.precision_mode) else 0.35
        self.camera.yaw_deg = (self.camera.yaw_deg - dx * sens) % 360.0
        self.camera.pitch_deg = max(-85.0, min(85.0, self.camera.pitch_deg - dy * sens))
        fwd, _, _ = self.camera.basis()
        self.forge.update_held_from_camera((self.camera.x, self.camera.y, self.camera.z), fwd)

    def focus_on(self, kind: str, obj_id: int) -> bool:
        target: Optional[Vec3] = None
        if kind == "forge":
            fobj = self.forge.get_object(obj_id)
            if fobj:
                target = fobj.origin
        elif kind == "entity":
            ent = next((e for e in self.rmap.entities if e.entity_id == obj_id), None)
            if ent:
                target = ent.origin
        elif kind == "brush":
            b = next((x for x in self.rmap.brushes if x.brush_id == obj_id), None)
            if b:
                aabb = BrushCsgOperations.brush_aabb(b)
                if aabb:
                    target = (
                        (aabb[0][0] + aabb[1][0]) * 0.5,
                        (aabb[0][1] + aabb[1][1]) * 0.5,
                        (aabb[0][2] + aabb[1][2]) * 0.5,
                    )
        if target is None:
            return False
        self.sel_kind, self.sel_id = kind, obj_id
        self.camera.x = target[0] - 240.0
        self.camera.y = target[1] - 240.0
        self.camera.z = target[2] + 150.0
        self.camera.yaw_deg = 45.0
        self.camera.pitch_deg = -24.0
        return True

    # -- Halo 3 Forge actions --------------------------------------------------------------

    def spawn_forge_item(self, palette_id: str, grab: bool = True) -> ForgeObject:
        fwd, _, _ = self.camera.basis()
        pos = (
            self.snap(self.camera.x + fwd[0] * self.forge.carry_distance),
            self.snap(self.camera.y + fwd[1] * self.forge.carry_distance),
            self.snap(self.camera.z + fwd[2] * self.forge.carry_distance),
        )
        self.history.push(self.rmap)
        obj = self.forge.spawn_from_palette(
            palette_id, pos, yaw_deg=self.camera.yaw_deg, world_aabbs=self.world_aabbs(), grab=grab
        )
        self.sel_kind, self.sel_id = "forge", obj.object_id
        return obj

    def spawn_teleporter_pair(self) -> Tuple[ForgeObject, ForgeObject, int]:
        """Auto-pair a Teleporter Sender & Receiver on the next free channel (1..15)."""
        used = {o.channel for o in self.rmap.forge_objects if o.palette_id.startswith("gad_tele")}
        channel = next((ch for ch in range(1, 16) if ch not in used), 1)
        fwd, right, _ = self.camera.basis()
        cx = self.snap(self.camera.x + fwd[0] * 220.0)
        cy = self.snap(self.camera.y + fwd[1] * 220.0)
        cz = max(0.0, self.snap(self.camera.z + fwd[2] * 220.0))

        self.history.push(self.rmap)
        sender = self.forge.spawn_from_palette(
            "gad_tele_send",
            (cx - right[0] * 96.0, cy - right[1] * 96.0, cz),
            yaw_deg=self.camera.yaw_deg,
            world_aabbs=self.world_aabbs(),
            grab=False,
        )
        sender.channel = channel
        recv = self.forge.spawn_from_palette(
            "gad_tele_recv",
            (cx + right[0] * 96.0, cy + right[1] * 96.0, cz),
            yaw_deg=(self.camera.yaw_deg + 180.0) % 360.0,
            world_aabbs=self.world_aabbs(),
            grab=False,
        )
        recv.channel = channel
        self.sel_kind, self.sel_id = "forge", sender.object_id
        return sender, recv, channel

    def mirror_selected_symmetry(self) -> Optional[Tuple[str, int]]:
        """Symmetry-mirror the selected Forge item or Brush across arena origin (-X, -Y, Yaw+180)."""
        if self.sel_kind == "forge":
            src = self.forge.get_object(self.sel_id)
            if src is None:
                return None
            self.history.push(self.rmap)
            mir = copy.deepcopy(src)
            mir.object_id = self.forge.next_id()
            mir.origin = (-src.origin[0], -src.origin[1], src.origin[2])
            mir.angles = (src.angles[0], (src.angles[1] + 180.0) % 360.0, src.angles[2])
            if src.team == "allies":
                mir.team = "axis"
            elif src.team == "axis":
                mir.team = "allies"
            ok, why = self.forge.can_spawn(mir.palette_id)
            if not ok:
                raise ValueError(why)
            self.forge.objects.append(mir)
            self.sel_kind, self.sel_id = "forge", mir.object_id
            return ("forge", mir.object_id)

        if self.sel_kind == "brush":
            b = next((x for x in self.rmap.brushes if x.brush_id == self.sel_id), None)
            if b is None or b.bounds is None:
                return None
            self.history.push(self.rmap)
            bid = self.rmap.next_brush_id()
            (x0, y0, z0), (x1, y1, z1) = b.bounds
            dup = BrushFactory.make_box(bid, f"{b.name}_sym", b.material, (-x1, -y1, z0), (-x0, -y0, z1))
            self.rmap.brushes.append(dup)
            self.sel_kind, self.sel_id = "brush", bid
            return ("brush", bid)
        return None

    def grab_or_drop(self) -> Tuple[str, Optional[ForgeObject]]:
        if self.forge.held_object_id is not None:
            self.history.push(self.rmap)
            dropped = self.forge.drop_held(world_aabbs=self.world_aabbs())
            if dropped:
                self.sel_kind, self.sel_id = "forge", dropped.object_id
            return ("dropped", dropped)
        fwd, _, _ = self.camera.basis()
        grabbed = self.forge.grab_under_ray((self.camera.x, self.camera.y, self.camera.z), fwd)
        if grabbed is not None:
            self.sel_kind, self.sel_id = "forge", grabbed.object_id
            return ("grabbed", grabbed)
        return ("none", None)

    def drop_now(self) -> Optional[ForgeObject]:
        if self.sel_kind != "forge" and self.forge.held_object_id is None:
            return None
        self.history.push(self.rmap)
        dropped = self.forge.drop_selected_now(world_aabbs=self.world_aabbs())
        if dropped is not None:
            self.sel_kind, self.sel_id = "forge", dropped.object_id
        return dropped

    def upright(self) -> Optional[ForgeObject]:
        if self.sel_kind != "forge" and self.forge.held_object_id is None:
            return None
        self.history.push(self.rmap)
        return self.forge.reset_selected_upright()

    def rotate_forge(self, dyaw: float = 45.0, dpitch: float = 0.0) -> bool:
        if self.sel_kind != "forge" and self.forge.held_object_id is None:
            return False
        self.history.push(self.rmap)
        self.forge.rotate_held(dyaw=dyaw, dpitch=dpitch)
        return True

    def clone_forge(self) -> Optional[ForgeObject]:
        if self.sel_kind != "forge" and self.forge.held_object_id is None:
            return None
        self.history.push(self.rmap)
        cl = self.forge.clone_selected()
        if cl:
            self.sel_kind, self.sel_id = "forge", cl.object_id
        return cl

    # -- Radiant CSG & Entities ------------------------------------------------------------

    def add_box(self) -> MapBrush:
        self.history.push(self.rmap)
        bid = self.rmap.next_brush_id()
        cx = self.snap(self.camera.x + 160 * math.cos(math.radians(self.camera.yaw_deg)))
        cy = self.snap(self.camera.y + 160 * math.sin(math.radians(self.camera.yaw_deg)))
        b = BrushFactory.make_box(bid, f"brush_{bid}", f"{self.project.mod_id}_wall_mat", (cx - 64.0, cy - 64.0, 0.0), (cx + 64.0, cy + 64.0, 96.0))
        self.rmap.brushes.append(b)
        self.sel_kind, self.sel_id = "brush", bid
        return b

    def add_ramp(self) -> MapBrush:
        self.history.push(self.rmap)
        bid = self.rmap.next_brush_id()
        cx = self.snap(self.camera.x + 180 * math.cos(math.radians(self.camera.yaw_deg)))
        cy = self.snap(self.camera.y + 180 * math.sin(math.radians(self.camera.yaw_deg)))
        b = BrushFactory.make_wedge_ramp(bid, f"ramp_{bid}", f"{self.project.mod_id}_floor_mat", (cx - 96.0, cy - 64.0, 0.0), (cx + 96.0, cy + 64.0, 64.0))
        self.rmap.brushes.append(b)
        self.sel_kind, self.sel_id = "brush", bid
        return b

    def add_pillar(self) -> MapBrush:
        self.history.push(self.rmap)
        bid = self.rmap.next_brush_id()
        cx = self.snap(self.camera.x + 160 * math.cos(math.radians(self.camera.yaw_deg)))
        cy = self.snap(self.camera.y + 160 * math.sin(math.radians(self.camera.yaw_deg)))
        b = BrushFactory.make_cylinder_prism(bid, f"pillar_{bid}", f"{self.project.mod_id}_wall_mat", (cx, cy), 0.0, 192.0, 36.0, sides=8)
        self.rmap.brushes.append(b)
        self.sel_kind, self.sel_id = "brush", bid
        return b

    def add_staircase(self) -> List[MapBrush]:
        self.history.push(self.rmap)
        cx = self.snap(self.camera.x + 160 * math.cos(math.radians(self.camera.yaw_deg)))
        cy = self.snap(self.camera.y + 160 * math.sin(math.radians(self.camera.yaw_deg)))
        steps = BrushFactory.make_staircase(self.rmap.next_brush_id, f"stairs_{self.rmap.next_brush_id()}", f"{self.project.mod_id}_floor_mat", (cx, cy, 0.0))
        self.rmap.brushes.extend(steps)
        if steps:
            self.sel_kind, self.sel_id = "brush", steps[0].brush_id
        return steps

    def hollow_selected(self) -> List[MapBrush]:
        if self.sel_kind != "brush":
            raise ValueError("Select a structural box brush first.")
        target = next((b for b in self.rmap.brushes if b.brush_id == self.sel_id), None)
        if target is None:
            raise ValueError("Selected brush no longer exists.")
        self.history.push(self.rmap)
        shells = BrushCsgOperations.hollow_brush(target, self.rmap.next_brush_id, wall_thickness=16.0)
        self.rmap.brushes = [b for b in self.rmap.brushes if b.brush_id != target.brush_id] + shells
        self.sel_kind, self.sel_id = "brush", shells[0].brush_id
        return shells

    def carve_doorway_selected(self) -> List[MapBrush]:
        if self.sel_kind != "brush":
            return []
        target = next((b for b in self.rmap.brushes if b.brush_id == self.sel_id), None)
        if target is None or target.bounds is None:
            return []
        (x0, y0, z0), (x1, y1, z1) = target.bounds
        mx, my = (x0 + x1) * 0.5, (y0 + y1) * 0.5
        cut_min = (mx - 28.0, my - 28.0, z0)
        cut_max = (mx + 28.0, my + 28.0, min(z1 - 8.0, z0 + 88.0))
        self.history.push(self.rmap)
        pieces = BrushCsgOperations.carve_subtract(target, (cut_min, cut_max), self.rmap.next_brush_id)
        self.rmap.brushes = [b for b in self.rmap.brushes if b.brush_id != target.brush_id] + pieces
        self.sel_kind, self.sel_id = ("brush", pieces[0].brush_id) if pieces else (None, None)
        return pieces

    def rotate_brush_90(self) -> bool:
        if self.sel_kind != "brush":
            return False
        target = next((b for b in self.rmap.brushes if b.brush_id == self.sel_id), None)
        if target is None:
            return False
        self.history.push(self.rmap)
        return BrushCsgOperations.rotate_brush_z90(target)

    def resize_selected_brush(self, axis: int, side: int, delta: float) -> bool:
        if self.sel_kind != "brush":
            return False
        target = next((b for b in self.rmap.brushes if b.brush_id == self.sel_id), None)
        if target is None:
            return False
        self.history.push(self.rmap)
        return BrushCsgOperations.resize_brush(target, axis=axis, side=side, delta=delta)

    def resize_brush_in_ortho(self, axis_mode: str, corner_tag: str, du: float, dv: float) -> bool:
        """Resize the selected AABB brush in an XY/XZ/YZ ortho pane via corner grip drag."""
        if self.sel_kind != "brush":
            return False
        du_s, dv_s = self.snap(du), self.snap(dv)
        if du_s == 0.0 and dv_s == 0.0:
            return False
        target = next((b for b in self.rmap.brushes if b.brush_id == self.sel_id), None)
        if target is None or target.bounds is None:
            return False

        u_axis, v_axis = (0, 1) if axis_mode == "xy" else ((0, 2) if axis_mode == "xz" else (1, 2))
        u_side = -1 if corner_tag.startswith("u0") else 1
        v_side = -1 if corner_tag.endswith("v0") else 1

        self.history.push(self.rmap)
        changed = False
        if du_s != 0.0:
            changed |= BrushCsgOperations.resize_brush(target, u_axis, u_side, du_s)
        if dv_s != 0.0:
            changed |= BrushCsgOperations.resize_brush(target, v_axis, v_side, dv_s)
        return changed

    def drag_selection_in_ortho(self, axis_mode: str, du: float, dv: float) -> bool:
        du_s, dv_s = self.snap(du), self.snap(dv)
        if (du_s == 0 and dv_s == 0) or self.sel_kind is None:
            return False
        dx = du_s if axis_mode in ("xy", "xz") else 0.0
        dy = dv_s if axis_mode == "xy" else (du_s if axis_mode == "yz" else 0.0)
        dz = dv_s if axis_mode in ("xz", "yz") else 0.0

        self.history.push(self.rmap)
        if self.sel_kind == "forge":
            fobj = self.forge.get_object(self.sel_id)
            if fobj:
                fobj.origin = (fobj.origin[0] + dx, fobj.origin[1] + dy, fobj.origin[2] + dz)
                return True
        elif self.sel_kind == "entity":
            e = next((x for x in self.rmap.entities if x.entity_id == self.sel_id), None)
            if e:
                e.origin = (e.origin[0] + dx, e.origin[1] + dy, e.origin[2] + dz)
                return True
        elif self.sel_kind == "brush":
            b = next((x for x in self.rmap.brushes if x.brush_id == self.sel_id), None)
            if b and b.bounds:
                lo, hi = b.bounds
                b.bounds = ((lo[0] + dx, lo[1] + dy, lo[2] + dz), (hi[0] + dx, hi[1] + dy, hi[2] + dz))
                return True
        return False

    def select_in_ortho(self, axis_mode: str, wu: float, wv: float, zoom: float) -> Optional[Tuple[str, int]]:
        best_d = 24.0 / max(0.05, zoom)
        best_f: Optional[int] = None
        for fobj in self.rmap.forge_objects:
            fu, fv = (fobj.origin[0], fobj.origin[1]) if axis_mode == "xy" else ((fobj.origin[0], fobj.origin[2]) if axis_mode == "xz" else (fobj.origin[1], fobj.origin[2]))
            d = math.hypot(fu - wu, fv - wv)
            if d < best_d:
                best_d, best_f = d, fobj.object_id
        if best_f is not None:
            self.sel_kind, self.sel_id = "forge", best_f
            self.forge.selected_object_id = best_f
            return ("forge", best_f)

        best_e: Optional[int] = None
        for e in self.rmap.entities:
            if e.classname == "worldspawn":
                continue
            eu, ev = (e.origin[0], e.origin[1]) if axis_mode == "xy" else ((e.origin[0], e.origin[2]) if axis_mode == "xz" else (e.origin[1], e.origin[2]))
            d = math.hypot(eu - wu, ev - wv)
            if d < best_d:
                best_d, best_e = d, e.entity_id
        if best_e is not None:
            self.sel_kind, self.sel_id = "entity", best_e
            return ("entity", best_e)

        for b in reversed(self.rmap.brushes):
            if b.bounds:
                lo, hi = b.bounds
                bu0, bv0 = (lo[0], lo[1]) if axis_mode == "xy" else ((lo[0], lo[2]) if axis_mode == "xz" else (lo[1], lo[2]))
                bu1, bv1 = (hi[0], hi[1]) if axis_mode == "xy" else ((hi[0], hi[2]) if axis_mode == "xz" else (hi[1], hi[2]))
                if bu0 <= wu <= bu1 and bv0 <= wv <= bv1:
                    self.sel_kind, self.sel_id = "brush", b.brush_id
                    return ("brush", b.brush_id)
        return None

    def select_in_3d(self, px: int, py: int, width: int, height: int) -> Optional[Tuple[str, int]]:
        best_kind: Optional[str] = None
        best_id: Optional[int] = None
        best_d = 24.0
        for fobj in self.rmap.forge_objects:
            pr = self.camera.project(fobj.origin, width, height)
            if pr is not None:
                d = math.hypot(pr[0] - px, pr[1] - py)
                if d < best_d:
                    best_d, best_kind, best_id = d, "forge", fobj.object_id
        for e in self.rmap.entities:
            if e.classname == "worldspawn":
                continue
            pr = self.camera.project(e.origin, width, height)
            if pr is not None:
                d = math.hypot(pr[0] - px, pr[1] - py)
                if d < best_d:
                    best_d, best_kind, best_id = d, "entity", e.entity_id
        if best_kind is None:
            fwd, right, up = self.camera.basis()
            scale = (height * 0.5) / math.tan(math.radians(self.camera.fov_deg) * 0.5)
            nx = (px - width * 0.5) / scale
            ny = (height * 0.5 - py) / scale
            rdir = (
                fwd[0] + right[0] * nx + up[0] * ny,
                fwd[1] + right[1] * nx + up[1] * ny,
                fwd[2] + right[2] * nx + up[2] * ny,
            )
            rlen = math.sqrt(sum(c * c for c in rdir)) or 1.0
            rdir = (rdir[0] / rlen, rdir[1] / rlen, rdir[2] / rlen)
            brush_boxes = [(b.brush_id, b.bounds[0], b.bounds[1]) for b in self.rmap.brushes if b.bounds]
            hit_bid = self.forge.pick_brush_under_ray(brush_boxes, (self.camera.x, self.camera.y, self.camera.z), rdir)
            if hit_bid is not None:
                best_kind, best_id = "brush", hit_bid
        if best_kind is not None and best_id is not None:
            self.sel_kind, self.sel_id = best_kind, best_id
            if best_kind == "forge":
                self.forge.selected_object_id = best_id
            return (best_kind, best_id)
        return None

    def add_entity(self, classname: str, kv_template: Optional[Dict[str, str]] = None) -> MapEntity:
        self.history.push(self.rmap)
        eid = self.rmap.next_entity_id()
        cx = self.snap(self.camera.x + 140 * math.cos(math.radians(self.camera.yaw_deg)))
        cy = self.snap(self.camera.y + 140 * math.sin(math.radians(self.camera.yaw_deg)))
        ent = MapEntity(eid, classname, (cx, cy, 32.0), (0.0, self.camera.yaw_deg, 0.0), dict(kv_template or {}))
        self.rmap.entities.append(ent)
        self.sel_kind, self.sel_id = "entity", eid
        return ent

    def delete_selected(self) -> bool:
        if self.sel_kind == "forge" or self.forge.held_object_id is not None:
            self.history.push(self.rmap)
            ok = self.forge.delete_selected()
        elif self.sel_kind == "brush":
            self.history.push(self.rmap)
            before = len(self.rmap.brushes)
            self.rmap.brushes = [b for b in self.rmap.brushes if b.brush_id != self.sel_id]
            ok = len(self.rmap.brushes) < before
        elif self.sel_kind == "entity":
            target = next((e for e in self.rmap.entities if e.entity_id == self.sel_id), None)
            if target and target.classname != "worldspawn":
                self.history.push(self.rmap)
                self.rmap.entities = [e for e in self.rmap.entities if e.entity_id != self.sel_id]
                ok = True
            else:
                ok = False
        else:
            return False
        self.sel_kind, self.sel_id = None, None
        return ok

    def nudge_selected(self, axis_vec: Tuple[int, int, int]) -> bool:
        if self.sel_kind is None:
            return False
        step = float(max(1, self.rmap.grid_size))
        dx, dy, dz = axis_vec[0] * step, axis_vec[1] * step, axis_vec[2] * step
        self.history.push(self.rmap)
        if self.sel_kind == "forge":
            fobj = self.forge.get_object(self.sel_id)
            if fobj:
                fobj.origin = (fobj.origin[0] + dx, fobj.origin[1] + dy, fobj.origin[2] + dz)
                return True
        elif self.sel_kind == "entity":
            e = next((x for x in self.rmap.entities if x.entity_id == self.sel_id), None)
            if e:
                e.origin = (e.origin[0] + dx, e.origin[1] + dy, e.origin[2] + dz)
                return True
        elif self.sel_kind == "brush":
            b = next((x for x in self.rmap.brushes if x.brush_id == self.sel_id), None)
            if b and b.bounds:
                lo, hi = b.bounds
                b.bounds = ((lo[0] + dx, lo[1] + dy, lo[2] + dz), (hi[0] + dx, hi[1] + dy, hi[2] + dz))
                return True
        return False

    def undo(self) -> bool:
        prev = self.history.undo(self.rmap)
        if prev is None:
            return False
        self.rmap = prev
        self.forge.objects = self.rmap.forge_objects
        return True

    def redo(self) -> bool:
        nxt = self.history.redo(self.rmap)
        if nxt is None:
            return False
        self.rmap = nxt
        self.forge.objects = self.rmap.forge_objects
        return True

    def save_map(self) -> None:
        self.rmap.camera_origin = (self.camera.x, self.camera.y, self.camera.z)
        self.rmap.camera_yaw = self.camera.yaw_deg
        self.rmap.camera_pitch = self.camera.pitch_deg
        self.rmap.forge_objects = list(self.forge.objects)
        self.rmap.save_c3map(self.map_path)

    def import_quake_map_text(self, text: str) -> None:
        self.history.push(self.rmap)
        self.rmap = parse_quake_cod_map(text, name=self.rmap.name)
        self.forge.objects = self.rmap.forge_objects

    def export_quake_map_text(self) -> str:
        self.rmap.forge_objects = list(self.forge.objects)
        return export_quake_cod_map(self.rmap)

    def audit(self) -> MapAuditReport:
        return MapPlayabilityAuditor.audit(self.rmap, self.project.gametypes)
