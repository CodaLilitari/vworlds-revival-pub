"""Tests for the VWorlds agent bridge (fake world + MCP surface).

Run from tools/agent:  python -m unittest discover -s tests -v
Everything here is the in-memory backend; the COM backend is only
checked to refuse honestly off Windows, and to read what a client
reports. tools/live/test_live.py tries it in a real world.
"""
import json
import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from vworlds_agent import session as session_mod          # noqa: E402
from vworlds_agent.fakeworld import FakeBackend, FakeWorldState  # noqa: E402
from vworlds_agent.server import Server                   # noqa: E402
from vworlds_agent.session import AgentError, Session     # noqa: E402
from vworlds_agent.tools import Manager, make_tools       # noqa: E402

session_mod.STEP_SECONDS = 0.0


def pair():
    state = FakeWorldState()
    alpha, beta = Session(FakeBackend(state)), Session(FakeBackend(state))
    alpha.connect(user="alpha")
    beta.connect(user="beta")
    return alpha, beta


class SessionJourney(unittest.TestCase):
    def test_look_say_whisper_gesture(self):
        alpha, beta = pair()
        seen = alpha.look()
        self.assertEqual(seen["room"]["name"], "MainRoom")
        self.assertEqual([p["name"] for p in seen["people"]], ["beta"])
        self.assertEqual([p["name"] for p in seen["portals"]],
                         ["DoorToSecond"])
        alpha.say("hi")
        events = beta.wait(2)
        self.assertTrue(any(e["kind"] == "said" and e["who"] == "alpha"
                            for e in events), events)
        alpha.whisper("beta", "psst")
        events = beta.wait(2)
        self.assertTrue(any(e["kind"] == "whisper" for e in events), events)
        overheard = alpha.wait(0.2)                # whisper is not room-wide
        self.assertFalse(any(e["kind"] == "whisper" for e in overheard),
                         overheard)
        alpha.gesture("wave")
        events = beta.wait(2)
        self.assertTrue(any(e.get("gesture") == "wave" for e in events),
                        events)

    def test_walk_is_visible_and_stepped(self):
        alpha, beta = pair()
        walked = alpha.walk_to(2.0, 0.0)
        self.assertEqual(walked["at"], [2.0, 1.0, 0.0])
        self.assertGreaterEqual(walked["steps"], 4)   # 0.5u steps
        facing = alpha.get_property(None, "Direction")["value"]
        self.assertEqual(facing, [1.0, 0.0, 0.0])
        seen = beta.look()
        mover = [p for p in seen["people"] if p["name"] == "alpha"][0]
        self.assertEqual(mover["position"], [2.0, 1.0, 0.0])
        self.assertEqual(mover["distance"], 2.0)

    def test_property_roundtrip_and_guards(self):
        alpha, beta = pair()
        alpha.set_property(None, "Description", "An agent.")
        self.assertEqual(beta.get_property("alpha", "Description")["value"],
                         "An agent.")
        with self.assertRaises(AgentError):
            alpha.get_property(None, "NoSuchProperty")
        with self.assertRaises(AgentError):
            alpha.invoke(None, "MakeHost")
        with self.assertRaises(AgentError):
            alpha.whisper("nobody", "hello?")

    def test_portal_go_to_and_leave(self):
        alpha, beta = pair()
        through = alpha.use_portal("DoorToSecond")
        self.assertEqual(through["room"], "SecondRoom")
        self.assertEqual(through["from_room"], "MainRoom")
        alpha.say("anyone?")
        heard = beta.wait(0.2)                     # different room now:
        self.assertFalse(any(e["kind"] == "said" for e in heard), heard)
        self.assertTrue(any(e["kind"] == "left" and e["who"] == "alpha"
                            for e in heard), heard)
        back = alpha.go_to("MainRoom")
        self.assertEqual(back["via"], "Teleport")
        self.assertEqual(back["room"], "MainRoom")
        near = alpha.go_to("TestCube")
        cube = near["target"]["position"]
        me = near["me"]["position"]
        dist = ((me[0] - cube[0]) ** 2 + (me[2] - cube[2]) ** 2) ** 0.5
        self.assertAlmostEqual(dist, 1.5, places=1)
        alpha.leave()
        with self.assertRaises(AgentError):
            alpha.say("still here?")
        beta.leave()

    def test_wait_quiet_then_arrival(self):
        alpha, beta = pair()
        arrived = alpha.wait(2)                    # beta's appearance
        self.assertTrue(any(e["kind"] == "appeared" and e["who"] == "beta"
                            for e in arrived), arrived)
        self.assertEqual(alpha.wait(0.2), [])      # then genuinely quiet
        beta.say("ping")
        events = alpha.wait(2)
        self.assertTrue(any(e["kind"] == "said" for e in events), events)


class McpTools(unittest.TestCase):
    def setUp(self):
        self.manager = Manager(force_fake=True)
        self.server = Server("vworlds", "t", make_tools(self.manager))

    def call(self, tool, **args):
        out = self.server.call(tool, args)
        self.assertNotIn("isError", out, out)
        return out["structuredContent"]

    def test_tool_journey_two_sessions(self):
        listed = self.server.handle({"jsonrpc": "2.0", "id": 1,
                                      "method": "tools/list"})
        names = [t["name"] for t in listed["result"]["tools"]]
        self.assertEqual(len(names), 24)
        self.assertIn("vworlds_connect", names)
        self.assertIn("vworlds_build_world", names)
        self.assertIn("vworlds_make_avatar", names)
        self.assertIn("vworlds_map", names)
        a = self.call("vworlds_connect", user="alpha")
        b = self.call("vworlds_connect", user="beta")
        self.assertEqual(a["backend"], "fake")
        with self.assertRaises(AssertionError):    # ambiguous session
            self.call("vworlds_look")
        seen = self.call("vworlds_look", session=a["session"])
        self.assertEqual([p["name"] for p in seen["people"]], ["beta"])
        self.call("vworlds_say", session=a["session"], text="hello")
        heard = self.call("vworlds_wait", session=b["session"], seconds=2)
        self.assertTrue(any(e["kind"] == "said" for e in heard["events"]))
        walked = self.call("vworlds_walk", session=a["session"],
                           x=1.0, z=1.0)
        self.assertEqual(walked["at"], [1.0, 1.0, 1.0])
        wrote = self.call("vworlds_set_property", session=a["session"],
                          property="Description", value="Agent A")
        self.assertEqual(wrote["value"], "Agent A")
        read = self.call("vworlds_get_property", session=b["session"],
                         thing="alpha", property="Description")
        self.assertEqual(read["value"], "Agent A")
        through = self.call("vworlds_portal", session=a["session"],
                            name="DoorToSecond")
        self.assertEqual(through["room"], "SecondRoom")
        self.call("vworlds_leave", session=a["session"])
        self.call("vworlds_leave", session=b["session"])

    def test_errors_are_tool_errors(self):
        out = self.server.call("vworlds_look", {})
        self.assertTrue(out["isError"])
        out = self.server.call("vworlds_say", {})
        self.assertTrue(out["isError"])            # missing text
        out = self.server.call("no_such_tool", {})
        self.assertTrue(out["isError"])

    def test_prints_dont_reach_the_protocol(self):
        here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        code = ("import os, sys; from vworlds_agent import __main__ as m\n"
                "out = m.protocol_stdout(); print('from Python', flush=True); os.write(1, b'from the engine')\n"
                "m.Server('v', 't', []).serve(stdout=out)")
        done = subprocess.run([sys.executable, "-c", code], cwd=here, capture_output=True, timeout=60,
                              input=b'{"jsonrpc":"2.0","id":1,"method":"ping"}\n')
        self.assertEqual(json.loads(done.stdout), {"jsonrpc": "2.0", "id": 1, "result": {}})
        self.assertIn(b"from the engine", done.stderr)

    def test_stdio_subprocess_fake(self):
        here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        proc = subprocess.run(
            [sys.executable, "-m", "vworlds_agent", "--fake"],
            input=b"\n".join([
                b'{"jsonrpc":"2.0","id":1,"method":"initialize",'
                b'"params":{"protocolVersion":"2025-06-18"}}',
                b'{"jsonrpc":"2.0","id":2,"method":"tools/list"}',
                b'{"jsonrpc":"2.0","id":3,"method":"tools/call",'
                b'"params":{"name":"vworlds_connect",'
                b'"arguments":{"user":"stdio"}}}',
                b'{"jsonrpc":"2.0","id":4,"method":"tools/call",'
                b'"params":{"name":"vworlds_look","arguments":{}}}',
            ]) + b"\n", capture_output=True, cwd=here, timeout=60)
        lines = [json.loads(x) for x in proc.stdout.splitlines() if x]
        self.assertEqual(lines[0]["result"]["protocolVersion"],
                         "2025-06-18")
        self.assertEqual(len(lines[1]["result"]["tools"]), 24)
        joined = lines[2]["result"]["structuredContent"]
        self.assertEqual(joined["user"], "stdio")
        looked = lines[3]["result"]["structuredContent"]
        self.assertEqual(looked["room"]["name"], "MainRoom")


class SessionThreads(unittest.TestCase):
    """A COM client belongs to one thread, which has to keep taking its messages."""

    def test_one_thread_makes_every_call_and_keeps_pumping(self):
        import threading
        import time
        from vworlds_agent import tools
        seen, pumped = set(), []

        class Backend(FakeBackend):
            def __init__(self):
                seen.add(threading.get_ident())
                super().__init__()

            def invoke(self, *args):
                seen.add(threading.get_ident())
                return super().invoke(*args)

            def pump(self):
                seen.add(threading.get_ident())
                pumped.append(time.monotonic())

        live = tools._Live(Backend)
        live.run(lambda: live.session.connect(user="alpha"))
        askers = [threading.Thread(target=lambda: live.run(lambda: live.session.say("hi"))) for _ in range(3)]
        for t in askers:
            t.start()
        for t in askers:
            t.join()
        quiet = time.monotonic()
        time.sleep(0.4)
        self.assertGreater(sum(t > quiet for t in pumped), 2)       # nobody asked, but it listens
        self.assertEqual(len(seen), 1)
        self.assertNotIn(threading.get_ident(), seen)
        with self.assertRaises(AgentError):                         # errors come back to who asked
            live.run(lambda: live.session.whisper("nobody", "?"))
        live.close()
        self.assertFalse(live.session.connected)

    def test_waiting_doesnt_keep_the_session_from_speaking(self):
        import threading
        import time
        server = Server("vworlds", "t", make_tools(Manager(force_fake=True)))
        a = server.call("vworlds_connect", {"user": "alpha"})["structuredContent"]["session"]
        while server.call("vworlds_wait", {"session": a, "seconds": 0})["structuredContent"]["events"]:
            pass
        waiting = threading.Thread(target=server.call, args=("vworlds_wait", {"session": a, "seconds": 3}))
        waiting.start()
        started = time.monotonic()
        self.assertNotIn("isError", server.call("vworlds_say", {"session": a, "text": "still here"}))
        self.assertLess(time.monotonic() - started, 1)
        waiting.join()


class ComBackendHonesty(unittest.TestCase):
    def test_refuses_off_windows(self):
        if sys.platform == "win32":
            self.skipTest("Windows host: COM backend supports both 64-bit and 32-bit")
        from vworlds_agent.combackend import ComBackend
        with self.assertRaises(AgentError) as caught:
            ComBackend()
        self.assertIn("Windows", str(caught.exception))

    def test_reads_what_a_client_reports(self):
        from types import SimpleNamespace as Thing
        from vworlds_agent.combackend import ComBackend
        backend = ComBackend.__new__(ComBackend)
        backend.avatar, backend._events = Thing(Name="Лия"), []

        def tell(who, text, kind):
            parts = [Thing(Name=who), None, text, kind]
            backend._on_client("OnUIEvent", Thing(Name="Комната 🖤"), "OnTell",
                               Thing(Property=parts.__getitem__))

        tell("Андрей", "Привет 🖤", 0)
        tell("Андрей", "машет 👋", 1)
        tell("Андрей", "ЭЙ", 6)
        tell("Лия", "I said this myself", 0)
        backend._on_client("OnReport", 'Андрей whispers to Лия, "он сказал "да" 🤫"\r\n', 5)
        backend._on_client("OnReport", 'Лия whispers to Андрей, "тсс"', 5)
        backend._on_client("OnReport", "no such property", -1)
        backend._on_client("OnReport", "User Say,1234,Андрей", 4)
        backend._on_client("OnUIEvent", None, "OnGeometryChanged", None)
        backend._on_client("OnConnect", Thing(Name="World"))
        self.assertEqual(backend.poll_events(), [
            {"kind": "said", "who": "Андрей", "text": "Привет 🖤"},
            {"kind": "action", "who": "Андрей", "text": "машет 👋"},
            {"kind": "shouted", "who": "Андрей", "text": "ЭЙ"},
            {"kind": "whisper", "who": "Андрей", "to": "Лия", "text": 'он сказал "да" 🤫'},
            {"kind": "error", "text": "no such property"},
        ])
        self.assertEqual(backend.poll_events(), [])


class AuthoringAndHttpTests(unittest.TestCase):
    def test_xmesh_and_bmp_all_primitives(self):
        import tempfile
        from vworlds_agent import xmesh
        with tempfile.TemporaryDirectory() as td:
            for pat in xmesh.BMP_PATTERNS:
                bp = os.path.join(td, f"{pat}.bmp")
                xmesh.generate_bmp_texture(pat, bp, width=32, height=32)
                with open(bp, "rb") as fh:
                    raw = fh.read()
                self.assertEqual(raw[:2], b"BM")
            for kind in xmesh.MESH_KINDS:
                xp = os.path.join(td, f"{kind}.x")
                m = xmesh.build_mesh_by_kind(kind, name=f"M_{kind}", texture="observatory_marble.bmp")
                m.save(xp)
                with open(xp, "r", encoding="ascii") as fh:
                    txt = fh.read()
                self.assertTrue(txt.startswith("xof 0302txt 0064"))
                self.assertIn("MeshTextureCoords", txt)
                self.assertIn("MeshNormals", txt)
                self.assertIn("TextureFilename", txt)

    def test_sprite_avatar_generator_27_frames(self):
        import struct
        import tempfile
        from vworlds_agent import spritegen
        with tempfile.TemporaryDirectory() as td:
            sheet = os.path.join(td, "vespera_sheet.png")
            rep = spritegen.generate_sprite_avatar(td, name="Vespera", save_sheet=sheet)
            self.assertEqual(rep["frames"], 27)
            with open(rep["spr"], "r", encoding="ascii") as fh:
                spr = fh.read()
            self.assertTrue(spr.startswith("SPRITE 00.00.00.0001"))
            self.assertIn("vespera.gif|tvespera.gif", spr)
            with open(rep["gif"], "rb") as fh:
                gif = fh.read()
            self.assertEqual(gif[:6], b"GIF89a")
            self.assertEqual(struct.unpack("<HH", gif[6:10]), (128, 128))
            self.assertEqual(gif.count(b"\x21\xf9\x04"), 27)
            with open(rep["thumbnail"], "rb") as fh:
                thumb = fh.read()
            self.assertEqual(thumb[:6], b"GIF89a")
            self.assertEqual(struct.unpack("<HH", thumb[6:10]), (24, 24))
            with open(sheet, "rb") as fh:
                png = fh.read()
            self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")

    def test_mcp_authoring_map_and_portal_travel(self):
        import tempfile
        mgr = Manager(force_fake=True)
        srv = Server("vworlds", "t", make_tools(mgr))
        c = srv.call("vworlds_connect", {"user": "Vespera"})
        self.assertNotIn("isError", c, c)
        sid = c["structuredContent"]["session"]
        with tempfile.TemporaryDirectory() as td:
            res = srv.call("vworlds_build_world", {
                "session": sid,
                "assets_dir": td,
                "avatar_dir": td,
                "geometry_prefix": "SDK\\Library\\Models\\_Starlight",
                "save": True,
                "spec": {
                    "textures": {"marble": {"pattern": "observatory_marble", "width": 32, "height": 32}},
                    "meshes": {"floor": {"kind": "floor", "width": 14, "depth": 14, "texture": "marble"}},
                    "avatar": {"name": "vespera"},
                    "rooms": [
                        {
                            "name": "Rotunda",
                            "default": True,
                            "boundary": [[-7, -7], [7, -7], [7, 7], [-7, 7]],
                            "things": [{"name": "Floor", "geometry": "floor", "position": [0, 0, 0]}],
                            "portals": [{"name": "NorthGate", "position": [0, 1, 6]}],
                        },
                        {
                            "name": "Terrace",
                            "boundary": [[-5, -5], [5, -5], [5, 5], [-5, 5]],
                            "portals": [{"name": "SouthGate", "position": [0, 1, -4]}],
                        },
                    ],
                    "portal_links": [["NorthGate", "SouthGate"]],
                },
            })
            self.assertNotIn("isError", res, res)
            sc = res["structuredContent"]
            self.assertTrue(sc["saved"])
            self.assertEqual(sc["rooms"], ["Rotunda", "Terrace"])
            # Teleport into Rotunda, take map PNG, and step through NorthGate -> Terrace
            g = srv.call("vworlds_go_to", {"session": sid, "name": "Rotunda"})
            self.assertEqual(g["structuredContent"]["room"], "Rotunda")
            m = srv.call("vworlds_map", {"session": sid, "size": 256})
            self.assertTrue(any(item.get("type") == "image" for item in m["content"]))
            p = srv.call("vworlds_portal", {"session": sid, "name": "NorthGate"})
            self.assertEqual(p["structuredContent"]["room"], "Terrace")
        srv.call("vworlds_leave", {"session": sid})

    def test_safe_and_read_only_modes_touch_no_files(self):
        from vworlds_agent.http_transport import filter_tools
        with tempfile.TemporaryDirectory() as folder:
            target = os.path.join(folder, "new", "map.png")
            for mode in ("safe", "read-only"):
                srv = Server("vworlds", "t", filter_tools(make_tools(Manager(force_fake=True)), mode))
                if mode == "safe":
                    opened = srv.call("vworlds_connect", {"world": "Gallery", "local_file": target})
                    self.assertTrue(opened.get("isError"))
                    self.assertFalse(srv.call("vworlds_connect", {"world": "Gallery"}).get("isError"))
                    self.assertFalse(srv.call("vworlds_map", {}).get("isError"))
                refused = srv.call("vworlds_map", {"save_to": target})
                self.assertTrue(refused.get("isError"))
                self.assertIn("save_to", refused["content"][0]["text"])
                self.assertEqual(os.listdir(folder), [])
            # With every tool, the caller may.
            srv = Server("vworlds", "t", filter_tools(make_tools(Manager(force_fake=True)), "all"))
            srv.call("vworlds_connect", {"world": "Gallery"})
            self.assertFalse(srv.call("vworlds_map", {"save_to": target}).get("isError"))
            self.assertTrue(os.path.isfile(target))

    def test_http_transport_auth_and_safe_filter(self):
        import threading
        import urllib.error
        import urllib.request
        from vworlds_agent.http_transport import filter_tools, make_http_server
        mgr = Manager(force_fake=True)
        safe_tools = filter_tools(make_tools(mgr), "safe")
        safe_names = {t["name"] for t in safe_tools}
        self.assertIn("vworlds_map", safe_names)
        self.assertNotIn("vworlds_make_xmesh", safe_names)
        self.assertNotIn("vworlds_build_world", safe_names)
        srv = Server("vworlds", "t", safe_tools)
        with self.assertRaises(ValueError):
            make_http_server(srv, host="0.0.0.0", port=0, token=None)
        httpd = make_http_server(srv, host="127.0.0.1", port=0, token="sec_tok")
        port = httpd.server_address[1]
        th = threading.Thread(target=httpd.serve_forever, daemon=True)
        th.start()
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{port}/health", timeout=5) as resp:
                self.assertEqual(resp.status, 200)
                self.assertTrue(json.loads(resp.read())["ok"])
            req_unauth = urllib.request.Request(
                f"http://127.0.0.1:{port}/mcp",
                data=b'{"jsonrpc":"2.0","id":1,"method":"ping"}',
                headers={"Content-Type": "application/json"},
            )
            with self.assertRaises(urllib.error.HTTPError) as exc:
                urllib.request.urlopen(req_unauth, timeout=5)
            self.assertEqual(exc.exception.code, 401)
            req_ok = urllib.request.Request(
                f"http://127.0.0.1:{port}/mcp",
                data=b'{"jsonrpc":"2.0","id":1,"method":"tools/list"}',
                headers={"Content-Type": "application/json", "Authorization": "Bearer sec_tok"},
            )
            with urllib.request.urlopen(req_ok, timeout=5) as resp:
                data = json.loads(resp.read())
                self.assertEqual(len(data["result"]["tools"]), len(safe_tools))
        finally:
            httpd.shutdown()
            httpd.server_close()


if __name__ == "__main__":
    unittest.main()
