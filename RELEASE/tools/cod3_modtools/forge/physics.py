"""OOP Raycaster, Physics Drop/Magnet Solver, and Budget Calculator for Halo 3 Forge."""
from __future__ import annotations

from typing import Dict, List, Optional, Sequence, Tuple

from .models import ForgeObject, Vec3
from .palette import PALETTE_BY_ID, ForgeBudgetLimits, ForgeBudgetReport


def ray_intersect_aabb(origin: Vec3, direction: Vec3, bmin: Vec3, bmax: Vec3) -> Optional[float]:
    """Slab-method ray-vs-AABB intersection returning hit distance >= 0 or None."""
    tmin = 0.0
    tmax = 1e9
    for i in range(3):
        if abs(direction[i]) < 1e-8:
            if origin[i] < bmin[i] or origin[i] > bmax[i]:
                return None
        else:
            inv = 1.0 / direction[i]
            t1 = (bmin[i] - origin[i]) * inv
            t2 = (bmax[i] - origin[i]) * inv
            if t1 > t2:
                t1, t2 = t2, t1
            tmin = max(tmin, t1)
            tmax = min(tmax, t2)
            if tmin > tmax:
                return None
    return tmin


class ForgeRaycaster:
    """Stateless ray picker for Monitor crosshair selection."""

    @staticmethod
    def pick_nearest(
        objects: Sequence[ForgeObject],
        ray_origin: Vec3,
        ray_dir: Vec3,
    ) -> Optional[ForgeObject]:
        best_obj: Optional[ForgeObject] = None
        best_t = 1e9
        for obj in objects:
            bmin, bmax = obj.world_aabb()
            t = ray_intersect_aabb(ray_origin, ray_dir, bmin, bmax)
            if t is not None and t < best_t:
                best_t = t
                best_obj = obj
        return best_obj


class ForgePhysicsSolver:
    """Handles Halo 3 Normal gravity drop and Magnet face snapping between Forge objects."""

    def __init__(self, magnet_threshold: float = 18.0) -> None:
        self.magnet_threshold = magnet_threshold

    def drop_to_surface(
        self,
        obj: ForgeObject,
        other_objects: Sequence[ForgeObject],
        world_aabbs: Sequence[Tuple[Vec3, Vec3]],
    ) -> None:
        """Raycast downward along -Z onto world brushes or other placed objects."""
        spec = obj.palette_spec()
        hz = spec.half_extents[2] if spec else 24.0
        ox, oy, oz = obj.origin
        best_floor_z: Optional[float] = None

        candidates: List[Tuple[Vec3, Vec3]] = list(world_aabbs)
        for other in other_objects:
            if other.object_id != obj.object_id:
                candidates.append(other.world_aabb())

        for bmin, bmax in candidates:
            if bmin[0] <= ox <= bmax[0] and bmin[1] <= oy <= bmax[1] and bmax[2] <= oz + hz + 4.0:
                if best_floor_z is None or bmax[2] > best_floor_z:
                    best_floor_z = bmax[2]

        if best_floor_z is not None:
            rel_z_min = (
                min((p.rel_min[2] for p in spec.brush_boxes), default=-hz)
                if (spec and spec.brush_boxes)
                else -hz
            )
            obj.origin = (ox, oy, best_floor_z - rel_z_min)

    def snap_to_magnet(self, obj: ForgeObject, other_objects: Sequence[ForgeObject]) -> bool:
        """Snap flush along X or Y against the nearest adjacent Forge object within threshold."""
        bmin, bmax = obj.world_aabb()
        ox, oy, oz = obj.origin
        best_dist = self.magnet_threshold
        snap_dx, snap_dy = 0.0, 0.0
        found = False

        for other in other_objects:
            if other.object_id == obj.object_id:
                continue
            omin, omax = other.world_aabb()
            if min(bmax[2], omax[2]) - max(bmin[2], omin[2]) <= -self.magnet_threshold:
                continue
            if min(bmax[1], omax[1]) - max(bmin[1], omin[1]) > -self.magnet_threshold:
                for gap in (omax[0] - bmin[0], omin[0] - bmax[0]):
                    if abs(gap) < best_dist:
                        best_dist = abs(gap)
                        snap_dx, snap_dy = gap, 0.0
                        found = True
            if min(bmax[0], omax[0]) - max(bmin[0], omin[0]) > -self.magnet_threshold:
                for gap in (omax[1] - bmin[1], omin[1] - bmax[1]):
                    if abs(gap) < best_dist:
                        best_dist = abs(gap)
                        snap_dx, snap_dy = 0.0, gap
                        found = True

        if found:
            obj.origin = (ox + snap_dx, oy + snap_dy, oz)
        return found


class ForgeBudgetCalculator:
    """Computes budget cost, entity/light/vehicle/trigger caps, and per-palette quota checks."""

    def __init__(self, limits: Optional[ForgeBudgetLimits] = None) -> None:
        self.limits = limits or ForgeBudgetLimits()

    def evaluate(self, objects: Sequence[ForgeObject], extra_brush_count: int = 0) -> ForgeBudgetReport:
        points = lights = vehicles = triggers = 0
        per_item: Dict[str, int] = {}
        warnings: List[str] = []

        for obj in objects:
            per_item[obj.palette_id] = per_item.get(obj.palette_id, 0) + 1
            spec = obj.palette_spec()
            if spec is None:
                continue
            points += spec.cost
            if spec.classname == "light":
                lights += 1
            elif spec.classname == "script_vehicle":
                vehicles += 1
            elif spec.classname in ("trigger_hurt", "trigger_multiple", "forge_teleporter", "forge_launch_pad"):
                triggers += 1

        entity_count = len(objects)
        checks = (
            (points, self.limits.max_budget_points, "Budget points"),
            (entity_count, self.limits.max_entities, "Entity count"),
            (lights, self.limits.max_lights, "Dynamic lights"),
            (vehicles, self.limits.max_vehicles, "Vehicle cap"),
            (triggers, self.limits.max_triggers, "Trigger/gadget cap"),
        )
        for cur, cap, label in checks:
            if cur > cap:
                warnings.append(f"{label} exceeded ({cur}/{cap})")

        for pid, count in per_item.items():
            spec = PALETTE_BY_ID.get(pid)
            if spec and count > spec.max_allowed:
                warnings.append(f"{spec.display_name}: placed {count} exceeds palette limit {spec.max_allowed}")

        return ForgeBudgetReport(
            total_points=points,
            max_points=self.limits.max_budget_points,
            total_objects=len(objects) + extra_brush_count,
            entity_count=entity_count,
            light_count=lights,
            vehicle_count=vehicles,
            trigger_count=triggers,
            per_item_counts=per_item,
            warnings=warnings,
        )

    def can_spawn(self, objects: Sequence[ForgeObject], palette_id: str) -> Tuple[bool, str]:
        spec = PALETTE_BY_ID.get(palette_id)
        if spec is None:
            return False, f"Unknown Forge palette item {palette_id!r}"
        rep = self.evaluate(objects)
        if rep.total_points + spec.cost > self.limits.max_budget_points:
            return False, f"Not enough Forge budget (${spec.cost} needed)"
        if rep.per_item_counts.get(palette_id, 0) >= spec.max_allowed:
            return False, f"Maximum {spec.max_allowed} of {spec.display_name} already placed"
        if len(objects) + 1 > self.limits.max_entities:
            return False, "Scene entity limit reached"
        return True, "OK"
