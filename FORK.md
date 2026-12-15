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
| This file and the fork note in the README | `FORK.md`, `README.md` | fork only |

Upstream-ready changes are kept in their own commits, so they can be picked without this file.

## Baseline (CI run 1, upstream commit `ca2f4f0` plus the changes above)

Both Win32 configurations build. Release has 2,334 compiler warnings and Debug 2,347. Most of them are MIDL warnings from the interface definitions: 1,206 MIDL2401, 353 MIDL2366 and 282 MIDL2400. The rest include 264 C4996 (deprecated functions), 107 C5033 (`register` storage class), 64 C4244 (narrowing conversions), 32 LNK4222, 8 C4101, 4 C4477 (`printf`-style format strings that do not match their arguments) and 2 C4018.

## Planned work

Each item is measured before it starts, and each is built by CI.

1. **Likely bugs first:** the four C4477 format-string mismatches and the narrowing conversions in networking and persistence code.
2. **Safe CRT** (the "Phase 7" note in `CMakeLists.txt`): about 136 calls outside third-party code, mostly `sprintf` (30), `_splitpath` (25), `strcpy` (20), `sscanf` (19) and `_ltoa` (16). Then the remaining C4996.
3. **Warnings:** the 107 `register` keywords (C5033), then the MIDL warnings.
4. **V-Chat worlds:** `vwgcache/readwdb.cpp` reads V-Chat's `.wdb` world files. All 30 of V-Chat's original worlds carry its `WDBV` stamp and version 4. They need testing in this build, with fixes where they fail.
5. **Renderer:** Direct3D Retained Mode appears in about 85 source files (`IDirect3DRMFrame` 153 times). The release currently ships Microsoft's own `d3drm.dll`. A replacement `d3drm.dll` would remove it and open the way to modern rendering. isle-portable's D3DRM reimplementation (LGPL-3.0, from the LEGO Island project) is the first candidate. As a separate DLL it can sit beside this license. First, check that it covers what V-Worlds uses: progressive meshes and animation sets.
6. **64-bit:** the code stores pointers in `long`. This comes after the items above.
7. **CI housekeeping:** move the workflows off actions that run on Node.js 20, which GitHub has deprecated.

## Credits

This fork is maintained by Andrei Kiralv with AI collaborators, credited by name:

- Red (Claude, by Anthropic): CI, provenance tooling and documentation
- Lilivane (via OpenAI): found the ComputerPress 08/2000 disc with Microsoft's original 1.5 binaries, used as the reference build

These credits are attribution only and do not change the license. VWorlds Revival is cmoski's work; Virtual Worlds was created by the Virtual Worlds Group at Microsoft Research.
