"""OOP Radiant CSG Brush Geometry Tools, Primitives, Carving & Playability Auditor."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Callable, List, Optional, Sequence, Tuple

from ..forge.physics import ForgeBudgetCalculator
from .map_format import BrushPlane, MapBrush, RadiantMap, Vec3, triangulate_brush


IdGen = Callable[[], int]


class BrushFactory:
    """Constructs parametric Radiant brushes (boxes, sloped ramps, N-sided cylinders, stairs, skyboxes)."""

    @staticmethod
    def make_box(
        brush_id: int,
        name: str,
        material: str,
        bmin: Vec3,
        bmax: Vec3,
    ) -> MapBrush:
        lo = (min(bmin[0], bmax[0]), min(bmin[1], bmax[1]), min(bmin[2], bmax[2]))
        hi = (max(bmin[0], bmax[0]), max(bmin[1], bmax[1]), max(bmin[2], bmax[2]))
        return MapBrush(brush_id=brush_id, name=name, material=material, bounds=(lo, hi))

    @staticmethod
    def make_wedge_ramp(
        brush_id: int,
        name: str,
        material: str,
        bmin: Vec3,
        bmax: Vec3,
        axis: str = "+x",
    ) -> MapBrush:
        """Create a true 5-plane convex wedge/ramp rising along `axis` (`+x`, `-x`, `+y`, `-y`)."""
        x0, y0, z0 = min(bmin[0], bmax[0]), min(bmin[1], bmax[1]), min(bmin[2], bmax[2])
        x1, y1, z1 = max(bmin[0], bmax[0]), max(bmin[1], bmax[1]), max(bmin[2], bmax[2])
        dx = max(8.0, x1 - x0)
        dy = max(8.0, y1 - y0)
        dz = max(4.0, z1 - z0)

        planes: List[BrushPlane] = [BrushPlane((0.0, 0.0, -1.0), -z0, material)]
        if axis in ("+x", "-x"):
            planes.extend([
                BrushPlane((0.0, -1.0, 0.0), -y0, material),
                BrushPlane((0.0, 1.0, 0.0), y1, material),
            ])
            if axis == "+x":
                planes.append(BrushPlane((1.0, 0.0, 0.0), x1, material))
                nlen = math.hypot(-dz, dx)
                nx, nz = -dz / nlen, dx / nlen
                planes.append(BrushPlane((nx, 0.0, nz), nx * x0 + nz * z0, material))
            else:
                planes.append(BrushPlane((-1.0, 0.0, 0.0), -x0, material))
                nlen = math.hypot(dz, dx)
                nx, nz = dz / nlen, dx / nlen
                planes.append(BrushPlane((nx, 0.0, nz), nx * x1 + nz * z0, material))
        else:
            planes.extend([
                BrushPlane((-1.0, 0.0, 0.0), -x0, material),
                BrushPlane((1.0, 0.0, 0.0), x1, material),
            ])
            if axis == "+y":
                planes.append(BrushPlane((0.0, 1.0, 0.0), y1, material))
                nlen = math.hypot(-dz, dy)
                ny, nz = -dz / nlen, dy / nlen
                planes.append(BrushPlane((0.0, ny, nz), ny * y0 + nz * z0, material))
            else:
                planes.append(BrushPlane((0.0, -1.0, 0.0), -y0, material))
                nlen = math.hypot(dz, dy)
                ny, nz = dz / nlen, dy / nlen
                planes.append(BrushPlane((0.0, ny, nz), ny * y1 + nz * z0, material))
        return MapBrush(brush_id=brush_id, name=name, material=material, planes=planes)

    @staticmethod
    def make_cylinder_prism(
        brush_id: int,
        name: str,
        material: str,
        center: Tuple[float, float],
        z_min: float,
        z_max: float,
        radius: float,
        sides: int = 8,
    ) -> MapBrush:
        """Build an N-sided convex column/pillar from exact radial half-space planes."""
        sides = max(5, min(16, sides))
        cx, cy = center
        rad = max(8.0, radius)
        apothem = rad * math.cos(math.pi / sides)
        planes: List[BrushPlane] = [
            BrushPlane((0.0, 0.0, 1.0), max(z_min, z_max), material),
            BrushPlane((0.0, 0.0, -1.0), -min(z_min, z_max), material),
        ]
        for i in range(sides):
            ang = (2.0 * math.pi * i) / sides
            nx, ny = math.cos(ang), math.sin(ang)
            dist = nx * cx + ny * cy + apothem
            planes.append(BrushPlane((nx, ny, 0.0), dist, material))
        return MapBrush(brush_id=brush_id, name=name, material=material, planes=planes)

    @staticmethod
    def make_staircase(
        next_id_fn: IdGen,
        name_prefix: str,
        material: str,
        origin: Vec3,
        steps: int = 6,
        width: float = 128.0,
        run: float = 32.0,
        rise: float = 16.0,
    ) -> List[MapBrush]:
        ox, oy, oz = origin
        out: List[MapBrush] = []
        hw = width * 0.5
        for idx in range(max(2, steps)):
            x0 = ox + idx * run
            x1 = x0 + run
            z1 = oz + (idx + 1) * rise
            out.append(BrushFactory.make_box(
                next_id_fn(),
                f"{name_prefix}_step_{idx + 1}",
                material,
                (x0, oy - hw, oz),
                (x1, oy + hw, z1),
            ))
        return out


class BrushCsgOperations:
    """Stateless OOP CSG transformations: Hollow, Carve/Subtract, Resize, Rotate 90, Duplicate."""

    @staticmethod
    def brush_aabb(brush: MapBrush) -> Optional[Tuple[Vec3, Vec3]]:
        if brush.bounds is not None:
            return brush.bounds
        pts = [vtx for _, _, verts, _ in triangulate_brush(brush) for vtx in verts]
        if not pts:
            return None
        return (
            (min(p[0] for p in pts), min(p[1] for p in pts), min(p[2] for p in pts)),
            (max(p[0] for p in pts), max(p[1] for p in pts), max(p[2] for p in pts)),
        )

    @staticmethod
    def hollow_brush(
        brush: MapBrush,
        next_id_fn: IdGen,
        wall_thickness: float = 16.0,
    ) -> List[MapBrush]:
        """Turn a solid box brush into 6 non-overlapping enclosing shell brushes (Radiant Hollow)."""
        aabb = BrushCsgOperations.brush_aabb(brush)
        if aabb is None:
            raise ValueError("Cannot hollow brush with empty bounds")
        (x0, y0, z0), (x1, y1, z1) = aabb
        t = max(4.0, wall_thickness)
        if (x1 - x0) <= t * 2.2 or (y1 - y0) <= t * 2.2 or (z1 - z0) <= t * 2.2:
            raise ValueError("Brush too small to hollow with current wall thickness")

        mat = brush.material
        base = brush.name
        return [
            BrushFactory.make_box(next_id_fn(), f"{base}_floor", mat, (x0, y0, z0), (x1, y1, z0 + t)),
            BrushFactory.make_box(next_id_fn(), f"{base}_ceil", mat, (x0, y0, z1 - t), (x1, y1, z1)),
            BrushFactory.make_box(next_id_fn(), f"{base}_west", mat, (x0, y0, z0 + t), (x0 + t, y1, z1 - t)),
            BrushFactory.make_box(next_id_fn(), f"{base}_east", mat, (x1 - t, y0, z0 + t), (x1, y1, z1 - t)),
            BrushFactory.make_box(next_id_fn(), f"{base}_south", mat, (x0 + t, y0, z0 + t), (x1 - t, y0 + t, z1 - t)),
            BrushFactory.make_box(next_id_fn(), f"{base}_north", mat, (x0 + t, y1 - t, z0 + t), (x1 - t, y1, z1 - t)),
        ]

    @staticmethod
    def carve_subtract(
        target: MapBrush,
        cutter_bounds: Tuple[Vec3, Vec3],
        next_id_fn: IdGen,
    ) -> List[MapBrush]:
        """Subtract `cutter_bounds` from `target` AABB cleanly into up to 6 solid boxes."""
        aabb = BrushCsgOperations.brush_aabb(target)
        if aabb is None:
            return [target]
        (tx0, ty0, tz0), (tx1, ty1, tz1) = aabb
        (cx0, cy0, cz0), (cx1, cy1, cz1) = cutter_bounds
        cx0, cx1 = min(cx0, cx1), max(cx0, cx1)
        cy0, cy1 = min(cy0, cy1), max(cy0, cy1)
        cz0, cz1 = min(cz0, cz1), max(cz0, cz1)

        ix0, iy0, iz0 = max(tx0, cx0), max(ty0, cy0), max(tz0, cz0)
        ix1, iy1, iz1 = min(tx1, cx1), min(ty1, cy1), min(tz1, cz1)
        if ix0 >= ix1 - 1e-4 or iy0 >= iy1 - 1e-4 or iz0 >= iz1 - 1e-4:
            return [target]  # No intersection

        pieces: List[MapBrush] = []
        idx = 1

        def add_piece(b0: Vec3, b1: Vec3) -> None:
            nonlocal idx
            if b1[0] - b0[0] > 1.0 and b1[1] - b0[1] > 1.0 and b1[2] - b0[2] > 1.0:
                pieces.append(BrushFactory.make_box(next_id_fn(), f"{target.name}_csg{idx}", target.material, b0, b1))
                idx += 1

        # Split cleanly along X, Y, Z slabs around intersection box (ix0..ix1, iy0..iy1, iz0..iz1)
        add_piece((tx0, ty0, tz0), (ix0, ty1, tz1))
        add_piece((ix1, ty0, tz0), (tx1, ty1, tz1))
        add_piece((ix0, ty0, tz0), (ix1, iy0, tz1))
        add_piece((ix0, iy1, tz0), (ix1, ty1, tz1))
        add_piece((ix0, iy0, tz0), (ix1, iy1, iz0))
        add_piece((ix0, iy0, iz1), (ix1, iy1, tz1))
        return pieces

    @staticmethod
    def resize_brush(brush: MapBrush, axis: int, side: int, delta: float, min_extent: float = 8.0) -> bool:
        """Grow or shrink one AABB face (`axis`: 0/1/2, `side`: -1=min or +1=max)."""
        if brush.bounds is None:
            return False
        lo = list(brush.bounds[0])
        hi = list(brush.bounds[1])
        if side < 0:
            lo[axis] = min(hi[axis] - min_extent, lo[axis] + delta)
        else:
            hi[axis] = max(lo[axis] + min_extent, hi[axis] + delta)
        brush.bounds = ((lo[0], lo[1], lo[2]), (hi[0], hi[1], hi[2]))
        return True

    @staticmethod
    def rotate_brush_z90(brush: MapBrush) -> bool:
        """Rotate a brush +90 deg around Z centered on its XY midpoint."""
        if brush.bounds is not None:
            (x0, y0, z0), (x1, y1, z1) = brush.bounds
            cx, cy = (x0 + x1) * 0.5, (y0 + y1) * 0.5
            hx, hy = (y1 - y0) * 0.5, (x1 - x0) * 0.5
            brush.bounds = ((cx - hx, cy - hy, z0), (cx + hx, cy + hy, z1))
            return True
        if brush.planes:
            # Rotate planes +90 deg around origin (x'=-y, y'=x) -> normal' = (-ny, nx, nz)
            brush.planes = [
                BrushPlane((-p.normal[1], p.normal[0], p.normal[2]), p.dist, p.material, p.uv_scale, p.uv_offset)
                for p in brush.planes
            ]
            return True
        return False


@dataclass
class MapAuditReport:
    """Validation report determining whether a map can compile & play cleanly in-game."""

    errors: List[str] = field(default_factory=list)
    warnings: List[str] = field(default_factory=list)
    entity_count: int = 0
    brush_count: int = 0
    forge_count: int = 0
    spawn_counts: dict = field(default_factory=dict)

    @property
    def playable(self) -> bool:
        return not self.errors


class MapPlayabilityAuditor:
    """Checks in-game playability across SP, MP gametypes, 1-4P split-screen & Forge rules."""

    @staticmethod
    def audit(rmap: RadiantMap, gametypes: Sequence[str] = ("dm", "tdm")) -> MapAuditReport:
        rep = MapAuditReport(
            brush_count=len(rmap.brushes),
            forge_count=len(rmap.forge_objects),
        )
        scene_ents = rmap.to_scene_entities()
        rep.entity_count = len(scene_ents)

        classes: dict[str, int] = {}
        for se in scene_ents:
            classes[se.classname] = classes.get(se.classname, 0) + 1
        rep.spawn_counts = classes

        if classes.get("worldspawn", 0) == 0:
            rep.errors.append("Missing required `worldspawn` entity.")
        if not rmap.brushes and not any(o.palette_spec() and o.palette_spec().is_structural for o in rmap.forge_objects):
            rep.warnings.append("Map has zero structural brushes or Forge platforms (players may fall).")
        if classes.get("light", 0) == 0:
            rep.warnings.append("No `light` entity placed; map lighting relies on worldspawn ambient.")

        if rmap.mode == "sp":
            if classes.get("info_player_start", 0) < 1:
                rep.errors.append("SP level requires at least one `info_player_start` entity.")
        else:
            gts = set(g.lower() for g in gametypes)
            if "dm" in gts and classes.get("spawn_dm", 0) + classes.get("info_player_start", 0) < 2:
                rep.warnings.append("FFA/DM recommends >= 2 DM spawns (`spawn_dm`) so split-screen players spawn safely.")
            if gts & {"tdm", "war", "dom", "ctf", "hq"}:
                if classes.get("spawn_tdm_allies", 0) < 1 or classes.get("spawn_tdm_axis", 0) < 1:
                    rep.errors.append("Team modes (TDM/WAR/DOM/CTF/HQ) require both `spawn_tdm_allies` and `spawn_tdm_axis`.")
            if "ctf" in gts and (classes.get("ctf_flag_allies", 0) < 1 or classes.get("ctf_flag_axis", 0) < 1):
                rep.warnings.append("CTF selected without both `ctf_flag_allies` and `ctf_flag_axis`.")

        # Validate Forge teleporter channel pairing & budget
        send_ch: set[int] = set()
        recv_ch: set[int] = set()
        for o in rmap.forge_objects:
            spec = o.palette_spec()
            if spec and spec.classname == "forge_teleporter":
                role = o.kv_overrides.get("role", "sender")
                if role in ("sender", "twoway"):
                    send_ch.add(o.channel)
                if role in ("receiver", "twoway"):
                    recv_ch.add(o.channel)
        unpaired = send_ch - recv_ch
        if unpaired:
            rep.warnings.append(f"Teleporter sender channel(s) {sorted(unpaired)} have no matching receiver.")

        budget_rep = ForgeBudgetCalculator().evaluate(rmap.forge_objects, extra_brush_count=len(rmap.brushes))
        rep.warnings.extend(budget_rep.warnings)
        return rep
