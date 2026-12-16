"""An in-memory VWorlds-shaped world, for tests and MCP dry-runs.

FakeWorldState holds Things the way the real object model does:
containers with Contents, named properties (Position/Direction are
IVector-shaped [x, y, z] lists), and the exemplar verbs the bridge
calls (Say/Whisper/Emote/DoNamedGesture/MoveInto/Teleport/Transport).
Tell fan-out mirrors _FireTellEvent closely enough to prove the
session/tool layer: Say reaches other sessions in the same room,
Whisper reaches only its target. It proves nothing about COM.
"""
import itertools

from .session import AgentError

_ids = itertools.count(1)


class FakeThing:
    def __init__(self, name, type_, is_avatar=False, is_room=False,
                 position=None, description=""):
        self.id = next(_ids)
        self.name = name
        self.type = type_
        self.is_avatar = is_avatar
        self.is_room = is_room
        self.container = None
        self.contents = []
        self.props = {"Description": description, "Name": name}
        if position is not None:
            self.props["Position"] = list(position)
            self.props["Direction"] = [0.0, 0.0, 1.0]
        if is_room:
            self.props["Portals"] = []
            self.props["DefaultAvatarPosition"] = [0.0, 1.0, 0.0]

    def move_into(self, room):
        if self.container is not None and self in self.container.contents:
            self.container.contents.remove(self)
        self.container = room
        if room is not None:
            room.contents.append(self)


class FakeWorldState:
    """One shared world; every FakeBackend over it is one client."""

    def __init__(self, name="FakeWorld"):
        self.name = name
        self.things = {}
        self.clients = []          # FakeBackend instances
        main = self.add(FakeThing("MainRoom", "Room", is_room=True,
                                  description="The first room."))
        second = self.add(FakeThing("SecondRoom", "Room", is_room=True,
                                    description="Through the portal."))
        cube = self.add(FakeThing("TestCube", "Artifact",
                                  position=[3.0, 0.5, -1.0],
                                  description="A cube."))
        cube.move_into(main)
        door = self.add(FakeThing("DoorToSecond", "Portal",
                                  position=[0.0, 1.0, 4.0]))
        door.props["Destination"] = "SecondRoom"
        door.move_into(main)
        main.props["Portals"] = [door]
        back = self.add(FakeThing("DoorToMain", "Portal",
                                  position=[0.0, 1.0, -4.0]))
        back.props["Destination"] = "MainRoom"
        back.move_into(second)
        second.props["Portals"] = [back]
        self.default_room = main

    def add(self, thing):
        self.things[thing.name] = thing
        return thing

    def tell(self, sender_backend, kind, text, target=None, gesture=None):
        for client in self.clients:
            if client is sender_backend or client.avatar is None:
                continue
            if target is not None:
                if client.avatar is not target:
                    continue
            elif client.avatar.container is not sender_backend.avatar.container:
                continue
            event = {"kind": kind, "who": sender_backend.avatar.name,
                     "text": text}
            if gesture:
                event["gesture"] = gesture
            client.inbox.append(event)


class FakeBackend:
    KIND = "fake"

    def __init__(self, state=None):
        self.state = state or FakeWorldState()
        self.avatar = None
        self.inbox = []

    # -- lifecycle -------------------------------------------------------

    def connect(self, world=None, user="agent", password="", server=None,
                local_file=None):
        if world and world != self.state.name:
            raise AgentError(f"fake world is {self.state.name!r}, not {world!r}")
        if user in self.state.things and \
                self.state.things[user].is_avatar:
            self.avatar = self.state.things[user]
        else:
            self.avatar = self.state.add(FakeThing(
                user, "Avatar", is_avatar=True, position=[0.0, 1.0, 0.0]))
        self.avatar.move_into(self.state.default_room)
        if self not in self.state.clients:
            self.state.clients.append(self)
        return {"user": user, "world": self.state.name,
                "room": self.state.default_room.name, "fake": True}

    def disconnect(self):
        if self.avatar is not None:
            self.avatar.move_into(None)
        if self in self.state.clients:
            self.state.clients.remove(self)
        self.avatar = None

    def pump(self):
        pass

    def poll_events(self):
        events, self.inbox = self.inbox, []
        return events

    # -- object model ------------------------------------------------------

    def user(self):
        if self.avatar is None:
            raise AgentError("not logged in")
        return self.avatar

    def container(self, thing):
        return thing.container

    def contents(self, room):
        return list(room.contents)

    def portals(self, room):
        return list(room.props.get("Portals") or [])

    def find(self, name):
        if name in self.state.things:
            return self.state.things[name]
        room = self.avatar.container if self.avatar else None
        if room is not None:                     # FindWithin, recursive-ish
            for thing in room.contents:
                if thing.name == name:
                    return thing
        return None

    def thing_info(self, thing):
        if thing is None:
            return None
        info = {"id": thing.id, "name": thing.name, "type": thing.type,
                "is_avatar": thing.is_avatar, "is_room": thing.is_room,
                "description": thing.props.get("Description", "")}
        pos = thing.props.get("Position")
        if pos is not None:
            info["position"] = list(pos)
        return info

    def is_valid_property(self, thing, prop):
        return prop in thing.props

    def get_property(self, thing, prop):
        value = thing.props.get(prop)
        return self._jsonable(value)

    def set_property(self, thing, prop, value):
        if prop in ("Position", "Direction"):
            value = [float(v) for v in value]
        thing.props[prop] = value

    def get_vector(self, thing, prop):
        value = thing.props.get(prop)
        return list(value) if value is not None else None

    def set_vector(self, thing, prop, x, y, z):
        thing.props[prop] = [float(x), float(y), float(z)]

    def _jsonable(self, value):
        if isinstance(value, FakeThing):
            return {"thing": value.name}
        if isinstance(value, list):
            return [self._jsonable(v) for v in value]
        return value

    # -- exemplar verbs ------------------------------------------------------

    def invoke(self, thing, method, *args):
        if method == "Say":
            self.state.tell(self, "said", args[0])
            return None
        if method == "Whisper":
            self.state.tell(self, "whisper", args[0], target=args[1])
            return None
        if method == "Emote":
            self.state.tell(self, "action", args[0])
            return None
        if method == "DoNamedGesture":
            self.state.tell(self, "gesture", "", gesture=args[0])
            return None
        if method == "MoveInto":
            thing.move_into(args[0])
            return None
        if method == "Teleport":
            room = args[0]
            thing.move_into(room)
            default = room.props.get("DefaultAvatarPosition")
            if default is not None:
                thing.props["Position"] = list(default)
            return None
        if method == "Transport":
            who = args[0]
            dest_name = thing.props.get("Destination")
            dest = self.state.things.get(dest_name)
            if dest is None:
                raise AgentError(f"portal {thing.name} leads nowhere")
            who.move_into(dest)
            default = dest.props.get("DefaultAvatarPosition")
            if default is not None:
                who.props["Position"] = list(default)
            return None
        if method == "LookAt":
            return thing.props.get("Description", "")
        raise AgentError(f"fake world: no method {method!r} on {thing.name}")
