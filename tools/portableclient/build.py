"""Build a standalone x64 Windows RenderHost experiment outside the source tree."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[1]
sys.path.insert(0, str(HERE.parent / "runtimecheck"))
import run


CONTROLS = {
    "vwrendvw": ("vwocx/vwrendvw/vwrendvw.odl", {"{44fac783-0ca4-11d0-89a9-00a0c9054129}"}),
    "objexplr": ("vwocx/objexplr/objexplr.odl", {"{ef7d6571-0161-11d2-88be-00c04fc32ef3}",
                                               "{ef7d655d-0161-11d2-88be-00c04fc32ef3}"}),
}
DLLS = (*run.LIBRARIES, "d3drm", *CONTROLS)


def manifest(folder):
    aliases = ("RenderRoot", "Render3D", "Render2D", "Frame", "PickData", "NavigationTool3D", "PickTool")
    names = dict(run.PROGIDS, **{"VW" + name: f"VWSYSTEM.{name}.1" for name in aliases})
    libraries = dict(run.LIBRARIES, **{name: odl for name, (odl, _) in CONTROLS.items()})
    run.build_manifest(folder, progids=names, libraries=libraries)
    path = folder / "runtime.manifest"
    ns = "urn:schemas-microsoft-com:asm.v1"
    ET.register_namespace("", ns)
    tree = ET.parse(path)
    tree.find(f"{{{ns}}}assemblyIdentity").set("name", "OpenVWorlds.RenderHost")
    for name, (_, required) in CONTROLS.items():
        controls = tree.findall(f"{{{ns}}}file[@name='{name}.dll']/{{{ns}}}comClass")
        if not required.issubset({c.get("clsid") for c in controls}):
            raise ValueError(f"Missing ActiveX mappings for {name}")
        for control in controls:
            control.set("threadingModel", "Apartment")
    tree.write(path, encoding="utf-8", xml_declaration=True)
    return path


def build(binary, output):
    output.mkdir(exist_ok=False)
    for base in DLLS:
        dll = output / (base + ".dll")
        shutil.copyfile(binary / dll.name, dll)
        run.require_matching_pe(dll)
    if b"VWORLDS_NET_BIND" not in (output / "vwsystem.dll").read_bytes():
        raise ValueError("Use the matching loopback-capable build")
    exe = output / "renderhost.exe"
    with tempfile.TemporaryDirectory(prefix="client-build-", dir=output.parent) as name:
        work = Path(name)
        env = dict(os.environ, TEMP=name, TMP=name)
        application = manifest(work)
        flags = ("WIN32", "_WINDOWS", "_WIN32_WINNT=0x0601", "WINVER=0x0601",
                 "_AFXDLL", "_ATL_APARTMENT_THREADED", "_ATL_ALLOW_DEPRECATED_FUNCTIONS",
                 "_SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS", "_WINSOCK_DEPRECATED_NO_WARNINGS",
                 "DIRECT3D_VERSION=0x0700", "NDEBUG", "OPENVWORLDS_PORTABLECLIENT")
        includes = ("vwcommon", ".", "vwobject",
                    "third_party/d3drm_legacy/x86/include_d3drm_only", "d3drm_sdl3/include")
        ids = ("vwobject", "vwuiobjs", "vwprop", "vwclient", "vwrender")
        subprocess.run([
            "cl.exe", "/nologo", "/MD", "/O1", "/EHsc", "/std:c++17", "/W3",
            *("/D" + flag for flag in flags), *("/I" + str(SOURCE / i) for i in includes),
            SOURCE / "renderhost/renderhost.cpp", SOURCE / "renderhost/spuck.cpp",
            *(SOURCE / "vwcommon" / f"{name}_i.c" for name in ids),
            "/Fe:" + str(exe), "/link", "/SUBSYSTEM:WINDOWS", "/MANIFEST:NO",
            "ole32.lib", "oleaut32.lib", "uuid.lib", "user32.lib", "gdi32.lib",
            "shell32.lib", "advapi32.lib", "comdlg32.lib", "ws2_32.lib"
        ], cwd=work, check=True, timeout=150, env=env)
        run.require_matching_pe(exe)
        subprocess.run(["mt.exe", "-nologo", "-manifest", application,
                        f"-outputresource:{exe};#1"], cwd=work, check=True, timeout=30, env=env)
    for name in ("worlds", "content", "content/Avatar Graphics"):
        (output / name).mkdir()
    print("Built x64 RenderHost with local ActiveX mappings")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, type=Path, help="Matching V-Worlds SDL3 x64 binaries")
    parser.add_argument("--out", required=True, type=Path, help="New external client folder")
    args = parser.parse_args()
    out = args.out.resolve()
    if (sys.platform != "win32" or sys.maxsize < 2**32 or out.is_relative_to(SOURCE)
            or any((p / ".git").exists() for p in (out, *out.parents))
            or not out.parent.is_dir() or out.exists()):
        parser.error("Use x64 Windows Python and a new client folder outside Git")
    build(args.bin.resolve(strict=True), out)
