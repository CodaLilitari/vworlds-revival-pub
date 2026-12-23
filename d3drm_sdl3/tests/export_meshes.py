"""Export every shape that VWorlds Tools makes into a new folder, for d3drm_sdl3_tests --mesh."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "agent"))
from vworlds_agent import desktop, xmesh  # noqa: E402

folder = Path(sys.argv[1]).resolve()
folder.mkdir()
patterns = xmesh.BMP_PATTERNS
for number, (kind, dimensions) in enumerate(desktop.DIMENSIONS.items()):
    desktop.export_mesh(folder, kind, kind, dimensions, patterns[number % len(patterns)])
print(f"Exported {len(desktop.DIMENSIONS)} shapes to {folder}")
