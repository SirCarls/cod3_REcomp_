"""CoD3 3D Model & Material Compiler (.obj / glTF 2.0 / .glb -> MAT v2 + MESH v2 + MLTI v100 APKF).

Follows exact verified binary offsets from docs/formats/cod3.md,
engine/crates/cod3_mesh/src/lib.rs, and engine/crates/cod3_assets/src/{material,model}.rs.
"""
from __future__ import annotations

import json
import math
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

from ..archive_bridge import cod3_fourcc, load_apkf


TYPE_MAT = cod3_fourcc("MAT ")
TYPE_MESH = cod3_fourcc("MESH")
TYPE_MLTI = cod3_fourcc("MLTI")
TYPE_TEX = cod3_fourcc("TEX ")
TYPE_FX = cod3_fourcc("FX  ")

MAT_PARAM_INT = 2
MAT_PARAM_FLOAT = 3
MAT_PARAM_FLOAT4 = 4
MAT_PARAM_TEXTURE = 11

DECL_FLOAT3 = 0x002A23B9
DECL_DEC3N = 0x002A2187
DECL_FLOAT2 = 0x002C23A5

VERTEX_BUFFER_COMMON = 0x00200001
INDEX_BUFFER_COMMON = 0x20200002

Vec2 = Tuple[float, float]
Vec3 = Tuple[float, float, float]


class MeshBuildError(ValueError):
    """Raised on malformed OBJ/glTF input or oversized index buffers."""


@dataclass
class MaterialSpec:
    name: str
    material_class: str = "fx"
    effect: str = "p_test_spec1_norm1_detail0"
    diffuse_texture: str = "none"
    normal_texture: str = "none"
    specular_texture: str = "none"
    specular_power: float = 16.0
    tint_color: Tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)


@dataclass
class SurfaceGeometry:
    material_name: str
    positions: List[Vec3] = field(default_factory=list)
    normals: List[Vec3] = field(default_factory=list)
    uvs: List[Vec2] = field(default_factory=list)
    indices: List[int] = field(default_factory=list)


@dataclass
class ModelGeometry:
    name: str
    surfaces: List[SurfaceGeometry] = field(default_factory=list)


def _pack_dec3n(n: Vec3) -> int:
    def q(v: float) -> int:
        clamped = max(-1.0, min(1.0, v))
        return int(round(clamped * 511.0)) & 0x3FF
    return (q(n[2]) << 20) | (q(n[1]) << 10) | q(n[0])


def _unpack_dec3n(word: int) -> Vec3:
    vals = []
    for shift in (0, 10, 20):
        raw = (word >> shift) & 0x3FF
        signed = raw - 0x400 if (raw & 0x200) else raw
        vals.append(max(-1.0, min(1.0, signed / 511.0)))
    return (vals[0], vals[1], vals[2])


def _compute_bounds(positions: Sequence[Vec3]) -> Tuple[Tuple[float, float, float, float], Vec3, Vec3]:
    if not positions:
        return (0.0, 0.0, 0.0, 1.0), (0.0, 0.0, 0.0), (0.0, 0.0, 0.0)
    bmin = (
        min(p[0] for p in positions),
        min(p[1] for p in positions),
        min(p[2] for p in positions),
    )
    bmax = (
        max(p[0] for p in positions),
        max(p[1] for p in positions),
        max(p[2] for p in positions),
    )
    cx = 0.5 * (bmin[0] + bmax[0])
    cy = 0.5 * (bmin[1] + bmax[1])
    cz = 0.5 * (bmin[2] + bmax[2])
    r = max(
        (math.sqrt((p[0] - cx) ** 2 + (p[1] - cy) ** 2 + (p[2] - cz) ** 2) for p in positions),
        default=1.0,
    )
    return (cx, cy, cz, max(r, 0.01)), bmin, bmax


def _gltf_to_cod3_zup(p: Vec3) -> Vec3:
    # Reverse of cod3_mesh::to_y_up [x, z, -y]
    return (p[0], -p[2], p[1])


def _cod3_zup_to_gltf_yup(p: Vec3) -> Vec3:
    return (p[0], p[2], -p[1])


def parse_obj(text: str, name: str = "model", default_material: str = "mod_default_mat",
              y_up_to_z_up: bool = False, scale: float = 1.0) -> ModelGeometry:
    """Parse Wavefront `.obj` triangles (polygons auto-fan-triangulated) into `ModelGeometry`."""
    raw_v: List[Vec3] = []
    raw_vt: List[Vec2] = []
    raw_vn: List[Vec3] = []
    by_mat: Dict[str, Tuple[List[Vec3], List[Vec3], List[Vec2], List[int], Dict[Tuple[int, int, int], int]]] = {}
    cur_mat = default_material

    def get_bucket(mat: str):
        if mat not in by_mat:
            by_mat[mat] = ([], [], [], [], {})
        return by_mat[mat]

    for line in text.splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        parts = s.split()
        cmd = parts[0]
        if cmd == "v" and len(parts) >= 4:
            p = (float(parts[1]) * scale, float(parts[2]) * scale, float(parts[3]) * scale)
            raw_v.append(_gltf_to_cod3_zup(p) if y_up_to_z_up else p)
        elif cmd == "vt" and len(parts) >= 3:
            raw_vt.append((float(parts[1]), 1.0 - float(parts[2])))
        elif cmd == "vn" and len(parts) >= 4:
            n = (float(parts[1]), float(parts[2]), float(parts[3]))
            raw_vn.append(_gltf_to_cod3_zup(n) if y_up_to_z_up else n)
        elif cmd == "usemtl" and len(parts) >= 2:
            cur_mat = parts[1]
        elif cmd == "f" and len(parts) >= 4:
            pos_list, nrm_list, uv_list, idx_list, cache = get_bucket(cur_mat)
            face_verts: List[int] = []
            for tok in parts[1:]:
                comps = tok.split("/")
                vi = int(comps[0])
                vi = vi - 1 if vi > 0 else len(raw_v) + vi
                vti = -1
                if len(comps) > 1 and comps[1]:
                    t_raw = int(comps[1])
                    vti = t_raw - 1 if t_raw > 0 else len(raw_vt) + t_raw
                vni = -1
                if len(comps) > 2 and comps[2]:
                    n_raw = int(comps[2])
                    vni = n_raw - 1 if n_raw > 0 else len(raw_vn) + n_raw
                key = (vi, vti, vni)
                if key not in cache:
                    cache[key] = len(pos_list)
                    pos_list.append(raw_v[vi])
                    uv_list.append(raw_vt[vti] if 0 <= vti < len(raw_vt) else (0.0, 0.0))
                    nrm_list.append(raw_vn[vni] if 0 <= vni < len(raw_vn) else (0.0, 0.0, 1.0))
                face_verts.append(cache[key])
            for k in range(1, len(face_verts) - 1):
                idx_list.extend((face_verts[0], face_verts[k], face_verts[k + 1]))

    surfaces = [
        SurfaceGeometry(material_name=mat, positions=p, normals=n, uvs=u, indices=idx)
        for mat, (p, n, u, idx, _) in by_mat.items()
        if p and idx
    ]
    if not surfaces:
        raise MeshBuildError(f"{name}: OBJ contained no triangle geometry")
    return ModelGeometry(name=name, surfaces=surfaces)


def parse_gltf_or_glb(path: Path, default_material: str = "mod_default_mat", scale: float = 1.0) -> ModelGeometry:
    """Import uncompressed glTF 2.0 `.gltf` (external/data URI `.bin`) or binary `.glb`."""
    raw = path.read_bytes()
    bin_blob = b""
    if path.suffix.lower() == ".glb":
        if len(raw) < 20 or raw[:4] != b"glTF":
            raise MeshBuildError(f"{path}: invalid GLB header")
        offset = 12
        gltf_json = None
        while offset + 8 <= len(raw):
            clen, ctype = struct.unpack_from("<II", raw, offset)
            cdata = raw[offset + 8:offset + 8 + clen]
            offset += 8 + clen
            if ctype == 0x4E4F534A:
                gltf_json = json.loads(cdata.decode("utf-8"))
            elif ctype == 0x004E4942 and not bin_blob:
                bin_blob = cdata
        if gltf_json is None:
            raise MeshBuildError(f"{path}: GLB missing JSON chunk")
    else:
        gltf_json = json.loads(raw.decode("utf-8"))
        buffers = gltf_json.get("buffers", [])
        if buffers:
            uri = buffers[0].get("uri", "")
            if uri.startswith("data:"):
                import base64
                bin_blob = base64.b64decode(uri.split(",", 1)[1])
            elif uri:
                bin_blob = (path.parent / uri).read_bytes()

    accessors = gltf_json.get("accessors", [])
    views = gltf_json.get("bufferViews", [])
    materials = gltf_json.get("materials", [])

    def read_accessor(acc_idx: int) -> List[Tuple[float, ...]]:
        acc = accessors[acc_idx]
        bv = views[acc["bufferView"]]
        stride = bv.get("byteStride")
        comp = acc["componentType"]
        acc_type = acc["type"]
        cnt = acc["count"]
        base = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
        comp_fmt = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}[comp]
        n_comp = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[acc_type]
        elem_size = struct.calcsize(f"<{n_comp}{comp_fmt}")
        step = stride or elem_size
        out = []
        for i in range(cnt):
            out.append(struct.unpack_from(f"<{n_comp}{comp_fmt}", bin_blob, base + i * step))
        return out

    surfaces: List[SurfaceGeometry] = []
    for mesh in gltf_json.get("meshes", []):
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            pos_raw = read_accessor(attrs["POSITION"])
            positions = [_gltf_to_cod3_zup((p[0] * scale, p[1] * scale, p[2] * scale)) for p in pos_raw]
            if "NORMAL" in attrs:
                normals = [_gltf_to_cod3_zup((n[0], n[1], n[2])) for n in read_accessor(attrs["NORMAL"])]
            else:
                normals = [(0.0, 0.0, 1.0)] * len(positions)
            if "TEXCOORD_0" in attrs:
                uvs = [(u[0], u[1]) for u in read_accessor(attrs["TEXCOORD_0"])]
            else:
                uvs = [(0.0, 0.0)] * len(positions)
            if "indices" in prim:
                indices = [int(x[0]) for x in read_accessor(prim["indices"])]
            else:
                indices = list(range(len(positions)))
            mat_idx = prim.get("material")
            mat_name = materials[mat_idx].get("name", default_material) if mat_idx is not None and mat_idx < len(materials) else default_material
            surfaces.append(SurfaceGeometry(material_name=mat_name, positions=positions, normals=normals, uvs=uvs, indices=indices))
    if not surfaces:
        raise MeshBuildError(f"{path}: glTF contained no mesh geometry")
    return ModelGeometry(name=path.stem, surfaces=surfaces)


def export_model_to_gltf(model: ModelGeometry, out_path: Path) -> Path:
    """Export any `ModelGeometry` (including unpacked APKF MESH v2) cleanly to self-contained `.gltf`."""
    import base64

    bin_data = bytearray()
    views: List[Dict[str, int]] = []
    accessors: List[Dict[str, object]] = []
    primitives: List[Dict[str, object]] = []
    mat_list: List[Dict[str, str]] = []
    mat_map: Dict[str, int] = {}

    for surf in model.surfaces:
        if surf.material_name not in mat_map:
            mat_map[surf.material_name] = len(mat_list)
            mat_list.append({"name": surf.material_name})
        mat_idx = mat_map[surf.material_name]

        yup_pos = [_cod3_zup_to_gltf_yup(p) for p in surf.positions]
        yup_nrm = [_cod3_zup_to_gltf_yup(n) for n in surf.normals]
        pmin = [min(p[i] for p in yup_pos) for i in range(3)]
        pmax = [max(p[i] for p in yup_pos) for i in range(3)]

        def push_vec3(vecs: List[Vec3], minmax: bool = False) -> int:
            while len(bin_data) % 4:
                bin_data.append(0)
            off = len(bin_data)
            for v in vecs:
                bin_data.extend(struct.pack("<3f", *v))
            v_idx = len(views)
            views.append({"buffer": 0, "byteOffset": off, "byteLength": len(vecs) * 12})
            a_idx = len(accessors)
            acc: Dict[str, object] = {
                "bufferView": v_idx, "componentType": 5126, "count": len(vecs), "type": "VEC3"
            }
            if minmax:
                acc["min"] = pmin
                acc["max"] = pmax
            accessors.append(acc)
            return a_idx

        def push_vec2(vecs: List[Vec2]) -> int:
            while len(bin_data) % 4:
                bin_data.append(0)
            off = len(bin_data)
            for v in vecs:
                bin_data.extend(struct.pack("<2f", *v))
            v_idx = len(views)
            views.append({"buffer": 0, "byteOffset": off, "byteLength": len(vecs) * 8})
            a_idx = len(accessors)
            accessors.append({"bufferView": v_idx, "componentType": 5126, "count": len(vecs), "type": "VEC2"})
            return a_idx

        pos_acc = push_vec3(yup_pos, minmax=True)
        nrm_acc = push_vec3(yup_nrm)
        uv_acc = push_vec2(surf.uvs)

        while len(bin_data) % 4:
            bin_data.append(0)
        idx_off = len(bin_data)
        for idx in surf.indices:
            bin_data.extend(struct.pack("<I", idx))
        iv_idx = len(views)
        views.append({"buffer": 0, "byteOffset": idx_off, "byteLength": len(surf.indices) * 4})
        idx_acc = len(accessors)
        accessors.append({"bufferView": iv_idx, "componentType": 5125, "count": len(surf.indices), "type": "SCALAR"})
        primitives.append({
            "attributes": {"POSITION": pos_acc, "NORMAL": nrm_acc, "TEXCOORD_0": uv_acc},
            "indices": idx_acc,
            "material": mat_idx,
        })

    uri = "data:application/octet-stream;base64," + base64.b64encode(bytes(bin_data)).decode("ascii")
    gltf = {
        "asset": {"version": "2.0", "generator": "CoD3 Mod Tools"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": model.name}],
        "meshes": [{"name": model.name, "primitives": primitives}],
        "materials": mat_list,
        "buffers": [{"uri": uri, "byteLength": len(bin_data)}],
        "bufferViews": views,
        "accessors": accessors,
    }
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(gltf, indent=2) + "\n", encoding="utf-8")
    return out_path


def _align4(buf: bytearray) -> None:
    while len(buf) % 4:
        buf.append(0)


def add_material_to_apkf(a, mat_type_idx: int, spec: MaterialSpec, tex_items: Optional[Dict[str, object]] = None):
    """Build a MAT v2 item inside APKF `a` matching engine/crates/cod3_assets/src/material.rs."""
    apkf = load_apkf()
    params = [
        ("diffuse_texture", MAT_PARAM_TEXTURE, 28, spec.diffuse_texture),
        ("normal_texture", MAT_PARAM_TEXTURE, 28, spec.normal_texture),
        ("specular_texture", MAT_PARAM_TEXTURE, 28, spec.specular_texture),
        ("specular_power", MAT_PARAM_FLOAT, 4, spec.specular_power),
        ("tint_color", MAT_PARAM_FLOAT4, 16, spec.tint_color),
    ]
    obj = bytearray(0x2C)
    table_off = len(obj)
    obj.extend(b"\x00" * (len(params) * 0x24))
    val_offs: List[int] = []
    for _pname, ptype, psize, pval in params:
        _align4(obj)
        voff = len(obj)
        val_offs.append(voff)
        if ptype == MAT_PARAM_FLOAT:
            obj.extend(struct.pack(">f", float(pval)))
        elif ptype == MAT_PARAM_FLOAT4:
            obj.extend(struct.pack(">4f", *[float(x) for x in pval]))
        elif ptype == MAT_PARAM_TEXTURE:
            obj.extend(b"\x00" * 28)
        else:
            obj.extend(b"\x00" * psize)

    struct.pack_into(">I", obj, 0x24, len(params))
    it = a.add_item(mat_type_idx, spec.name, bytes(obj))
    ptrs = it.pointers
    imps = it.imports

    ptrs.append(apkf.Pointer(0x00, apkf.Target.name(a.add_name(spec.name))))
    ptrs.append(apkf.Pointer(0x04, apkf.Target.name(a.add_name(spec.material_class))))
    if spec.effect:
        imps.append(apkf.Import(0x14, TYPE_FX, a.add_name(spec.effect), 0))
    ptrs.append(apkf.Pointer(0x28, apkf.Target(it, 0, table_off)))

    tex_lookup = tex_items or {}
    for idx, (pname, ptype, psize, pval) in enumerate(params):
        eoff = table_off + idx * 0x24
        voff = val_offs[idx]
        struct.pack_into(">I", obj, eoff + 0x10, ptype)
        struct.pack_into(">I", obj, eoff + 0x18, psize)
        ptrs.append(apkf.Pointer(eoff + 0x00, apkf.Target.name(a.add_name(pname))))
        ptrs.append(apkf.Pointer(eoff + 0x14, apkf.Target(it, 0, voff)))
        if ptype == MAT_PARAM_TEXTURE:
            tname = str(pval or "none")
            if tname in tex_lookup:
                ptrs.append(apkf.Pointer(voff, apkf.Target(tex_lookup[tname], 0, 0)))
            elif tname != "none":
                imps.append(apkf.Import(voff, TYPE_TEX, a.add_name(tname), 0))
            else:
                ptrs.append(apkf.Pointer(voff, apkf.Target.name(a.add_name("none"))))
    it.obj = bytes(obj)
    return it


def add_model_to_apkf(
    a,
    mat_type_idx: int,
    mesh_type_idx: int,
    mlti_type_idx: int,
    model: ModelGeometry,
    mat_items: Dict[str, object],
    lod1: Optional[Tuple[ModelGeometry, float]] = None,
):
    """Compile a ModelGeometry into `MESH` v2 + `MLTI` v100 APKF items with big-endian D3D buffers."""
    apkf = load_apkf()

    def build_mesh_item(geom: ModelGeometry, suffix: str, lower_lods: Sequence[Tuple[object, float]]):
        all_pos = [p for s in geom.surfaces for p in s.positions]
        sphere, _, _ = _compute_bounds(all_pos)

        obj = bytearray(0x30)
        struct.pack_into(">I", obj, 0x08, len(geom.surfaces))
        surf_table_off = len(obj)
        obj.extend(b"\x00" * (len(geom.surfaces) * 8))

        struct.pack_into(">I", obj, 0x14, len(lower_lods))
        lod_table_off = len(obj) if lower_lods else 0
        if lower_lods:
            obj.extend(b"\x00" * (len(lower_lods) * 8))
        struct.pack_into(">4f", obj, 0x20, *sphere)

        gpu = bytearray()
        surf_offsets: List[int] = []
        vb_hdr_offs: List[int] = []
        ib_hdr_offs: List[int] = []
        decl_offs: List[int] = []
        decl_elems_offs: List[int] = []

        stride = 24  # FLOAT3 pos (12) + DEC3N normal (4) + FLOAT2 uv (8)
        for surf in geom.surfaces:
            if len(surf.indices) > 65535 or len(surf.positions) > 65535:
                raise MeshBuildError(f"{geom.name}: surface exceeds 16-bit index limit ({len(surf.positions)} verts)")
            _align4(obj)
            soff = len(obj)
            surf_offsets.append(soff)
            obj.extend(b"\x00" * 0x130)

            s_sphere, s_min, s_max = _compute_bounds(surf.positions)
            struct.pack_into(">4f", obj, soff + 0x00, *s_sphere)
            struct.pack_into(">3f", obj, soff + 0x10, *s_min)
            struct.pack_into(">3f", obj, soff + 0x20, *s_max)
            struct.pack_into(">I", obj, soff + 0x48, len(surf.positions))
            struct.pack_into(">I", obj, soff + 0x58, len(surf.indices))

            while len(gpu) % 16:
                gpu.append(0)
            vb_off = len(gpu)
            for p, n, uv in zip(surf.positions, surf.normals, surf.uvs):
                gpu.extend(struct.pack(">3fI2f", p[0], p[1], p[2], _pack_dec3n(n), uv[0], uv[1]))
            vb_dwords = (len(surf.positions) * stride) // 4

            while len(gpu) % 16:
                gpu.append(0)
            ib_off = len(gpu)
            for idx in surf.indices:
                gpu.extend(struct.pack(">H", idx))
            ib_bytes = len(surf.indices) * 2

            # D3D vertex buffer header (0x20 bytes, Common 0x00200001)
            vb_hdr_off = len(obj)
            vb_hdr_offs.append(vb_hdr_off)
            obj.extend(b"\x00" * 0x20)
            struct.pack_into(">I", obj, vb_hdr_off, VERTEX_BUFFER_COMMON)
            struct.pack_into(">II", obj, vb_hdr_off + 0x18, vb_off, (vb_dwords & 0x00FFFFFF) << 2)

            # D3D index buffer header (0x20 bytes, Common 0x20200002)
            ib_hdr_off = len(obj)
            ib_hdr_offs.append(ib_hdr_off)
            obj.extend(b"\x00" * 0x20)
            struct.pack_into(">I", obj, ib_hdr_off, INDEX_BUFFER_COMMON)
            struct.pack_into(">II", obj, ib_hdr_off + 0x18, ib_off, ib_bytes)

            # Vertex declaration { u32 stride, pointer elements } + 4 D3DVERTEXELEMENT9 (POS, NRM, UV0, END)
            decl_elems_off = len(obj)
            decl_elems_offs.append(decl_elems_off)
            # Element format: u16 stream, u16 offset, u32 type, u8 method, u8 usage, u8 usage_index, u8 pad
            obj.extend(struct.pack(">HHIBBBB", 0, 0, DECL_FLOAT3, 0, 0, 0, 0))
            obj.extend(struct.pack(">HHIBBBB", 0, 12, DECL_DEC3N, 0, 3, 0, 0))
            obj.extend(struct.pack(">HHIBBBB", 0, 16, DECL_FLOAT2, 0, 5, 0, 0))
            obj.extend(struct.pack(">HHIBBBB", 0x00FF, 0, 0, 0, 0, 0, 0))

            decl_off = len(obj)
            decl_offs.append(decl_off)
            obj.extend(struct.pack(">II", stride, 0))

        while len(gpu) % 16:
            gpu.append(0)
        if not gpu:
            gpu.extend(b"\x00" * 16)

        mesh_full_name = f"{geom.name}.{suffix}"
        it = a.add_item(mesh_type_idx, mesh_full_name, bytes(obj), gpu=bytes(gpu))
        ptrs = it.pointers
        imps = it.imports

        ptrs.append(apkf.Pointer(0x00, apkf.Target.name(a.add_name(mesh_full_name))))
        ptrs.append(apkf.Pointer(0x0C, apkf.Target(it, 0, surf_table_off)))
        if lower_lods:
            ptrs.append(apkf.Pointer(0x18, apkf.Target(it, 0, lod_table_off)))
            for li, (lod_item, dist) in enumerate(lower_lods):
                ptrs.append(apkf.Pointer(lod_table_off + li * 8, apkf.Target(lod_item, 0, 0)))
                struct.pack_into(">f", obj, lod_table_off + li * 8 + 4, float(dist))

        for si, surf in enumerate(geom.surfaces):
            ptrs.append(apkf.Pointer(surf_table_off + si * 8 + 4, apkf.Target(it, 0, surf_offsets[si])))
            soff = surf_offsets[si]
            if surf.material_name in mat_items:
                ptrs.append(apkf.Pointer(soff + 0x34, apkf.Target(mat_items[surf.material_name], 0, 0)))
            else:
                imps.append(apkf.Import(soff + 0x34, TYPE_MAT, a.add_name(surf.material_name), 0))
            ptrs.append(apkf.Pointer(soff + 0x40, apkf.Target(it, 0, vb_hdr_offs[si])))
            ptrs.append(apkf.Pointer(soff + 0x50, apkf.Target(it, 0, ib_hdr_offs[si])))
            ptrs.append(apkf.Pointer(soff + 0x60, apkf.Target(it, 0, decl_offs[si])))
            ptrs.append(apkf.Pointer(decl_offs[si] + 4, apkf.Target(it, 0, decl_elems_offs[si])))

        it.obj = bytes(obj)
        return it

    lod_list = []
    if lod1 is not None:
        lod1_geom, lod1_dist = lod1
        lod1_item = build_mesh_item(lod1_geom, "lod1", [])
        lod_list.append((lod1_item, lod1_dist))
    lod0_item = build_mesh_item(model, "lod0", lod_list)

    # Build MLTI v100 root (.xemesh) linking MAT and MESH groups
    used_mats = []
    for s in model.surfaces:
        m_it = mat_items.get(s.material_name)
        if m_it is not None and m_it not in used_mats:
            used_mats.append(m_it)
    mesh_items_for_mlti = [lod0_item] + [x[0] for x in lod_list]

    groups = [
        (TYPE_MAT, used_mats),
        (TYPE_MESH, mesh_items_for_mlti),
    ]
    # MLTI: +0x00 u32 group_count, +0x04 ptr->groups (12 bytes each: u32 code, u32 cnt, ptr->members 8 bytes each)
    m_obj = bytearray(8)
    struct.pack_into(">I", m_obj, 0, len(groups))
    g_tbl_off = len(m_obj)
    m_obj.extend(b"\x00" * (len(groups) * 12))
    member_tbl_offs: List[int] = []
    for g_idx, (gcode, members) in enumerate(groups):
        moff = len(m_obj)
        member_tbl_offs.append(moff)
        m_obj.extend(b"\x00" * (len(members) * 8))
        struct.pack_into(">II", m_obj, g_tbl_off + g_idx * 12, gcode, len(members))

    xemesh_name = f"{model.name}.xemesh"
    mlti_it = a.add_item(mlti_type_idx, xemesh_name, bytes(m_obj))
    mlti_it.pointers.append(apkf.Pointer(0x04, apkf.Target(mlti_it, 0, g_tbl_off)))
    for g_idx, (_, members) in enumerate(groups):
        moff = member_tbl_offs[g_idx]
        if members:
            mlti_it.pointers.append(apkf.Pointer(g_tbl_off + g_idx * 12 + 8, apkf.Target(mlti_it, 0, moff)))
        for mi, target_it in enumerate(members):
            nm_off = target_it.name_off
            mlti_it.pointers.append(apkf.Pointer(moff + mi * 8 + 0, apkf.Target.name(nm_off)))
            mlti_it.pointers.append(apkf.Pointer(moff + mi * 8 + 4, apkf.Target(target_it, 0, 0)))

    return lod0_item, mlti_it


def parse_mesh_from_apkf(chunk, mesh_item) -> ModelGeometry:
    """Decode any `MESH` v2 item from a parsed APKF chunk back into `ModelGeometry`."""
    obj = mesh_item.obj
    gpu = mesh_item.gpu or b""
    ptr_map = {p.field: p.target for p in mesh_item.pointers if p.area == 0}

    def follow_ptr(field_off: int) -> Optional[int]:
        tgt = ptr_map.get(field_off)
        if tgt is None or tgt.item is not mesh_item:
            return None
        return tgt.offset

    surf_count = struct.unpack_from(">I", obj, 0x08)[0]
    surf_tbl = follow_ptr(0x0C)
    if surf_tbl is None:
        raise MeshBuildError("missing MESH surface table pointer")

    surfaces: List[SurfaceGeometry] = []
    for si in range(surf_count):
        soff = follow_ptr(surf_tbl + si * 8 + 4)
        if soff is None:
            continue
        mat_name = "mod_default_mat"
        mat_tgt = ptr_map.get(soff + 0x34)
        if mat_tgt is not None and mat_tgt.item is not None:
            mat_name = chunk.name(mat_tgt.item)
        else:
            for imp in mesh_item.imports:
                if imp.area == 0 and imp.field == soff + 0x34:
                    mat_name = chunk.name(imp.name_off)
                    break

        vb_hdr = follow_ptr(soff + 0x40)
        ib_hdr = follow_ptr(soff + 0x50)
        decl_off = follow_ptr(soff + 0x60)
        if vb_hdr is None or ib_hdr is None or decl_off is None:
            continue
        vcount = struct.unpack_from(">I", obj, soff + 0x48)[0]
        icount = struct.unpack_from(">I", obj, soff + 0x58)[0]
        stride = struct.unpack_from(">I", obj, decl_off)[0]
        elems_off = follow_ptr(decl_off + 4)
        if elems_off is None:
            continue

        pos_off = nrm_off = uv_off = None
        pos_type = nrm_type = uv_type = 0
        eoff = elems_off
        while eoff + 12 <= len(obj):
            stream_off = struct.unpack_from(">I", obj, eoff)[0]
            if (stream_off >> 16) == 0x00FF:
                break
            el_off = stream_off & 0xFFFF
            decl_t = struct.unpack_from(">I", obj, eoff + 4)[0]
            usage = obj[eoff + 9]
            usage_idx = obj[eoff + 10]
            if usage == 0 and usage_idx == 0:
                pos_off, pos_type = el_off, decl_t
            elif usage == 3 and usage_idx == 0:
                nrm_off, nrm_type = el_off, decl_t
            elif usage == 5 and usage_idx == 0:
                uv_off, uv_type = el_off, decl_t
            eoff += 12

        vb_off = struct.unpack_from(">I", obj, vb_hdr + 0x18)[0] & ~3
        ib_off = struct.unpack_from(">I", obj, ib_hdr + 0x18)[0]
        positions: List[Vec3] = []
        normals: List[Vec3] = []
        uvs: List[Vec2] = []
        for vi in range(vcount):
            base = vb_off + vi * stride
            if pos_off is not None and pos_type == DECL_FLOAT3:
                positions.append(struct.unpack_from(">3f", gpu, base + pos_off))
            else:
                positions.append((0.0, 0.0, 0.0))
            if nrm_off is not None and nrm_type == DECL_DEC3N:
                normals.append(_unpack_dec3n(struct.unpack_from(">I", gpu, base + nrm_off)[0]))
            else:
                normals.append((0.0, 0.0, 1.0))
            if uv_off is not None and uv_type == DECL_FLOAT2:
                uvs.append(struct.unpack_from(">2f", gpu, base + uv_off))
            else:
                uvs.append((0.0, 0.0))
        indices = [struct.unpack_from(">H", gpu, ib_off + i * 2)[0] for i in range(icount)]
        surfaces.append(SurfaceGeometry(material_name=mat_name, positions=positions, normals=normals, uvs=uvs, indices=indices))

    return ModelGeometry(name=chunk.name(mesh_item), surfaces=surfaces)
