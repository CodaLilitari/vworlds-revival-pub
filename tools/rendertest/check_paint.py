"""Exercise an instrumented OCX on a private desktop with the two native Lab players."""
import argparse
import ctypes as c
from ctypes import wintypes as w
from hashlib import sha256
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import time
import uuid


class Startup(c.Structure):
    _fields_ = [
        ("size", w.DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR),
        ("title", w.LPWSTR), ("fields", w.DWORD * 8), ("show", w.WORD),
        ("reserved_size", w.WORD), ("buffer", w.LPVOID), ("io", w.HANDLE * 3),
    ]


class Process(c.Structure):
    _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE),
                ("pid", w.DWORD), ("tid", w.DWORD)]


def verify(condition, message):
    if not condition:
        raise RuntimeError(message)


def private_run(args):
    name = "Lab-Paint-" + uuid.uuid4().hex
    user.CreateDesktopW.restype = w.HANDLE
    desktop = user.CreateDesktopW(name, None, None, 0, 0x1ff, None)
    if not desktop:
        raise c.WinError(c.get_last_error())
    try:
        startup, proc = Startup(), Process()
        startup.size, startup.desktop = c.sizeof(startup), name
        command = [sys.executable, "-I", "-B", str(Path(__file__).resolve()),
                   str(args.lab), str(args.runtime), str(args.ocx), str(args.scratch), "--desktop", name]
        buffer = c.create_unicode_buffer(subprocess.list2cmdline(command))
        if not kernel.CreateProcessW(sys.executable, buffer, None, None, False,
                                     subprocess.CREATE_NO_WINDOW, None, str(args.scratch),
                                     c.byref(startup), c.byref(proc)):
            raise c.WinError(c.get_last_error())
        try:
            # Each stage and process also has its own shorter timeout.
            if kernel.WaitForSingleObject(w.HANDLE(proc.process), 240000) != 0:
                raise TimeoutError("The private test is still running. Check its dedicated scratch path.")
            code = w.DWORD()
            if not kernel.GetExitCodeProcess(w.HANDLE(proc.process), c.byref(code)):
                raise c.WinError(c.get_last_error())
            log = args.scratch / (name + ".log")
            if log.is_file():
                print(log.read_text(encoding="utf8"), end="")
            return code.value
        finally:
            kernel.CloseHandle(w.HANDLE(proc.thread))
            kernel.CloseHandle(w.HANDLE(proc.process))
    finally:
        user.CloseDesktop(w.HANDLE(desktop))


def wait(app, label, predicate):
    deadline = time.monotonic() + 55
    while time.monotonic() < deadline:
        state = app.poll()
        verify(state["status"] != "error", state["message"])
        if state["status"] == "ready" and predicate(state):
            return state
        time.sleep(0.03)
    raise TimeoutError(label)


def exercise(args):
    user.GetThreadDesktop.restype = w.HANDLE
    desktop = user.GetThreadDesktop(kernel.GetCurrentThreadId())
    proof = c.create_unicode_buffer(150)
    ok = user.GetUserObjectInformationW(w.HANDLE(desktop), 2, proof, c.sizeof(proof), c.byref(w.DWORD()))
    verify(ok and proof.value == args.desktop and proof.value.startswith("Lab-Paint-"),
           "Refusing to launch outside the test desktop")
    sys.path.insert(0, str(args.lab))
    controller = runpy.run_path(str(args.lab / "lab.pyw"))["LocalWorld"]

    class Session(controller):
        def host(self, root):
            self.working_dir = root
            super().host(root)

    tempfile.tempdir = str(args.scratch)
    print("OCX SHA256", sha256(args.ocx.read_bytes()).hexdigest(), flush=True)
    failed = []
    with tempfile.TemporaryDirectory(dir=args.scratch) as temporary:
        scratch = Path(temporary)
        runtime = scratch / "runtime"
        shutil.copytree(args.runtime, runtime)
        shutil.copy2(args.ocx, runtime / "vwrendvw.dll")
        for mode, marker in (("sync", "valid=1 delivered=1"), ("early", "Simulated paint CoInitialize failure")):
            os.environ["LAB_JOIN_PROBE"] = mode
            session = Session(runtime, scratch / mode)
            try:
                session.start()
                wait(session, "login", lambda s: len(s["players"]) == 2)
                session.send("view", "Alice", explorer=False)
                wait(session, "Viewer", lambda s: session.view_status == "3D view open")
                session.send("profile", "Alice", text=mode)
                session.restart(save=True)
                state = wait(session, "restart", lambda s: len(session.snapshots()) == 1)
                verify(state["players"][0]["description"] == mode, "Profile did not survive restart")
                evidence = (session.working_dir / "join.log").read_text().strip()
                verify(marker in evidence, evidence)
                print("PASS", mode, evidence, flush=True)
            except Exception as err:
                failed.append(mode)
                print("FAIL", mode, err, flush=True)
            finally:
                session.close()
    return int(bool(failed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lab", type=lambda s: Path(s).resolve(strict=True), help="OpenVWorlds' folder lab")
    parser.add_argument("runtime", type=lambda s: Path(s).resolve(strict=True), help="a built Lab's folder runtime")
    parser.add_argument("ocx", type=lambda s: Path(s).resolve(strict=True))
    parser.add_argument("scratch", type=lambda s: Path(s).resolve(strict=True))
    parser.add_argument("--desktop", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if sys.platform != "win32" or c.sizeof(c.c_void_p) != 8:
        parser.error("Use Windows x64 Python")
    if not args.scratch.is_dir() or any((v / ".git").exists() for v in (args.scratch, *args.scratch.parents)):
        parser.error("Choose an existing scratch folder outside Git")
    user = c.WinDLL("user32", use_last_error=True)
    kernel = c.WinDLL("kernel32", use_last_error=True)
    if args.desktop:
        with (args.scratch / (args.desktop + ".log")).open("x", encoding="utf8") as log:
            sys.stdout = sys.stderr = log
            try:
                outcome = exercise(args)
            except Exception:
                import traceback
                traceback.print_exc()
                outcome = 1
    else:
        outcome = private_run(args)
    sys.exit(outcome)
