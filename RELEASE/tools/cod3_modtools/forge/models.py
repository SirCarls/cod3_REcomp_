"""OOP domain models for Halo 3-style Forge objects inside CoD3 Radiant."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Tuple

from .palette import PALETTE_BY_ID, ForgePaletteItem


Vec3 = Tuple[float, float, float]


@dataclass
class Transform3D:
    """World-space position and Euler orientation (pitch, yaw, roll in degrees)."""

    origin: Vec3 = (0.0, 0.0, 0.0)
    angles: Vec3 = (0.0, 0.0, 0.0)

    def translate(self, dx: float, dy: float, dz: float) -> None:
        self.origin = (self.origin[0] + dx, self.origin[1] + dy, self.origin[2] + dz)

    def snap_origin(self, grid_size: float) -> None:
        if grid_size > 1.0:
            self.origin = (
                round(self.origin[0] / grid_size) * grid_size,
                round(self.origin[1] / grid_size) * grid_size,
                round(self.origin[2] / grid_size) * grid_size,
            )

    def rotated_yaw_radians(self) -> float:
        return math.radians(self.angles[1])


@dataclass
class ForgePlacementRules:
    """Halo 3-inspired per-object spawn, physics, team & gametype metadata."""

    physics_mode: str = "fixed"
    respawn_time: int = 30
    place_at_start: bool = True
    run_time_min: int = 0
    run_time_max: int = 16
    symmetrical: str = "both"
    team: str = "neutral"
    gametypes: List[str] = field(default_factory=lambda: ["dm", "tdm", "dom", "ctf", "hq", "war"])
    channel: int = 1


@dataclass
class ForgeObject:
    """Single placed Forge object encapsulating transform, placement rules, and prefab geometry."""

    object_id: int
    palette_id: str
    origin: Vec3 = (0.0, 0.0, 0.0)
    angles: Vec3 = (0.0, 0.0, 0.0)
    physics_mode: str = "fixed"
    respawn_time: int = 30
    place_at_start: bool = True
    run_time_min: int = 0
    run_time_max: int = 16
    symmetrical: str = "both"
    team: str = "neutral"
    gametypes: List[str] = field(default_factory=lambda: ["dm", "tdm", "dom", "ctf", "hq", "war"])
    channel: int = 1
    kv_overrides: Dict[str, str] = field(default_factory=dict)

    def transform(self) -> Transform3D:
        return Transform3D(origin=self.origin, angles=self.angles)

    def rules(self) -> ForgePlacementRules:
        return ForgePlacementRules(
            physics_mode=self.physics_mode,
            respawn_time=self.respawn_time,
            place_at_start=self.place_at_start,
            run_time_min=self.run_time_min,
            run_time_max=self.run_time_max,
            symmetrical=self.symmetrical,
            team=self.team,
            gametypes=list(self.gametypes),
            channel=self.channel,
        )

    def palette_spec(self) -> Optional[ForgePaletteItem]:
        return PALETTE_BY_ID.get(self.palette_id)

    def world_aabb(self) -> Tuple[Vec3, Vec3]:
        spec = self.palette_spec()
        hx, hy, hz = spec.half_extents if spec else (24.0, 24.0, 24.0)
        yr = math.radians(self.angles[1])
        c, s = abs(math.cos(yr)), abs(math.sin(yr))
        rx = hx * c + hy * s
        ry = hx * s + hy * c
        return (
            (self.origin[0] - rx, self.origin[1] - ry, self.origin[2] - hz),
            (self.origin[0] + rx, self.origin[1] + ry, self.origin[2] + hz),
        )

    def expanded_brush_boxes(self) -> List[Tuple[str, str, Vec3, Vec3]]:
        """Expand structural prefab boxes to rotated/translated world AABBs for CSG & collision."""
        spec = self.palette_spec()
        if not spec or not spec.brush_boxes:
            return []
        yr = math.radians(self.angles[1])
        cy, sy = math.cos(yr), math.sin(yr)
        boxes: List[Tuple[str, str, Vec3, Vec3]] = []
        for piece in spec.brush_boxes:
            corners = [
                (x, y, z)
                for x in (piece.rel_min[0], piece.rel_max[0])
                for y in (piece.rel_min[1], piece.rel_max[1])
                for z in (piece.rel_min[2], piece.rel_max[2])
            ]
            wc = [
                (
                    self.origin[0] + px * cy - py * sy,
                    self.origin[1] + px * sy + py * cy,
                    self.origin[2] + pz,
                )
                for (px, py, pz) in corners
            ]
            wmin = (min(p[0] for p in wc), min(p[1] for p in wc), min(p[2] for p in wc))
            wmax = (max(p[0] for p in wc), max(p[1] for p in wc), max(p[2] for p in wc))
            boxes.append((f"forge_{self.object_id}_{piece.name_suffix}", piece.material, wmin, wmax))
        return boxes

    def to_dict(self) -> Dict[str, Any]:
        return {
            "id": self.object_id,
            "palette_id": self.palette_id,
            "origin": list(self.origin),
            "angles": list(self.angles),
            "physics_mode": self.physics_mode,
            "respawn_time": self.respawn_time,
            "place_at_start": self.place_at_start,
            "run_time_min": self.run_time_min,
            "run_time_max": self.run_time_max,
            "symmetrical": self.symmetrical,
            "team": self.team,
            "gametypes": list(self.gametypes),
            "channel": self.channel,
            "kv": dict(self.kv_overrides),
        }

    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> "ForgeObject":
        orig = data.get("origin", [0.0, 0.0, 0.0])
        ang = data.get("angles", [0.0, 0.0, 0.0])
        return cls(
            object_id=int(data["id"]),
            palette_id=str(data["palette_id"]),
            origin=(float(orig[0]), float(orig[1]), float(orig[2])),
            angles=(float(ang[0]), float(ang[1]), float(ang[2])),
            physics_mode=str(data.get("physics_mode", "fixed")),
            respawn_time=int(data.get("respawn_time", 30)),
            place_at_start=bool(data.get("place_at_start", True)),
            run_time_min=int(data.get("run_time_min", 0)),
            run_time_max=int(data.get("run_time_max", 16)),
            symmetrical=str(data.get("symmetrical", "both")),
            team=str(data.get("team", "neutral")),
            gametypes=list(data.get("gametypes", ["dm", "tdm", "dom", "ctf", "hq", "war"])),
            channel=int(data.get("channel", 1)),
            kv_overrides={str(k): str(v) for k, v in data.get("kv", {}).items()},
        )
