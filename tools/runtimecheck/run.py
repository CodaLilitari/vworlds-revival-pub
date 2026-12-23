"""Run a registration-free V-Worlds round trip with fresh, disposable test data."""

import argparse
import ctypes
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
from sysconfig import get_platform
import tempfile
import time
import uuid
import xml.etree.ElementTree as ET


HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[1]
ARCH = "amd64" if sys.maxsize > 2**32 else "x86"
LIBRARIES = {
    "vwsystem": "vwsystem/vwsystem.idl",
    "vwmm": "vwmm/vwmm.idl",
    "vwfound": "vwcommon/vwfound.idl",
    "vwstudio": "vwstudio/vwstudio.idl",
    "d2d": "vwcommon/d2d.idl",
}
# Only publish the late-bound names used by this fixture. In particular,
# VWSYSTEM.Thing.1 denotes ThingExemplar here, not the internal Thing coclass.
PROGIDS = {
    "VWClient": "VWSYSTEM.Client.1",
    "VWServer": "VWSYSTEM.Server.1",
    "SystemExemplar": "VWSYSTEM.SystemEx.1",
    "MultimediaExemplar": "VWSYSTEM.MultimediaEx.1",
    "StudioExemplar": "VWSTUDIO.StudioEx.1",
    "FoundationExemplars": "VWEXEMP.FoundationExemplars.1",
    **{f"{name}Exemplar": f"VWSYSTEM.{name}.1" for name in (
        "Thing", "Artifact", "Avatar", "Host", "Room", "Portal", "IWPortal",
        "StateMachine", "WebPage",
    )},
}


def build_manifest(folder, *, progids=PROGIDS, libraries=LIBRARIES):
    """Embed the selected COM mappings for this interpreter's architecture."""
    assembly = ET.Element("assembly", xmlns="urn:schemas-microsoft-com:asm.v1",
                          manifestVersion="1.0")
    ET.SubElement(assembly, "assemblyIdentity", name="VW.RuntimeTest",
                  version="1.0.0.0", type="win32", processorArchitecture=ARCH)
    required = set(progids)
    for dll, idl in libraries.items():
        file = ET.SubElement(assembly, "file", name=dll + ".dll")
        source = (SOURCE / idl).read_text(encoding="cp1252", errors="replace")
        source = re.sub(r"//.*|/\*[\s\S]*?\*/", "", source)
        tlbid = None
        for ident, kind, name in re.findall(
                r"\buuid\(\s*([\da-fA-F-]+)\s*\)[^\]]*\]\s*(library|coclass)\s+(\w+)",
                source):
            guid = "{" + str(uuid.UUID(ident)) + "}"
            if kind == "library":
                tlbid = guid
                ET.SubElement(file, "typelib", tlbid=tlbid, version="1.0", helpdir="")
            else:
                cls = ET.SubElement(file, "comClass", clsid=guid,
                                    threadingModel="Both", tlbid=tlbid)
                if name in progids:
                    cls.set("progid", progids[name])
                    required.remove(name)
        if not tlbid:
            raise ValueError(f"Missing type library in {idl}")
    if required:
        raise ValueError(f"Missing classes in the source IDLs: {sorted(required)}")
    # UTF-8 for the engine's 8-bit paths, as in compat/utf8.manifest: a home can have a name in any language.
    settings = ET.SubElement(ET.SubElement(assembly, "application", xmlns="urn:schemas-microsoft-com:asm.v3"),
                             "windowsSettings")
    ET.SubElement(settings, "activeCodePage",
                  xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings").text = "UTF-8"
    ET.ElementTree(assembly).write(folder / "runtime.manifest", encoding="utf-8",
                                   xml_declaration=True)


def require_matching_pe(path):
    """The worker, runtime and interpreter must agree before loading any code."""
    with path.open("rb") as stream:
        stream.seek(60)
        stream.seek(int.from_bytes(stream.read(4), "little"))
        header = stream.read(6)
    target = b"\x64\x86" if ARCH == "amd64" else b"\x4c\x01"
    if header != b"PE\0\0" + target:
        raise ValueError(f"{path.name} does not match {ARCH} Python. "
                         "Use matching Native Tools, CPython and runtime DLLs.")


def prepare(args, folder):
    for name in (*LIBRARIES, "d3drm"):
        local = folder / (name + ".dll")
        shutil.copyfile(args.bin / local.name, local)
        require_matching_pe(local)
    if b"VWORLDS_NET_BIND" not in (folder / "vwsystem.dll").read_bytes():
        raise RuntimeError("Expected a matching modern vwsystem.dll with loopback binding")
    for name in ("worlds", "content", "content/Avatar Graphics"):
        (folder / name).mkdir()
    build_manifest(folder)
    subprocess.run(["cl.exe", "/nologo", "/MT", "/EHsc", "/Fe:runtime.exe",
                    HERE / "runtime_worker.cpp", "/link", "/MANIFEST:NO"],
                   cwd=folder, check=True, timeout=60)
    require_matching_pe(folder / "runtime.exe")
    subprocess.run(["mt.exe", "-nologo", "-manifest", "runtime.manifest",
                    "-outputresource:runtime.exe;#1"], cwd=folder, check=True, timeout=30)
    if args.cross_host:
        for name in ("server", "clients"):
            host = folder / name
            host.mkdir()
            for dll in folder.glob("*.dll"):
                shutil.copyfile(dll, host / dll.name)
            shutil.copyfile(folder / "runtime.exe", host / (name + ".exe"))


def check(args, folder):
    prepare(args, folder)
    print(f"Runtime and worker {ARCH}, CPython {sys.version.split()[0]}, "
          f"cross-host {args.cross_host}", flush=True)
    # Use this interpreter's exact DLL even when invoked inside a venv.
    python = ctypes.create_unicode_buffer(32768)
    length = ctypes.windll.kernel32.GetModuleFileNameW(
        ctypes.c_void_p(sys.dllhandle), python, len(python))
    if not 0 < length < len(python):
        raise RuntimeError("Could not locate the active CPython DLL")
    env = dict(os.environ, VWORLDS_NET_MODE="modern", VWORLDS_NET_BIND="127.0.0.1",
               TEMP=str(folder), TMP=str(folder), TMPDIR=str(folder))

    def command(role, phase=0, port=0):
        host = role if args.cross_host and role != "create" else "runtime"
        directory = folder if host == "runtime" else folder / host
        return [directory / (host + ".exe"), python.value, "-I", "-S", "-B", "-u",
                HERE / "exercise.py", SOURCE / "tools/agent", role, str(phase), str(port)]

    subprocess.run(command("create"), cwd=folder, env=env, check=True, timeout=25)
    world = folder / "worlds" / "runtimecheck.vwc"
    print(f"Saved {world.stat().st_size:,} bytes, starting the server", flush=True)
    for phase in (1, 2):
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        ready = folder / f"ready-{phase}"
        server = subprocess.Popen(command("server", phase, port), cwd=folder, env=env)
        try:
            deadline = time.monotonic() + 12
            while not ready.exists():
                if server.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError("The isolated server did not start")
                time.sleep(0.02)
            subprocess.run(command("clients", phase, port), cwd=folder, env=env,
                           check=True, timeout=30)
        finally:
            (folder / f"stop-{phase}").touch()
            try:
                result = server.wait(timeout=10)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait(timeout=5)
                raise
        if result:
            raise RuntimeError(f"The server exited with {result}")
    print("PASS  Chat, whisper visibility, movement and persistence verified across a restart.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, help="Matching trusted runtime DLL directory")
    parser.add_argument("--scratch", type=Path, required=True, help="Existing folder outside Git")
    parser.add_argument("--cross-host", action="store_true",
                        help="Use different executables and DLL copies for creation, hosting and login")
    args = parser.parse_args()
    if (sys.platform != "win32" or get_platform() not in ("win32", "win-amd64")
            or sys.implementation.name != "cpython"):
        parser.error("Run with x86 or x64 CPython on Windows")
    if not all(shutil.which(tool) for tool in ("cl.exe", "mt.exe")):
        parser.error("Use a matching Native Tools command prompt with the Windows SDK")
    scratch = args.scratch.resolve(strict=True)
    if (not scratch.is_dir() or scratch.is_relative_to(SOURCE)
            or any((p / ".git").exists() for p in [scratch, *scratch.parents])):
        parser.error("--scratch must be an existing folder outside the source tree and Git")
    with tempfile.TemporaryDirectory(dir=scratch, prefix="vwcheck-") as folder:
        check(args, Path(folder))


if __name__ == "__main__":
    main()
