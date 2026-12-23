#!/usr/bin/env python3
"""Stage and self-verify V-Worlds Revival portable release distributions.

Supports three build variants:
  - win32-classic : 32-bit (x86) binaries + Microsoft legacy d3drm.dll
  - win32-sdl3    : 32-bit (x86) binaries + clean-room SDL3-backed d3drm.dll
  - x64-sdl3      : 64-bit (x64) binaries + clean-room SDL3-backed d3drm.dll

Used by both `.github/workflows/ci.yml` (per-push packaging verification)
and `.github/workflows/build-release.yml` (tagged GitHub Releases).
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import struct
import sys
import zipfile
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

PE_MACHINE_X86 = 0x014C
PE_MACHINE_X64 = 0x8664

REQUIRED_COM_DLLS: Tuple[str, ...] = (
    "vwsystem.dll",
    "d2d.dll",
    "vwmm.dll",
    "vwfound.dll",
    "vwprops.dll",
    "vwstudio.dll",
    "vwrendvw.dll",
    "objexplr.dll",
    "uictrl.dll",
)

REQUIRED_EXES: Tuple[str, ...] = (
    "renderhost.exe",
    "serverV2.exe",
    "sengine.exe",
    "webclient.exe",
    "webclient-wv2.exe",
)

OPTIONAL_EXES: Tuple[str, ...] = (
    "wdbtest.exe",
)

REQUIRED_ROOT_BATS: Tuple[str, ...] = (
    "install.bat",
    "uninstall.bat",
    "launch.bat",
    "launch_multiuser.bat",
    "launch_webclient.bat",
    "launch_webclient_wv2.bat",
)

REQUIRED_VBS_SCRIPTS: Tuple[str, ...] = (
    "create_allworlds.vbs",
    "create_desktopworld.vbs",
    "agent_smoke.vbs",
)

REQUIRED_CONTENT_MARKERS: Tuple[str, ...] = (
    "content/Client/Basic/Client.htm",
    "content/Client/Text/MUD/Client.htm",
    "content/Client-WV2/basic/index.html",
    "content/Client-WV2/mud/index.html",
    "content/Client-WV2/authoring/index.html",
    "content/Client-WV2/shared/bridge.js",
)

# Software inside our binaries whose license asks for its notice to travel along, and where the build
# keeps that license. The last entry is the renderer it comes with, or None for every variant.
THIRD_PARTY: Tuple[Tuple[str, str, Optional[str]], ...] = (
    ("QuickJS-ng (in vwsystem.dll, sengine.exe and webclient-wv2.exe)", "_deps/quickjs_ng-src/LICENSE", None),
    ("Microsoft Edge WebView2 SDK (in webclient-wv2.exe)", "webview2_sdk/*/LICENSE.txt", None),
    ("The WebView2 SDK's own notices", "webview2_sdk/*/NOTICE.txt", None),
    ("SDL 3 (in d3drm.dll)", "_deps/sdl3-src/LICENSE.txt", "sdl3"),
    ("HIDAPI (in SDL 3)", "_deps/sdl3-src/src/hidapi/LICENSE-bsd.txt", "sdl3"),
    ("yuv2rgb (in SDL 3)", "_deps/sdl3-src/src/video/yuv2rgb/LICENSE", "sdl3"),
)
# The same for data in our own pages, whose license is in the repository.
THIRD_PARTY_CONTENT: Tuple[Tuple[str, str], ...] = (
    ("The names of emoji (in content/Client-WV2/shared/emoji-data.js)", "content/Client-WV2/shared/emoji-license.txt"),
)
NOTICES_NAME = "THIRD-PARTY-NOTICES.txt"
# VWorlds.exe contains the Python that it was made with, and that is the one which runs this script.
PYTHON_LICENSE = Path(sys.base_prefix) / "LICENSE.txt"

VARIANT_SPECS: Dict[str, Dict[str, object]] = {
    "win32-classic": {
        "arch": "x86",
        "pe_machine": PE_MACHINE_X86,
        "d3drm_kind": "legacy",
        "title": "Win32 Classic (x86 + Legacy Microsoft d3drm.dll)",
    },
    "win32-sdl3": {
        "arch": "x86",
        "pe_machine": PE_MACHINE_X86,
        "d3drm_kind": "sdl3",
        "title": "Win32 SDL3 (x86 + Clean-Room SDL3 d3drm.dll)",
    },
    "x64-sdl3": {
        "arch": "x64",
        "pe_machine": PE_MACHINE_X64,
        "d3drm_kind": "sdl3",
        "title": "x64 SDL3 (64-bit + Clean-Room SDL3 d3drm.dll)",
    },
}


def read_pe_machine(path: Path) -> int:
    """Return the PE COFF Machine field (0x014C for x86, 0x8664 for x64)."""
    data = path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise ValueError(f"{path} is not a valid MZ/PE binary")
    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_offset + 6 > len(data) or data[pe_offset : pe_offset + 4] != b"PE\x00\x00":
        raise ValueError(f"{path} has invalid PE header at 0x{pe_offset:x}")
    return struct.unpack_from("<H", data, pe_offset + 4)[0]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def load_exclude_patterns(exclude_file: Path) -> List[str]:
    if not exclude_file.is_file():
        return []
    patterns: List[str] = []
    for raw in exclude_file.read_text(encoding="utf-8", errors="replace").splitlines():
        token = raw.strip().replace("\\", "/")
        if token and not token.startswith("#"):
            patterns.append(token.lower())
    return patterns


def is_excluded_relpath(rel_posix: str, patterns: Sequence[str]) -> bool:
    check = "/" + rel_posix.lstrip("/").lower()
    for pat in patterns:
        if pat in check:
            return True
    return False


def build_portable_readme(variant: str, version: str) -> str:
    spec = VARIANT_SPECS[variant]
    arch = spec["arch"]
    d3drm_kind = spec["d3drm_kind"]
    title = spec["title"]
    renderer_note = (
        "  This package ships the clean-room SDL3-backed d3drm.dll facade.\n"
        "  Set VWORLDS_RENDER_MODE=modern for smooth textures, or leave it\n"
        "  unset / set to 'classic' for the original D3DRM look.\n"
        if d3drm_kind == "sdl3"
        else "  This package ships Microsoft's legacy 32-bit d3drm.dll runtime\n"
        "  for classic compatibility alongside d2d.dll and all blank-view fixes.\n"
    )
    return (
        f"VWorlds Revival — {title}\n"
        f"Release: {version}\n"
        "====================================================================\n\n"
        "Built with Virtual Worlds technology developed by Microsoft Research\n"
        "and contributors (http://www.vworlds.org/).\n\n"
        "Quick Start:\n"
        "  1. Extract the full archive to any folder (do not run from inside the zip).\n"
        f"  2. Right-click install.bat -> Run as administrator (registers {arch} COM\n"
        "     DLLs including d2d.dll and writes registry content/world paths).\n"
        "  3. Open VWorlds.exe. It makes a sample world, starts a server, opens any of\n"
        "     the clients, and builds meshes and avatars (docs\\tools-gui.md).\n"
        "     Or launch a client on a sample world directly:\n"
        "       launch_webclient_wv2.bat [World] [basic|mud|authoring]\n"
        "           Modern Microsoft Edge WebView2 HTML5/ES6 client (recommended).\n"
        "       launch.bat [World]\n"
        "           MFC renderhost.exe with Command Window and Object Explorer.\n"
        "       launch_webclient.bat [World]\n"
        "           Classic 1999 IE WebBrowser HTML+VBScript client.\n"
        "       launch_multiuser.bat [World]\n"
        "           Starts serverV2.exe and two renderhost clients (Alice & Bob).\n"
        "  4. Run uninstall.bat as Administrator before deleting or moving the folder.\n\n"
        "Renderer:\n"
        f"{renderer_note}\n"
        "In-World Scripting:\n"
        "  QuickJS-ng (with automatic VBScript->JavaScript transpilation) is built\n"
        "  into vwsystem.dll, sengine.exe, and webclient-wv2.exe. It activates\n"
        "  automatically if Windows 11 removes VBScript (FoD), or you can opt in\n"
        "  explicitly with VWORLDS_SCRIPT_ENGINE=quickjs.\n"
        "  Modern Python world-creation scripts are included in scripts\\py\\.\n"
    )


def collect_notices(repo_root: Path, build_tree: Path, d3drm_kind: str) -> str:
    parts = [
        "Third-party notices for VWorlds Revival\n\n"
        "V-Worlds itself is under license.txt. It also contains the software and data below,\n"
        "each under its own license.\n"
    ]
    places = [(title, build_tree, pattern) for title, pattern, only_with in THIRD_PARTY
              if only_with in (None, d3drm_kind)]
    places += [(title, repo_root, pattern) for title, pattern in THIRD_PARTY_CONTENT]
    for title, root, pattern in places:
        found = sorted(root.glob(pattern))
        if not found:
            raise FileNotFoundError(f"No license for {title}: expected {root / pattern}")
        text = found[-1].read_text(encoding="utf-8-sig", errors="replace").strip()
        parts.append(f"{'=' * 78}\n{title}\n{'=' * 78}\n\n{text}\n")
    return "\n".join(parts)


def find_case_insensitive(directory: Path, filename: str) -> Optional[Path]:
    direct = directory / filename
    if direct.is_file():
        return direct
    target = filename.lower()
    for entry in directory.iterdir():
        if entry.is_file() and entry.name.lower() == target:
            return entry
    return None


def stage_release(
    *,
    repo_root: Path,
    build_dir: Path,
    variant: str,
    out_dir: Path,
    zip_path: Optional[Path] = None,
    version: str = "dev",
    skip_content: bool = False,
    launcher: Optional[Path] = None,
) -> Dict[str, object]:
    if variant not in VARIANT_SPECS:
        raise ValueError(f"Unknown variant {variant!r}; expected one of {sorted(VARIANT_SPECS)}")

    spec = VARIANT_SPECS[variant]
    expected_machine = int(spec["pe_machine"])
    d3drm_kind = str(spec["d3drm_kind"])

    if out_dir.exists() and any(out_dir.iterdir()):
        raise FileExistsError(f"Choose an empty staging folder to preserve existing worlds: {out_dir}")
    bin_dir = out_dir / "bin"
    worlds_dir = out_dir / "worlds"
    avatars_dir = out_dir / "avatars"
    scripts_dir = out_dir / "scripts"
    bin_dir.mkdir(parents=True)
    worlds_dir.mkdir(parents=True)
    avatars_dir.mkdir(parents=True)
    scripts_dir.mkdir(parents=True)
    (worlds_dir / "README.txt").write_text(
        "Created V-Worlds checkpoint (.vwc) files are stored here.\n",
        encoding="utf-8",
    )
    (avatars_dir / "README.txt").write_text(
        "The avatars of the people who use this computer are stored here.\n",
        encoding="utf-8",
    )

    # 1. Stage binaries from build_dir
    if not build_dir.is_dir():
        raise FileNotFoundError(f"Build directory not found: {build_dir}")

    for dll in REQUIRED_COM_DLLS:
        src = find_case_insensitive(build_dir, dll)
        if src is None:
            raise FileNotFoundError(f"Missing required COM DLL in {build_dir}: {dll}")
        shutil.copy2(src, bin_dir / dll)

    for exe in REQUIRED_EXES:
        src = find_case_insensitive(build_dir, exe)
        if src is None:
            raise FileNotFoundError(f"Missing required executable in {build_dir}: {exe}")
        shutil.copy2(src, bin_dir / exe)

    for exe in OPTIONAL_EXES:
        src = find_case_insensitive(build_dir, exe)
        if src is not None:
            shutil.copy2(src, bin_dir / exe)

    # Copy any companion DLLs (e.g., SDL3.dll if built dynamically) without overwriting staged ones
    for entry in sorted(build_dir.iterdir()):
        if entry.is_file() and entry.suffix.lower() == ".dll":
            if entry.name.lower() == "d3drm.dll":
                continue
            dest = bin_dir / entry.name
            if not any(p.name.lower() == entry.name.lower() for p in bin_dir.iterdir()):
                shutil.copy2(entry, dest)

    # 2. Stage and verify d3drm.dll according to variant
    legacy_d3drm = repo_root / "third_party" / "d3drm_legacy" / "x86" / "bin" / "d3drm.dll"
    legacy_sha = sha256_file(legacy_d3drm) if legacy_d3drm.is_file() else None

    if d3drm_kind == "legacy":
        if not legacy_d3drm.is_file():
            raise FileNotFoundError(f"Legacy d3drm.dll not found: {legacy_d3drm}")
        shutil.copy2(legacy_d3drm, bin_dir / "d3drm.dll")
    else:
        sdl3_d3drm = find_case_insensitive(build_dir, "d3drm.dll")
        if sdl3_d3drm is None:
            raise FileNotFoundError(f"Missing SDL3 d3drm.dll in {build_dir}")
        shutil.copy2(sdl3_d3drm, bin_dir / "d3drm.dll")

    # 3. Verify PE architecture of every staged binary
    verified_binaries: List[str] = []
    for entry in sorted(bin_dir.iterdir()):
        if entry.is_file() and entry.suffix.lower() in (".dll", ".exe"):
            machine = read_pe_machine(entry)
            if machine != expected_machine:
                raise ValueError(
                    f"PE architecture mismatch for {entry.name}: "
                    f"got 0x{machine:04X}, expected 0x{expected_machine:04X} ({variant})"
                )
            verified_binaries.append(entry.name)

    staged_d3drm_sha = sha256_file(bin_dir / "d3drm.dll")
    if d3drm_kind == "legacy" and legacy_sha and staged_d3drm_sha != legacy_sha:
        raise ValueError("win32-classic staged d3drm.dll does not match legacy Microsoft d3drm.dll")
    if d3drm_kind == "sdl3" and legacy_sha and staged_d3drm_sha == legacy_sha:
        raise ValueError(f"{variant} staged d3drm.dll unexpectedly matches legacy Microsoft d3drm.dll")

    # 4. Stage content/ minus content/_exclude.txt
    content_files = 0
    if not skip_content:
        src_content = repo_root / "content"
        if not src_content.is_dir():
            raise FileNotFoundError(f"Content directory not found: {src_content}")
        patterns = load_exclude_patterns(src_content / "_exclude.txt")
        dst_content = out_dir / "content"
        for root, dirs, files in os.walk(src_content):
            root_path = Path(root)
            rel_root = root_path.relative_to(src_content).as_posix()
            # Prune excluded directories in-place
            kept_dirs = []
            for d in dirs:
                rel_d = f"{rel_root}/{d}" if rel_root != "." else d
                if not is_excluded_relpath(rel_d, patterns):
                    kept_dirs.append(d)
            dirs[:] = kept_dirs

            for fn in files:
                if fn == "_exclude.txt":
                    continue
                rel_f = f"{rel_root}/{fn}" if rel_root != "." else fn
                if is_excluded_relpath(rel_f, patterns):
                    continue
                src_file = root_path / fn
                dst_file = dst_content / rel_f
                dst_file.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src_file, dst_file)
                content_files += 1

        for marker in REQUIRED_CONTENT_MARKERS:
            if not (out_dir / marker).is_file():
                raise FileNotFoundError(f"Required content marker missing after staging: {marker}")

    # 5. Stage root launchers, scripts, and license/readme
    dist_scripts = repo_root / "scripts" / "dist"
    # The desktop tools: as a program, and as the scripts it is made of, which are the agents' bridge as well.
    if launcher:
        if read_pe_machine(launcher) != expected_machine:
            raise ValueError(f"Launcher architecture does not match {variant}")
        shutil.copy2(launcher, out_dir / "VWorlds.exe")
    shutil.copy2(repo_root / "VWorlds.pyw", out_dir / "VWorlds.pyw")
    package = Path("tools/agent/vworlds_agent")
    shutil.copytree(repo_root / package, out_dir / package, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
    (out_dir / "docs").mkdir()
    for name in ("tools-gui.md", "modern-network.md"):
        shutil.copy2(repo_root / "docs" / name, out_dir / "docs" / name)
    for bat in REQUIRED_ROOT_BATS:
        src = dist_scripts / bat
        if not src.is_file():
            raise FileNotFoundError(f"Missing launcher script: {src}")
        shutil.copy2(src, out_dir / bat)

    for vbs in REQUIRED_VBS_SCRIPTS:
        src = repo_root / "scripts" / vbs
        if src.is_file():
            shutil.copy2(src, scripts_dir / vbs)

    py_src = repo_root / "scripts" / "py"
    if py_src.is_dir():
        py_dst = scripts_dir / "py"
        shutil.copytree(
            py_src,
            py_dst,
            ignore=shutil.ignore_patterns("__pycache__", "*.pyc", "tests"),
        )

    for doc_name in ("license.txt", "readme.txt", "FORK.md"):
        src_doc = repo_root / doc_name
        if src_doc.is_file():
            shutil.copy2(src_doc, out_dir / doc_name)

    notices = collect_notices(repo_root, build_dir.parent, d3drm_kind)
    if launcher:
        title = "Python and the libraries that come with it, Tcl/Tk among them (in VWorlds.exe)"
        text = PYTHON_LICENSE.read_text(encoding="utf-8-sig", errors="replace").strip()
        notices += (f"\n{'=' * 78}\n{title}\n{'=' * 78}\n\n"
                    "VWorlds.exe is made with PyInstaller (https://pyinstaller.org). Its bootloader is under the GNU\n"
                    "General Public License, version 2 or later, with an exception that lets programs made with it be\n"
                    "distributed under any license, and its run-time hooks are under the Apache License 2.0.\n\n"
                    f"{text}\n")
    (out_dir / NOTICES_NAME).write_text(notices, encoding="utf-8")

    (out_dir / "README-PORTABLE.txt").write_text(
        build_portable_readme(variant, version), encoding="utf-8"
    )

    # 6. Build and verify portable zip if requested
    zip_entries = 0
    if zip_path is not None:
        zip_path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
            for root, _dirs, files in os.walk(out_dir):
                for fn in sorted(files):
                    full = Path(root) / fn
                    arc = full.relative_to(out_dir).as_posix()
                    zf.write(full, arc)
                    zip_entries += 1

        with zipfile.ZipFile(zip_path, "r") as zf:
            names = set(zf.namelist())
            for dll in (*REQUIRED_COM_DLLS, "d3drm.dll"):
                if f"bin/{dll}" not in names:
                    raise RuntimeError(f"Zip verification failed: missing bin/{dll}")
            for exe in REQUIRED_EXES:
                if f"bin/{exe}" not in names:
                    raise RuntimeError(f"Zip verification failed: missing bin/{exe}")
            for name in (*REQUIRED_ROOT_BATS, NOTICES_NAME):
                if name not in names:
                    raise RuntimeError(f"Zip verification failed: missing {name}")
            if not skip_content:
                for marker in REQUIRED_CONTENT_MARKERS:
                    if marker not in names:
                        raise RuntimeError(f"Zip verification failed: missing {marker}")
                for name in names:
                    low = "/" + name.lower()
                    if "/dungeon_" in low or "/ac_" in low or "/acmonsters" in low:
                        raise RuntimeError(f"Zip verification failed: excluded content leaked: {name}")

    return {
        "variant": variant,
        "binaries": len(verified_binaries),
        "content_files": content_files,
        "zip_entries": zip_entries,
        "d3drm_sha256": staged_d3drm_sha,
    }


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Stage and verify a V-Worlds Revival portable zip.")
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--launcher", type=Path, help="Matching windowed VWorlds.exe built with PyInstaller")
    parser.add_argument("--variant", choices=sorted(VARIANT_SPECS), required=True)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--zip", dest="zip_path", type=Path, default=None)
    parser.add_argument("--version", default="dev")
    parser.add_argument("--skip-content", action="store_true")
    args = parser.parse_args(argv)

    summary = stage_release(
        repo_root=args.repo_root.resolve(),
        build_dir=args.build_dir.resolve(),
        variant=args.variant,
        out_dir=args.out_dir.resolve(),
        zip_path=args.zip_path.resolve() if args.zip_path else None,
        version=args.version,
        skip_content=args.skip_content,
        launcher=args.launcher,
    )
    print(
        f"Staged {summary['variant']}: {summary['binaries']} PE-verified binaries, "
        f"{summary['content_files']} content files, {summary['zip_entries']} zip entries "
        f"(d3drm.dll sha256={str(summary['d3drm_sha256'])[:12]}...)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
