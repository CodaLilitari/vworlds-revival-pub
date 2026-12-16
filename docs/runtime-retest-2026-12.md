# Runtime retest for `swarm/vworlds-fixes` (December 2026)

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
