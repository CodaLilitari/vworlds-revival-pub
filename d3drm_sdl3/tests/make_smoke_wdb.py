#!/usr/bin/env python3
"""Generate a minimal valid V4 .wdb file for headless wdbtest.exe smoke testing."""
import struct
import sys


def make_smoke_wdb(path: str) -> None:
    buf = bytearray()
    # Archive header: stamp 'WDBV', version 4, bg color, 0 collision boxes, yMax, yMin
    buf += struct.pack("<IIIHdd", 0x56424457, 4, 0xFF000000, 0, 1.0, 0.0)

    # Root frame name
    name = b"root"
    buf += struct.pack("<B", len(name)) + name

    # Identity 4x4 transform
    ident = [
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]
    buf += struct.pack("<16f", *ident)

    # Velocity (3f), rotation axis (3f), theta (1f)
    buf += struct.pack("<3f3ff", 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0)

    # 1 visual (Mesh)
    buf += struct.pack("<H", 1)
    # 3 vertices
    buf += struct.pack("<H", 3)
    buf += struct.pack("<3f3f3f", -1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0)
    # 1 normal
    buf += struct.pack("<H", 1)
    buf += struct.pack("<3f", 0.0, 0.0, -1.0)
    # 1 face, faceData byte size = 16 (8 WORDs: [3, v0, n0, v1, n0, v2, n0, 0])
    buf += struct.pack("<HH", 1, 16)
    buf += struct.pack("<8H", 3, 0, 0, 1, 0, 2, 0, 0)
    # colorSource = 0 (FROMFACE), quality = 3 (GOURAUD)
    buf += struct.pack("<BB", 0, 3)
    # 3 UVs (6 floats) + 3 vertex colors (3 uint32)
    buf += struct.pack("<6f3I", 0.0, 0.0, 0.5, 1.0, 1.0, 0.0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
    # Material list: 1 material
    tex = b"test.bmp"
    buf += struct.pack("<B", 1)
    buf += struct.pack("<IB", 0xFF33CC66, len(tex)) + tex
    buf += struct.pack("<Bff", 1, 0.1, 16.0)
    # FaceInfo array: 1 face (matIdx=0, props=0)
    buf += struct.pack("<BB", 0, 0)

    # 1 light (LightInfo: WORD type, WORD pad, DWORD color, 5 floats = 28 bytes)
    buf += struct.pack("<H", 1)
    buf += struct.pack("<HHIfffff", 1, 0, 0xFFFFFFFF, 1.0, 0.0, 0.0, 0.5, 0.5)

    # 0 children
    buf += struct.pack("<H", 0)

    with open(path, "wb") as f:
        f.write(buf)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.stderr.write("usage: make_smoke_wdb.py <output.wdb>\n")
        sys.exit(2)
    make_smoke_wdb(sys.argv[1])
