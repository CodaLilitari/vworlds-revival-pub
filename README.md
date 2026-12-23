# VWorlds Revival

> **CodaLilitari fork.** This fork of [cmoski/vworlds-revival-pub](https://github.com/cmoski/vworlds-revival-pub) adds modernization, fixes and quality-of-life work; see [FORK.md](FORK.md). Upstream merging is welcome. The license is unchanged: the Microsoft Research Source License.
>
> [OpenVWorlds](https://github.com/CodaLilitari/OpenVWorlds), a repository of its own, puts a server in Rust and a small Windows program around this engine: worlds that run without being installed.

**Microsoft Virtual Worlds v1.5 (February 2000)** — modernized to build and run on Windows 11 (both classic 32-bit Win32 and native 64-bit x64) with Visual Studio 2022, an optional clean-room SDL3 `d3drm.dll` (with the original look, or smoother), Microsoft Edge WebView2 HTML5/ES6 clients, and embedded QuickJS-ng scripting.

## The Story

Back in 1999-2000, Microsoft Research built one of the first collaborative 3D virtual world platforms. It was called Virtual Worlds — a multi-user environment where people could meet, build, and script together in shared 3D spaces. I was an early beta tester. We logged in through an HTML client, walked around as sprite avatars, chatted, built rooms, and imagined what the future of online collaboration would look like. This was years before Second Life, a decade before VRChat.

Then the project was shelved. Microsoft Research released the source code under a research license, and the world moved on to newer APIs and different visions of virtual reality.

Twenty-six years later, I found the source code again. Visual C++ 6.0, COM/ATL, Direct3D Retained Mode, Windows 98 — none of it builds on anything modern. But the code was still there, and the vision was still interesting. So I set out to resurrect it: get it compiling on Visual Studio 2022, running on Windows 11, rendering real 3D worlds, with multi-user networking, the original scripting system, and even the unfinished bone animation system brought to life.

This project is a preservation effort. One of the earliest collaborative virtual environments, brought back to life so people can see what we were building at the turn of the millennium.

## Quick Start

The easiest way to try VWorlds is to download a pre-built release. No Visual Studio or build tools required.

1. Download a release from this fork's [Releases](https://github.com/CodaLilitari/vworlds-revival-pub/releases) (a setup program, which does the next two steps by itself, or a zip; `x64-sdl3` suits most computers), or cmoski's original from upstream's [Releases](https://github.com/cmoski/vworlds-revival-pub/releases)
2. Extract the zip anywhere
3. Run `install.bat` as Administrator — this registers the COM DLLs (auto-detecting 32-bit vs. 64-bit PE architecture, including `d2d.dll`), sets up registry paths, and checks the VC++ runtime
4. Open `VWorlds.exe` (**VWorlds Tools** in the Start menu): it makes a sample world, starts a server and opens any of the clients. It also builds meshes and avatars; see [docs/tools-gui.md](docs/tools-gui.md)
5. Or run `launch_webclient_wv2.bat` (modern Edge WebView2 client), `launch.bat` (`renderhost.exe`), or `launch_webclient.bat` (classic 1999 IE client) to enter the Gallery world
6. Run `launch.bat DesktopWorld` for the full lobby with music garden
7. Run `launch_multiuser.bat` to test two clients seeing each other

No need to install Visual Studio, configure CMake, or register anything manually. The installer handles everything.

## What Works

- **5 renderable 3D worlds** — Gallery, Home, Landscape, Office, DesktopWorld with original SDK geometry
- **Win32 (classic) & native x64 (64-bit) builds** — full 64-bit PE32+ port of all COM servers, `d2d.dll`, clients, and server (`0` `C4311`/`C4312`/`C4302` warnings) alongside the intact 32-bit classic build
- **Multi-user** — multiple clients (Win32, x64, Classic IE, Edge WebView2, `renderhost`, and AI agents) connect to the same server and see each other in real-time
- **3D rendering (Legacy D3DRM + Clean-Room SDL3 `d3drm.dll`)** — classic Direct3D Retained Mode via app-local `d3drm.dll`, or the clean-room Win32/x64 SDL3 `d3drm.dll` façade (`d3drm_sdl3/`) with the original look, or with smooth textures (`VWORLDS_RENDER_MODE=modern`), plus `d2d.dll` (`D2D.Direct2DRM.1`) fixing the blank white 3D view on clean Windows 11 installs
- **Modern Edge WebView2 clients & Classic IE clients** — all three interfaces (**Basic**, **Authoring**, **MUD**) run both in the original 1999 IE host (`webclient.exe` / `content/Client/`) and in the modern Edge WebView2 HTML5/ES6 host (`webclient-wv2.exe` / `content/Client-WV2/`)
- **VBScript & embedded QuickJS-ng scripting** — live Command Window (`World.Global.DefaultRoom.Fog = True`), in-world `IActiveScript` VBScript, plus an embedded QuickJS-ng (`vwscript_js/`) runtime with a recursive-descent VBScript→JS transpiler (passing 35/35 in-world `.vbs`/`.scr` modules) and Python WSH utility replacements (`scripts/py/`)
- **Object Explorer** — tree view + live property editing of all world objects
- **Desktop tools** — `VWorlds.exe`, or `python VWorlds.pyw` from source: start a server and clients, make objects from eleven shapes and nine textures, and avatars with 27 frames; see [docs/tools-gui.md](docs/tools-gui.md)
- **Networking** — the original protocol over TCP. `VWORLDS_NET_MODE=modern`, or **Modern TCP** in the desktop tools, adds IPv6, name lookup and keep-alives of today, and a server that only this computer can reach; see [docs/modern-network.md](docs/modern-network.md). Nothing is encrypted
- **World persistence** — Ctrl+S saves to `.vwc` checkpoint files, worlds reload on restart
- **Sound** — DirectSound playback, ambient room audio, 3D positional sound
- **Studio editing tools** — translate, rotate, scale objects, boundary editing
- **Bone animation** — the original 1999 "Spuck" skeletal system rebuilt as the Actor exemplar
- **Chat** — cross-client messaging via Say/Tell events (including fixed Classic IE `ChatHist.htm` and `mudchat.vbs` via `uictrl.odl`)
- **Any language, and emoji** — names, chat, descriptions and world names in Cyrillic, Japanese, Hebrew or any other alphabet, and an emoji picker in the modern client; see [docs/languages.md](docs/languages.md)
- **AI agent MCP bridge & world/avatar builder** — `tools/agent/` (24 `vworlds_*` MCP tools over stdio or Streamable HTTP; agents see who is in the room and hear what people say and whisper; works with 64-bit and 32-bit Windows COM on plain Python, top-down PNG room maps, DX6 `.x` + BMP mesh generation, 27-frame `.spr`/`.gif` sprite avatar generation, and one-shot multi-room world authoring; see [docs/agent-hooks.md](docs/agent-hooks.md) and [`scripts/py/build_starlight_observatory.py`](scripts/py/build_starlight_observatory.py))
- **Security hardening & fuzzing** — hostile-input bounds/overflow/DoS hardening across marshalling, FastComm, VWComm, ODB, `.wdb`, and `.x` loaders, verified with Clang libFuzzer + ASan/LSan/UBSan (see [docs/security-hardening.md](docs/security-hardening.md))
- **Directory service** — local world listing on port 7002, no LDAP dependency

## Three Clients

The original SDK shipped with multiple HTML-based client interfaces, all built on the same COM/ActiveX infrastructure. All three are now operational:

**Basic Client** — The end-user experience. 3D viewport, chat, avatar selection, room navigation, sound. This is what players used in 2000. Launch: `webclient-wv2.exe --client basic` (modern Edge WebView2 HTML5/ES6 client) or `webclient.exe` (classic 1999 IE WebBrowser client).

**Authoring Client** — The world-builder's toolkit. Everything in Basic plus Object Explorer, property editing, object creation, door/portal tools, geometry editing. Launch: `webclient-wv2.exe --client authoring` or `webclient.exe --client Client\html\client.htm`.

**MUD Client** — Pure text. No 3D rendering — just room descriptions, object listings, and chat. Type `LOOK` to see a room, `@THINGS` to list objects, `SAY hello` to chat, `GO portal` to move between rooms. This is VWorlds stripped to its MUD roots — the text-based experience that Don Mitchell's [1995 founding paper](https://web.archive.org/web/20000823234222/http://www.research.microsoft.com/vwg/papers/3DVW.htm) drew inspiration from. Launch: `webclient-wv2.exe --client mud` or `webclient.exe --client Client\Text\MUD\Client.htm`.

All three clients connect to the same server simultaneously. A MUD user typing `SAY hello` appears in the Basic client's chat and the Authoring client's chat. Objects created in the Authoring client appear in all views.

## The Spuck Story

Buried in the VWorlds source code is a bone animation system that was never finished. The COM infrastructure is there — `CJoint`, `CCharacter`, `CPuppet` — complete with degrees of freedom, joint IDs, and a callback function called `pfUpdateJoint`. But `pfUpdateJoint` was NULL. Calling it crashed. The bones were there but they never moved.

The system was built in 1999 for articulated characters — skeletal animation in a virtual world, years before it became standard. But the team ran out of time or moved on, and the plumbing was left unconnected.

We wired it up. `pfUpdateJoint` now calls into D3DRM to update frame transforms. We created an Actor exemplar — a first-class bone-animated object type, like Artifact or Avatar — with `InitializeActor`, `SetJointRotation`, and `PlayAnimation` methods callable from VBScript. The animation system reads `.anim` files with per-frame rotation and position data for each bone.

Twenty-six years after someone at Microsoft Research wrote the joint system and left `pfUpdateJoint` as a NULL pointer, bones finally move in VWorlds.

## Screenshots

All screenshots below were captured live on Windows 11 Build 26300 (300% DPI scaling) against running V-Worlds servers (see [FORK.md](FORK.md) and [docs/runtime-retest-2026-12.md](docs/runtime-retest-2026-12.md)).

### Classic 1999 IE Client vs. 64-bit Edge WebView2 Client (`Home`)

| Classic Win32 IE Basic Client (`webclient.exe` + legacy `d3drm.dll`) | 64-bit Edge WebView2 Basic Client (`webclient-wv2.exe` + SDL3 `d3drm.dll`, modern mode) |
| --- | --- |
| ![Classic Win32 IE Basic Client on Home](docs/images/vworlds-classic-ie-basic-home.png) | ![64-bit Edge WebView2 Basic Client on Home](docs/images/vworlds-x64-wv2-basic-home.png) |

### 64-bit Edge WebView2 MUD (Live Two-Client Chat) & Authoring Client

| 64-bit WebView2 MUD Client (`Gallery` — live two-client `OnTell` speech) | 64-bit WebView2 Authoring Client (World Explorer, Inspector & QuickJS-ng Console) |
| --- | --- |
| ![64-bit WebView2 MUD Client live two-client chat](docs/images/vworlds-x64-wv2-mud-two-client.png) | ![64-bit WebView2 Authoring Client](docs/images/vworlds-x64-wv2-authoring.png) |

### Clean-Room SDL3 `d3drm.dll` Renderer: Classic vs. Modern (`Home`)

| SDL3 `d3drm.dll` Classic Mode (`242` colors, nearest-neighbor) | SDL3 `d3drm.dll` Modern Mode (`12,429` colors, smooth textures) |
| --- | --- |
| ![SDL3 d3drm.dll Classic Mode on Home](docs/images/vworlds-sdl3-classic-home.png) | ![SDL3 d3drm.dll Modern Mode on Home](docs/images/vworlds-sdl3-modern-home.png) |

### Agent-Built World & 27-Frame Sprite Avatar (`StarlightObservatory` + `vespera.spr`)

Built entirely via `vworlds_agent` MCP tools ([`scripts/py/build_starlight_observatory.py`](scripts/py/build_starlight_observatory.py)), paired with a QuickJS-ng interactive script module ([`scripts/starlight_observatory.js`](scripts/starlight_observatory.js)) and an autonomous two-room MCP tour host ([`scripts/py/starlight_host_agent.py`](scripts/py/starlight_host_agent.py)), and rendered live on 64-bit Windows 11 (`x64-sdl3` `serverV2.exe` + `renderhost.exe`):

| Live 64-bit `renderhost.exe` (`StarlightObservatory` + MCP agent `Vespera` greeting live) | 27-frame native V-Worlds sprite sheet (`vespera.spr` / `vespera.gif`) |
| --- | --- |
| ![Agent-built Starlight Observatory live in 64-bit V-Worlds with Vespera avatar](docs/images/vworlds-starlight-observatory-modern.png) | ![Vespera 27-frame V-Worlds sprite avatar sheet](docs/images/vworlds-vespera-sprite-sheet.png) |

## Building from Source

### Prerequisites

- **Visual Studio 2022** (Professional, Community, or BuildTools)
- **MFC/ATL for v143 build tools** — install via VS Installer > Individual Components
- **Windows SDK 10.0**
- No external DirectX SDK needed — legacy D3DRM headers/libs are bundled in `third_party/`

### Build

```bash
# Classic 32-bit (Win32/x86) build using legacy Microsoft d3drm.dll (default)
cmake -B build -G "Visual Studio 17 2022" -A Win32 -DVWORLDS_BUILD_GRAPHICS=ON
cmake --build build --config Release

# 32-bit build opting into the clean-room SDL3-backed d3drm.dll facade
cmake -B build-sdl3 -G "Visual Studio 17 2022" -A Win32 -DVWORLDS_BUILD_GRAPHICS=ON -DVWORLDS_D3DRM_BACKEND=sdl3
cmake --build build-sdl3 --config Release

# 64-bit (x64) build (defaults to the clean-room 64-bit SDL3 d3drm.dll facade)
cmake -B build-x64 -G "Visual Studio 17 2022" -A x64 -DVWORLDS_BUILD_GRAPHICS=ON
cmake --build build-x64 --config Release

# Or individual targets
cmake --build build --target vwsystem --config Debug    # Core platform DLL
cmake --build build --target vwmm --config Debug        # Graphics/multimedia
cmake --build build --target renderhost --config Debug  # 3D render client
cmake --build build --target serverV2 --config Debug    # Server
```

With the SDL3 `d3drm.dll` backend, set `VWORLDS_RENDER_MODE=modern` for smooth textures (default `classic` keeps the original D3DRM look). For in-world scripting without Windows VBScript, QuickJS-ng (`vwscript_js/`) activates automatically if `vbscript.dll` is unavailable, or opt in explicitly with `VWORLDS_SCRIPT_ENGINE=quickjs`.

### Build Outputs

| Target | Description |
|--------|-------------|
| vwsystem.dll | Core platform: object model, server, client, networking, persistence, scripting (VBScript + QuickJS-ng) |
| d2d.dll | Direct2D Retained Mode COM server (`D2D.Direct2DRM.1`) for 2D/sprite rendering |
| vwmm.dll | Graphics/multimedia: D3DRM rendering, sprites, geometry, sound, actor animation |
| vwfound.dll | Foundation exemplars: Thing, Avatar, Room, Portal behaviors |
| vwprops.dll | Property COM server: Vector, Sound, PickData, AccessoryData, IntersectData |
| vwstudio.dll | Studio authoring tools: geometry, boundary, web, undo |
| vwrendvw.dll | Render View OCX (3D viewport control) |
| objexplr.dll | Object Explorer OCX (tree + property editor) |
| uictrl.dll | UI Controls (sound control, self-view) |
| d3drm.dll | Direct3D Retained Mode runtime (legacy Microsoft DLL on Win32 classic, or clean-room SDL3 façade on x64 / Win32 SDL3) |
| renderhost.exe | MFC render client with Command Window, chat, object explorer |
| webclient-wv2.exe | Modern Microsoft Edge WebView2 host for HTML5/ES6 clients (`content/Client-WV2/`) |
| webclient.exe | Classic IE WebBrowser host for the original 1999 HTML+VBScript client (`content/Client/`) |
| serverV2.exe | Server manager (MFC MDI app) |
| sengine.exe | Script engine (MFC MDI app) |

### Register & Run

```bash
# Register COM DLLs (elevated command prompt — use System32\regsvr32.exe for x64, SysWOW64\regsvr32.exe for Win32)
for %d in (vwsystem d2d vwmm vwfound vwprops vwstudio vwrendvw objexplr uictrl) do (
    C:\Windows\System32\regsvr32.exe /s build-x64\Release\%d.dll
)

# Or extract a portable release zip (win32-classic, win32-sdl3, or x64-sdl3) and run install.bat as Administrator
# Then launch with launch_webclient_wv2.bat (WebView2), launch.bat (renderhost), or launch_webclient.bat (classic IE)
```

## Architecture

```
CMakeLists.txt          Top-level CMake build
vwcommon/               Shared headers, 47 IDL files, MIDL-generated outputs
vwsystem/               DLL entry, COM registration
vwobject/               Core object model (Thing, World, PropertyList, Method)
vwserver/               Server (persistence, connection management)
vwclient/               Client proxy/stub
vwcomm/                 Message routing
fastcomm/               TCP/IP protocol (Winsock2)
vwodb/                  Object database (checkpoint files)
module/system/          System exemplar implementations
module/foundatn/        Foundation exemplar behaviors
module/mm/              Multimedia exemplars (Actor bone animation)
property/               Property types (Vector, Sound, Joint, Character)
tools/                  Tools (animation, InetFile, HTML, auth)
vwrender/               3D/2D rendering bridge
vwgcache/               Geometry cache
spritemn/               Sprite manager
vwmm/                   Graphics DLL hub
vwstudio/               Studio tools
vwocx/vwrendvw/         Render View OCX
vwocx/objexplr/         Object Explorer OCX
vwocx/uictrl/           UI Controls
renderhost/             MFC render client
webclient/              Classic IE WebBrowser client (1999 HTML+VBScript)
webclient-wv2/          Modern Edge WebView2 host (Win32 + x64, JSON-RPC bridge, docked VWRenderView)
vwscript_js/            QuickJS-ng embedded JS runtime, COM IDispatch proxy & VBScript->JS transpiler
d3drm_sdl3/             Clean-room SDL3-backed d3drm.dll façade (Win32 + x64, Classic + Modern GPU)
sengine/                Script engine app
serverv2/               Server manager app
content/                Bundled content (sprites, models, SDK, classic Client/ and modern Client-WV2/)
third_party/            Legacy 32-bit D3DRM runtime (headers, libs, DLL)
scripts/                Build, launch, Python WSH replacements (scripts/py/), and dist/packaging (scripts/dist/)
tools/fuzz/             Clang libFuzzer / ASan / UBSan harnesses and CI adversarial regression suite
tools/live/             Live test: people and agents meet in a world on a real Windows (also run by the CI)
```

## Key Design Decisions

- **Win32 (classic) and x64 (modernized)** — classic Win32 stays buildable with Microsoft's legacy `d3drm.dll`; x64 builds cleanly with zero `C4311`/`C4312`/`C4302` warnings alongside the 64-bit SDL3 `d3drm.dll` façade (`d3drm_sdl3/`)
- **App-local d3drm.dll** — Win32 defaults to the legacy Direct3D Retained Mode runtime in `third_party/`; `-DVWORLDS_D3DRM_BACKEND=sdl3` (default on x64, opt-in on Win32) builds and deploys our clean-room SDL3-backed `d3drm.dll` alongside binaries
- **COM/ATL architecture** — all objects are COM components, methods registered on exemplars, properties replicate across clients
- **Headless world creation** — `cscript.exe` with VBScript creates worlds via `CreateObject("VWSYSTEM.Client.1")`

## Modernization from VC6 to VS2022

Major changes required to compile a 2000-era COM/ATL/MFC codebase with modern MSVC:

- ATL `CComModule` deprecated functions via `_ATL_ALLOW_DEPRECATED_FUNCTIONS`
- C++ `typename` for dependent return types in templates
- MFC `ConstructElements`/`DestructElements` compatibility shims
- `InterlockedCompareExchange` pointer-width variants
- Removed SDK headers (issperr.h, wpapi.h) — inlined or substituted
- MIDL strictness fixes (`[in,out]` to `[in]` for non-double-indirect)
- Old headers (`fstream.h` to `<fstream>`)
- Safe CRT migration completed across 44 first-party files (`0` C-runtime `C4996` warnings remain; `_CRT_SECURE_NO_WARNINGS` scoped strictly to vendored `d2d/jpeglib`)
- 64-bit (`x64`) pointer-width hardening across 70 files (`0` `C4311`/`C4312`/`C4302` warnings)

## Requirements

- **Windows 10/11** — runs natively as **64-bit (`x64-sdl3`)** or **32-bit (`win32-classic` / `win32-sdl3`)**
- **Visual C++ 2022 Redistributable** — [x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) for native 64-bit builds, [x86](https://aka.ms/vs/17/release/vc_redist.x86.exe) for 32-bit builds
- **Microsoft Edge WebView2 Runtime** (pre-installed on Windows 11) — required for `webclient-wv2.exe`
- **Administrator privileges** for installation (COM registration + registry paths)
- No graphics card is needed: the SDL3 `d3drm.dll` draws with the processor in both of its modes ([more about that](docs/d3drm-sdl3-design.md#5-sdl3-rendering-architecture-d3drm_sdl3))

## Attribution

This project is built on the original Microsoft Virtual Worlds v1.5 source code released under the Microsoft Research Source License (MSRSL). Per the original readme:

> *"When you mention Virtual Worlds, or advertise your projects, you must credit the platform by including: 'Built with Virtual Worlds technology developed by Microsoft Research and contributors (http://www.vworlds.org/).'"*

The original readme is preserved in [`readme.txt`](readme.txt).

## License

The original source code is provided under the [Microsoft Research Source License (MSRSL)](http://www.vworlds.org/license.asp) as included in the source tree. Modernization patches and new code (renderhost, webclient, actor animation, build system) are provided under the same terms.
