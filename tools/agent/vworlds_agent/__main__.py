"""python -m vworlds_agent: VWorlds presence & world authoring MCP server.

Run from tools/agent (or put it on PYTHONPATH):

  python -m vworlds_agent --fake                  dry run: in-memory world (stdio)
  python -m vworlds_agent --selftest              fake journey + authoring self-test
  python -m vworlds_agent --http 8767 --fake      loopback HTTP MCP server
  python -m vworlds_agent                         real worlds (Windows x64 or Win32)

Real sessions connect only where vworlds_connect points them
(localhost / a local file by default). There is no public-server
default; do not point agents at other people's worlds.
"""
import argparse
import os
import sys
import tempfile

if __package__ in (None, ""):        # run as a file: make tools/agent importable
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from vworlds_agent import __version__          # noqa: E402
from vworlds_agent.http_transport import filter_tools, make_http_server  # noqa: E402
from vworlds_agent.server import Server        # noqa: E402
from vworlds_agent.tools import Manager, make_tools  # noqa: E402

INSTRUCTIONS = """VWorlds: Microsoft Virtual Worlds, for agents.

- Be in a world: vworlds_connect (world + user; server defaults to
  localhost, or local_file for ConnectLocal; fake=true for the dry-run
  world), then vworlds_look, vworlds_map, vworlds_say, vworlds_whisper,
  vworlds_gesture, vworlds_walk, vworlds_go_to, vworlds_portal.
- Build worlds & avatars: vworlds_make_xmesh (DX6 .x + BMP texture),
  vworlds_make_avatar (27-frame .spr/.gif + 24x24 thumbnail),
  vworlds_create_room, vworlds_create_thing, vworlds_create_portal,
  vworlds_save_world, and one-shot vworlds_build_world.
- Objects: vworlds_get_property / vworlds_set_property read and write
  IThing properties ('me' is your avatar); vworlds_invoke is the
  gated escape hatch. Permissions are the world's: refusals are errors.
- vworlds_wait listens; look and wait share one event cursor, so one
  agent per session. vworlds_leave disconnects."""


def selftest():
    """The whole presence + authoring journey against the fake world; exit 0 prints PASS."""
    from vworlds_agent import session as session_mod
    from vworlds_agent.fakeworld import FakeBackend, FakeWorldState
    from vworlds_agent.session import Session
    from vworlds_agent.worldbuilder import build_world_from_spec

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

    # Verify top-down map + X-mesh + 27-frame sprite + declarative world authoring
    png_bytes, meta = alpha.room_map(size=256)
    assert png_bytes[:8] == b"\x89PNG\r\n\x1a\n", "invalid map PNG"
    assert meta["room"] == "MainRoom", meta

    with tempfile.TemporaryDirectory(prefix="vw_selftest_") as td:
        rep = build_world_from_spec(
            alpha,
            spec={
                "textures": {"marble": {"pattern": "observatory_marble", "width": 64, "height": 64}},
                "meshes": {"floor": {"kind": "floor", "width": 10, "depth": 10, "texture": "marble"}},
                "avatar": {"name": "vespera", "save_sheet": os.path.join(td, "vespera_sheet.png")},
                "rooms": [
                    {
                        "name": "Observatory",
                        "boundary": [[-5, -5], [5, -5], [5, 5], [-5, 5]],
                        "things": [{"name": "Floor", "geometry": "floor", "position": [0, 0, 0]}],
                        "portals": [{"name": "GateOut", "position": [0, 1, 4]}],
                    }
                ],
            },
            assets_dir=td,
            avatar_dir=td,
            save=True,
        )
        assert rep["saved"] and rep["rooms"] == ["Observatory"], rep
        assert os.path.isfile(rep["avatar"]["spr"]), rep

    alpha.leave()
    beta.leave()
    print("SELFTEST PASS: connect/look/map/say/whisper/gesture/walk/"
          "property/portal/go_to/authoring/leave over the fake world")
    return 0


def protocol_stdout():
    """Keeps stdout for the protocol: whatever else prints in this process, such as the V-Worlds engine or a script
    of the world, goes to stderr from now on."""
    sys.stdout.flush()
    out = os.fdopen(os.dup(1), "wb")
    os.dup2(2, 1)
    return out


def main(argv=None):
    parser = argparse.ArgumentParser(prog="python -m vworlds_agent")
    parser.add_argument("--fake", action="store_true",
                        help="every connect uses the in-memory world")
    parser.add_argument("--selftest", action="store_true",
                        help="run the fake-world journey + authoring test and exit")
    parser.add_argument("--http", type=int, default=0, metavar="PORT",
                        help="serve MCP over stateless Streamable HTTP on PORT instead of stdio")
    parser.add_argument("--host", default="127.0.0.1",
                        help="HTTP bind host (default 127.0.0.1)")
    parser.add_argument("--http-token", default=os.environ.get("VWORLDS_HTTP_TOKEN"),
                        help="bearer token for HTTP /mcp (required for non-loopback or --public-host)")
    parser.add_argument("--public-host", default=None,
                        help="allowed Host/Origin when fronted by a TLS tunnel")
    parser.add_argument("--http-tools", choices=("safe", "read-only", "all"), default="safe",
                        help="tool filter for HTTP mode (default: safe)")
    args = parser.parse_args(argv)
    if args.selftest:
        return selftest()
    manager = Manager(force_fake=args.fake)
    try:
        tools = make_tools(manager)
        if args.http:
            srv = Server("vworlds", __version__, filter_tools(tools, args.http_tools), INSTRUCTIONS)
            httpd = make_http_server(
                srv, host=args.host, port=args.http,
                token=args.http_token, public_host=args.public_host,
            )
            print(f"vworlds_agent HTTP MCP listening on http://{args.host}:{args.http}/mcp "
                  f"({len(srv.tools)} tools, mode={args.http_tools})", file=sys.stderr, flush=True)
            try:
                httpd.serve_forever()
            except KeyboardInterrupt:
                pass
            finally:
                httpd.server_close()
        else:
            Server("vworlds", __version__, tools, INSTRUCTIONS).serve(stdout=protocol_stdout())
    finally:
        manager.close_all()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
