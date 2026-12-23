"""Clean-room DirectX 6 text (.x) mesh and 24-bit BMP texture generator for V-Worlds.

Generates standard DX6 text files (`xof 0302txt 0064`) compatible with both
V-Worlds' `vwgcache` / classic `d3drm.dll` and the modern `d3drm_sdl3` facade,
alongside 24-bit uncompressed BGR `.bmp` textures readable by `d2d.dll`
(`bmpimage.cpp`) and `SDL_LoadBMP`.

Zero third-party dependencies (Python stdlib only).
"""
from __future__ import annotations

import math
import os
import struct
from dataclasses import dataclass, field
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

Vec3 = Tuple[float, float, float]
Vec2 = Tuple[float, float]
RGB = Tuple[int, int, int]

DX6_HEADER = """\
xof 0302txt 0064
template Header {
 <3D82AB43-62DA-11cf-AB39-0020AF71E433>
 WORD major;
 WORD minor;
 DWORD flags;
}
template Vector {
 <3D82AB5E-62DA-11cf-8F52-0040333594A3>
 FLOAT x;
 FLOAT y;
 FLOAT z;
}
template Coords2d {
 <F6F23F44-7686-11cf-8F52-0040333594A3>
 FLOAT u;
 FLOAT v;
}
template Matrix4x4 {
 <F6F23F45-7686-11cf-8F52-0040333594A3>
 array FLOAT matrix[16];
}
template ColorRGBA {
 <35FF44E0-6C7C-11cf-8F52-0040333594A3>
 FLOAT red;
 FLOAT green;
 FLOAT blue;
 FLOAT alpha;
}
template ColorRGB {
 <D3E16E81-7835-11cf-8F52-0040333594A3>
 FLOAT red;
 FLOAT green;
 FLOAT blue;
}
template TextureFilename {
 <A42790E1-7810-11cf-8F52-0040333594A3>
 STRING filename;
}
template Material {
 <3D82AB4D-62DA-11cf-AB39-0020AF71E433>
 ColorRGBA faceColor;
 FLOAT power;
 ColorRGB specularColor;
 ColorRGB emissiveColor;
 [...]
}
template MeshFace {
 <3D82AB5F-62DA-11cf-AB39-0020AF71E433>
 DWORD nFaceVertexIndices;
 array DWORD faceVertexIndices[nFaceVertexIndices];
}
template MeshTextureCoords {
 <F6F23F40-7686-11cf-8F52-0040333594A3>
 DWORD nTextureCoords;
 array Coords2d textureCoords[nTextureCoords];
}
template MeshMaterialList {
 <F6F23F42-7686-11cf-8F52-0040333594A3>
 DWORD nMaterials;
 DWORD nFaceIndexes;
 array DWORD faceIndexes[nFaceIndexes];
 [Material]
}
template MeshNormals {
 <F6F23F43-7686-11cf-8F52-0040333594A3>
 DWORD nNormals;
 array Vector normals[nNormals];
 DWORD nFaceNormals;
 array MeshFace faceNormals[nFaceNormals];
}
template Mesh {
 <3D82AB44-62DA-11cf-AB39-0020AF71E433>
 DWORD nVertices;
 array Vector vertices[nVertices];
 DWORD nFaces;
 array MeshFace faces[nFaces];
 [...]
}
template FrameTransformMatrix {
 <F6F23F41-7686-11cf-8F52-0040333594A3>
 Matrix4x4 frameMatrix;
}
template Frame {
 <3D82AB46-62DA-11cf-AB39-0020AF71E433>
 [...]
}
Header {
 1;
 0;
 1;
}
"""

BMP_PATTERNS = (
    "observatory_marble",
    "ashlar_stone",
    "night_sky",
    "burnished_brass",
    "celestial_orb",
    "vortex_portal",
    "stained_rose",
    "aurora_band",
    "terrace_slate",
)

MESH_KINDS = (
    "floor",
    "walls",
    "dome",
    "column",
    "pedestal",
    "sphere",
    "ring",
    "arch",
    "spire",
    "panel",
    "box",
)


@dataclass
class XMaterial:
    rgba: Tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)
    power: float = 16.0
    specular: Tuple[float, float, float] = (0.25, 0.25, 0.25)
    emissive: Tuple[float, float, float] = (0.18, 0.18, 0.22)
    texture: Optional[str] = None


@dataclass
class XMesh:
    name: str = "Mesh01"
    vertices: List[Vec3] = field(default_factory=list)
    uvs: List[Vec2] = field(default_factory=list)
    normals: List[Vec3] = field(default_factory=list)
    faces: List[Tuple[int, ...]] = field(default_factory=list)
    face_normals: List[Tuple[int, ...]] = field(default_factory=list)
    face_materials: List[int] = field(default_factory=list)
    materials: List[XMaterial] = field(default_factory=list)

    def add_material(self, mat: XMaterial) -> int:
        self.materials.append(mat)
        return len(self.materials) - 1

    def add_polygon(
        self,
        pts: Sequence[Vec3],
        uvs: Sequence[Vec2],
        outward: Vec3,
        mat_index: int = 0,
    ) -> None:
        pts_list = list(pts)
        uvs_list = list(uvs)
        if len(pts_list) < 3:
            return
        n = _normalize(outward)
        if _dot(_cross(_sub(pts_list[1], pts_list[0]), _sub(pts_list[2], pts_list[0])), n) < 0.0:
            pts_list.reverse()
            uvs_list.reverse()
        n_idx = len(self.normals)
        self.normals.append(n)
        v_indices: List[int] = []
        n_indices: List[int] = []
        for p, uv in zip(pts_list, uvs_list):
            v_indices.append(len(self.vertices))
            n_indices.append(n_idx)
            self.vertices.append((float(p[0]), float(p[1]), float(p[2])))
            self.uvs.append((float(uv[0]), float(uv[1])))
        self.faces.append(tuple(v_indices))
        self.face_normals.append(tuple(n_indices))
        self.face_materials.append(mat_index)

    def add_quad(
        self,
        p0: Vec3,
        p1: Vec3,
        p2: Vec3,
        p3: Vec3,
        outward: Vec3,
        mat_index: int = 0,
        u_scale: float = 1.0,
        v_scale: float = 1.0,
    ) -> None:
        self.add_polygon(
            (p0, p1, p2, p3),
            ((0.0, v_scale), (u_scale, v_scale), (u_scale, 0.0), (0.0, 0.0)),
            outward,
            mat_index,
        )

    def to_x_text(self) -> str:
        if not self.materials:
            self.materials.append(XMaterial())
        safe = "".join(ch if (ch.isalnum() or ch == "_") else "_" for ch in self.name) or "Mesh01"
        if not safe[0].isalpha() and safe[0] != "_":
            safe = "M_" + safe
        out: List[str] = [DX6_HEADER]
        out.append(f"Frame Frame_{safe} {{\n")
        out.append(" FrameTransformMatrix {\n")
        out.append("  1.000000, 0.000000, 0.000000, 0.000000,\n")
        out.append("  0.000000, 1.000000, 0.000000, 0.000000,\n")
        out.append("  0.000000, 0.000000, 1.000000, 0.000000,\n")
        out.append("  0.000000, 0.000000, 0.000000, 1.000000;;\n")
        out.append(" }\n")
        out.append(f" Mesh {safe} {{\n")
        out.append(f"  {len(self.vertices)};\n")
        for i, (vx, vy, vz) in enumerate(self.vertices):
            sep = ";;" if i == len(self.vertices) - 1 else ";,"
            out.append(f"  {vx:.6f};{vy:.6f};{vz:.6f}{sep}\n")

        out.append(f"  {len(self.faces)};\n")
        for i, face in enumerate(self.faces):
            sep = ";;" if i == len(self.faces) - 1 else ";,"
            idx_csv = ",".join(str(v) for v in face)
            out.append(f"  {len(face)};{idx_csv}{sep}\n")

        out.append("  MeshNormals {\n")
        out.append(f"   {len(self.normals)};\n")
        for i, (nx, ny, nz) in enumerate(self.normals):
            sep = ";;" if i == len(self.normals) - 1 else ";,"
            out.append(f"   {nx:.6f};{ny:.6f};{nz:.6f}{sep}\n")
        out.append(f"   {len(self.face_normals)};\n")
        for i, fn in enumerate(self.face_normals):
            sep = ";;" if i == len(self.face_normals) - 1 else ";,"
            idx_csv = ",".join(str(v) for v in fn)
            out.append(f"   {len(fn)};{idx_csv}{sep}\n")
        out.append("  }\n")

        out.append("  MeshTextureCoords {\n")
        out.append(f"   {len(self.uvs)};\n")
        for i, (u, v) in enumerate(self.uvs):
            sep = ";;" if i == len(self.uvs) - 1 else ";,"
            out.append(f"   {u:.6f};{v:.6f}{sep}\n")
        out.append("  }\n")

        out.append("  MeshMaterialList {\n")
        out.append(f"   {len(self.materials)};\n")
        out.append(f"   {len(self.face_materials)};\n")
        for i, mi in enumerate(self.face_materials):
            sep = ";;" if i == len(self.face_materials) - 1 else ","
            out.append(f"   {mi}{sep}\n")
        for mat in self.materials:
            r, g, b, a = mat.rgba
            sr, sg, sb = mat.specular
            er, eg, eb = mat.emissive
            out.append("   Material {\n")
            out.append(f"    {r:.4f};{g:.4f};{b:.4f};{a:.4f};;\n")
            out.append(f"    {mat.power:.4f};\n")
            out.append(f"    {sr:.4f};{sg:.4f};{sb:.4f};;\n")
            out.append(f"    {er:.4f};{eg:.4f};{eb:.4f};;\n")
            if mat.texture:
                tex_clean = mat.texture.replace("\\", "\\\\").replace('"', '\\"')
                out.append(f'    TextureFilename {{ "{tex_clean}"; }}\n')
            out.append("   }\n")
        out.append("  }\n")
        out.append(" }\n")
        out.append("}\n")
        return "".join(out)

    def save(self, path: str) -> str:
        parent = os.path.dirname(os.path.abspath(path))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(path, "w", encoding="ascii", newline="\r\n") as fh:
            fh.write(self.to_x_text())
        return os.path.abspath(path)


# -- vector helpers ----------------------------------------------------------

def _sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _dot(a: Vec3, b: Vec3) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a: Vec3, b: Vec3) -> Vec3:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _normalize(v: Vec3) -> Vec3:
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length < 1e-8:
        return (0.0, 1.0, 0.0)
    return (v[0] / length, v[1] / length, v[2] / length)


# -- 3D geometry primitives --------------------------------------------------

def build_floor(
    name: str = "Floor",
    width: float = 16.0,
    depth: float = 16.0,
    tile: float = 2.0,
    texture: Optional[str] = None,
    emissive: Tuple[float, float, float] = (0.35, 0.35, 0.40),
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, emissive=emissive))
    hx, hz = width * 0.5, depth * 0.5
    su = max(1.0, width / max(0.1, tile))
    sv = max(1.0, depth / max(0.1, tile))
    mesh.add_quad((-hx, 0.0, -hz), (hx, 0.0, -hz), (hx, 0.0, hz), (-hx, 0.0, hz),
                  (0.0, 1.0, 0.0), m, su, sv)
    return mesh


def build_walls(
    name: str = "Walls",
    width: float = 16.0,
    height: float = 4.5,
    depth: float = 16.0,
    tile: float = 2.2,
    texture: Optional[str] = None,
    emissive: Tuple[float, float, float] = (0.32, 0.32, 0.38),
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, emissive=emissive))
    hx, hz = width * 0.5, depth * 0.5
    sides = (
        ((-hx, -hz), (hx, -hz), (0.0, 0.0, 1.0), width),
        ((hx, -hz), (hx, hz), (-1.0, 0.0, 0.0), depth),
        ((hx, hz), (-hx, hz), (0.0, 0.0, -1.0), width),
        ((-hx, hz), (-hx, -hz), (1.0, 0.0, 0.0), depth),
    )
    sv = max(1.0, height / max(0.1, tile))
    for (x0, z0), (x1, z1), inward, span in sides:
        su = max(1.0, span / max(0.1, tile))
        mesh.add_quad(
            (x0, 0.0, z0), (x1, 0.0, z1), (x1, height, z1), (x0, height, z0),
            inward, m, su, sv,
        )
    return mesh


def build_dome(
    name: str = "SkyDome",
    radius: float = 12.0,
    height: float = 7.0,
    rings: int = 6,
    sides: int = 16,
    inward: bool = True,
    tile: float = 2.0,
    texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, emissive=(0.85, 0.85, 0.95)))
    sign = -1.0 if inward else 1.0
    for ri in range(rings):
        p0 = (0.5 * math.pi) * (ri / float(rings))
        p1 = (0.5 * math.pi) * ((ri + 1) / float(rings))
        r0, y0 = radius * math.cos(p0), height * math.sin(p0)
        r1, y1 = radius * math.cos(p1), height * math.sin(p1)
        for si in range(sides):
            t0 = 2.0 * math.pi * (si / float(sides))
            t1 = 2.0 * math.pi * ((si + 1) / float(sides))
            v00 = (r0 * math.sin(t0), y0, r0 * math.cos(t0))
            v10 = (r0 * math.sin(t1), y0, r0 * math.cos(t1))
            v11 = (r1 * math.sin(t1), y1, r1 * math.cos(t1))
            v01 = (r1 * math.sin(t0), y1, r1 * math.cos(t0))
            tm, pm = 0.5 * (t0 + t1), 0.5 * (p0 + p1)
            out = _normalize((
                sign * math.cos(pm) * math.sin(tm),
                sign * math.sin(pm),
                sign * math.cos(pm) * math.cos(tm),
            ))
            u0, u1 = (si / float(sides)) * tile, ((si + 1) / float(sides)) * tile
            vv0, vv1 = (1.0 - ri / float(rings)) * tile, (1.0 - (ri + 1) / float(rings)) * tile
            if ri == rings - 1:
                mesh.add_polygon(
                    (v00, v10, (0.0, height, 0.0)),
                    ((u0, vv0), (u1, vv0), (0.5 * (u0 + u1), 0.0)),
                    out, m,
                )
            else:
                mesh.add_polygon(
                    (v00, v10, v11, v01),
                    ((u0, vv0), (u1, vv0), (u1, vv1), (u0, vv1)),
                    out, m,
                )
    return mesh


def build_column(
    name: str = "Column",
    radius: float = 0.4,
    height: float = 4.2,
    sides: int = 10,
    tile: float = 1.5,
    texture: Optional[str] = None,
    cap_texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m_side = mesh.add_material(XMaterial(texture=texture, emissive=(0.30, 0.30, 0.36)))
    m_cap = mesh.add_material(XMaterial(texture=cap_texture or texture, emissive=(0.45, 0.38, 0.22)))
    ring = [
        (radius * math.sin(2.0 * math.pi * i / sides), radius * math.cos(2.0 * math.pi * i / sides))
        for i in range(sides)
    ]
    sv = max(1.0, height / max(0.1, tile))
    for i in range(sides):
        ax, az = ring[i]
        bx, bz = ring[(i + 1) % sides]
        out = _normalize((0.5 * (ax + bx), 0.0, 0.5 * (az + bz)))
        mesh.add_quad((ax, 0.0, az), (bx, 0.0, bz), (bx, height, bz), (ax, height, az),
                      out, m_side, 1.0, sv)
    top_pts = [(x, height, z) for x, z in ring]
    top_uvs = [(0.5 + x / max(2.0 * radius, 1e-5), 0.5 + z / max(2.0 * radius, 1e-5)) for x, z in ring]
    mesh.add_polygon(top_pts, top_uvs, (0.0, 1.0, 0.0), m_cap)
    return mesh


def build_pedestal(
    name: str = "Pedestal",
    tiers: Sequence[Tuple[float, float]] = ((1.7, 0.45), (0.95, 0.75)),
    sides: int = 8,
    texture: Optional[str] = None,
    cap_texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m_side = mesh.add_material(XMaterial(texture=texture, emissive=(0.35, 0.35, 0.42)))
    m_cap = mesh.add_material(XMaterial(texture=cap_texture or texture, emissive=(0.50, 0.42, 0.22)))
    y_cur = 0.0
    for r, h in tiers:
        ring = [
            (r * math.sin(2.0 * math.pi * i / sides), r * math.cos(2.0 * math.pi * i / sides))
            for i in range(sides)
        ]
        for i in range(sides):
            ax, az = ring[i]
            bx, bz = ring[(i + 1) % sides]
            out = _normalize((0.5 * (ax + bx), 0.0, 0.5 * (az + bz)))
            mesh.add_quad((ax, y_cur, az), (bx, y_cur, bz), (bx, y_cur + h, bz), (ax, y_cur + h, az),
                          out, m_side, 1.0, 1.0)
        top_pts = [(x, y_cur + h, z) for x, z in ring]
        top_uvs = [(0.5 + x / max(2.0 * r, 1e-5), 0.5 + z / max(2.0 * r, 1e-5)) for x, z in ring]
        mesh.add_polygon(top_pts, top_uvs, (0.0, 1.0, 0.0), m_cap)
        y_cur += h
    return mesh


def build_sphere(
    name: str = "CelestialCore",
    radius: float = 0.55,
    rings: int = 8,
    sides: int = 16,
    texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, emissive=(0.75, 0.75, 0.85)))
    for ri in range(rings):
        p0 = -0.5 * math.pi + math.pi * (ri / float(rings))
        p1 = -0.5 * math.pi + math.pi * ((ri + 1) / float(rings))
        r0, y0 = radius * math.cos(p0), radius * math.sin(p0)
        r1, y1 = radius * math.cos(p1), radius * math.sin(p1)
        for si in range(sides):
            t0 = 2.0 * math.pi * (si / float(sides))
            t1 = 2.0 * math.pi * ((si + 1) / float(sides))
            v00 = (r0 * math.sin(t0), y0, r0 * math.cos(t0))
            v10 = (r0 * math.sin(t1), y0, r0 * math.cos(t1))
            v11 = (r1 * math.sin(t1), y1, r1 * math.cos(t1))
            v01 = (r1 * math.sin(t0), y1, r1 * math.cos(t0))
            tm, pm = 0.5 * (t0 + t1), 0.5 * (p0 + p1)
            out = _normalize((math.cos(pm) * math.sin(tm), math.sin(pm), math.cos(pm) * math.cos(tm)))
            u0, u1 = si / float(sides), (si + 1) / float(sides)
            vv0, vv1 = 1.0 - ri / float(rings), 1.0 - (ri + 1) / float(rings)
            if ri == 0:
                mesh.add_polygon(((0.0, -radius, 0.0), v11, v01),
                                 ((0.5 * (u0 + u1), 1.0), (u1, vv1), (u0, vv1)), out, m)
            elif ri == rings - 1:
                mesh.add_polygon((v00, v10, (0.0, radius, 0.0)),
                                 ((u0, vv0), (u1, vv0), (0.5 * (u0 + u1), 0.0)), out, m)
            else:
                mesh.add_polygon((v00, v10, v11, v01),
                                 ((u0, vv0), (u1, vv0), (u1, vv1), (u0, vv1)), out, m)
    return mesh


def build_ring(
    name: str = "ArmillaryRing",
    major_radius: float = 1.4,
    minor_radius: float = 0.09,
    segments: int = 20,
    tube_segments: int = 8,
    tilt_deg: float = 28.0,
    texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, power=32.0,
                                    specular=(0.6, 0.5, 0.2), emissive=(0.55, 0.45, 0.22)))
    rad = math.radians(tilt_deg)
    ct, st = math.cos(rad), math.sin(rad)

    def pt(ua: float, va: float) -> Vec3:
        x = (major_radius + minor_radius * math.cos(va)) * math.cos(ua)
        y = minor_radius * math.sin(va)
        z = (major_radius + minor_radius * math.cos(va)) * math.sin(ua)
        return (x, y * ct - z * st, y * st + z * ct)

    for i in range(segments):
        u0 = 2.0 * math.pi * (i / float(segments))
        u1 = 2.0 * math.pi * ((i + 1) / float(segments))
        for j in range(tube_segments):
            v0 = 2.0 * math.pi * (j / float(tube_segments))
            v1 = 2.0 * math.pi * ((j + 1) / float(tube_segments))
            um, vm = 0.5 * (u0 + u1), 0.5 * (v0 + v1)
            nx, ny, nz = math.cos(vm) * math.cos(um), math.sin(vm), math.cos(vm) * math.sin(um)
            out = _normalize((nx, ny * ct - nz * st, ny * st + nz * ct))
            mesh.add_quad(pt(u0, v0), pt(u1, v0), pt(u1, v1), pt(u0, v1), out, m, 1.0, 1.0)
    return mesh


def build_arch(
    name: str = "Archway",
    width: float = 4.0,
    height: float = 4.0,
    depth: float = 0.7,
    thickness: float = 0.5,
    segments: int = 8,
    texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, emissive=(0.30, 0.30, 0.36)))
    r_out = width * 0.5
    r_in = max(0.3, r_out - thickness)
    spring_y = max(0.5, height - r_out)
    hd = depth * 0.5

    def pillar(x0: float, x1: float) -> None:
        faces = (
            ((x0, 0.0, -hd), (x1, 0.0, -hd), (x1, spring_y, -hd), (x0, spring_y, -hd), (0.0, 0.0, -1.0)),
            ((x1, 0.0, -hd), (x1, 0.0, hd), (x1, spring_y, hd), (x1, spring_y, -hd), (1.0, 0.0, 0.0)),
            ((x1, 0.0, hd), (x0, 0.0, hd), (x0, spring_y, hd), (x1, spring_y, hd), (0.0, 0.0, 1.0)),
            ((x0, 0.0, hd), (x0, 0.0, -hd), (x0, spring_y, -hd), (x0, spring_y, hd), (-1.0, 0.0, 0.0)),
        )
        for p0, p1, p2, p3, out in faces:
            mesh.add_quad(p0, p1, p2, p3, out, m, 1.0, max(1.0, spring_y / 1.5))

    pillar(-r_out, -r_in)
    pillar(r_in, r_out)
    for i in range(segments):
        a0 = math.pi * (1.0 - i / float(segments))
        a1 = math.pi * (1.0 - (i + 1) / float(segments))
        ix0, iy0 = r_in * math.cos(a0), spring_y + r_in * math.sin(a0)
        ix1, iy1 = r_in * math.cos(a1), spring_y + r_in * math.sin(a1)
        ox0, oy0 = r_out * math.cos(a0), spring_y + r_out * math.sin(a0)
        ox1, oy1 = r_out * math.cos(a1), spring_y + r_out * math.sin(a1)
        am = 0.5 * (a0 + a1)
        mesh.add_quad((ix0, iy0, hd), (ox0, oy0, hd), (ox1, oy1, hd), (ix1, iy1, hd), (0.0, 0.0, 1.0), m)
        mesh.add_quad((ix0, iy0, -hd), (ox0, oy0, -hd), (ox1, oy1, -hd), (ix1, iy1, -hd), (0.0, 0.0, -1.0), m)
        mesh.add_quad((ox0, oy0, -hd), (ox1, oy1, -hd), (ox1, oy1, hd), (ox0, oy0, hd),
                      (math.cos(am), math.sin(am), 0.0), m)
        mesh.add_quad((ix0, iy0, -hd), (ix1, iy1, -hd), (ix1, iy1, hd), (ix0, iy0, hd),
                      (-math.cos(am), -math.sin(am), 0.0), m)
    return mesh


def build_spire(
    name: str = "StarSpire",
    radius: float = 0.45,
    height: float = 1.6,
    sides: int = 4,
    texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, power=24.0, emissive=(0.55, 0.44, 0.20)))
    ring = [
        (radius * math.sin(2.0 * math.pi * i / sides), radius * math.cos(2.0 * math.pi * i / sides))
        for i in range(sides)
    ]
    apex = (0.0, height, 0.0)
    for i in range(sides):
        ax, az = ring[i]
        bx, bz = ring[(i + 1) % sides]
        mx, mz = 0.5 * (ax + bx), 0.5 * (az + bz)
        out = _normalize((mx * height, radius * radius, mz * height))
        mesh.add_polygon(((ax, 0.0, az), (bx, 0.0, bz), apex),
                         ((0.0, 1.0), (1.0, 1.0), (0.5, 0.0)), out, m)
    return mesh


def build_panel(
    name: str = "Panel",
    width: float = 2.4,
    height: float = 3.0,
    two_sided: bool = True,
    texture: Optional[str] = None,
    emissive: Tuple[float, float, float] = (0.80, 0.80, 0.90),
) -> XMesh:
    mesh = XMesh(name=name)
    m = mesh.add_material(XMaterial(texture=texture, emissive=emissive))
    hx = width * 0.5
    mesh.add_quad((-hx, 0.0, 0.0), (hx, 0.0, 0.0), (hx, height, 0.0), (-hx, height, 0.0),
                  (0.0, 0.0, -1.0), m, 1.0, 1.0)
    if two_sided:
        mesh.add_quad((-hx, 0.0, 0.0), (hx, 0.0, 0.0), (hx, height, 0.0), (-hx, height, 0.0),
                      (0.0, 0.0, 1.0), m, 1.0, 1.0)
    return mesh


def build_box(
    name: str = "Box",
    width: float = 1.2,
    height: float = 1.0,
    depth: float = 1.2,
    texture: Optional[str] = None,
    top_texture: Optional[str] = None,
) -> XMesh:
    mesh = XMesh(name=name)
    m_side = mesh.add_material(XMaterial(texture=texture, emissive=(0.30, 0.30, 0.36)))
    m_top = mesh.add_material(XMaterial(texture=top_texture or texture, emissive=(0.45, 0.38, 0.22)))
    hx, hz = width * 0.5, depth * 0.5
    mesh.add_quad((-hx, height, -hz), (hx, height, -hz), (hx, height, hz), (-hx, height, hz),
                  (0.0, 1.0, 0.0), m_top)
    mesh.add_quad((-hx, 0.0, -hz), (hx, 0.0, -hz), (hx, 0.0, hz), (-hx, 0.0, hz),
                  (0.0, -1.0, 0.0), m_side)
    for (ax, az), (bx, bz), out in (
        ((-hx, -hz), (hx, -hz), (0.0, 0.0, -1.0)),
        ((hx, -hz), (hx, hz), (1.0, 0.0, 0.0)),
        ((hx, hz), (-hx, hz), (0.0, 0.0, 1.0)),
        ((-hx, hz), (-hx, -hz), (-1.0, 0.0, 0.0)),
    ):
        mesh.add_quad((ax, 0.0, az), (bx, 0.0, bz), (bx, height, bz), (ax, height, az), out, m_side)
    return mesh


def build_mesh_by_kind(kind: str, **params) -> XMesh:
    k = str(kind).lower()
    builders = {
        "floor": build_floor,
        "walls": build_walls,
        "dome": build_dome,
        "column": build_column,
        "pedestal": build_pedestal,
        "sphere": build_sphere,
        "ring": build_ring,
        "arch": build_arch,
        "spire": build_spire,
        "panel": build_panel,
        "box": build_box,
    }
    if k not in builders:
        raise ValueError(f"Unknown xmesh kind {kind!r}; valid: {', '.join(MESH_KINDS)}")
    return builders[k](**params)


# -- 24-bit uncompressed BGR BMP procedural texture generator ----------------

def _clamp8(v: float) -> int:
    return 0 if v < 0 else (255 if v > 255 else int(v + 0.5))


def _mix(c1: RGB, c2: RGB, t: float) -> RGB:
    t = 0.0 if t < 0.0 else (1.0 if t > 1.0 else t)
    return (
        _clamp8(c1[0] + (c2[0] - c1[0]) * t),
        _clamp8(c1[1] + (c2[1] - c1[1]) * t),
        _clamp8(c1[2] + (c2[2] - c1[2]) * t),
    )


def _hash2(x: int, y: int, seed: int) -> float:
    n = (x * 374761393 + y * 668265263 + seed * 2147483647) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFFFF) / float(0x1000000)


def write_bmp24(path: str, width: int, height: int, rgb_pixels: Sequence[RGB]) -> str:
    """Write a standard 24-bit uncompressed BGR bottom-up Windows BMP."""
    row_raw = width * 3
    pad = (4 - (row_raw % 4)) % 4
    img_bytes = (row_raw + pad) * height
    file_size = 14 + 40 + img_bytes
    header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    dib = struct.pack("<IIIHHIIIIII", 40, width, height, 1, 24, 0, img_bytes, 2835, 2835, 0, 0)
    rows = bytearray()
    zero_pad = b"\x00" * pad
    for y in range(height - 1, -1, -1):
        base = y * width
        for x in range(width):
            r, g, b = rgb_pixels[base + x]
            rows.append(b)
            rows.append(g)
            rows.append(r)
        if pad:
            rows.extend(zero_pad)
    parent = os.path.dirname(os.path.abspath(path))
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(path, "wb") as fh:
        fh.write(header)
        fh.write(dib)
        fh.write(rows)
    return os.path.abspath(path)


def generate_bmp_texture(
    pattern: str,
    out_path: str,
    width: int = 128,
    height: int = 128,
    seed: int = 101,
) -> str:
    """Generate a procedural 24-bit BMP texture tailored for V-Worlds .x models."""
    return write_bmp24(out_path, width, height, texture_pixels(pattern, width, height, seed))


def texture_pixels(pattern: str, width: int, height: int, seed: int = 101) -> List[RGB]:
    """Compute identical RGB pixels for a preview or a BMP without writing a file."""
    pat = str(pattern).lower()
    if pat not in BMP_PATTERNS:
        raise ValueError(f"Unknown BMP pattern {pattern!r}; valid: {', '.join(BMP_PATTERNS)}")
    pixels: List[RGB] = []
    for y in range(height):
        v = y / float(max(1, height))
        for x in range(width):
            u = x / float(max(1, width))
            if pat == "observatory_marble":
                vein = 0.5 + 0.5 * math.sin((u * 4.0 + v * 2.0) * math.pi + math.sin(v * 6.0 * math.pi) * 0.7)
                c = _mix((26, 32, 62), (58, 72, 118), vein * 0.65)
                border = (x < 4 or y < 4 or x >= width - 4 or y >= height - 4)
                diag = abs(abs(u - 0.5) + abs(v - 0.5) - 0.28) < 0.018
                if border:
                    c = (218, 178, 86)
                elif diag:
                    c = _mix(c, (220, 184, 96), 0.72)
            elif pat == "ashlar_stone":
                rows_n = 4
                cols_n = 2
                ry = (v * rows_n) % 1.0
                row_id = int(v * rows_n)
                rx = (u * cols_n + (0.5 if row_id % 2 else 0.0)) % 1.0
                mortar = ry < 0.07 or rx < 0.05
                grain = _hash2(x // 2, y // 2, seed) * 0.14
                tone = 0.25 + 0.15 * ((row_id + int(u * cols_n)) % 3) + grain
                c = (22, 26, 42) if mortar else _mix((54, 62, 88), (94, 106, 138), tone)
            elif pat == "night_sky":
                neb = 0.5 + 0.5 * math.sin(u * 4.0 * math.pi + math.cos(v * 3.0 * math.pi))
                c = _mix((10, 14, 42), (46, 34, 96), neb * 0.55)
                h = _hash2(x, y, seed)
                if h > 0.992:
                    c = (255, 246, 210)
                elif h > 0.985:
                    c = (156, 212, 255)
            elif pat == "burnished_brass":
                shine = 0.5 + 0.5 * math.sin((v * 2.0 + u * 0.5) * math.pi)
                grain = math.sin(y * 0.8) * 0.06
                c = _mix((142, 102, 34), (242, 206, 114), shine + grain)
                if y < 3 or y >= height - 3:
                    c = (102, 70, 22)
            elif pat == "celestial_orb":
                c = (24, 30, 62)
                gx = abs((u * 6.0) % 1.0 - 0.5)
                gy = abs((v * 6.0) % 1.0 - 0.5)
                if gx < 0.05 or gy < 0.05:
                    c = (226, 186, 92)
                elif math.hypot(gx - 0.5, gy - 0.5) < 0.15:
                    c = (140, 224, 255)
            elif pat == "vortex_portal":
                dx, dy = (u - 0.5) * 2.0, (v - 0.5) * 2.0
                r = math.hypot(dx, dy)
                ang = math.atan2(dy, dx)
                swirl = 0.5 + 0.5 * math.sin(ang * 3.0 + r * 9.0)
                if r > 0.96:
                    c = (24, 28, 48)
                elif r > 0.88:
                    c = (212, 174, 86)
                elif r > 0.82:
                    c = (48, 32, 92)
                else:
                    core = max(0.0, 1.0 - r * 1.15)
                    c = _mix((42, 22, 92), (112, 198, 255), swirl * (1.0 - core * 0.5))
                    c = _mix(c, (238, 152, 255), core * 0.8)
            elif pat == "stained_rose":
                dx, dy = (u - 0.5) * 2.0, (v - 0.5) * 2.0
                r = math.hypot(dx, dy)
                ang = math.atan2(dy, dx)
                petals = 0.5 + 0.5 * math.cos(ang * 8.0)
                if r > 0.92 or abs(r - 0.52) < 0.04 or abs(math.sin(ang * 4.0)) < 0.05:
                    c = (24, 24, 38)
                else:
                    c = _mix((42, 86, 194), (248, 206, 102), petals * 0.7)
                    c = _mix(c, (176, 92, 232), max(0.0, 1.0 - r))
            elif pat == "aurora_band":
                wave = 0.5 + 0.25 * math.sin(u * 4.0 * math.pi)
                band = math.exp(-((v - wave) ** 2) / 0.04)
                c = _mix((14, 20, 48), _mix((68, 228, 196), (178, 108, 246), 0.5 + 0.5 * math.cos(u * 2.0 * math.pi)), band)
            else:  # terrace_slate
                tx, ty = (u * 4.0) % 1.0, (v * 4.0) % 1.0
                seam = tx < 0.04 or ty < 0.04
                n = _hash2(x // 2, y // 2, seed) * 0.16
                c = (24, 32, 46) if seam else _mix((46, 62, 84), (82, 106, 134), 0.35 + n)
            pixels.append(c)
    return pixels
