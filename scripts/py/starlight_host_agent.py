#!/usr/bin/env python3
"""Autonomous V-Worlds MCP host agent ("Vespera") for StarlightObservatory.

Drives V-Worlds strictly through the MCP tool surface (``vworlds_connect``,
``vworlds_look``, ``vworlds_wait``, ``vworlds_say``, ``vworlds_whisper``,
``vworlds_gesture``, ``vworlds_walk``, ``vworlds_go_to``, ``vworlds_portal``,
``vworlds_map``, ``vworlds_leave``) across either:
  - a live Windows 64-bit (x64-sdl3) or 32-bit (win32-classic/win32-sdl3)
    V-Worlds server or local ``.vwc`` database, OR
  - the cross-platform headless ``--fake`` world (including ``--demo``, a
    self-contained two-agent tour across StarlightRotunda and StarlightTerrace).

Usage:
    # Self-contained two-agent interactive tour demo (runs anywhere):
    python scripts/py/starlight_host_agent.py --demo

    # Host live on a running Windows x64/Win32 V-Worlds server:
    python scripts/py/starlight_host_agent.py --server localhost --world StarlightObservatory
"""

from __future__ import annotations

import argparse
import collections
import os
import sys
import tempfile
import threading
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
AGENT_DIR = REPO_ROOT / "tools" / "agent"
PY_SCRIPTS_DIR = Path(__file__).resolve().parent
for p in (AGENT_DIR, PY_SCRIPTS_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

from vworlds_agent import session as vw_session  # noqa: E402
from vworlds_agent.fakeworld import FakeWorldState  # noqa: E402
from vworlds_agent.server import Server  # noqa: E402
from vworlds_agent.tools import Manager, make_tools  # noqa: E402


CONSTELLATIONS: list[tuple[str, str]] = [
    ("Vespera's Lantern", "A calm meridian favors builders who check their math before laying stone."),
    ("The Brass Sextant", "Every bearing aligns when the inner and outer armillary rings cross in counterpoint."),
    ("Lyra's Loom", "Fine threads of starlight weave worlds that outlast the machines that drew them."),
    ("The Northern Arch", "Step through NorthPortal onto StarlightTerrace when curiosity calls."),
    ("Aurora's Ribbon", "Emerald and violet friezes shimmer brightest when two travelers share the rotunda."),
    ("The Moonlit Terrace", "Open sky above slate stone clears the mind after long hours in the trenches."),
]

# Two hosts in one room would greet, wave at and answer each other without end, so nobody gets more
# than a few answers a minute.
ANSWERS_EACH = 8
ANSWERS_SECONDS = 60.0

HELP_TEXT = (
    "Welcome to Starlight Observatory! Say 'tour' for a two-room portal walk, "
    "or ask about 'astrolabe', 'dome', 'windows', 'terrace', 'beacon', 'portal', 'stars', or 'wave'."
)


def _mcp_call(srv: Server, tool_name: str, **arguments) -> dict:
    resp = srv.handle({
        "jsonrpc": "2.0",
        "id": 1,
        "method": "tools/call",
        "params": {"name": tool_name, "arguments": arguments},
    })
    res = resp["result"]
    if res.get("isError"):
        raise RuntimeError(f"MCP tool {tool_name} failed: {res['content'][0]['text']}")
    return res


def constellation_reading(seed: str) -> str:
    h = 2166136261
    for ch in seed:
        h ^= ord(ch)
        h = (h * 16777619) & 0xFFFFFFFF
    name, omen = CONSTELLATIONS[h % len(CONSTELLATIONS)]
    return f"{name}: {omen}"


class StarlightHostAgent:
    """Autonomous V-Worlds host state machine driven through vworlds_* MCP tools."""

    def __init__(
        self,
        srv: Server | None = None,
        *,
        user: str = "Vespera",
        avatar: str = "vespera.spr",
        on_log=None,
    ) -> None:
        self.srv = srv or Server("vworlds-agent", "0.10.0", make_tools(Manager()))
        self.user = user
        self.avatar = avatar
        self.session: str | None = None
        self.greeted: set[str] = set()
        self.answered: dict[str, collections.deque] = {}
        self.actions: list[dict] = []
        self.beacon_lit: bool = True
        self._log = on_log or (lambda msg: None)

    def _call(self, tool_name: str, **arguments) -> dict:
        if self.session and "session" not in arguments and tool_name != "vworlds_connect":
            arguments["session"] = self.session
        return _mcp_call(self.srv, tool_name, **arguments)

    def connect(
        self,
        *,
        world: str | None = "StarlightObservatory",
        server: str | None = None,
        local_file: str | None = None,
        password: str = "",
        fake: bool | None = None,
    ) -> str:
        args: dict = {"user": self.user, "password": password, "avatar": self.avatar}
        if world:
            args["world"] = world
        if server:
            args["server"] = server
        if local_file:
            args["local_file"] = local_file
        if fake is not None:
            args["fake"] = bool(fake)
        res = self._call("vworlds_connect", **args)
        sc = res["structuredContent"]
        self.session = sc["session"]
        self._log(f"[{self.user}] connected to {sc.get('world')} in room {sc.get('room')} (session {self.session})")
        return self.session

    def current_room(self) -> str:
        res = self._call("vworlds_status")
        return str(res["structuredContent"].get("room") or "")

    def say(self, text: str) -> None:
        self._call("vworlds_say", text=text)
        self._log(f"<{self.user}> {text}")

    def whisper(self, target: str, text: str) -> None:
        self._call("vworlds_whisper", who=target, text=text)
        self._log(f"<{self.user} -> {target}> {text}")

    def gesture(self, name: str = "Wave") -> None:
        try:
            self._call("vworlds_gesture", gesture=name)
            self._log(f"* {self.user} ({name})")
        except RuntimeError:
            pass

    def go_to(self, name: str) -> bool:
        try:
            self._call("vworlds_go_to", name=name)
            return True
        except RuntimeError as exc:
            self._log(f"[{self.user}] could not move to {name}: {exc}")
            return False

    def use_portal(self, portal_name: str) -> str | None:
        try:
            res = self._call("vworlds_portal", name=portal_name)
            room = res["structuredContent"].get("room")
            self._log(f"[{self.user}] crossed {portal_name} -> {room}")
            return str(room) if room else None
        except RuntimeError as exc:
            self._log(f"[{self.user}] could not cross {portal_name}: {exc}")
            return None

    def greet_visitor(self, who: str) -> None:
        self.greeted.add(who.lower())
        self.gesture("Wave")
        self.say(
            f"Welcome to Starlight Observatory, {who}! Say 'tour' for a two-room walk "
            "across the Rotunda and Terrace, or ask about the astrolabe, beacon, or stars."
        )
        self.actions.append({"action": "greet", "who": who})

    def run_tour(self, requester: str | None = None) -> list[str]:
        visited_rooms: list[str] = []
        visited_stops: list[str] = []
        start_room = self.current_room()
        if start_room:
            visited_rooms.append(start_room)

        self.gesture("Wave")
        self.say(
            f"Follow me, {requester} — starting our guided tour of Starlight Observatory!"
            if requester
            else "Starting a guided tour of Starlight Observatory!"
        )

        # Ensure we begin in StarlightRotunda if currently on the terrace
        if start_room == "StarlightTerrace":
            r = self.use_portal("SouthPortal")
            if r:
                visited_rooms.append(r)

        if self.go_to("AstrolabePedestal"):
            visited_stops.append("AstrolabePedestal")
        self.gesture("Wave")
        self.say(
            "Stop 1 — The Brass Armillary Astrolabe: three tilted rings orbit our luminous "
            "CelestialCore above this stepped marble pedestal."
        )

        if self.go_to("EastRoseWindow"):
            visited_stops.append("EastRoseWindow")
        self.say(
            "Stop 2 — Stained-Glass Rose Windows & Aurora Friezes: twin rose windows flank the hall "
            "beneath shimmering aurora friezes and our vaulted night-sky dome."
        )

        if self.go_to("NorthPortal"):
            visited_stops.append("NorthPortal")
        self.say("Stop 3 — Crossing NorthPortal onto the open-air StarlightTerrace!")
        terrace = self.use_portal("NorthPortal")
        if terrace:
            visited_rooms.append(terrace)

        if self.go_to("BeaconOrb"):
            visited_stops.append("BeaconOrb")
        self.gesture("Wave")
        self.say(
            "Stop 4 — StarlightTerrace & Celestial Beacon: moonlit slate stone surrounded by twin "
            "brass spires beneath the open star dome."
        )

        rotunda = self.use_portal("SouthPortal")
        if rotunda:
            visited_rooms.append(rotunda)
        self.gesture("Wave")
        self.say("Back inside StarlightRotunda — that completes our two-room tour!")

        self.actions.append({
            "action": "tour",
            "who": requester,
            "rooms": visited_rooms,
            "stops": visited_stops,
        })
        return visited_stops

    def handle_speech(self, speaker: str, text: str, *, is_whisper: bool = False) -> str | None:
        low = text.strip().lower()
        if not low:
            return None

        reply_fn = (lambda msg: self.whisper(speaker, msg)) if is_whisper else self.say

        if any(w in low for w in ("tour", "guide", "show me around")):
            self.run_tour(requester=speaker)
            return "tour"

        if any(w in low for w in ("astrolabe", "armillary", "core", "rings")):
            self.go_to("AstrolabePedestal")
            self.gesture("Wave")
            reply_fn(
                "The central brass armillary pairs three tilted rings around CelestialCore atop "
                "our octagonal marble pedestal. In QuickJS-ng worlds, InspectAstrolabe() logs every alignment."
            )
            self.actions.append({"action": "reply", "topic": "astrolabe", "who": speaker})
            return "astrolabe"

        if any(w in low for w in ("beacon", "lantern", "light")):
            self.beacon_lit = not self.beacon_lit
            state = "ignited — pulsing aquamarine starlight" if self.beacon_lit else "resting in cool moonlight"
            reply_fn(f"Starlight Terrace beacon toggled for {speaker}: now {state}.")
            self.actions.append({"action": "beacon", "lit": self.beacon_lit, "who": speaker})
            return "beacon"

        if any(w in low for w in ("fortune", "stars", "constellation", "sky", "dome")):
            reading = constellation_reading(f"{speaker}:{text}")
            reply_fn(f"Under StarlightDome, your constellation reading is {reading}")
            self.actions.append({"action": "fortune", "who": speaker})
            return "fortune"

        if any(w in low for w in ("portal", "terrace", "north")):
            self.go_to("NorthPortal")
            reply_fn(
                "NorthPortal links StarlightRotunda straight onto the moonlit StarlightTerrace, "
                "with SouthPortal returning here."
            )
            self.actions.append({"action": "reply", "topic": "portal", "who": speaker})
            return "portal"

        if any(w in low for w in ("window", "aurora", "glass")):
            self.go_to("EastRoseWindow")
            reply_fn(
                "Twin stained-glass rose windows glow in the East and West alcoves beneath four "
                "shimmering aurora friezes circling the upper rotunda."
            )
            self.actions.append({"action": "reply", "topic": "windows", "who": speaker})
            return "windows"

        if any(w in low for w in ("wave", "hello", "hi ", "hey")) or low in ("hi", "hello"):
            self.gesture("Wave")
            reply_fn(f"Hello under the starlight, {speaker}! Say 'tour' to explore both rooms.")
            self.actions.append({"action": "gesture", "topic": "wave", "who": speaker})
            return "wave"

        if "help" in low or "?" in low:
            reply_fn(HELP_TEXT)
            self.actions.append({"action": "reply", "topic": "help", "who": speaker})
            return "help"

        return None

    def _enough_for(self, who: str) -> bool:
        """Has this person had all the answers of this minute? Counts the one about to be given."""
        times = self.answered.setdefault(who.lower(), collections.deque(maxlen=ANSWERS_EACH))
        now = time.monotonic()
        if len(times) == ANSWERS_EACH and now - times[0] < ANSWERS_SECONDS:
            return True
        times.append(now)
        return False

    def handle_events(self, events: list[dict]) -> list[str]:
        handled: list[str] = []
        for ev in events:
            kind = ev.get("kind")
            who = ev.get("who") or ""
            if who.lower() == self.user.lower():
                continue
            if kind in ("appeared", "said", "whisper", "gesture") and self._enough_for(who):
                continue
            if kind == "appeared" and who:
                thing = ev.get("thing") or {}
                if thing.get("is_avatar", True) and who.lower() not in self.greeted:
                    self.greet_visitor(who)
                    handled.append(f"greet:{who}")
            elif kind == "said" and who:
                topic = self.handle_speech(who, ev.get("text", ""), is_whisper=False)
                if topic:
                    handled.append(f"said:{topic}")
            elif kind == "whisper" and who:
                topic = self.handle_speech(who, ev.get("text", ""), is_whisper=True)
                if topic:
                    handled.append(f"whisper:{topic}")
            elif kind == "gesture" and who:
                if "wave" in str(ev.get("gesture", "")).lower():
                    self.gesture("Wave")
                    handled.append(f"wave_back:{who}")
        return handled

    def step(self, wait_seconds: float = 1.0) -> list[str]:
        res = self._call("vworlds_wait", seconds=float(wait_seconds))
        events = res["structuredContent"].get("events", [])
        return self.handle_events(events)

    def run_forever(self, wait_seconds: float = 1.0, max_cycles: int | None = None) -> None:
        cycles = 0
        try:
            while max_cycles is None or cycles < max_cycles:
                self.step(wait_seconds=wait_seconds)
                cycles += 1
        except KeyboardInterrupt:
            pass

    def close(self) -> None:
        if self.session:
            try:
                self._call("vworlds_leave")
            except Exception:
                pass
            self.session = None


def run_fake_demo(*, verbose: bool = True) -> dict:
    """Build StarlightObservatory in FakeWorldState and run a two-agent interactive tour."""
    import build_starlight_observatory

    transcript: list[str] = []

    def log(msg: str) -> None:
        transcript.append(msg)
        if verbose:
            print(msg)

    saved_step = vw_session.STEP_SECONDS
    vw_session.STEP_SECONDS = 0.0

    with tempfile.TemporaryDirectory(prefix="vw_starlight_host_") as tmp:
        shared_state = FakeWorldState(name="StarlightObservatory")
        manager = Manager(force_fake=True, fake_state=shared_state)
        srv = Server("vworlds-agent", "0.10.0", make_tools(manager))

        # 1. Build StarlightObservatory inside the shared FakeWorldState
        builder_sid = _mcp_call(
            srv,
            "vworlds_connect",
            world="StarlightObservatory",
            user="Builder",
            fake=True,
        )["structuredContent"]["session"]
        spec = build_starlight_observatory.observatory_spec()
        assets_dir = os.path.join(tmp, "_StarlightObservatory")
        avatar_dir = os.path.join(tmp, "Avatar Graphics")
        _mcp_call(
            srv,
            "vworlds_build_world",
            session=builder_sid,
            spec=spec,
            assets_dir=assets_dir,
            geometry_prefix="_StarlightObservatory/",
            avatar_dir=avatar_dir,
            save=True,
        )
        _mcp_call(srv, "vworlds_leave", session=builder_sid)

        host = StarlightHostAgent(srv, user="Vespera", avatar="vespera.spr", on_log=log)
        visitor_sid = None
        stop_ev = threading.Event()
        host_err: list[Exception] = []

        try:
            host.connect(world="StarlightObservatory", fake=True)

            def host_loop() -> None:
                try:
                    while not stop_ev.is_set():
                        host.step(wait_seconds=0.05)
                except Exception as exc:
                    host_err.append(exc)

            hthread = threading.Thread(target=host_loop, daemon=True)
            hthread.start()

            # 2. Connect Stargazer into StarlightRotunda
            v_res = _mcp_call(
                srv,
                "vworlds_connect",
                world="StarlightObservatory",
                user="Stargazer",
                avatar="vespera.spr",
                fake=True,
            )
            visitor_sid = v_res["structuredContent"]["session"]
            log("[Stargazer] entered StarlightRotunda")

            visitor_events: list[dict] = []

            def collect(predicate, timeout: float = 4.0) -> None:
                deadline = time.time() + timeout
                while time.time() < deadline:
                    ev = _mcp_call(srv, "vworlds_wait", session=visitor_sid, seconds=0.1)[
                        "structuredContent"
                    ]["events"]
                    visitor_events.extend(ev)
                    if predicate(visitor_events):
                        return

            # Greeting on arrival
            collect(lambda evs: any(e.get("kind") == "said" and "Welcome to Starlight Observatory" in e.get("text", "") for e in evs))

            # Ask about the astrolabe
            log("<Stargazer> Tell me about the astrolabe!")
            _mcp_call(srv, "vworlds_say", session=visitor_sid, text="Tell me about the astrolabe!")
            collect(lambda evs: any(e.get("kind") == "said" and "InspectAstrolabe" in e.get("text", "") for e in evs))

            # Ask for a constellation reading
            log("<Stargazer> Read the stars for me")
            _mcp_call(srv, "vworlds_say", session=visitor_sid, text="Read the stars for me")
            collect(lambda evs: any(e.get("kind") == "said" and "constellation reading" in e.get("text", "") for e in evs))

            # Trigger full two-room portal tour (Rotunda -> NorthPortal -> Terrace -> SouthPortal -> Rotunda)
            log("<Stargazer> tour")
            _mcp_call(srv, "vworlds_say", session=visitor_sid, text="tour")
            collect(
                lambda evs: any(e.get("kind") == "said" and "completes our two-room tour" in e.get("text", "") for e in evs),
                timeout=6.0,
            )

            # Capture a live top-down map after the tour
            map_res = _mcp_call(srv, "vworlds_map", session=visitor_sid, size=512)
            map_meta = map_res["structuredContent"]

            stop_ev.set()
            hthread.join(timeout=3.0)
            if host_err:
                raise host_err[0]

            return {
                "host_actions": list(host.actions),
                "visitor_events": visitor_events,
                "map_meta": map_meta,
                "transcript": transcript,
            }
        finally:
            stop_ev.set()
            if visitor_sid:
                try:
                    _mcp_call(srv, "vworlds_leave", session=visitor_sid)
                except Exception:
                    pass
            host.close()
            manager.close_all()
            vw_session.STEP_SECONDS = saved_step


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Autonomous Vespera host agent for V-Worlds StarlightObservatory.")
    ap.add_argument("--demo", action="store_true", help="Run a self-contained two-agent fake-world demo and exit.")
    ap.add_argument("--fake", action="store_true", help="Connect to the in-memory fake world.")
    ap.add_argument("--server", default=None, help="V-Worlds server hostname (e.g. localhost).")
    ap.add_argument("--world", default="StarlightObservatory", help="World name (default: StarlightObservatory).")
    ap.add_argument("--local-file", default=None, help="Optional local .vwc file for ConnectLocal.")
    ap.add_argument("--user", default="Vespera", help="Avatar login name (default: Vespera).")
    ap.add_argument("--password", default="", help="Account password if required.")
    ap.add_argument("--avatar", default="vespera.spr", help="Sprite avatar filename (default: vespera.spr).")
    ap.add_argument("--wait-seconds", type=float, default=1.0, help="Event poll interval in seconds.")
    args = ap.parse_args(argv)
    sys.stdout.reconfigure(errors="backslashreplace")   # people talk in any alphabet, a pipe's code page isn't that wide

    if args.demo:
        res = run_fake_demo(verbose=True)
        print(f"\nDemo complete: {len(res['host_actions'])} host actions, {len(res['visitor_events'])} visitor events.")
        return 0

    host = StarlightHostAgent(user=args.user, avatar=args.avatar, on_log=print)
    try:
        host.connect(
            world=args.world,
            server=args.server,
            local_file=args.local_file,
            password=args.password,
            fake=True if args.fake else None,
        )
        host.run_forever(wait_seconds=args.wait_seconds)
    finally:
        host.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
