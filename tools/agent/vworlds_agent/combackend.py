"""The real backend: late-bound COM over VWSYSTEM.Client.1.

Requires 32-bit Python + pywin32 + a registered VWorlds build
(install.bat as Administrator). A 64-bit host cannot load these Win32
in-process servers; then this module is the exact error you get, and
the cscript driver (scripts/agent_smoke.vbs) is the fallback proof.

Call shapes mirror the in-tree scripts, which are the inspected
evidence for every line: create_world.vbs (CreateObject, Initialize
best-effort, ConnectLocal, MoveInto, Position.X), test_persistence.vbs
(Connect("localhost/World"), World.Connect login), test_connect3.scr
(User.Container.Name, dynamic obj.Description). Property access tries
explicit Property(name) first (propget DISPID 103, vwprop.idl) and
falls back to the dynamic dispatch member the scripts use.

Events: IVWClientSite is a plain IUnknown sink (vwclient.idl), not a
dispinterface, so pywin32 WithEvents normally cannot advise it; the
attempt is made and failures are silent by design. Until a live
two-client check proves Tell text reaches a client sink, speech from
others is NOT promised on this backend: Session synthesizes
appeared/left/moved by polling room Contents, and poll_events returns
whatever the sink collected (usually nothing yet). See docs/agent-hooks.md.
"""
import struct

from .session import AgentError

HOW_TO = ("real VWorlds needs 32-bit Python with pywin32 and a registered "
          "build (install.bat as Administrator); this host is "
          f"{struct.calcsize('P') * 8}-bit")


def _win32com():
    try:
        import pythoncom
        import win32com.client
        return pythoncom, win32com.client
    except ImportError as error:
        raise AgentError(f"{HOW_TO}; pywin32 missing: {error}") from error


class ComBackend:
    KIND = "com"

    def __init__(self):
        self.pythoncom, self.win32com = _win32com()
        if struct.calcsize("P") * 8 != 32:
            raise AgentError(HOW_TO + "; use a 32-bit interpreter "
                             "(or the --fake dry run / cscript smoke)")
        self.client = None
        self.world = None
        self.avatar = None
        self._sink_events = []
        self._ids = {}

    # -- lifecycle ---------------------------------------------------------

    def connect(self, world=None, user="agent", password="", server=None,
                local_file=None):
        self.pythoncom.CoInitialize()
        try:
            self.client = self.win32com.Dispatch("VWSYSTEM.Client.1")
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
            else:
                if not world:
                    raise AgentError("give world (and server=localhost) "
                                     "or local_file")
                url = f"{server or 'localhost'}/{world}"
                self.world = self.client.Connect(url)
            self.avatar = self.world.Connect(user, password)
        except AgentError:
            raise
        except Exception as error:
            raise AgentError(f"connect/login failed: {error}") from error
        try:
            self.world.Synchronize()
        except Exception:
            pass
        room = None
        try:
            room = self.avatar.Container.Name
        except Exception:
            pass
        return {"user": user, "world": world or local_file, "room": room}

    def _advise_sink(self):
        backend = self

        class Sink:
            def OnUserConnect(self, thing):
                backend._sink_events.append(
                    {"kind": "arrived", "who": _name(thing)})

            def OnUserDisconnect(self, thing):
                backend._sink_events.append(
                    {"kind": "left", "who": _name(thing)})

            def OnReport(self, text, kind=0):
                backend._sink_events.append(
                    {"kind": "report", "text": str(text)})

            def OnUIEvent(self, thing, name, arg=None):
                backend._sink_events.append(
                    {"kind": "uievent", "who": _name(thing),
                     "event": str(name)})

        try:
            self.win32com.WithEvents(self.client, Sink)
        except Exception:
            pass  # IUnknown sink; polling in Session still applies

    def disconnect(self):
        try:
            if self.world is not None:
                self.world.Disconnect()
        finally:
            try:
                if self.client is not None:
                    self.client.Disconnect()
            finally:
                self.avatar = self.world = self.client = None

    def pump(self):
        try:
            self.pythoncom.PumpWaitingMessages()
        except Exception:
            pass

    def poll_events(self):
        events, self._sink_events = self._sink_events, []
        return events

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
        # IPropertyList: Count + indexed Thing(i) (vwprop.idl).
        try:
            listing = room.Contents
            return [listing.Thing(i) for i in range(int(listing.Count))]
        except Exception as error:
            raise AgentError(f"Contents failed: {error}") from error

    def portals(self, room):
        try:
            listing = self.get_property_raw(room, "Portals")
            return [listing.Thing(i) for i in range(int(listing.Count))]
        except Exception:
            return []

    def find(self, name):
        for attempt in ("world", "within"):
            try:
                if attempt == "world":
                    thing = self.world.ObjectByName(name)
                else:
                    room = self.container(self.avatar)
                    thing = room.FindWithin(name, True) if room else None
                if thing is not None:
                    return thing
            except Exception:
                continue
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
        pos = self.get_vector(thing, "Position")
        if pos is not None:
            info["position"] = pos
        return info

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
        # Scripts set dynamic members (obj.Description = ...); vectors go
        # through the IVector setter so lists stay meaningful.
        if prop in ("Position", "Direction") and isinstance(value, (list, tuple)):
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
        if prop in ("Position", "Direction"):
            vec = self.get_vector(thing, prop)
            if vec is not None:
                return vec
        if value is None or isinstance(value, (str, int, float, bool)):
            return value
        try:  # another IObjectProperty: name it, or stringify via ToAscii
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
            try:  # late-bound fallback: user.Say "hi" shape from Chat.vbs
                result = getattr(thing, method)(*args)
            except Exception as error:
                raise AgentError(f"{method} failed: {error}") from error
        if result is None or isinstance(result, (str, int, float, bool)):
            return result
        try:
            return {"thing": str(result.Name)}
        except Exception:
            return str(result)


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
