"""Pure-Python top-down PNG map renderer for V-Worlds rooms and live sessions.

Zero third-party dependencies: uses stdlib math, struct, and zlib to draw a
clean dark-blueprint floorplan of the current room showing boundaries, objects,
portals, other avatars, and your own avatar with its facing direction.
"""
from __future__ import annotations

import math
import struct
import zlib
from typing import Dict, List, Optional, Sequence, Tuple

RGB = Tuple[int, int, int]

BG = (14, 18, 34)
GRID = (28, 36, 62)
AXIS = (44, 58, 92)
WALL = (218, 96, 96)
THING = (98, 202, 238)
PORTAL = (224, 128, 255)
AVATAR = (242, 198, 92)
ME = (255, 255, 255)


def _encode_png_rgb(width: int, height: int, rgb: bytes) -> bytes:
    def chunk(tag: bytes, payload: bytes) -> bytes:
        return (
            struct.pack(">I", len(payload))
            + tag
            + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
        )

    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)
        raw.extend(rgb[y * stride:(y + 1) * stride])
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(raw), 6))
        + chunk(b"IEND", b"")
    )


class _Raster:
    def __init__(self, size: int, bg: RGB = BG):
        self.size = size
        self.buf = bytearray(size * size * 3)
        for i in range(0, len(self.buf), 3):
            self.buf[i], self.buf[i + 1], self.buf[i + 2] = bg

    def plot(self, x: int, y: int, col: RGB) -> None:
        if 0 <= x < self.size and 0 <= y < self.size:
            o = (y * self.size + x) * 3
            self.buf[o], self.buf[o + 1], self.buf[o + 2] = col

    def disc(self, cx: float, cy: float, r: float, col: RGB) -> None:
        x0, x1 = max(0, int(cx - r - 1)), min(self.size - 1, int(cx + r + 1))
        y0, y1 = max(0, int(cy - r - 1)), min(self.size - 1, int(cy + r + 1))
        r2 = r * r
        for y in range(y0, y1 + 1):
            dy = y - cy
            for x in range(x0, x1 + 1):
                dx = x - cx
                if dx * dx + dy * dy <= r2:
                    self.plot(x, y, col)

    def diamond(self, cx: float, cy: float, r: float, col: RGB) -> None:
        x0, x1 = max(0, int(cx - r - 1)), min(self.size - 1, int(cx + r + 1))
        y0, y1 = max(0, int(cy - r - 1)), min(self.size - 1, int(cy + r + 1))
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if abs(x - cx) + abs(y - cy) <= r:
                    self.plot(x, y, col)

    def line(self, x0: float, y0: float, x1: float, y1: float, col: RGB, thick: float = 1.0) -> None:
        steps = max(2, int(math.hypot(x1 - x0, y1 - y0) * 1.5))
        r = max(0.5, thick * 0.5)
        for s in range(steps + 1):
            t = s / float(steps)
            px, py = x0 + (x1 - x0) * t, y0 + (y1 - y0) * t
            if r <= 0.8:
                self.plot(int(round(px)), int(round(py)), col)
            else:
                self.disc(px, py, r, col)

    def png(self) -> bytes:
        return _encode_png_rgb(self.size, self.size, bytes(self.buf))


def render_room_map(
    look_data: Dict[str, object],
    boundaries: Optional[Sequence[Sequence[Tuple[float, float]]]] = None,
    size: int = 512,
) -> Tuple[bytes, Dict[str, object]]:
    """Render a top-down PNG map (north = +Z up, east = +X right) from look() output."""
    size = max(128, min(1024, int(size)))
    points: List[Tuple[float, float]] = []

    def add_pos(pos) -> None:
        if pos and len(pos) >= 3:
            points.append((float(pos[0]), float(pos[2])))

    me = look_data.get("me") or {}
    add_pos(me.get("position"))
    for bucket in ("people", "nearby", "portals"):
        for item in look_data.get(bucket) or []:
            add_pos(item.get("position"))
    for poly in boundaries or []:
        for vx, vz in poly:
            points.append((float(vx), float(vz)))

    if not points:
        min_x, max_x, min_z, max_z = -10.0, 10.0, -10.0, 10.0
    else:
        xs = [p[0] for p in points]
        zs = [p[1] for p in points]
        min_x, max_x = min(xs), max(xs)
        min_z, max_z = min(zs), max(zs)
    span = max(max_x - min_x, max_z - min_z, 8.0) * 1.25
    cx_w = 0.5 * (min_x + max_x)
    cz_w = 0.5 * (min_z + max_z)
    pad = size * 0.08
    scale = (size - 2.0 * pad) / span

    def to_px(wx: float, wz: float) -> Tuple[float, float]:
        px = size * 0.5 + (wx - cx_w) * scale
        py = size * 0.5 - (wz - cz_w) * scale
        return px, py

    r = _Raster(size)
    # Coordinate grid (2-unit spacing or scaled power of 2)
    step = 2.0
    while span / step > 14:
        step *= 2.0
    gx0 = math.floor((cx_w - span * 0.6) / step) * step
    gx1 = math.ceil((cx_w + span * 0.6) / step) * step
    gz0 = math.floor((cz_w - span * 0.6) / step) * step
    gz1 = math.ceil((cz_w + span * 0.6) / step) * step
    x = gx0
    while x <= gx1 + 1e-6:
        p0, p1 = to_px(x, gz0), to_px(x, gz1)
        r.line(p0[0], p0[1], p1[0], p1[1], AXIS if abs(x) < 1e-6 else GRID, 1.0)
        x += step
    z = gz0
    while z <= gz1 + 1e-6:
        p0, p1 = to_px(gx0, z), to_px(gx1, z)
        r.line(p0[0], p0[1], p1[0], p1[1], AXIS if abs(z) < 1e-6 else GRID, 1.0)
        z += step

    # Boundaries
    for poly in boundaries or []:
        n = len(poly)
        for i in range(n):
            a = to_px(poly[i][0], poly[i][1])
            b = to_px(poly[(i + 1) % n][0], poly[(i + 1) % n][1])
            r.line(a[0], a[1], b[0], b[1], WALL, 2.6)

    markers = []
    # Things
    for item in look_data.get("nearby") or []:
        pos = item.get("position")
        if pos and len(pos) >= 3:
            px, py = to_px(pos[0], pos[2])
            r.disc(px, py, 5.5, THING)
            markers.append({"name": item.get("name"), "kind": "thing", "px": [round(px, 1), round(py, 1)]})

    # Portals
    for item in look_data.get("portals") or []:
        pos = item.get("position")
        if pos and len(pos) >= 3:
            px, py = to_px(pos[0], pos[2])
            r.diamond(px, py, 8.0, PORTAL)
            markers.append({"name": item.get("name"), "kind": "portal", "px": [round(px, 1), round(py, 1)]})

    # Other avatars
    for item in look_data.get("people") or []:
        pos = item.get("position")
        if pos and len(pos) >= 3:
            px, py = to_px(pos[0], pos[2])
            r.disc(px, py, 7.0, AVATAR)
            markers.append({"name": item.get("name"), "kind": "avatar", "px": [round(px, 1), round(py, 1)]})

    # Own avatar + facing vector
    my_pos = me.get("position")
    if my_pos and len(my_pos) >= 3:
        px, py = to_px(my_pos[0], my_pos[2])
        r.disc(px, py, 8.0, ME)
        direction = me.get("direction") or [0.0, 0.0, 1.0]
        dx, dz = float(direction[0]), float(direction[2])
        mag = math.hypot(dx, dz) or 1.0
        r.line(px, py, px + (dx / mag) * 18.0, py - (dz / mag) * 18.0, ME, 2.5)
        markers.append({"name": me.get("name") or "me", "kind": "me", "px": [round(px, 1), round(py, 1)]})

    meta = {
        "size": size,
        "center": [round(cx_w, 2), round(cz_w, 2)],
        "span": round(span, 2),
        "legend": {
            "white_arrow": "you",
            "gold_circle": "other_avatar",
            "cyan_circle": "thing",
            "magenta_diamond": "portal",
            "red_line": "boundary",
        },
        "markers": markers,
    }
    return r.png(), meta
