"""Modular OOP viewports for CoD3 Radiant & Halo 3 Forge Mode (OrthoPane, Viewport3DCanvas)."""
from __future__ import annotations

import math
import tkinter as tk
from typing import Callable, Dict, List, Optional, Tuple

from ..compilers.map_format import MapBrush, RadiantMap, triangulate_brush
from ..forge.engine import ForgeSession
from ..forge.palette import PALETTE_BY_ID
from .editor_controller import Camera3D, MapEditHistory
from .theme import (
    ACCENT,
    BRUSH_EDGE,
    ENTITY_COLOR,
    GRID_MAJOR,
    GRID_MINOR,
    LIGHT_COLOR,
    SELECTED_COLOR,
    VIEWPORT_BG,
)


class OrthoPane:
    """Orthographic 2D grid pane supporting XY/XZ/YZ planes, corner resize handles, snap, zoom & pan."""

    def __init__(
        self,
        master: tk.Misc,
        axis_mode: str,
        on_select,
        on_drag_done,
        on_resize_done: Optional[Callable[[str, str, float, float], None]] = None,
    ) -> None:
        self.axis_mode = axis_mode
        self.on_select = on_select
        self.on_drag_done = on_drag_done
        self.on_resize_done = on_resize_done
        self.zoom = 0.45
        self.pan_u = 0.0
        self.pan_v = 0.0
        self._drag_start: Optional[Tuple[int, int]] = None
        self._pan_start: Optional[Tuple[int, int, float, float]] = None
        self._resize_corner: Optional[str] = None
        self._sel_handles: List[Tuple[str, float, float]] = []

        self.canvas = tk.Canvas(master, bg=VIEWPORT_BG, highlightthickness=1, highlightbackground=GRID_MAJOR)
        self.canvas.bind("<Button-1>", self._b1_down)
        self.canvas.bind("<ButtonRelease-1>", self._b1_up)
        self.canvas.bind("<Button-3>", self._pan_down)
        self.canvas.bind("<B3-Motion>", self._pan_move)
        self.canvas.bind("<MouseWheel>", self._on_wheel)
        self.canvas.bind("<Button-4>", lambda _e: self._zoom_step(1.12))
        self.canvas.bind("<Button-5>", lambda _e: self._zoom_step(0.89))

    def _to_uv(self, p: Tuple[float, float, float]) -> Tuple[float, float]:
        if self.axis_mode == "xy":
            return p[0], p[1]
        if self.axis_mode == "xz":
            return p[0], p[2]
        return p[1], p[2]

    def world_to_screen(self, u: float, v: float) -> Tuple[float, float]:
        w = max(100, self.canvas.winfo_width() or 320)
        h = max(100, self.canvas.winfo_height() or 240)
        return w * 0.5 + (u - self.pan_u) * self.zoom, h * 0.5 - (v - self.pan_v) * self.zoom

    def screen_to_world(self, sx: float, sy: float) -> Tuple[float, float]:
        w = max(100, self.canvas.winfo_width() or 320)
        h = max(100, self.canvas.winfo_height() or 240)
        return (sx - w * 0.5) / self.zoom + self.pan_u, -(sy - h * 0.5) / self.zoom + self.pan_v

    def redraw(self, rmap: RadiantMap, sel_kind: Optional[str], sel_id: Optional[int]) -> None:
        c = self.canvas
        c.delete("all")
        w = max(100, c.winfo_width() or 320)
        h = max(100, c.winfo_height() or 240)
        self._draw_grid(c, w, h, rmap.grid_size)
        self._draw_brushes(c, rmap, sel_kind, sel_id)
        self._draw_forge_items(c, rmap, sel_kind, sel_id)
        self._draw_entities(c, rmap, sel_kind, sel_id)
        labels = {"xy": "Top (X/Y)", "xz": "Front (X/Z)", "yz": "Side (Y/Z)"}
        c.create_text(8, 8, anchor="nw", fill=ACCENT, text=labels[self.axis_mode])

    def _draw_grid(self, c: tk.Canvas, w: int, h: int, grid_size: int) -> None:
        step = max(grid_size, 16)
        while step * self.zoom < 12:
            step *= 2
        u0, _v1 = self.screen_to_world(0, 0)
        u1, v0 = self.screen_to_world(w, h)
        u = math.floor(u0 / step) * step
        while u <= u1:
            sx, _ = self.world_to_screen(u, 0)
            col = "#566378" if abs(u) < 1e-4 else (GRID_MAJOR if int(round(u)) % (step * 4) == 0 else GRID_MINOR)
            c.create_line(sx, 0, sx, h, fill=col)
            u += step
        v = math.floor(v0 / step) * step
        while v <= _v1:
            _, sy = self.world_to_screen(0, v)
            col = "#566378" if abs(v) < 1e-4 else (GRID_MAJOR if int(round(v)) % (step * 4) == 0 else GRID_MINOR)
            c.create_line(0, sy, w, sy, fill=col)
            v += step

    def _draw_brushes(self, c: tk.Canvas, rmap: RadiantMap, sel_kind: Optional[str], sel_id: Optional[int]) -> None:
        self._sel_handles.clear()
        for b in rmap.brushes:
            pts_3d = [vtx for _, _, verts, _ in triangulate_brush(b) for vtx in verts]
            if not pts_3d:
                continue
            uvs = [self._to_uv(p) for p in pts_3d]
            x0, y1 = self.world_to_screen(min(p[0] for p in uvs), min(p[1] for p in uvs))
            x1, y0 = self.world_to_screen(max(p[0] for p in uvs), max(p[1] for p in uvs))
            is_sel = sel_kind == "brush" and sel_id == b.brush_id
            c.create_rectangle(x0, y0, x1, y1, outline=SELECTED_COLOR if is_sel else BRUSH_EDGE, width=2 if is_sel else 1)
            if is_sel and b.bounds is not None:
                for tag, hx, hy in (("u0v0", x0, y1), ("u1v0", x1, y1), ("u0v1", x0, y0), ("u1v1", x1, y0)):
                    self._sel_handles.append((tag, hx, hy))
                    c.create_rectangle(hx - 4, hy - 4, hx + 4, hy + 4, fill="#FFD166", outline="#111111")

    def _draw_forge_items(self, c: tk.Canvas, rmap: RadiantMap, sel_kind: Optional[str], sel_id: Optional[int]) -> None:
        for fobj in rmap.forge_objects:
            spec = PALETTE_BY_ID.get(fobj.palette_id)
            is_sel = sel_kind == "forge" and sel_id == fobj.object_id
            if fobj.expanded_brush_boxes():
                for _, _, bmin, bmax in fobj.expanded_brush_boxes():
                    b0u, b0v = self._to_uv(bmin)
                    b1u, b1v = self._to_uv(bmax)
                    x0, y1 = self.world_to_screen(b0u, b0v)
                    x1, y0 = self.world_to_screen(b1u, b1v)
                    col = SELECTED_COLOR if is_sel else (spec.color_hex if spec else "#88AACC")
                    c.create_rectangle(x0, y0, x1, y1, outline=col, width=2 if is_sel else 1, dash=(4, 2) if not is_sel else ())
            else:
                fu, fv = self._to_uv(fobj.origin)
                sx, sy = self.world_to_screen(fu, fv)
                col = SELECTED_COLOR if is_sel else (spec.color_hex if spec else "#00F5D4")
                c.create_polygon(sx, sy - 6, sx + 6, sy, sx, sy + 6, sx - 6, sy, fill=col, outline="#111111")

    def _draw_entities(self, c: tk.Canvas, rmap: RadiantMap, sel_kind: Optional[str], sel_id: Optional[int]) -> None:
        for e in rmap.entities:
            if e.classname == "worldspawn":
                continue
            eu, ev = self._to_uv(e.origin)
            sx, sy = self.world_to_screen(eu, ev)
            is_sel = sel_kind == "entity" and sel_id == e.entity_id
            col = SELECTED_COLOR if is_sel else (LIGHT_COLOR if e.classname.startswith("light") else ENTITY_COLOR)
            r = 6 if is_sel else 4
            c.create_oval(sx - r, sy - r, sx + r, sy + r, fill=col, outline="#111111")

    def _b1_down(self, evt) -> None:
        self._drag_start = (evt.x, evt.y)
        self._resize_corner = None
        if self.on_resize_done is not None:
            for tag, hx, hy in self._sel_handles:
                if abs(evt.x - hx) <= 7 and abs(evt.y - hy) <= 7:
                    self._resize_corner = tag
                    return
        wu, wv = self.screen_to_world(evt.x, evt.y)
        self.on_select(self.axis_mode, wu, wv)

    def _b1_up(self, evt) -> None:
        if self._drag_start is not None:
            dx, dy = evt.x - self._drag_start[0], evt.y - self._drag_start[1]
            if abs(dx) > 5 or abs(dy) > 5:
                if self._resize_corner is not None and self.on_resize_done is not None:
                    self.on_resize_done(self.axis_mode, self._resize_corner, dx / self.zoom, -dy / self.zoom)
                else:
                    self.on_drag_done(self.axis_mode, dx / self.zoom, -dy / self.zoom)
            self._drag_start = None
            self._resize_corner = None

    def _pan_down(self, evt) -> None:
        self._pan_start = (evt.x, evt.y, self.pan_u, self.pan_v)

    def _pan_move(self, evt) -> None:
        if self._pan_start is None:
            return
        ox, oy, pu, pv = self._pan_start
        self.pan_u = pu - (evt.x - ox) / self.zoom
        self.pan_v = pv + (evt.y - oy) / self.zoom
        self.on_select(None, 0.0, 0.0)

    def _zoom_step(self, factor: float) -> None:
        self.zoom = max(0.05, min(5.0, self.zoom * factor))
        self.on_select(None, 0.0, 0.0)

    def _on_wheel(self, evt) -> None:
        self._zoom_step(1.12 if evt.delta > 0 else 0.89)


_PHYSICS_BADGES: Dict[str, Tuple[str, str]] = {
    "normal": ("[N]", "#FF9F1C"),
    "fixed": ("[F]", "#00F5D4"),
    "phased": ("[P]", "#06D6A0"),
}


def _material_rgb(mat: str) -> Tuple[int, int, int]:
    """Return distinct intuitive base RGB tint for common Radiant/Forge material presets."""
    low = mat.lower()
    if "wood" in low or "crate" in low:
        return (160, 118, 78)
    if "sandbag" in low or "dirt" in low:
        return (176, 152, 108)
    if "metal" in low or "steel" in low:
        return (116, 136, 154)
    if "concrete" in low:
        return (118, 128, 140)
    if "floor" in low or "grass" in low:
        return (84, 112, 92)
    return (82, 106, 136)


class Viewport3DCanvas:
    """Dedicated OOP 3D perspective & Halo 3 Forge Monitor canvas with 3D grid, gizmos, beam & HUD."""

    def __init__(
        self,
        master: tk.Misc,
        camera: Camera3D,
        on_click_select: Callable[[int, int], None],
        on_look_delta: Callable[[float, float], None],
        on_wheel_delta: Optional[Callable[[int], None]] = None,
    ) -> None:
        self.camera = camera
        self.on_click_select = on_click_select
        self.on_look_delta = on_look_delta
        self.on_wheel_delta = on_wheel_delta
        self._look_start: Optional[Tuple[int, int, float, float]] = None

        self.canvas = tk.Canvas(master, bg=VIEWPORT_BG, highlightthickness=1, highlightbackground=GRID_MAJOR)
        self.canvas.bind("<Button-1>", lambda e: self.on_click_select(e.x, e.y))
        self.canvas.bind("<Button-3>", self._on_look_down)
        self.canvas.bind("<B3-Motion>", self._on_look_drag)
        if self.on_wheel_delta is not None:
            self.canvas.bind("<MouseWheel>", lambda e: self.on_wheel_delta(1 if e.delta > 0 else -1))
            self.canvas.bind("<Button-4>", lambda _e: self.on_wheel_delta(1))
            self.canvas.bind("<Button-5>", lambda _e: self.on_wheel_delta(-1))

    def _on_look_down(self, evt) -> None:
        self._look_start = (evt.x, evt.y, self.camera.yaw_deg, self.camera.pitch_deg)

    def _on_look_drag(self, evt) -> None:
        if self._look_start is None:
            return
        ox, oy, oyaw, opitch = self._look_start
        self.on_look_delta((evt.x - ox), (evt.y - oy))
        self._look_start = (evt.x, evt.y, self.camera.yaw_deg, self.camera.pitch_deg)

    def redraw(
        self,
        rmap: RadiantMap,
        forge: ForgeSession,
        sel_kind: Optional[str],
        sel_id: Optional[int],
        view_mode: str,
        gametype_filter: str = "all",
    ) -> None:
        c = self.canvas
        c.delete("all")
        w = max(120, c.winfo_width() or 480)
        h = max(120, c.winfo_height() or 360)

        self._draw_world_grid_3d(c, w, h)
        self._draw_axes(c, w, h)
        draw_faces: List[Tuple[float, List[float], str, str]] = []
        self._collect_brush_faces(rmap.brushes, lambda b: (sel_kind == "brush" and sel_id == b.brush_id, False), w, h, draw_faces)
        self._collect_forge_brushes(rmap, forge, sel_kind, sel_id, w, h, draw_faces)

        draw_faces.sort(key=lambda item: -item[0])
        for _d, pts_2d, fill_hex, edge_hex in draw_faces:
            c.create_polygon(pts_2d, fill=fill_hex, outline=edge_hex, width=1)

        self._draw_forge_markers(c, rmap, forge, sel_kind, sel_id, w, h, gametype_filter)
        self._draw_entities(c, rmap, sel_kind, sel_id, w, h, gametype_filter)
        self._draw_selection_gizmo(c, rmap, forge, sel_kind, sel_id, w, h)
        self._draw_forge_hud(c, rmap, forge, view_mode, w, h, gametype_filter)

    def _draw_world_grid_3d(self, c: tk.Canvas, w: int, h: int, half_span: int = 1024, step: int = 256) -> None:
        for v in range(-half_span, half_span + 1, step):
            col = GRID_MAJOR if v == 0 else GRID_MINOR
            for p0, p1 in (((float(-half_span), float(v), 0.0), (float(half_span), float(v), 0.0)),
                           ((float(v), float(-half_span), 0.0), (float(v), float(half_span), 0.0))):
                a = self.camera.project(p0, w, h)
                b = self.camera.project(p1, w, h)
                if a is not None and b is not None:
                    c.create_line(a[0], a[1], b[0], b[1], fill=col, width=1)

    def _draw_axes(self, c: tk.Canvas, w: int, h: int) -> None:
        origin_p = self.camera.project((0.0, 0.0, 0.0), w, h)
        if origin_p is None:
            return
        for vec, col in (((128.0, 0.0, 0.0), "#FF5555"), ((0.0, 128.0, 0.0), "#55DD77"), ((0.0, 0.0, 128.0), "#5599FF")):
            end_p = self.camera.project(vec, w, h)
            if end_p is not None:
                c.create_line(origin_p[0], origin_p[1], end_p[0], end_p[1], fill=col, width=2)

    def _collect_brush_faces(self, brushes: List[MapBrush], sel_fn, w: int, h: int, out_faces: List[Tuple[float, List[float], str, str]]) -> None:
        sun = (0.4, 0.6, 0.7)
        for b in brushes:
            is_sel, held = sel_fn(b)
            base_rgb = _material_rgb(b.material)
            for _mat, normal, verts, _uvs in triangulate_brush(b):
                pts_2d: List[float] = []
                depths: List[float] = []
                ok = True
                for v in verts:
                    pr = self.camera.project(v, w, h)
                    if pr is None:
                        ok = False
                        break
                    pts_2d.extend((pr[0], pr[1]))
                    depths.append(pr[2])
                if not ok or len(pts_2d) < 6:
                    continue
                lum = max(0.30, min(1.0, 0.45 + 0.55 * (normal[0] * sun[0] + normal[1] * sun[1] + normal[2] * sun[2])))
                r = int((235 if held else (215 if is_sel else base_rgb[0])) * lum)
                g = int((145 if held else (110 if is_sel else base_rgb[1])) * lum)
                bl = int((55 if held else (65 if is_sel else base_rgb[2])) * lum)
                out_faces.append((sum(depths) / len(depths), pts_2d, f"#{r:02x}{g:02x}{bl:02x}", "#00F5D4" if held else (SELECTED_COLOR if is_sel else BRUSH_EDGE)))

    def _collect_forge_brushes(self, rmap: RadiantMap, forge: ForgeSession, sel_kind: Optional[str], sel_id: Optional[int], w: int, h: int, out_faces) -> None:
        tmp_brushes: List[MapBrush] = []
        sel_map: Dict[int, Tuple[bool, bool]] = {}
        tid = 100000
        for fobj in rmap.forge_objects:
            for bname, bmat, bmin, bmax in fobj.expanded_brush_boxes():
                tmp_brushes.append(MapBrush(tid, bname, bmat, bounds=(bmin, bmax)))
                sel_map[tid] = (sel_kind == "forge" and sel_id == fobj.object_id, forge.held_object_id == fobj.object_id)
                tid += 1
        self._collect_brush_faces(tmp_brushes, lambda b: sel_map.get(b.brush_id, (False, False)), w, h, out_faces)

    def _draw_forge_markers(self, c: tk.Canvas, rmap: RadiantMap, forge: ForgeSession, sel_kind: Optional[str], sel_id: Optional[int], w: int, h: int, gametype_filter: str = "all") -> None:
        gt_low = gametype_filter.lower()
        for fobj in rmap.forge_objects:
            if gt_low != "all" and fobj.gametypes and gt_low not in [g.lower() for g in fobj.gametypes]:
                continue
            spec = PALETTE_BY_ID.get(fobj.palette_id)
            pr = self.camera.project(fobj.origin, w, h)
            if pr is None:
                continue
            sx, sy, _ = pr
            is_held = forge.held_object_id == fobj.object_id
            is_sel = sel_kind == "forge" and sel_id == fobj.object_id
            phys_tag, phys_col = _PHYSICS_BADGES.get(fobj.physics_mode, ("[F]", "#00F5D4"))
            ch_tag = f" [CH:{fobj.channel}]" if (spec and spec.classname == "forge_teleporter") else ""
            if spec and spec.is_structural:
                if is_held or is_sel:
                    c.create_text(
                        sx,
                        sy - 10,
                        anchor="s",
                        fill="#00F5D4" if is_held else SELECTED_COLOR,
                        text=f"{spec.display_name} {phys_tag}",
                        font=("TkDefaultFont", 8, "bold"),
                    )
                continue
            col = "#00F5D4" if is_held else (SELECTED_COLOR if is_sel else (spec.color_hex if spec else ENTITY_COLOR))
            r = 7 if (is_held or is_sel) else 5
            c.create_polygon(sx, sy - r, sx + r, sy, sx, sy + r, sx - r, sy, fill=col, outline=phys_col)
            c.create_text(
                sx + 9,
                sy,
                anchor="w",
                fill=col,
                text=f"{spec.display_name if spec else fobj.palette_id} {phys_tag}{ch_tag}",
                font=("TkDefaultFont", 8),
            )

    def _draw_entities(self, c: tk.Canvas, rmap: RadiantMap, sel_kind: Optional[str], sel_id: Optional[int], w: int, h: int, gametype_filter: str = "all") -> None:
        gt_low = gametype_filter.lower()
        for e in rmap.entities:
            if e.classname == "worldspawn":
                continue
            if gt_low != "all":
                ent_gts = e.kv.get("gametypes", "").lower().split()
                if ent_gts and gt_low not in ent_gts and e.classname not in ("light", "info_player_start"):
                    continue
            pr = self.camera.project(e.origin, w, h)
            if pr is None:
                continue
            sx, sy, _ = pr
            is_sel = sel_kind == "entity" and sel_id == e.entity_id
            col = SELECTED_COLOR if is_sel else (LIGHT_COLOR if e.classname.startswith("light") else ENTITY_COLOR)
            rad = 6 if is_sel else 4
            c.create_rectangle(sx - rad, sy - rad, sx + rad, sy + rad, fill=col, outline="#111111")
            c.create_text(sx + 8, sy, anchor="w", fill=col, text=e.classname, font=("TkDefaultFont", 8))

    def _draw_selection_gizmo(self, c: tk.Canvas, rmap: RadiantMap, forge: ForgeSession, sel_kind: Optional[str], sel_id: Optional[int], w: int, h: int) -> None:
        """Draw XYZ axis handles & yellow facing arrow at the active selection center."""
        center: Optional[Tuple[float, float, float]] = None
        yaw_deg = 0.0
        if sel_kind == "forge":
            fobj = forge.get_object(sel_id)
            if fobj is not None:
                center, yaw_deg = fobj.origin, fobj.angles[1]
        elif sel_kind == "entity":
            ent = next((e for e in rmap.entities if e.entity_id == sel_id), None)
            if ent is not None:
                center, yaw_deg = ent.origin, ent.angles[1]
        elif sel_kind == "brush":
            b = next((x for x in rmap.brushes if x.brush_id == sel_id), None)
            if b is not None and b.bounds is not None:
                center = (
                    (b.bounds[0][0] + b.bounds[1][0]) * 0.5,
                    (b.bounds[0][1] + b.bounds[1][1]) * 0.5,
                    (b.bounds[0][2] + b.bounds[1][2]) * 0.5,
                )
        if center is None:
            return
        cp = self.camera.project(center, w, h)
        if cp is None:
            return
        for dx, dy, dz, col in ((42.0, 0.0, 0.0, "#FF5555"), (0.0, 42.0, 0.0, "#55DD77"), (0.0, 0.0, 42.0, "#5599FF")):
            ep = self.camera.project((center[0] + dx, center[1] + dy, center[2] + dz), w, h)
            if ep is not None:
                c.create_line(cp[0], cp[1], ep[0], ep[1], fill=col, width=2)
        yr = math.radians(yaw_deg)
        fp = self.camera.project((center[0] + math.cos(yr) * 56.0, center[1] + math.sin(yr) * 56.0, center[2]), w, h)
        if fp is not None:
            c.create_line(cp[0], cp[1], fp[0], fp[1], fill="#FFD166", width=2, arrow="last")

    def _draw_forge_hud(self, c: tk.Canvas, rmap: RadiantMap, forge: ForgeSession, view_mode: str, w: int, h: int, gametype_filter: str = "all") -> None:
        if view_mode == "Halo 3 Forge" or forge.held_object_id is not None:
            cx, cy = w * 0.5, h * 0.5
            c.create_oval(cx - 10, cy - 10, cx + 10, cy + 10, outline="#00F5D4", width=1)
            c.create_line(cx - 15, cy, cx - 5, cy, fill="#00F5D4")
            c.create_line(cx + 5, cy, cx + 15, cy, fill="#00F5D4")
            c.create_line(cx, cy - 15, cx, cy - 5, fill="#00F5D4")
            c.create_line(cx, cy + 5, cx, cy + 15, fill="#00F5D4")
            held = forge.get_object(forge.held_object_id)
            if held is not None:
                hp = self.camera.project(held.origin, w, h)
                if hp is not None:
                    c.create_line(w * 0.5, h - 18, hp[0], hp[1], fill="#FF9F1C", width=2, dash=(6, 3))
                    c.create_line(w * 0.5, h - 18, hp[0], hp[1], fill="#00F5D4", width=1)
                spec = held.palette_spec()
                h_name = spec.display_name if spec else held.palette_id
                c.create_text(
                    w * 0.5,
                    h - 8,
                    anchor="s",
                    fill="#00F5D4",
                    text=(
                        f"HOLDING: {h_name} [{held.physics_mode.upper()}] | "
                        f"Dist: {forge.carry_distance:.0f} (Wheel / [ ]) | Drop [F] | Floor [V] | Upright [U]"
                    ),
                    font=("TkDefaultFont", 8, "bold"),
                )

        rep = forge.compute_budget(extra_brush_count=len(rmap.brushes))
        base_tag = f" [Base: {rmap.base_map}]" if rmap.base_map else ""
        hud_line = (
            f"{view_mode.upper()} | Map: {rmap.name}{base_tag} | Budget ${rep.total_points}/{rep.max_points} | "
            f"Phys: {forge.default_placement_physics.upper()} | Snap: {forge.angle_snap_deg:.0f}° | "
            f"Magnets: {'ON' if forge.magnet_snap else 'OFF'}"
            + (" | PRECISION 0.2x" if forge.precision_mode else "")
        )
        c.create_text(10, 10, anchor="nw", fill="#00F5D4" if view_mode == "Halo 3 Forge" else ACCENT, text=hud_line)
