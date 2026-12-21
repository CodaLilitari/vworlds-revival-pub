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
`combackend.py` real Windows 64-bit/32-bit COM, `com_dispatch.py`
zero-dependency stdlib `ctypes` `IDispatch` engine, `fakeworld.py`
in-memory dry run, `server.py` stdio MCP, `http_transport.py` loopback
Streamable HTTP MCP, `xmesh.py` DX6 `.x` + 24-bit BMP generator,
`spritegen.py` native 27-frame `.spr`/`.gif` avatar generator,
`mapview.py` top-down room floorplan PNG renderer, `worldbuilder.py`
declarative multi-room world builder, and `tools.py` the 24-tool MCP
surface). The cscript counterpart is `scripts/agent_smoke.vbs`, and the
end-to-end world & avatar authoring example is
`scripts/py/build_starlight_observatory.py`.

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

**Live-verified on Windows 11 Build 26300 (16 December 2026, `f2b1461`):**
- Both **32-bit (Win32)** and **native 64-bit (x64)** COM servers register cleanly (`9/9` DLLs, `exit=0`).
- `scripts/agent_smoke.vbs` passes live in both `probe` (`BOUNDARY OK`) and `net` modes against a running `serverV2.exe` (`x64-sdl3` & `win32-classic`), including avatar login, room enumeration, `Say`, and `Position` read-back.
- **Two-client speech reception is proven POSITIVE:** a second client (`AliceSpeaker`) sending `Say` over the network fires `IVWClientSite::OnUIEvent("OnTell", IPropertyList{source, target, message})` directly on the receiving client — verified both in native C++ (`webclient-wv2.exe --client mud` receiving `"Hello Vespera from AliceSpeaker!"`) and in Classic IE (`uictrl.dll` after `uictrl.odl` fix `f2b1461`).
- Keep agents on local servers/worlds only, never other people's public worlds.

## Running it

Dry run anywhere (in-memory two-room world, MCP over stdio):

```
cd tools\agent
python -m vworlds_agent --fake
```

Streamable HTTP MCP mode (stateless `POST /mcp` + `GET /health`, loopback-only unless `--http-token` is set; `--http-tools safe`, the default, leaves out every tool and argument that opens or writes a file on this computer):

```
cd tools\agent
python -m vworlds_agent --http 8767 --fake
```

Real worlds need an installed, COM-registered build matching your Python bitness:

1. a registered build (`install.bat` as Administrator — registers `win32-classic`/`win32-sdl3` under `WOW6432Node` for 32-bit hosts, or `x64-sdl3` natively for 64-bit hosts; both can coexist side-by-side);
2. stock Windows Python matching the registered build's bitness (**64-bit Python** for `x64-sdl3`, or **32-bit Python** for `win32-classic`/`win32-sdl3`) — `pywin32` is optional, as `com_dispatch.py` falls back automatically to Python's stdlib `ctypes` `IDispatch` client with zero third-party packages!

Without Windows COM registration, `vworlds_connect` says so plainly; use `--fake`
or `scripts/agent_smoke.vbs` (with `System32\cscript.exe` for x64 or
`SysWOW64\cscript.exe` for Win32) instead.

## Tools (24 MCP tools)

| Tool | VWorlds calls & capabilities |
| --- | --- |
| `vworlds_connect{world,user,password,server,local_file,avatar,bootstrap,fake}` | `CreateObject("VWSYSTEM.Client.1")` → `IVWClient.Initialize` → `ConnectLocal(file)` (optionally bootstrapping Multimedia/Studio/Foundation modules when `bootstrap=true`) or `Connect("server/world")` → `IWorld.Connect(user,pass)` → optional `InitializeSpriteGraphics(avatar, ...)` → `Synchronize()` |
| `vworlds_status`, `vworlds_look{map,map_size}` | `World.User` → `Container` → `Contents` (`IPropertyList` Count/`Thing(i)`); per thing `ID/Name/Type/Description/Position/Direction`, `World.IsAvatar/IsRoom`, room `Portals`, distance/bearing, and optional inline top-down PNG floorplan (`map=true`) |
| `vworlds_map{size,save_to}` | Renders a top-down PNG floorplan of the current room showing collision boundaries, things, portals, other avatars, and your own position & facing arrow |
| `vworlds_say` / `vworlds_whisper` / `vworlds_emote` / `vworlds_gesture` | avatar `InvokeMethod("Say"\|"Whisper"\|"Emote"\|"DoNamedGesture", …)` — the `IThingExemplar` verbs. Gesture is deliberately **not** `IAvatarExemplar::Gesture` (the system module leaves it unimplemented) |
| `vworlds_face`, `vworlds_walk` | stepped `Position`/`Direction` IVector `set()` writes (≤0.5 units per step). V1 does **no** renderer collision and says so; rooms never change this way |
| `vworlds_go_to` | room: avatar `Teleport(room)` (the world picks portal vs `DefaultAvatarPosition`); thing: walk to 1.5 units away and face it |
| `vworlds_portal` | portal `Transport(avatar)`, then re-read the room (inter-world portals may reconnect) |
| `vworlds_get_property` / `vworlds_set_property` | `IsValidProperty` guard, then `Property(name)` get / dynamic set; `Position`/`Direction` as `[x,y,z]`; thing values by name, other objects via `ToAscii()` |
| `vworlds_invoke` | `InvokeMethod(method, args…)` minus a denylist (`MakeHost`, `LogOff`, `Destroy*`, `Expel`, …). World property/method security still applies; a refusal is a normal tool error |
| `vworlds_wait{seconds}` | host-side event queue (decoding `OnUIEvent("OnTell")` into `said`/`whisper` when advised, plus room-contents polling) |
| `vworlds_make_xmesh{kind,out,texture_pattern,...}` | Generates DX6 text (`xof 0302txt 0064`) 3D models (`floor`, `walls`, `dome`, `column`, `pedestal`, `sphere`, `ring`, `arch`, `spire`, `panel`, `box`) plus procedural 24-bit BMP textures |
| `vworlds_make_avatar{out_dir,name,colors,save_sheet}` | Generates native V-Worlds 27-frame `128×128` transparent GIF89a sprite sheet, `24×24` thumbnail GIF, and `SPRITE 00.00.00.0001` `.spr` definition (6 viewing angles + gestures) |
| `vworlds_create_room`, `vworlds_create_thing`, `vworlds_create_portal`, `vworlds_save_world` | Live COM (and `--fake`) world authoring: `CreateInstance` for Rooms/Artifacts/Portals, `BoundaryList` collision polygons, `InitializeGraphics` / `InitializeSpriteGraphics`, portal linking (`SetDestinationByID` / `Destinations.Add`), and `SaveDatabase()` |
| `vworlds_build_world{spec,assets_dir,geometry_prefix,avatar_dir,save}` | One-shot declarative multi-room world + `.x`/`.bmp` mesh + `.spr` avatar builder |
| `vworlds_leave` | `IWorld.Disconnect()` then `IVWClient.Disconnect()` |

## Agent-built world & sprite avatar example (`StarlightObservatory`)

[`scripts/py/build_starlight_observatory.py`](../scripts/py/build_starlight_observatory.py) builds an original two-room world (**`StarlightObservatory`**: `StarlightRotunda` + `StarlightTerrace` linked by `NorthPortal`/`SouthPortal`, 17 DX6 `.x` models, 9 procedural 24-bit BMP textures, collision `BoundaryList`s) and a 27-frame native sprite avatar (**`vespera.spr`** / `vespera.gif` / `tvespera.gif`) strictly through `vworlds_agent`'s MCP tools — live-verified on 64-bit Windows 11 (`x64-sdl3` `serverV2.exe` + `renderhost.exe`):

```bash
# Headless dry run anywhere:
python scripts/py/build_starlight_observatory.py --fake --out ./starlight_vw_demo

# Live Windows x64 or Win32 registered V-Worlds build (zero pywin32 needed):
python scripts/py/build_starlight_observatory.py --vworlds-root C:\path\to\x64-sdl3
```

![Starlight Observatory live in 64-bit V-Worlds with Vespera sprite avatar](images/vworlds-starlight-observatory-modern.png)

![Vespera 27-frame V-Worlds sprite avatar sheet](images/vworlds-vespera-sprite-sheet.png)

### Interactive scripted experience & autonomous host (`starlight_observatory.js` + `starlight_host_agent.py`)

- **[`scripts/starlight_observatory.js`](../scripts/starlight_observatory.js)** provides native QuickJS-ng (`VWORLDS_SCRIPT_ENGINE=quickjs`) observatory methods (`InspectAstrolabe`, `ToggleStarlightBeacon`, `ConstellationFortune`, `GuidedTourStep`) that interact with `World.This` and `World.Find("CelestialCore")` / `World.Find("BeaconOrb")`, covered directly in `vwscript_js_tests`.
- **[`scripts/py/starlight_host_agent.py`](../scripts/py/starlight_host_agent.py)** runs **Vespera** (`vespera.spr`) as a live multi-agent MCP host that greets visitors on arrival, answers prompts (`astrolabe`, `beacon`, `stars`, `portal`, `windows`, `wave`, `help`), and leads two-room guided tours across `StarlightRotunda` -> `NorthPortal` -> `StarlightTerrace` (`BeaconOrb`) -> `SouthPortal`:

```bash
# Self-contained two-agent dry-run tour (works on Linux, macOS, and Windows):
python scripts/py/starlight_host_agent.py --demo

# Host live on a running Windows x64/Win32 V-Worlds server:
python scripts/py/starlight_host_agent.py --server localhost --world StarlightObservatory
```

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
2. **Client sinks (proven live on 16 December 2026):** `IVWClientSite`
   is a plain `IUnknown` sink (not a dispinterface), and live two-client
   testing on Windows 11 proved that cross-client `Say`/`Whisper` invokes
   `IVWClientSite::OnUIEvent("OnTell", IPropertyList)` with `source`,
   `target`, and `message` properties (exercised in `webclient-wv2.exe`
   and Classic IE after `f2b1461`). Because Python's `pywin32`
   `WithEvents` only advises dispinterfaces, `combackend.py` attempts
   advising best-effort and falls back cleanly to room polling for
   presence/movement; any C++ or `VWCLIENTUI.ClientCtrl.1` dispinterface
   host (whose `_DVwcliocxEvents` typelib is now exported in `uictrl.dll`
   as of `f2b1461`) receives `OnUIEvent("OnTell")` directly.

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
