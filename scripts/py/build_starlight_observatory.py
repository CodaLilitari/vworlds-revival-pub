#!/usr/bin/env python3
"""Build an original V-Worlds multi-room world (StarlightObservatory) and 27-frame
sprite avatar (vespera.spr / vespera.gif / tvespera.gif) strictly through
V-Worlds' MCP server (`vworlds_agent`).

Generates:
  - Procedural 24-bit BMP textures & DX6 text (.x) 3D models under
    <content-root>/SDK/Library/Models/_StarlightObservatory/
  - Native 27-frame V-Worlds sprite avatar (vespera.spr, vespera.gif, tvespera.gif)
    under <content-root>/Avatar Graphics/ (and Client/Shared/ when present)
  - Two linked V-Worlds Rooms:
      1. StarlightRotunda  (inlaid marble floor, ashlar stone walls, vaulted night-sky
         dome, 8 octagonal colonnade columns, 4 corner brass star-spires, central
         stepped pedestal, celestial core, 3 tilted brass armillary rings, stained-rose
         windows, aurora friezes, and the NorthPortal leading to StarlightTerrace)
      2. StarlightTerrace  (moonlit slate terrace under the star dome with celestial
         beacon, twin observation spires, and SouthPortal returning to StarlightRotunda)
  - Collision BoundaryLists on both rooms and bidirectional portal links.
  - Top-down floorplan PNG maps + 27-frame avatar contact sheet preview.

Usage:
    # Headless dry-run anywhere (Linux/macOS/Windows):
    python scripts/py/build_starlight_observatory.py --fake --out ./starlight_vw_demo

    # Live Windows x64 or Win32 registered V-Worlds build (run from bin/ or pass --vworlds-root):
    python scripts/py/build_starlight_observatory.py --vworlds-root C:/path/to/x64-sdl3 --save
"""
from __future__ import annotations

import argparse
import base64
import math
import os
import shutil
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
AGENT_DIR = REPO_ROOT / "tools" / "agent"
if str(AGENT_DIR) not in sys.path:
    sys.path.insert(0, str(AGENT_DIR))

from vworlds_agent.server import Server          # noqa: E402
from vworlds_agent.tools import Manager, make_tools  # noqa: E402


def _call(srv: Server, _tool: str, **arguments) -> dict:
    resp = srv.handle({
        "jsonrpc": "2.0",
        "id": 1,
        "method": "tools/call",
        "params": {"name": _tool, "arguments": arguments},
    })
    res = resp["result"]
    if res.get("isError"):
        raise RuntimeError(f"MCP tool {_tool} failed: {res['content'][0]['text']}")
    return res


def observatory_spec(avatar_sheet_path: str | None = None) -> dict:
    """Return the declarative StarlightObservatory spec for vworlds_build_world."""
    textures = {
        "marble": {"pattern": "observatory_marble", "file": "so_marble.bmp", "width": 128, "height": 128, "seed": 101},
        "stone": {"pattern": "ashlar_stone", "file": "so_stone.bmp", "width": 128, "height": 128, "seed": 202},
        "sky": {"pattern": "night_sky", "file": "so_sky.bmp", "width": 256, "height": 256, "seed": 303},
        "brass": {"pattern": "burnished_brass", "file": "so_brass.bmp", "width": 128, "height": 128, "seed": 404},
        "orb": {"pattern": "celestial_orb", "file": "so_orb.bmp", "width": 128, "height": 128, "seed": 505},
        "portal": {"pattern": "vortex_portal", "file": "so_portal.bmp", "width": 128, "height": 128, "seed": 606},
        "rose": {"pattern": "stained_rose", "file": "so_rose.bmp", "width": 128, "height": 128, "seed": 707},
        "aurora": {"pattern": "aurora_band", "file": "so_aurora.bmp", "width": 128, "height": 64, "seed": 808},
        "slate": {"pattern": "terrace_slate", "file": "so_slate.bmp", "width": 128, "height": 128, "seed": 909},
    }

    meshes = {
        "rotunda_floor": {"kind": "floor", "file": "so_floor.x", "width": 18.0, "depth": 18.0, "tile": 2.25, "texture": "marble"},
        "rotunda_walls": {"kind": "walls", "file": "so_walls.x", "width": 18.0, "height": 4.4, "depth": 18.0, "tile": 2.2, "texture": "stone"},
        "sky_dome": {"kind": "dome", "file": "so_dome.x", "radius": 13.5, "height": 7.5, "rings": 6, "sides": 16, "inward": True, "tile": 2.0, "texture": "sky"},
        "pedestal": {"kind": "pedestal", "file": "so_pedestal.x", "tiers": [[1.7, 0.45], [0.95, 0.75]], "sides": 8, "texture": "marble", "cap_texture": "brass"},
        "core": {"kind": "sphere", "file": "so_core.x", "radius": 0.55, "rings": 8, "sides": 16, "texture": "orb"},
        "ring_inner": {"kind": "ring", "file": "so_ring1.x", "major_radius": 1.05, "minor_radius": 0.08, "segments": 18, "tube_segments": 6, "tilt_deg": 24.0, "texture": "brass"},
        "ring_mid": {"kind": "ring", "file": "so_ring2.x", "major_radius": 1.48, "minor_radius": 0.09, "segments": 20, "tube_segments": 6, "tilt_deg": -36.0, "texture": "brass"},
        "ring_outer": {"kind": "ring", "file": "so_ring3.x", "major_radius": 1.90, "minor_radius": 0.10, "segments": 22, "tube_segments": 6, "tilt_deg": 66.0, "texture": "brass"},
        "pillar": {"kind": "column", "file": "so_pillar.x", "radius": 0.38, "height": 4.2, "sides": 10, "tile": 1.4, "texture": "stone", "cap_texture": "brass"},
        "archway": {"kind": "arch", "file": "so_arch.x", "width": 4.2, "height": 4.2, "depth": 0.75, "thickness": 0.55, "segments": 8, "texture": "stone"},
        "spire_base": {"kind": "box", "file": "so_spirebase.x", "width": 1.1, "height": 0.9, "depth": 1.1, "texture": "stone", "top_texture": "brass"},
        "star_spire": {"kind": "spire", "file": "so_spire.x", "radius": 0.45, "height": 1.45, "sides": 4, "texture": "brass"},
        "rose_window": {"kind": "panel", "file": "so_rosewin.x", "width": 3.0, "height": 3.4, "two_sided": True, "texture": "rose"},
        "aurora_frieze": {"kind": "panel", "file": "so_aurora.x", "width": 14.0, "height": 1.0, "two_sided": True, "texture": "aurora"},
        "portal_gate": {"kind": "panel", "file": "so_portal.x", "width": 2.3, "height": 3.1, "two_sided": True, "texture": "portal"},
        "terrace_floor": {"kind": "floor", "file": "so_terrace.x", "width": 14.0, "depth": 14.0, "tile": 2.0, "texture": "slate"},
        "parapet": {"kind": "walls", "file": "so_parapet.x", "width": 14.0, "height": 1.15, "depth": 14.0, "tile": 2.0, "texture": "stone"},
    }

    # Offset the rotunda +4.5m along +Z so renderhost's default spawn at (0, 1, 0)
    # facing +Z stands in the grand nave looking straight across the marble floor
    # at Vespera, the central astrolabe, and the North archway portal.
    cz0 = 4.8
    rotunda_things = [
        {"name": "RotundaFloor", "geometry": "rotunda_floor", "position": [0.0, 0.0, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Inlaid midnight-marble observatory floor."},
        {"name": "RotundaWalls", "geometry": "rotunda_walls", "position": [0.0, 0.0, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Ashlar stone rotunda chamber walls."},
        {"name": "StarlightDome", "geometry": "sky_dome", "position": [0.0, 4.2, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Vaulted celestial starfield dome overhead."},
        {"name": "AstrolabePedestal", "geometry": "pedestal", "position": [0.0, 0.0, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Stepped octagonal pedestal supporting the brass armillary."},
        {"name": "CelestialCore", "geometry": "core", "position": [0.0, 2.95, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Luminous celestial star-sphere floating above the pedestal."},
        {"name": "ArmillaryInner", "geometry": "ring_inner", "position": [0.0, 2.95, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Inner brass armillary ring."},
        {"name": "ArmillaryMid", "geometry": "ring_mid", "position": [0.0, 2.95, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Middle brass armillary ring."},
        {"name": "ArmillaryOuter", "geometry": "ring_outer", "position": [0.0, 2.95, cz0], "direction": [0.0, 0.0, 1.0],
         "description": "Outer brass armillary ring."},
        {"name": "NorthArch", "geometry": "archway", "position": [0.0, 0.0, cz0 + 7.6], "direction": [0.0, 0.0, -1.0]},
        {"name": "SouthArch", "geometry": "archway", "position": [0.0, 0.0, cz0 - 7.6], "direction": [0.0, 0.0, 1.0]},
        {"name": "EastArch", "geometry": "archway", "position": [7.6, 0.0, cz0], "direction": [-1.0, 0.0, 0.0]},
        {"name": "WestArch", "geometry": "archway", "position": [-7.6, 0.0, cz0], "direction": [1.0, 0.0, 0.0]},
        {"name": "EastRoseWindow", "geometry": "rose_window", "position": [8.75, 0.4, cz0], "direction": [-1.0, 0.0, 0.0],
         "description": "Stained-glass rose window facing east."},
        {"name": "WestRoseWindow", "geometry": "rose_window", "position": [-8.75, 0.4, cz0], "direction": [1.0, 0.0, 0.0],
         "description": "Stained-glass rose window facing west."},
        {"name": "AuroraNorth", "geometry": "aurora_frieze", "position": [0.0, 3.3, cz0 + 8.85], "direction": [0.0, 0.0, -1.0]},
        {"name": "AuroraSouth", "geometry": "aurora_frieze", "position": [0.0, 3.3, cz0 - 8.85], "direction": [0.0, 0.0, 1.0]},
        {"name": "AuroraEast", "geometry": "aurora_frieze", "position": [8.85, 3.3, cz0], "direction": [-1.0, 0.0, 0.0]},
        {"name": "AuroraWest", "geometry": "aurora_frieze", "position": [-8.85, 3.3, cz0], "direction": [1.0, 0.0, 0.0]},
    ]

    for i in range(8):
        ang = math.radians(i * 45.0 + 22.5)
        cx, cz = round(6.2 * math.sin(ang), 3), round(cz0 + 6.2 * math.cos(ang), 3)
        rotunda_things.append({
            "name": f"Pillar{i + 1:02d}",
            "geometry": "pillar",
            "position": [cx, 0.0, cz],
            "direction": [0.0, 0.0, 1.0],
            "description": "Octagonal stone colonnade pillar with brass capital.",
        })

    for idx, (px, pz) in enumerate(((-6.8, cz0 + 6.8), (6.8, cz0 + 6.8), (-6.8, cz0 - 6.8), (6.8, cz0 - 6.8)), start=1):
        rotunda_things.append({
            "name": f"SpireBase{idx:02d}",
            "geometry": "spire_base",
            "position": [px, 0.0, pz],
            "direction": [0.0, 0.0, 1.0],
        })
        rotunda_things.append({
            "name": f"StarSpire{idx:02d}",
            "geometry": "star_spire",
            "position": [px, 0.9, pz],
            "direction": [0.0, 0.0, 1.0],
            "description": "Burnished brass star spire.",
        })

    terrace_things = [
        {"name": "TerraceFloor", "geometry": "terrace_floor", "position": [0.0, 0.0, 0.0], "direction": [0.0, 0.0, 1.0],
         "description": "Open-air moonlit slate terrace."},
        {"name": "TerraceParapet", "geometry": "parapet", "position": [0.0, 0.0, 0.0], "direction": [0.0, 0.0, 1.0],
         "description": "Low stone balustrade overlooking the night sky."},
        {"name": "TerraceSky", "geometry": "sky_dome", "position": [0.0, 1.0, 0.0], "direction": [0.0, 0.0, 1.0]},
        {"name": "BeaconPedestal", "geometry": "pedestal", "position": [0.0, 0.0, 2.5], "direction": [0.0, 0.0, 1.0]},
        {"name": "BeaconOrb", "geometry": "core", "position": [0.0, 2.2, 2.5], "direction": [0.0, 0.0, 1.0],
         "description": "Starlight Terrace astrolabe beacon."},
        {"name": "TerraceSpireW", "geometry": "star_spire", "position": [-4.5, 0.0, 4.5], "direction": [0.0, 0.0, 1.0]},
        {"name": "TerraceSpireE", "geometry": "star_spire", "position": [4.5, 0.0, 4.5], "direction": [0.0, 0.0, 1.0]},
    ]

    return {
        "textures": textures,
        "meshes": meshes,
        "avatar": {
            "name": "vespera",
            "colors": {
                "cloak": "#2e266c",
                "tunic": "#4e4094",
                "trim": "#e4bc5c",
                "hair": "#1c1836",
                "skin": "#ecccb8",
                "glow": "#7ee2ff",
                "eyes": "#4ac2f4",
            },
            "save_sheet": avatar_sheet_path,
        },
        "default_sprite": "vespera.spr",
        "rooms": [
            {
                "name": "StarlightRotunda",
                "default": True,
                "description": "Starlight Observatory Rotunda — built via V-Worlds MCP tools.",
                "default_position": [0.0, 1.0, 0.0],
                "boundary": [[-8.6, cz0 - 8.6], [8.6, cz0 - 8.6], [8.6, cz0 + 8.6], [-8.6, cz0 + 8.6]],
                "height_lower": 0.0,
                "height_upper": 9.0,
                "things": rotunda_things,
                "portals": [
                    {
                        "name": "NorthPortal",
                        "geometry": "portal_gate",
                        "position": [0.0, 0.15, cz0 + 8.3],
                        "direction": [0.0, 0.0, -1.0],
                        "entry_point": [0.0, 1.0, cz0 + 6.2],
                        "entry_orientation": [0.0, 0.0, -1.0],
                        "entry_radius": 1.6,
                        "description": "Celestial vortex portal leading to the Starlight Terrace.",
                    }
                ],
            },
            {
                "name": "StarlightTerrace",
                "default": False,
                "description": "Open-air Starlight Terrace above the observatory.",
                "default_position": [0.0, 1.0, -3.5],
                "boundary": [[-6.6, -6.6], [6.6, -6.6], [6.6, 6.6], [-6.6, 6.6]],
                "height_lower": 0.0,
                "height_upper": 10.0,
                "things": terrace_things,
                "portals": [
                    {
                        "name": "SouthPortal",
                        "geometry": "portal_gate",
                        "position": [0.0, 0.15, -5.8],
                        "direction": [0.0, 0.0, 1.0],
                        "entry_point": [0.0, 1.0, -3.8],
                        "entry_orientation": [0.0, 0.0, 1.0],
                        "entry_radius": 1.6,
                        "description": "Return portal back to the Starlight Rotunda.",
                    }
                ],
            },
        ],
        "portal_links": [["NorthPortal", "SouthPortal", True]],
    }


def build_observatory(
    *,
    fake: bool = False,
    world_name: str = "StarlightObservatory",
    vworlds_root: str | Path | None = None,
    out_dir: str | Path | None = None,
    save: bool = True,
) -> dict:
    """Build StarlightObservatory + vespera.spr through V-Worlds' MCP tools."""
    if vworlds_root:
        vw_root = Path(vworlds_root).resolve()
        content_root = vw_root / "content"
        assets_dir = content_root / "SDK" / "Library" / "Models" / "_StarlightObservatory"
        avatar_dir = content_root / "Avatar Graphics"
        shared_dir = content_root / "Client" / "Shared"
        preview_dir = Path(out_dir).resolve() if out_dir else (vw_root / "worlds" / "starlight_previews")
    else:
        preview_dir = Path(out_dir or (REPO_ROOT / "starlight_vw_demo")).resolve()
        assets_dir = preview_dir / "content" / "SDK" / "Library" / "Models" / "_StarlightObservatory"
        avatar_dir = preview_dir / "content" / "Avatar Graphics"
        shared_dir = preview_dir / "content" / "Client" / "Shared"

    preview_dir.mkdir(parents=True, exist_ok=True)
    sheet_path = str(preview_dir / "vespera_vworlds_sheet.png")
    map_rotunda = str(preview_dir / "StarlightRotunda_map.png")
    map_terrace = str(preview_dir / "StarlightTerrace_map.png")

    manager = Manager(force_fake=fake)
    srv = Server("vworlds", "0.2.0", make_tools(manager))

    try:
        if fake:
            conn = _call(srv, "vworlds_connect", user="Vespera", world=world_name, fake=True)
        else:
            # For live ConnectLocal, run inside bin/ so vwsystem resolves ../worlds & ../content
            conn = _call(
                srv, "vworlds_connect",
                local_file=world_name, user="Vespera", fake=False, bootstrap=True,
            )
        sid = conn["structuredContent"]["session"]

        built = _call(
            srv, "vworlds_build_world",
            session=sid,
            spec=observatory_spec(avatar_sheet_path=sheet_path),
            assets_dir=str(assets_dir),
            geometry_prefix="SDK\\Library\\Models\\_StarlightObservatory",
            avatar_dir=str(avatar_dir),
            save=bool(save),
        )
        report = built["structuredContent"]

        # Copy sprite avatar into Client/Shared as well so relative sprite lookups always resolve
        av_info = report.get("avatar") or {}
        if av_info and shared_dir.parent.exists():
            shared_dir.mkdir(parents=True, exist_ok=True)
            for k in ("spr", "gif", "thumbnail"):
                src = av_info.get(k)
                if src and os.path.isfile(src):
                    shutil.copy2(src, shared_dir / os.path.basename(src))

        # In fake mode (or when an avatar is logged in), walk/teleport & map both rooms!
        maps_written = []
        if fake or conn["structuredContent"].get("room"):
            _call(srv, "vworlds_go_to", session=sid, name="StarlightRotunda")
            _call(srv, "vworlds_walk", session=sid, x=-1.5, z=-3.2)
            _call(srv, "vworlds_face", session=sid, dx=0.35, dz=1.0)
            _call(srv, "vworlds_map", session=sid, size=640, save_to=map_rotunda)
            maps_written.append(map_rotunda)

            _call(srv, "vworlds_portal", session=sid, name="NorthPortal")
            _call(srv, "vworlds_map", session=sid, size=640, save_to=map_terrace)
            maps_written.append(map_terrace)

        _call(srv, "vworlds_leave", session=sid)
        return {
            "world": world_name,
            "fake": fake,
            "assets_dir": str(assets_dir),
            "avatar_dir": str(avatar_dir),
            "sheet": sheet_path,
            "maps": maps_written,
            "report": report,
        }
    finally:
        manager.close_all()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Build StarlightObservatory + Vespera 27-frame sprite avatar via V-Worlds MCP tools."
    )
    ap.add_argument("--fake", action="store_true", help="Run against in-memory FakeWorld (no Windows COM)")
    ap.add_argument("--world", default="StarlightObservatory", help="World name (default: StarlightObservatory)")
    ap.add_argument("--vworlds-root", default=None, help="Installed V-Worlds root containing bin/, content/, worlds/")
    ap.add_argument("--out", default=None, help="Output directory for previews (or full content tree in --fake mode)")
    ap.add_argument("--no-save", action="store_true", help="Skip World.SaveDatabase()")
    args = ap.parse_args(argv)

    old_cwd = os.getcwd()
    try:
        if not args.fake and args.vworlds_root:
            bin_dir = Path(args.vworlds_root).resolve() / "bin"
            if bin_dir.is_dir():
                os.chdir(bin_dir)
        res = build_observatory(
            fake=args.fake,
            world_name=args.world,
            vworlds_root=args.vworlds_root,
            out_dir=args.out,
            save=not args.no_save,
        )
    finally:
        os.chdir(old_cwd)

    rep = res["report"]
    print(f"V-Worlds world built: {res['world']} (fake={res['fake']})")
    print(f"  rooms={rep['rooms']} things={len(rep['things'])} portals={rep['portals']}")
    print(f"  meshes={len(rep['meshes'])} textures={len(rep['textures'])} saved={rep['saved']}")
    print(f"  avatar={rep['avatar']['spr']} ({rep['avatar']['frames']} frames)")
    print(f"  sheet={res['sheet']}")
    for m in res["maps"]:
        print(f"  map={m}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
