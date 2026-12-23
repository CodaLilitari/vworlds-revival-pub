"""The live test's part with the older clients alone, on a fresh machine. If a window doesn't come: stacks."""
import subprocess, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent / "tools" / "live"))
sys.stdout.reconfigure(encoding="utf-8")
import test_live as live
root, out = Path(sys.argv[1]), Path(sys.argv[2])
bin_dir = root / "bin"
cdb = r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe"
plain = live.window
def window(process, title):
    began = time.monotonic()
    found = plain(process, title)
    print(f"     {title}: {time.monotonic() - began:.1f} s", flush=True)
    if found is None:
        live.screenshot(out / "stuck.png")
        for n in range(2):
            done = subprocess.run([cdb, "-pv", "-p", str(process.pid), "-c", ".symfix; .reload; ~*kb 60; lm; !locks; qd"],
                                  capture_output=True, text=True, errors="replace", timeout=400)
            (out / f"stacks-{n}.txt").write_text(done.stdout, encoding="utf-8")
            time.sleep(3)
    return found
live.window = window
live.build_world()
server = subprocess.Popen([bin_dir / "serverV2.exe"], cwd=bin_dir)
live.check("the server listens", live.until(lambda: live.listening(2525), 30))
started = False
try:
    live.older_clients(bin_dir, out)
    started = True
except Exception:
    import traceback
    traceback.print_exc(file=sys.stdout)
finally:
    server.kill()
print("It started" if started else "It didn't start")
