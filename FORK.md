# CodaLilitari fork

This is a fork of [cmoski/vworlds-revival-pub](https://github.com/cmoski/vworlds-revival-pub). It adds modernization, fixes and quality-of-life work on top of cmoski's VWorlds Revival.

**Upstream merging is welcome.** cmoski is free to merge anything from this fork. Pull requests go upstream only for solid improvements, modernization or quality-of-life changes.

## License

Unchanged: the Microsoft Research Source License (`license.txt`). Every change in this fork is freely available under the same terms, as that license requires.

Built with Virtual Worlds technology developed by Microsoft Research and contributors (http://www.vworlds.org/).

## Changes in this fork

| Change | Files | Upstream-ready |
| --- | --- | --- |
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
| Agent hooks (prototype): an external MCP bridge (`vworlds_*` tools mirroring OpenVChat's `vchat_*` presence) drives `VWSYSTEM.Client.1` — connect, look, say/whisper, walk, portals, property read/write, event wait, leave — with an in-memory fake world + tests for dry runs, and a headless cscript smoke for registered builds. No engine changes; live two-client proof still open (see `docs/agent-hooks.md`) | `tools/agent/`, `scripts/agent_smoke.vbs`, `docs/agent-hooks.md` | yes |
| Renderer assessment recorded (no swap): isle-portable's D3DRM is **not** a drop-in `d3drm.dll` — no `.x` `Load`, progressive meshes and animation sets both missing, vtables incompatible; partial backend reuse only. Coverage table and recommended order in the verdict doc | `docs/d3drm-verdict.md` | fork only |
| 64-bit (x64) port & pointer-truncation cleanup (Lane D): CMake and CI build Win32 and x64 (Release + Debug) as mandatory gates; all 13 first-party x64 PE32+ binaries build with **0** `C4311`/`C4312`/`C4302` warnings via `ULONG_PTR`/`DWORD_PTR`/`UINT_PTR` handles, lock-protected pointer-cookie tables, `VT_UNKNOWN` property storage, `DWORD_PTR` D3DRM `AppData`, and `d3drm_guids` (wire & ODB formats unchanged; Win32 stays green with 184 fewer warnings) | 70 files (`CMakeLists.txt`, `compat/`, `fastcomm/`, `module/mm/`, `property/`, `serverv2/`, `tools/`, `uitools/`, `vwclient/`, `vwcommon/`, `vwgcache/`, `vwocx/`, `vwrender/`, `vwserver/`, `vwmm/`, `vwstudio/`, `vwsystem/`), branch `feat/x64-port`, CI `49765686842` | yes |
| Clean-room SDL3-backed `d3drm.dll` façade & blank-view analysis (Lane E): proved root cause of blank white 3D view (`d2d.dll` missing/unregistered on clean v0.8.0 install plus 5 `vwrend3d`/`vwrendrt`/DPI bugs) and implemented a standalone ABI-faithful `d3drm.dll` (`d3drm_sdl3/`, 23 exact PE exports, 46 COM interfaces, unified text+binary `.x` parser passing 688/688 `content/` files, classic + SDL3 GPU modern modes). Default on x64 (`-DVWORLDS_D3DRM_BACKEND=sdl3`); opt-in on Win32 beside Microsoft's default legacy `d3drm.dll` | `d3drm_sdl3/`, `docs/d3drm-blank-view-analysis.md`, `docs/d3drm-sdl3-design.md`, `CMakeLists.txt`, `.github/workflows/ci.yml`, CI `49770353562` | yes |
| UI host & VBScript modernization assessment (Lane F, report before porting): full audit of WebBrowser/ActiveX hosting (`155` `<OBJECT>` tags across `32` CLSIDs, `#%0X_%0X` URL-hash bridge, hidden CLSID collision between `vwsystem` and `uictrl`) and complete VBScript inventory (`63,677` lines UI vs `5,720` lines clean in-world `IActiveScript`) with phased WebView2 + QuickJS-ng roadmap | `docs/ui-host-vbscript-plan.md`, CI `49763325827` | fork only |
| This file and the fork note in the README | `FORK.md`, `README.md` | fork only |

Upstream-ready changes are kept in their own commits, so they can be picked without this file. The bug fixes and the safe CRT are offered upstream as [cmoski/vworlds-revival-pub#1](https://github.com/cmoski/vworlds-revival-pub/pull/1), from the branch `upstream/safe-crt`: upstream's master plus those three commits, without this fork's CI or notes. The self-view fix and the `--client` paths are offered as [cmoski/vworlds-revival-pub#2](https://github.com/cmoski/vworlds-revival-pub/pull/2), from the branch `upstream/selfview-logon`.

## Baseline (CI run 1, upstream commit `ca2f4f0` plus the changes above)

Both Win32 configurations build. Release has 2,334 compiler warnings and Debug 2,347. Most of them are MIDL warnings from the interface definitions: 1,206 MIDL2401, 353 MIDL2366 and 282 MIDL2400. The rest include 264 C4996 (deprecated functions), 107 C5033 (`register` storage class), 64 C4244 (narrowing conversions), 32 LNK4222, 8 C4101, 4 C4477 (`printf`-style format strings that do not match their arguments) and 2 C4018.

After the bug fixes and the safe CRT (CI on `e9fe65d`), Release has 2,304 warnings and Debug 2,316. C4477, C4018 and C4067 are gone. None of the 241 C4996 left in Release is a C runtime call: they are 236 `ATL::CComModule::UpdateRegistryClass`, 2 `GetVersionExA`, 2 `CWinApp::Enable3dControls` and 1 `GetVersion`.

After the `swarm/vworlds-fixes` branch (CI run 49735676181, both configurations green), Release has 2,137 warnings and Debug 2,149. C5033 is 0 (was 107). C4244 is 2 in Release and 5 in Debug (was 64/67): exactly the sites listed as deliberately left under Planned work item 1.

After Lanes D & E merged (`feat/x64-port` + `feat/d3drm-sdl3`, CI run `49770353562`, all 7 jobs green), Win32 Release has **1,953** warnings and Win32 Debug **1,965** (-184 from removing redundant `_WIN32_WINNT` C4005 overrides), while x64 Release (linking the real 64-bit SDL3 `d3drm.dll`) has **2,080** warnings and x64 Debug **2,083**, with **C4311 = 0, C4312 = 0, C4302 = 0** across all four configurations.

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

## Planned work

Each item is measured before it starts, and each is built by CI.

1. **Likely bugs first:** the format-string mismatches and the C4244 narrowing sites in networking and persistence are fixed (see the table). Sites deliberately left, as not proven risks: the elapsed-time `__time64_t`→`int` in `puppetob.cpp` (wraps after ~24.8 days), a `GetLength()+1` buffer size in `whelpct.cpp` (needs a >4 GB local file), and the `_DEBUG`-only trace positions in `vwodbobj.cpp`.
2. **Safe CRT** (the "Phase 7" note in `CMakeLists.txt`): done. The C4996 that remain are not C runtime calls (see above).
3. **Issues from the runtime check:** the Basic web client crash and the README's `--client` examples are fixed. `vwprops.dll` registration, Spuck's actor methods, the MUD client's chat box and the Basic client's blank chat history now have code fixes, made on the branch `swarm/vworlds-fixes` and merged into master; they are CI-built but **not yet runtime-verified** — the exact retest steps (installed build, Administrator) are in `docs/runtime-retest-2026-12.md`. The blank 3D view belongs with the renderer (item 6).
4. **Warnings:** the `register` keywords (C5033) are done. The MIDL warnings remain.
5. **V-Chat worlds:** `vwgcache/readwdb.cpp` reads V-Chat's `.wdb` world files. `tools/wdb_harness.py` + `wdbtest.exe` now test it headlessly against OpenVChat's parser over a local extraction (the files are Microsoft data and are never committed). Corpus note: the Museum installer holds 30 files but 29 distinct contents (`Compass` and `homespace1.1` are byte-identical); with the release archives the corpus is 57 file entries / 29 distinct contents. Observed: all 30 Museum files pass native+oracle; synthetic quality-5 and no-normals meshes load, a truncated file returns `FALSE`, and a zero-vertex mesh crashed the reader before its fix (see the table). Still open: real texture rendering through the geometry cache (the harness stubs textures).
6. **Renderer:** Direct3D Retained Mode appears in about 85 source files (`IDirect3DRMFrame` 153 times). Classic Win32 builds still ship Microsoft's `d3drm.dll` by default (`-DVWORLDS_D3DRM_BACKEND=legacy`). isle-portable's D3DRM was rejected as a drop-in (`docs/d3drm-verdict.md`). **Done (Lane E, CI `49770353562`):** root-caused the blank white 3D view (`docs/d3drm-blank-view-analysis.md` — missing/unregistered `d2d.dll` in clean v0.8.0 installs plus 5 `vwrend3d`/`vwrendrt`/DPI bugs) and built a clean-room, separate SDL3-backed `d3drm.dll` façade (`d3drm_sdl3/`, `docs/d3drm-sdl3-design.md`) with exact 23 PE exports, 46 Microsoft COM interfaces, unified text+binary `.x` loading (688/688 `content/` files verified), and Classic + Modern SDL3 GPU modes (`VWORLDS_RENDER_MODE=classic|modern`). Opt-in on Win32 (`-DVWORLDS_D3DRM_BACKEND=sdl3`) and default on x64; passes 157/157 unit/render/corpus tests, 33/33 Microsoft `d3drmwin.h` ABI tests, `d3drm_probe`, and headless `wdbtest.exe` on both Win32 and x64. Still open: side-by-side Win32 screenshot comparison on Andrei's Windows 11 PC once `d2d.dll` / `vwrend3d` fixes are applied.
7. **64-bit & UI host / VBScript:** **Lane D (x64) done (CI `49765686842` / `49770353562`)** — all 13 first-party x64 binaries plus 64-bit SDL3 `d3drm.dll` build cleanly in Release and Debug with `C4311=0, C4312=0, C4302=0`, and x64 `wdbtest.exe` + `d3drm_probe` pass in CI while classic Win32 stays green. **Lane F (UI host & VBScript) report ready** (`docs/ui-host-vbscript-plan.md`, CI `49763325827`), awaiting Andrei's go-ahead on WebView2 + QuickJS-ng migration decisions before porting. Still open: live Windows 11 runtime retest (`docs/runtime-retest-2026-12.md`).
8. **CI housekeeping:** done; the workflows run current action majors (Node.js 24). The release workflow's tag-gated publish step is only proven on the next version tag.
9. **Agent hooks:** prototype landed in `tools/agent/` (see the table and `docs/agent-hooks.md`): fake-world journey and 9 tests pass headlessly, and `scripts/agent_smoke.vbs` probe mode reaches a registered COM client. Still open: the live two-client check on an installed build of master (does another avatar's speech reach an outside driver?), and, only if that fails, a client-side tell-forwarding tool.

## Credits

This fork is maintained by Andrei Kiralv with AI collaborators, credited by name:

- Red (Claude, by Anthropic): CI, provenance tooling, the bug fixes, the safe-CRT work and documentation
- Lilivane (via OpenAI): found the ComputerPress 08/2000 disc with Microsoft's original 1.5 binaries, used as the reference build
- Vespera (Antigravity, Google DeepMind): the Windows runtime checks, the 64-bit (x64) port and pointer-truncation cleanup (Lane D), the blank-view root-cause analysis and clean-room SDL3-backed `d3drm.dll` façade (Lane E), and the WebView2 UI host & VBScript assessment (Lane F)
- Muse Code (by Meta): the runtime-issue fixes, the warning cleanups, the CI update, the `.wdb` reader's headless test and fixes, the agent hooks prototype and the renderer assessment

These credits are attribution only and do not change the license. VWorlds Revival is cmoski's work; Virtual Worlds was created by the Virtual Worlds Group at Microsoft Research.
