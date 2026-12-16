#!/usr/bin/env python3
"""Python replacement for scripts/create_world.vbs (no cscript.exe / vbscript.dll)."""

from __future__ import annotations

import argparse
import sys
from typing import Any, List, Optional

try:
    from scripts.py.vworlds_com import VWorldsComError, create_vw_client, set_trace_level
except ImportError:  # pragma: no cover - direct script execution
    from vworlds_com import VWorldsComError, create_vw_client, set_trace_level  # type: ignore


DEFAULT_MODULES = [
    ("Multimedia", "VWSYSTEM.MultimediaEx.1", 3),
    ("Studio", "VWSTUDIO.StudioEx.1", 3),
    ("Foundation", "VWEXEMP.FoundationExemplars.1", 3),
]


def _best_effort(label: str, fn, *, quiet: bool = False) -> bool:
    try:
        fn()
        return True
    except Exception as exc:
        if not quiet:
            print(f"  {label}: {exc} (non-fatal)")
        return False


def build_world(
    world_name: str = "RoomWorld2",
    *,
    client: Optional[Any] = None,
    dry_run: bool = False,
    save: bool = False,
) -> Any:
    if client is None:
        client = create_vw_client(dry_run=dry_run)
    print("VWClient created")

    _best_effort("Initialize", client.Initialize)

    world = client.ConnectLocal(world_name)
    print(f"World created, version: {world.Version}")

    _best_effort("TraceLevel", lambda: set_trace_level(world, "*", 4), quiet=True)

    print("Loading modules...")
    for mod_name, prog_id, flags in DEFAULT_MODULES:
        if _best_effort(mod_name, lambda m=mod_name, p=prog_id, f=flags: world.CreateCOMModule(m, p, f)):
            print(f"  {mod_name} OK")

    _best_effort("DefaultSpriteFile", lambda: setattr(world.Global, "DefaultSpriteFile", "default.spr"), quiet=True)
    _best_effort(
        "DefaultAvatarExemplar.InitializeSpriteGraphics",
        lambda: world.Global.DefaultAvatarExemplar.InitializeSpriteGraphics(
            "default.spr", 0.0, 1.0, 0.0, 1.0, 0.0, 0.0
        ),
        quiet=True,
    )
    print("Global properties set")

    room = world.CreateInstance("MainRoom", world.Exemplar("Room"))
    world.Global.DefaultRoom = room
    _best_effort("Room.GeometryName", lambda: setattr(room, "GeometryName", ""), quiet=True)
    print("Room created")

    cube = world.CreateInstance("TestCube", world.Exemplar("Artifact"))
    cube.MoveInto(room)
    cube.GeometryName = r"client\shared\default.spr"
    print("TestCube created")

    vend = world.CreateInstance("VendingMachine", world.Exemplar("Artifact"))
    vend.MoveInto(room)
    vend.GeometryName = r"client\exemplar\vending\hvend.x"
    vend.Position.X = 3.0
    print("VendingMachine created")

    boundary = world.Global.CreateBoundary()
    boundary.InsertVertexSafe(-1, -5.0, -5.0)
    boundary.InsertVertexSafe(-1, 5.0, -5.0)
    boundary.InsertVertexSafe(-1, 5.0, 5.0)
    boundary.InsertVertexSafe(-1, -5.0, 5.0)
    boundary.HeightUpper = 3.0
    boundary.HeightLower = 0.0
    boundary.IsPassable = False

    blist = world.Global.CreateBoundaryList()
    blist.Add(boundary)
    room.BoundaryList = blist
    print("Boundary created")

    if save:
        world.SaveDatabase()
        print("World saved")

    print("Done!")
    return world


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Create a V-Worlds starter room world via COM.")
    parser.add_argument("--world", default="RoomWorld2", help="World name (default: RoomWorld2)")
    parser.add_argument("--save", action="store_true", help="Call World.SaveDatabase() after building")
    parser.add_argument("--dry-run", action="store_true", help="Run against the in-memory mock COM client")
    args = parser.parse_args(argv)

    try:
        build_world(args.world, dry_run=args.dry_run, save=args.save)
    except VWorldsComError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    except Exception as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
