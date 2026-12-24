"""Halo 3 Forge Session Controller coordinating Palette, Physics Solver, Raycaster & Budgets."""
from __future__ import annotations

import copy
import math
from typing import List, Optional, Tuple

from .models import ForgeObject, Vec3
from .palette import (
    PALETTE_BY_ID,
    PHYSICS_MODES,
    SNAP_ANGLES,
    ForgeBudgetLimits,
    ForgeBudgetReport,
)
from .physics import ForgeBudgetCalculator, ForgePhysicsSolver, ForgeRaycaster, ray_intersect_aabb


class ForgeSession:
    """Interactive Halo 3 Forge Controller managing Monitor beam, gravity drop, magnets & budgets."""

    def __init__(self, limits: Optional[ForgeBudgetLimits] = None) -> None:
        self.limits = limits or ForgeBudgetLimits()
        self.budget = ForgeBudgetCalculator(self.limits)
        self.solver = ForgePhysicsSolver(magnet_threshold=18.0)
        self.raycaster = ForgeRaycaster()

        self.objects: List[ForgeObject] = []
        self.held_object_id: Optional[int] = None
        self.selected_object_id: Optional[int] = None
        self.carry_distance: float = 192.0
        self.precision_mode: bool = False
        self.magnet_snap: bool = True
        self.angle_snap_deg: float = 45.0
        self.default_placement_physics: str = "normal"

    @property
    def magnet_threshold(self) -> float:
        return self.solver.magnet_threshold

    @magnet_threshold.setter
    def magnet_threshold(self, value: float) -> None:
        self.solver.magnet_threshold = value

    def next_id(self) -> int:
        return max((o.object_id for o in self.objects), default=0) + 1

    def speed_scale(self) -> float:
        return 0.2 if self.precision_mode else 1.0

    def get_object(self, oid: Optional[int]) -> Optional[ForgeObject]:
        if oid is None:
            return None
        return next((o for o in self.objects if o.object_id == oid), None)

    def cycle_physics_mode(self) -> str:
        cur = self.default_placement_physics
        idx = PHYSICS_MODES.index(cur) if cur in PHYSICS_MODES else 0
        nxt = PHYSICS_MODES[(idx + 1) % len(PHYSICS_MODES)]
        self.default_placement_physics = nxt
        held = self.get_object(self.held_object_id or self.selected_object_id)
        if held is not None:
            held.physics_mode = nxt
        return nxt

    def cycle_angle_snap(self) -> float:
        idx = SNAP_ANGLES.index(self.angle_snap_deg) if self.angle_snap_deg in SNAP_ANGLES else 0
        self.angle_snap_deg = SNAP_ANGLES[(idx + 1) % len(SNAP_ANGLES)]
        return self.angle_snap_deg

    def compute_budget(self, extra_brush_count: int = 0) -> ForgeBudgetReport:
        return self.budget.evaluate(self.objects, extra_brush_count=extra_brush_count)

    def can_spawn(self, palette_id: str) -> Tuple[bool, str]:
        return self.budget.can_spawn(self.objects, palette_id)

    def spawn_from_palette(
        self,
        palette_id: str,
        origin: Vec3,
        yaw_deg: float = 0.0,
        world_aabbs: Optional[List[Tuple[Vec3, Vec3]]] = None,
        grab: bool = True,
    ) -> ForgeObject:
        ok, why = self.can_spawn(palette_id)
        if not ok:
            raise ValueError(why)
        spec = PALETTE_BY_ID[palette_id]
        snapped_yaw = (
            round(yaw_deg / self.angle_snap_deg) * self.angle_snap_deg
            if self.angle_snap_deg > 0.0
            else yaw_deg
        ) % 360.0
        phys = spec.default_physics or self.default_placement_physics
        obj = ForgeObject(
            object_id=self.next_id(),
            palette_id=palette_id,
            origin=origin,
            angles=(0.0, snapped_yaw, 0.0),
            physics_mode=phys,
            respawn_time=spec.default_respawn_sec,
            kv_overrides=dict(spec.default_kv),
        )
        self.objects.append(obj)
        self.selected_object_id = obj.object_id
        if grab:
            self.held_object_id = obj.object_id
        elif phys == "normal":
            self.solver.drop_to_surface(obj, self.objects, world_aabbs or [])
        return obj

    def pick_under_ray(self, ray_origin: Vec3, ray_dir: Vec3) -> Optional[ForgeObject]:
        return self.raycaster.pick_nearest(self.objects, ray_origin, ray_dir)

    @staticmethod
    def pick_brush_under_ray(
        brushes: List[Tuple[int, Vec3, Vec3]],
        ray_origin: Vec3,
        ray_dir: Vec3,
    ) -> Optional[int]:
        """Return nearest brush_id hit along the 3D viewport ray, or None."""
        best_id: Optional[int] = None
        best_t = 1e9
        for bid, bmin, bmax in brushes:
            t = ray_intersect_aabb(ray_origin, ray_dir, bmin, bmax)
            if t is not None and t < best_t:
                best_t = t
                best_id = bid
        return best_id

    def adjust_carry_distance(
        self,
        delta: float,
        cam_pos: Optional[Vec3] = None,
        cam_fwd: Optional[Vec3] = None,
    ) -> float:
        """Push or pull the currently held Forge object along the Monitor tractor beam."""
        step = delta * self.speed_scale()
        self.carry_distance = max(48.0, min(960.0, self.carry_distance + step))
        if cam_pos is not None and cam_fwd is not None:
            self.update_held_from_camera(cam_pos, cam_fwd)
        return self.carry_distance

    def reset_selected_upright(self) -> Optional[ForgeObject]:
        """Zero pitch and roll on the held/selected Forge object while keeping snapped yaw."""
        target = self.get_object(self.held_object_id or self.selected_object_id)
        if target is None:
            return None
        yaw = target.angles[1]
        if self.angle_snap_deg > 0.0:
            yaw = round(yaw / self.angle_snap_deg) * self.angle_snap_deg % 360.0
        target.angles = (0.0, yaw, 0.0)
        return target

    def drop_selected_now(self, world_aabbs: Optional[List[Tuple[Vec3, Vec3]]] = None) -> Optional[ForgeObject]:
        """Immediately snap the held or selected object onto the floor/surface underneath."""
        target = self.get_object(self.held_object_id or self.selected_object_id)
        if target is None:
            return None
        self.solver.drop_to_surface(target, self.objects, world_aabbs or [])
        self.held_object_id = None
        return target

    def grab_under_ray(self, ray_origin: Vec3, ray_dir: Vec3) -> Optional[ForgeObject]:
        hit = self.pick_under_ray(ray_origin, ray_dir)
        if hit is None:
            return None
        self.held_object_id = hit.object_id
        self.selected_object_id = hit.object_id
        dist = math.sqrt(sum((hit.origin[i] - ray_origin[i]) ** 2 for i in range(3)))
        self.carry_distance = max(64.0, min(640.0, dist))
        return hit

    def update_held_from_camera(self, cam_pos: Vec3, cam_fwd: Vec3) -> Optional[ForgeObject]:
        held = self.get_object(self.held_object_id)
        if held is None:
            return None
        held.origin = (
            cam_pos[0] + cam_fwd[0] * self.carry_distance,
            cam_pos[1] + cam_fwd[1] * self.carry_distance,
            cam_pos[2] + cam_fwd[2] * self.carry_distance,
        )
        return held

    def rotate_held(self, dyaw: float = 0.0, dpitch: float = 0.0, droll: float = 0.0) -> Optional[ForgeObject]:
        target = self.get_object(self.held_object_id or self.selected_object_id)
        if target is None:
            return None
        step = self.angle_snap_deg if self.angle_snap_deg > 0.0 else (2.0 if self.precision_mode else 10.0)

        def apply_axis(cur: float, delta: float) -> float:
            if abs(delta) < 1e-6:
                return cur
            raw = cur + (math.copysign(step, delta) if self.angle_snap_deg > 0.0 else delta * self.speed_scale())
            if self.angle_snap_deg > 0.0:
                return round(raw / self.angle_snap_deg) * self.angle_snap_deg % 360.0
            return raw % 360.0

        p, y, r = target.angles
        target.angles = (apply_axis(p, dpitch), apply_axis(y, dyaw), apply_axis(r, droll))
        return target

    def drop_held(self, world_aabbs: Optional[List[Tuple[Vec3, Vec3]]] = None) -> Optional[ForgeObject]:
        held = self.get_object(self.held_object_id)
        if held is None:
            return None
        if self.magnet_snap:
            self.solver.snap_to_magnet(held, self.objects)
        if held.physics_mode == "normal":
            self.solver.drop_to_surface(held, self.objects, world_aabbs or [])
        self.held_object_id = None
        return held

    def clone_selected(self) -> Optional[ForgeObject]:
        src = self.get_object(self.held_object_id or self.selected_object_id)
        if src is None:
            return None
        ok, why = self.can_spawn(src.palette_id)
        if not ok:
            raise ValueError(why)
        cloned = copy.deepcopy(src)
        cloned.object_id = self.next_id()
        spec = cloned.palette_spec()
        offset_x = (spec.half_extents[0] * 2.0) if spec else 48.0
        cloned.origin = (src.origin[0] + offset_x, src.origin[1], src.origin[2])
        self.objects.append(cloned)
        self.selected_object_id = cloned.object_id
        self.held_object_id = cloned.object_id
        return cloned

    def delete_selected(self) -> bool:
        target_id = self.held_object_id or self.selected_object_id
        if target_id is None:
            return False
        before = len(self.objects)
        self.objects = [o for o in self.objects if o.object_id != target_id]
        self.held_object_id = None
        self.selected_object_id = None
        return len(self.objects) < before

    def delete_all_of_palette(self, palette_id: str) -> int:
        before = len(self.objects)
        self.objects = [o for o in self.objects if o.palette_id != palette_id]
        if self.get_object(self.held_object_id) is None:
            self.held_object_id = None
        if self.get_object(self.selected_object_id) is None:
            self.selected_object_id = None
        return before - len(self.objects)
