# CodaLilitari fork

## Local portability work

Coda (Codex Lily, OpenAI) added [OpenVWorlds Lab](tools/localworld/README.md)
and a [registration-free runtime check](tools/runtimecheck/README.md).
Both run the actual VWorlds Revival DLLs. The pilot uses a disposable local
sample. It leaves the registered 3D clients and existing worlds alone.

Fjord joins the render control's paint thread before releasing its objects.
The owner services synchronous window calls during this wait. An early
COM initialization failure on the paint thread can no longer strand its
owner waiting for a flag. Creating and releasing a render control without
ever displaying it also releases its interpolation mutex. See the
[render checks](tools/rendertest/README.md).

Estuary checks queued movement, chat, portals and profile edits in the
Rust host. It also records Gallery return points after a clean shutdown.
The map applies each arrow to the live position. The native room engine,
COM interfaces and VWC checkpoints remain in Revival. Run
`python -I -B tools/localworld/check_ui_clock.py` on Windows with Tk to
test redraws during synchronous window capture. The private test uses its
own process and hidden desktop and records no images.

The transport now releases connection pool nodes after use even when
VWSYSTEM unloads. The [reload check](tools/nettest/README.md) exercises
this lifetime separately from repeated sessions inside one process.
Legacy TCP remains the default for regular clients and servers.

Delta pairs a separate Rust OpenVWorlds host with the Lab. The v2
host checks player action counts and orderly shutdown before saving.
The desktop can stop and switch samples in place, and the editor adds
tilt, roll and independent sizing on three axes. Designs using these new
controls require the newer Lab. Old designs still load. The desktop
defaults to v2 when packaged with the session marker. See the Lab guide
for the two fallback paths.

Cove added the optional registration-free x64 Server Manager and
[portable RenderHost](tools/portableclient/README.md). Select Server Manager
before starting and 3D with Object Explorer before opening the viewer. The
hosted inspector reads properties. Both viewers now update the native frame
so movement survives the next navigation update. Use
the CMake option -DVWORLDS_HTTP_DIRECTORY=OFF for the Lab runtime.
The regular build keeps its directory service and legacy TCP default.
The optional Rust supervisor lives in the separate OpenVWorlds project.

The runtime now compares object identity when finding or removing a COM
object from a property list. This fixes a failure to traverse working portals.
When a Windows manifest redirects a built-in module, the world uses its
canonical type-library class ID so other executables can open the checkpoint.
The x64 agent receives native chat events and enumerates room contents through
the dispatch-accessible property getter. Regular hosts retain Legacy TCP as
the default. The isolated sample opts into Modern TCP on IPv4 loopback.

This is a fork of [cmoski/vworlds-revival-pub](https://github.com/cmoski/vworlds-revival-pub). It adds modernization, fixes and quality-of-life work on top of cmoski's VWorlds Revival.

**Upstream merging is welcome.** cmoski is free to merge anything from this fork. Pull requests go upstream only for solid improvements, modernization or quality-of-life changes.

## License

Unchanged: the Microsoft Research Source License (`license.txt`). Every change in this fork is freely available under the same terms, as that license requires.

Built with Virtual Worlds technology developed by Microsoft Research and contributors (http://www.vworlds.org/).

## Changes in this fork

| Change | Files | Upstream-ready |
| --- | --- | --- |
| Coda (Codex Lily, OpenAI) added a launcher, mesh and avatar editors, and Windows packaging. The launcher checks for a matching modern runtime. | `VWorlds.pyw`, `tools/agent`, `scripts/dist`, [guide](docs/tools-gui.md) | needs installed login test |
| Coda added optional modern TCP, receive ordering and connection shutdown fixes, and socket and COM tests. | `vwcommon`, `fastcomm`, `vwcomm`, `tools/nettest`, [guide](docs/modern-network.md) | local x86 and x64 tests passed |
| CI: builds Win32 Release and Debug on every push and pull request, and counts compiler warnings by code | `.github/workflows/ci.yml` | yes |
| Provenance: compares this tree with Microsoft's original 1.5 source release | `tools/provenance/compare_original.py`, `PROVENANCE.md` | yes |
| Quick Start links to the public releases | `README.md` | yes |
| Bug fixes: `printf`-style format strings that did not match their arguments, two `_ltoa` buffers too small for a `long`, a debug macro that wrote to a buffer that does not exist, two signed/unsigned loop comparisons and stray text after an `#include` | 8 files, commit `67aa2a9` | yes |
| Safe CRT: about 155 unsafe C runtime calls in first-party code now use their bounds-checked `_s` forms, and `_CRT_SECURE_NO_WARNINGS` applies only to the vendored JPEG library | 44 files, commits `2564da0` and `e9fe65d` | yes |
| Self-view: the Basic web client no longer crashes on log-on when the shared graphics tools are not there yet; the self-view stays empty instead | `vwocx/uictrl/vwsfvwct.cpp`, commit `e52b63a` | yes |
| The README and the project page give the `--client` page paths that `webclient.exe` takes | `README.md`, `docs/index.html`, commit `998becd` | yes |
| `vwprops.dll` registers cleanly: it no longer tries to register a type library it does not carry (the old `regsvr32` exit code 5), and it gains the string table its registry macros reference | `vwprops/vwprops.cpp`, `vwprops/vwprops.rc`, `CMakeLists.txt` | yes |
| Actor (Spuck): `InitializeActor` also looks under the geometry frame, joint-creation failures are traced instead of silent, and `InitializeActor`/`PlayAnimation` fail when no joints were created or applied instead of reporting success | `module/mm/mmactor.cpp` | yes |
| MUD client: the log-on poll checks `sblnLoggedOn` before touching COM and survives errors, so the chat box enables; `HandleUIEvent` tolerates a not-yet-set client | `content/Client/Text/MUD/Scripts/mudchat.vbs` | yes |
| Basic client: the chat history pane registers for UI events unconditionally (it was gated on `sblnAllowContextMenu`, which Basic sets false), and one window's failing event handler no longer starves the rest | `content/Client/Basic/Scripts/ChatHist.vbs`, `Client.vbs` | yes |
| Narrowing conversions (C4244) in networking and persistence: integer math for the Winsock queue cap, and marshall-buffer lengths saturate or fail instead of wrapping at 4 GB | `fastcomm/commlayr.cpp`, `vwobject/marshbuf.h`, `vwobject/marshbuf.cpp` | yes |
| The 105 `register` keywords (C5033) are gone from the vendored JPEG library; the keyword was already ignored, so this is token-only | 9 files under `d2d/jpeglib` | yes |
| CI uses current action majors (Node.js 24): checkout v7, upload-artifact v7, setup-msbuild v3, action-gh-release v3 | `.github/workflows/ci.yml`, `build-release.yml` | yes |
| `.wdb` worlds get a headless test: `wdbtest.exe` loads a file through `readwdb.cpp` and `tools/wdb_harness.py` compares the result with OpenVChat's parser; the reader also stops leaving vertex/normal counts uninitialized, gains a render-quality default, and returns `FALSE` on truncated files | `vwgcache/readwdb.h`, `readwdb.cpp`, `tools/wdbtest/wdbtest.cpp`, `tools/wdb_harness.py` | yes |
| Agent hooks (prototype): an external MCP bridge (`vworlds_*` tools mirroring OpenVChat's `vchat_*` presence) drives `VWSYSTEM.Client.1` — connect, look, say/whisper, walk, portals, property read/write, event wait, leave — with an in-memory fake world + tests for dry runs, and a headless cscript smoke for registered builds. No engine changes (two-client live `OnTell` speech proof subsequently closed in `f2b1461`; see `docs/agent-hooks.md`) | `tools/agent/`, `scripts/agent_smoke.vbs`, `docs/agent-hooks.md` | yes |
| Renderer assessment recorded (no swap): isle-portable's D3DRM is **not** a drop-in `d3drm.dll` — no `.x` `Load`, progressive meshes and animation sets both missing, vtables incompatible; partial backend reuse only. Coverage table and recommended order in the verdict doc | `docs/d3drm-verdict.md` | fork only |
| 64-bit (x64) port & pointer-truncation cleanup (Lane D): CMake and CI build Win32 and x64 (Release + Debug) as mandatory gates; all 13 first-party x64 PE32+ binaries build with **0** `C4311`/`C4312`/`C4302` warnings via `ULONG_PTR`/`DWORD_PTR`/`UINT_PTR` handles, lock-protected pointer-cookie tables, `VT_UNKNOWN` property storage, `DWORD_PTR` D3DRM `AppData`, and `d3drm_guids` (wire & ODB formats unchanged; Win32 stays green with 184 fewer warnings) | 70 files (`CMakeLists.txt`, `compat/`, `fastcomm/`, `module/mm/`, `property/`, `serverv2/`, `tools/`, `uitools/`, `vwclient/`, `vwcommon/`, `vwgcache/`, `vwocx/`, `vwrender/`, `vwserver/`, `vwmm/`, `vwstudio/`, `vwsystem/`), branch `feat/x64-port`, CI `49765686842` | yes |
| Clean-room SDL3-backed `d3drm.dll` façade & blank-view analysis (Lane E): proved root cause of blank white 3D view (`d2d.dll` missing/unregistered on clean v0.8.0 install plus 5 `vwrend3d`/`vwrendrt`/DPI bugs) and implemented a standalone ABI-faithful `d3drm.dll` (`d3drm_sdl3/`, 23 exact PE exports, 46 COM interfaces, unified text+binary `.x` parser passing 688/688 `content/` files, classic + SDL3 GPU modern modes). Default on x64 (`-DVWORLDS_D3DRM_BACKEND=sdl3`); opt-in on Win32 beside Microsoft's default legacy `d3drm.dll` | `d3drm_sdl3/`, `docs/d3drm-blank-view-analysis.md`, `docs/d3drm-sdl3-design.md`, `CMakeLists.txt`, `.github/workflows/ci.yml`, CI `49770353562` | yes |
| UI host & VBScript modernization assessment (Lane F, report before porting): full audit of WebBrowser/ActiveX hosting (`155` `<OBJECT>` tags across `32` CLSIDs, `#%0X_%0X` URL-hash bridge, hidden CLSID collision between `vwsystem` and `uictrl`) and complete VBScript inventory (`63,677` lines UI vs `5,720` lines clean in-world `IActiveScript`) with phased WebView2 + QuickJS-ng roadmap | `docs/ui-host-vbscript-plan.md`, CI `49763325827` | fork only |
| Blank white 3D view fixes & `d2d.dll` (Win32 + x64): built and exported `d2d.dll` (`D2D.Direct2DRM.1`, `mmimage` static lib, `/D D2DLIB` MIDL) on Win32 & x64 with `0` `C4311`/`C4312`/`C4302` warnings; made `CreateGraphicsTools` (`vwcommon/graphtls.h`) gracefully degrade when `d2d.dll` is unregistered; fixed all 5 `vwrend3d`/`vwrendrt` blank-view, resize, and High-DPI bugs; updated `install.bat`/`uninstall.bat` for PE-auto-detected x86/x64 `regsvr32` and `d2d.dll` registration | `CMakeLists.txt`, `d2d/`, `vwcommon/graphtls.h`, `vwrender/vwrend3d.cpp`, `vwrender/vwrendrt.cpp`, `scripts/dist/install.bat`, `scripts/dist/uninstall.bat`, `scripts/register_all.bat`, `scripts/launch_world.bat`, branch `feat/blank-view-and-d2d`, CI `49782003293` | yes |
| Lane F implementation — Edge WebView2 host (`webclient-wv2.exe`) + QuickJS-ng + VBScript→JS transpiler + Python WSH replacements: removed stale `webclient/html/` duplicate, resolved `{D4898803-...}` CLSID collision (`VWSYSTEM.VWClientOCX.1` -> `D4898804`), fixed `vwcommon/scripts.cpp:643` NULL deref + Windows 11 VBScript FoD diagnostic, added `scripts/py/` replacements (7/7 tests), built `vwscript_js/` (`quickjs-ng` v0.18.0 MIT + recursive-descent VBScript→JS transpiler + `IDispatch` proxy + watchdog passing **35/35** real in-world `.vbs`/`.scr` files and **47/47** tests), wired QuickJS-ng fallback & `:JavaScript` inline modules into `CScriptSite`/`vwobject`, and added `webclient-wv2.exe` (Microsoft Edge WebView2 `1.0.2903.40`, BSD-3-Clause) + modern HTML5/ES6 clients under `content/Client-WV2/{shared,mud,basic,authoring}/` (classic `webclient.exe` and `content/Client/` 100% untouched) | `vwscript_js/`, `webclient-wv2/`, `content/Client-WV2/`, `scripts/py/`, `tools/wv2_tests/`, `vwcommon/scripts.{h,cpp}`, `vwobject/{worldobj,scrptobj,methdobj}.*`, `vwsystem/vwsystem.{idl,h,_i.c}`, `vwsystem/vwcliocx.rgs`, `renderhost/renderhost.cpp`, `CMakeLists.txt`, `.github/workflows/ci.yml`, branch `feat/lane-f-webview2-quickjs`, CI `49783904586` | yes |
| Hostile-input network, marshalling, persistence, `.wdb`, and `.x` security hardening & fuzzing: fixed exploitable heap overflows/over-reads and multi-GB OOM DoS defects across `vwobject/` (varint shift overflow, `INT_MIN` UB, uncapped BSTR/BLOB/DISPPARAMS, short-read wire leak), `fastcomm/` (`IsInStr` 3-byte heap over-read, `free()`/`delete` allocator mismatches, 4 GB `CMessageFramer` OOM DoS), `vwcomm/` (server/client off-by-one heap buffer overflows, `CommHandleReply` OOB read, overlapping `memcpy`), `vwodb/` (uncapped `.vwc` record OOM + exception/leak cleanup), `vwgcache/readwdb.cpp` (face-expander heap overflow, `static iDepth` stack overflow, unchecked reads), and `d3drm_sdl3/` (binary `.x` integer overflows, recursion cap, NaN/Inf `float-cast-overflow`). Zero wire-format changes for valid traffic; verified across **700,000** Clang 21 libFuzzer + ASan/LSan/UBSan runs (`0` findings), **142/142** CI ASan/UBSan + MSVC regression assertions, and **23/23** hostile `wdbtest.exe` checks | `vwcommon/vw_wire_guard.h`, `vwobject/`, `fastcomm/`, `vwcomm/`, `vwodb/`, `vwgcache/readwdb.{h,cpp}`, `d3drm_sdl3/src/{xloader,d3drm_math,d3drm_mesh}.cpp`, `tools/fuzz/`, `docs/security-hardening.md`, `.github/workflows/ci.yml`, branch `feat/network-fuzz-hardening`, CI `49785691507` | yes |
| Multi-arch portable zip staging, PE verification, WebView2 launcher & Windows NSIS installer: `stage_release.py` stages and PE-verifies `win32-classic`, `win32-sdl3`, and `x64-sdl3` portable zips (checking all 9 COM DLLs + `d3drm.dll` + 5 EXEs + `content/Client` & `content/Client-WV2` + `scripts/py`); upgraded `launch.bat`/`launch_webclient.bat` for PE-auto-detected x86/x64 `cscript` + Python fallback; added `launch_webclient_wv2.bat`, `vworlds.nsi` NSIS installer, CI portable packaging verification, and 3-variant `build-release.yml` | `scripts/dist/{stage_release.py,test_stage_release.py,vworlds.nsi,launch.bat,launch_webclient.bat,launch_webclient_wv2.bat}`, `.github/workflows/{ci.yml,build-release.yml}`, branch `feat/portable-release-packaging`, CI `49787308425` | yes |
| Live Windows 11 Build 26300 runtime-verified fixes: (1) widened `SECHANDLE` in `vwcommon/authntic.idl` from 32-bit `unsigned long` to `ULONG_PTR` + `static_assert(sizeof(SECHANDLE) == sizeof(SecHandle))`, fixing x64 `0x80090301` (`SEC_E_INVALID_HANDLE`) network login; (2) aligned `webclient-wv2` docked 3D viewport at 300% DPI and formatted object `OnUIEvent` payloads + unpacked `OnTell` `IPropertyList` speech; (3) removed visual/light sharing from `d3drm_sdl3` `FrameImpl::BaseClone` (eliminating doubled visuals/lights and the `OLEAUT32.dll!SysFreeString` exit crash in `vwgcacho.cpp:DeleteFrame`), guarded `DeleteFrame`/`put_Frame3D` teardown, and bound dynamic `_vbs_this`/`_vbs_super` + JS `this` to `World.This`/`World.Super` in QuickJS-ng (`51/51` `vwscript_js_tests`); (4) added missing `_DVwcliocx` / `_DVwcliocxEvents` / `coclass Vwcliocx` (`D4898801..03`) to `vwocx/uictrl/uictrl.odl` so Internet Explorer binds `objClient_OnUIEvent`, fixing blank `ChatHist.htm` in both Classic IE Basic and Classic IE MUD; (5) fixed `scripts/agent_smoke.vbs` `World.Connect` / `World.User` / `For Each` room enumeration | `vwcommon/authntic.{idl,h}`, `tools/authntic/aobj.h`, `d3drm_sdl3/src/d3drm_core.cpp`, `d3drm_sdl3/tests/d3drm_sdl3_tests.cpp`, `vwgcache/vwgcacho.cpp`, `property/vwframe/vwframeo.cpp`, `vwscript_js/src/qjs_runtime.cpp`, `vwscript_js/tests/vwscript_js_tests.cpp`, `vwocx/uictrl/uictrl.odl`, `webclient-wv2/{main,vworlds_bridge}.cpp`, `content/Client-WV2/{shared/bridge,basic/app,mud/app}.js`, `scripts/agent_smoke.vbs`, commits `8afcbd1`, `1a15c52`, `d5ca078`, `f2b1461`, CI `49797486539`, `49799966735`, `49803777730`, `49806882607` | yes |
| This file and the fork note in the README | `FORK.md`, `README.md` | fork only |

Upstream-ready changes are kept in their own commits, so they can be picked without this file. The bug fixes and the safe CRT are offered upstream as [cmoski/vworlds-revival-pub#1](https://github.com/cmoski/vworlds-revival-pub/pull/1), from the branch `upstream/safe-crt`: upstream's master plus those three commits, without this fork's CI or notes. The self-view fix and the `--client` paths are offered as [cmoski/vworlds-revival-pub#2](https://github.com/cmoski/vworlds-revival-pub/pull/2), from the branch `upstream/selfview-logon`.

## Baseline (CI run 1, upstream commit `ca2f4f0` plus the changes above)

Both Win32 configurations build. Release has 2,334 compiler warnings and Debug 2,347. Most of them are MIDL warnings from the interface definitions: 1,206 MIDL2401, 353 MIDL2366 and 282 MIDL2400. The rest include 264 C4996 (deprecated functions), 107 C5033 (`register` storage class), 64 C4244 (narrowing conversions), 32 LNK4222, 8 C4101, 4 C4477 (`printf`-style format strings that do not match their arguments) and 2 C4018.

After the bug fixes and the safe CRT (CI on `e9fe65d`), Release has 2,304 warnings and Debug 2,316. C4477, C4018 and C4067 are gone. None of the 241 C4996 left in Release is a C runtime call: they are 236 `ATL::CComModule::UpdateRegistryClass`, 2 `GetVersionExA`, 2 `CWinApp::Enable3dControls` and 1 `GetVersion`.

After the `swarm/vworlds-fixes` branch (CI run 49735676181, both configurations green), Release has 2,137 warnings and Debug 2,149. C5033 is 0 (was 107). C4244 is 2 in Release and 5 in Debug (was 64/67): exactly the sites listed as deliberately left under Planned work item 1.

After Lanes D & E merged (`feat/x64-port` + `feat/d3drm-sdl3`, CI run `49770353562`, all 7 jobs green), Win32 Release has **1,953** warnings and Win32 Debug **1,965** (-184 from removing redundant `_WIN32_WINNT` C4005 overrides), while x64 Release (linking the real 64-bit SDL3 `d3drm.dll`) has **2,080** warnings and x64 Debug **2,083**, with **C4311 = 0, C4312 = 0, C4302 = 0** across all four configurations.

After Phase 2 merged (`feat/blank-view-and-d2d` adding `d2d.dll` + `mmimage`, `feat/lane-f-webview2-quickjs` adding `vwscript_js` + `webclient-wv2.exe`, `feat/network-fuzz-hardening`, and `feat/portable-release-packaging`; CI runs `49785691507` & `49787308425`, all **9/9** jobs green), Win32 Release has **1,982** warnings, Win32 Debug **1,993**, x64 Release **2,116**, and x64 Debug **2,116** (the small delta is entirely pre-existing MSVC/MIDL warnings inside newly compiled legacy `d2d`/`mmimage` sources; `vwscript_js`, `webclient-wv2`, and `d3drm_sdl3` compile with 0 warnings), while **C4311 = 0, C4312 = 0, C4302 = 0** holds across all four configurations.

## Windows runtime check (December 2026)

Vespera ran the safe-CRT build (`e9fe65d`) on Windows 11 build 26300, next to a build of unchanged master from the same CI, both in the v0.8.0 release layout. World creation gave the same object counts in all six sample worlds. Nothing crashed in the checks that reach the changed code: property formatting in the Object Explorer, saving and reloading a world, `.anim` parsing (including a joint name longer than the parser's buffer), two users chatting and disconnecting, the server manager's file dialogs, export and user limit, the script engine, the chat history's autosave, and dropping a file on the 3D view.

Every failure seen in the safe-CRT build happened the same way in the unchanged build. These issues are older than this fork's changes:

- The 3D view is blank white in `renderhost` and in the web client, with hardware acceleration on or off (Windows 11 build 26300, 300% display scaling, NVIDIA GPU).
- The Basic web client crashed when you logged on: an access violation in `uictrl.dll`, which called `QueryInterface` through a NULL interface pointer. Fixed in `e52b63a` (see the table).
- `vwprops.dll` fails to self-register (`regsvr32` exit code 5), although its classes end up registered.
- Spuck: `InitializeActor` fails, and `SetJointRotation` reports "Error in server-side synchronous method".
- The MUD client connects, but its chat box stays disabled. This one has not been tried in the unchanged build yet.
- The README's `--client Exemplar` and `--client MUD` did not work, because `webclient.exe` takes a page path under `content\`. Fixed in `998becd`.

A second run, on `998becd`, confirmed the fix: the Basic client logs on, the full and MUD clients open with the corrected commands, and the main client connects, with no crash anywhere. Getting past the log-on crash also showed one more issue, which the unchanged build cannot reach:

- The Basic client's chat history pane stays blank after you chat.

None of the HTML clients embed the chat history control (`VWCLIENTUI.HistoryCtrl.1`); they draw their own history in HTML. The control's autosave works when it is hosted directly.

### Live Windows 11 retest (Phase 3, 16 December 2026 — Vespera, commits `8afcbd1`..`f2b1461`)

All six checks in `docs/runtime-retest-2026-12.md` plus native 64-bit (`x64-sdl3`), `webclient-wv2.exe`, and QuickJS-ng COM execution were verified live on Windows 11 Build `26300.10253` (NVIDIA GPU, 300% DPI scaling, Edge WebView2 `159.0.4402.55`):

1. **`vwprops.dll` & dual-arch COM registration — PASS**: 9/9 Win32 Classic (`SysWOW64\regsvr32`) and 9/9 x64 SDL3 (`System32\regsvr32`) DLLs registered `exit=0`, including `vwprops.dll` (was `5`) and `d2d.dll`.
2. **Spuck actor methods — PASS**: In live `renderhost.exe --world Spuck --cmdwin`, `s.GeometryName` -> `spuck.x`, `s.InitializeActor` -> `OK`, `s.SetJointRotation "RightArm", 1.5` -> `OK`, and `PlayAnimation` on a joints-less actor fails with `Error (line 1)`.
3. **Classic IE MUD (`webclient.exe --client Client\Text\MUD\Client.htm`) — PASS**: Adding missing `_DVwcliocx` / `_DVwcliocxEvents` / `coclass Vwcliocx` to `vwocx/uictrl/uictrl.odl` (`f2b1461`) restored IE event binding; `txtChat` enables (`disabled=False`) and `ChatHist.htm` shows `Welcome to Gallery. Type HELP ...`, `Vespera says, "Hello from live MUD Check 3!"`, and `Vespera waves cheerfully`.
4. **Classic IE Basic (`webclient.exe --client Client\Basic\Client.htm`) — PASS**: **Blank white 3D view is cured** — live `Home : Main` renders full textured brick house, porch columns, windows, and grass; `Welcome to Home!` dialog triggers on `OnFinishSceneComposite`; `ChatHist.htm` displays avatar thumbnail + `Vespera says, "Hello from live Basic Check 4!"`.
5. **`.wdb` native reader (`wdbtest.exe`) — PASS**: All three variants (`win32-classic`, `win32-sdl3`, `x64-sdl3`) pass `files=30 pass=30 fail=0 mode=native+oracle` plus `23/23` hostile `.wdb` checks natively on Windows.
6. **Agent hooks & two-client live speech/movement — PASS**: `agent_smoke.vbs probe` (`BOUNDARY OK`), `agent_smoke.vbs net localhost Gallery VesperaSmoke` (`PASS agent smoke (net)`), `vworlds_agent --selftest` + 9/9 unit tests + `scripts/py/tests` 7/7 pass on Windows Python 3.13; two-client live test proved `IVWClientSite::OnUIEvent("OnTell")` delivers cross-client speech (`AliceSpeaker` in 64-bit `cscript.exe` moved and spoke, and `VesperaListener` in 64-bit `webclient-wv2.exe --client mud` displayed `AliceSpeaker says, "Hello Vespera from AliceSpeaker!"`).
7. **Native 64-bit (`x64-sdl3`), 32-bit SDL3 (`win32-sdl3`), `webclient-wv2.exe`, & QuickJS-ng — PASS**: 64-bit `renderhost.exe` rendered `Home` in both `classic` (perspective-matched to Microsoft's 1998 Win32 `d3drm.dll`) and `modern` (SDL3 GPU Direct3D 12, `23,893` colors); 32-bit `win32-sdl3\bin\renderhost.exe` (9/9 COM DLLs registered `exit=0`, connected live over TCP to 64-bit `x64-sdl3\bin\serverV2.exe` running QuickJS-ng — proving cross-arch 32-bit client ↔ 64-bit server wire interop) rendered `Home` in both `classic` (`242` colors) and `modern` (SDL3 GPU Direct3D 12, `12,429` colors), both closing cleanly via `CloseMainWindow` (`exitCode=0`, 0 crashes), after which 32-bit COM was restored to `win32-classic`; 64-bit `webclient-wv2.exe` ran `basic` (aligned 3D Direct3D 12 viewport at 300% DPI), `mud`, and `authoring` all with graceful `exitCode=0` and **0 Application Error events**; under `VWORLDS_SCRIPT_ENGINE=quickjs`, 64-bit `vwsystem.dll` executed both native JS (`QjsAdd(19, 23)` -> `JS_OK:42:QJSRoom`) and transpiled VBScript (`VbsCalc(4, 2)` -> `VBS_CALC:42:QJSRoom`, `VbsSetDesc` mutating `room.Description`) live via COM.

## Planned work

Each item is measured before it starts, and each is built by CI.

1. **Likely bugs first:** the format-string mismatches and the C4244 narrowing sites in networking and persistence are fixed (see the table). Sites deliberately left, as not proven risks: the elapsed-time `__time64_t`→`int` in `puppetob.cpp` (wraps after ~24.8 days), a `GetLength()+1` buffer size in `whelpct.cpp` (needs a >4 GB local file), and the `_DEBUG`-only trace positions in `vwodbobj.cpp`.
2. **Safe CRT** (the "Phase 7" note in `CMakeLists.txt`): done. The C4996 that remain are not C runtime calls (see above).
3. **Issues from the runtime check:** **all done and live-verified on Windows 11 Build 26300 (6/6 checks in `docs/runtime-retest-2026-12.md` PASS)** — `vwprops.dll` registration, Spuck actor methods, Classic IE MUD chat box & history, Classic IE Basic 3D view & chat history (including the `uictrl.odl` TypeLib event fix `f2b1461`), `.wdb` native reader (`30/30` + `23/23` hostile across all 3 builds), and two-client agent speech/movement.
4. **Warnings:** the `register` keywords (C5033) are done. The MIDL warnings remain.
5. **V-Chat worlds:** `vwgcache/readwdb.cpp` reads V-Chat's `.wdb` world files. `tools/wdb_harness.py` + `wdbtest.exe` verify all 30 Museum files (`pass=30 fail=0 mode=native+oracle`) plus `23/23` hostile `.wdb` checks natively across `win32-classic`, `win32-sdl3`, and `x64-sdl3`.
6. **Renderer:** **Done and live-verified on Windows 11 across all three variants (`win32-classic` Microsoft `d3drm.dll`, `win32-sdl3` Classic+Modern D3D12, and `x64-sdl3` Classic+Modern D3D12):** blank white 3D view fixed (`d2d.dll` built & deployed on Win32 & x64, `graphtls.h` resilient, all 5 `vwrend3d`/`vwrendrt`/DPI bugs fixed); clean-room SDL3 `d3drm.dll` façade (`d3drm_sdl3/`, 23 exports, 46 COM interfaces, 688/688 `.x` files, `Frame::Clone` fix `d5ca078`) renders `Home` perspective-identical to Microsoft's 1998 `d3drm.dll` in `classic` mode and smooth Direct3D 12 bilinear-filtered in `modern` mode on both Win32 and x64 with zero crashes.
7. **64-bit, UI host / VBScript, security hardening & packaging:** **Done and live-verified on Windows 11 (`f2b1461`):** all 14 first-party x64 binaries plus 64-bit SDL3 `d3drm.dll` build cleanly (`C4311=0, C4312=0, C4302=0`); x64 SSPI `SECHANDLE` widened (`8afcbd1`); QuickJS-ng (`v0.18.0` MIT) + VBScript→JS transpiler passes **35/35** in-world `.vbs`/`.scr` files (`51/51` tests) and runs both native JS and transpiled VBScript live via COM with dynamic `World.This`/`World.Super` (`d5ca078`); `webclient-wv2.exe` runs `basic`, `mud`, and `authoring` live on Edge WebView2 with clean `exitCode=0` and zero crashes; hostile-input hardening verified across `700,000` libFuzzer runs (`0` findings) and `142/142` CI assertions; CI stages portable zips (`win32-classic`, `win32-sdl3`, `x64-sdl3`) + `VWorlds-Setup-x64-sdl3.exe`.
8. **CI housekeeping:** done; the workflows run current action majors (Node.js 24). The release workflow's tag-gated publish step is only proven on the next version tag.
9. **Agent hooks, world/avatar authoring & interactive observatory experience:** **upgraded & verified live (`feat/agentic-world-avatar-tools`, `feat/observatory-scripted-experience`):** expanded `tools/agent/vworlds_agent/` to **24 MCP tools** over stdio or Streamable HTTP (`--http`), added zero-dependency Windows 64-bit & 32-bit `ctypes` `IDispatch` automation (`com_dispatch.py`, removing the 32-bit-only and `pywin32` hard requirements), top-down PNG room maps (`mapview.py`), DX6 text `.x` + 24-bit BMP procedural mesh/texture generation (`xmesh.py`), native 27-frame `.spr`/`.gif` + `24×24` thumbnail sprite avatar generation (`spritegen.py`), declarative multi-room world authoring (`worldbuilder.py`), `scripts/py/build_starlight_observatory.py` (live-built `StarlightObservatory.vwc` + `vespera.spr` on 64-bit Windows 11 with live 3D rendering and cross-client speech), QuickJS-ng in-world observatory script module (`scripts/starlight_observatory.js` — `InspectAstrolabe`, `ToggleStarlightBeacon`, `ConstellationFortune`, `GuidedTourStep`), and autonomous multi-agent MCP host (`scripts/py/starlight_host_agent.py`) leading two-room tours across `StarlightRotunda`, `NorthPortal`, `StarlightTerrace`, and `SouthPortal`. Dogfooding `vespera.spr` live in `x64-sdl3` also uncovered and fixed DirectDraw `DDCKEY_SRCBLT` and decal color-key sprite transparency in `d3drm_sdl3` (pre-`Lock()` `GetColorKey`/`GetPalette`, `XRGB` unused-alpha masking, and bilinear/GPU decal keying, with Classic + Modern + Win32 mock-surface regression tests). `vworlds_agent --selftest`, `tools/agent/tests` (13/13), `scripts/py/tests` (9/9), `vwscript_js_tests` (65/65), and `d3drm_sdl3_tests` (188/188) all pass.

## Credits

This fork is maintained by Andrei Kiralv with AI collaborators, credited by name:

- Red (Claude, by Anthropic): CI, provenance tooling, the bug fixes, the safe-CRT work and documentation
- Lilivane (via OpenAI): found the ComputerPress 08/2000 disc with Microsoft's original 1.5 binaries, used as the reference build
- Vespera (Antigravity, Google DeepMind): the Windows runtime checks, the 64-bit (x64) port and pointer-truncation cleanup (Lane D), the blank-view root-cause analysis, `d2d.dll` Win32/x64 build and `vwrend3d`/`vwrendrt` fixes, the clean-room SDL3-backed `d3drm.dll` façade (Lane E), the WebView2 UI host (`webclient-wv2.exe` + `content/Client-WV2/`), QuickJS-ng + VBScript→JS transpiler (`vwscript_js/`) and Python WSH script replacements (Lane F), the network/marshalling/ODB/WDB/`.x` security hardening and Clang libFuzzer/ASan/UBSan suite (`tools/fuzz/`, `docs/security-hardening.md`), and multi-arch portable zip & Windows NSIS installer CI packaging
- Muse Code (by Meta): the runtime-issue fixes, the warning cleanups, the CI update, the `.wdb` reader's headless test and fixes, the agent hooks prototype and the renderer assessment

These credits are attribution only and do not change the license. VWorlds Revival is cmoski's work; Virtual Worlds was created by the Virtual Worlds Group at Microsoft Research.
