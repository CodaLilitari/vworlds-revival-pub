"""Windowed launcher and authoring tools for VWorlds Revival."""
import sys
from pathlib import Path

if __name__ == "__main__":
    if getattr(sys, "frozen", False):
        folder = Path(sys.executable).resolve().parent
    else:
        folder = Path(__file__).resolve().parent
        sys.path.insert(0, str(folder / "tools" / "agent"))

    from vworlds_agent.gui import main

    main(folder, smoke_test="--smoke-test" in sys.argv)
