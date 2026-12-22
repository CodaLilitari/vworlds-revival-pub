"""Session: be an avatar in a VWorlds world, presence.py-shaped.

All COM specifics live in the backend (combackend / fakeworld). This
class owns the agent-visible semantics, mirroring OpenVChat's
presence.Session: an event deque with a read cursor, look() assembling
people/nearby/portals from the current room, stepped walk_to(), and
plain-dict events {n, kind, time, ...}.

Verb mapping (see docs/agent-hooks.md for the inspected sources):
  connect  CreateObject("VWSYSTEM.Client.1") -> Initialize (best effort)
           -> ConnectLocal(file) or Connect("server/world")
           -> IWorld.Connect(user, password) -> Synchronize (best effort)
  say      avatar InvokeMethod("Say", text)        [IThingExemplar::Say]
  whisper  avatar InvokeMethod("Whisper", text, targetThing)
  emote    avatar InvokeMethod("SayGesture", text)    (Emote takes the name of
           a gesture before the text); gesture -> DoNamedGesture
           (never IAvatarExemplar::Gesture, which is not implemented)
  walk     stepped Position IVector writes; NO renderer collision
  go_to    avatar InvokeMethod("Teleport", room) for rooms
  portal   portal InvokeMethod("Transport", avatar)
  leave    IWorld.Disconnect() then IVWClient.Disconnect()
"""
import math
import threading
import time
from collections import deque

STEP_UNITS = 0.5        # max Position increment per walk step
STEP_SECONDS = 0.2      # host pacing between steps (tests set ~0)
CLOSE_TO = 1.5          # go_to(thing) stopping distance, as presence.py


class AgentError(Exception):
    """The world would not do that; the message goes back to the agent."""


class Session:
    def __init__(self, backend):
        self.backend = backend
        self.lock = threading.RLock()
        self._events = deque(maxlen=400)
        self._seq = 0
        self._read_upto = 0
        self._cond = threading.Condition(self.lock)
        self.connected = False
        self.user_name = None
        self.world_label = None
        self._known = {}          # room contents seen last look/poll: id -> info
        self._closed_error = None

    # -- events ------------------------------------------------------

    def _emit(self, kind, **fields):
        with self._cond:
            self._seq += 1
            event = {"n": self._seq, "kind": kind, "time": time.strftime("%H:%M:%S")}
            event.update(fields)
            self._events.append(event)
            self._cond.notify_all()
            return event

    def new_events(self):
        """Events since the last look/wait (consumes, like presence.py)."""
        with self.lock:
            fresh = [e for e in self._events if e["n"] > self._read_upto]
            if self._events:
                self._read_upto = self._events[-1]["n"]
            return fresh

    def events_since(self, n):
        with self.lock:
            return [e for e in self._events if e["n"] > n]

    def event_number(self):
        with self.lock:
            return self._seq

    def _poll(self):
        """Pull backend events in, and diff room contents for appeared/left."""
        for event in self.backend.poll_events():
            kind = event.pop("kind", "notice")
            self._emit(kind, **event)
        if not self.connected:
            return
        try:
            room = self.backend.container(self.backend.user())
            if room is None:
                return
            now = {}
            for thing in self.backend.contents(room):
                info = self.backend.thing_info(thing)
                if info and info.get("name") != self.user_name and info.get("connected", True):
                    now[info["id"]] = info
        except AgentError:
            return
        for ident, info in now.items():
            if ident not in self._known and self._known:
                self._emit("appeared", who=info.get("name"), thing=info)
            elif ident in self._known:
                old = self._known[ident].get("position")
                if old != info.get("position") and info.get("is_avatar"):
                    self._emit("moved", who=info.get("name"),
                               at=info.get("position"))
        for ident, info in self._known.items():
            if ident not in now:
                self._emit("left", who=info.get("name"))
        self._known = now

    def wait(self, seconds=10):
        """Block (pumping COM) until a new event or timeout; drain it."""
        deadline = time.monotonic() + max(0.0, float(seconds))
        start = self.event_number()
        while True:
            self.backend.pump()
            self._poll()
            fresh = self.events_since(max(start, self._read_upto))
            fresh = [e for e in fresh if e["n"] > self._read_upto]
            if fresh:
                self._read_upto = fresh[-1]["n"]
                return fresh
            if time.monotonic() >= deadline:
                return []
            with self._cond:
                self._cond.wait(timeout=min(0.05, deadline - time.monotonic()))

    # -- connection ----------------------------------------------------

    def connect(self, world=None, user="agent", password="", server=None,
                local_file=None, bootstrap=False, avatar=None):
        try:
            info = self.backend.connect(world=world, user=user,
                                        password=password, server=server,
                                        local_file=local_file,
                                        bootstrap=bootstrap,
                                        avatar=avatar)
        except AgentError:
            raise
        except Exception as error:
            raise AgentError(f"could not connect: {error}") from error
        self.connected = True
        self.user_name = info.get("user") or user
        self.world_label = info.get("world") or world or local_file
        self._known = {}
        self._poll()
        self._emit("joined", who=self.user_name, world=self.world_label,
                   room=info.get("room"))
        status = self.status()
        status.update(info)
        return status

    def _require(self):
        if self._closed_error:
            raise AgentError(self._closed_error)
        if not self.connected:
            raise AgentError("not connected: vworlds_connect first")

    def status(self):
        out = {"connected": self.connected, "user": self.user_name,
               "world": self.world_label, "backend": self.backend.KIND}
        if self.connected:
            try:
                me = self.backend.thing_info(self.backend.user())
                room = self.backend.container(self.backend.user())
                out["me"] = me
                out["room"] = (self.backend.thing_info(room) or {}).get("name") \
                    if room is not None else None
            except AgentError as error:
                out["status_error"] = str(error)
        return out

    def leave(self):
        self._require()
        try:
            self.backend.disconnect()
        finally:
            self.connected = False
            self._closed_error = "session left the world; vworlds_connect again"
            self._emit("disconnected", who=self.user_name)
        return {"left": True, "user": self.user_name, "world": self.world_label}

    def close(self):
        if self.connected:
            try:
                self.leave()
            except AgentError:
                pass

    # -- perception ------------------------------------------------------

    def look(self):
        self._require()
        self._poll()
        me_thing = self.backend.user()
        me = self.backend.thing_info(me_thing)
        room = self.backend.container(me_thing)
        people, nearby, portals = [], [], []
        my_pos = (me or {}).get("position") or [0.0, 0.0, 0.0]
        if room is not None:
            for thing in self.backend.contents(room):
                info = self.backend.thing_info(thing)
                if not info or info.get("name") == self.user_name or not info.get("connected", True):
                    continue
                pos = info.get("position")
                if pos:
                    dx, dz = pos[0] - my_pos[0], pos[2] - my_pos[2]
                    info["distance"] = round(math.hypot(dx, dz), 2)
                    # compass bearing the bridge computes itself: 0=north(+z)
                    info["bearing"] = round(
                        (math.degrees(math.atan2(dx, dz)) + 360) % 360)
                (people if info.get("is_avatar") else nearby).append(info)
            for portal in self.backend.portals(room):
                info = self.backend.thing_info(portal)
                if info:
                    portals.append(info)
        room_info = self.backend.thing_info(room) if room is not None else None
        return {"me": me, "room": room_info, "people": people,
                "nearby": nearby, "portals": portals,
                "events": self.new_events()}

    # -- speech -----------------------------------------------------------

    def say(self, text):
        self._require()
        self.backend.invoke(self.backend.user(), "Say", str(text))
        self._emit("said", who=self.user_name, text=str(text))
        return {"said": str(text)}

    def whisper(self, who, text):
        self._require()
        target = self._resolve(who)
        self.backend.invoke(self.backend.user(), "Whisper", str(text), target)
        self._emit("whispered", who=self.user_name, to=who, text=str(text))
        return {"whispered_to": who, "text": str(text)}

    def emote(self, text):
        self._require()
        self.backend.invoke(self.backend.user(), "SayGesture", str(text))
        self._emit("action", who=self.user_name, text=str(text))
        return {"emoted": str(text)}

    def gesture(self, name):
        self._require()
        # DoNamedGesture, not IAvatarExemplar::Gesture (not implemented).
        self.backend.invoke(self.backend.user(), "DoNamedGesture", str(name))
        self._emit("gesture", who=self.user_name, gesture=str(name))
        return {"gesture": str(name)}

    # -- movement ----------------------------------------------------------

    def _resolve(self, name):
        thing = self.backend.find(name)
        if thing is None:
            raise AgentError(f"nothing this client knows is called {name!r} "
                             "(only replicated objects can be resolved)")
        return thing

    def face(self, dx, dz):
        self._require()
        norm = math.hypot(dx, dz)
        if norm == 0:
            raise AgentError("face needs a non-zero direction")
        # Direction is an IVector; keep y from the current facing.
        cur = self.backend.get_vector(self.backend.user(), "Direction") \
            or [0.0, 0.0, 1.0]
        self.backend.set_vector(self.backend.user(), "Direction",
                                dx / norm, cur[1], dz / norm)
        return {"facing": [round(dx / norm, 3), cur[1], round(dz / norm, 3)]}

    def walk_to(self, x, z, y=None):
        """Stepped Position writes. Honest v1: no renderer collision;
        room changes go through go_to/portal, never across containers."""
        self._require()
        me = self.backend.user()
        pos = self.backend.get_vector(me, "Position")
        if pos is None:
            raise AgentError("avatar has no Position vector to move")
        tx, tz = float(x), float(z)
        ty = float(y) if y is not None else pos[1]
        steps = 0
        while True:
            dx, dy, dz = tx - pos[0], ty - pos[1], tz - pos[2]
            dist = math.sqrt(dx * dx + dy * dy + dz * dz)
            if dist < 1e-9:
                break
            if dist > STEP_UNITS:
                scale = STEP_UNITS / dist
                dx, dy, dz = dx * scale, dy * scale, dz * scale
            self.face(dx, dz) if (dx or dz) else None
            pos = [pos[0] + dx, pos[1] + dy, pos[2] + dz]
            self.backend.set_vector(me, "Position", *pos)
            steps += 1
            self.backend.pump()
            if STEP_SECONDS:
                time.sleep(STEP_SECONDS)
        readback = self.backend.get_vector(me, "Position")
        return {"at": readback, "steps": steps, "collision": "none (v1)"}

    def go_to(self, name):
        self._require()
        target = self._resolve(name)
        info = self.backend.thing_info(target) or {}
        if info.get("is_room"):
            self.backend.invoke(self.backend.user(), "Teleport", target)
            self.backend.settle()
            self._known = {}
            self._poll()
            return {**self.status(), "via": "Teleport"}
        pos = info.get("position")
        if not pos:
            raise AgentError(f"{name!r} has no Position to walk to")
        me = (self.backend.thing_info(self.backend.user()) or {}).get("position") \
            or [0.0, 0.0, 0.0]
        dx, dz = me[0] - pos[0], me[2] - pos[2]
        dist = math.hypot(dx, dz)
        if dist > CLOSE_TO:
            stop = [pos[0] + dx / dist * CLOSE_TO,
                    pos[2] + dz / dist * CLOSE_TO]
            walked = self.walk_to(stop[0], stop[1], y=pos[1])
        else:
            walked = {"at": me, "steps": 0}
        self.face(pos[0] - walked["at"][0], pos[2] - walked["at"][2]) \
            if walked.get("at") else None
        return {**self.status(), "walked": walked, "target": info}

    def use_portal(self, name):
        self._require()
        portal = self._resolve(name)
        before = self.status().get("room")
        self.backend.invoke(portal, "Transport", self.backend.user())
        self.backend.settle()
        self._known = {}
        self._poll()
        after = self.status()
        return {**after, "portal": name, "from_room": before}

    # -- properties / generic invoke ----------------------------------------

    def get_property(self, thing_name, prop):
        self._require()
        thing = self.backend.user() if thing_name in (None, "", "me") \
            else self._resolve(thing_name)
        if not self.backend.is_valid_property(thing, prop):
            raise AgentError(f"{thing_name or 'me'} has no property {prop!r}")
        return {"thing": thing_name or self.user_name, "property": prop,
                "value": self.backend.get_property(thing, prop)}

    def set_property(self, thing_name, prop, value):
        self._require()
        thing = self.backend.user() if thing_name in (None, "", "me") \
            else self._resolve(thing_name)
        if not self.backend.is_valid_property(thing, prop):
            raise AgentError(f"{thing_name or 'me'} has no property {prop!r}")
        self.backend.set_property(thing, prop, value)
        return {"thing": thing_name or self.user_name, "property": prop,
                "value": self.backend.get_property(thing, prop)}

    DENIED_METHODS = {"makehost", "unmakehost", "logoff", "destroyobject",
                      "destroy", "expel", "shutdown", "terminate"}

    def invoke(self, thing_name, method, args=None):
        self._require()
        if str(method).lower() in self.DENIED_METHODS:
            raise AgentError(f"{method} is not offered to agents")
        thing = self.backend.user() if thing_name in (None, "", "me") \
            else self._resolve(thing_name)
        result = self.backend.invoke(thing, str(method), *(args or []))
        return {"thing": thing_name or self.user_name, "method": str(method),
                "result": result}

    # -- map & world authoring -----------------------------------------------

    def room_map(self, size=512):
        from . import mapview
        data = self.look()
        room = self.backend.container(self.backend.user())
        bounds = self.backend.room_boundaries(room) if (
            room is not None and hasattr(self.backend, "room_boundaries")
        ) else []
        png_bytes, meta = mapview.render_room_map(data, boundaries=bounds, size=size)
        return png_bytes, {**meta, "room": (data.get("room") or {}).get("name")}

    def create_room(self, name, description="", geometry="", default_position=None,
                    boundary=None, height_lower=0.0, height_upper=8.0, make_default=False):
        self._require()
        return self.backend.create_room(
            name=name, description=description, geometry=geometry,
            default_position=default_position, boundary=boundary,
            height_lower=height_lower, height_upper=height_upper,
            make_default=make_default,
        )

    def create_thing(self, name, room=None, exemplar="Artifact", geometry="",
                     position=None, direction=None, description=""):
        self._require()
        return self.backend.create_thing(
            name=name, room_name=room, exemplar=exemplar, geometry=geometry,
            position=position, direction=direction, description=description,
        )

    def create_portal(self, name, room=None, destination=None, geometry="",
                      position=None, direction=None, entry_point=None,
                      entry_orientation=None, entry_radius=1.5, description=""):
        self._require()
        return self.backend.create_portal(
            name=name, room_name=room, destination=destination, geometry=geometry,
            position=position, direction=direction, entry_point=entry_point,
            entry_orientation=entry_orientation, entry_radius=entry_radius,
            description=description,
        )

    def save_world(self):
        self._require()
        return self.backend.save_world()
