"""Headless .wdb test: readwdb.cpp (via wdbtest.exe) vs OpenVChat wdb.py.

For every .wdb in a corpus directory:
  1. Oracle: OpenVChat's vchatfmt.wdb parses the file, must round-trip
     byte-for-byte and report no problems().
  2. Native: wdbtest.exe (built from vwgcache/readwdb.cpp) loads it in
     its own process and prints D3DRM tree counts as JSON.
  3. Frames/meshes/faces/vertices/lights and the requested-texture set
     must agree. Walls and the height limits are skipped by readwdb.cpp
     by design, so they are oracle-only.

The corpus is Microsoft game data and is never committed. Point the
harness at a local extraction, e.g.::

    set VWORLDS_WDB_CORPUS=C:\\path\\to\\extracted\\worlds
    python tools\\wdb_harness.py --wdbtest build\\Release\\wdbtest.exe

OpenVChat is found via OPENVCHAT_PYTHON, or as ../OpenVChat/python
next to this repository. With --oracle-only (or no wdbtest.exe) only
step 1 runs, which is also how the corpus is sanity-checked on its own.

Exit code: 0 = all pass, 1 = failures, 2 = setup problem (no corpus,
no OpenVChat). Nothing to test is a setup problem, not a pass.
"""

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path


def find_openvchat_python():
    env = os.environ.get("OPENVCHAT_PYTHON")
    candidates = []
    if env:
        candidates.append(Path(env))
    repo = Path(__file__).resolve().parent.parent
    candidates.append(repo.parent / "OpenVChat" / "python")
    for c in candidates:
        if (c / "vchatfmt" / "wdb.py").exists():
            return c
    return None


def oracle_counts(wdb_module, path):
    data = path.read_bytes()
    world = wdb_module.read(data)
    if world.to_bytes() != data:
        raise ValueError("oracle round-trip differs")
    problems = world.problems()
    if problems:
        raise ValueError(f"oracle problems: {problems[:3]}")
    frames = meshes = faces = vertices = lights = 0
    for frame, _depth in world.walk():
        frames += 1
        lights += len(frame.lights)
        for mesh in frame.meshes:
            meshes += 1
            faces += len(mesh.faces)
            vertices += len(mesh.vertices)
    return {
        "frames": frames,
        "meshes": meshes,
        "faces": faces,
        "vertices": vertices,
        "lights": lights,
        "textures": set(world.textures()),
    }


def native_counts(wdbtest, path, timeout=60):
    proc = subprocess.run(
        [str(wdbtest), str(path)],
        capture_output=True, text=True, timeout=timeout,
    )
    line = (proc.stdout or "").strip().splitlines()
    if not line:
        raise ValueError(f"wdbtest exit {proc.returncode}, no output; stderr: {proc.stderr[:200]}")
    result = json.loads(line[-1])
    if proc.returncode != 0 or not result.get("ok"):
        raise ValueError(f"wdbtest exit {proc.returncode}: {result}")
    result["textures"] = {t.lower() for t in result.get("textures", [])}
    return result


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--corpus", default=os.environ.get("VWORLDS_WDB_CORPUS"),
                    help="directory searched recursively for *.wdb (or VWORLDS_WDB_CORPUS)")
    ap.add_argument("--wdbtest", help="path to wdbtest.exe; without it, oracle only")
    ap.add_argument("--oracle-only", action="store_true")
    args = ap.parse_args(argv)

    ov = find_openvchat_python()
    if ov is None:
        print("SETUP: OpenVChat python/ not found (set OPENVCHAT_PYTHON)", file=sys.stderr)
        return 2
    sys.path.insert(0, str(ov))
    from vchatfmt import wdb as wdb_module

    if not args.corpus or not Path(args.corpus).is_dir():
        print(f"SETUP: corpus directory not found: {args.corpus!r} "
              "(set --corpus or VWORLDS_WDB_CORPUS to a local .wdb extraction)",
              file=sys.stderr)
        return 2
    files = sorted(Path(args.corpus).rglob("*.wdb")) + sorted(Path(args.corpus).rglob("*.WDB"))
    files = sorted(set(files))
    if not files:
        print(f"SETUP: no .wdb files under {args.corpus}", file=sys.stderr)
        return 2

    wdbtest = None
    if not args.oracle_only:
        if args.wdbtest and Path(args.wdbtest).exists():
            wdbtest = Path(args.wdbtest)
        else:
            print("NOTE: no usable --wdbtest; running oracle only", file=sys.stderr)

    passed = failed = 0
    for path in files:
        try:
            expected = oracle_counts(wdb_module, path)
        except Exception as exc:  # oracle itself rejects the file
            failed += 1
            print(f"FAIL {path.name}: oracle: {exc}")
            continue
        if wdbtest is None:
            passed += 1
            print(f"PASS(oracle) {path.name} frames={expected['frames']} "
                  f"meshes={expected['meshes']} faces={expected['faces']}")
            continue
        try:
            got = native_counts(wdbtest, path)
        except Exception as exc:
            failed += 1
            print(f"FAIL {path.name}: native: {exc}")
            continue
        diffs = []
        for key in ("frames", "meshes", "faces", "vertices", "lights"):
            # ReadWDB reads the file's root frame into the caller's
            # frame, so the native root IS the oracle root: no +1.
            want = expected[key]
            if got.get(key) != want:
                diffs.append(f"{key}: native={got.get(key)} oracle={want}")
        missing = expected["textures"] - got["textures"]
        if missing:
            diffs.append(f"textures not requested: {sorted(missing)[:5]}")
        if diffs:
            failed += 1
            print(f"FAIL {path.name}: " + "; ".join(diffs))
        else:
            passed += 1
            print(f"PASS {path.name} frames={expected['frames']} "
                  f"meshes={expected['meshes']} faces={expected['faces']}")

    print(f"files={len(files)} pass={passed} fail={failed} "
          f"mode={'native+oracle' if wdbtest else 'oracle-only'}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
