"""Starts the classic client again and again, and says how long its log on window takes. Stacks of those that don't."""
import subprocess, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent / "tools" / "live"))
sys.stdout.reconfigure(encoding="utf-8")
import keyboard
root, number = Path(sys.argv[1]), int(sys.argv[2])
out = Path("out"); out.mkdir(exist_ok=True)
bin_dir = root / "bin"
cdb = r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe"
server = subprocess.Popen([bin_dir / "serverV2.exe"], cwd=bin_dir)
time.sleep(4)
times, stuck = [], 0
for i in range(number):
    began = time.monotonic()
    client = subprocess.Popen([bin_dir / "webclient.exe", "--client", "Client\\Basic\\Client.htm"], cwd=bin_dir)
    logon = None
    while time.monotonic() - began < 30 and logon is None and client.poll() is None:
        logon = next((w for w in keyboard.windows(client.pid) if w.title.startswith("Microsoft Virtual Worlds Log On")), None)
        time.sleep(0.1)
    took = time.monotonic() - began
    if logon is None:
        stuck += 1
        print(f"{i}: no log on window after {took:.0f} s, exit code {client.poll()}, windows {[w.title for w in keyboard.windows(client.pid)]}")
        try:
            from PIL import ImageGrab
            ImageGrab.grab().save(out / f"stuck-{i}.png")
        except Exception as e:
            print(e)
        if stuck <= 3 and client.poll() is None:
            done = subprocess.run([cdb, "-pv", "-p", str(client.pid), "-c", ".symfix; .reload; ~*kb 40; lm; qd"],
                                  capture_output=True, text=True, errors="replace", timeout=400)
            (out / f"stacks-{i}.txt").write_text(done.stdout, encoding="utf-8")
    else:
        times.append(took)
    client.kill(); client.wait()
    time.sleep(0.3)
times.sort()
print(f"{len(times)} of {number} came, after {times[0]:.1f} to {times[-1]:.1f} s, half of them within {times[len(times)//2]:.1f} s; {stuck} stuck")
server.kill()
