"""Private child of run.py. Never start the runtime in the caller's Python process."""

import contextlib
import ctypes as c
from ctypes import wintypes as wt
import os
from pathlib import Path
import socket
import sys
import time
import uuid
import winreg


ROOT = Path.cwd().resolve()
KERNEL = c.WinDLL("kernel32", use_last_error=True)
KERNEL.GetModuleHandleW.restype = wt.HMODULE
KERNEL.GetModuleFileNameW.argtypes = [wt.HMODULE, wt.LPWSTR, wt.DWORD]
MODULES = (
    ("Multimedia", "VWSYSTEM.MultimediaEx.1", "vwmm.dll"),
    ("Studio", "VWSTUDIO.StudioEx.1", "vwstudio.dll"),
    ("Foundation", "VWEXEMP.FoundationExemplars.1", "vwfound.dll"),
)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def module_path(name=None):
    module = KERNEL.GetModuleHandleW(name)
    path = c.create_unicode_buffer(32768)
    require(module and 0 < KERNEL.GetModuleFileNameW(module, path, len(path)) < len(path),
            f"Module not loaded: {name}")
    return Path(path.value).resolve()


def check_dll(name):
    require(module_path(name) == module_path().parent / name, f"Unexpected loaded DLL for {name}")


def isolate():
    require(module_path().parent in (ROOT, ROOT / "clients", ROOT / "server")
            and (ROOT / "runtime.manifest").is_file()
            and ROOT.name.startswith("vwcheck-"), "Use the private host created by run.py")
    require(os.environ.get("VWORLDS_NET_MODE") == "modern"
            and os.environ.get("VWORLDS_NET_BIND") == "127.0.0.1"
            and b"VWORLDS_NET_BIND" in (module_path().parent / "vwsystem.dll").read_bytes(),
            "Loopback-only transport required")
    # Keep popups off the interactive desktop. Never switch the user's desktop.
    user = c.WinDLL("user32", use_last_error=True)
    user.CreateDesktopW.restype = wt.HANDLE
    user.SetThreadDesktop.argtypes = [wt.HANDLE]
    token = uuid.uuid4().hex
    desktop = user.CreateDesktopW("VWTest-" + token, None, None, 0, 0x1ff, None)
    if not desktop or not user.SetThreadDesktop(desktop):
        raise c.WinError(c.get_last_error())

    # Winsock loads its system provider configuration once, before HKLM goes private.
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
    socket.getaddrinfo("127.0.0.1", 0, socket.AF_INET, socket.SOCK_STREAM)

    # All keys below live under a brand-new per-process application hive.
    adv = c.WinDLL("advapi32")
    hive = wt.HANDLE()
    err = adv.RegLoadAppKeyW(str(ROOT / (token + ".dat")), c.byref(hive),
                             winreg.KEY_ALL_ACCESS, 0, 0)
    if err:
        raise c.WinError(err)
    for key, label in ((winreg.HKEY_CURRENT_USER, "User"), (winreg.HKEY_CLASSES_ROOT, "Classes"),
                       (winreg.HKEY_LOCAL_MACHINE, "Machine")):
        with winreg.CreateKey(hive.value, label) as proxy:
            with winreg.CreateKey(proxy, "VWorldsProof") as mark:
                winreg.SetValueEx(mark, "Proof", 0, winreg.REG_SZ, token)
            err = adv.RegOverridePredefKey(wt.HANDLE(c.c_int32(key).value), wt.HANDLE(int(proxy)))
            if err:
                raise c.WinError(err)
        with winreg.OpenKey(key, "VWorldsProof") as test:
            require(winreg.QueryValueEx(test, "Proof")[0] == token, "Registry isolation failed")
    # Write test paths through the private handle, never through a real user key.
    with winreg.CreateKey(hive.value, r"User\Software\Microsoft\V-Worlds\Paths") as reg:
        for name, path in (("WorldPath", "worlds"), ("ContentPath", "content"),
                           ("AvatarGraphicsPath", "content/Avatar Graphics")):
            winreg.SetValueEx(reg, name, 0, winreg.REG_SZ, str(ROOT / path) + "\\")
    return hive, desktop  # The disposable process retains both until exit.


def wait_for(condition, message, seconds=4):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        com.pump_messages()
        if condition():
            return
        time.sleep(0.01)
    raise TimeoutError(message)


def create_world(decorate=None):
    client = com.dispatch("VWSYSTEM.Client.1")
    check_dll("vwsystem.dll")
    world = client.ConnectLocal("RuntimeCheck")
    for name, progid, dll in MODULES:
        world.CreateCOMModule(name, progid, 3)
        check_dll(dll)

    def create(name, kind, room=None):
        thing = world.CreateInstance(name, world.Exemplar(kind))
        if room is not None:
            thing.MoveInto(room)
        return thing

    lobby = create("Lobby", "Room")
    gallery = create("Gallery", "Room")
    world.Global.DefaultRoom = lobby
    entrance = create("ToGallery", "Portal", lobby)
    exit_door = create("ToLobby", "Portal", gallery)
    entrance.Destinations.Add(exit_door)
    exit_door.Destinations.Add(entrance)
    marker = create("Marker", "Artifact", gallery)
    marker.Description = "Saved by the author"
    offline = ComBackend()
    offline.world = world
    require(offline.find("Marker").Description == marker.Description, "Offline lookup failed")
    require(offline.find("Gallery").Name == "Gallery", "Offline lookup missed a saved room")
    values = world.Global._call_method("CreatePropertyList")
    values.Add("Lobby")
    values.Add(37)
    values.Add(marker)
    require(values.Find("Lobby") == 0 and values.Find(37) == 1 and values.Find("37") == -1,
            "Scalar comparison changed")
    require(values.Find(marker) == 2 and values.Find(lobby) == -1, "Object comparison failed")
    values.Remove(marker)
    values.Remove(37)
    require(values.Count == 1 and values.Property(0) == "Lobby", "Remove failed")
    if decorate is not None:
        decorate(world, lobby, gallery, entrance, exit_door)
    world._call_method("SaveDatabase")
    client._call_method("Disconnect")
    print("Created Lobby, Gallery, reciprocal portals and Marker")


def serve(phase, port):
    server = com.dispatch("VWSYSTEM.Server.1")
    check_dll("vwsystem.dll")
    server.Accept(port, 0)
    try:
        print(f"Server {phase} on 127.0.0.1:{port}")
        (ROOT / f"ready-{phase}").touch()
        wait_for((ROOT / f"stop-{phase}").exists, "Server watchdog expired", 40)
        check_dll("vwmm.dll")
    finally:
        server._call_method("ShutDown")


@contextlib.contextmanager
def connect(port, name):
    session = Session(ComBackend())
    try:
        info = session.connect(world="RuntimeCheck", user=name, server=f"127.0.0.1:{port}")
        check_dll("vwsystem.dll")
        check_dll("vwmm.dll")
        require(info.get("room") == "Lobby", f"{name} did not enter the saved Lobby")
        require(info["user"] == session.backend.user().Name == name, f"Login failed for {name}")
        require(session.backend._site is not None, "No OnTell subscription")
        yield session
    finally:
        session.close()
    require(session.backend._site is None, "Native listener remained attached after disconnect")


def visit(session, door, destination):
    session.use_portal(door)
    wait_for(lambda: session.status()["room"] == destination,
             f"Did not arrive in {destination} through {door}")


def sees(session, name):
    return any(p["name"] == name and p["connected"] for p in session.look()["people"])


def clients(phase, port):
    with connect(port, "Alice") as first, connect(port, "Bob") as second:
        alice = first.backend.user()
        wait_for(lambda: sees(first, "Bob"), "Bob is missing")
        if phase == 1:
            first.set_property(None, "Description", "Saved in the first session")
        require(first.get_property(None, "Description")["value"] == "Saved in the first session",
                "Lost avatar description")
        lobby = first.look()
        online = [p["name"] for p in lobby["people"] if p["connected"]]
        require(online == ["Bob"], f"Unexpected live members: {online}")
        require([p["name"] for p in lobby["portals"]] == ["ToGallery"], "Missing portal")
        hello, reply = messages = ("Alice", f"Hello {phase}"), ("Bob", f"Reply {phase}")
        first.say(hello[1])
        second.say(reply[1])

        # The backend hears others. What an agent says itself, its session writes down.
        def heard(session, message):
            return message in [(e.get("who"), e.get("text")) for e in session.backend._events]

        wait_for(lambda: heard(first, reply) and heard(second, hello),
                 "Missing OnTell sender or message on one or both clients")
        for session in (first, second):
            speech = [(e["who"], e["text"]) for e in session.look()["events"] if e["kind"] == "said"]
            require(sorted(speech) == sorted(messages), "Lost or duplicate speech in client history")
        print(f"Round {phase}  Alice and Bob received both messages")

        def whispered(session):
            return any(event["kind"] == "whisper" and "Only Bob" in event["text"]
                       for event in session.backend._events)

        with connect(port, "Observer") as observer:
            first.whisper("Bob", "Only Bob")
            wait_for(lambda: whispered(second), "Bob missed Alice's whisper")
            first.say("Back to public")
            wait_for(lambda: any(event.get("text") == "Back to public"
                                 for event in observer.backend._events),
                     "Observer missed public speech")
            require(not whispered(observer), "Whisper appeared on the observer")
            print(f"Round {phase}  Bob received the whisper, observer saw only public speech")

        moved = first.walk_to(1.0, 0.0)
        require(moved["steps"] == 2, "Missing movement step")
        wait_for(lambda: second.get_property("Alice", "Position")["value"][0] == 1.0,
                 "Bob did not see Alice move")

        items = alice.Container.Contents
        require(items.Find(items.Property(0)) == 0, "Could not find the first object by identity")
        peer = first.backend.find("Bob")
        self_index, peer_index = items.Find(alice), items.Find(peer)
        require(self_index >= 0 and peer_index >= 0 and self_index != peer_index,
                "Could not distinguish the two avatar objects")
        visit(first, "ToGallery", "Gallery")
        marker = first.backend.find("Marker")
        require(marker.Description == "Saved by the author", "Marker data lost")
        wait_for(lambda: not sees(second, "Alice"), "Alice is still in Bob's room")
        visit(first, "ToLobby", "Lobby")
        wait_for(lambda: sees(second, "Alice"), "Bob did not see Alice return")
        print(f"Round {phase}  Bob saw Alice walk, leave for Gallery and return. Marker persisted.")


if __name__ == "__main__":
    _, agent_dir, role, phase, port = sys.argv
    private_handles = isolate()
    sys.path.insert(0, agent_dir)
    from vworlds_agent import com_dispatch as com
    from vworlds_agent.combackend import ComBackend
    from vworlds_agent.session import Session

    if role == "create":
        create_world()
    elif role == "server":
        serve(int(phase), int(port))
    elif role == "clients":
        clients(int(phase), int(port))
    else:
        raise ValueError(role)
