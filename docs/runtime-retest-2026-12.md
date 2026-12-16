# Runtime retest for `swarm/vworlds-fixes` (December 2026)

> **Status (16 December 2026 — 6/6 PASS on Windows 11 Build 26300):** All six checks below were subsequently executed live on Windows 11 Build 26300 across `win32-classic`, `win32-sdl3`, and `x64-sdl3` (commits through `f2b1461` / `ab1160e`; see [`FORK.md`](../FORK.md) under *Live Windows 11 retest (Phase 3)*):
> 1. **`vwprops.dll` registration:** PASS (`regsvr32` exit `0` across all 9/9 Win32 and 9/9 x64 COM DLLs).
> 2. **Spuck actor methods:** PASS (`s.InitializeActor` creates 6 joints, `s.SetJointRotation` rotates `RightArm`, joints-less `PlayAnimation` fails as designed; blank 3D view root cause fixed via `d2d.dll` + `vwrend3d`/`vwrendrt`).
> 3. **MUD client chat box (`webclient.exe`):** PASS — after adding `_DVwcliocx` / `_DVwcliocxEvents` / `coclass Vwcliocx` to `vwocx/uictrl/uictrl.odl` (`f2b1461`), IE binds `objClient_OnUIEvent`, `txtChat` enables, and `MUDReport` prints live `SAY` lines.
> 4. **Basic client chat history (`webclient.exe`):** PASS — with `uictrl.odl` fixed (`f2b1461`), `ChatHist.htm` displays `Welcome to Home!` and live chat lines alongside textured 3D rendering.
> 5. **`.wdb` native reader:** PASS (Museum corpus + 23/23 hostile `wdbtest.exe` cases + live textured rendering).
> 6. **Agent hooks & live two-client `OnTell`:** PASS — `scripts/agent_smoke.vbs` (`probe` & `net`), live two-client `IVWClientSite::OnUIEvent("OnTell")` speech delivery proved POSITIVE, plus `tools/agent/` (`--selftest` + 9/9 tests) and `scripts/py/tests` (7/7).
>
> The original retest procedure and falsifiers written before the live run are preserved below for repeatability.

---

These checks need an installed build (`install.bat` as Administrator,
COM registration, GUI). They were **not** run by the agent that made
the fixes: no elevation was available headlessly, and no live/GUI pass
is claimed anywhere for this branch. Each check names the result that
would falsify the fix, in the style of the earlier test-build RESULTS
files. Build the branch first (CI "Build (Win32 Release)" artifact, or
locally with VS2022 + MFC/ATL), lay it out like the v0.8.0 release,
then run `install.bat` as Administrator.

## 1. `vwprops.dll` registration (was: `regsvr32` exit code 5)

1. From an elevated prompt: `C:\Windows\SysWOW64\regsvr32.exe /s vwprops.dll`,
   then `echo %ERRORLEVEL%`.
2. Expected: `0` (was `5`). Then check the class points at this DLL:
   `reg query HKCR\CLSID\{...Vector CLSID...}\InprocServer32` should
   name the `vwprops.dll` just registered.
3. Falsifier: any non-zero exit, or Process Monitor showing a TypeLib
   write attempted against the `vwprops.dll` path.

## 2. Spuck actor methods (was: `InitializeActor` "Error (line 1)")

In the renderhost Command Window on the Spuck world:

1. `print s.GeometryName`, `print s.IsValidProperty("Geometry")`,
   `print s.IsValidProperty("ClientGeometry")`, and `s.GetFrame()`.
2. Run `s.InitializeActor`. With DbgView attached, expect
   `ActorInitialize: created 6 joints` (Root's six named children).
   If it still fails, the trace now says why (no geometry frame vs.
   zero joints vs. `VWSYSTEM.Joint.1` not registered).
3. `print s.Property("Joint_RightArm")` must be non-empty, then
   `s.SetJointRotation "RightArm", 1.5` must return without error and
   move the arm.
4. `s.PlayAnimation` on a joints-less actor must now fail (it used to
   report success while animating nothing).
5. Falsifier: `GetFrame()` returns a frame but `InitializeActor` still
   fails with no trace line — then inspect `get_Frame3D` in
   `module/mm/mmactor.cpp`. Note the test PC's blank 3D view may mean
   geometry never loads; a machine with working D3DRM rendering is the
   clean test.

## 3. MUD client chat box (was: `txtChat` stays disabled)

1. `webclient.exe --client Client\Text\MUD\Client.htm` (page path under
   `content\`), log on to Gallery.
2. Expected: the chat input enables, SAY/EMOTE work, and the MUDReport
   welcome line appears.
3. Falsifier: input still disabled while `top.sblnLoggedOn` is true.
   Cheap discriminator before/after: running
   `fraChat.EnableButtons True` from a script prompt should make SAY
   work even on the old build (downstream is healthy).

## 4. Basic client chat history (was: pane stays blank)

1. Log on with the Basic client, send a chat line.
2. Expected: the line (and the "Welcome to …" lines) appears in the
   history pane.
3. Falsifiers, in order: history still blank **and** welcome lines
   missing → registration still broken (check that
   `top.sarrWantsEventsList` contains the ChatHist iframe window);
   welcome present but chat missing → the failure is inside
   `HandleOnTell` (`IsInUserProfileList` / `GetObjectImage`), not in
   registration.

## 5. `.wdb` worlds through the native reader

Needs no install, but needs a built `wdbtest.exe` and a local `.wdb`
extraction (Microsoft data, never committed):

```
set VWORLDS_WDB_CORPUS=C:\path\to\extracted\worlds
python tools\wdb_harness.py --wdbtest build\Release\wdbtest.exe
```

Expected: `files=30 pass=30 fail=0 mode=native+oracle` for the Museum
set. Any `FAIL` line names the count that disagrees. Texture
correctness itself (the stub returns no texture) still needs the GUI
check: load a `.wdb` world in the client and confirm textured faces
render.

## 6. Agent hooks (`tools/agent/`, `scripts/agent_smoke.vbs`)

Full steps are in `docs/agent-hooks.md` ("Manual live steps"). In short:
probe mode must print `BOUNDARY OK`; `local` mode against a created
world must print `PASS agent smoke (local)`; then the two-client
check (bridge + renderhost on one local server) must show each side
the other's Say and movement. Falsifier: the bridge's
`vworlds_wait` never returns a `said` event for the human's chat —
client sinks then do not surface tells, and speech reception must
not be claimed until a client-side forwarding tool exists.
Headless evidence so far (fake world only): `--selftest` PASS and
9 unit tests OK from `tools/agent/`; probe mode reached a
previously registered test build's COM client, and `net` mode with
no server running failed at `Connect 0x8004050D`, as expected.
