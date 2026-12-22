"""COM connection helper and deterministic in-memory mock backend for V-Worlds CLI scripts.

Replaces Windows Script Host (cscript.exe / vbscript.dll) CreateObject("VWSYSTEM.Client.1")
calls with native Python COM dispatch (pywin32 / comtypes) on Windows (Win32 and x64),
plus a full dry-run/mock object model for headless testing on Linux and Windows CI.
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Tuple


class VWorldsComError(RuntimeError):
    """Raised when VWSYSTEM COM automation cannot be initialized or fails."""


@dataclass
class MockVector:
    X: float = 0.0
    Y: float = 0.0
    Z: float = 0.0

    @property
    def x(self) -> float:
        return self.X

    @x.setter
    def x(self, val: float) -> None:
        self.X = float(val)

    @property
    def y(self) -> float:
        return self.Y

    @y.setter
    def y(self, val: float) -> None:
        self.Y = float(val)

    @property
    def z(self) -> float:
        return self.Z

    @z.setter
    def z(self, val: float) -> None:
        self.Z = float(val)


class MockBoundary:
    def __init__(self) -> None:
        self.vertices: List[Tuple[int, float, float]] = []
        self.HeightUpper: float = 0.0
        self.HeightLower: float = 0.0
        self.IsPassable: bool = True

    def InsertVertexSafe(self, index: int, x: float, y: float) -> None:
        self.vertices.append((index, float(x), float(y)))


class MockBoundaryList:
    def __init__(self) -> None:
        self.items: List[MockBoundary] = []

    def Add(self, boundary: MockBoundary) -> None:
        self.items.append(boundary)

    @property
    def Count(self) -> int:
        return len(self.items)


class MockContents:
    def __init__(self, items: List["MockThing"]) -> None:
        self._items = items

    @property
    def Count(self) -> int:
        return len(self._items)

    def Property(self, idx: int) -> "MockThing":
        return self._items[idx]


class MockThing:
    def __init__(self, name: str, exemplar: str = "Thing") -> None:
        self.Name = name
        self.Exemplar = exemplar
        self.Description = ""
        self.GeometryName = ""
        self.Position = MockVector()
        self.Direction = MockVector(0.0, 0.0, 1.0)
        self.Container: Optional[MockThing] = None
        self._children: List[MockThing] = []
        self.BoundaryList: Optional[MockBoundaryList] = None
        self.IsAuthor: bool = False
        self.IsWizard: bool = False
        self.said: List[str] = []
        self.sprite_init: Optional[Tuple[Any, ...]] = None
        self.graphics_init: Optional[Tuple[Any, ...]] = None

    @property
    def Contents(self) -> MockContents:
        return MockContents(self._children)

    def MoveInto(self, target: "MockThing") -> None:
        if self.Container is not None and self in self.Container._children:
            self.Container._children.remove(self)
        self.Container = target
        if self not in target._children:
            target._children.append(self)

    def InitializeSpriteGraphics(
        self, sprite: str, px: float, py: float, pz: float, dx: float, dy: float, dz: float
    ) -> None:
        self.GeometryName = sprite
        self.Position = MockVector(px, py, pz)
        self.Direction = MockVector(dx, dy, dz)
        self.sprite_init = (sprite, px, py, pz, dx, dy, dz)

    def InitializeGraphics(
        self, geom: str, px: float, py: float, pz: float, dx: float, dy: float, dz: float
    ) -> None:
        self.GeometryName = geom
        self.Position = MockVector(px, py, pz)
        self.Direction = MockVector(dx, dy, dz)
        self.graphics_init = (geom, px, py, pz, dx, dy, dz)

    def Say(self, text: str) -> None:
        self.said.append(str(text))

    def to_dict(self) -> Dict[str, Any]:
        return {
            "name": self.Name,
            "exemplar": self.Exemplar,
            "description": self.Description,
            "geometry": self.GeometryName,
            "position": [self.Position.X, self.Position.Y, self.Position.Z],
            "direction": [self.Direction.X, self.Direction.Y, self.Direction.Z],
            "children": [c.Name for c in self._children],
        }


class MockGlobal:
    def __init__(self) -> None:
        self.DefaultSpriteFile: str = ""
        self.DirectoryServicePage: str = ""
        self.Description: str = "Mock V-Worlds Global"
        self.DefaultAvatarExemplar = MockThing("Avatar", "Exemplar")
        self.DefaultRoom: Optional[MockThing] = None
        self.boundaries: List[MockBoundary] = []
        self.boundary_lists: List[MockBoundaryList] = []

    def CreateBoundary(self) -> MockBoundary:
        b = MockBoundary()
        self.boundaries.append(b)
        return b

    def CreateBoundaryList(self) -> MockBoundaryList:
        bl = MockBoundaryList()
        self.boundary_lists.append(bl)
        return bl


class MockWorld:
    def __init__(self, name: str, state_file: Optional[str] = None) -> None:
        self.name = name
        self.state_file = state_file
        self.Version = "1.50.281 (mock)"
        self.Global = MockGlobal()
        self.modules: List[Tuple[str, str, int]] = []
        self.instances: List[MockThing] = []
        self.trace_levels: Dict[str, int] = {}
        self.connected_user: Optional[MockThing] = None
        self.synchronized: int = 0
        self.saved: int = 0
        self.disconnected: bool = False

        if state_file and os.path.exists(state_file):
            self._load_state(state_file)

    def SetTraceLevel(self, category: str, level: int) -> None:
        self.trace_levels[category] = int(level)

    def CreateCOMModule(self, name: str, prog_id: str, flags: int) -> None:
        self.modules.append((name, prog_id, int(flags)))

    def Exemplar(self, name: str) -> str:
        return name

    def CreateInstance(self, name: str, exemplar: str) -> MockThing:
        thing = MockThing(name, exemplar)
        self.instances.append(thing)
        return thing

    def Connect(self, user: str, password: str = "") -> MockThing:
        avatar = MockThing(user, "Avatar")
        room = self.Global.DefaultRoom
        if room is None:
            room = self.CreateInstance("DefaultRoom", "Room")
            self.Global.DefaultRoom = room
        avatar.MoveInto(room)
        self.connected_user = avatar
        return avatar

    def Synchronize(self) -> None:
        self.synchronized += 1

    def SaveDatabase(self) -> None:
        self.saved += 1
        if self.state_file:
            payload = {
                "world": self.name,
                "version": self.Version,
                "default_sprite_file": self.Global.DefaultSpriteFile,
                "global_description": self.Global.Description,
                "default_room": (
                    self.Global.DefaultRoom.to_dict() if self.Global.DefaultRoom else None
                ),
                "instances": [t.to_dict() for t in self.instances],
                "modules": [list(m) for m in self.modules],
            }
            parent = os.path.dirname(self.state_file)
            if parent:
                os.makedirs(parent, exist_ok=True)
            with open(self.state_file, "w", encoding="utf-8") as fh:
                json.dump(payload, fh, indent=2)

    def _load_state(self, path: str) -> None:
        with open(path, "r", encoding="utf-8") as fh:
            payload = json.load(fh)
        self.Global.DefaultSpriteFile = payload.get("default_sprite_file", "")
        self.Global.Description = payload.get("global_description", "")
        by_name: Dict[str, MockThing] = {}
        for item in payload.get("instances", []):
            t = MockThing(item["name"], item.get("exemplar", "Thing"))
            t.Description = item.get("description", "")
            t.GeometryName = item.get("geometry", "")
            pos = item.get("position", [0.0, 0.0, 0.0])
            t.Position = MockVector(pos[0], pos[1], pos[2])
            self.instances.append(t)
            by_name[t.Name] = t
        for item in payload.get("instances", []):
            parent = by_name.get(item["name"])
            if parent:
                for child_name in item.get("children", []):
                    child = by_name.get(child_name)
                    if child:
                        child.MoveInto(parent)
        dr = payload.get("default_room")
        if dr:
            room = by_name.get(dr["name"])
            if room is None:
                room = MockThing(dr["name"], "Room")
                room.Description = dr.get("description", "")
            self.Global.DefaultRoom = room

    def Disconnect(self) -> None:
        self.disconnected = True


class MockVWClient:
    """In-memory stand-in for VWSYSTEM.Client.1 for headless/dry-run tests."""

    def __init__(self, state_file: Optional[str] = None) -> None:
        self.initialized = False
        self.IsConnected = False
        self.server: Optional[str] = None
        self.worlds: Dict[str, MockWorld] = {}
        self.last_world: Optional[MockWorld] = None
        self.state_file = state_file

    def Initialize(self) -> None:
        self.initialized = True

    def ConnectToServer(self, server: str, synchronous: bool = True) -> None:
        self.server = server
        self.IsConnected = True

    def ConnectLocal(self, world_name: str) -> MockWorld:
        world = self.worlds.get(world_name)
        if world is None:
            world = MockWorld(world_name, state_file=self.state_file)
            self.worlds[world_name] = world
        self.IsConnected = True
        self.last_world = world
        return world

    def Connect(self, target: str) -> MockWorld:
        world_name = target.split("/")[-1] if "/" in target else target
        world = self.worlds.get(world_name)
        if world is None:
            world = MockWorld(world_name, state_file=self.state_file)
            self.worlds[world_name] = world
        self.IsConnected = True
        self.last_world = world
        return world

    def Disconnect(self) -> None:
        self.IsConnected = False


def set_trace_level(world: Any, category: str, level: int) -> None:
    """Set World.TraceLevel(category) = level across COM and mock objects."""
    if hasattr(world, "SetTraceLevel"):
        world.SetTraceLevel(category, level)
        return
    try:
        world.SetTraceLevel(category, level)
    except Exception:
        # pywin32 indexed property setter: World._oleobj_.InvokeTypes or put_TraceLevel
        try:
            world.TraceLevel[category] = level
        except Exception:
            pass


def create_vw_client(
    *, dry_run: bool = False, state_file: Optional[str] = None
) -> Any:
    """Return a live VWSYSTEM.Client.1 COM wrapper or a MockVWClient when dry_run=True."""
    if dry_run:
        return MockVWClient(state_file=state_file)

    try:
        import pythoncom  # type: ignore
        import win32com.client  # type: ignore

        pythoncom.CoInitialize()
        return win32com.client.Dispatch("VWSYSTEM.Client.1")
    except ImportError:
        pass
    except Exception as exc:
        raise VWorldsComError(
            f"Failed to instantiate VWSYSTEM.Client.1 via pywin32: {exc}. "
            "Ensure VWorlds DLLs are built and registered (regsvr32 vwsystem.dll)."
        ) from exc

    try:
        import comtypes.client  # type: ignore

        return comtypes.client.CreateObject("VWSYSTEM.Client.1")
    except ImportError as exc:
        raise VWorldsComError(
            "COM automation requires Windows with pywin32 (pip install pywin32) or comtypes. "
            "Pass --dry-run to execute against the built-in mock backend."
        ) from exc
    except Exception as exc:
        raise VWorldsComError(
            f"Failed to instantiate VWSYSTEM.Client.1 via comtypes: {exc}."
        ) from exc
