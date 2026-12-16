"""The vworlds_* tools: OpenVChat's vchat_* presence, for VWorlds.

Sessions live in this process (PresenceManager shape, as OpenVChat's
tools.py): the session argument is optional while exactly one live
session exists, a second walk on a walking session is refused, and a
left session stays as a tombstone that says to connect again. Backend
choice: fake=true per connect, VWORLDS_AGENT_FAKE=1, or the server's
--fake flag; otherwise the real COM backend.
"""
import json
import os
import threading
import uuid

from .server import ToolError
from .session import AgentError, Session


def _result(text, data=None):
    content = [{"type": "text", "text": text}]
    out = {"content": content}
    if data is not None:
        content.append({"type": "text",
                        "text": json.dumps(data, ensure_ascii=False)})
        out["structuredContent"] = data if isinstance(data, dict) \
            else {"items": data}
    return out


class _Move:
    def __init__(self):
        self.lock = threading.Lock()


class Manager:
    def __init__(self, force_fake=False, fake_state=None):
        self.force_fake = force_fake or \
            os.environ.get("VWORLDS_AGENT_FAKE") == "1"
        self.fake_state = fake_state      # shared by every fake session
        self.sessions = {}                # id -> (Session, _Move)
        self.lock = threading.Lock()

    def connect(self, fake=None, **kwargs):
        use_fake = self.force_fake if fake is None else bool(fake)
        if use_fake:
            from .fakeworld import FakeBackend, FakeWorldState
            if self.fake_state is None:
                self.fake_state = FakeWorldState(
                    name=kwargs.get("world") or "FakeWorld")
            backend = FakeBackend(self.fake_state)
        else:
            from .combackend import ComBackend
            backend = ComBackend()
        session = Session(backend)
        status = session.connect(**kwargs)
        ident = uuid.uuid4().hex[:12]
        with self.lock:
            self.sessions[ident] = (session, _Move())
        return ident, status

    def get(self, session_id=None):
        with self.lock:
            if session_id:
                found = self.sessions.get(session_id)
                if found is None:
                    raise ToolError(
                        f"no session {session_id}; live: "
                        f"{sorted(self.sessions) or 'none'}")
                return session_id, found[0], found[1]
            live = [(k, v) for k, v in self.sessions.items()
                    if v[0].connected]
            if len(live) == 1:
                return live[0][0], live[0][1][0], live[0][1][1]
            if not live:
                raise ToolError("no live session: vworlds_connect first")
            raise ToolError("several sessions; say which: "
                            + ", ".join(k for k, _ in live))

    def close_all(self):
        with self.lock:
            sessions = [s for s, _ in self.sessions.values()]
            self.sessions.clear()
        for session in sessions:
            session.close()

    def count(self):
        with self.lock:
            return sum(1 for s, _ in self.sessions.values() if s.connected)


MANAGER = Manager()


def _guard(fn):
    try:
        return fn()
    except AgentError as error:
        raise ToolError(str(error)) from error
    except (OSError, ValueError) as error:
        raise ToolError(str(error)) from error


def _tool(name, title, description, properties, run, required=(),
          read_only=False, idempotent=None):
    return {
        "name": name, "title": title, "description": description,
        "inputSchema": {"type": "object", "properties": properties,
                        "required": list(required),
                        "additionalProperties": False},
        "annotations": {"title": title, "readOnlyHint": read_only,
                        "destructiveHint": False,
                        "idempotentHint": (not read_only) if idempotent
                        is None else idempotent,
                        "openWorldHint": True},
        "run": run}


S = {"session": {"type": "string",
                 "description": "session id from vworlds_connect "
                                "(optional with one live session)"}}
STR = {"type": "string"}
NUM = {"type": "number"}


def _connect(manager, world=None, user="agent", password="", server=None,
             local_file=None, fake=None):
    ident, status = _guard(lambda: manager.connect(
        fake=fake, world=world, user=user, password=password,
        server=server, local_file=local_file))
    data = {"session": ident, **status}
    where = status.get("room") or "?"
    return _result(f"Connected as {user} to "
                   f"{status.get('world')} (room {where}, "
                   f"backend {status.get('backend')}).", data)


def _one(manager, session, fn, move=False):
    _, sess, mover = manager.get(session)
    if move:
        if not mover.lock.acquire(blocking=False):
            raise ToolError("that session is already walking")
        try:
            return _guard(lambda: fn(sess))
        finally:
            mover.lock.release()
    return _guard(lambda: fn(sess))


def make_tools(manager=MANAGER):
    def look(session=None):
        data = _one(manager, session, lambda s: s.look())
        room = (data.get("room") or {}).get("name", "?")
        who = ", ".join(p["name"] for p in data["people"]) or "nobody else"
        return _result(f"In {room}: {who}. "
                       f"{len(data['nearby'])} thing(s), "
                       f"{len(data['portals'])} portal(s).", data)

    def wait(session=None, seconds=10):
        seconds = min(max(float(seconds), 0.0), 30.0)
        events = _one(manager, session, lambda s: s.wait(seconds))
        return _result(f"{len(events)} event(s).",
                       {"events": events})

    def leave(session=None):
        data = _one(manager, session, lambda s: s.leave())
        return _result(f"Left {data.get('world')}.", data)

    tools = [
        _tool("vworlds_connect", "Connect to a VWorlds world",
              "Log an avatar in: ConnectLocal(local_file) or "
              "Connect(server/world), then World.Connect(user). "
              "fake=true (or --fake) uses the in-memory dry-run world. "
              "Real worlds need 32-bit Python + pywin32 + a registered "
              "build; never a public server by default.",
              {"world": STR, "user": STR, "password": STR,
               "server": STR, "local_file": STR,
               "fake": {"type": "boolean"}},
              lambda **kw: _connect(manager, **kw)),
        _tool("vworlds_status", "Session status",
              "Who/where this session is, and its backend.",
              dict(S), lambda session=None: _result(
                  "Status.", _one(manager, session, lambda s: s.status())),
              read_only=True),
        _tool("vworlds_look", "Look around",
              "Room, people (distance/bearing), nearby things, portals, "
              "and events since the last look/wait. Built from the room "
              "Contents this client has actually been sent.",
              dict(S), look, read_only=True, idempotent=False),
        _tool("vworlds_say", "Say something",
              "Avatar Say (IThingExemplar::Say) to the room.",
              {**S, "text": STR},
              lambda session=None, text="": _result(
                  "Said.", _one(manager, session, lambda s: s.say(text))),
              required=("text",), idempotent=False),
        _tool("vworlds_whisper", "Whisper to someone",
              "Avatar Whisper(text, target); target resolved by name.",
              {**S, "who": STR, "text": STR},
              lambda session=None, who="", text="": _result(
                  "Whispered.",
                  _one(manager, session, lambda s: s.whisper(who, text))),
              required=("who", "text"), idempotent=False),
        _tool("vworlds_emote", "Emote",
              "Avatar Emote(text).",
              {**S, "text": STR},
              lambda session=None, text="": _result(
                  "Emoted.", _one(manager, session, lambda s: s.emote(text))),
              required=("text",), idempotent=False),
        _tool("vworlds_gesture", "Do a named gesture",
              "DoNamedGesture(name). Not IAvatarExemplar::Gesture, "
              "which the system module leaves unimplemented.",
              {**S, "gesture": STR},
              lambda session=None, gesture="": _result(
                  "Gestured.",
                  _one(manager, session, lambda s: s.gesture(gesture))),
              required=("gesture",), idempotent=False),
        _tool("vworlds_face", "Face a direction",
              "Set the avatar Direction vector toward (dx, dz).",
              {**S, "dx": NUM, "dz": NUM},
              lambda session=None, dx=0, dz=0: _result(
                  "Facing.",
                  _one(manager, session, lambda s: s.face(dx, dz))),
              required=("dx", "dz")),
        _tool("vworlds_walk", "Walk to a position",
              "Stepped Position writes toward (x, z) (y kept unless "
              "given). V1 honesty: no renderer collision; use "
              "vworlds_go_to / vworlds_portal to change rooms.",
              {**S, "x": NUM, "z": NUM, "y": NUM},
              lambda session=None, x=0, z=0, y=None: _result(
                  "Walked.", _one(manager, session,
                                   lambda s: s.walk_to(x, z, y), move=True)),
              required=("x", "z")),
        _tool("vworlds_go_to", "Go to a room or thing",
              "Rooms: avatar Teleport(room). Things: walk to beside it "
              "and face it.",
              {**S, "name": STR},
              lambda session=None, name="": _result(
                  "There.", _one(manager, session,
                                  lambda s: s.go_to(name), move=True)),
              required=("name",)),
        _tool("vworlds_portal", "Use a portal",
              "portal Transport(avatar); re-reads room afterwards "
              "(inter-world portals may reconnect).",
              {**S, "name": STR},
              lambda session=None, name="": _result(
                  "Through.", _one(manager, session,
                                    lambda s: s.use_portal(name))),
              required=("name",)),
        _tool("vworlds_get_property", "Read a property",
              "Property(prop) on a thing ('me' or omitted thing = own "
              "avatar). Vectors come back as [x, y, z].",
              {**S, "thing": STR, "property": STR},
              lambda session=None, thing=None, property="": _result(
                  "Read.", _one(manager, session,
                                 lambda s: s.get_property(thing, property))),
              required=("property",), read_only=True),
        _tool("vworlds_set_property", "Write a property",
              "Set Property(prop) where permissions allow; a refusal "
              "comes back as the tool error. Position/Direction take "
              "[x, y, z].",
              {**S, "thing": STR, "property": STR, "value": {}},
              lambda session=None, thing=None, property="", value=None:
              _result("Written.", _one(
                  manager, session,
                  lambda s: s.set_property(thing, property, value))),
              required=("property", "value")),
        _tool("vworlds_invoke", "Invoke a method (escape hatch)",
              "InvokeMethod(method, args) on a thing, minus a denylist "
              "(MakeHost/LogOff/Destroy/...). World security applies.",
              {**S, "thing": STR, "method": STR,
               "args": {"type": "array"}},
              lambda session=None, thing=None, method="", args=None:
              _result("Invoked.", _one(
                  manager, session,
                  lambda s: s.invoke(thing, method, args))),
              required=("method",), idempotent=False),
        _tool("vworlds_wait", "Wait for events",
              "Block up to seconds (0-30) for arrived/left/said/moved "
              "events; quiet is an empty list, not an error.",
              {**S, "seconds": NUM}, wait,
              read_only=True, idempotent=False),
        _tool("vworlds_leave", "Leave the world",
              "World.Disconnect() then Client.Disconnect().",
              dict(S), leave),
    ]
    return tools


TOOLS = make_tools()
