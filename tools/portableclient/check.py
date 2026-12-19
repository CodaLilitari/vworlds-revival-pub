"""Exercise the separate RenderHost build on a private desktop with local peers."""
import argparse
import ctypes as c
from ctypes import wintypes as wt
import hashlib
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import uuid


user = c.WinDLL("user32", use_last_error=True)
kernel = c.WinDLL("kernel32", use_last_error=True)
user.CreateDesktopW.restype = wt.HANDLE
user.GetDlgItem.restype = wt.HWND
user.SendMessageTimeoutW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPVOID,
                                     wt.UINT, wt.UINT, c.POINTER(c.c_size_t)]
MAIN = "VWorlds Render Host"
VIEWER = "OpenVWorlds Lab - Visitor"
EXPLORER = "VWorlds Object Explorer"
INSPECTOR = EXPLORER + " - Inspect only"
LIBRARIES = ("vwsystem", "vwmm", "vwfound", "vwstudio", "d2d", "d3drm", "vwrendvw")


def check(ok, what):
    if not ok:
        raise RuntimeError(what)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def environment(folder):
    env = {k: v for k, v in os.environ.items() if not k.startswith("_PYI_")}
    return dict(env, VWORLDS_NET_MODE="modern", VWORLDS_NET_BIND="127.0.0.1",
                TEMP=str(folder), TMP=str(folder), TMPDIR=str(folder),
                PYINSTALLER_RESET_ENVIRONMENT="1", PYTHONUTF8="1")


class Startup(c.Structure):
    _fields_ = [("cb", wt.DWORD), ("reserved", wt.LPWSTR), ("desktop", wt.LPWSTR),
                ("title", wt.LPWSTR), ("fields", wt.DWORD * 8), ("show", wt.WORD),
                ("n", wt.WORD), ("extra", wt.LPVOID), ("handles", wt.HANDLE * 3)]


class Process(c.Structure):
    _fields_ = [("proc", wt.HANDLE), ("thread", wt.HANDLE), ("pid", wt.DWORD), ("tid", wt.DWORD)]


def launch(client, port, name, *, manager=False, hosted=False, viewer=False):
    startup = Startup(cb=c.sizeof(Startup), desktop=name)
    proc = Process()
    if manager:
        exe = str(client / "openvworlds_server.exe")
        args = [exe, "serve", str(port)]
    elif viewer:
        exe = str(client / "openvworlds_view.exe")
        args = [exe, str(port)]
    else:
        exe = str(client / "renderhost.exe")
        args = [exe, "--autoconnect", "--server", f"127.0.0.1:{port}", "--world", "RuntimeCheck",
                "--user", "Visitor", "--avatar", "default.spr"]
        if hosted:
            args.append("--lab-session")
    cmd = c.create_unicode_buffer(subprocess.list2cmdline(args))
    env = dict(environment(client), VW_TEST_DESKTOP=name)
    block = c.create_unicode_buffer("\0".join(f"{k}={env[k]}" for k in sorted(env, key=str.upper)) + "\0")
    if not kernel.CreateProcessW(exe, cmd, None, None, False, 0x400 | subprocess.CREATE_NO_WINDOW,
                                 block, str(client), c.byref(startup), c.byref(proc)):
        raise c.WinError(c.get_last_error())
    kernel.CloseHandle(wt.HANDLE(proc.thread))
    return proc


def windows(desktop, proc):
    result = {}

    @c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def visit(hwnd, _):
        handle, pid = wt.HWND(hwnd), wt.DWORD()
        user.GetWindowThreadProcessId(handle, c.byref(pid))
        if pid.value == proc.pid and user.IsWindowVisible(handle):
            title = c.create_unicode_buffer(128)
            user.GetWindowTextW(handle, title, len(title))
            if title.value in (MAIN, EXPLORER, INSPECTOR, VIEWER):
                result[title.value] = handle
        return True

    user.EnumDesktopWindows(desktop, visit, 0)
    return result


def item(frame, number):
    control = user.GetDlgItem(frame, number)
    check(control, f"Missing control {number}")
    return wt.HWND(control)


def explorer_controls(frame):
    result = {}

    @c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def visit(hwnd, _):
        name = c.create_unicode_buffer(64)
        user.GetClassNameW(wt.HWND(hwnd), name, len(name))
        if name.value in ("SysTreeView32", "SysListView32") and user.IsWindowVisible(wt.HWND(hwnd)):
            result[name.value] = wt.HWND(hwnd)
        return True

    user.EnumChildWindows(frame, visit, 0)
    return result["SysTreeView32"], result["SysListView32"]


def control_message(control, message, word=0, param=0):
    result = c.c_size_t()
    if not user.SendMessageTimeoutW(control, message, word, wt.LPVOID(param), 2, 2500, c.byref(result)):
        raise c.WinError(c.get_last_error())
    return result.value


def text(control, new=None):
    buf = c.create_unicode_buffer(new if new is not None else 8192)
    result = c.c_size_t()
    if not user.SendMessageTimeoutW(control, 12 if new is not None else 13, len(buf) if new is None else 0,
                                    buf, 2, 2500, c.byref(result)):
        raise c.WinError(c.get_last_error())
    return buf.value


def capture(hwnd, path):
    # Only called on the two exact title and PID matches on the private desktop.
    from PIL import Image
    gdi = c.windll.gdi32
    for fn in (user.GetWindowDC, gdi.CreateCompatibleDC, gdi.CreateCompatibleBitmap, gdi.SelectObject):
        fn.restype = wt.HANDLE
    rect = wt.RECT()
    check(user.GetWindowRect(hwnd, c.byref(rect)), "Window closed")
    w, h = rect.right - rect.left, rect.bottom - rect.top
    dc = wt.HANDLE(user.GetWindowDC(hwnd))
    mem = wt.HANDLE(gdi.CreateCompatibleDC(dc))
    bm = wt.HANDLE(gdi.CreateCompatibleBitmap(dc, w, h))
    old = wt.HANDLE(gdi.SelectObject(mem, bm))
    try:
        check(user.PrintWindow(hwnd, mem, 2), "Cannot print private window")
        gdi.SelectObject(mem, old)
        buf = c.create_string_buffer(4 * w * h)
        info = (c.c_int32 * 10)(40, w, -h, 0x200001, 0, 4*w*h, 0, 0, 0, 0)
        check(gdi.GetDIBits(dc, bm, 0, h, buf, c.byref(info), 0), "Cannot read frame")
        Image.frombytes("RGB", (w, h), buf.raw, "raw", "BGRX").save(path)
    finally:
        gdi.DeleteObject(bm)
        gdi.DeleteDC(mem)
        user.ReleaseDC(hwnd, dc)


def movement(server, main, wait, player, screenshots):
    """Test the pose seen by both the local renderer and the independent worker."""
    request = server / "portal.tmp"
    request.write_text(json.dumps(dict(op="portal", name="Bob", door="ToGallery")), encoding="utf-8")
    request.replace(server / "action-002.json")
    wait("Bob observing Gallery and Alice observing Lobby",
         lambda: player("Bob").get("room") == "Gallery" and player("Alice").get("room") == "Lobby")
    label = item(main, 119)

    def step(button, title, x, z, room="Lobby", hold=1.4):
        def at_target():
            row = player("Visitor")
            coords = text(label).split()
            return (row.get("room") == room and abs(row["x"] - x) < .015 and abs(row["z"] - z) < .015
                    and len(coords) == 5 and coords[0] == room and abs(float(coords[2]) - x) < .055
                    and abs(float(coords[4]) - z) < .055)

        check(user.PostMessageW(item(main, button), 0xf5, 0, 0), "Cannot press " + title)
        wait(title + " reached target", at_target)
        # The navigation tool copies the frame transform to the player every
        # 1000 ms. A check of only the first published pose misses snapback.
        deadline = time.monotonic() + hold
        while time.monotonic() < deadline:
            (server / "heartbeat").touch()
            if not at_target():
                raise RuntimeError(f"{title} lost pose. Local {text(label)}, peer {player('Visitor')}")
            time.sleep(.05)
        print(f"PASS {title} held in {room} at ({x:.3f}, {z:.3f}) for {hold}s", flush=True)

    step(124, "Center", 0, 0)
    step(121, "Forward", 0, .5, hold=2.25)
    step(123, "Turn right", 0, .5)
    step(121, "Walk after turn", .12941, .98296)
    if screenshots:
        capture(main, server / "turned.png")
    step(122, "Reverse", 0, .5)
    step(124, "Recenter", 0, 0)
    user.PostMessageW(main, 0x100, 0x75, 1)
    wait("F6 entered Gallery", lambda: text(label).startswith("Gallery") and
         player("Visitor").get("room") == "Gallery")
    step(124, "Center after portal", 0, 0, "Gallery")
    step(121, "Forward after portal", 0, .5, "Gallery")
    user.PostMessageW(main, 0x100, 0x75, 1)
    wait("F6 returned to Lobby", lambda: text(label).startswith("Lobby") and
         player("Visitor").get("room") == "Lobby")


def exercise(server, client, port, desktop, name, args):
    peers = []
    proc = manager = None
    state = {}

    def receive(stream):
        nonlocal state
        for line in stream:
            if line.startswith(b"{"):
                state = json.loads(line)

    def start(role):
        worker = subprocess.Popen([server / "runtime.exe", role, str(port)], cwd=server,
                                  env=environment(server), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
        peers.append(worker)
        threading.Thread(target=receive, args=(worker.stdout,), daemon=True).start()

    def wait(label, condition, closing=False):
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            (server / "heartbeat").touch()
            check(all(p.poll() is None for p in peers), "A worker exited before " + label)
            if manager:
                check(kernel.WaitForSingleObject(wt.HANDLE(manager.proc), 0) == 258, "Manager exited before " + label)
            if proc and not closing:
                check(kernel.WaitForSingleObject(wt.HANDLE(proc.proc), 0) == 258, "Client exited before " + label)
            if condition():
                print("PASS", label, flush=True)
                return
            time.sleep(.08)
        raise TimeoutError(label)

    def lobby():
        return {p["name"] for p in state.get("players", []) if p["room"] == "Lobby"}

    def player(name):
        return next((p for p in state.get("players", []) if p["name"] == name), {})

    try:
        (server / "heartbeat").touch()
        if args.manager:
            manager = launch(server, port, name, manager=True)
        else:
            start("serve")
        wait("Server Manager ready" if args.manager else "Lab server ready", lambda: (server / "ready").is_file())
        start("play")
        wait("Alice and Bob connected", lambda: lobby() == {"Alice", "Bob"})
        proc = launch(client, port, name, hosted=args.lab_session, viewer=args.viewer)
        log = client / ("view.log" if args.viewer else "client.log")
        expected = [VIEWER] if args.viewer else [MAIN, INSPECTOR if args.lab_session else EXPLORER]
        wait("Private desktop windows for " + expected[0],
             lambda: set(expected) == windows(desktop, proc).keys())
        wait("Independent peers see Visitor in Lobby", lambda: "Visitor" in lobby())
        frames = windows(desktop, proc)
        main = frames[expected[0]]
        if args.lab_session:
            wait("Client signalled view-ready", lambda: (server / "view-ready").is_file())
        edit, history = item(main, 111), item(main, 110)
        request = "Hello from the viewer" if args.viewer else "Hello from RenderHost"
        response = "Welcome to the Lobby"
        text(edit, request)
        check(user.PostMessageW(edit, 0x100, 13, 1), "Cannot press Enter")
        wait("Chat from edit control delivered to peer",
             lambda: any(row["who"] == "Visitor" and row["text"] == request for row in state["chat"]))
        temp = server / "reply.tmp"
        temp.write_text(json.dumps(dict(op="say", name="Alice", text=response)), encoding="utf-8")
        temp.replace(server / "action-001.json")
        wait("Reply from Alice in history", lambda: response in text(history))
        if not args.viewer:
            explorer = frames[expected[1]]
            time.sleep(3.2)  # The original Explorer defers binding its selection timer.
            tree, props = explorer_controls(explorer)
            wait("Explorer tree and property list populated",
                 lambda: control_message(tree, 0x1105) >= 8 and control_message(props, 0x1004) > 0)
            if args.capture:
                capture(main, server / "renderhost.png")
                capture(explorer, server / "explorer.png")
        if args.lab_session and not args.viewer:
            # TVM_GETNEXTITEM with TVGN_CARET and TVGN_CHILD followed by
            # TVM_SELECTITEM. The tree control retains ownership of both IDs.
            room = control_message(tree, 0x110a, 9)
            avatar = control_message(tree, 0x110a, 4, room)
            check(room and avatar and control_message(tree, 0x110b, 9, avatar), "No child avatar selected")
            wait("Inspector selects first child",
                 lambda: control_message(tree, 0x110a, 9) == avatar)
            # The room and an avatar can have equal numbers of properties.
            # Allow both deferred ActiveX timers to fire, then check the log
            # for distinct successful target changes after shutdown.
            time.sleep(2)
            if args.capture:
                capture(explorer, server / "avatar.png")
            # The list normally selects the first row itself. A user click
            # further down the name column must not start an edit.
            selected = control_message(props, 0x100c, -1, 2)
            user.PostMessageW(props, 0x201, 1, (85 << 16) | 54)
            user.PostMessageW(props, 0x202, 0, (85 << 16) | 54)
            time.sleep(.25)
            check(control_message(props, 0x100c, -1, 2) == selected, "Hosted property editor accepted a click")
            print("PASS inspect-only list ignores edit clicks")
            user.PostMessageW(explorer, 0x10, 0, 0)
            wait("Hide inspector", lambda: not user.IsWindowVisible(explorer))
            user.PostMessageW(main, 0x111, 0xa007, 0)
            wait("Reopen inspector from frame menu", lambda: user.IsWindowVisible(explorer))
        if args.movement:
            movement(server, main, wait, player, args.capture)
        elif args.lab_session:
            user.PostMessageW(main, 0x100, 0x75, 1)
            wait("F6 entered Gallery", lambda: text(item(main, 119)).startswith("Gallery"))
            user.PostMessageW(main, 0x100, 0x75, 1)
            wait("F6 returned to Lobby", lambda: text(item(main, 119)).startswith("Lobby") and "Visitor" in lobby())
        started = time.monotonic()
        if args.close == "leave":
            (server / "leave").touch()
        elif args.close == "heartbeat":
            stamp = time.time() - 60
            os.utime(server / "heartbeat", (stamp, stamp))
        else:
            user.PostMessageW(main, 0x10, 0, 0)
        handle = wt.HANDLE(proc.proc)
        code = wt.DWORD()
        check(kernel.WaitForSingleObject(handle, 6000) == 0 and
              kernel.GetExitCodeProcess(handle, c.byref(code)) and code.value == 0,
              f"Client close failed, code {code.value:#x}")
        content = log.read_bytes()
        success = b"Private viewer modules verified" if args.viewer else b"PASS: regular client connected"
        check(success in content, "COM or local module check failed")
        if args.lab_session and not args.viewer:
            targets = {line for line in content.splitlines()
                       if line.startswith(b"TPList: Set TargetObjectProperty: hr=0x00000000 target=")}
            check(len(targets) >= 2, "Missing the selected object's property binding")
            print("PASS property list bound to two distinct objects")
        print(f"PASS private ActiveX controls and clean {args.close} exit in {time.monotonic() - started:.2f}s")
        if args.close == "window":
            wait("Visitor disconnected after closing client", lambda: "Visitor" not in lobby(), closing=True)
    finally:
        if proc:
            handle = wt.HANDLE(proc.proc)
            if kernel.WaitForSingleObject(handle, 0) == 258:
                kernel.TerminateProcess(handle, 1)
                kernel.WaitForSingleObject(handle, 3000)
            kernel.CloseHandle(handle)
        for ix, worker in reversed(list(enumerate(peers))):
            (server / ("leave" if ix or manager else "stop")).touch()
            try:
                worker.wait(8)
            except subprocess.TimeoutExpired:
                worker.kill()
                worker.wait(4)
        if manager:
            (server / "stop").touch()
            handle = wt.HANDLE(manager.proc)
            code = wt.DWORD()
            try:
                if kernel.WaitForSingleObject(handle, 8000) != 0:
                    kernel.TerminateProcess(handle, 1)
                    kernel.WaitForSingleObject(handle, 3000)
                    raise TimeoutError("Server Manager shutdown")
                check(kernel.GetExitCodeProcess(handle, c.byref(code)) and code.value == 0,
                      f"Server Manager shutdown failed {code.value:#x}")
            finally:
                kernel.CloseHandle(handle)
    check(all(p.returncode == 0 for p in peers), "Worker shutdown failed")
    print("PASS clean worker exits")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", required=True, type=Path, help="Experiment from build.py")
    parser.add_argument("--runtime", required=True, type=Path, help="Matching Lab runtime directory")
    parser.add_argument("--scratch", required=True, type=Path, help="External test directory")
    parser.add_argument("--capture", action="store_true", help="Save the two client window images with Pillow")
    parser.add_argument("--manager", action="store_true", help="Use the Lab build of Server Manager")
    parser.add_argument("--lab-session", action="store_true", help="Test Lab lifecycle and inspector mode")
    parser.add_argument("--movement", action="store_true", help="Hold each movement across renderer sync ticks")
    parser.add_argument("--viewer", action="store_true", help="Compare against the Lab viewer instead of RenderHost")
    parser.add_argument("--close", choices=["window", "leave", "heartbeat"], default="window")
    args = parser.parse_args()
    if args.viewer or args.movement:
        args.lab_session = True
    if args.close != "window" and not args.lab_session:
        parser.error("Automatic client shutdown needs --lab-session")
    scratch = args.scratch.resolve(strict=True)
    if sys.maxsize < 2**32 or any((p / ".git").exists() for p in (scratch, *scratch.parents)):
        parser.error("Use x64 Python and a scratch location outside Git")
    components = () if args.viewer else ("renderhost.exe", "objexplr.dll")
    for filename in (*components, *(name + ".dll" for name in LIBRARIES)):
        checksum = digest(args.client / filename)
        if filename not in components:
            check(digest(args.runtime / filename) == checksum, f"Runtime mismatch for {filename}")
        print(filename, checksum)
    check(b"VWORLDS_NET_BIND" in (args.client / "vwsystem.dll").read_bytes(), "Use a loopback-capable runtime")
    if args.viewer:
        exe = args.runtime / "openvworlds_view.exe"
        check(b"Private viewer modules verified" in exe.read_bytes(), "Missing private Lab viewer")
        print(exe.name, digest(exe))
    else:
        check("VW_TEST_DESKTOP".encode("utf-16-le") in (args.client / "renderhost.exe").read_bytes(),
              "Use the private client build")
    print("runtime.exe", digest(args.runtime / "runtime.exe"))
    if args.manager:
        exe = args.runtime / "openvworlds_server.exe"
        check("VWORLDS_NET_BIND".encode("utf-16-le") in exe.read_bytes(), "Missing the private Server Manager")
        print(exe.name, digest(exe))
    server = Path(tempfile.mkdtemp(prefix="vwcheck-", dir=scratch))
    client = server if args.lab_session else server / "client"
    print("Isolated test", server.name, flush=True)
    shutil.copytree(args.runtime, server, dirs_exist_ok=True)
    for part in ("worlds", "content", "content/Avatar Graphics"):
        (server / part).mkdir()
    subprocess.run([server / "runtime.exe", "create", "0"], cwd=server, env=environment(server), check=True,
                   timeout=20, creationflags=subprocess.CREATE_NO_WINDOW, stdout=subprocess.PIPE,
                   stderr=subprocess.STDOUT)
    if not args.lab_session:
        client.mkdir()
        (client / "worlds").mkdir()
        shutil.copytree(server / "content", client / "content")
        for name in LIBRARIES:
            shutil.copyfile(args.client / (name + ".dll"), client / (name + ".dll"))
    for filename in components:
        shutil.copyfile(args.client / filename, client / filename)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    name = "VWClient-" + uuid.uuid4().hex
    desktop = wt.HANDLE(user.CreateDesktopW(name, None, None, 0, 0x1ff, None))
    check(desktop, "Cannot create test desktop")
    try:
        exercise(server, client, port, desktop, name, args)
    finally:
        user.CloseDesktop(desktop)


if __name__ == "__main__":
    main()
