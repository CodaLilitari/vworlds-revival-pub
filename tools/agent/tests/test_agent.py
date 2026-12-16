"""Tests for the VWorlds agent bridge (fake world + MCP surface).

Run from tools/agent:  python -m unittest discover -s tests -v
Everything here is the in-memory backend; the COM backend is only
checked to refuse honestly off a 32-bit+pywin32 host.
"""
import json
import os
import subprocess
import sys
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
        self.assertEqual(len(names), 16)
        self.assertIn("vworlds_connect", names)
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
        self.assertEqual(len(lines[1]["result"]["tools"]), 16)
        joined = lines[2]["result"]["structuredContent"]
        self.assertEqual(joined["user"], "stdio")
        looked = lines[3]["result"]["structuredContent"]
        self.assertEqual(looked["room"]["name"], "MainRoom")


class ComBackendHonesty(unittest.TestCase):
    def test_refuses_without_32bit_pywin32(self):
        import struct
        try:
            import win32com.client  # noqa: F401
            have = True
        except ImportError:
            have = False
        if have and struct.calcsize("P") * 8 == 32:
            self.skipTest("real COM host: run scripts/agent_smoke.vbs")
        from vworlds_agent.combackend import ComBackend
        with self.assertRaises(AgentError) as caught:
            ComBackend()
        self.assertIn("32-bit", str(caught.exception))


if __name__ == "__main__":
    unittest.main()
