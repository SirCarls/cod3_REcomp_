"""CoD3 Radiant Map Format (.c3map + classic Quake/CoD .map import/export) and CSG brush compiler.

Compiles box & half-space convex brushes into world triangles, bounding volumes, collision
hulls (`.c3world`), and `SceneEntity` records cleanly in pure Python.
"""
from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

from .scnb import SceneEntity
from ..forge.engine import ForgeObject
from ..forge.palette import PALETTE_BY_ID


Vec3 = Tuple[float, float, float]


def _sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _add(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _scale(a: Vec3, s: float) -> Vec3:
    return (a[0] * s, a[1] * s, a[2] * s)


def _dot(a: Vec3, b: Vec3) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a: Vec3, b: Vec3) -> Vec3:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _norm(a: Vec3) -> Vec3:
    length = math.sqrt(_dot(a, a))
    if length < 1e-8:
        return (0.0, 0.0, 1.0)
    return (a[0] / length, a[1] / length, a[2] / length)


@dataclass
class BrushPlane:
    """Half-space plane `dot(normal, p) <= dist` for a convex CSG brush face."""

    normal: Vec3
    dist: float
    material: str = "mod_default_mat"
    uv_scale: Tuple[float, float] = (1.0, 1.0)
    uv_offset: Tuple[float, float] = (0.0, 0.0)


@dataclass
class MapBrush:
    """Convex brush represented either by axis-aligned bounds or half-space planes."""

    brush_id: int
    name: str
    material: str
    bounds: Optional[Tuple[Vec3, Vec3]] = None
    planes: List[BrushPlane] = field(default_factory=list)

    def resolved_planes(self) -> List[BrushPlane]:
        if self.planes:
            return self.planes
        if self.bounds is None:
            return []
        lo, hi = self.bounds
        return [
            BrushPlane((1.0, 0.0, 0.0), hi[0], self.material),
            BrushPlane((-1.0, 0.0, 0.0), -lo[0], self.material),
            BrushPlane((0.0, 1.0, 0.0), hi[1], self.material),
            BrushPlane((0.0, -1.0, 0.0), -lo[1], self.material),
            BrushPlane((0.0, 0.0, 1.0), hi[2], self.material),
            BrushPlane((0.0, 0.0, -1.0), -lo[2], self.material),
        ]


@dataclass
class MapEntity:
    """Radiant entity node inside a `.c3map`."""

    entity_id: int
    classname: str
    origin: Vec3 = (0.0, 0.0, 0.0)
    angles: Vec3 = (0.0, 0.0, 0.0)
    kv: Dict[str, str] = field(default_factory=dict)


@dataclass
class CompiledMeshSurface:
    """Triangulated CSG world geometry grouped per material."""

    material: str
    positions: List[Vec3] = field(default_factory=list)
    normals: List[Vec3] = field(default_factory=list)
    uvs: List[Tuple[float, float]] = field(default_factory=list)
    indices: List[int] = field(default_factory=list)


@dataclass
class RadiantMap:
    """In-memory CoD3 Radiant map document (`.c3map` & `.map` interoperable)."""

    name: str
    display_name: str = "Custom Map"
    base_map: str = ""
    mode: str = "mp"
    grid_size: int = 16
    camera_origin: Vec3 = (-400.0, -400.0, 250.0)
    camera_yaw: float = 45.0
    camera_pitch: float = -25.0
    brushes: List[MapBrush] = field(default_factory=list)
    entities: List[MapEntity] = field(default_factory=list)
    forge_objects: List[ForgeObject] = field(default_factory=list)

    def next_brush_id(self) -> int:
        return max((b.brush_id for b in self.brushes), default=0) + 1

    def next_entity_id(self) -> int:
        return max((e.entity_id for e in self.entities), default=0) + 1

    def next_forge_id(self) -> int:
        return max((f.object_id for f in self.forge_objects), default=0) + 1

    def all_compile_brushes(self) -> List[MapBrush]:
        """Return explicit Radiant brushes plus expanded structural Halo-3 Forge prefabs."""
        out: List[MapBrush] = list(self.brushes)
        next_bid = self.next_brush_id()
        for fobj in self.forge_objects:
            for bname, bmat, bmin, bmax in fobj.expanded_brush_boxes():
                out.append(MapBrush(brush_id=next_bid, name=bname, material=bmat, bounds=(bmin, bmax)))
                next_bid += 1
        return out

    def to_dict(self) -> Dict[str, Any]:
        brush_list = []
        for b in self.brushes:
            entry: Dict[str, Any] = {"id": b.brush_id, "name": b.name, "material": b.material}
            if b.bounds is not None:
                entry["bounds"] = [list(b.bounds[0]), list(b.bounds[1])]
            if b.planes:
                entry["planes"] = [
                    {
                        "normal": list(p.normal),
                        "dist": p.dist,
                        "material": p.material,
                        "uv_scale": list(p.uv_scale),
                        "uv_offset": list(p.uv_offset),
                    }
                    for p in b.planes
                ]
            brush_list.append(entry)
        return {
            "format": "cod3_c3map",
            "version": 1,
            "name": self.name,
            "display_name": self.display_name,
            "base_map": self.base_map,
            "mode": self.mode,
            "grid_size": self.grid_size,
            "camera": {
                "origin": list(self.camera_origin),
                "yaw": self.camera_yaw,
                "pitch": self.camera_pitch,
            },
            "brushes": brush_list,
            "entities": [
                {
                    "id": e.entity_id,
                    "classname": e.classname,
                    "origin": list(e.origin),
                    "angles": list(e.angles),
                    "kv": e.kv,
                }
                for e in self.entities
            ],
            "forge_objects": [f.to_dict() for f in self.forge_objects],
        }

    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> "RadiantMap":
        if data.get("format") != "cod3_c3map":
            raise ValueError("not a cod3_c3map file")
        cam = data.get("camera", {})
        origin_raw = cam.get("origin", [-400.0, -400.0, 250.0])
        rmap = cls(
            name=str(data.get("name", "untitled")),
            display_name=str(data.get("display_name", data.get("name", "Untitled"))),
            base_map=str(data.get("base_map", "")),
            mode=str(data.get("mode", "mp")),
            grid_size=int(data.get("grid_size", 16)),
            camera_origin=(float(origin_raw[0]), float(origin_raw[1]), float(origin_raw[2])),
            camera_yaw=float(cam.get("yaw", 45.0)),
            camera_pitch=float(cam.get("pitch", -25.0)),
        )
        for rb in data.get("brushes", []):
            bnds = None
            if "bounds" in rb and len(rb["bounds"]) == 2:
                b0, b1 = rb["bounds"]
                bnds = ((float(b0[0]), float(b0[1]), float(b0[2])), (float(b1[0]), float(b1[1]), float(b1[2])))
            planes = [
                BrushPlane(
                    normal=(float(p["normal"][0]), float(p["normal"][1]), float(p["normal"][2])),
                    dist=float(p["dist"]),
                    material=str(p.get("material", rb.get("material", "mod_default_mat"))),
                    uv_scale=(float(p.get("uv_scale", [1.0, 1.0])[0]), float(p.get("uv_scale", [1.0, 1.0])[1])),
                    uv_offset=(float(p.get("uv_offset", [0.0, 0.0])[0]), float(p.get("uv_offset", [0.0, 0.0])[1])),
                )
                for p in rb.get("planes", [])
            ]
            rmap.brushes.append(MapBrush(
                brush_id=int(rb.get("id", rmap.next_brush_id())),
                name=str(rb.get("name", "brush")),
                material=str(rb.get("material", "mod_default_mat")),
                bounds=bnds,
                planes=planes,
            ))
        for re_ent in data.get("entities", []):
            orig = re_ent.get("origin", [0.0, 0.0, 0.0])
            ang = re_ent.get("angles", [0.0, 0.0, 0.0])
            rmap.entities.append(MapEntity(
                entity_id=int(re_ent.get("id", rmap.next_entity_id())),
                classname=str(re_ent.get("classname", "info_null")),
                origin=(float(orig[0]), float(orig[1]), float(orig[2])),
                angles=(float(ang[0]), float(ang[1]), float(ang[2])),
                kv={str(k): str(v) for k, v in re_ent.get("kv", {}).items()},
            ))
        for rf in data.get("forge_objects", []):
            rmap.forge_objects.append(ForgeObject.from_dict(rf))
        return rmap

    def save_c3map(self, path: Path) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(self.to_dict(), indent=2) + "\n", encoding="utf-8")

    @classmethod
    def load_c3map(cls, path: Path) -> "RadiantMap":
        return cls.from_dict(json.loads(path.read_text(encoding="utf-8")))

    def to_scene_entities(self) -> List[SceneEntity]:
        ents = [
            SceneEntity(classname=e.classname, origin=e.origin, angles=e.angles, kv=dict(e.kv))
            for e in self.entities
        ]
        for fobj in self.forge_objects:
            spec = PALETTE_BY_ID.get(fobj.palette_id)
            if spec is None or spec.is_structural:
                continue
            kv = dict(spec.default_kv)
            kv.update(fobj.kv_overrides)
            kv["gametypes"] = " ".join(fobj.gametypes)
            kv["team"] = fobj.team
            kv["forge_physics"] = fobj.physics_mode
            kv["respawn_time"] = str(fobj.respawn_time)
            kv["place_at_start"] = "1" if fobj.place_at_start else "0"
            kv["symmetrical"] = fobj.symmetrical
            if spec.classname == "forge_teleporter":
                kv.setdefault("targetname", f"forge_tele_{fobj.object_id}")
                kv["channel"] = str(fobj.channel)
            elif spec.classname == "forge_launch_pad":
                kv.setdefault("targetname", f"forge_pad_{fobj.object_id}")
            ents.append(SceneEntity(classname=spec.classname, origin=fobj.origin, angles=fobj.angles, kv=kv))
        return ents


def _intersect_three_planes(p1: BrushPlane, p2: BrushPlane, p3: BrushPlane) -> Optional[Vec3]:
    """Solve linear system `dot(n_i, x) = d_i` via Cramer / scalar triple product."""
    n1, n2, n3 = p1.normal, p2.normal, p3.normal
    c23 = _cross(n2, n3)
    denom = _dot(n1, c23)
    if abs(denom) < 1e-6:
        return None
    c31 = _cross(n3, n1)
    c12 = _cross(n1, n2)
    pt = _add(
        _add(_scale(c23, p1.dist), _scale(c31, p2.dist)),
        _scale(c12, p3.dist),
    )
    return _scale(pt, 1.0 / denom)


def _point_inside_brush(pt: Vec3, planes: List[BrushPlane], eps: float = 1e-2) -> bool:
    for p in planes:
        if _dot(p.normal, pt) - p.dist > eps:
            return False
    return True


def _dedup_points(pts: List[Vec3], eps: float = 1e-2) -> List[Vec3]:
    out: List[Vec3] = []
    for p in pts:
        if not any(
            abs(p[0] - q[0]) < eps and abs(p[1] - q[1]) < eps and abs(p[2] - q[2]) < eps
            for q in out
        ):
            out.append(p)
    return out


def _project_uv(pt: Vec3, normal: Vec3, scale: Tuple[float, float], off: Tuple[float, float]) -> Tuple[float, float]:
    ax, ay, az = abs(normal[0]), abs(normal[1]), abs(normal[2])
    if az >= ax and az >= ay:
        u, v = pt[0], pt[1]
    elif ax >= ay and ax >= az:
        u, v = pt[1], pt[2]
    else:
        u, v = pt[0], pt[2]
    return (u / 128.0 * scale[0] + off[0], v / 128.0 * scale[1] + off[1])


def triangulate_brush(brush: MapBrush) -> List[Tuple[str, Vec3, List[Vec3], List[Tuple[float, float]]]]:
    """Convert any convex brush (AABB or half-space planes) into CCW polygon faces `(mat, normal, verts, uvs)`."""
    planes = brush.resolved_planes()
    n = len(planes)
    faces: List[Tuple[str, Vec3, List[Vec3], List[Tuple[float, float]]]] = []
    for i in range(n):
        pi = planes[i]
        raw_verts: List[Vec3] = []
        for j in range(n):
            if j == i:
                continue
            for k in range(j + 1, n):
                if k == i:
                    continue
                pt = _intersect_three_planes(pi, planes[j], planes[k])
                if pt is not None and _point_inside_brush(pt, planes):
                    raw_verts.append(pt)
        verts = _dedup_points(raw_verts)
        if len(verts) < 3:
            continue
        cx = sum(v[0] for v in verts) / len(verts)
        cy = sum(v[1] for v in verts) / len(verts)
        cz = sum(v[2] for v in verts) / len(verts)
        center = (cx, cy, cz)
        normal = _norm(pi.normal)
        ref_vec = (0.0, 0.0, 1.0) if abs(normal[2]) < 0.9 else (1.0, 0.0, 0.0)
        tangent = _norm(_cross(ref_vec, normal))
        bitangent = _cross(normal, tangent)
        verts.sort(key=lambda v: math.atan2(_dot(_sub(v, center), bitangent), _dot(_sub(v, center), tangent)))
        uvs = [_project_uv(v, normal, pi.uv_scale, pi.uv_offset) for v in verts]
        faces.append((pi.material, normal, verts, uvs))
    return faces


def compile_map_geometry(rmap: RadiantMap) -> Tuple[List[CompiledMeshSurface], Dict[str, Any]]:
    """Compile all Radiant CSG brushes into batched surfaces and collision hull metadata."""
    by_mat: Dict[str, CompiledMeshSurface] = {}
    collision_brushes: List[Dict[str, Any]] = []

    for brush in rmap.all_compile_brushes():
        faces = triangulate_brush(brush)
        all_pts: List[Vec3] = []
        for mat, normal, verts, uvs in faces:
            all_pts.extend(verts)
            surf = by_mat.get(mat)
            if surf is None:
                surf = CompiledMeshSurface(material=mat)
                by_mat[mat] = surf
            base_idx = len(surf.positions)
            for v, uv in zip(verts, uvs):
                surf.positions.append(v)
                surf.normals.append(normal)
                surf.uvs.append(uv)
            for t in range(1, len(verts) - 1):
                surf.indices.extend((base_idx, base_idx + t, base_idx + t + 1))

        if all_pts:
            bmin = [min(p[i] for p in all_pts) for i in range(3)]
            bmax = [max(p[i] for p in all_pts) for i in range(3)]
        elif brush.bounds is not None:
            bmin = list(brush.bounds[0])
            bmax = list(brush.bounds[1])
        else:
            bmin, bmax = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]

        collision_brushes.append({
            "id": brush.brush_id,
            "name": brush.name,
            "material": brush.material,
            "min": bmin,
            "max": bmax,
            "planes": [
                {"n": list(p.normal), "d": p.dist} for p in brush.resolved_planes()
            ],
        })

    c3world = {
        "format": "cod3_c3world_v1",
        "map": rmap.name,
        "display_name": rmap.display_name,
        "surface_count": len(by_mat),
        "collision_brushes": collision_brushes,
        "lights": [
            {
                "origin": list(e.origin),
                "color": [float(x) for x in e.kv.get("color", e.kv.get("_color", "1 1 1")).split()[:3]],
                "radius": float(e.kv.get("light", "300")),
            }
            for e in rmap.entities
            if e.classname.startswith("light")
        ],
    }
    return list(by_mat.values()), c3world


_PLANE_LINE_RE = re.compile(
    r"\(\s*([^)]+)\s*\)\s*\(\s*([^)]+)\s*\)\s*\(\s*([^)]+)\s*\)\s+(\S+)(.*)"
)


def parse_quake_cod_map(text: str, name: str = "imported_map") -> RadiantMap:
    """Import classic Quake / CoD1-CoD4-WaW-BO3 `.map` text into a `RadiantMap`."""
    rmap = RadiantMap(name=name, display_name=name)
    cur_ent: Optional[MapEntity] = None
    in_brush = False
    cur_planes: List[BrushPlane] = []
    depth = 0

    for raw_line in text.splitlines():
        line = raw_line.split("//", 1)[0].strip()
        if not line:
            continue
        if line == "{":
            depth += 1
            if depth == 1:
                cur_ent = MapEntity(entity_id=rmap.next_entity_id(), classname="info_null")
            elif depth == 2:
                in_brush = True
                cur_planes = []
            continue
        if line == "}":
            if depth == 2 and in_brush:
                in_brush = False
                if cur_planes:
                    mat = cur_planes[0].material
                    rmap.brushes.append(MapBrush(
                        brush_id=rmap.next_brush_id(),
                        name=f"brush_{len(rmap.brushes) + 1}",
                        material=mat,
                        planes=cur_planes,
                    ))
            elif depth == 1 and cur_ent is not None:
                if "origin" in cur_ent.kv:
                    parts = [float(x) for x in cur_ent.kv.pop("origin").split()[:3]]
                    if len(parts) == 3:
                        cur_ent.origin = (parts[0], parts[1], parts[2])
                if "angles" in cur_ent.kv:
                    parts = [float(x) for x in cur_ent.kv.pop("angles").split()[:3]]
                    if len(parts) == 3:
                        cur_ent.angles = (parts[0], parts[1], parts[2])
                cur_ent.classname = cur_ent.kv.pop("classname", cur_ent.classname)
                rmap.entities.append(cur_ent)
                cur_ent = None
            depth = max(0, depth - 1)
            continue

        if depth == 1 and cur_ent is not None and line.startswith('"'):
            kv_match = re.match(r'^"([^"]*)"\s+"([^"]*)"', line)
            if kv_match:
                cur_ent.kv[kv_match.group(1)] = kv_match.group(2)
        elif depth == 2 and in_brush:
            pm = _PLANE_LINE_RE.match(line)
            if pm:
                p1 = tuple(float(x) for x in pm.group(1).split()[:3])
                p2 = tuple(float(x) for x in pm.group(2).split()[:3])
                p3 = tuple(float(x) for x in pm.group(3).split()[:3])
                mat = pm.group(4)
                # Quake `.map` plane points (p1, p2, p3) wind clockwise from outside:
                # normal pointing outward is cross(p1 - p2, p3 - p2)
                n = _norm(_cross(_sub(p1, p2), _sub(p3, p2)))  # type: ignore[arg-type]
                d = _dot(n, p1)  # type: ignore[arg-type]
                cur_planes.append(BrushPlane(normal=n, dist=d, material=mat))
    return rmap


def export_quake_cod_map(rmap: RadiantMap) -> str:
    """Export a `RadiantMap` to classic `.map` text for interoperability with Radiant tools."""
    lines: List[str] = ["// Exported by CoD3 Mod Tools Radiant"]
    world_ent = next((e for e in rmap.entities if e.classname == "worldspawn"), None)
    lines.append("{")
    lines.append('"classname" "worldspawn"')
    if world_ent:
        for k, v in world_ent.kv.items():
            lines.append(f'"{k}" "{v}"')
    for b in rmap.all_compile_brushes():
        lines.append("{")
        for p in b.resolved_planes():
            n = _norm(p.normal)
            base = _scale(n, p.dist)
            up = (0.0, 0.0, 1.0) if abs(n[2]) < 0.9 else (1.0, 0.0, 0.0)
            u = _norm(_cross(up, n))
            v = _cross(n, u)
            p1 = base
            p2 = _add(base, _scale(u, 64.0))
            p3 = _add(base, _scale(v, 64.0))
            # Match outward normal convention cross(p1 - p2, p3 - p2) == n
            if _dot(_cross(_sub(p1, p2), _sub(p3, p2)), n) < 0:
                p2, p3 = p3, p2
            lines.append(
                f"( {p1[0]:.2f} {p1[1]:.2f} {p1[2]:.2f} ) "
                f"( {p2[0]:.2f} {p2[1]:.2f} {p2[2]:.2f} ) "
                f"( {p3[0]:.2f} {p3[1]:.2f} {p3[2]:.2f} ) {p.material} 0 0 0 1.0 1.0"
            )
        lines.append("}")
    lines.append("}")

    for e in rmap.entities:
        if e.classname == "worldspawn":
            continue
        lines.append("{")
        lines.append(f'"classname" "{e.classname}"')
        lines.append(f'"origin" "{e.origin[0]:.3f} {e.origin[1]:.3f} {e.origin[2]:.3f}"')
        lines.append(f'"angles" "{e.angles[0]:.3f} {e.angles[1]:.3f} {e.angles[2]:.3f}"')
        for k, v in e.kv.items():
            lines.append(f'"{k}" "{v}"')
        lines.append("}")
    return "\n".join(lines) + "\n"
