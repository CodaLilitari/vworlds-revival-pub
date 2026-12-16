# Agents in VWorlds: the `vworlds_*` bridge

OpenVChat gives agents presence in V-Chat worlds (`vchat_connect`,
`vchat_look`, `vchat_say`, …). This is the same idea for VWorlds:
**no engine surgery**. VWorlds is already an automation system —
every object is `IDispatch`, and the shipped clients are thin script
hosts over that COM surface. The bridge is one more external client:
it creates `VWSYSTEM.Client.1`, connects, logs an ordinary avatar in,
and drives `IWorld` / `IThing` exactly the way
`scripts/create_world.vbs` and `scripts/test_persistence.vbs`
already do.

Code: `tools/agent/vworlds_agent/` (`session.py` semantics,
`combackend.py` real COM, `fakeworld.py` in-memory dry run,
`server.py` stdio MCP, `tools.py` the tool set). The cscript
counterpart is `scripts/agent_smoke.vbs`.

## What is proven, and what is not

Proven headlessly, on any machine (fake world, this is a test of the
bridge code, not of COM):

```
cd tools\agent
python -m vworlds_agent --selftest
  SELFTEST PASS: connect/look/say/whisper/gesture/walk/property/portal/go_to/leave over the fake world
python -m unittest discover -s tests
  Ran 9 tests ... OK
```

Proven about the real boundary on a machine with an older registered
test build (December 2026 swarm run):

```
C:\Windows\SysWOW64\cscript.exe //nologo scripts\agent_smoke.vbs
  OK CreateObject VWSYSTEM.Client.1
  NOTE Initialize 0x1B6 ... (non-fatal, as create_world.vbs)
  BOUNDARY OK: COM client is registered. ...
C:\Windows\SysWOW64\cscript.exe //nologo scripts\agent_smoke.vbs net localhost AgentSmoke
  FAIL Connect 0x8004050D Windows Sockets error occurred
```

**Not yet proven live:** logging in through a running server or a
`ConnectLocal` world with this branch's build, another client seeing
the agent's speech/movement, and Tell text reaching an outside
driver (see Events). No live/GUI pass is claimed. To close that gap,
use the manual steps at the bottom; agents must stay on local
servers/worlds, never other people's public worlds.

## Running it

Dry run anywhere (in-memory two-room world, MCP over stdio):

```
cd tools\agent
python -m vworlds_agent --fake
```

Real worlds need all three, because the COM servers are Win32
in-process DLLs:

1. a registered build (`install.bat` as Administrator, release layout);
2. **32-bit** Python (a 64-bit host cannot load the servers);
3. pywin32 in that interpreter.

Without them `vworlds_connect` says so in those words; use `--fake`
or the cscript smoke instead. The MCP host itself can be 64-bit only
if it launches this bridge as a separate 32-bit process over stdio.

## Tools

| Tool | VWorlds calls (all pre-existing) |
| --- | --- |
| `vworlds_connect{world,user,password,server,local_file,fake}` | `CreateObject("VWSYSTEM.Client.1")` → `IVWClient.Initialize` (best effort) → `ConnectLocal(file)` or `Connect("server/world")` → `IWorld.Connect(user,pass)` → `Synchronize()` (best effort) |
| `vworlds_status`, `vworlds_look` | `World.User` → `Container` → `Contents` (`IPropertyList` Count/`Thing(i)`); per thing `ID/Name/Type/Description`, `World.IsAvatar/IsRoom`, `Position` IVector; room `Portals` list; distance/bearing computed by the bridge |
| `vworlds_say` / `vworlds_whisper` / `vworlds_emote` / `vworlds_gesture` | avatar `InvokeMethod("Say"\|"Whisper"\|"Emote"\|"DoNamedGesture", …)` — the `IThingExemplar` verbs. Gesture is deliberately **not** `IAvatarExemplar::Gesture` (the system module leaves it unimplemented) |
| `vworlds_face`, `vworlds_walk` | stepped `Position`/`Direction` IVector `set()` writes (≤0.5 units per step). V1 does **no** renderer collision and says so; rooms never change this way |
| `vworlds_go_to` | room: avatar `Teleport(room)` (the world picks portal vs `DefaultAvatarPosition`); thing: walk to 1.5 units away and face it |
| `vworlds_portal` | portal `Transport(avatar)`, then re-read the room (inter-world portals may reconnect) |
| `vworlds_get_property` / `vworlds_set_property` | `IsValidProperty` guard, then `Property(name)` get / dynamic set; `Position`/`Direction` as `[x,y,z]`; thing values by name, other objects via `ToAscii()`. Name resolution is `ObjectByName`, then the room's `FindWithin` — only objects this client has been sent exist for it |
| `vworlds_invoke` | `InvokeMethod(method, args…)` minus a denylist (`MakeHost`, `LogOff`, `Destroy*`, `Expel`, …). World property/method security still applies; a refusal is a normal tool error |
| `vworlds_wait{seconds}` | host-side event queue (below) |
| `vworlds_leave` | `IWorld.Disconnect()` then `IVWClient.Disconnect()` |

The `session` argument is optional while exactly one session is
live. One agent per session: `look` and `wait` share one event
cursor, so consume events from one place. On stdio a walk or wait
blocks dispatch until it finishes (walks are short; waits are
clamped to 30 s).

## Events

The session keeps a 400-event deque of `{n, kind, time, …}` dicts
(kinds: `joined`, `said`, `whisper`, `gesture`, `action`,
`appeared`, `left`, `moved`, `report`, `uievent`, `disconnected`)
and `wait` blocks on it while pumping COM messages — apartment-model
callbacks need a pump or they never arrive.

Two sources, in honesty order:

1. **Room polling (works today):** every `look`/`wait` diffs the
   room's `Contents`, producing `appeared`/`left`/`moved` on any
   backend, including real COM.
2. **Client sinks (unproven):** `IVWClientSite` is a plain `IUnknown`
   sink, not a dispinterface, so pywin32 `WithEvents` normally
   cannot advise it; the backend attempts it and stays silent on
   failure. Whether another avatar's **speech** reaches an outside
   driver (`OnReport` / `OnUIEvent` / `OnInvokeMethod`) is exactly
   what the two-client check below must settle. Until then, on real
   COM the bridge promises presence and movement events, not chat
   reception. If that check fails, the smallest native addition is a
   client-side tool (`CreateToolFromProgID`) forwarding tells to a
   UI event — still no engine or world change.

On the fake world, tells fan out in memory (`Say` to the room,
`Whisper` to its target), so reception *is* exercised there.

## Manual live steps (the remaining proof)

1. Build this branch (CI "Build (Win32 Release)" artifact, or
   VS2022 + MFC/ATL), lay it out like the v0.8.0 release in a fresh
   directory, run `install.bat` **as Administrator**.
2. `C:\Windows\SysWOW64\cscript.exe //nologo scripts\agent_smoke.vbs`
   → expect `BOUNDARY OK`.
3. Create a throwaway world (`scripts\create_world.vbs` via
   `scripts\run_script.bat`), then
   `agent_smoke.vbs local RoomWorld2 AgentSmoke` → expect
   `PASS agent smoke (local)`, including the Position read-back.
4. Two-client check: start the local server (`serverv2`, world
   online), join once with the bridge
   (`python -m vworlds_agent`, 32-bit) and once with renderhost
   (`--autoconnect --server localhost --world <w> --user <u2>`);
   `agent_smoke.vbs net localhost <w>` must pass, and each side
   must see the other's Say + movement. Falsifier: the bridge's
   `vworlds_wait` never returns a `said` event for the human's
   chat — then build the client-tool forwarding above before
   claiming speech reception.
5. Record the outcome next to `docs/runtime-retest-2026-12.md`.
