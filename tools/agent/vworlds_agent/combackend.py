"""The real backend: late-bound COM over VWSYSTEM.Client.1 (both x64 and Win32).

Supports both 64-bit (`x64-sdl3`) and 32-bit (`win32-classic`/`win32-sdl3`)
Python interpreters on Windows. Uses `pywin32` when installed and automatically
falls back to the pure-stdlib `com_dispatch` ctypes IDispatch engine so agents
work on stock Windows Python with zero third-party packages.

Call shapes mirror the in-tree scripts: `create_world.vbs`, `create_allworlds.py`,
`test_persistence.vbs`, and `portaledit.htm`.

The built-in Windows x86 and x64 backend subscribes directly to IVWClientSite for
OnTell. Session still polls room changes when event subscription is unavailable.
"""
from __future__ import annotations

import struct
import sys

from . import com_dispatch
from .session import AgentError

BITS = struct.calcsize("P") * 8
HOW_TO = (
    f"real VWorlds COM automation requires Windows and a registered {BITS}-bit "
    "VWorlds build (run install.bat as Administrator for x64-sdl3 on 64-bit "
    "Python, or win32-classic/win32-sdl3 on 32-bit Python; use --fake for "
    "headless dry-run testing)"
)


def _select_com_driver():
    if sys.platform != "win32":
        raise AgentError(HOW_TO + f"; current platform is {sys.platform}")
    try:
        import pythoncom
        import win32com.client
        return ("pywin32", pythoncom, win32com.client)
    except ImportError:
        return ("ctypes", None, None)


class ComBackend:
    KIND = "com"

    def __init__(self):
        self._driver, self.pythoncom, self.win32com = _select_com_driver()
        self.client = None
        self.world = None
        self.avatar = None
        self._sink_events = []
        self._listener = None
        self._ids = {}
        self._room_boundaries = {}
        self._created = {}

    # -- lifecycle ---------------------------------------------------------

    def _create_client(self):
        if self._driver == "pywin32":
            self.pythoncom.CoInitialize()
            return self.win32com.Dispatch("VWSYSTEM.Client.1")
        return com_dispatch.dispatch("VWSYSTEM.Client.1")

    def connect(self, world=None, user="agent", password="", server=None,
                local_file=None, bootstrap=False, avatar=None):
        if self.client is not None:
            self.disconnect()
        self._sink_events.clear()
        try:
            self.client = self._create_client()
        except Exception as error:
            raise AgentError(
                f"CreateObject(VWSYSTEM.Client.1) failed: {error}; {HOW_TO}"
            ) from error
        try:  # restricted; create_world.vbs treats failure as non-fatal
            self.client.Initialize()
        except Exception:
            pass
        self._advise_sink()
        try:
            if local_file:
                self.world = self.client.ConnectLocal(local_file)
                if bootstrap:
                    self.bootstrap_modules()
            else:
                if not world:
                    raise AgentError("give world (and server=localhost) "
                                     "or local_file")
                url = f"{server or 'localhost'}/{world}"
                self.world = self.client.Connect(url)
            if user and not bootstrap:
                self.avatar = self.world.Connect(user, password)
                if avatar and self.avatar is not None:
                    try:
                        self.avatar.InitializeSpriteGraphics(
                            str(avatar), 0.0, 1.0, 0.0, 0.0, 0.0, 1.0
                        )
                    except Exception:
                        pass
            else:
                self.avatar = None
        except AgentError:
            self.disconnect()
            raise
        except Exception as error:
            self.disconnect()
            raise AgentError(f"connect/login failed: {error}") from error
        try:
            self.world.Synchronize()
        except Exception:
            pass
        room = None
        if self.avatar is not None:
            import time
            for _ in range(20):
                self.pump()
                try:
                    cont = self.avatar.Container
                    if cont is not None:
                        room = cont.Name
                        break
                except Exception:
                    pass
                time.sleep(0.1)
        return {
            "user": user,
            "world": world or local_file,
            "room": room,
            "com_driver": f"{self._driver}-{BITS}bit",
        }

    def bootstrap_modules(self):
        """Load standard Multimedia, Studio, and Foundation COM modules."""
        if self.world is None:
            raise AgentError("not connected to a world")
        for mod_name, prog_id, flags in (
            ("Multimedia", "VWSYSTEM.MultimediaEx.1", 3),
            ("Studio", "VWSTUDIO.StudioEx.1", 3),
            ("Foundation", "VWEXEMP.FoundationExemplars.1", 3),
        ):
            try:
                self.world.CreateCOMModule(mod_name, prog_id, flags)
            except Exception:
                pass
        for fn in (
            lambda: setattr(self.world.Global, "DirectoryServicePage", "http://localhost:7002/ds"),
            lambda: setattr(self.world.Global.DefaultAvatarExemplar, "IsAuthor", True),
            lambda: setattr(self.world.Global.DefaultAvatarExemplar, "IsWizard", True),
        ):
            try:
                fn()
            except Exception:
                pass

    def set_default_sprite(self, sprite_file: str):
        if self.world is None:
            return
        try:
            self.world.Global.DefaultSpriteFile = sprite_file
        except Exception:
            pass
        try:
            self.world.Global.DefaultAvatarExemplar.InitializeSpriteGraphics(
                sprite_file, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0
            )
        except Exception:
            pass

    def _receive_event(self, args, report_type=None):
        # Room.ReceiveWhisper sends formatted page text through VWR_PAGE (5).
        # Keep the original text rather than guessing names from punctuation.
        if report_type is None:
            event = _decode_tell(args)
        else:
            event = {"kind": "whisper" if report_type == 5 else "report", "text": str(args)}
        if event is not None:
            self._sink_events.append(event)

    def _advise_sink(self):
        if self._driver != "pywin32":
            try:
                from .client_site import TellListener
                self._listener = TellListener(self.client, self._receive_event)
            except Exception as error:
                self._sink_events.append({"kind": "report", "text": f"Chat unavailable: {error}"})
            return
        backend = self

        class Sink:
            def OnUserConnect(self, thing):
                backend._sink_events.append(
                    {"kind": "arrived", "who": _name(thing)})

            def OnUserDisconnect(self, thing):
                backend._sink_events.append(
                    {"kind": "left", "who": _name(thing)})

            def OnReport(self, text, kind=0):
                backend._receive_event(text, kind)

            def OnUIEvent(self, thing, name, arg=None):
                ev_name = str(name)
                if ev_name.lower() == "ontell" and arg is not None:
                    decoded = _decode_tell(arg)
                    if decoded is not None:
                        backend._sink_events.append(decoded)
                        return
                backend._sink_events.append(
                    {"kind": "uievent", "who": _name(thing), "event": ev_name})

        try:
            self._listener = self.win32com.WithEvents(self.client, Sink)
        except Exception:
            pass  # IUnknown sink; polling in Session still applies

    def disconnect(self):
        if self._listener is not None:
            try:
                self._listener.close()
            except Exception:
                pass
            self._listener = None
        self._created.clear()
        self.avatar = None
        w, c = self.world, self.client
        self.world = self.client = None
        try:
            if w is not None:
                try:
                    w.Disconnect()
                except Exception:
                    pass
                del w
        finally:
            if c is not None:
                try:
                    c.Disconnect()
                except Exception:
                    pass
                del c

    def pump(self):
        try:
            if self._driver == "pywin32":
                self.pythoncom.PumpWaitingMessages()
            else:
                com_dispatch.pump_messages()
        except Exception:
            pass

    def login_avatar(self, user="agent", password=""):
        if self.world is None:
            raise AgentError("not connected to a world")
        self.avatar = self.world.Connect(user, password)
        try:
            self.world.Synchronize()
        except Exception:
            pass
        return self.thing_info(self.avatar)

    def poll_events(self):
        events, self._sink_events = self._sink_events, []
        return events

    @property
    def echoes_speech(self):
        return self._driver == "ctypes" and self._listener is not None

    # -- object model --------------------------------------------------------

    def user(self):
        if self.avatar is None:
            raise AgentError("not logged in")
        return self.avatar

    def container(self, thing):
        try:
            return thing.Container
        except Exception:
            return None

    def contents(self, room):
        try:
            listing = room.Contents
            # IPropertyList.Thing is [restricted]. Its dispatchable indexed
            # getter returns the same IThing via a VARIANT.
            return [listing.Property(i) for i in range(int(listing.Count))]
        except Exception as error:
            raise AgentError(f"Contents failed: {error}") from error

    def portals(self, room):
        try:
            listing = self.get_property_raw(room, "Portals")
            return [listing.Property(i) for i in range(int(listing.Count))]
        except Exception:
            return []

    def room_boundaries(self, room):
        name = _name(room)
        if name and name in self._room_boundaries:
            return self._room_boundaries[name]
        return []

    def find(self, name):
        if name in self._created:
            return self._created[name]
        # World.ObjectByName is [restricted]. Look in the current room first.
        # An offline authoring session has no avatar, but does have a room list.
        current = self.container(self.avatar) if self.avatar is not None else None
        if current is not None:
            if _name(current) == name:
                return current
            thing = _safe(lambda: current.FindWithin(name, True))
            if thing is not None:
                return thing
        rooms = _safe(lambda: self.world.Global.Rooms)
        if rooms is None:
            return None
        for index in range(_safe(lambda: int(rooms.Count)) or 0):
            room = _safe(lambda: rooms.Property(index))
            if room is None:
                continue
            if _name(room) == name:
                return room
            if self.avatar is None:
                thing = _safe(lambda: room.FindWithin(name, True))
                if thing is not None:
                    return thing
        return None

    def _stable_id(self, thing):
        try:
            return int(thing.ID)
        except Exception:
            key = id(thing)
            return self._ids.setdefault(key, -len(self._ids) - 1)

    def thing_info(self, thing):
        if thing is None:
            return None
        info = {"id": self._stable_id(thing), "name": _name(thing),
                "type": _safe(lambda: str(thing.Type)),
                "description": _safe(lambda: str(thing.Description)) or ""}
        for key, probe in (("is_avatar", "IsAvatar"), ("is_room", "IsRoom")):
            try:
                info[key] = bool(getattr(self.world, probe)(thing))
            except Exception:
                info[key] = False
        if info.get("is_avatar"):
            # Disconnected avatars can remain as room contents. The runtime
            # removes their transient IsConnected property on logout.
            info["connected"] = bool(_safe(lambda: thing.IsConnected))
        pos = self.get_vector(thing, "Position")
        if pos is not None:
            info["position"] = pos
        direction = self.get_vector(thing, "Direction")
        if direction is not None:
            info["direction"] = direction
        return info

    # -- world authoring ------------------------------------------------------

    def create_room(self, name, description="", geometry="", default_position=None,
                    boundary=None, height_lower=0.0, height_upper=8.0, make_default=False):
        if self.world is None:
            raise AgentError("not connected to a world")
        room = self.world.CreateInstance(str(name), self.world.Exemplar("Room"))
        self._created[str(name)] = room
        if description:
            try:
                room.Description = str(description)
            except Exception:
                pass
        try:
            room.GeometryName = str(geometry or "")
        except Exception:
            pass
        if default_position and len(default_position) >= 3:
            try:
                self.set_vector(room, "DefaultAvatarPosition",
                                default_position[0], default_position[1], default_position[2])
            except Exception:
                pass
        if boundary and len(boundary) >= 3:
            try:
                b = self.world.Global.CreateBoundary()
                for vx, vz in boundary:
                    b.InsertVertexSafe(-1, float(vx), float(vz))
                b.HeightLower = float(height_lower)
                b.HeightUpper = float(height_upper)
                b.IsPassable = False
                bl = self.world.Global.CreateBoundaryList()
                bl.Add(b)
                room.BoundaryList = bl
                self._room_boundaries[str(name)] = [[(float(vx), float(vz)) for vx, vz in boundary]]
            except Exception:
                pass
        if make_default:
            try:
                self.world.Global.DefaultRoom = room
            except Exception:
                pass
        return self.thing_info(room)

    def create_thing(self, name, room_name=None, exemplar="Artifact", geometry="",
                     position=None, direction=None, description=""):
        if self.world is None:
            raise AgentError("not connected to a world")
        room = self.find(room_name) if room_name else (
            self.container(self.avatar) if self.avatar is not None else None
        )
        if room is None:
            raise AgentError(f"room {room_name!r} not found")
        thing = self.world.CreateInstance(str(name), self.world.Exemplar(str(exemplar)))
        self._created[str(name)] = thing
        thing.MoveInto(room)
        px, py, pz = (position or [0.0, 0.0, 0.0])[:3]
        dx, dy, dz = (direction or [0.0, 0.0, 1.0])[:3]
        geom = str(geometry or "")
        if geom:
            try:
                if geom.lower().endswith(".spr"):
                    thing.InitializeSpriteGraphics(
                        geom, float(px), float(py), float(pz), float(dx), float(dy), float(dz)
                    )
                else:
                    thing.InitializeGraphics(
                        geom, float(px), float(py), float(pz), float(dx), float(dy), float(dz)
                    )
            except Exception:
                thing.GeometryName = geom
                self.set_vector(thing, "Position", px, py, pz)
                self.set_vector(thing, "Direction", dx, dy, dz)
        else:
            try:
                self.set_vector(thing, "Position", px, py, pz)
                self.set_vector(thing, "Direction", dx, dy, dz)
            except Exception:
                pass
        if description:
            try:
                thing.Description = str(description)
            except Exception:
                pass
        return self.thing_info(thing)

    def create_portal(self, name, room_name=None, destination=None, geometry="",
                      position=None, direction=None, entry_point=None,
                      entry_orientation=None, entry_radius=1.5, description=""):
        info = self.create_thing(
            name=name, room_name=room_name, exemplar="Portal", geometry=geometry,
            position=position, direction=direction, description=description,
        )
        portal = self.find(name)
        if portal is not None:
            if entry_point and len(entry_point) >= 3:
                try:
                    self.set_vector(portal, "EntryPoint", *entry_point[:3])
                except Exception:
                    pass
            if entry_orientation and len(entry_orientation) >= 3:
                try:
                    self.set_vector(portal, "EntryOrientation", *entry_orientation[:3])
                except Exception:
                    pass
            try:
                portal.EntryRadius = float(entry_radius)
            except Exception:
                pass
            if destination:
                self.link_portal(name, destination)
        return info

    def link_portal(self, source_name, dest_name):
        src = self.find(source_name)
        dst = self.find(dest_name)
        if src is None:
            raise AgentError(f"portal {source_name!r} not found")
        if dst is None:
            raise AgentError(f"destination portal {dest_name!r} not found")
        try:
            src.SetDestinationByID(int(dst.ID))
            return
        except Exception:
            pass
        try:
            src.Destinations.Add(dst)
        except Exception as error:
            raise AgentError(f"linking portal {source_name!r} -> {dest_name!r} failed: {error}") from error

    def save_world(self):
        if self.world is None:
            raise AgentError("not connected to a world")
        self.world.SaveDatabase()
        return {"saved": True}

    # -- properties ------------------------------------------------------------

    def is_valid_property(self, thing, prop):
        try:
            return bool(thing.IsValidProperty(prop))
        except Exception:
            return hasattr(thing, prop)

    def get_property_raw(self, thing, prop):
        try:
            return thing.Property(prop)
        except Exception:
            return getattr(thing, prop)

    def get_property(self, thing, prop):
        value = self.get_property_raw(thing, prop)
        return self._jsonable(thing, prop, value)

    def set_property(self, thing, prop, value):
        if prop in ("Position", "Direction", "EntryPoint", "EntryOrientation", "DefaultAvatarPosition") \
                and isinstance(value, (list, tuple)):
            self.set_vector(thing, prop, *value)
            return
        try:
            setattr(thing, prop, value)
        except Exception as error:
            raise AgentError(f"set {prop} failed: {error}") from error

    def get_vector(self, thing, prop):
        try:
            vec = self.get_property_raw(thing, prop)
            return [float(vec.x), float(vec.y), float(vec.z)]
        except Exception:
            return None

    def set_vector(self, thing, prop, x, y, z):
        vec = self.get_property_raw(thing, prop)
        try:
            vec.set(float(x), float(y), float(z))
        except Exception:
            vec.x, vec.y, vec.z = float(x), float(y), float(z)

    def _jsonable(self, thing, prop, value):
        if prop in ("Position", "Direction", "EntryPoint", "EntryOrientation", "DefaultAvatarPosition"):
            vec = self.get_vector(thing, prop)
            if vec is not None:
                return vec
        if value is None or isinstance(value, (str, int, float, bool)):
            return value
        try:
            return {"thing": str(value.Name)}
        except Exception:
            pass
        try:
            return str(value.ToAscii())
        except Exception:
            return str(value)

    # -- verbs -------------------------------------------------------------------

    def invoke(self, thing, method, *args):
        try:
            if args:
                result = thing.InvokeMethod(method, *args)
            else:
                result = thing.InvokeMethod(method)
        except Exception:
            try:
                result = getattr(thing, method)(*args)
            except Exception as error:
                raise AgentError(f"{method} failed: {error}") from error
        if result is None or isinstance(result, (str, int, float, bool)):
            return result
        try:
            return {"thing": str(result.Name)}
        except Exception:
            return str(result)


def _decode_tell(prop_list):
    """Extract source/target/message from an OnTell IPropertyList if present."""
    # The real event is an indexed IPropertyList with a TellConstant at slot 3.
    # A directed Say also has a target, so only tcWhisper is private.
    try:
        source, targets, message, code = (prop_list.Property(i) for i in range(4))
        if isinstance(message, str) and isinstance(code, int):
            kind = {0: "said", 1: "action", 2: "thought", 3: "whisper", 4: "announcement",
                    5: "gesture", 6: "shout", 7: "report", 8: "action"}.get(code, "tell")
            event = {"kind": kind, "who": _name(source), "text": message}
            if targets is not None:
                target = _name(targets) or _safe(lambda: _name(targets.Property(0)))
                if target:
                    event["to"] = target
            return event
    except Exception:
        pass
    # Accommodate providers exposing event properties by name.
    try:
        vals = {}
        for key in ("source", "target", "message", "text", "type"):
            try:
                v = prop_list.Property(key)
                vals[key] = _name(v) or str(v) if v is not None else None
            except Exception:
                pass
        msg = vals.get("message") or vals.get("text")
        if msg is None:
            return None
        kind = "whisper" if vals.get("target") else "said"
        ev = {"kind": kind, "who": vals.get("source"), "text": str(msg)}
        if vals.get("target"):
            ev["to"] = vals["target"]
        return ev
    except Exception:
        return None


def _name(thing):
    try:
        return str(thing.Name)
    except Exception:
        return None


def _safe(fn):
    try:
        return fn()
    except Exception:
        return None
