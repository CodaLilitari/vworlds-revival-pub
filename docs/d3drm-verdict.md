# D3DRM replacement verdict (FORK.md planned item 6)

> **Update (16 December 2026):** Following this verdict, a clean-room Win32 + x64 SDL3-backed `d3drm.dll` façade (`d3drm_sdl3/`) with exact 23-symbol PE exports, 46 COM interfaces, unified text+binary `.x` loader, and Classic + Modern (SDL3 GPU Direct3D 12) modes was implemented and live-verified on Windows 11 Build 26300 (see [`docs/d3drm-sdl3-design.md`](d3drm-sdl3-design.md) and [`FORK.md`](../FORK.md)). The original assessment of isle-portable's `miniwin` is preserved below.

**Verdict: isle-portable's D3DRM ("miniwin") is not a drop-in
`d3drm.dll` for VWorlds. Partial reuse only — as a rendering backend
under a new, ABI-faithful RM front-end. Progressive meshes: missing.
Animation sets: missing. No renderer change is made on this branch.**

Evidence: source inventory of this tree (December 2026 swarm survey,
`Select-String` over first-party `*.cpp/*.h/*.idl/*.c`, plus bodies
read in `vwgcache/vwgcacho.cpp`, `property/vwframe/vwframeo.cpp`,
`vwrender/vwrend3d.cpp`, `module/mm/mmthing.cpp`), and upstream
isle-portable master (`miniwin/src/d3drm/d3drm.cpp`,
`miniwin/include/miniwin/d3drm.h`, `miniwin/CMakeLists.txt`,
LGPL-3.0). No isle binary was run; the shipped `.x` content was not
inventoried for `ProgressiveMesh` templates (code presence is not
content use); Wine's `dlls/d3drm` was not assessed beyond its
symbol list.

## What VWorlds uses (measured)

112 files / 2,509 `D3DRM` hits overall; 103 first-party files
(excluding `compat/` and `d3drm_probe/`). Hot file:
`property/vwframe/vwframeo.cpp` alone has 789. It is a DX6-era
(RM3) surface: `IDirect3DRM3` 16 hits/2 files, `Frame3` 16/2,
`AnimationSet2` 15/4, `Animation2` 13/3. Unversioned majors:
`IDirect3DRMFrame` 193/32, `Mesh`+`MeshBuilder` 57/10 each,
`Texture` 28/7, `Face` 21/7, `ProgressiveMesh` 27/2,
`AnimationSet` (string) 107/7, `Wrap` 0/0.

Load-bearing shapes, with bodies:

- A real PE `d3drm.dll` exporting `Direct3DRMCreate` with Microsoft
  vtable layouts (`d3drm_probe/main.cpp` probes vtbl[4]).
- `IDirect3DRM2::Load(.x, {MeshBuilder, Frame, AnimationSet,
  ProgressiveMesh}, callbacks, parentFrame)` in `ReadXExt`
  (`vwgcacho.cpp` 370–464), with `EnumerateObjects` name handling.
- Device from real DirectDraw surfaces or a clipper
  (`vwrend3d.cpp` 689–760), viewport, and scene animation driven by
  `IDirect3DRMFrame::Move` before `viewport->Render` (201–218).
- MeshBuilder/Face construction (geometry cache, `rlutil`, the
  `.wdb` reader, the 3DS converter), textures from surfaces, lights
  incl. full parameter copies, shadows via RM3.
- **Progressive meshes:** `CreateProgressiveMesh` as a fallback
  loader (`vwgcacho.cpp` 416–425, `pm->Load` FIRST), then
  Detail/FaceDetail/VertexDetail(/Range)/Quality through IVWFrame
  (`vwframeo.cpp` 2705–3190). The whole surface already degrades to
  `E_NOTIMPL` without `IDirect3D2_CreateDevice`, which is the seam a
  v1 replacement can use.
- **Animation sets:** `m_pAnimationSet` (`IDirect3DRMAnimationSet2`)
  on every frame object, `SetTime` ticking, and hierarchy cloning
  that copies animations key-for-key (`D3DFrameCopy`,
  `vwframeo.cpp` 2126–2276: `CreateAnimation`, `GetKeys`/`AddKey`,
  options, `SetFrame`, `AddAnimation`). `.x` loads request
  `IID_IDirect3DRMAnimationSet`. This is the `.x` transform-animation
  path; without it, worlds' animated geometry fails or freezes.

## Coverage: miniwin vs that need

| VWorlds need | miniwin (master) | Verdict |
| --- | --- | --- |
| `d3drm.dll` PE, MS GUIDs/vtables | static lib linked into the game; subset, reordered vtables (`IDirect3DRMFrame` = 18 methods vs ~60); own DirectDraw/SDL assumed | **missing — new façade DLL required regardless** |
| `Load(.x, …)` + `EnumerateObjects` | no loader at all (LEGO data comes from game code) | **missing — largest single gap (net-new `.x` parser)** |
| Progressive meshes (`CreateProgressiveMesh`, detail/quality) | no interface | **missing; v1-tolerable** as a full-detail-stub (Load succeeds, detail setters store-and-ignore) |
| Animation sets (`Animation2` keys, `AnimationSet2.SetTime` evaluation) | entirely absent | **missing and load-bearing; not stub-forever** (key store + SetTime evaluation is minimum viable) |
| Device from MS DirectDraw surface / clipper, device enumeration | requires miniwin-DDraw (`IID_IDirect3DMiniwin` assert); no clipper path | missing; façade must ingest foreign surfaces |
| Frame `Move`/`Clone`/bounds/velocity semantics | basic transform/visual/light subset | partial; Move/Clone/bounds must be (re)built |
| MeshBuilder/Face build path | group-based `Mesh` only | missing; façade lowers MeshBuilder into mesh groups |
| Frame/light/texture/material/viewport basics, picking skeleton, `WinDevice` stub | present (`CreateFrame/Texture/Mesh/Material/LightRGB/Viewport`, picked array) | usable backend material |
| `Wrap` | absent — and unused here (0 hits) | not needed |
| License | LGPL-3.0 | fine **as a separable replacement DLL** with notices; do not static-link into MSRSL binaries |

## Recommended order, if item 6 is pursued

1. New ABI-exact `d3drm.dll` façade over miniwin's backends;
   validate with the unmodified `d3drm_probe`, then `d3drm_cube`.
2. `.x` `Load` for MeshBuilder+Frame (no animation/progressive yet);
   validate against the blank-view baseline (Microsoft's DLL draws
   0/24,192 non-white pixels on the December test machine — see
   FORK.md's runtime check), i.e. textured frames at all.
3. Animation/AnimationSet2 key store + `SetTime` evaluation +
   `D3DFrameCopy` round-trip, against a set-bearing `.x` fixture
   (the Spuck `.anim` joint system is a different mechanism).
4. ProgressiveMesh-as-full-mesh stub; real LOD only after an
   inventory of shipped `.x` files shows the templates are used.
5. Spike alternative on the record: Wine `dlls/d3drm` (real DLL,
   MS ABI, has a `CreateProgressiveMesh` symbol) — implementation
   depth unassessed; test it before committing to either backend.

Status quo therefore stands: the release keeps shipping Microsoft's
`d3drm.dll`, and "it links and shows a cube" must not be read as
world coverage.
