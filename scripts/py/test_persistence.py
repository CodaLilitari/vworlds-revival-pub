#!/usr/bin/env python3
"""Python replacement for scripts/test_persistence.vbs (no cscript.exe / vbscript.dll)."""

from __future__ import annotations

import argparse
import os
import sys
from typing import Any, List, Optional

try:
    from scripts.py.vworlds_com import VWorldsComError, create_vw_client
except ImportError:  # pragma: no cover - direct script execution
    from vworlds_com import VWorldsComError, create_vw_client  # type: ignore

MARKER = "PersistenceMarker_12345"


def run_save(
    *,
    world_name: str = "PersistTest",
    vwc_dir: Optional[str] = None,
    client: Optional[Any] = None,
    dry_run: bool = False,
    state_file: Optional[str] = None,
) -> int:
    print("=== Phase 1: Create and Save ===")
    if client is None:
        client = create_vw_client(dry_run=dry_run, state_file=state_file)
    try:
        client.Initialize()
    except Exception:
        pass

    world = client.ConnectLocal(world_name)
    print(f"Connected to {world_name}")

    for mod_name, prog_id, flags in (
        ("Multimedia", "VWSYSTEM.MultimediaEx.1", 3),
        ("Foundation", "VWEXEMP.FoundationExemplars.1", 3),
    ):
        try:
            world.CreateCOMModule(mod_name, prog_id, flags)
        except Exception:
            pass

    try:
        world.Global.DefaultSpriteFile = "default.spr"
    except Exception:
        pass

    room = world.CreateInstance("TestRoom", world.Exemplar("Room"))
    world.Global.DefaultRoom = room
    try:
        room.GeometryName = ""
    except Exception:
        pass

    room.Description = MARKER
    print(f"Set Room.Description = '{MARKER}'")
    print(f"Readback Room.Description = '{room.Description}'")

    cube = world.CreateInstance("PersistCube", world.Exemplar("Artifact"))
    cube.MoveInto(room)
    print("Created PersistCube in TestRoom")

    world.SaveDatabase()
    print("SaveDatabase succeeded!")

    if vwc_dir:
        vwc_path = os.path.join(vwc_dir, f"{world_name.lower()}.vwc")
        if os.path.exists(vwc_path):
            print(f"VWC file: {vwc_path} ({os.path.getsize(vwc_path)} bytes)")
        else:
            print(f"WARN: VWC file not found at {vwc_path}")

    print("=== Phase 1 DONE. Now restart server and run with 'verify' ===")
    return 0


def run_verify(
    *,
    server: str = "localhost",
    world_name: str = "PersistTest",
    client: Optional[Any] = None,
    dry_run: bool = False,
    state_file: Optional[str] = None,
) -> int:
    print("=== Phase 2: Verify Persistence ===")
    if client is None:
        client = create_vw_client(dry_run=dry_run, state_file=state_file)
    try:
        client.Initialize()
    except Exception:
        pass

    client.ConnectToServer(server, True)
    world = client.Connect(f"{server}/{world_name}")
    print("Connected to world")

    try:
        world.Connect("Verifier", "")
        print("Logged in as Verifier")
    except Exception as exc:
        print(f"WARN: World.Connect (login): {exc}")

    print(f"World.Version = '{world.Version}'")

    g = world.Global
    print("PASS: World.Global accessible")

    spf = getattr(g, "DefaultSpriteFile", "")
    print(f"Global.DefaultSpriteFile = '{spf}'")
    if spf == "default.spr":
        print("PASS: DefaultSpriteFile survived restart!")

    dr = getattr(g, "DefaultRoom", None)
    if dr is None:
        print("FAIL: DefaultRoom is None")
        return 1

    print(f"PASS: DefaultRoom.Name = '{dr.Name}' (room survived!)")
    dr_desc = getattr(dr, "Description", "")
    if dr_desc == MARKER:
        print(f"PASS: Room.Description = '{dr_desc}' (MARKER SURVIVED RESTART!)")
    else:
        print(f"FAIL: Room.Description = '{dr_desc}' (expected '{MARKER}')")
        return 1

    print("=== Phase 2 DONE ===")
    return 0


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Test V-Worlds save/reload persistence via COM.")
    parser.add_argument("mode", nargs="?", default="save", choices=["save", "verify"])
    parser.add_argument("--world", default="PersistTest", help="World name (default: PersistTest)")
    parser.add_argument("--server", default="localhost", help="Server host for verify mode")
    parser.add_argument("--vwc-dir", default=None, help="Optional directory to check for .vwc output")
    parser.add_argument("--dry-run", action="store_true", help="Run against the in-memory mock COM client")
    parser.add_argument("--state-file", default=None, help="JSON file for dry-run save/verify persistence")
    args = parser.parse_args(argv)

    try:
        if args.mode == "save":
            return run_save(
                world_name=args.world,
                vwc_dir=args.vwc_dir,
                dry_run=args.dry_run,
                state_file=args.state_file,
            )
        return run_verify(
            server=args.server,
            world_name=args.world,
            dry_run=args.dry_run,
            state_file=args.state_file,
        )
    except VWorldsComError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    except Exception as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
