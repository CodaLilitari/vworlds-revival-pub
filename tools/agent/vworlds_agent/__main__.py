"""python -m vworlds_agent: VWorlds presence for agents, over stdio.

Run from tools/agent (or put it on PYTHONPATH):

  python -m vworlds_agent --fake        dry run: in-memory world
  python -m vworlds_agent --selftest    fake journey, prints PASS
  python -m vworlds_agent               real worlds (32-bit Python,
                                        pywin32, registered build)

Real sessions connect only where vworlds_connect points them
(localhost / a local file by default). There is no public-server
default; do not point agents at other people's worlds.
"""
import argparse
import os
import sys

if __package__ in (None, ""):        # run as a file: make tools/agent importable
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from vworlds_agent import __version__          # noqa: E402
from vworlds_agent.server import Server        # noqa: E402
from vworlds_agent.tools import Manager, make_tools  # noqa: E402

INSTRUCTIONS = """VWorlds: Microsoft Virtual Worlds, for agents.

- Be in a world: vworlds_connect (world + user; server defaults to
  localhost, or local_file for ConnectLocal; fake=true for the dry-run
  world), then vworlds_look, vworlds_say, vworlds_whisper,
  vworlds_gesture, vworlds_walk, vworlds_go_to, vworlds_portal.
- Objects: vworlds_get_property / vworlds_set_property read and write
  IThing properties ('me' is your avatar); vworlds_invoke is the
  gated escape hatch. Permissions are the world's: refusals are errors.
- vworlds_wait listens; look and wait share one event cursor, so one
  agent per session. vworlds_leave disconnects.
- Walking writes Position in steps and does no renderer collision;
  rooms change through go_to (Teleport) and portal (Transport)."""


def selftest():
    """The whole journey against the fake world; exit 0 prints PASS."""
    from vworlds_agent import session as session_mod
    from vworlds_agent.fakeworld import FakeBackend, FakeWorldState
    from vworlds_agent.session import Session
    session_mod.STEP_SECONDS = 0.0
    state = FakeWorldState()
    alpha = Session(FakeBackend(state))
    beta = Session(FakeBackend(state))
    alpha.connect(user="alpha")
    beta.connect(user="beta")
    seen = alpha.look()
    assert [p["name"] for p in seen["people"]] == ["beta"], seen
    assert [t["name"] for t in seen["nearby"]] == \
        ["TestCube", "DoorToSecond"], seen
    alpha.say("hello room")
    heard = beta.wait(2)
    assert any(e["kind"] == "said" and e["text"] == "hello room"
               for e in heard), heard
    alpha.whisper("beta", "just you")
    heard = beta.wait(2)
    assert any(e["kind"] == "whisper" for e in heard), heard
    alpha.gesture("wave")
    heard = beta.wait(2)
    assert any(e.get("gesture") == "wave" for e in heard), heard
    walked = alpha.walk_to(2.0, 2.0)
    assert walked["at"] == [2.0, 1.0, 2.0], walked
    beta_seen = beta.look()
    mover = [p for p in beta_seen["people"] if p["name"] == "alpha"][0]
    assert mover["position"] == [2.0, 1.0, 2.0], mover
    wrote = alpha.set_property(None, "Description", "An agent.")
    assert wrote["value"] == "An agent.", wrote
    read = beta.get_property("alpha", "Description")
    assert read["value"] == "An agent.", read
    through = alpha.use_portal("DoorToSecond")
    assert through["room"] == "SecondRoom", through
    back = alpha.go_to("MainRoom")
    assert back["room"] == "MainRoom", back
    alpha.leave()
    beta.leave()
    print("SELFTEST PASS: connect/look/say/whisper/gesture/walk/"
          "property/portal/go_to/leave over the fake world")
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(prog="python -m vworlds_agent")
    parser.add_argument("--fake", action="store_true",
                        help="every connect uses the in-memory world")
    parser.add_argument("--selftest", action="store_true",
                        help="run the fake-world journey and exit")
    args = parser.parse_args(argv)
    if args.selftest:
        return selftest()
    manager = Manager(force_fake=args.fake)
    try:
        Server("vworlds", __version__, make_tools(manager),
               INSTRUCTIONS).serve()
    finally:
        manager.close_all()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
