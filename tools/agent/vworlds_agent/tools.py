"""The vworlds_* MCP tools: presence, mapping, X-mesh/sprite generation, and world authoring.

Sessions live in this process: the session argument is optional while exactly
one live session exists, a second walk on a walking session is refused, and a
left session stays as a tombstone that says to connect again. Backend choice:
fake=true per connect, VWORLDS_AGENT_FAKE=1, or the server's --fake flag;
otherwise the real Windows COM backend (64-bit or 32-bit).
"""
import base64
import json
import os
import queue
import threading
import time
import uuid
from concurrent.futures import Future

from . import spritegen, worldbuilder, xmesh
from .server import ToolError
from .session import AgentError, Session


def _result(text, data=None, images=None):
    content = [{"type": "text", "text": text}]
    for img_bytes in (images or ()):
        content.append({
            "type": "image",
            "data": base64.b64encode(img_bytes).decode("ascii"),
            "mimeType": "image/png",
        })
    out = {"content": content}
    if data is not None:
        content.append({"type": "text",
                        "text": json.dumps(data, ensure_ascii=False)})
        out["structuredContent"] = data if isinstance(data, dict) \
            else {"items": data}
    return out


class _Live:
    """A session and the thread that it lives on.

    A COM client belongs to the thread that made it, and it only hears its world while that thread takes its
    messages. So every call is made there, whichever thread the request came on, and it goes on listening in between.
    """

    def __init__(self, make_backend):
        self.walking = threading.Lock()
        self.session = None
        self._calls = queue.Queue()
        threading.Thread(target=self._run, daemon=True).start()
        self.session = self.run(lambda: Session(make_backend()))

    def _run(self):
        while True:
            try:
                call = self._calls.get(timeout=0.05)
            except queue.Empty:
                if self.session is not None and self.session.connected:
                    self.session.backend.pump()
                continue
            if call is None:
                return
            fn, answer = call
            try:
                answer.set_result(fn())
            except BaseException as error:
                answer.set_exception(error)

    def run(self, fn):
        answer = Future()
        self._calls.put((fn, answer))
        return answer.result()

    def close(self):
        if self.session is not None:
            self.run(self.session.close)
        self._calls.put(None)


class Manager:
    def __init__(self, force_fake=False, fake_state=None):
        self.force_fake = force_fake or \
            os.environ.get("VWORLDS_AGENT_FAKE") == "1"
        self.fake_state = fake_state      # shared by every fake session
        self.sessions = {}                # id -> _Live
        self.lock = threading.Lock()

    def connect(self, fake=None, **kwargs):
        use_fake = self.force_fake if fake is None else bool(fake)
        if use_fake:
            from .fakeworld import FakeBackend, FakeWorldState
            if self.fake_state is None:
                self.fake_state = FakeWorldState(
                    name=kwargs.get("world") or "FakeWorld")
            live = _Live(lambda: FakeBackend(self.fake_state))
        else:
            from .combackend import ComBackend
            live = _Live(ComBackend)
        try:
            status = live.run(lambda: live.session.connect(**kwargs))
        except Exception:
            live.close()
            raise
        ident = uuid.uuid4().hex[:12]
        with self.lock:
            self.sessions[ident] = live
        return ident, status

    def get(self, session_id=None):
        with self.lock:
            if session_id:
                found = self.sessions.get(session_id)
                if found is None:
                    raise ToolError(
                        f"no session {session_id}; live: "
                        f"{sorted(self.sessions) or 'none'}")
                return found
            live = [(k, v) for k, v in self.sessions.items()
                    if v.session.connected]
            if len(live) == 1:
                return live[0][1]
            if not live:
                raise ToolError("no live session: vworlds_connect first")
            raise ToolError("several sessions; say which: "
                            + ", ".join(k for k, _ in live))

    def close_all(self):
        with self.lock:
            sessions = list(self.sessions.values())
            self.sessions.clear()
        for live in sessions:
            live.close()

    def count(self):
        with self.lock:
            return sum(1 for live in self.sessions.values() if live.session.connected)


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
BOOL = {"type": "boolean"}
VEC3 = {"type": "array", "items": NUM, "minItems": 3, "maxItems": 3}


def _connect(manager, world=None, user="agent", password="", server=None,
             local_file=None, fake=None, bootstrap=False, avatar=None):
    ident, status = _guard(lambda: manager.connect(
        fake=fake, world=world, user=user, password=password,
        server=server, local_file=local_file, bootstrap=bool(bootstrap),
        avatar=avatar))
    data = {"session": ident, **status}
    where = status.get("room") or "?"
    return _result(f"Connected as {user} to "
                   f"{status.get('world')} (room {where}, "
                   f"backend {status.get('backend')}).", data)


def _one(manager, session, fn, move=False):
    live = manager.get(session)
    if move and not live.walking.acquire(blocking=False):
        raise ToolError("that session is already walking")
    try:
        return _guard(lambda: live.run(lambda: fn(live.session)))
    finally:
        if move:
            live.walking.release()


def make_tools(manager=MANAGER):
    def look(session=None, map=False, map_size=512):
        def _do(s):
            data = s.look()
            imgs = []
            if map:
                png, meta = s.room_map(size=int(map_size))
                imgs.append(png)
                data["map"] = meta
            return data, imgs
        data, imgs = _one(manager, session, _do)
        room = (data.get("room") or {}).get("name", "?")
        who = ", ".join(p["name"] for p in data["people"]) or "nobody else"
        return _result(f"In {room}: {who}. "
                       f"{len(data['nearby'])} thing(s), "
                       f"{len(data['portals'])} portal(s).", data, images=imgs)

    def room_map(session=None, size=512, save_to=None):
        png, meta = _one(manager, session, lambda s: s.room_map(size=int(size)))
        if save_to:
            out_path = os.path.abspath(os.path.expanduser(str(save_to)))
            parent = os.path.dirname(out_path)
            if parent:
                os.makedirs(parent, exist_ok=True)
            with open(out_path, "wb") as fh:
                fh.write(png)
            meta["saved_to"] = out_path
        return _result(f"Top-down map of {meta.get('room') or 'room'} ({meta['size']}x{meta['size']}).",
                       meta, images=[png])

    def wait(session=None, seconds=10):
        # In short looks, so that the session can do something else meanwhile.
        deadline = time.monotonic() + min(max(float(seconds), 0.0), 30.0)
        while True:
            events = _one(manager, session, lambda s: s.wait(0))
            left = deadline - time.monotonic()
            if events or left <= 0:
                return _result(f"{len(events)} event(s).", {"events": events})
            time.sleep(min(0.2, left))

    def leave(session=None):
        data = _one(manager, session, lambda s: s.leave())
        return _result(f"Left {data.get('world')}.", data)

    def make_xmesh(kind, out, name=None, texture_pattern=None, texture_file=None,
                   params=None, overwrite=False):
        out_path = os.path.abspath(os.path.expanduser(str(out)))
        if os.path.exists(out_path) and not overwrite:
            raise ToolError(f"{out_path} exists; pass overwrite=true to replace")
        tex_written = None
        kw = dict(params or {})
        if name:
            kw["name"] = str(name)
        if texture_pattern:
            tf = texture_file or (os.path.splitext(os.path.basename(out_path))[0] + ".bmp")
            tex_path = os.path.join(os.path.dirname(out_path), tf)
            tex_written = _guard(lambda: xmesh.generate_bmp_texture(str(texture_pattern), tex_path))
            kw.setdefault("texture", tf)
        elif texture_file:
            kw.setdefault("texture", str(texture_file))
        mesh = _guard(lambda: xmesh.build_mesh_by_kind(kind, **kw))
        saved_x = _guard(lambda: mesh.save(out_path))
        data = {
            "kind": kind,
            "path": saved_x,
            "vertices": len(mesh.vertices),
            "faces": len(mesh.faces),
            "texture": tex_written,
        }
        return _result(f"Wrote {kind} X-mesh ({len(mesh.vertices)} verts, {len(mesh.faces)} faces) to {saved_x}.",
                       data)

    def make_avatar(out_dir, name="vespera", colors=None, save_sheet=None):
        out_abs = os.path.abspath(os.path.expanduser(str(out_dir)))
        sheet_abs = os.path.abspath(os.path.expanduser(str(save_sheet))) if save_sheet else None
        rep = _guard(lambda: spritegen.generate_sprite_avatar(
            out_dir=out_abs, name=str(name), colors=colors, save_sheet=sheet_abs
        ))
        imgs = []
        if sheet_abs and os.path.isfile(sheet_abs):
            with open(sheet_abs, "rb") as fh:
                imgs.append(fh.read())
        return _result(
            f"Generated V-Worlds 27-frame sprite avatar {rep['name']}.spr + {rep['name']}.gif + t{rep['name']}.gif.",
            rep, images=imgs,
        )

    def build_world(spec, session=None, assets_dir=None, geometry_prefix="",
                    avatar_dir=None, save=False):
        def _do(s):
            return worldbuilder.build_world_from_spec(
                s, spec=spec,
                assets_dir=os.path.abspath(os.path.expanduser(str(assets_dir))) if assets_dir else None,
                geometry_prefix=str(geometry_prefix or ""),
                avatar_dir=os.path.abspath(os.path.expanduser(str(avatar_dir))) if avatar_dir else None,
                save=bool(save),
            )
        rep = _one(manager, session, _do)
        return _result(
            f"Built world: {len(rep['rooms'])} room(s), {len(rep['things'])} thing(s), "
            f"{len(rep['portals'])} portal(s), {len(rep['meshes'])} X-mesh(es), "
            f"{len(rep['textures'])} BMP texture(s).",
            rep,
        )

    tools = [
        _tool("vworlds_connect", "Connect to a VWorlds world",
              "Log an avatar in: ConnectLocal(local_file) or "
              "Connect(server/world), then World.Connect(user). "
              "fake=true (or --fake) uses the in-memory dry-run world. "
              "Real worlds support both 64-bit (x64-sdl3) and 32-bit "
              "(win32-classic/win32-sdl3) Windows builds. Pass "
              "bootstrap=true when creating a brand-new ConnectLocal world.",
              {"world": STR, "user": STR, "password": STR,
               "server": STR, "local_file": STR, "avatar": STR,
               "fake": BOOL, "bootstrap": BOOL},
              lambda **kw: _connect(manager, **kw)),
        _tool("vworlds_status", "Session status",
              "Who/where this session is, and its backend.",
              dict(S), lambda session=None: _result(
                  "Status.", _one(manager, session, lambda s: s.status())),
              read_only=True),
        _tool("vworlds_look", "Look around",
              "Room, people (distance/bearing), nearby things, portals, "
              "and events since the last look/wait. Pass map=true to include "
              "an inline top-down PNG floorplan.",
              {**S, "map": BOOL, "map_size": {"type": "integer", "default": 512}},
              look, read_only=True, idempotent=False),
        _tool("vworlds_map", "Top-down room map",
              "Renders a top-down PNG floorplan of the current room showing "
              "boundaries, things, portals, other avatars, and your position/facing.",
              {**S, "size": {"type": "integer", "default": 512},
               "save_to": STR},
              room_map, read_only=True, idempotent=True),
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
              "What your avatar does, in your own words, after its name: "
              "'waves 👋'. Avatar SayGesture(text).",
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
              "Block up to seconds (0-30) for events: said, whisper, action "
              "(an emote), shouted, thought, appeared, left, moved, report "
              "(what a script prints), error. Quiet is an empty list, not an "
              "error.",
              {**S, "seconds": NUM}, wait,
              read_only=True, idempotent=False),
        _tool("vworlds_make_xmesh", "Generate DX6 .x 3D mesh and BMP texture",
              "Generates a DirectX 6 text (.x) 3D model compatible with "
              "both classic d3drm.dll and d3drm_sdl3, plus an optional "
              "procedural 24-bit BMP texture.",
              {"kind": {"type": "string", "enum": list(xmesh.MESH_KINDS)},
               "out": STR, "name": STR,
               "texture_pattern": {"type": "string", "enum": list(xmesh.BMP_PATTERNS)},
               "texture_file": STR, "params": {"type": "object"},
               "overwrite": BOOL},
              make_xmesh, required=("kind", "out")),
        _tool("vworlds_make_avatar", "Generate native V-Worlds .spr sprite avatar",
              "Generates a 27-frame 128x128 transparent GIF89a sprite sheet, "
              "24x24 portrait thumbnail GIF, and SPRITE 00.00.00.0001 .spr "
              "definition file (plus optional PNG contact sheet).",
              {"out_dir": STR, "name": STR, "colors": {"type": "object"},
               "save_sheet": STR},
              make_avatar, required=("out_dir",)),
        _tool("vworlds_create_room", "Create a Room in the world",
              "Creates a Room exemplar instance with optional description, "
              "default avatar position, and collision BoundaryList polygon.",
              {**S, "name": STR, "description": STR, "geometry": STR,
               "default_position": VEC3,
               "boundary": {"type": "array", "items": {"type": "array", "items": NUM}},
               "height_lower": NUM, "height_upper": NUM,
               "make_default": BOOL},
              lambda session=None, **kw: _result(
                  f"Created room {kw['name']}.",
                  _one(manager, session, lambda s: s.create_room(**kw))),
              required=("name",)),
        _tool("vworlds_create_thing", "Create an Artifact or Thing in a room",
              "Creates an exemplar instance (default Artifact), moves it into "
              "the target room, and initializes its 3D/sprite geometry, position, "
              "and orientation.",
              {**S, "name": STR, "room": STR, "exemplar": STR, "geometry": STR,
               "position": VEC3, "direction": VEC3, "description": STR},
              lambda session=None, **kw: _result(
                  f"Created thing {kw['name']}.",
                  _one(manager, session, lambda s: s.create_thing(**kw))),
              required=("name",)),
        _tool("vworlds_create_portal", "Create a Portal in a room",
              "Creates a Portal exemplar instance in a room, optionally wiring "
              "its destination portal and entry point/orientation.",
              {**S, "name": STR, "room": STR, "destination": STR, "geometry": STR,
               "position": VEC3, "direction": VEC3, "entry_point": VEC3,
               "entry_orientation": VEC3, "entry_radius": NUM, "description": STR},
              lambda session=None, **kw: _result(
                  f"Created portal {kw['name']}.",
                  _one(manager, session, lambda s: s.create_portal(**kw))),
              required=("name",)),
        _tool("vworlds_save_world", "Save world database",
              "Persists the connected world via World.SaveDatabase().",
              dict(S),
              lambda session=None: _result(
                  "Saved world.", _one(manager, session, lambda s: s.save_world())),
              idempotent=True),
        _tool("vworlds_build_world", "Build a complete world from a JSON spec",
              "Generates procedural BMP textures, DX6 .x models, an optional "
              "27-frame .spr avatar, and creates Rooms, Boundaries, Artifacts, "
              "and linked Portals in the connected world session.",
              {**S, "spec": {"type": "object"}, "assets_dir": STR,
               "geometry_prefix": STR, "avatar_dir": STR, "save": BOOL},
              build_world, required=("spec",)),
        _tool("vworlds_leave", "Leave the world",
              "World.Disconnect() then Client.Disconnect().",
              dict(S), leave),
    ]
    return tools


TOOLS = make_tools()
