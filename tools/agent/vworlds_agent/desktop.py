"""Launch and export operations for VWorlds Tools. No window or COM dependencies."""
from __future__ import annotations

import ipaddress
import os
import re
import struct
import subprocess
import unicodedata
from pathlib import Path
from tempfile import TemporaryDirectory

from . import spritegen, xmesh

WORLDS = ("Gallery", "Home", "Landscape", "Office", "Spuck", "DesktopWorld")
RENDERHOST = "RenderHost"
WEBVIEW = {"Edge • Basic": "basic", "Edge • Authoring": "authoring", "Edge • MUD": "mud"}
CLASSIC = {
    "Classic IE • Basic": r"Client\Basic\Client.htm",
    "Classic IE • Authoring": r"Client\html\client.htm",
    "Classic IE • MUD": r"Client\Text\MUD\Client.htm",
}
CLIENTS = (*WEBVIEW, RENDERHOST, *CLASSIC)
NETWORKS = {"Legacy TCP": "legacy", "Modern TCP": "modern"}
BINDINGS = {"This PC (IPv4)": "127.0.0.1", "This PC (IPv6)": "::1", "All interfaces": "any"}
RENDERERS = {"Classic": "classic", "Modern (SDL3)": "modern"}

# Editable world-unit dimensions. The pedestal's tiers use a uniform scale.
DIMENSIONS = {
    "arch": dict(width=4, height=4, depth=0.7, thickness=0.5),
    "box": dict(width=1.2, height=1, depth=1.2),
    "column": dict(radius=0.4, height=4.2),
    "dome": dict(radius=12, height=7),
    "floor": dict(width=16, depth=16),
    "panel": dict(width=2.4, height=3),
    "pedestal": dict(scale=1),
    "ring": dict(major_radius=1.4, minor_radius=0.09),
    "sphere": dict(radius=0.55),
    "spire": dict(radius=0.45, height=1.6),
    "walls": dict(width=16, height=4.5, depth=16),
}
COLORS = {
    "cloak": "#2e266c", "tunic": "#4e4094", "trim": "#e4bc5c",
    "hair": "#1c1836", "skin": "#ecceb8", "glow": "#7ee2ff", "eyes": "#4ac2f4",
}


def public_name(value: str, label: str) -> str:
    """A person's or a world's name, in any alphabet. The clients split their options at spaces and
    look for switches anywhere, and both kinds of names are names of files too."""
    value = unicodedata.normalize("NFC", value.strip())
    if (not value or len(value) > 48 or value.startswith("-") or "--" in value
            or re.search(r'[\s.<>:"/\\|?*]', value) or not value.replace("\u200d", "").isprintable()
            or re.fullmatch(r"con|prn|aux|nul|com[1-9]|lpt[1-9]", value, re.I)):
        raise ValueError(f"{label} needs 1–48 letters of any language, numbers, emoji, underscores or single "
                         "hyphens, without spaces, and can't be a name that Windows reserves, such as CON.")
    return value


def identifier(value: str, label: str) -> str:
    """A name for files that the engine reads, wherever they will be copied."""
    value = value.strip()
    if not re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_-]{0,47}", value) or "--" in value:
        raise ValueError(f"{label} needs 1–48 letters (A–Z), numbers, underscores or single "
                         "hyphens. Start with a letter, number or underscore.")
    if re.fullmatch(r"con|prn|aux|nul|com[1-9]|lpt[1-9]", value, re.I):
        raise ValueError(f"{value} is reserved by Windows. Choose a different {label.lower()}.")
    return value


def server_host(value: str, mode: str) -> str:
    value = value.strip()
    if ":" in value:
        literal = value[1:-1] if value.startswith("[") and value.endswith("]") else value
        if mode != "modern":
            raise ValueError("Use Modern TCP for an IPv6 address. Omit the port number.")
        try:
            if "%" in literal:
                raise ValueError()
            return f"[{ipaddress.IPv6Address(literal)}]"
        except ValueError:
            raise ValueError("Enter an IPv6 address without a port or zone, such as [::1].") from None
    if (len(value) > 253 or "--" in value or
            not all(re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?", k)
                    for k in value.split("."))):
        raise ValueError("Enter a host name or address, such as localhost, without a URL or port.")
    return value


def client_command(root: Path, client: str, host: str, world: str, user: str,
                   sprite: str, network: str) -> list[str]:
    args = ["--server", server_host(host, NETWORKS[network]), "--world", public_name(world, "World"),
            "--user", public_name(user, "User")]
    if client == RENDERHOST:
        stem = sprite.strip()
        if stem.lower().endswith(".spr"):
            stem = stem[:-4]
        name = identifier(stem, "Sprite") + ".spr"
        return [str(root / "bin/renderhost.exe"), "--autoconnect", *args, "--avatar", name, "--cmdwin"]
    if client in WEBVIEW:
        return [str(root / "bin/webclient-wv2.exe"), "--client", WEBVIEW[client],
                *args, "--content", str(root / "content")]
    if client in CLASSIC:
        try:
            "".join(args).encode("mbcs" if os.name == "nt" else "ascii")
        except UnicodeEncodeError:
            raise ValueError("The classic IE clients only open names in the letters of Windows' own "
                             "alphabet. Choose an Edge client or RenderHost.") from None
        return [str(root / "bin/webclient.exe"), "--client", CLASSIC[client], *args]
    raise ValueError("Choose a client.")


def _registered_dll(clsid: str, machine: int) -> Path:
    if os.name != "nt":
        raise OSError("Running VWorlds requires Windows.")
    import winreg
    view = winreg.KEY_WOW64_64KEY if machine == 0x8664 else winreg.KEY_WOW64_32KEY
    with winreg.OpenKey(winreg.HKEY_CLASSES_ROOT, rf"CLSID\{clsid}\InprocServer32",
                        0, winreg.KEY_READ | view) as key:
        return Path(os.path.expandvars(winreg.QueryValueEx(key, "")[0]).strip('"'))


def require_modern_runtime(binary: Path) -> None:
    """An older COM server silently ignores the request to listen on loopback only."""
    dll = binary.with_name("vwsystem.dll")
    machine = _machine(binary)
    if _machine(dll) != machine or b"VWORLDS_NET_BIND\0" not in dll.read_bytes():
        raise ValueError("This release lacks matching Modern TCP support. Choose an updated build.")
    # VWServer and FastComm for hosting, VWComm for joining (vwsystem.idl).
    classes = (("{F8584902-00F4-11D0-A516-00AA00B595DB}", "{00F5F3D4-95A0-4E8E-88BA-C7DB1F836CCB}")
               if binary.name.lower() == "serverv2.exe" else ("{7736D441-DBD6-11CF-A516-00AA00B595DB}",))
    try:
        for clsid in classes:
            if _registered_dll(clsid, machine).resolve() != dll.resolve():
                raise ValueError("Windows has a different VWorlds runtime registered. "
                                 "Choose its release folder or install this build before using Modern TCP.")
    except OSError as exc:
        raise OSError("Modern TCP needs the matching registered runtime. Run this release's "
                      "installer or install.bat before launching.") from exc


def launch(args: list[str], network: str, renderer: str, binding: str) -> subprocess.Popen:
    """Start only the requested program. Keep other sessions and the parent environment intact."""
    binary = Path(args[0])
    if not binary.is_absolute() or not binary.is_file():
        raise FileNotFoundError(f"Missing {binary}. Select the extracted VWorlds release folder "
                                "that contains bin, content and scripts.")
    env = dict(os.environ, VWORLDS_NET_MODE=NETWORKS[network], VWORLDS_RENDER_MODE=RENDERERS[renderer])
    if NETWORKS[network] == "modern":
        require_modern_runtime(binary)
        if binary.name.lower() == "serverv2.exe":
            env["VWORLDS_NET_BIND"] = BINDINGS[binding]
    return subprocess.Popen(args, cwd=binary.parent, env=env)


def registered_worlds(root: Path) -> Path:
    """Resolve the runtime's actual writable directory before invoking the legacy world creator."""
    if os.name != "nt":
        raise OSError("Running VWorlds requires Windows. Mesh and avatar exports work here.")
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\V-Worlds\Paths") as key:
            content = winreg.QueryValueEx(key, "ContentPath")[0]
            worlds = winreg.QueryValueEx(key, "WorldPath")[0]
    except OSError as exc:
        raise OSError("VWorlds paths are missing. Run the installer or install.bat first.") from exc
    if Path(content).resolve() != (root / "content").resolve():
        raise ValueError(f"The registered content folder is {content}. Choose its parent release "
                         "folder or install the selected build first.")
    if not worlds.endswith("\\") or not Path(worlds).is_absolute() or not Path(worlds).is_dir():
        raise ValueError("The installed WorldPath is invalid. Repair the VWorlds installation.")
    return Path(worlds)


def _machine(path: Path) -> int:
    with path.open("rb") as binary:
        binary.seek(0x3C)
        binary.seek(int.from_bytes(binary.read(4), "little"))
        header = binary.read(6)
    if header not in (b"PE\0\0\x4c\x01", b"PE\0\0\x64\x86"):
        raise ValueError(f"Cannot identify {path.name} as a Win32 or x64 build.")
    return int.from_bytes(header[4:], "little")


def sample_command(root: Path, worlds: Path, world: str) -> tuple[list[str], Path]:
    if world not in WORLDS:
        raise ValueError("Select a sample from the World list before creating it.")
    target = worlds / f"{world}.vwc"
    # Client.ConnectLocal enables overwrite internally. Never offer to rebuild an existing world.
    if os.path.lexists(target) or os.path.lexists(worlds / f"{world}.bak.vwc"):
        raise FileExistsError(f"{world} already has a checkpoint or backup. Start the server "
                              "to use the existing world.")
    if _machine(root / "bin/vwsystem.dll") == 0x14C:
        system = "SysWOW64" if os.environ.get("PROCESSOR_ARCHITEW6432") or struct.calcsize("P") == 8 else "System32"
    else:
        system = "Sysnative" if struct.calcsize("P") == 4 else "System32"
    host = Path(os.environ.get("SystemRoot", r"C:\Windows")) / system / "cscript.exe"
    script = (["create_desktopworld.vbs"] if world == "DesktopWorld"
              else ["create_allworlds.vbs", world])
    return [str(host), "//B", "//NoLogo", "//T:90", str(root / "scripts" / script[0]), *script[1:]], target


def create_sample(root: Path, worlds: Path, world: str) -> Path:
    if registered_worlds(root) != worlds:
        raise ValueError("Installed world folder changed. Check the release folder and try again.")
    args, target = sample_command(root, worlds, world)
    result = subprocess.run(args, cwd=root / "bin", capture_output=True, text=True,
                            errors="replace", creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode or not target.is_file() or target.stat().st_size == 0:
        raise OSError("No complete checkpoint was confirmed. Check write access, COM registration "
                      "and Windows VBScript support.\n" + (result.stderr or result.stdout)[-400:])
    return target


def make_mesh(kind: str, dimensions: dict, texture_file: str) -> xmesh.XMesh:
    if kind not in DIMENSIONS or dimensions.keys() != DIMENSIONS[kind].keys():
        raise ValueError("Choose a shape and fill in its dimensions.")
    params = {}
    for key, value in dimensions.items():
        try:
            size = float(value)
            if not 0.01 <= size <= 1000:
                raise ValueError()
        except (ValueError, TypeError, OverflowError):
            raise ValueError(f"{key.replace('_', ' ').capitalize()} must be 0.01 to 1000.") from None
        params[key] = size
    if kind == "arch":
        if params["width"] / 2 - params["thickness"] < 0.3:
            raise ValueError("Leave at least 0.6 units between the pillars.")
        if params["height"] < params["width"] / 2 + 0.5:
            raise ValueError("Height must be at least half the width plus 0.5.")
    if kind == "ring" and params["minor_radius"] >= params["major_radius"]:
        raise ValueError("Minor radius must be smaller than major radius.")
    scale = params.pop("scale", 1)
    mesh = xmesh.build_mesh_by_kind(kind, texture=texture_file, **params)
    if scale != 1:
        mesh.vertices = [(x * scale, y * scale, z * scale) for x, y, z in mesh.vertices]
    return mesh


def avatar_frame(frame: int, colors: dict) -> bytes:
    return spritegen.encode_gif89a(128, 128, spritegen._build_palette(colors),
                                   [spritegen._render_avatar_frame(frame)])


def _export(folder: Path, filenames: list[str], generate) -> list[Path]:
    """Finish encoding first. Use exclusive creation so even a late collision cannot overwrite."""
    if not folder.is_absolute() or not folder.is_dir():
        raise ValueError("Choose an existing output folder.")
    targets = [folder / f for f in filenames]
    for path in targets:
        if os.path.lexists(path):
            raise FileExistsError(f"{path.name} already exists. Choose a different name or folder.")
    with TemporaryDirectory(prefix="vw-export-") as scratch:
        generate(Path(scratch))
        written = []
        try:
            for path in targets:
                data = (Path(scratch) / path.name).read_bytes()
                with path.open("xb") as out:
                    written.append(path)
                    out.write(data)
        except OSError:
            for path in written:
                path.unlink(missing_ok=True)
            raise
    return targets


def export_mesh(folder: Path, name: str, kind: str, dimensions: dict, pattern: str) -> list[Path]:
    name = identifier(name, "File name")
    mesh = make_mesh(kind, dimensions, name + ".bmp")
    mesh.name = name

    def generate(tmp):
        mesh.save(str(tmp / (name + ".x")))
        xmesh.generate_bmp_texture(pattern, str(tmp / (name + ".bmp")))

    return _export(folder, [name + ".x", name + ".bmp"], generate)


def export_avatar(folder: Path, name: str, colors: dict, sheet: bool) -> list[Path]:
    stem = identifier(name, "Avatar name").lower()
    names = [stem + ".spr", stem + ".gif", "t" + stem + ".gif"]
    if sheet:
        names.append(stem + "-frames.png")

    def generate(tmp):
        spritegen.generate_sprite_avatar(str(tmp), stem, colors, str(tmp / names[-1]) if sheet else None)

    return _export(folder, names, generate)
