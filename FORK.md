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
| This file and the fork note in the README | `FORK.md`, `README.md` | fork only |

Upstream-ready changes are kept in their own commits, so they can be picked without this file. The bug fixes and the safe CRT are offered upstream as [cmoski/vworlds-revival-pub#1](https://github.com/cmoski/vworlds-revival-pub/pull/1), from the branch `upstream/safe-crt`: upstream's master plus those three commits, without this fork's CI or notes. The self-view fix and the `--client` paths are offered as [cmoski/vworlds-revival-pub#2](https://github.com/cmoski/vworlds-revival-pub/pull/2), from the branch `upstream/selfview-logon`.

## Baseline (CI run 1, upstream commit `ca2f4f0` plus the changes above)

Both Win32 configurations build. Release has 2,334 compiler warnings and Debug 2,347. Most of them are MIDL warnings from the interface definitions: 1,206 MIDL2401, 353 MIDL2366 and 282 MIDL2400. The rest include 264 C4996 (deprecated functions), 107 C5033 (`register` storage class), 64 C4244 (narrowing conversions), 32 LNK4222, 8 C4101, 4 C4477 (`printf`-style format strings that do not match their arguments) and 2 C4018.

After the bug fixes and the safe CRT (CI on `e9fe65d`), Release has 2,304 warnings and Debug 2,316. C4477, C4018 and C4067 are gone. None of the 241 C4996 left in Release is a C runtime call: they are 236 `ATL::CComModule::UpdateRegistryClass`, 2 `GetVersionExA`, 2 `CWinApp::Enable3dControls` and 1 `GetVersion`.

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

1. **Likely bugs first:** the format-string mismatches are fixed (see the table). The narrowing conversions (C4244) in networking and persistence code are still to do.
2. **Safe CRT** (the "Phase 7" note in `CMakeLists.txt`): done. The C4996 that remain are not C runtime calls (see above).
3. **Issues from the runtime check:** the Basic web client crash and the README's `--client` examples are fixed. Still to do: `vwprops.dll` registration, Spuck's actor methods, the MUD client's chat box and the Basic client's blank chat history. The blank 3D view belongs with the renderer (item 6).
4. **Warnings:** the 107 `register` keywords (C5033), then the MIDL warnings.
5. **V-Chat worlds:** `vwgcache/readwdb.cpp` reads V-Chat's `.wdb` world files. All 30 of V-Chat's original worlds carry its `WDBV` stamp and version 4. They need testing in this build, with fixes where they fail.
6. **Renderer:** Direct3D Retained Mode appears in about 85 source files (`IDirect3DRMFrame` 153 times). The release currently ships Microsoft's own `d3drm.dll`. A replacement `d3drm.dll` would remove it and open the way to modern rendering. isle-portable's D3DRM reimplementation (LGPL-3.0, from the LEGO Island project) is the first candidate. As a separate DLL it can sit beside this license. First, check that it covers what V-Worlds uses: progressive meshes and animation sets.
7. **64-bit:** the code stores pointers in `long`. This comes after the items above.
8. **CI housekeeping:** move the workflows off actions that run on Node.js 20, which GitHub has deprecated.

## Credits

This fork is maintained by Andrei Kiralv with AI collaborators, credited by name:

- Red (Claude, by Anthropic): CI, provenance tooling, the bug fixes, the safe-CRT work and documentation
- Lilivane (via OpenAI): found the ComputerPress 08/2000 disc with Microsoft's original 1.5 binaries, used as the reference build
- Vespera (Gemini, by Google, via Antigravity): the Windows runtime checks

These credits are attribution only and do not change the license. VWorlds Revival is cmoski's work; Virtual Worlds was created by the Virtual Worlds Group at Microsoft Research.
