"""Native V-Worlds sprite avatar generator (.spr + 27-frame GIF89a + 24x24 thumbnail).

Produces 100% original, zero-dependency V-Worlds sprite avatars following the
exact `SPRITE 00.00.00.0001` format used by `spritemn/spritemo.cpp` and
`content/Avatar Graphics/default.spr`:
  - `<name>.gif`: 27-frame 128x128 palette GIF89a with transparent chroma key
  - `t<name>.gif`: 1-frame 24x24 palette GIF89a portrait thumbnail
  - `<name>.spr`: sprite timing & 360-degree viewing-angle definition file
  - optional `<name>_sheet.png`: 9x3 contact sheet for quick visual inspection
"""
from __future__ import annotations

import math
import os
import struct
import zlib
from typing import Dict, List, Optional, Sequence, Tuple

RGB = Tuple[int, int, int]

# V-Worlds default.spr timing and 360-degree viewing-angle table (frames 0..23)
SPRITE_TIMING_AND_ANGLES = """\
15000 0
16000 1 50
31000 0
32000 2 50
0 0
500 6
1000 7
1500 6
2000 7
0 0
4000 10
0 0
500 11
4500 12
0 0
4000 13
0 0
500 16
4500 17
0 0
500 16
4500 17
0 0
500 19
1000 20
1500 21
2000 22
2500 23
0 0
250 8
500 9
750 8
1000 9
1250 8
1500 9
0 0
4000 14
0 0
4000 15
0 0
4000 18
0 0
5000 3
0 12
4000 24
0 0
4000 25
0 0

300 60 0 1
60 120 5
120 150 7
150 210 3
210 240 6
240 300 4

270 90 1 1

270 90 2 1

270 90 8

270 90 9

270 90 10

270 90 11

270 90 12

270 90 13

270 90 14

270 90 15

270 90 16

270 90 17

270 90 18

270 90 19

270 90 20

270 90 21

270 90 22

270 90 23

270 90 4

270 90 6

270 90 3

270 90 7

270 90 5

270 90 9

270 90 10
"""


def _parse_hex(val: Optional[str], default: RGB) -> RGB:
    if not val:
        return default
    s = str(val).strip().lstrip("#")
    if len(s) != 6:
        return default
    try:
        return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16))
    except ValueError:
        return default


def _blend(a: RGB, b: RGB, t: float) -> RGB:
    return (
        int(a[0] + (b[0] - a[0]) * t + 0.5),
        int(a[1] + (b[1] - a[1]) * t + 0.5),
        int(a[2] + (b[2] - a[2]) * t + 0.5),
    )


class _SpriteCanvas:
    """Hard-edge indexed 2D pixel canvas (index 0 = transparent chroma key)."""

    def __init__(self, width: int, height: int):
        self.w = width
        self.h = height
        self.pixels = bytearray(width * height)

    def put(self, x: int, y: int, idx: int) -> None:
        if 0 <= x < self.w and 0 <= y < self.h:
            self.pixels[y * self.w + x] = idx

    def oval(self, cx: float, cy: float, rx: float, ry: float, fill: int, edge: int = 0) -> None:
        x0 = max(0, int(math.floor(cx - rx - 1)))
        x1 = min(self.w - 1, int(math.ceil(cx + rx + 1)))
        y0 = max(0, int(math.floor(cy - ry - 1)))
        y1 = min(self.h - 1, int(math.ceil(cy + ry + 1)))
        inv_rx = 1.0 / max(rx, 0.5)
        inv_ry = 1.0 / max(ry, 0.5)
        edge_lo = ((max(0.0, rx - 1.5)) * inv_rx) ** 2
        for y in range(y0, y1 + 1):
            dy = (y - cy) * inv_ry
            for x in range(x0, x1 + 1):
                dx = (x - cx) * inv_rx
                d2 = dx * dx + dy * dy
                if d2 <= 1.0:
                    self.put(x, y, edge if (edge and d2 >= edge_lo) else fill)

    def poly(self, pts: Sequence[Tuple[float, float]], fill: int) -> None:
        ys = [p[1] for p in pts]
        y0 = max(0, int(math.floor(min(ys))))
        y1 = min(self.h - 1, int(math.ceil(max(ys))))
        n = len(pts)
        for y in range(y0, y1 + 1):
            py = y + 0.5
            xs: List[float] = []
            for i in range(n):
                x1, y1p = pts[i]
                x2, y2p = pts[(i + 1) % n]
                if (y1p <= py < y2p) or (y2p <= py < y1p):
                    xs.append(x1 + (py - y1p) * (x2 - x1) / (y2p - y1p))
            xs.sort()
            for j in range(0, len(xs) - 1, 2):
                a = max(0, int(math.ceil(xs[j])))
                b = min(self.w - 1, int(math.floor(xs[j + 1])))
                for x in range(a, b + 1):
                    self.put(x, y, fill)

    def stroke(self, x0: float, y0: float, x1: float, y1: float, idx: int, width: float = 2.0) -> None:
        steps = max(2, int(math.hypot(x1 - x0, y1 - y0) * 2.0))
        rad = max(0.5, width * 0.5)
        for s in range(steps + 1):
            t = s / float(steps)
            cx, cy = x0 + (x1 - x0) * t, y0 + (y1 - y0) * t
            if rad <= 0.9:
                self.put(int(round(cx)), int(round(cy)), idx)
            else:
                self.oval(cx, cy, rad, rad, idx)

    def glint(self, cx: float, cy: float, r: float, idx: int) -> None:
        self.stroke(cx - r, cy, cx + r, cy, idx, 1.5)
        self.stroke(cx, cy - r, cx, cy + r, idx, 1.5)
        d = r * 0.55
        self.stroke(cx - d, cy - d, cx + d, cy + d, idx, 1.1)
        self.stroke(cx - d, cy + d, cx + d, cy - d, idx, 1.1)


# -- Pure-Python LZW GIF89a encoder ------------------------------------------

def _lzw_encode(indices: bytes, min_code_size: int = 8) -> bytes:
    clear_code = 1 << min_code_size
    eoi_code = clear_code + 1
    code_size = min_code_size + 1
    next_code = eoi_code + 1
    table: Dict[bytes, int] = {bytes([i]): i for i in range(clear_code)}

    out_bits = 0
    bit_count = 0
    raw = bytearray()

    def emit(code: int) -> None:
        nonlocal out_bits, bit_count
        out_bits |= (code << bit_count)
        bit_count += code_size
        while bit_count >= 8:
            raw.append(out_bits & 0xFF)
            out_bits >>= 8
            bit_count -= 8

    emit(clear_code)
    if indices:
        w = bytes([indices[0]])
        for b in indices[1:]:
            wk = w + bytes([b])
            if wk in table:
                w = wk
            else:
                emit(table[w])
                if next_code < 4096:
                    table[wk] = next_code
                    next_code += 1
                    if next_code > (1 << code_size) and code_size < 12:
                        code_size += 1
                else:
                    emit(clear_code)
                    table = {bytes([i]): i for i in range(clear_code)}
                    code_size = min_code_size + 1
                    next_code = eoi_code + 1
                w = bytes([b])
        emit(table[w])
    emit(eoi_code)
    if bit_count > 0:
        raw.append(out_bits & 0xFF)

    subblocks = bytearray([min_code_size])
    pos = 0
    n = len(raw)
    while pos < n:
        chunk = raw[pos:pos + 255]
        subblocks.append(len(chunk))
        subblocks.extend(chunk)
        pos += len(chunk)
    subblocks.append(0)
    return bytes(subblocks)


def encode_gif89a(
    width: int,
    height: int,
    palette: Sequence[RGB],
    frames: Sequence[bytes],
    transparent_index: Optional[int] = 0,
    delay_cs: int = 10,
) -> bytes:
    """Encode one or more indexed frames as a standard GIF89a byte stream."""
    pal = list(palette[:256])
    while len(pal) < 256:
        pal.append((0, 0, 0))
    buf = bytearray(b"GIF89a")
    # Global color table flag (0x80) | 7-bit color res (0x70) | size=256 (0x07) -> 0xF7
    buf.extend(struct.pack("<HHBBB", width, height, 0xF7, 0, 0))
    for r, g, b in pal:
        buf.extend((r, g, b))
    for frame in frames:
        if transparent_index is not None:
            # Disposal=2 (restore bg, 0x08) | transparent flag (0x01) -> 0x09
            buf.extend(struct.pack("<BBBBHBB", 0x21, 0xF9, 4, 0x09, delay_cs, transparent_index, 0))
        elif len(frames) > 1:
            buf.extend(struct.pack("<BBBBHBB", 0x21, 0xF9, 4, 0x08, delay_cs, 0, 0))
        buf.extend(struct.pack("<BHHHHB", 0x2C, 0, 0, width, height, 0))
        buf.extend(_lzw_encode(frame, 8))
    buf.append(0x3B)
    return bytes(buf)


def _encode_png_rgb(width: int, height: int, rgb_bytes: bytes) -> bytes:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)
        raw.extend(rgb_bytes[y * stride:(y + 1) * stride])
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(raw), 6))
        + chunk(b"IEND", b"")
    )


def _build_palette(colors: Optional[Dict[str, str]]) -> List[RGB]:
    cols = colors or {}
    cloak = _parse_hex(cols.get("cloak"), (46, 38, 108))
    tunic = _parse_hex(cols.get("tunic"), (78, 64, 148))
    trim = _parse_hex(cols.get("trim"), (228, 188, 92))
    hair = _parse_hex(cols.get("hair"), (28, 24, 54))
    skin = _parse_hex(cols.get("skin"), (236, 206, 184))
    glow = _parse_hex(cols.get("glow"), (126, 226, 255))
    eyes = _parse_hex(cols.get("eyes"), (74, 194, 244))
    return [
        (0, 255, 0),                           # 0: transparent green key
        (20, 18, 36),                          # 1: dark outline
        cloak,                                 # 2: cloak main
        _blend(cloak, (16, 14, 42), 0.55),     # 3: cloak shadow
        _blend(cloak, (118, 104, 194), 0.45),  # 4: cloak highlight
        tunic,                                 # 5: inner tunic
        trim,                                  # 6: gold trim
        _blend(trim, (255, 244, 198), 0.48),   # 7: gold gleam
        hair,                                  # 8: hair
        _blend(hair, (110, 96, 176), 0.40),    # 9: hair sheen
        skin,                                  # 10: skin
        _blend(skin, (176, 134, 114), 0.35),   # 11: skin shadow
        glow,                                  # 12: cyan lantern glow
        eyes,                                  # 13: eyes
        (255, 255, 248),                       # 14: white sparkle
        (255, 114, 78),                        # 15: ember / angry
        (244, 152, 226),                       # 16: starlight rose
        (24, 22, 44),                          # 17: ground shadow
    ]


def _render_avatar_frame(frame_idx: int) -> bytes:
    """Render one 128x128 indexed V-Worlds avatar frame (indices 0..26)."""
    c = _SpriteCanvas(128, 128)
    # Viewing-angle frames (pose 0): 0=front, 3=back, 4=left, 5=right, 6=back-left, 7=back-right
    is_back = frame_idx in (3, 6, 7)
    side_shift = 0.0
    if frame_idx in (4, 6):
        side_shift = -7.0
    elif frame_idx in (5, 7):
        side_shift = 7.0

    bob = 0.0
    if frame_idx in (1, 10, 11, 12, 13, 14):
        bob = -1.5 if frame_idx % 2 else -0.5
    elif frame_idx in (15, 16, 17):
        bob = 2.5
    elif frame_idx >= 19:
        bob = -3.0 - 2.0 * math.sin((frame_idx - 19) * 1.1)

    cx = 64.0 + side_shift * 0.25
    head_y = 33.0 + bob
    sh_y = 54.0 + bob
    hem_y = 114.0 + min(2.0, bob * 0.5)

    # Ground shadow
    c.oval(64, 119, 24, 5, 17)
    # Hood mantle behind head
    c.oval(cx, head_y + 4, 22, 22, 3, edge=1)
    c.oval(cx, head_y + 2, 19, 19, 2)

    # Flowing twilight cloak
    flare = 27.0 if side_shift == 0 else 23.0
    if frame_idx >= 19:
        flare = 31.0
    c.poly([(cx - 18, sh_y - 2), (cx + 18, sh_y - 2), (cx + flare + 2, hem_y + 1), (cx - flare - 2, hem_y + 1)], 1)
    c.poly([(cx - 16, sh_y), (cx + 16, sh_y), (cx + flare, hem_y), (cx - flare, hem_y)], 3)
    c.poly([(cx - 14, sh_y), (cx + 14, sh_y), (cx + flare - 5, hem_y - 1), (cx - flare + 5, hem_y - 1)], 2)
    c.poly([(cx - flare + 2, hem_y - 5), (cx + flare - 2, hem_y - 5), (cx + flare, hem_y), (cx - flare, hem_y)], 6)

    if is_back:
        # Crescent moon & stars embroidered on back of cloak
        mcx = cx + side_shift * 0.45
        c.oval(mcx, sh_y + 26, 11, 11, 6)
        c.oval(mcx + 4, sh_y + 24, 9, 9, 2)
        for sx, sy in ((mcx - 11, sh_y + 14), (mcx + 12, sh_y + 16), (mcx - 7, sh_y + 42), (mcx + 9, sh_y + 40)):
            c.glint(sx, sy, 3.0, 7)
        c.oval(cx, head_y + 6, 16, 17, 8, edge=1)
        c.stroke(cx - 6, head_y + 3, cx - 4, head_y + 18, 9, 2.0)
        c.stroke(cx + 6, head_y + 3, cx + 4, head_y + 18, 9, 2.0)
        return bytes(c.pixels)

    # Inner tunic, lapels, collar clasp, and star emblem
    tx = cx + side_shift * 0.4
    c.poly([(tx - 10, sh_y + 2), (tx + 10, sh_y + 2), (tx + 12, hem_y - 5), (tx - 12, hem_y - 5)], 5)
    c.stroke(tx - 12, sh_y + 2, tx - 17, hem_y - 6, 4, 2.8)
    c.stroke(tx + 12, sh_y + 2, tx + 17, hem_y - 6, 4, 2.8)
    c.stroke(tx - 13, sh_y + 1, tx + 13, sh_y + 1, 6, 3.4)
    c.oval(tx, sh_y + 4, 4.5, 4.5, 7, edge=1)
    c.glint(tx, sh_y + 24, 5.8, 7)
    c.oval(cx - 8, hem_y + 2, 6, 3.5, 1)
    c.oval(cx + 8, hem_y + 2, 6, 3.5, 1)

    # Arm positions per gesture / angle frame
    l_sh = (cx - 16, sh_y + 6)
    r_sh = (cx + 16, sh_y + 6)
    l_hand = (cx - 25, sh_y + 30)
    r_hand = (cx + 25, sh_y + 30)
    if frame_idx in (11, 13):     # Wave A
        r_hand = (cx + 38, sh_y - 18)
    elif frame_idx in (12, 14):   # Wave B
        r_hand = (cx + 26, sh_y - 23)
    elif frame_idx == 10:         # Happy / Cheer
        l_hand = (cx - 34, sh_y - 12)
        r_hand = (cx + 34, sh_y - 12)
    elif frame_idx in (15, 16):   # Shrug / Bow
        l_hand = (cx - 35, sh_y + 5)
        r_hand = (cx + 35, sh_y + 5)
    elif frame_idx == 17:         # Sad
        l_hand = (cx - 18, sh_y + 35)
        r_hand = (cx + 18, sh_y + 35)
    elif frame_idx == 18:         # Angry
        l_hand = (cx - 31, sh_y + 17)
        r_hand = (cx + 31, sh_y + 17)
    elif frame_idx >= 19:         # Starlight spin / dance
        ang = (frame_idx - 19) * 0.9
        l_hand = (cx - 34, sh_y + 2 + 10 * math.sin(ang))
        r_hand = (cx + 34, sh_y + 2 - 10 * math.sin(ang))

    # Draw sleeves, hands, and glowing astrolabe lantern
    c.stroke(l_sh[0], l_sh[1], l_hand[0], l_hand[1], 1, 10.5)
    c.stroke(l_sh[0], l_sh[1], l_hand[0], l_hand[1], 2, 7.6)
    c.stroke(r_sh[0], r_sh[1], r_hand[0], r_hand[1], 1, 10.5)
    c.stroke(r_sh[0], r_sh[1], r_hand[0], r_hand[1], 2, 7.6)
    c.oval(l_hand[0], l_hand[1], 4.4, 4.4, 10, edge=1)
    c.oval(r_hand[0], r_hand[1], 4.4, 4.4, 10, edge=1)

    if frame_idx not in (10, 15, 16, 18):
        lx, ly = l_hand[0] - 2, l_hand[1] + 10
        c.stroke(l_hand[0], l_hand[1], lx, ly - 5, 6, 1.8)
        c.oval(lx, ly + 2, 7.2, 8.2, 6, edge=1)
        c.oval(lx, ly + 2, 4.8, 5.6, 12)
        c.oval(lx - 1, ly + 1, 2.0, 2.3, 14)

    # Head, bangs (clear of eyes), starlight circlet
    fx = cx + side_shift * 0.55
    c.oval(cx, head_y + 2, 14.5, 15.5, 10, edge=1)
    c.oval(cx, head_y - 9.5, 15.6, 7.4, 8, edge=1)
    c.poly([(cx - 15.5, head_y - 7), (cx - 11.5, head_y + 13), (cx - 17, head_y + 9)], 8)
    c.poly([(cx + 15.5, head_y - 7), (cx + 11.5, head_y + 13), (cx + 17, head_y + 9)], 8)
    c.stroke(cx - 8, head_y - 12, cx + 6, head_y - 13, 9, 2.0)
    c.stroke(cx - 12, head_y - 8, cx + 12, head_y - 8, 6, 1.8)
    c.glint(fx, head_y - 10, 3.0, 7)

    # Facial expressions
    ey = head_y + 2.0
    my = head_y + 10.0
    if frame_idx == 1:  # Idle blink
        c.stroke(fx - 7, ey, fx - 3, ey, 1, 1.8)
        c.stroke(fx + 3, ey, fx + 7, ey, 1, 1.8)
        c.stroke(fx - 3, my, fx + 3, my, 1, 1.5)
    elif frame_idx == 10:  # Happy
        c.stroke(fx - 8, ey + 1, fx - 5, ey - 2, 1, 1.8)
        c.stroke(fx - 5, ey - 2, fx - 2, ey + 1, 1, 1.8)
        c.stroke(fx + 2, ey + 1, fx + 5, ey - 2, 1, 1.8)
        c.stroke(fx + 5, ey - 2, fx + 8, ey + 1, 1, 1.8)
        c.stroke(fx - 5, my - 1, fx, my + 2, 1, 1.8)
        c.stroke(fx, my + 2, fx + 5, my - 1, 1, 1.8)
    elif frame_idx == 17:  # Sad
        c.oval(fx - 5, ey + 1, 2.4, 2.4, 13, edge=1)
        c.oval(fx + 5, ey + 1, 2.4, 2.4, 13, edge=1)
        c.stroke(fx - 4, my + 2, fx, my, 1, 1.6)
        c.stroke(fx, my, fx + 4, my + 2, 1, 1.6)
    elif frame_idx == 18:  # Angry
        c.oval(fx - 5, ey, 2.6, 2.4, 15, edge=1)
        c.oval(fx + 5, ey, 2.6, 2.4, 15, edge=1)
        c.stroke(fx - 8, ey - 4, fx - 2, ey - 1, 1, 2.0)
        c.stroke(fx + 2, ey - 1, fx + 8, ey - 4, 1, 2.0)
        c.stroke(fx - 4, my + 1, fx + 4, my + 1, 1, 1.8)
    else:
        c.oval(fx - 5, ey, 2.8, 3.0, 13, edge=1)
        c.oval(fx + 5, ey, 2.8, 3.0, 13, edge=1)
        c.put(int(fx - 6), int(ey - 1), 14)
        c.put(int(fx + 4), int(ey - 1), 14)
        c.stroke(fx - 4, my - 0.5, fx, my + 1.5, 1, 1.6)
        c.stroke(fx, my + 1.5, fx + 4, my - 0.5, 1, 1.6)

    # Gesture particles
    if frame_idx == 10:
        c.glint(cx - 32, head_y - 10, 5.2, 7)
        c.glint(cx + 32, head_y - 10, 5.2, 12)
    elif frame_idx in (11, 12, 13, 14):
        c.glint(r_hand[0] + (7 if frame_idx % 2 else -7), r_hand[1] - 6, 4.5, 12)
    elif frame_idx == 18:
        c.glint(cx + 22, head_y - 12, 5.0, 15)
    elif frame_idx >= 19:
        step = frame_idx - 19
        for k in range(3):
            a = step * 0.8 + k * (2.0 * math.pi / 3.0)
            ox = cx + 33.0 * math.cos(a)
            oy = head_y - 2.0 + 18.0 * math.sin(a)
            c.oval(ox, oy, 4.6, 4.6, (12, 7, 16)[k], edge=1)
            c.glint(ox, oy, 2.6, 14)

    return bytes(c.pixels)


def _render_thumbnail(front_frame: bytes) -> bytes:
    """Downsample head/shoulders of frame 0 into a crisp 24x24 portrait thumbnail."""
    out = bytearray(24 * 24)
    # Crop [32..96) x [6..70) (64x64 head & shoulders) -> 24x24 nearest-neighbor
    for y in range(24):
        sy = 6 + int(y * 64 / 24)
        for x in range(24):
            sx = 32 + int(x * 64 / 24)
            out[y * 24 + x] = front_frame[sy * 128 + sx]
    return bytes(out)


def generate_sprite_avatar(
    out_dir: str,
    name: str = "vespera",
    colors: Optional[Dict[str, str]] = None,
    save_sheet: Optional[str] = None,
) -> Dict[str, object]:
    """Generate `<name>.spr`, `<name>.gif` (27 frames, 128x128), and `t<name>.gif` (24x24)."""
    stem = "".join(ch for ch in str(name).lower() if ch.isalnum() or ch in ("_", "-")) or "vespera"
    os.makedirs(out_dir, exist_ok=True)
    palette = _build_palette(colors)
    frames = [_render_avatar_frame(i) for i in range(27)]
    thumb = _render_thumbnail(frames[0])

    gif_name = f"{stem}.gif"
    thumb_name = f"t{stem}.gif"
    spr_name = f"{stem}.spr"

    gif_path = os.path.abspath(os.path.join(out_dir, gif_name))
    thumb_path = os.path.abspath(os.path.join(out_dir, thumb_name))
    spr_path = os.path.abspath(os.path.join(out_dir, spr_name))

    with open(gif_path, "wb") as fh:
        fh.write(encode_gif89a(128, 128, palette, frames, transparent_index=0, delay_cs=0))
    with open(thumb_path, "wb") as fh:
        fh.write(encode_gif89a(24, 24, palette, [thumb], transparent_index=None, delay_cs=0))
    with open(spr_path, "w", encoding="ascii", newline="\r\n") as fh:
        fh.write(f"SPRITE 00.00.00.0001\n{gif_name}|{thumb_name}\n{SPRITE_TIMING_AND_ANGLES.rstrip()}")

    sheet_path = None
    if save_sheet:
        cols_n, rows_n = 9, 3
        sw, sh = cols_n * 128, rows_n * 128
        rgb = bytearray(sw * sh * 3)
        for fi, fr in enumerate(frames):
            gx, gy = (fi % cols_n) * 128, (fi // cols_n) * 128
            for y in range(128):
                dst_row = ((gy + y) * sw + gx) * 3
                src_row = y * 128
                for x in range(128):
                    r, g, b = palette[fr[src_row + x]]
                    off = dst_row + x * 3
                    rgb[off] = r
                    rgb[off + 1] = g
                    rgb[off + 2] = b
        parent = os.path.dirname(os.path.abspath(save_sheet))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(save_sheet, "wb") as fh:
            fh.write(_encode_png_rgb(sw, sh, bytes(rgb)))
        sheet_path = os.path.abspath(save_sheet)

    return {
        "name": stem,
        "spr": spr_path,
        "gif": gif_path,
        "thumbnail": thumb_path,
        "frames": len(frames),
        "sheet": sheet_path,
    }
