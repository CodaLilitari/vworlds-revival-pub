#!/usr/bin/env python3
"""Hostile .wdb corpus runner for Windows wdbtest.exe (vwgcache/readwdb.cpp).

Generates valid + adversarial V4 .wdb payloads (empty, bad magic/version,
critical truncations, odd/zero/unterminated/oversized face data, OOB vertex,
normal, and material indices, deep child recursion > 64, invalid light type,
huge counts, and NaN/Inf floats) and verifies that wdbtest.exe handles every
single file safely without crashing, hanging, or leaking access violations.

Usage:
    python tools/fuzz/test_wdbtest_hostile.py <path/to/wdbtest.exe>
"""

import os
import struct
import subprocess
import sys
import tempfile


def make_valid_smoke() -> bytes:
    buf = bytearray()
    # Stamp 'WDBV', version 4, bgColor, 0 collision boxes, yMax, yMin
    buf += struct.pack("<IIIHdd", 0x56424457, 4, 0xFF000000, 0, 1.0, 0.0)
    # Name
    name = b"root"
    buf += struct.pack("<B", len(name)) + name
    # Identity 4x4
    buf += struct.pack(
        "<16f",
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    )
    # Velocity (3f), axis (3f), theta (1f)
    buf += struct.pack("<3f3ff", 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0)
    # 1 visual (mesh)
    buf += struct.pack("<H", 1)
    # 3 vertices
    buf += struct.pack("<H", 3)
    buf += struct.pack("<3f3f3f", -1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0)
    # 1 normal
    buf += struct.pack("<H", 1)
    buf += struct.pack("<3f", 0.0, 0.0, -1.0)
    # 1 face, 16 bytes faceData: [3, 0, 0, 1, 0, 2, 0, 0]
    buf += struct.pack("<HH", 1, 16)
    buf += struct.pack("<8H", 3, 0, 0, 1, 0, 2, 0, 0)
    # colorSource = 0, quality = 3
    buf += struct.pack("<BB", 0, 3)
    # 3 UVs + 3 vertex colors
    buf += struct.pack("<6f3I", 0.0, 0.0, 0.5, 1.0, 1.0, 0.0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
    # 1 material
    tex = b"test.bmp"
    buf += struct.pack("<B", 1)
    buf += struct.pack("<IB", 0xFF33CC66, len(tex)) + tex
    buf += struct.pack("<Bff", 1, 0.1, 16.0)
    # 1 FaceInfo (matIdx=0, props=0)
    buf += struct.pack("<BB", 0, 0)
    # 1 light (28 bytes)
    buf += struct.pack("<H", 1)
    buf += struct.pack("<HHIfffff", 1, 0, 0xFFFFFFFF, 1.0, 0.0, 0.0, 0.5, 0.5)
    # 0 children
    buf += struct.pack("<H", 0)
    return bytes(buf)


def build_mesh_wdb(
    c_vertex=3,
    c_normal=1,
    c_face=1,
    face_words=(3, 0, 0, 1, 0, 2, 0, 0),
    face_data_bytes_override=None,
    mat_idx=0,
    light_type=1,
    extra_matrix_float=None,
) -> bytes:
    buf = bytearray()
    buf += struct.pack("<IIIHdd", 0x56424457, 4, 0xFF000000, 0, 1.0, 0.0)
    buf += struct.pack("<B", 4) + b"root"
    m0 = extra_matrix_float if extra_matrix_float is not None else 1.0
    buf += struct.pack(
        "<16f",
        m0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    )
    buf += struct.pack("<3f3ff", 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0)
    buf += struct.pack("<H", 1)
    buf += struct.pack("<H", c_vertex)
    for i in range(c_vertex):
        buf += struct.pack("<3f", float(i), 0.0, 0.0)
    buf += struct.pack("<H", c_normal)
    for _ in range(c_normal):
        buf += struct.pack("<3f", 0.0, 0.0, -1.0)
    raw_fd = struct.pack(f"<{len(face_words)}H", *face_words) if face_words else b""
    fd_len = len(raw_fd) if face_data_bytes_override is None else face_data_bytes_override
    buf += struct.pack("<HH", c_face, fd_len)
    buf += raw_fd[:fd_len]
    buf += struct.pack("<BB", 0, 3)
    for _ in range(c_vertex):
        buf += struct.pack("<2f", 0.0, 0.0)
    for _ in range(c_vertex):
        buf += struct.pack("<I", 0xFFFFFFFF)
    buf += struct.pack("<B", 1)
    buf += struct.pack("<IB", 0xFF33CC66, 0)
    buf += struct.pack("<B", 0)
    for _ in range(c_face):
        buf += struct.pack("<BB", mat_idx, 0)
    buf += struct.pack("<H", 1)
    buf += struct.pack("<HHIfffff", light_type, 0, 0xFFFFFFFF, 1.0, 0.0, 0.0, 0.5, 0.5)
    buf += struct.pack("<H", 0)
    return bytes(buf)


def build_deep_frames_wdb(depth: int) -> bytes:
    buf = bytearray()
    buf += struct.pack("<IIIHdd", 0x56424457, 4, 0xFF000000, 0, 1.0, 0.0)
    for d in range(depth):
        buf += struct.pack("<B", 0)
        buf += struct.pack(
            "<16f",
            1.0, 0.0, 0.0, 0.0,
            0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, 1.0, 0.0,
            0.0, 0.0, 0.0, 1.0,
        )
        buf += struct.pack("<3f3ff", 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0)
        buf += struct.pack("<HHH", 0, 0, 0 if d == depth - 1 else 1)
    return bytes(buf)


def run_case(exe: str, tmpdir: str, name: str, payload: bytes, expect_ok: bool) -> None:
    path = os.path.join(tmpdir, f"{name}.wdb")
    with open(path, "wb") as f:
        f.write(payload)
    proc = subprocess.run(
        [exe, path],
        capture_output=True,
        text=True,
        timeout=15,
    )
    out = proc.stdout.strip()
    if expect_ok:
        if proc.returncode != 0 or '"ok":true' not in out:
            raise AssertionError(f"[{name}] expected ok=true rc=0, got rc={proc.returncode} out={out!r} err={proc.stderr!r}")
    else:
        if proc.returncode != 2 or '"ok":false' not in out:
            raise AssertionError(f"[{name}] expected ok=false rc=2, got rc={proc.returncode} out={out!r} err={proc.stderr!r}")


def main() -> int:
    if len(sys.argv) != 2:
        sys.stderr.write("usage: test_wdbtest_hostile.py <path/to/wdbtest.exe>\n")
        return 2

    exe = sys.argv[1]
    smoke = make_valid_smoke()

    # (case_name, payload, expect_ok)
    cases = [
        ("valid_smoke", smoke, True),
        ("nan_transform_sanitized", build_mesh_wdb(extra_matrix_float=float("nan")), True),
        ("inf_transform_sanitized", build_mesh_wdb(extra_matrix_float=float("inf")), True),
        ("empty_0bytes", b"", False),
        ("bad_stamp", b"XXXX" + smoke[4:], False),
        ("bad_version", smoke[:4] + struct.pack("<I", 99) + smoke[8:], False),
        ("trunc_header_10", smoke[:10], False),
        ("trunc_mid_matrix", smoke[:55], False),
        ("trunc_mid_verts", smoke[:140], False),
        ("trunc_mid_facedata", smoke[:190], False),
        ("trunc_mid_uv", smoke[:220], False),
        ("trunc_mid_light", smoke[:-10], False),
        ("trunc_minus_1", smoke[:-1], False),
        ("zero_facedata_nonzero_face", build_mesh_wdb(c_face=1, face_words=(), face_data_bytes_override=0), False),
        ("odd_facedata_len", build_mesh_wdb(c_face=1, face_words=(3, 0, 0, 1, 0, 2, 0, 0), face_data_bytes_override=15), False),
        ("unterminated_facedata", build_mesh_wdb(c_face=1, face_words=(3, 0, 0, 1, 0, 2, 0, 3)), False),
        ("huge_face_vert_count", build_mesh_wdb(c_face=1, face_words=(65535, 0, 0, 1, 0, 2, 0, 0)), False),
        ("oob_vertex_index", build_mesh_wdb(c_vertex=3, c_normal=1, c_face=1, face_words=(3, 0, 0, 1, 0, 99, 0, 0)), False),
        ("oob_normal_index", build_mesh_wdb(c_vertex=3, c_normal=1, c_face=1, face_words=(3, 0, 0, 1, 0, 2, 7, 0)), False),
        ("face_count_mismatch", build_mesh_wdb(c_vertex=3, c_normal=1, c_face=2, face_words=(3, 0, 0, 1, 0, 2, 0, 0)), False),
        ("oob_material_index", build_mesh_wdb(mat_idx=5), False),
        ("invalid_light_type", build_mesh_wdb(light_type=99), False),
        ("deep_recursion_80", build_deep_frames_wdb(80), False),
    ]

    with tempfile.TemporaryDirectory(prefix="wdb_hostile_") as tmpdir:
        for name, payload, expect_ok in cases:
            run_case(exe, tmpdir, name, payload, expect_ok)
        print(f"test_wdbtest_hostile: {len(cases)}/{len(cases)} cases passed cleanly against {exe}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
