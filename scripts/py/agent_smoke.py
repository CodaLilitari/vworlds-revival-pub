#!/usr/bin/env python3
"""Python replacement for scripts/agent_smoke.vbs (no cscript.exe / vbscript.dll)."""

from __future__ import annotations

import argparse
import sys
from typing import Any, List, Optional

try:
    from scripts.py.vworlds_com import VWorldsComError, create_vw_client
except ImportError:  # pragma: no cover - direct script execution
    from vworlds_com import VWorldsComError, create_vw_client  # type: ignore


def run_smoke(
    mode: str = "probe",
    *,
    world_target: Optional[str] = None,
    server: Optional[str] = None,
    user: str = "AgentSmoke",
    client: Optional[Any] = None,
    dry_run: bool = False,
) -> int:
    mode = mode.lower()
    if mode not in ("probe", "local", "net"):
        print("usage: agent_smoke.py [probe | local <file> [user] | net <server> <world> [user]]")
        return 2

    if client is None:
        client = create_vw_client(dry_run=dry_run)
    print("OK CreateObject VWSYSTEM.Client.1")

    try:
        client.Initialize()
        print(f"OK Initialize, IsConnected={client.IsConnected}")
    except Exception as exc:
        print(f"NOTE Initialize {exc} (non-fatal)")

    if mode == "probe":
        print("BOUNDARY OK: COM client is registered. Modes 'local'/'net' exercise a world.")
        return 0

    if mode == "local":
        if not world_target:
            print("usage: local <file> [user]")
            return 2
        world = client.ConnectLocal(world_target)
    else:
        if not server or not world_target:
            print("usage: net <server> <world> [user]")
            return 2
        world = client.Connect(f"{server}/{world_target}")

    print(f"OK world, version: {world.Version}")

    avatar = world.Connect(user, "")
    try:
        world.Synchronize()
    except Exception:
        pass
    print(f"OK login as {avatar.Name} in room {avatar.Container.Name}")

    listing = avatar.Container.Contents
    names = " ".join(listing.Property(i).Name for i in range(listing.Count))     # Thing(i) is restricted
    print(f"OK look: room contents ({listing.Count}): {names}")

    avatar.Say("agent smoke: hello")
    print("OK Say")

    x0 = float(avatar.Position.X)
    avatar.Position.X = x0 + 0.5
    x1 = float(avatar.Position.X)
    avatar.Position.X = x0
    if abs(x1 - (x0 + 0.5)) > 0.01:
        print(f"FAIL Position readback: {x0} -> {x1}")
        return 1
    print(f"OK Position move+readback {x0} -> {x1} -> restored")

    try:
        avatar.Description = "agent smoke"
        if avatar.Description == "agent smoke":
            print("OK property write+readback (Description)")
        else:
            print(f"FAIL Description readback: '{avatar.Description}'")
            return 1
    except Exception as exc:
        print(f"NOTE own Description set refused {exc} (world permissions)")

    try:
        world.Disconnect()
    except Exception:
        pass
    try:
        client.Disconnect()
    except Exception:
        pass
    print(f"PASS agent smoke ({mode})")
    return 0


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Headless COM smoke test for V-Worlds.")
    parser.add_argument("mode", nargs="?", default="probe", choices=["probe", "local", "net"])
    parser.add_argument("args", nargs="*", help="Mode-specific positional args")
    parser.add_argument("--dry-run", action="store_true", help="Run against the in-memory mock COM client")
    ns = parser.parse_args(argv)
    sys.stdout.reconfigure(errors="backslashreplace")       # names can be in any alphabet, a pipe's code page isn't

    server: Optional[str] = None
    world_target: Optional[str] = None
    user = "AgentSmoke"
    if ns.mode == "local":
        if len(ns.args) < 1:
            print("usage: agent_smoke.py local <file> [user]", file=sys.stderr)
            return 2
        world_target = ns.args[0]
        if len(ns.args) > 1:
            user = ns.args[1]
    elif ns.mode == "net":
        if len(ns.args) < 2:
            print("usage: agent_smoke.py net <server> <world> [user]", file=sys.stderr)
            return 2
        server = ns.args[0]
        world_target = ns.args[1]
        if len(ns.args) > 2:
            user = ns.args[2]

    try:
        return run_smoke(
            ns.mode,
            world_target=world_target,
            server=server,
            user=user,
            dry_run=ns.dry_run,
        )
    except VWorldsComError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    except Exception as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
