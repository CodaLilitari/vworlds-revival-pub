"""An in-memory VWorlds-shaped world, for tests, authoring dry-runs, and MCP demos.

FakeWorldState holds Things the way the real object model does: containers with
Contents, named properties (Position/Direction are IVector-shaped [x, y, z]
lists), room Boundaries, and the exemplar verbs the bridge calls
(Say/Whisper/SayGesture/DoNamedGesture/MoveInto/Teleport/Transport) plus authoring
methods (create_room/create_thing/create_portal/link_portal/save_world).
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
        self.props = {"Description": description, "Name": name, "GeometryName": ""}
        if position is not None:
            self.props["Position"] = list(position)
            self.props["Direction"] = [0.0, 0.0, 1.0]
        if is_room:
            self.props["Portals"] = []
            self.props["DefaultAvatarPosition"] = [0.0, 1.0, 0.0]
            self.boundaries = []

    def move_into(self, room):
        if self.container is not None and self in self.container.contents:
            self.container.contents.remove(self)
        self.container = room
        if room is not None and self not in room.contents:
            room.contents.append(self)


class FakeWorldState:
    """One shared world; every FakeBackend over it is one client."""

    def __init__(self, name="FakeWorld"):
        self.name = name
        self.things = {}
        self.clients = []          # FakeBackend instances
        self.default_sprite = "default.spr"
        self.saved_count = 0
        main = self.add(FakeThing("MainRoom", "Room", is_room=True,
                                  description="The first room."))
        main.boundaries = [[(-6.0, -6.0), (6.0, -6.0), (6.0, 6.0), (-6.0, 6.0)]]
        second = self.add(FakeThing("SecondRoom", "Room", is_room=True,
                                    description="Through the portal."))
        second.boundaries = [[(-6.0, -6.0), (6.0, -6.0), (6.0, 6.0), (-6.0, 6.0)]]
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
                local_file=None, bootstrap=False, avatar=None):
        if world and world != self.state.name:
            raise AgentError(f"fake world is {self.state.name!r}, not {world!r}")
        if user in self.state.things and \
                self.state.things[user].is_avatar:
            self.avatar = self.state.things[user]
        else:
            self.avatar = self.state.add(FakeThing(
                user, "Avatar", is_avatar=True, position=[0.0, 1.0, 0.0]))
        if avatar:
            self.avatar.props["GeometryName"] = str(avatar)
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

    def set_default_sprite(self, sprite_file):
        self.state.default_sprite = str(sprite_file)

    def pump(self):
        pass

    def settle(self):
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

    def room_boundaries(self, room):
        return list(getattr(room, "boundaries", []) or [])

    def find(self, name):
        if name in self.state.things:
            return self.state.things[name]
        room = self.avatar.container if self.avatar else None
        if room is not None:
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
        direction = thing.props.get("Direction")
        if direction is not None:
            info["direction"] = list(direction)
        geom = thing.props.get("GeometryName")
        if geom:
            info["geometry"] = geom
        return info

    # -- world authoring ---------------------------------------------------

    def create_room(self, name, description="", geometry="", default_position=None,
                    boundary=None, height_lower=0.0, height_upper=8.0, make_default=False):
        room = self.state.add(FakeThing(str(name), "Room", is_room=True,
                                        description=str(description or "")))
        room.props["GeometryName"] = str(geometry or "")
        if default_position and len(default_position) >= 3:
            room.props["DefaultAvatarPosition"] = [float(v) for v in default_position[:3]]
        if boundary and len(boundary) >= 3:
            room.boundaries = [[(float(x), float(z)) for x, z in boundary]]
            room.props["HeightLower"] = float(height_lower)
            room.props["HeightUpper"] = float(height_upper)
        if make_default:
            self.state.default_room = room
        return self.thing_info(room)

    def create_thing(self, name, room_name=None, exemplar="Artifact", geometry="",
                     position=None, direction=None, description=""):
        room = self.find(room_name) if room_name else (
            self.avatar.container if self.avatar is not None else self.state.default_room
        )
        if room is None or not room.is_room:
            raise AgentError(f"room {room_name!r} not found")
        pos = [float(v) for v in (position or [0.0, 0.0, 0.0])[:3]]
        thing = self.state.add(FakeThing(str(name), str(exemplar), position=pos,
                                         description=str(description or "")))
        thing.props["GeometryName"] = str(geometry or "")
        if direction and len(direction) >= 3:
            thing.props["Direction"] = [float(v) for v in direction[:3]]
        thing.move_into(room)
        return self.thing_info(thing)

    def create_portal(self, name, room_name=None, destination=None, geometry="",
                      position=None, direction=None, entry_point=None,
                      entry_orientation=None, entry_radius=1.5, description=""):
        room = self.find(room_name) if room_name else (
            self.avatar.container if self.avatar is not None else self.state.default_room
        )
        if room is None or not room.is_room:
            raise AgentError(f"room {room_name!r} not found")
        pos = [float(v) for v in (position or [0.0, 0.0, 0.0])[:3]]
        portal = self.state.add(FakeThing(str(name), "Portal", position=pos,
                                          description=str(description or "")))
        portal.props["GeometryName"] = str(geometry or "")
        if direction and len(direction) >= 3:
            portal.props["Direction"] = [float(v) for v in direction[:3]]
        if entry_point and len(entry_point) >= 3:
            portal.props["EntryPoint"] = [float(v) for v in entry_point[:3]]
        if entry_orientation and len(entry_orientation) >= 3:
            portal.props["EntryOrientation"] = [float(v) for v in entry_orientation[:3]]
        portal.props["EntryRadius"] = float(entry_radius)
        if destination:
            portal.props["Destination"] = str(destination)
        portal.move_into(room)
        plist = room.props.setdefault("Portals", [])
        if portal not in plist:
            plist.append(portal)
        return self.thing_info(portal)

    def link_portal(self, source_name, dest_name):
        src = self.find(source_name)
        dst = self.find(dest_name)
        if src is None:
            raise AgentError(f"portal {source_name!r} not found")
        if dst is None:
            raise AgentError(f"destination {dest_name!r} not found")
        src.props["Destination"] = dst.name
        return {"source": src.name, "destination": dst.name}

    def save_world(self):
        self.state.saved_count += 1
        return {"saved": True, "save_count": self.state.saved_count}

    # -- properties --------------------------------------------------------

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
        if method == "SayGesture":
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
            # Support both Room destination (legacy fake) and Portal destination (real V-Worlds)
            if not dest.is_room and dest.container is not None:
                target_room = dest.container
                entry = dest.props.get("EntryPoint") or dest.props.get("Position") \
                    or target_room.props.get("DefaultAvatarPosition")
            else:
                target_room = dest
                entry = target_room.props.get("DefaultAvatarPosition")
            who.move_into(target_room)
            if entry is not None:
                who.props["Position"] = list(entry)
            return None
        if method == "LookAt":
            return thing.props.get("Description", "")
        raise AgentError(f"fake world: no method {method!r} on {thing.name}")
