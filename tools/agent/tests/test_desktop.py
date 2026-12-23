"""Desktop controls, production generators and child launch plans, without any live servers."""
import os
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from vworlds_agent import desktop as ops, xmesh


class DesktopTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory(prefix="vw tools ")
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        (self.folder / "bin").mkdir()

    def command(self, client, host="example.test", network="Modern TCP"):
        return ops.client_command(self.folder, client, host, "Gallery", "Guest", "alice.spr", network)

    def test_all_client_arguments(self):
        for client in ops.CLIENTS:
            with self.subTest(client=client):
                args = self.command(client)
                for flag, value in (("--user", "Guest"), ("--world", "Gallery"), ("--server", "example.test")):
                    self.assertEqual(args[args.index(flag) + 1], value)
                if client in ops.WEBVIEW:
                    self.assertEqual(args[0], str(self.folder / "bin/webclient-wv2.exe"))
                    self.assertEqual(args[args.index("--client") + 1], ops.WEBVIEW[client])
                    self.assertEqual(args[args.index("--content") + 1], str(self.folder / "content"))
                elif client in ops.CLASSIC:
                    self.assertEqual(args[0], str(self.folder / "bin/webclient.exe"))
                    self.assertEqual(args[args.index("--client") + 1], ops.CLASSIC[client])
                else:
                    self.assertEqual(args[0], str(self.folder / "bin/renderhost.exe"))
                    self.assertIn("--autoconnect", args)
                    self.assertEqual(args[args.index("--avatar") + 1], "alice.spr")

    def test_host_validation(self):
        for host in ("::1", "[::1]"):
            self.assertIn("[::1]", self.command(ops.RENDERHOST, host))
            with self.assertRaises(ValueError):
                self.command(ops.RENDERHOST, host, "Legacy TCP")
        for host in ("", "--edit", "host/sub", "bad value", "[::1]:123", "http://host"):
            with self.assertRaises(ValueError):
                self.command(ops.CLIENTS[0], host)

    def test_names_in_any_language(self):
        for name in ("Мила", "Звезда_7", "🖤Coda", "مريم", "さくら", "Zoë-2", "👩\u200d🚀"):
            args = ops.client_command(self.folder, ops.CLIENTS[0], "example.test", name, name, "", "Legacy TCP")
            self.assertEqual((args[args.index("--world") + 1], args[args.index("--user") + 1]), (name, name))
        # The letter and its accent in one, as the keyboard makes it and the engine compares it.
        self.assertEqual(ops.public_name(" Zoe\u0308 ", "Name"), "Zo\u00eb")
        for name in ("", " ", "a b", "Мила Звезда", "-x", "a--b", "--edit", "CON", "nul", "a/b", "a\\b", "a.b", "a:b",
                     "a\tb", "a\nb", "a\u202eb", "\u200b", "ы" * 49):
            with self.subTest(name=name), self.assertRaises(ValueError):
                ops.public_name(name, "Name")
        # Internet Explorer's scripts get their options through Windows' own code page.
        with self.assertRaisesRegex(ValueError, "classic IE"):
            ops.client_command(self.folder, "Classic IE • Basic", "example.test", "さくら", "🖤", "", "Legacy TCP")

    @patch.object(ops, "require_modern_runtime")
    def test_environment_is_per_child(self, check):
        exe = self.folder / "bin/serverV2.exe"
        with patch("subprocess.Popen") as spawn, patch.dict(os.environ, VWORLDS_NET_MODE="inherited"):
            with self.assertRaises(FileNotFoundError):
                ops.launch([str(exe)], "Legacy TCP", "Classic", "All interfaces")
            spawn.assert_not_called()
            exe.touch()
            for network, mode in ops.NETWORKS.items():
                for label, bind in ops.BINDINGS.items():
                    ops.launch([str(exe)], network, "Modern (SDL3)", label)
                    args, opts = spawn.call_args
                    self.assertEqual(args[0], [str(exe)])
                    self.assertFalse(opts.get("shell"))
                    self.assertEqual(opts["cwd"], exe.parent)
                    self.assertEqual(opts["env"]["VWORLDS_NET_MODE"], mode)
                    self.assertEqual(opts["env"]["VWORLDS_RENDER_MODE"], "modern")
                    if mode == "modern":
                        self.assertEqual(opts["env"]["VWORLDS_NET_BIND"], bind)
                    self.assertEqual(os.environ["VWORLDS_NET_MODE"], "inherited")
            self.assertEqual(check.call_count, len(ops.BINDINGS))

    def test_modern_requires_matching_registration_and_build(self):
        exe = self.folder / "bin/serverV2.exe"
        dll = exe.with_name("vwsystem.dll")
        for machine in (0x14C, 0x8664):
            pe = bytes(60) + struct.pack("<I4sH", 64, b"PE\0\0", machine)
            exe.write_bytes(pe)
            dll.write_bytes(pe)
            with patch("subprocess.Popen") as spawn, patch.object(ops, "_registered_dll") as read:
                with self.assertRaisesRegex(ValueError, "lacks"):
                    ops.require_modern_runtime(exe)
                dll.write_bytes(pe + b"VWORLDS_NET_BIND\0")
                read.return_value = self.folder / "older/vwsystem.dll"
                with self.assertRaisesRegex(ValueError, "different"):
                    ops.launch([str(exe)], "Modern TCP", "Classic", "This PC (IPv4)")
                spawn.assert_not_called()
                read.return_value = dll
                read.reset_mock()
                ops.require_modern_runtime(exe)
                self.assertEqual(read.call_count, 2)
                self.assertEqual(read.call_args.args[1], machine)

    def test_sample_selection_and_non_overwrite(self):
        worlds = self.folder / "worlds"
        worlds.mkdir()
        dll = self.folder / "bin/vwsystem.dll"
        for machine in (0x8664, 0x14C):
            dll.write_bytes(bytes(60) + struct.pack("<I4sH", 64, b"PE\0\0", machine))
            for world in ops.WORLDS:
                args, target = ops.sample_command(self.folder, worlds, world)
                self.assertEqual(target, worlds / f"{world}.vwc")
                self.assertEqual(Path(args[0]).name, "cscript.exe")
                if struct.calcsize("P") == 8:
                    self.assertEqual(Path(args[0]).parent.name, "System32" if machine == 0x8664 else "SysWOW64")
                if world == "DesktopWorld":
                    self.assertTrue(args[-1].endswith("create_desktopworld.vbs"))
                else:
                    self.assertTrue(args[-2].endswith("create_allworlds.vbs"))
                    self.assertEqual(args[-1], world)
        with self.assertRaises(ValueError):
            ops.sample_command(self.folder, worlds, "Custom")
        for name in ("Gallery.vwc", "Home.bak.vwc"):
            (worlds / name).touch()
            with self.assertRaises(FileExistsError):
                ops.sample_command(self.folder, worlds, name.split(".")[0])

    def test_mesh_variants_and_file_references(self):
        self.assertEqual(set(ops.DIMENSIONS), set(xmesh.MESH_KINDS))
        for kind in xmesh.MESH_KINDS:
            params = ops.DIMENSIONS[kind]
            self.assertEqual(ops.make_mesh(kind, params, "a.bmp"),
                             xmesh.build_mesh_by_kind(kind, texture="a.bmp"))
        model, texture = ops.export_mesh(self.folder, "tower", "column", {"radius": "1", "height": "5"},
                                         "burnished_brass")
        text = model.read_text(encoding="ascii")
        self.assertIn('TextureFilename { "tower.bmp"; }', text)
        self.assertIn("5.000000", text)
        data = texture.read_bytes()
        self.assertEqual(data[:2], b"BM")
        self.assertEqual(struct.unpack_from("<iiHH", data, 18), (128, 128, 1, 24))
        self.assertEqual(data[54:57], bytes(xmesh.texture_pixels("burnished_brass", 128, 128)[-128][::-1]))

    def test_bad_dimensions_and_names(self):
        for value in ("nan", "-1", "inf", "0", "abc"):
            with self.assertRaises(ValueError):
                ops.make_mesh("column", {"height": value, "radius": 2}, "a.bmp")
        for name in ("../x", "a/b", "con", "NUL", "COM4", "new.x", "", "a b", "a--edit"):
            with self.assertRaises(ValueError):
                ops.export_avatar(self.folder, name, {}, False)
        with self.assertRaises(ValueError):
            ops.make_mesh("ring", {"major_radius": 1, "minor_radius": 1}, "a.bmp")
        with self.assertRaises(ValueError):
            ops.make_mesh("arch", dict(ops.DIMENSIONS["arch"], thickness=2), "a.bmp")

    def test_avatar_files_and_collision(self):
        spr, gif, thumb, sheet = ops.export_avatar(self.folder, "Nova", ops.COLORS, True)
        self.assertIn("nova.gif|tnova.gif", spr.read_text(encoding="ascii"))
        self.assertEqual(gif.read_bytes()[:10], b"GIF89a\x80\0\x80\0")
        self.assertEqual(thumb.read_bytes()[:10], b"GIF89a\x18\0\x18\0")
        self.assertEqual(struct.unpack_from(">II", sheet.read_bytes(), 16), (1152, 384))
        previous = thumb.read_bytes()
        with self.assertRaises(FileExistsError):
            ops.export_avatar(self.folder, "tnova", {}, False)
        self.assertFalse((self.folder / "tnova.spr").exists())
        self.assertEqual(thumb.read_bytes(), previous)


class WindowTests(unittest.TestCase):
    def setUp(self):
        try:
            import tkinter
            from vworlds_agent import gui
        except ImportError as err:
            self.skipTest(str(err))
        try:
            self.root = tkinter.Tk()
        except tkinter.TclError as err:
            self.skipTest(str(err))
        self.root.withdraw()
        self.addCleanup(self.root.destroy)
        tmp = TemporaryDirectory(prefix="vw tools ")
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        (self.folder / "bin").mkdir()
        self.session, self.mesh, self.avatar = gui.build(self.root, self.folder)
        errors = patch("tkinter.messagebox.showerror")
        self.alert = errors.start()
        self.addCleanup(errors.stop)

    def test_client_and_host_controls(self):
        page = self.session
        self.assertEqual(page.path.get(), str(self.folder))
        self.assertEqual(page.network.get(), "Legacy TCP")
        self.assertEqual(page.bind_option.get(), "All interfaces")
        self.assertTrue(page.bind_option.instate(["disabled"]))
        with patch.object(ops, "launch") as launch:
            page.network.set("Modern TCP")
            self.assertEqual(page.bind_option.get(), "This PC (IPv4)")
            page.renderer.set("Modern (SDL3)")
            page.host_button.invoke()
            self.assertEqual(launch.call_args.args, ([str(self.folder / "bin/serverV2.exe")],
                             "Modern TCP", "Modern (SDL3)", "This PC (IPv4)"))
            self.assertTrue(page.sample.instate(["disabled"]))
            page.client.set(ops.RENDERHOST)
            self.assertFalse(page.sprite_input.instate(["disabled"]))
            page.open_button.invoke()
            self.assertIn("127.0.0.1", launch.call_args.args[0])
            self.assertEqual(launch.call_count, 2)
            self.alert.assert_not_called()

    def test_export_controls_and_previews(self):
        for shape in xmesh.MESH_KINDS:
            self.mesh.kind.set(shape)
            self.assertTrue(self.mesh.mesh.faces)
        self.mesh.kind.set("ring")
        self.mesh.pattern.set("aurora_band")
        self.mesh.dims["major_radius"].set("3")
        self.assertEqual(self.mesh.image.width(), 64)
        self.avatar.frame.set("27")
        self.assertEqual(self.avatar.image.width(), 256)
        with patch("tkinter.colorchooser.askcolor", return_value=((255, 0, 0), "#ff0000")):
            self.avatar.swatches["cloak"].invoke()
        self.assertEqual(self.avatar.colors["cloak"], "#ff0000")
        self.avatar.sheet.set(False)
        for page in (self.mesh, self.avatar):
            page.folder.set(str(self.folder))
            page.export.invoke()
            deadline = time.monotonic() + 15
            while page.export.instate(["disabled"]) and time.monotonic() < deadline:
                self.root.update()
                time.sleep(0.01)
            self.alert.assert_not_called()
            self.assertTrue(page.status.get().startswith("Saved "), page.status.get())
        self.assertEqual({p.name for p in self.folder.iterdir() if p.is_file()},
                         {"ring.x", "ring.bmp", "nova.spr", "nova.gif", "tnova.gif"})
