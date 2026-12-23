#!/usr/bin/env python3
"""Unit tests for scripts/dist/stage_release.py."""

from __future__ import annotations

import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile
from pathlib import Path

DIST_DIR = Path(__file__).resolve().parent
if str(DIST_DIR) not in sys.path:
    sys.path.insert(0, str(DIST_DIR))

import stage_release  # noqa: E402


def make_fake_pe(machine: int, payload: bytes = b"") -> bytes:
    """Build a minimal valid MZ+PE header with the requested COFF Machine."""
    buf = bytearray(0x80)
    buf[0:2] = b"MZ"
    struct.pack_into("<I", buf, 0x3C, 0x40)
    buf[0x40:0x44] = b"PE\x00\x00"
    struct.pack_into("<H", buf, 0x44, machine)
    return bytes(buf) + payload


class StageReleaseTests(unittest.TestCase):
    def _make_fake_repo(self, root: Path) -> None:
        # Legacy d3drm.dll (x86)
        legacy = root / "third_party" / "d3drm_legacy" / "x86" / "bin" / "d3drm.dll"
        legacy.parent.mkdir(parents=True)
        legacy.write_bytes(make_fake_pe(stage_release.PE_MACHINE_X86, b"LEGACY_MS_D3DRM"))

        # Content including required markers AND excluded directories
        for marker in stage_release.REQUIRED_CONTENT_MARKERS:
            p = root / marker
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text("<html></html>", encoding="utf-8")
        (root / "content" / "_exclude.txt").write_text(
            "\\Dungeon_\n\\AC_\n\\ACMonsters\n", encoding="utf-8"
        )
        (root / "content" / "Dungeon_Test").mkdir(parents=True)
        (root / "content" / "Dungeon_Test" / "secret.x").write_text("nope", encoding="utf-8")
        (root / "content" / "AC_Props").mkdir(parents=True)
        (root / "content" / "AC_Props" / "secret.x").write_text("nope", encoding="utf-8")

        # Launchers and scripts
        dist = root / "scripts" / "dist"
        dist.mkdir(parents=True)
        for bat in stage_release.REQUIRED_ROOT_BATS:
            (dist / bat).write_text("@echo off\r\n", encoding="utf-8")
        for vbs in stage_release.REQUIRED_VBS_SCRIPTS:
            (root / "scripts" / vbs).write_text("' vbs\r\n", encoding="utf-8")
        py_dir = root / "scripts" / "py"
        py_dir.mkdir(parents=True)
        (py_dir / "create_allworlds.py").write_text("# py\n", encoding="utf-8")
        (root / "license.txt").write_text("MSRSL\n", encoding="utf-8")
        for title, path in stage_release.THIRD_PARTY_CONTENT:
            (root / path).write_text(f"The license of {title}", encoding="utf-8")
        (root / "VWorlds.pyw").write_text("# launcher\n", encoding="utf-8")
        package = root / "tools/agent/vworlds_agent"
        (package / "__pycache__").mkdir(parents=True)
        (package / "__pycache__/gui.pyc").write_bytes(b"left out")
        (package / "gui.py").write_text("# GUI\n", encoding="utf-8")
        (root / "docs").mkdir()
        for name in ("tools-gui.md", "modern-network.md"):
            (root / "docs" / name).write_text("Guide", encoding="utf-8")

    def _populate_build_dir(self, build_dir: Path, machine: int, d3drm_tag: bytes) -> None:
        build_dir.mkdir(parents=True, exist_ok=True)
        for name in (*stage_release.REQUIRED_COM_DLLS, *stage_release.REQUIRED_EXES, "wdbtest.exe"):
            (build_dir / name).write_bytes(make_fake_pe(machine, name.encode()))
        (build_dir / "d3drm.dll").write_bytes(make_fake_pe(machine, d3drm_tag))
        for title, pattern, _only_with in stage_release.THIRD_PARTY:
            text = build_dir.parent / pattern.replace("*", "1.0")
            text.parent.mkdir(parents=True, exist_ok=True)
            text.write_text(f"The license of {title}", encoding="utf-8")

    def test_win32_classic_stages_legacy_d3drm_and_excludes_dungeon(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td) / "repo"
            build = Path(td) / "build"
            out = Path(td) / "dist"
            zpath = Path(td) / "VWorlds-win32-classic.zip"
            self._make_fake_repo(root)
            self._populate_build_dir(build, stage_release.PE_MACHINE_X86, b"SDL3_OR_OTHER")

            summary = stage_release.stage_release(
                repo_root=root,
                build_dir=build,
                variant="win32-classic",
                out_dir=out,
                zip_path=zpath,
                version="v1.0.0-test",
            )
            self.assertEqual(summary["variant"], "win32-classic")
            self.assertEqual(summary["binaries"], 16)
            with zipfile.ZipFile(zpath, "r") as zf:
                names = set(zf.namelist())
                self.assertIn("bin/d2d.dll", names)
                self.assertIn("bin/d3drm.dll", names)
                self.assertIn("bin/webclient-wv2.exe", names)
                self.assertIn("launch_webclient_wv2.bat", names)
                self.assertIn("scripts/py/create_allworlds.py", names)
                self.assertIn("VWorlds.pyw", names)
                self.assertIn("tools/agent/vworlds_agent/gui.py", names)
                self.assertIn("docs/modern-network.md", names)
                self.assertNotIn("VWorlds.exe", names)
                self.assertFalse(any("__pycache__" in n for n in names))
                self.assertIn("content/Client-WV2/basic/index.html", names)
                self.assertFalse(any("Dungeon_" in n or "AC_" in n for n in names))
                self.assertIn(b"LEGACY_MS_D3DRM", zf.read("bin/d3drm.dll"))
                notices = zf.read("THIRD-PARTY-NOTICES.txt").decode("utf-8")
                self.assertIn("The license of QuickJS-ng", notices)
                self.assertIn("The license of The names of emoji", notices)
                self.assertNotIn("SDL 3", notices)
                self.assertNotIn("PyInstaller", notices)

    def test_win32_sdl3_rejects_accidental_legacy_d3drm(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td) / "repo"
            build = Path(td) / "build"
            out = Path(td) / "dist"
            self._make_fake_repo(root)
            self._populate_build_dir(build, stage_release.PE_MACHINE_X86, b"LEGACY_MS_D3DRM")
            with self.assertRaises(ValueError):
                stage_release.stage_release(
                    repo_root=root, build_dir=build, variant="win32-sdl3", out_dir=out
                )

    def test_x64_sdl3_passes_and_rejects_x86_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td) / "repo"
            build = Path(td) / "build"
            out = Path(td) / "dist"
            zpath = Path(td) / "VWorlds-x64-sdl3.zip"
            self._make_fake_repo(root)
            self._populate_build_dir(build, stage_release.PE_MACHINE_X64, b"SDL3_X64_D3DRM")
            launcher = Path(td) / "VWorlds.exe"
            launcher.write_bytes(make_fake_pe(stage_release.PE_MACHINE_X64, b"TOOLS"))
            license_file = Path(td) / "LICENSE.txt"
            license_file.write_text("The license of Python", encoding="utf-8")

            with patch.object(stage_release, "PYTHON_LICENSE", license_file):
                summary = stage_release.stage_release(
                    repo_root=root,
                    build_dir=build,
                    variant="x64-sdl3",
                    out_dir=out,
                    zip_path=zpath,
                    version="v1.0.0-test",
                    launcher=launcher,
                )
            self.assertEqual((out / "VWorlds.exe").read_bytes(), launcher.read_bytes())
            self.assertEqual(summary["binaries"], 16)
            self.assertTrue(zpath.is_file())
            notices = (out / "THIRD-PARTY-NOTICES.txt").read_text(encoding="utf-8")
            self.assertIn("The license of SDL 3", notices)
            self.assertIn("The license of Python", notices)

            # A folder that has been used is not cleared
            (out / "worlds/Gallery.vwc").write_bytes(b"saved world")
            with self.assertRaises(FileExistsError):
                stage_release.stage_release(repo_root=root, build_dir=build, variant="x64-sdl3", out_dir=out)
            self.assertEqual((out / "worlds/Gallery.vwc").read_bytes(), b"saved world")

            # A download without somebody's license does not get made
            sdl_license = Path(td) / "_deps" / "sdl3-src" / "LICENSE.txt"
            sdl_license.unlink()
            with self.assertRaises(FileNotFoundError):
                stage_release.stage_release(
                    repo_root=root, build_dir=build, variant="x64-sdl3", out_dir=root / "unlicensed"
                )
            sdl_license.write_text("back", encoding="utf-8")

            # Neither does one with a launcher for other computers
            launcher.write_bytes(make_fake_pe(stage_release.PE_MACHINE_X86, b"TOOLS"))
            with self.assertRaisesRegex(ValueError, "Launcher"):
                stage_release.stage_release(repo_root=root, build_dir=build, variant="x64-sdl3",
                                            out_dir=root / "bad-launcher", launcher=launcher)

            # Corrupt one DLL to x86 and confirm PE check catches it
            (build / "d2d.dll").write_bytes(make_fake_pe(stage_release.PE_MACHINE_X86, b"WRONG"))
            with self.assertRaises(ValueError):
                stage_release.stage_release(
                    repo_root=root, build_dir=build, variant="x64-sdl3", out_dir=root / "bad-arch"
                )


if __name__ == "__main__":
    unittest.main()
