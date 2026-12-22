"""Headless unit tests for scripts/py/ Python replacements of legacy WSH .vbs scripts."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
if REPO_ROOT not in sys.path:
    sys.path.insert(0, REPO_ROOT)

from scripts.py import agent_smoke, build_starlight_observatory, create_allworlds, create_world, starlight_host_agent, test_persistence  # noqa: E402
from scripts.py.vworlds_com import MockVWClient  # noqa: E402


class TestCreateWorld(unittest.TestCase):
    def test_build_world_populates_modules_room_artifacts_and_boundary(self) -> None:
        client = MockVWClient()
        world = create_world.build_world("RoomWorld2", client=client, save=True)
        self.assertTrue(client.initialized)
        self.assertEqual([m[0] for m in world.modules], ["Multimedia", "Studio", "Foundation"])
        self.assertEqual(world.Global.DefaultSpriteFile, "default.spr")
        self.assertIsNotNone(world.Global.DefaultRoom)
        self.assertEqual(world.Global.DefaultRoom.Name, "MainRoom")
        names = [world.Global.DefaultRoom.Contents.Property(i).Name for i in range(world.Global.DefaultRoom.Contents.Count)]
        self.assertEqual(names, ["TestCube", "VendingMachine"])
        self.assertIsNotNone(world.Global.DefaultRoom.BoundaryList)
        self.assertEqual(world.Global.DefaultRoom.BoundaryList.Count, 1)
        self.assertEqual(world.saved, 1)

    def test_cli_dry_run_exits_zero(self) -> None:
        proc = subprocess.run(
            [sys.executable, os.path.join(REPO_ROOT, "scripts", "py", "create_world.py"), "--dry-run", "--save"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("VendingMachine created", proc.stdout)
        self.assertIn("Done!", proc.stdout)


class TestCreateAllWorlds(unittest.TestCase):
    def test_all_five_sample_worlds_build_expected_counts(self) -> None:
        expected = {
            "Gallery": 14,
            "Home": 22,
            "Landscape": 12,
            "Office": 27,
            "Spuck": 6,
        }
        for name, count in expected.items():
            client = MockVWClient()
            world, placed = create_allworlds.build_sample_world(name, client=client)
            self.assertEqual(placed, count, f"{name} object count mismatch")
            self.assertEqual(world.Global.DefaultRoom.Name, "Main")
            self.assertEqual(world.Global.DefaultRoom.Contents.Count, count)

    def test_unknown_world_returns_nonzero(self) -> None:
        rc = create_allworlds.main(["NotARealWorld", "--dry-run"])
        self.assertEqual(rc, 1)


class TestAgentSmoke(unittest.TestCase):
    def test_probe_local_and_net_modes(self) -> None:
        self.assertEqual(agent_smoke.run_smoke("probe", dry_run=True), 0)
        client = MockVWClient()
        create_world.build_world("SmokeWorld", client=client)
        self.assertEqual(
            agent_smoke.run_smoke("local", world_target="SmokeWorld", user="Vespera", client=client),
            0,
        )
        self.assertEqual(
            agent_smoke.run_smoke("net", server="localhost", world_target="SmokeWorld", user="Vespera", client=client),
            0,
        )

    def test_cli_dry_run_local(self) -> None:
        proc = subprocess.run(
            [sys.executable, os.path.join(REPO_ROOT, "scripts", "py", "agent_smoke.py"), "local", "Demo", "Vespera", "--dry-run"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("PASS agent smoke (local)", proc.stdout)


class TestPersistence(unittest.TestCase):
    def test_save_and_verify_roundtrip(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            state_file = os.path.join(tmp, "persisttest.json")
            rc_save = test_persistence.run_save(dry_run=True, state_file=state_file)
            self.assertEqual(rc_save, 0)
            self.assertTrue(os.path.exists(state_file))

            rc_verify = test_persistence.run_verify(dry_run=True, state_file=state_file)
            self.assertEqual(rc_verify, 0)


class TestStarlightObservatory(unittest.TestCase):
    def test_fake_build_generates_world_meshes_avatar_and_maps(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = build_starlight_observatory.build_observatory(fake=True, out_dir=tmp)
            rep = res["report"]
            self.assertEqual(rep["rooms"], ["StarlightRotunda", "StarlightTerrace"])
            self.assertEqual(rep["portals"], ["NorthPortal", "SouthPortal"])
            self.assertEqual(len(rep["meshes"]), 17)
            self.assertEqual(len(rep["textures"]), 9)
            self.assertTrue(os.path.isfile(rep["avatar"]["spr"]))
            self.assertTrue(os.path.isfile(res["sheet"]))
            self.assertEqual(len(res["maps"]), 2)
            for mp in res["maps"]:
                self.assertTrue(os.path.isfile(mp))

    def test_two_hosts_do_not_talk_forever(self) -> None:
        said, queue, hosts = [], [], {}

        class Room:
            """Hears one host and passes it to the other, as a room would."""

            def __init__(self, me, other):
                self.me, self.other = me, other

            def handle(self, request):
                tool, args = request["params"]["name"], request["params"]["arguments"]
                said.append((self.me, tool))
                heard = {"vworlds_say": {"kind": "said", "text": args.get("text")},
                         "vworlds_gesture": {"kind": "gesture", "gesture": args.get("name") or "Wave"}}.get(tool)
                if heard and len(said) < 2000:
                    queue.append((self.other, {"who": self.me, **heard}))
                return {"result": {"content": [], "structuredContent": {}}}

        for me, other in (("Ann", "Ben"), ("Ben", "Ann")):
            hosts[me] = starlight_host_agent.StarlightHostAgent(Room(me, other), user=me)
        queue.append(("Ann", {"kind": "appeared", "who": "Ben"}))
        while queue:
            to, event = queue.pop(0)
            hosts[to].handle_events([event])
        self.assertLess(len(said), 200)

    def test_starlight_host_agent_two_room_portal_tour(self) -> None:
        res = starlight_host_agent.run_fake_demo(verbose=False)
        actions = res["host_actions"]
        self.assertTrue(any(a["action"] == "greet" and a["who"] == "Stargazer" for a in actions), actions)
        self.assertTrue(any(a["action"] == "reply" and a.get("topic") == "astrolabe" for a in actions), actions)
        self.assertTrue(any(a["action"] == "fortune" and a["who"] == "Stargazer" for a in actions), actions)
        tours = [a for a in actions if a["action"] == "tour"]
        self.assertEqual(len(tours), 1, actions)
        self.assertEqual(
            tours[0]["rooms"],
            ["StarlightRotunda", "StarlightTerrace", "StarlightRotunda"],
        )
        self.assertEqual(
            tours[0]["stops"],
            ["AstrolabePedestal", "EastRoseWindow", "NorthPortal", "BeaconOrb"],
        )
        said_texts = [e.get("text", "") for e in res["visitor_events"] if e.get("kind") == "said"]
        self.assertTrue(any("Welcome to Starlight Observatory" in t for t in said_texts))
        self.assertTrue(any("completes our two-room tour" in t for t in said_texts))
        self.assertEqual(res["map_meta"]["room"], "StarlightRotunda")


if __name__ == "__main__":
    unittest.main()
