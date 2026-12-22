# `d3drm_sdl3` — Clean-Room SDL3-Backed `d3drm.dll` Design & ABI Inventory

## 1. Licensing & Architecture Boundary

- **Clean-room implementation**: Written from scratch against Microsoft's public Direct3D Retained Mode COM headers (`third_party/d3drm_legacy/x86/include_d3drm_only/d3drm*.h`) under this repository's license (`license.txt`), with **zero** OpenVChat Apache code and **zero** LGPL code.
- **SDL3 dependency**: Linked via `find_package(SDL3)` (system install on Linux, e.g. SDL 3.4.2) or CMake `FetchContent` (pinned SDL3 release tag on Windows CI) under the zlib license.
- **Separable DLL**: Ships as a standalone `d3drm.dll` (`d3drm_sdl3` target) with exact 32-bit (`Win32`) and 64-bit (`x64`) ABI parity.
- **Default preservation**: Classic Win32 builds continue using Microsoft's legacy `d3drm.dll` by default (`-DVWORLDS_D3DRM_BACKEND=legacy`). Opting in with `-DVWORLDS_D3DRM_BACKEND=sdl3` (or `-DVWORLDS_BUILD_D3DRM_SDL3=ON`) builds and deploys `d3drm_sdl3` alongside.

---

## 2. Exact PE Export Table Inventory (Measured from `third_party/d3drm_legacy/x86/bin/d3drm.dll`)

Microsoft's shipped `d3drm.dll` exports **23** symbols (ordinals 1–23, `__stdcall` on Win32):

| Ordinal | Export Name | Notes |
| ---: | --- | --- |
| 1 | `D3DRMColorGetAlpha` | Extract alpha `[0..1]` from `D3DCOLOR` (`ARGB`) |
| 2 | `D3DRMColorGetBlue` | Extract blue `[0..1]` |
| 3 | `D3DRMColorGetGreen` | Extract green `[0..1]` |
| 4 | `D3DRMColorGetRed` | Extract red `[0..1]` |
| 5 | `D3DRMCreateColorRGB` | Pack `(r,g,b)` with `a=1` into `D3DCOLOR` |
| 6 | `D3DRMCreateColorRGBA` | Pack `(r,g,b,a)` into `D3DCOLOR` |
| 7 | `D3DRMMatrixFromQuaternion` | Convert `D3DRMQUATERNION` to 4x4 `D3DRMMATRIX4D` |
| 8 | `D3DRMQuaternionFromRotation` | Axis-angle -> unit quaternion |
| 9 | `D3DRMQuaternionMultiply` | Quaternion Hamilton product |
| 10 | `D3DRMQuaternionSlerp` | Spherical linear interpolation |
| 11 | `D3DRMVectorAdd` | 3D vector addition |
| 12 | `D3DRMVectorCrossProduct` | 3D cross product |
| 13 | `D3DRMVectorDotProduct` | 3D dot product |
| 14 | `D3DRMVectorModulus` | Euclidean length |
| 15 | `D3DRMVectorNormalize` | Unit vector |
| 16 | `D3DRMVectorRandom` | Random unit vector |
| 17 | `D3DRMVectorReflect` | Mirror ray across normal |
| 18 | `D3DRMVectorRotate` | Rodrigues rotation around axis |
| 19 | `D3DRMVectorScale` | Scalar multiply |
| 20 | `D3DRMVectorSubtract` | 3D vector subtraction |
| 21 | `Direct3DRMCreate` | Create root `IDirect3DRM` singleton/instance |
| 22 | `DllCanUnloadNow` | COM in-proc server export |
| 23 | `DllGetClassObject` | COM class factory (`CLSID_CDirect3DRM`) |

*(Note: All math/color exports use the `D3DRM*` prefix, matching `d3drmdef.h` and `d3drm.lib`.)*

---

## 3. V-Worlds COM Interface & Vtable Inventory (Measured Across Tree)

Source scan across `vwrender/`, `vwgcache/`, `property/`, `vwocx/`, `module/`, `renderhost/`, `d3drm_probe/`, `tools/`, `spritemn/`, `uitools/`, `vwcommon/`, `vwmm/`, `vwstudio/`:

### Interfaces used by V-Worlds & Exact Vtable Slot Counts (excluding 3 `IUnknown` slots)

| Interface Family | Base | Methods (excl. `IUnknown`) | Load-Bearing V-Worlds Usage |
| --- | --- | ---: | --- |
| `IDirect3DRM` / `2` / `3` | `IUnknown` | 32 / 33 / 38 | `CreateObject`, `CreateFrame` (slot 4 — probed directly by `d3drm_probe`!), `CreateMesh`, `CreateMeshBuilder`, `CreateFace`, `CreateAnimation`, `CreateAnimationSet`, `CreateTexture`, `CreateTextureFromSurface`, `CreateLight`, `CreateLightRGB`, `CreateMaterial`, `CreateDeviceFromSurface`, `CreateDeviceFromClipper`, `CreateViewport`, `CreateShadow`, `CreateUserVisual`, `CreateProgressiveMesh`, `Load`, `LoadTexture`, `GetNamedObject`, `EnumerateObjects`, `Tick`, `SetDefaultTextureColors/Shades` |
| `IDirect3DRMObject` / `Object2` | `IUnknown` | 9 / 9 | `Clone`, `AddDestroyCallback`, `DeleteDestroyCallback`, `SetAppData`, `GetAppData`, `SetName`, `GetName`, `GetClassName` |
| `IDirect3DRMFrame` / `2` / `3` | `Visual` | 58 / 73 / 78 | Full scene graph (`AddChild`, `DeleteChild`, `GetChildren`, `GetParent`, `GetScene`, `AddVisual`, `DeleteVisual`, `GetVisuals`, `AddLight`, `DeleteLight`, `GetLights`), transforms (`AddTransform`, `AddTranslation`, `AddRotation`, `AddScale`, `SetPosition`, `GetPosition`, `SetOrientation`, `GetOrientation`, `SetRotation`, `GetRotation`, `SetVelocity`, `GetVelocity`, `LookAt`, `Transform`, `InverseTransform`, `GetTransform`, `Move`, `GetAxes`, `SetAxes`, `GetBox`), scene state (`SetSceneBackground*`, `SetSceneFog*`, `SetColor*`, `SetMaterialMode`, `SetQuality`, `SetTexture`, `SetZbufferMode`, `SetSortMode`), callbacks (`AddMoveCallback`), `Load`, `Clone` |
| `IDirect3DRMMeshBuilder` / `2` / `3` | `Visual` | 38 / 40 / 59 | `AddFace`, `AddFaces`, `AddVertex`, `AddNormal`, `CreateFace`, `CreateMesh`, `GetVertex*`, `GetNormal*`, `GetFace*`, `GetFaces`, `GenerateNormals`, `GetBox`, `Scale`, `Translate`, `SetPerspective`, `SetColor*`, `SetColorSource`, `SetQuality`, `SetTexture`, `SetTextureCoordinates`, `GetTextureCoordinates`, `SetMaterial`, `AddMesh`, `AddMeshBuilder`, `AddFrame`, `Load`, `GetSubMeshes`, `Clone` |
| `IDirect3DRMMesh` | `Visual` | 19 | Group-based mesh (`AddGroup`, `SetVertices`, `GetVertices`, `SetGroupColor*`, `SetGroupTexture`, `SetGroupMaterial`, `SetGroupQuality`, `GetBox`, `Scale`, `Translate`) |
| `IDirect3DRMFace` / `Face2` | `Object` | 19 / 19 | `AddVertex`, `AddVertexAndNormalIndexed`, `GetVertex*`, `GetVertices`, `GetTextureCoordinates`, `SetTextureCoordinates`, `SetColor*`, `GetColor`, `SetTexture`, `GetTexture`, `SetMaterial`, `GetMaterial`, `GetNormal` |
| `IDirect3DRMTexture` / `2` / `3` | `Visual` | 19 / 22 / 27 | `InitFromFile`, `InitFromSurface`, `InitFromResource`, `Changed`, `SetDecalTransparency`, `SetDecalTransparentColor`, `SetDecalSize`, `SetDecalOrigin`, `SetDecalScale`, `GetImage` |
| `IDirect3DRMLight` | `Object` | 19 | `SetType`/`GetType` (ambient, point, spot, directional, parallel-point), `SetColor*`/`GetColor`, `SetRange`, `SetUmbra`, `SetPenumbra`, `SetConstant/Linear/QuadraticAttenuation`, `SetEnableFrame`/`GetEnableFrame` |
| `IDirect3DRMMaterial` / `2` | `Object` | 6 / 8 | `SetPower`/`GetPower`, `SetSpecular`/`GetSpecular`, `SetEmissive`/`GetEmissive`, `SetAmbient`/`GetAmbient` |
| `IDirect3DRMDevice` / `2` / `3` + `WinDevice` | `Object` | 23 / 28 / 33 + 2 | `Init*`, `Update`, `SetQuality`, `SetDither`, `SetShades`, `SetTextureQuality`, `GetWidth`, `GetHeight`, `GetColorModel`, `GetViewports`, `HandlePaint(HDC)`, `HandleActivate(WPARAM)` |
| `IDirect3DRMViewport` / `2` | `Object` | 28 / 30 | `Init`, `Clear`, `Render`, `Configure`, `SetFront`/`GetFront`, `SetBack`/`GetBack`, `SetField`/`GetField`, `SetProjection`/`GetProjection`, `SetUniformScaling`, `SetCamera`/`GetCamera`, `Transform`, `InverseTransform`, `Pick`, `GetWidth`, `GetHeight`, `GetDevice` |
| `IDirect3DRMAnimation` / `2` | `Object` | 8 / 13 | `SetOptions`/`GetOptions`, `AddRotateKey`, `AddPositionKey`, `AddScaleKey`, `AddKey`, `GetKeys`, `DeleteKey`, `DeleteKeyByID`, `ModifyKey`, `SetFrame`/`GetFrame`, `SetTime` (SLERP/LERP evaluation writing target frame transform) |
| `IDirect3DRMAnimationSet` / `2` | `Object` | 4 / 5 | `AddAnimation`, `DeleteAnimation`, `GetAnimations`, `Load`, `SetTime` (used by `D3DFrameCopy` in `vwframeo.cpp:2126-2276`) |
| `IDirect3DRMProgressiveMesh` | `Visual` | 18 | `Load` (parses `.x` mesh into full mesh), `GetLoadStatus`, `SetDetail`/`GetDetail`, `SetMinRenderDetail`, `GetMin/MaxVertices`, `GetMin/MaxFaces`, `GetBox`, `Clone`, `CreateMesh`, `Duplicate`, `GetQuality`/`SetQuality` |
| `IDirect3DRMShadow` / `2` | `Visual` | 1 / 9 | `Init`, `GetVisual`/`SetVisual`, `GetLight`/`SetLight`, `GetPlane`/`SetPlane`, `SetOptions` |
| `IDirect3DRMUserVisual` | `Visual` | 1 | `Init(callback, arg)` — invoked during `Viewport::Render` (`D3DRMUSERVISUAL_RENDER`) to drive billboarded sprites (`vwgeoms.cpp`) and Spuck skeletal animation (`vwgeoma.cpp`) |
| `IDirect3DRMInterpolator` | `Object` | 6 | `CreateObject(CLSID_CDirect3DRMFrameInterpolator / LightInterpolator)` (`mmthing.cpp:5348,6245`): `AttachObject`, `DetachObject`, `SetIndex`, `GetIndex`, `Interpolate` |
| `IDirect3DRMWrap` | `Object` | 3 | `Init`, `Apply`, `ApplyRelative` (planar/cylindrical/spherical/chrome UV generation) |
| `IDirect3DRM*Array` | `Array` | 2 each | `FrameArray`, `VisualArray`, `LightArray`, `FaceArray`, `DeviceArray`, `ViewportArray`, `PickedArray`, `Picked2Array`, `AnimationArray`, `ObjectArray` |

### Critical COM ABI & Semantic Contracts Verified in Source
1. **COM Identity (`vwframeo.cpp:2221`)**: `pD3DAnim->GetFrame(&pFrame)` and `lpSrcFrame->QueryInterface(IID_IDirect3DRMFrame3, &pNewFrame3)` compare interface pointers directly with `==`. Multi-version interfaces (`IDirect3DRMFrame`, `Frame2`, `Frame3`, etc.) MUST use stable embedded COM tear-off sub-objects on the same C++ instance so repeated `QueryInterface` calls return identical addresses.
2. **Ownership on callbacks**:
   - `IDirect3DRM::EnumerateObjects` (`vwgcacho.cpp:23-60`) MUST `AddRef()` each object passed to `D3DRMOBJECTCALLBACK`; the callback calls `Release()`.
   - `IDirect3DRM::Load` (`vwgcacho.cpp:764-819`) MUST `AddRef()` each top-level object passed to `D3DRMLOADCALLBACK`; `loadObjects` calls `SAFERELEASE(pObject)`.
3. **`GetName` semantics (`vwgcacho.cpp:36-46`)**: When `lpName == NULL`, sets `*lpdwSize = 0` for unnamed objects or `strlen(name) + 1` for named objects; `SetName(NULL)` clears the name.

---

## 4. Real `.x` Content Corpus Inventory (`content/`)

Measured across all **688** `.x` files in `content/`:

| Category | Count | Details |
| --- | ---: | --- |
| **Total `.x` files** | **688** | 100% `xof 0302` |
| Text format (`xof 0302txt 0064`) | **368** | Standard ASCII DirectX `.x` |
| Binary format (`xof 0302bin 0032`) | **320** | Little-endian token stream, 32-bit IEEE floats |
| Compressed (`tzip` / `bzip`) | **0** | Header check still detects and handles gracefully |
| Pure template / empty files | **3** | `content/Client/Shared/default.x`, `content/SDK/Library/default.x`, `content/Client/Shared/empty.x` |
| Transform-only frame files (no meshes) | **13** | `content/Worlds/Dungeon_5E47/cell_*.x` and `static_*.x` |

### Templates Appearing Across All 688 `.x` Files

| Template | Text Files (of 368) | Binary Files (of 320) | Notes |
| --- | ---: | ---: | --- |
| `Frame` | 365 | 320 | Nested scene hierarchy + named frames |
| `FrameTransformMatrix` | 365 | 318 | 4x4 row-major transform |
| `Mesh` (`mesh` lowercase in 2 bin files!) | 354 | 320 | Vertices + polygon faces (triangles, quads, n-gons) |
| `MeshMaterialList` | 354 | 320 | Per-face material indices + inline or referenced `Material` |
| `Material` | 354 | 320 | Diffuse RGBA, specular power, specular RGB, emissive RGB |
| `MeshTextureCoords` | 326 | 303 | Per-vertex `(u, v)` |
| `TextureFilename` | 324 | 278 | Quoted filename passed to `D3DRMLOADTEXTURECALLBACK` |
| `MeshNormals` (`meshnormals` lowercase in 1 bin file!) | 326 | 4 | Normals + per-face normal index lists |
| `Header` | 30 | 320 | Version / float-size header |
| `AnimationSet` / `Animation` / `AnimationKey` | 0 | **3** | `_Gallery/logogl.x`, `_ScriptTutorial/ball.X`, `_ScriptTutorial/treeanim04.x` — all binary! |
| `ViewpointCopyright` | 0 | 2 | Custom metadata template; skipped cleanly |
| `ProgressiveMesh` | **0** | **0** | Not present in shipped `.x` corpus; `IDirect3DRMProgressiveMesh` implemented as full-detail mesh loader |

**Key parser requirement uncovered:** Template matching MUST be **case-insensitive** (`mesh`, `meshnormals` appear in lowercase in real binary files), and unknown custom templates (`ViewpointCopyright`) must be skipped cleanly while preserving brace depth.

---

## 5. SDL3 Rendering Architecture (`d3drm_sdl3/`)

### Dual-Mode Rendering Pipeline (`VWORLDS_RENDER_MODE=classic|modern`)
- **Classic mode (default)**: Faithful D3DRM aesthetic — nearest-neighbor texture sampling, Gouraud/flat/unlit/wireframe shading honoring `D3DRMRENDERQUALITY`, exact scene background color & directional/point/spot/ambient lighting, per-face color/texture/material evaluation, perspective-correct texture coordinates, and color-key decal transparency.
- **Decals** (both modes): a texture added to a frame with `AddVisual` is drawn facing the viewer, at the frame's place, in the size and around the origin of `SetDecalSize` and `SetDecalOrigin`; the frame's rotation and scale don't count. V-Worlds writes the names of people and things this way (`CVWFrameObject::CreateDecalFromTextExt`).
- **The backs of faces** (both modes) aren't drawn, and `IDirect3DRMViewport::Pick` doesn't find them, as in Microsoft's library.
- **No direction**: `SetOrientation` with a direction of (0, 0, 0) means (1, 0, 0), as in Microsoft's library. V-Worlds' sample worlds have such things, among them the ground of Landscape and Spuck.
- **Modern mode (`VWORLDS_RENDER_MODE=modern`)**: bilinear texture filtering. It is meant to draw on the graphics card, but doesn't do that yet (see below).

### Threads
V-Worlds draws on a thread of its own (`PaintThread` in `vwocx/vwrendvw/vwrnvwct.cpp`) and changes the scene on the window's thread, without a lock of its own: it leaves that to this library. Microsoft's had a lock, as the comments in `d2d/d2drm.cpp` say ("inside D3D CS"). Until 22 December 2026 this one had none, and people who came and went crashed the client.
- **One lock guards the whole scene** (`SceneLock` in `d3drm_internal.h`). Every method that does more than read or write a few numbers takes it first, `Render` keeps it for the whole picture, and the last `Release` keeps it while the object is taken apart. It is recursive, and held during callbacks.
- **For programs that use user visuals**: when `DeleteVisual` returns, nobody is in the callback any more. `CVWGeometrySprite::CHold` relies on this. A callback may also take its own user visual out of the scene.
- **Copying the finished picture** to the window or the DirectDraw surface only takes the framebuffer's own lock, which comes after the scene's where both are needed.
- `TestTwoThreads` in `d3drm_sdl3/tests` changes the scene while it is drawn. It is also clean under ThreadSanitizer (checked by hand on Linux, 22 December 2026).

### Device & Window Integration
- **RGBA Framebuffer + Depth Buffer**: Owned by each `DeviceImpl` (`width x height`), cleanly resized on `Init*` / viewport `Configure`.
- **SDL3 GPU Acceleration (`renderer_sdl3.cpp`)**:
  - Attempts `SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, ...)` in modern mode. The embedded shaders are SPIR-V, so it takes a Vulkan driver; Direct3D 12 would take DXIL shaders, which don't exist yet.
  - Draws with depth testing and texture sampling, lights the corners on the CPU as the software renderer does, and reads the picture back for `HandlePaint(HDC)` or the `IDirectDrawSurface`.
  - **It has never been on in V-Worlds.** `SDL_CreateGPUDevice` fails unless SDL's video part has been started, and nothing starts it, so the software renderer takes over in modern mode, too. Up to 21 December 2026, this file and others said that modern mode had been seen running on Direct3D 12; that was a mistake. With SDL's video part started, all tests in `d3drm_sdl3/tests` pass on Mesa's software Vulkan driver (checked by hand on Linux, 22 December 2026). What is left to do: start it without changing how the host program deals with high DPI, and try it on real graphics cards.
  - **Automatic deterministic software rasterizer fallback**: When running in classic mode OR on headless CI runners without a GPU (`SDL_VIDEODRIVER=dummy` / Windows Server CI), uses our clean-room perspective-correct z-buffered triangle rasterizer supporting wireframe, unlit-flat, flat, Gouraud, textured (nearest + bilinear), alpha/color-key transparency, and directional/point/spot/ambient lights.
- **Win32 Presentation (`HandlePaint` + `Update`)**:
  - `CreateDeviceFromClipper(clipper, ...)`: queries `clipper->GetHWnd(&hwnd)`. `Update()` blits the RGBA framebuffer to the window DC via `StretchDIBits` (or presents via SDL3 window) and `IDirect3DRMWinDevice::HandlePaint(hdc)` blits cleanly to the supplied `HDC` — DPI-safe at 300% scaling!
  - `CreateDeviceFromSurface(guid, ddraw, surface, ...)`: locks `surface` via `IDirectDrawSurface::Lock`/`Unlock` at the end of `Viewport::Render()` to copy the rendered RGBA pixels (converting to the surface's 16/24/32-bit RGB masks). It can't wait for `Update()`: with a back buffer (software mode, or `ForceBackBuffering`), V-Worlds draws its 2D things on top and copies the surface to the window itself, without calling it.
  - `CreateTextureFromSurface(surface, ...)`: ingests pixels from any `IDirectDrawSurface` via `Lock`/`Unlock` (with `GetDC` + `GetDIBits` fallback) into our RGBA8 texture buffer!

### Module Layout under `d3drm_sdl3/`
```
d3drm_sdl3/
├── CMakeLists.txt                  # Standalone & top-level build, Win32 + x64 + Linux
├── d3drm.def                       # Exact 23 PE exports (ordinals 1..23)
├── include/
│   └── d3drm_abi.h                 # Cross-platform COM ABI types (DWORD_PTR AppData), GUIDs, exact vtables
├── shaders/
│   ├── d3drm.vert                  # GLSL 450 vertex shader for SDL3 GPU (set 1 UBO)
│   └── d3drm.frag                  # GLSL 450 fragment shader for SDL3 GPU (set 2 sampler, set 3 UBO)
├── src/
│   ├── d3drm_internal.h            # Internal COM implementation classes & Mat4 helpers
│   ├── d3drm_math.cpp              # 20 exported D3DRM* vector/quaternion/matrix/color funcs
│   ├── d3drm_com.cpp               # ObjectBase, destroy callbacks, client data, PickedArray/Picked2Array
│   ├── d3drm_core.cpp              # IDirect3DRM/2/3, Frame/2/3, Light, Animation/Set, Shadow, Wrap, UserVisual, Interpolator
│   ├── d3drm_mesh.cpp              # Material/2, Texture/2/3, Face/2, Mesh, MeshBuilder/2/3, ProgressiveMesh
│   ├── d3drm_device.cpp            # Device/2/3, WinDevice (StretchDIBits + DDS sync), Viewport/2, Ray Picking
│   ├── xloader.h/.cpp              # Unified text + binary DirectX .x parser (all 688 content/*.x verified)
│   ├── renderer.h                  # Dual-mode renderer abstraction (Classic SW + SDL3 GPU Modern)
│   ├── renderer_sw.cpp             # Perspective-correct z-buffered rasterizer + D3DRM lighting
│   ├── renderer_sdl3.cpp           # SDL3 GPU (SDL_GPUDevice) SPIR-V backend + automatic fallback
│   ├── shaders_spirv.h             # Precompiled SPIR-V bytecode generated from shaders/*.vert,.frag via glslc
│   └── dllmain.cpp                 # Direct3DRMCreate, DllGetClassObject, DllCanUnloadNow
└── tests/
    ├── d3drm_sdl3_tests.cpp        # Native + Windows unit/render/688-.x-corpus test suite
    ├── d3drm_ms_header_abi_test.cpp# Windows binary-ABI test compiling against MS d3drmwin.h
    └── make_smoke_wdb.py           # Minimal V4 .wdb generator for headless wdbtest.exe CI verification
```

---

## 6. x64 ABI & Build Integration Notes

- **64-bit `AppData` (`DWORD_PTR`)**: V-Worlds (`vwframeo.cpp`, `vwgcacho.cpp`, `vwrend3d.cpp`) stores raw pointers (`CVWFrameObject*`, `CPtrList*`, `BSTR`, `char*`) in `IDirect3DRMObject::SetAppData`/`GetAppData`. Matching the x64 port (`feat/x64-port`), `d3drm_sdl3` stores and returns pointer-width `DWORD_PTR` (`unsigned long` on Win32, 64-bit `uintptr_t` on x64/Linux) so Win32 binary ABI is unchanged while x64 never truncates pointers.
- **Top-level CMake opt-in**:
  - Default on Win32 remains `-DVWORLDS_D3DRM_BACKEND=legacy` (classic Microsoft `d3drm.dll` unchanged).
  - Opt in with `-DVWORLDS_D3DRM_BACKEND=sdl3` (automatically enables `-DVWORLDS_BUILD_D3DRM_SDL3=ON`), linking `vwmm`, `vwstudio`, `vwrendvw`, `uictrl`, `renderhost`, and `wdbtest` against the clean-room `d3drm` target and deploying our `d3drm.dll` app-locally.
  - Standalone builds (Linux, Win32, x64): `cmake -S d3drm_sdl3 -B build-d3drm && cmake --build build-d3drm`.

