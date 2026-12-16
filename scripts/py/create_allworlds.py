#!/usr/bin/env python3
"""Python replacement for scripts/create_allworlds.vbs (no cscript.exe / vbscript.dll)."""

from __future__ import annotations

import argparse
import sys
from typing import Any, Dict, List, Optional, Tuple

try:
    from scripts.py.vworlds_com import VWorldsComError, create_vw_client, set_trace_level
except ImportError:  # pragma: no cover - direct script execution
    from vworlds_com import VWorldsComError, create_vw_client, set_trace_level  # type: ignore

ArtifactSpec = Tuple[str, str, float, float, float, float, float, float]

GL = "SDK\\Library\\Models\\_Gallery\\"
HM = "SDK\\Library\\Models\\_HomeCl\\"
EL = "SDK\\Library\\Models\\_EmptyLandscape\\"
OF = "SDK\\Library\\Models\\_OfficeCL\\"
SE = "SDK\\Library\\models\\_EmptyLandscape\\"

WORLD_CATALOG: Dict[str, List[ArtifactSpec]] = {
    "gallery": [
        ("Ceiling",  GL + "ceilingl.x",   0.0,  3.95,  0.0,   0.0,  0.0,  1.0),
        ("Entry",    GL + "entrypoint.x", -6.0, 1.0,   1.5,  -0.85, 0.0, -0.15),
        ("Desk",     GL + "deskgl.x",     -8.7, 0.5,  -1.3,   0.0,  0.0,  1.0),
        ("Display1", GL + "dispgl.x",      9.95, 2.06, -11.6, 0.0,  0.0,  1.0),
        ("Display2", GL + "dispgl.x",     -2.2,  2.06, -11.6, 0.0,  0.0,  1.0),
        ("View1",    GL + "view2gl.x",   -12.6,  1.8,   2.8,  1.0,  0.0,  0.0),
        ("View2",    GL + "viewgl.x",     19.3,  1.9,   2.6, -1.0,  0.0,  0.0),
        ("Floor",    GL + "floorgl.x",     0.0,  0.0,   0.0,  0.0,  0.0,  1.0),
        ("Nook1",    GL + "nook1gl.x",    -2.19, 2.0,  -11.5, 0.0,  0.0,  1.0),
        ("Nook2",    GL + "nook2gl.x",     9.93, 2.0,  -11.5, 0.0,  0.0,  1.0),
        ("Nook3",    GL + "nook3gl.x",   -11.82, 2.0,   -7.9, 1.0,  0.0,  0.0),
        ("Wall1",    GL + "wall1gl.x",     3.34, 1.97,   2.73, 0.0, 0.0, -1.0),
        ("Wall2",    GL + "wall2gl.x",     2.83, 2.0,   -3.34, 0.0, 0.0,  1.0),
        ("Wall3",    GL + "wall3gl.x",    15.92, 2.0,   -7.93, 0.0, 0.0,  1.0),
    ],
    "home": [
        ("Birds",    EL + "birds.x",       0.0,  20.0,  0.0,   0.0, 0.0, 0.0),
        ("Ground",   HM + "groundh.x",    22.0,  -1.0, 35.0,  -1.0, 0.0, 0.0),
        ("Hedge1",   HM + "hedge.x",      -6.4,   1.5, -0.56, -0.5, 0.0, 0.87),
        ("Sky",      HM + "sky1.x",       27.5,  65.0,-22.4,   0.0, 0.0, 0.0),
        ("Hedge2",   HM + "hedge.x",      23.0,   1.5, 17.0,  -0.5, 0.0, 0.87),
        ("House",    HM + "house.x",      17.56,  8.69,-6.84, -0.5, 0.0, 0.87),
        ("Porch",    HM + "porch.x",      16.13,  1.27,-4.49, -0.5, 0.0, 0.87),
        ("Dormer1",  HM + "dormer.x",     14.19, 14.0, -1.11, -0.5, 0.0, 0.87),
        ("Dormer2",  HM + "dormer.x",     19.77, 14.0,  1.97, -0.5, 0.0, 0.87),
        ("Dormer3",  HM + "dormer.x",      9.05, 14.0, -4.05, -0.5, 0.0, 0.87),
        ("Column1",  HM + "column.x",     25.38,  6.0,  9.27, -0.5, 0.0, 0.87),
        ("Column2",  HM + "column.x",     15.1,   6.0,  3.3,  -0.5, 0.0, 0.87),
        ("Column3",  HM + "column.x",      9.77,  6.0,  0.58, -0.5, 0.0, 0.87),
        ("Door",     HM + "door.x",       13.56,  4.24,-2.92, -0.5, 0.0, 0.87),
        ("Fence1",   HM + "fence.x",       3.3,   1.85,-1.24, -0.5, 0.0, 0.87),
        ("Fence2",   HM + "fence.x",       3.3,   1.85,26.76,  -0.5, 0.0, 0.87),
        ("Garage",   HM + "garage.x",     -8.27,  5.07,22.88,  -0.5, 0.0, 0.87),
        ("Gazebo",   HM + "gazebo.x",     33.06,  3.27,27.57,  -0.5, 0.0, 0.87),
        ("Roof",     HM + "roof.x",       14.51, 14.0,  2.24, -0.5, 0.0, 0.87),
        ("Sidewalk", HM + "sidewalk.x",   -0.72,  0.11,13.23,  -0.5, 0.0, 0.87),
        ("Tree1",    HM + "tree.x",       36.27,  9.0, 11.53,  -0.5, 0.0, 0.87),
        ("Tree2",    HM + "tree.x",       -2.65,  9.0, 21.12,  -0.5, 0.0, 0.87),
    ],
    "landscape": [
        ("Ground",   EL + "ground.x",      0.0,   0.0,  0.0,   0.0,   0.0,  0.0),
        ("Sky",      EL + "sky.x",         0.0, -10.0,  0.0,   0.0,   0.0,  0.0),
        ("Hills",    EL + "hills.x",       0.0,   0.13, 0.0,   0.0,   0.0,  0.0),
        ("Cloud",    EL + "cloud.x",       0.0,  10.0,  0.0,   0.0,   0.0,  0.0),
        ("Birds",    EL + "birds.x",       0.0,  20.0,  0.0,   0.0,   0.0,  0.0),
        ("Sky1",     EL + "sky1.x",       27.5,  95.0,-22.4,   0.0,   0.0,  0.0),
        ("Tree1",    EL + "Tree1.x",     105.0,  13.0,-35.0,  -1.0,   0.0,  0.0),
        ("Forest",   EL + "Foresth.x",    -3.89,  9.0, 28.72,  0.933, 0.0,  0.358),
        ("Tree2",    EL + "Tree2.x",      53.53, 10.07, 3.16, -0.5,   0.0,  0.866),
        ("Tree3",    EL + "Tree3.x",      19.6,  10.07,75.82,  0.0,   0.0, -1.0),
        ("Entry",    EL + "entrypoint.x",  0.0,   1.05, 0.0,  -1.0,   0.0,  0.0),
        ("GroundH",  EL + "groundh.x",    22.0,  -1.0, 35.0,  -1.0,   0.0,  0.0),
    ],
    "office": [
        ("Floor",    OF + "floorcol.x",    0.0,  0.0,   0.0,   1.0,  0.0,  0.0),
        ("Entry",    OF + "entrypoint.x", -3.0,  1.0,   1.07, -1.0,  0.0, -0.006),
        ("Fan",      OF + "cfan.x",        0.0,  4.4,   0.0,   0.0,  0.0, -1.0),
        ("CeilGrid", OF + "ceilgcol.x",    0.7,  5.16,  0.0,   1.0,  0.0,  0.0),
        ("Logo",     OF + "logocol.x",    10.0,  3.0,   0.0,  -1.0,  0.0,  0.0),
        ("Window1",  OF + "windowcol.x",  10.2,  2.75, -3.0,  -1.0,  0.0,  0.0),
        ("Window2",  OF + "windowcol.x",  10.2,  2.75,  3.0,  -1.0,  0.0,  0.0),
        ("Wall1",    OF + "wall1col.x",   10.3,  2.6,   0.0,  -1.0,  0.0,  0.0),
        ("Wall2",    OF + "wall2col.x",    5.9,  2.6,  -9.2,   0.0,  0.0,  1.0),
        ("Wall3",    OF + "wall3col.x",    0.83, 2.6,  -6.95,  1.0,  0.0,  0.0),
        ("Wall4",    OF + "wall4col.x",    0.1,  2.59, -5.56,  0.0,  0.0,  1.0),
        ("Wall5",    OF + "wall5col.x",   -0.6,  2.95, -6.3,   1.0,  0.0,  0.0),
        ("Wall6",    OF + "wall6col.x",   -6.0,  2.66,  7.0,   0.0,  0.0, -1.0),
        ("Wall7",    OF + "wall7col.x",   -7.4,  2.66,  0.0,   1.0,  0.0,  0.0),
        ("Desk1",    OF + "deskcol.x",     3.6,  0.8,   4.6,   0.0,  0.0, -1.0),
        ("Desk2",    OF + "deskcol.x",     4.2,  0.8,  -1.1,   0.66, 0.0,  0.75),
        ("Desk3",    OF + "deskcol.x",    -4.2,  0.8,  -2.0,   0.0,  0.0,  1.0),
        ("Chair1",   OF + "chaircol.x",    2.6,  0.55,  4.6,   0.0,  0.0, -1.0),
        ("Chair2",   OF + "chaircol.x",    3.2,  0.55, -1.1,   0.66, 0.0,  0.75),
        ("Chair3",   OF + "chaircol.x",   -3.2,  0.55, -2.0,   0.0,  0.0,  1.0),
        ("FileCab1", OF + "filecol.x",     7.0,  0.7,  -8.0,   0.0,  0.0,  1.0),
        ("FileCab2", OF + "filecol.x",    -0.5,  0.7,  -8.5,   1.0,  0.0,  0.0),
        ("Sofa",     OF + "sofacol.x",    -5.0,  0.5,   3.0,   1.0,  0.0,  0.0),
        ("Table",    OF + "tablecol.x",   -4.5,  0.35,  5.0,   0.0,  0.0,  1.0),
        ("Plant1",   OF + "plantcol.x",    9.5,  1.3,   7.5,  -1.0,  0.0,  0.0),
        ("Plant2",   OF + "plantcol.x",    9.5,  1.3,  -7.5,  -1.0,  0.0,  0.0),
        ("WBoard",   OF + "wboardcol.x",  -7.0,  2.5,  -4.0,   1.0,  0.0,  0.0),
    ],
    "spuck": [
        ("Ground",   SE + "ground.x",      0.0,  0.0,   0.0,   0.0,  0.0,  0.0),
        ("Sky",      SE + "sky.x",         0.0,-10.0,   0.0,   0.0,  0.0,  0.0),
        ("Tree1",    SE + "tree1.X",      10.0,  5.0, -10.0,  -1.0,  0.0,  0.0),
        ("Tree2",    SE + "tree2.X",     -10.0,  5.0, -10.0,  -1.0,  0.0,  0.0),
        ("Hills",    SE + "hills.x",       0.0,  0.13,  0.0,   0.0,  0.0,  0.0),
    ],
}

VALID_WORLDS = ("Gallery", "Home", "Landscape", "Office", "Spuck")


def build_sample_world(
    world_name: str,
    *,
    client: Optional[Any] = None,
    dry_run: bool = False,
    save: bool = False,
) -> Tuple[Any, int]:
    key = world_name.lower()
    if key not in WORLD_CATALOG:
        raise ValueError(
            f"Unknown world: {world_name}. Valid: {', '.join(VALID_WORLDS)}"
        )

    if client is None:
        client = create_vw_client(dry_run=dry_run)
    try:
        client.Initialize()
    except Exception:
        pass

    world = client.ConnectLocal(world_name)
    print(f"{world_name} - {world.Version}")
    set_trace_level(world, "*", 4)

    for mod_name, prog_id, flags in (
        ("Multimedia", "VWSYSTEM.MultimediaEx.1", 3),
        ("Studio", "VWSTUDIO.StudioEx.1", 3),
        ("Foundation", "VWEXEMP.FoundationExemplars.1", 3),
    ):
        try:
            world.CreateCOMModule(mod_name, prog_id, flags)
        except Exception:
            pass

    for fn in (
        lambda: setattr(world.Global, "DefaultSpriteFile", "default.spr"),
        lambda: world.Global.DefaultAvatarExemplar.InitializeSpriteGraphics(
            "default.spr", 0.0, 1.0, 0.0, 1.0, 0.0, 0.0
        ),
        lambda: setattr(world.Global, "DirectoryServicePage", "http://localhost:7002/ds"),
        lambda: setattr(world.Global.DefaultAvatarExemplar, "IsAuthor", True),
        lambda: setattr(world.Global.DefaultAvatarExemplar, "IsWizard", True),
    ):
        try:
            fn()
        except Exception:
            pass

    room = world.CreateInstance("Main", world.Exemplar("Room"))
    world.Global.DefaultRoom = room
    try:
        room.GeometryName = ""
    except Exception:
        pass

    obj_count = 0

    def place(spec: ArtifactSpec) -> None:
        nonlocal obj_count
        name, geom, px, py, pz, dx, dy, dz = spec
        try:
            t = world.CreateInstance(name, world.Exemplar("Artifact"))
            t.MoveInto(room)
            t.InitializeGraphics(geom, px, py, pz, dx, dy, dz)
            obj_count += 1
        except Exception:
            pass

    print(f"Building {world_name}...")
    if key == "spuck":
        for spec in WORLD_CATALOG["spuck"][:2]:
            place(spec)
        try:
            actor = world.CreateInstance("Spuck", world.Exemplar("Actor"))
            actor.MoveInto(room)
            actor.InitializeGraphics("spuck.x", 0.0, 0.0, 5.0, 0.0, 0.0, 1.0)
            obj_count += 1
            print("Spuck Actor created! Use InitializeActor + SetJointRotation in Command Window")
        except Exception as exc:
            print(f"Actor failed ({exc}), using Artifact")
            place(("Spuck", "spuck.x", 0.0, 0.0, 5.0, 0.0, 0.0, 1.0))
        for spec in WORLD_CATALOG["spuck"][2:]:
            place(spec)
    else:
        for spec in WORLD_CATALOG[key]:
            place(spec)

    if save:
        world.SaveDatabase()

    print(f"{obj_count} objects placed. Done!")
    return world, obj_count


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Create V-Worlds sample worlds via COM.")
    parser.add_argument(
        "world",
        nargs="?",
        default="Gallery",
        help=f"Sample world to create ({', '.join(VALID_WORLDS)})",
    )
    parser.add_argument("--all", action="store_true", help="Create all sample worlds")
    parser.add_argument("--list", action="store_true", help="List available sample worlds and exit")
    parser.add_argument("--save", action="store_true", help="Save each world database after creation")
    parser.add_argument("--dry-run", action="store_true", help="Run against the in-memory mock COM client")
    args = parser.parse_args(argv)

    if args.list:
        for name in VALID_WORLDS:
            print(name)
        return 0

    targets = list(VALID_WORLDS) if args.all else [args.world]
    try:
        for name in targets:
            build_sample_world(name, dry_run=args.dry_run, save=args.save)
    except (ValueError, VWorldsComError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
