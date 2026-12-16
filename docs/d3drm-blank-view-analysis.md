# Blank White 3D View Root-Cause Analysis

> **Update (16 December 2026 — Fixed & Live-Verified):** All root causes identified below have been fixed and live-verified on Windows 11 Build 26300 (300% DPI): `d2d.dll` (`D2D.Direct2DRM.1`) is built, packaged, and registered on both Win32 and x64, `CreateGraphicsTools` degrades gracefully if unregistered, and all five `vwrend3d`/`vwrendrt`/High-DPI bugs are resolved (`FORK.md`). Both classic IE (`webclient.exe`) and 64-bit Edge WebView2 (`webclient-wv2.exe`) now render textured 3D worlds cleanly.

**Target:** `renderhost.exe` and `webclient.exe` showing a blank white 3D viewport (`0 / 24,192` non-white pixels) with hardware acceleration ON or OFF on Windows 11 build 26300 (300% display scaling, NVIDIA GPU), while `d3drm_probe` / `d3drm_cube` renders a spinning cube cleanly on the same machine.

---

## Executive Summary

There are **two distinct layers of failure** in the current V-Worlds tree, proven directly from source:

1. **Primary fatal blocker on any clean v0.8.0 install (explains 100% blank white with HW ON *and* HW OFF in both `renderhost` and `webclient`):**
   `d2d.dll` (`ProgID: D2D.Direct2DRM.1`) is **not built by `CMakeLists.txt`**, **not staged by `.github/workflows/build-release.yml`**, and **not registered by `scripts/dist/install.bat`**. Every time `CVWRenderViewCtrl::HandleOnConnect` runs, `CreateGraphicsTools` (`vwcommon/graphtls.h:126`) fails immediately when instantiating `D2D.Direct2DRM.1`. That aborts `HandleOnConnect` before `VWGeometryCache` is created, before `CVWRenderRoot::Init` runs, before `m_bRendererInitialized` is set `TRUE`, and before `m_hGraphicsEnabled` is signaled to wake `PaintThread`. Consequently `CVWRenderViewCtrl::OnDraw` becomes a permanent no-op, leaving the Win32 control's default `COLOR_WINDOW` (`#FFFFFF`) background untouched.

   *Why it worked on cmoski's machine (commit `b898f73`):* the commit message explicitly notes `- D2D.DLL (VWorlds 2D library) loaded from installation` — an already-installed original year-2000 V-Worlds setup had registered `D2D.DLL` in `HKCR`. On a clean Windows 11 machine with only v0.8.0 installed, `D2D.Direct2DRM.1` is absent.

   *Corroborating runtime symptoms from `FORK.md` and `docs/runtime-retest-2026-12.md`:*
   - `VWSelfView` (`vwocx/uictrl/vwsfvwct.cpp`) crashed on log-on because `m_pD2DRM` was `NULL` (`e52b63a`).
   - Spuck's `InitializeActor` failed because `VWGeometryCache` (`graphtls.h:156`) is created **after** `Direct2DRM` (`graphtls.h:126`) and was never reached, so geometry never loaded.

2. **Downstream DirectDraw / D3DRM / DPI bugs in `vwrender/vwrend3d.cpp`, `vwrender/vwrendrt.cpp`, and `vwcommon/graphtls.h` (hit even after `D2D.DLL` is present on Windows 11 32bpp / 300% DPI):**
   - **Dangling `LPGUID` pointer in `D3DEnumDeviceCallBack`** (`vwrender/vwrend3d.h:20,22`, `vwrender/vwrend3d.cpp:61,76,677-683`).
   - **`FindDevice` returning `NULL` aborts `CreateDevice` with `E_FAIL`** (`vwrender/vwrend3d.cpp:713-714`), directly contradicting its own comment at lines 675–676 and differing from `d3drm_probe/cube_main.cpp:128` which passes `nullptr` cleanly.
   - **Software mode requests `D3DCOLOR_MONO` (Ramp rasterizer)** (`vwrender/vwrend3d.cpp:708-709`), which fails or produces blank output on modern 32bpp WDDM surfaces instead of selecting `D3DCOLOR_RGB` or `NULL`.
   - **DirectDraw primary-surface `Blt` with `SetCooperativeLevel(NULL, DDSCL_NORMAL)` + `GetWindowRect` under DWM at 300% DPI scaling** (`vwcommon/graphtls.h:68,202`, `vwrender/vwrendrt.cpp:337-399,504,522,551,598`).
   - **Detached empty-scene camera** (`vwrender/vwrend3d.cpp:817,820`): passes `m_prlfScene` (still `NULL`) instead of `m_prlfEmptyScene` when creating `m_prlfEmptySceneCamera`.

---

## Side-by-Side Comparison: `d3drm_probe/cube_main.cpp` (Works) vs. V-Worlds (`vwrend3d.cpp` + `vwrendrt.cpp` + `vwrnvwct.cpp`)

| Stage | `d3drm_probe/cube_main.cpp` (Works on Win11 26300 / 300% DPI) | V-Worlds (`vwrnvwct.cpp` -> `graphtls.h` -> `vwrendrt.cpp` -> `vwrend3d.cpp`) | Impact |
| --- | --- | --- | --- |
| 2D dependency | None — uses D3DRM + DDraw directly | `CreateGraphicsTools` (`graphtls.h:126`) hard-fails if `D2D.Direct2DRM.1` is unregistered (`d2d.dll` not in `CMakeLists.txt` / `install.bat`) | **Fatal on clean install**: `HandleOnConnect` aborts at line 1226; `m_bRendererInitialized` stays `FALSE`; `PaintThread` blocks forever; `OnDraw` draws nothing (solid white) |
| DirectDraw cooperative level | `g_ddraw->SetCooperativeLevel(hwnd, DDSCL_NORMAL)` (`cube_main.cpp:119`) | `(*ppDD)->SetCooperativeLevel(NULL, DDSCL_NORMAL)` (`graphtls.h:68`) | Windowless coop level with later `DDSCAPS_PRIMARYSURFACE \| DDSCAPS_3DDEVICE` creation (`graphtls.h:202`) |
| Device creation path | `g_d3drm->CreateDeviceFromClipper(g_clipper, nullptr, 640, 480, &g_device)` (`cube_main.cpp:128`) | Calls `FindDevice(lpdd)`; if `NULL`, returns `E_FAIL` (`vwrend3d.cpp:713-714`). In web client (`Client.vbs:64`, `ForceBackBuffer=True`) or SW mode (`!bUseHWAcceleration`), allocates `DDSCAPS_3DDEVICE` offscreen backbuffer (`vwrendrt.cpp:254-257`) and calls `rm2->CreateDeviceFromSurface(...)` (`vwrend3d.cpp:723-726`) | Fails if `EnumDevices` doesn't match `D3DCOLOR_MONO` or `lpGuid` dangles; backbuffer path bypasses `IDirect3DRMWinDevice::HandlePaint` |
| Software color model | Default (`nullptr` GUID -> D3DRM RGB) | `m_DeviceInfo.cm = D3DCOLOR_MONO` (`vwrend3d.cpp:708-709`) when `m_d3dColorModel == 0` | Selects legacy Ramp driver, broken/unsupported on 32bpp WDDM surfaces |
| Presentation & DPI scaling | `g_device->Update()` + `WM_PAINT` -> `g_win_device->HandlePaint(hdc)` (`cube_main.cpp:210,229`) | Backbuffer path: `GetWindowRect(m_hWnd, &rectWnd)` -> `m_pddsFrontBuffer->Blt(&rectWnd, m_pddsBackBuffer, &rectBack, DDBLT_WAIT, NULL)` (`vwrendrt.cpp:337-393`). `HandlePaint` calls `m_prlWinDevice->HandlePaint(hDC)` then `Update()` (`vwrendrt.cpp:138-142`) | `renderhost.exe` & `webclient.exe` have no DPI manifest. At 300% DPI scaling, `GetWindowRect` returns 96-DPI virtualized coords while DDraw primary-surface `Blt` conflicts with DWM redirection and physical screen coords |
| Empty-scene camera | `CreateFrame(g_scene, &g_camera)` (`cube_main.cpp:137`) | `CreateFrame(m_prlfScene, &m_prlfEmptySceneCamera)` (`vwrend3d.cpp:817`) while `m_prlfScene` is still `NULL` (`m_prlfScene = m_prlfEmptyScene` isn't until line 838) | Empty-scene camera is detached from `m_prlfEmptyScene` |
| Render loop | `WM_TIMER` on UI thread (`cube_main.cpp:217-223`) | Dedicated `PaintThread` (`vwrnvwct.cpp:1793-1824`) blocked on `m_hGraphicsEnabled` until `OnSize` runs after `m_bRendererInitialized = TRUE` (`vwrnvwct.cpp:412,435`) | Never wakes if `HandleOnConnect` fails |

---

## Detailed Source-Code Evidence

### 1. Missing `d2d.dll` (`D2D.Direct2DRM.1`) aborts renderer init
- `CMakeLists.txt` builds only static libraries `jpeglib` (line 716) and `d2dutils` (line 732) from `d2d/`, never `d2d.dll`.
- `scripts/dist/install.bat` (line 53) and `scripts/register_all.bat` (line 11) register 8 DLLs: `vwsystem vwmm vwfound vwprops vwstudio vwrendvw objexplr uictrl`. Neither registers `d2d.dll`.
- `vwocx/vwrendvw/vwrnvwct.cpp:1226`:
  ```cpp
  if (FAILED(hr = CreateGraphicsTools((IWorld*)pWorld, &m_pDD, &m_pD2DRM, &m_pD3DRM, &m_pVWGeometryCache)))
      goto ERROR_ENCOUNTERED;
  ```
- `vwcommon/graphtls.h:126`:
  ```cpp
  if (FAILED(hr = ((IWorld*)pWorld)->CreateTool(CComBSTR("Direct2DRM"), CComBSTR("D2D.Direct2DRM.1"), (IUnknown**)ppD2DRM)))
      goto ERROR_ENCOUNTERED;
  ```
- `vwobject/worldobj.cpp:5475-5483`: `CLSIDFromProgID("D2D.Direct2DRM.1")` fails -> returns `VWOBJECT_E_UNKNOWNPROGID`.
- Consequently `m_pVWRenderRoot->Init(...)` (`vwrnvwct.cpp:1236`), `m_bRendererInitialized = TRUE` (`vwrnvwct.cpp:1296`), and `OnSize(...) -> SetEvent(m_hGraphicsEnabled)` (`vwrnvwct.cpp:1300,435`) never execute.
- `CVWRenderViewCtrl::OnDraw` (`vwrnvwct.cpp:355-361`) guards on `if (m_bRendererInitialized && ...)` -> does nothing -> blank white window.

### 2. `vwrender/vwrend3d.cpp` device selection & camera bugs
- **Dangling `LPGUID` (`vwrend3d.h:20,22`, `vwrend3d.cpp:61,76,677-683`)**:
  `D3DEnumDeviceCallBack` copies `pInfo->lpHWGuid = lpGuid;` and `pInfo->lpSWGuid = lpGuid;` rather than copying `*lpGuid` into a `GUID` struct by value. `lpD3D->Release()` runs on line 683 before `lpGUIDRet` is passed to `CreateDeviceFromSurface` / `CreateDeviceFromClipper`.
- **`FindDevice` `NULL` return treated as fatal (`vwrend3d.cpp:713-714`)**:
  Lines 675–676 state `// If we don't find the kind of device requested, we'll just get the default device (NULL).`, yet line 713 immediately returns `E_FAIL` if `FindDevice(lpdd)` returns `NULL`.
- **`D3DCOLOR_MONO` software default (`vwrend3d.cpp:708-709`)**:
  When `dwDeviceType != 2` and `m_d3dColorModel == 0`, it sets `m_DeviceInfo.cm = D3DCOLOR_MONO`, targeting the Ramp rasterizer instead of `D3DCOLOR_RGB`.
- **Null parent for `m_prlfEmptySceneCamera` (`vwrend3d.cpp:817,820`)**:
  `m_prlapi->CreateFrame(m_prlfScene, &m_prlfEmptySceneCamera)` runs while `m_prlfScene == NULL`; `m_prlfScene = m_prlfEmptyScene` is not assigned until line 838.

### 3. `vwrender/vwrendrt.cpp` backbuffer & DPI presentation issues
- `CVWRenderRoot::Update` (`vwrendrt.cpp:337-399`) blits from `m_pddsBackBuffer` to `m_pddsFrontBuffer` (`DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE`) using `GetWindowRect(m_hWnd, &rectWnd)`.
- `CVWRenderRoot::put_ColorModel`, `put_UseHWAcceleration`, `put_UseBackBuffer`, and `RebuildDevice` (`vwrendrt.cpp:504,522,551,598`) also size the device from `GetWindowRect` rather than `GetClientRect`.
- Under Windows 11 DWM + 300% DPI scaling (with DPI-unaware `renderhost.exe` / `webclient.exe`), direct primary-surface blits using virtualized screen coordinates misalign or render blank, whereas GDI `HandlePaint(HDC)` / `StretchDIBits` (used by `CreateDeviceFromClipper` in `cube_main.cpp`) is redirected and scaled cleanly by DWM.

---

## Safe Fixes & How `d3drm_sdl3` Resolves the Renderer Half

### Safe Win32 fixes in V-Worlds (documented for follow-up; classic Win32 default left untouched on this branch)
1. **Build & register `d2d.dll` (or make `Direct2DRM` optional in `graphtls.h` / `vwrendrt.cpp`)**: **Mandatory** for any clean Windows install to get past `HandleOnConnect` and reach 3D rendering at all. (Safe for Win32; `d2d/` full source is already in-tree.)
2. **In `vwrender/vwrend3d.h` + `vwrend3d.cpp` (safe for Win32)**:
   - Store `GUID HWGuid, SWGuid; BOOL bHasHWGuid, bHasSWGuid;` by value in `D3DDeviceInfo` instead of raw `LPGUID` pointers.
   - Default software color model to `D3DCOLOR_RGB` (line 709) instead of `D3DCOLOR_MONO`.
   - Allow `lpGUID = NULL` to fall through to `CreateDeviceFromSurface` / `CreateDeviceFromClipper` instead of returning `E_FAIL` at line 714.
   - Pass `m_prlfEmptyScene` instead of `m_prlfScene` at `vwrend3d.cpp:817,820`.
3. **In `vwrender/vwrendrt.cpp` (safe for Win32)**:
   - Use `GetClientRect` (not `GetWindowRect`) when computing device dimensions in `put_ColorModel`/`put_UseHWAcceleration`/`put_UseBackBuffer`/`RebuildDevice`.

### How `d3drm_sdl3` (`d3drm.dll`) prevents blank-white output structurally
Our clean-room SDL3-backed `d3drm.dll` façade:
- Accepts **any** `LPGUID` (including `NULL`, HAL, RGB, Ramp, or stale/unknown GUIDs) without failing device creation.
- Renders into an internal RGBA framebuffer (via SDL3 GPU or deterministic software rasterizer fallback) regardless of whether the host calls `CreateDeviceFromClipper`, `CreateDeviceFromSurface`, or `CreateDeviceFromD3D`.
- Implements `IDirect3DRMWinDevice::HandlePaint(HDC)` via `StretchDIBits` into the control's client `HDC` (matching `GetClientRect`), so Windows 11 DWM composites and scales it accurately at 100%–300% DPI with zero DirectDraw primary-surface `Blt` hazards.
- On `IDirect3DRMDevice::Update()`, both copies back into any attached `IDirectDrawSurface` (via `Lock`/`Unlock`, respecting pixel format) **and** presents / invalidates the clipper `HWND` so frames appear immediately whether the caller uses clipper mode or backbuffer mode.
