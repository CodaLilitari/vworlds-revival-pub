r"""V-Worlds with people and agents in it, on a Windows machine where it is installed.

    python tools\live\test_live.py C:\VWorlds [--out live-out]

An agent builds a small world and saves it. Then the server opens it, and four come in: Андрей with the MUD client,
Vespera with the Basic client, and the agents Лия and Red through the MCP server in tools/agent. They talk in several
alphabets and in emoji, whisper, carry things, go through a portal and log off, and everything that one of them does
has to reach the others as it was. Then a crowd of agents comes and goes in front of Vespera. After that, somebody types
into the two older clients, renderhost and Internet Explorer's, where she makes an avatar first and comes back with it
later. Then 300 newcomers greet the server, and Лия is alone in the world again and again. At last, VWorlds Tools makes a
sample world, starts a server for this computer only, and opens two clients. Every program has to end properly when its
window is closed.

It needs an installed release, Python of the same bitness, and `pip install playwright pillow`. Nothing leaves this
computer. The worlds and the avatars that it makes are removed at the end.
It uses the mouse and the keyboard, so leave them alone while it runs.
"""
import argparse
import ctypes
import json
import os
import queue
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
WORLD = "LiveTest"
CYRILLIC_WORLD = "Чайная 🫖"         # the same world under a name that no Western code page can hold
HALL, GARDEN = "Комната 🖤", "Сад 🌳"
DOOR, GATE = "Дверь", "Калитка"
KETTLE = "Чайник"
NEWCOMER = "Марія🖤"
GUESTS = "Visitor", "Гость", "客"
AVATARS = r"Software\Microsoft\V-Worlds\Avatars"
SAYINGS = ("Привет 🖤 café naïve", "やあ 👋🏽 こんにちは", "שלום 👩‍👩‍👧‍👦 ¿qué tal?", 'Він сказав "так" ☕')
SPEC = {
    "rooms": [
        {"name": HALL, "default": True, "description": "Здесь тепло 🖤 café", "things": [
            {"name": KETTLE, "description": "Старый медный чайник ☕", "position": [1, 0, 2]},
            {"name": "Teapot", "position": [2, 0, 2]},
            {"name": "やかん", "position": [3, 0, 2]},
        ], "portals": [{"name": DOOR, "position": [0, 1, 5]}]},
        {"name": GARDEN, "description": "Яблони и тень", "portals": [{"name": GATE, "position": [0, 1, -5]}]},
    ],
    "portal_links": [[DOOR, GATE]],
}

failures = []
PICTURES = Path("live-out")


def until(find, seconds=15.0, pause=0.25):
    """What find() gives, once it gives something."""
    deadline = time.monotonic() + seconds
    while True:
        found = find()
        if found or time.monotonic() > deadline:
            return found
        time.sleep(pause)


def check(what, ok, found=""):
    print(f"{'ok  ' if ok else 'FAIL'} {what}" + ("" if ok else f"\n       found: {found}"), flush=True)
    if not ok:
        failures.append(what)
    return ok


class Agent:
    """An agent: its own MCP server over stdio, as a client such as Claude starts it."""

    def __init__(self, name):
        self.name, self.heard, self._ids = name, [], 0
        self._process = subprocess.Popen([sys.executable, "-m", "vworlds_agent"], cwd=REPO / "tools" / "agent",
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self._lines = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self._process.stdout:
            self._lines.put(line)
        self._lines.put(b"")

    def call(self, tool, **arguments):
        self._ids += 1
        request = {"jsonrpc": "2.0", "id": self._ids, "method": "tools/call",
                   "params": {"name": tool, "arguments": arguments}}
        self._process.stdin.write(json.dumps(request).encode() + b"\n")
        self._process.stdin.flush()
        line = self._lines.get(timeout=90)
        if not line:
            raise RuntimeError(f"{self.name}'s MCP server has ended (exit code {self._process.wait()})")
        result = json.loads(line)["result"]
        if result.get("isError"):
            raise RuntimeError(f"{tool}: {result['content'][0]['text']}")
        found = result["structuredContent"]
        self.heard += found.get("events") or []
        return found

    def hears(self, seconds=15, **event):
        """Waits for an event with these fields."""
        def heard():
            match = [e for e in self.heard if all(e.get(k) == v for k, v in event.items())]
            if not match:
                self.call("vworlds_wait", seconds=1)
            return match
        found = until(heard, seconds, pause=0)
        check(f"{self.name} hears {event}", bool(found), self.heard[-6:])

    def close(self):
        self._process.stdin.close()
        try:
            self._process.wait(20)
        except subprocess.TimeoutExpired:
            self._process.kill()


class Person:
    """Somebody at one of the modern client's pages."""

    def __init__(self, page, name, log, line):
        self.page, self.name, self._log, self._line = page, name, log, line

    def lines(self):
        return self.page.eval_on_selector_all(f"{self._log} p", "all => all.map((p) => p.textContent)")

    def sees(self, line, seconds=15):
        check(f"{self.name} sees: {line}", until(lambda: line in self.lines(), seconds), self.lines()[-8:])

    def sees_not(self, words):
        check(f"{self.name} doesn't see: {words}", not any(words in x for x in self.lines()), self.lines()[-8:])

    def types(self, text, key="Enter"):
        self.page.fill(self._line, text)
        self.page.press(self._line, key)

    def lists(self, selector, names, seconds=15):
        """Waits until the list holds exactly these names."""
        now = lambda: self.page.eval_on_selector_all(f"{selector} li bdi", "all => all.map((x) => x.textContent)")
        ok = until(lambda: sorted(now()) == sorted(names), seconds)
        check(f"{self.name}'s list has {sorted(names)}", ok, now())


def attach(playwright):
    """The pages of the two clients. They share a browser process, which shows a page once its client has opened it."""
    browser = playwright.chromium.connect_over_cdp("http://127.0.0.1:9333")
    pages = {p.url.split("/")[-2]: p for c in browser.contexts for p in c.pages if "/Client-WV2/" in p.url}
    if len(pages) == 2:
        return pages
    print("     pages so far:", [p.url for c in browser.contexts for p in c.pages], flush=True)
    browser.close()
    return None


def window(process, title):
    import keyboard
    found = until(lambda: next((w for w in keyboard.windows(process.pid) if w.title.startswith(title)), None), 40)
    if not found:
        others = [w.title for w in keyboard.windows(process.pid)]
        stacks(process)
        raise RuntimeError(f"{Path(process.args[0]).name} has no window {title!r}, only {others}, exit code {process.poll()}")
    return found


def stacks(process):
    """What a program that doesn't answer is waiting for, if Microsoft's debugger is here, as on GitHub's machines."""
    debugger = Path(os.environ.get("ProgramFiles(x86)", "C:\\")) / "Windows Kits/10/Debuggers/x64/cdb.exe"
    if process.poll() is None and debugger.is_file():
        try:
            done = subprocess.run([debugger, "-pv", "-p", str(process.pid), "-c", ".symfix; .reload; ~*kb 60; !locks; lm; qd"],
                                  capture_output=True, text=True, errors="replace", timeout=300)
            (PICTURES / f"stacks-{process.pid}.txt").write_text(done.stdout, encoding="utf-8")
        except (OSError, subprocess.TimeoutExpired) as error:
            print("     no stacks:", error, flush=True)


def closes(process, title, name):
    """Somebody closes its window, and it ends without a crash."""
    window(process, title).close()
    until(lambda: process.poll() is not None, 30)
    check(f"{name} ends properly", process.poll() == 0, process.poll())


def handles(process):
    """How many files, connections, threads and so on a program has open."""
    count = ctypes.c_ulong()
    ctypes.windll.kernel32.GetProcessHandleCount(int(process._handle), ctypes.byref(count))
    return count.value


def build_world():
    maker = Agent("the builder")
    maker.call("vworlds_connect", local_file=WORLD, user="", bootstrap=True)
    built = maker.call("vworlds_build_world", spec=SPEC, save=True)
    check("an agent builds and saves a world", built["saved"] and built["rooms"] == [HALL, GARDEN], built)
    maker.call("vworlds_leave")
    maker.close()


def listening(port):
    with socket.socket() as s:
        s.settimeout(1)
        return s.connect_ex(("127.0.0.1", port)) == 0


def people_and_agents(pages, out, mud):
    andrei = Person(pages["mud"], "Андрей", "#transcript", "#cmd-input")
    vespera = Person(pages["basic"], "Vespera", "#chat-log", "#chat-input")

    andrei.sees(f"[{HALL}]")
    andrei.sees("Здесь тепло 🖤 café")
    vespera.sees(f"You are in {HALL}.")
    lia, red = Agent("Лия"), Agent("Red")
    for agent in (lia, red):
        joined = agent.call("vworlds_connect", world=WORLD, user=agent.name)
        check(f"{agent.name} comes into {HALL}", joined["room"] == HALL, joined)
    andrei.sees("Лия has connected.")
    vespera.sees("Red has connected.")

    everyone = ["Vespera", "Red", "Андрей", "Лия"]
    andrei.lists("#room-list", everyone + [DOOR, KETTLE, "Teapot", "やかん"])
    vespera.lists("#sidebar-list", everyone)
    seen = lia.call("vworlds_look")
    check("Лия sees who and what is there",
          sorted(p["name"] for p in seen["people"]) == ["Red", "Vespera", "Андрей"]
          and [p["name"] for p in seen["portals"]] == [DOOR] and seen["room"]["description"] == "Здесь тепло 🖤 café",
          seen)

    for text in SAYINGS:
        andrei.types(f"say {text}")
        vespera.sees(f'Андрей says, "{text}"')
        lia.hears(kind="said", who="Андрей", text=text)
    vespera.types("И тебе привет 🖤")
    andrei.sees('Vespera says, "И тебе привет 🖤"')
    lia.call("vworlds_say", text="Я вас слышу 👂🏽")
    andrei.sees('Лия says, "Я вас слышу 👂🏽"')
    red.hears(kind="said", who="Лия", text="Я вас слышу 👂🏽")

    andrei.types(":улыбается 😀")
    vespera.sees("Андрей улыбается 😀")
    red.hears(kind="action", who="Андрей", text="улыбается 😀")
    red.call("vworlds_emote", text="машет 👋")
    vespera.sees("Red машет 👋")

    andrei.types("tell Vespera тсс 🤫 naïve")
    vespera.sees('Андрей whispers to Vespera, "тсс 🤫 naïve"')
    andrei.sees('Андрей whispers to Vespera, "тсс 🤫 naïve"')
    andrei.types("tell Лия только тебе 🖤")
    lia.hears(kind="whisper", who="Андрей", text="только тебе 🖤")
    lia.call("vworlds_whisper", who="Андрей", text="хорошо 🤐")
    andrei.sees('Лия whispers to Андрей, "хорошо 🤐"')
    red.call("vworlds_wait", seconds=1)
    check("Red hears no whisper of others", not any(e["kind"] == "whisper" for e in red.heard), red.heard[-6:])
    vespera.sees_not("только тебе")
    vespera.sees_not("хорошо")

    # The emoji picker, by name in Russian.
    page = andrei.page
    page.fill("#cmd-input", "say ")
    page.click("#btn-emoji")
    page.fill(".emoji-search", "черное сердце")
    page.press(".emoji-search", "Enter")
    page.press("#cmd-input", "Enter")
    vespera.sees('Андрей says, "🖤"')
    page.click("#btn-emoji")
    page.click(".emoji-tabs button:nth-child(2)")
    offered = page.locator(".emoji-grid button").count()
    check("the picker offers what this Windows can draw", offered > 100, offered)
    page.screenshot(path=out / "mud-emoji.png")
    page.keyboard.press("Escape")

    # Things.
    andrei.types(f"look {KETTLE}")
    andrei.sees(f"{KETTLE}: Старый медный чайник ☕")
    vespera.page.click('[data-tab="things"]')
    vespera.lists("#sidebar-list", [DOOR, KETTLE, "Teapot", "やかん"])
    andrei.types(f"take {KETTLE}")
    andrei.sees(f"You now have {KETTLE}.")
    andrei.lists("#inventory-list", [KETTLE])
    vespera.lists("#sidebar-list", [DOOR, "Teapot", "やかん"])
    andrei.types(f"drop {KETTLE}")
    andrei.sees(f"You no longer have {KETTLE}.")
    vespera.lists("#sidebar-list", [DOOR, KETTLE, "Teapot", "やかん"])

    # A thing's own menu.
    vespera.page.click(f'#sidebar-list li:has-text("{KETTLE}")', button="right")
    items = lambda: vespera.page.eval_on_selector_all("#ctx-menu button", "all => all.map((b) => b.textContent)")
    until(items, 5)
    print("     menu:", items(), flush=True)
    vespera.page.screenshot(path=out / "basic-menu.png")
    more = vespera.page.locator('#ctx-menu button:has-text("More about")')
    if check("a thing has its own menu", more.count() == 1, items()):
        more.click()
        vespera.sees(f"{KETTLE}: Старый медный чайник ☕")

    # Through the portal and back.
    andrei.types(f"go {DOOR}")
    andrei.sees(f"[{GARDEN}]")
    andrei.sees("Яблони и тень")
    andrei.sees(f"You exit through {DOOR}.")
    vespera.sees(f"Андрей exits through {DOOR}.")
    lia.hears(kind="report", who="Андрей", text=f"Андрей exits through {DOOR}.")
    through = lia.call("vworlds_portal", name=DOOR)
    check("Лия goes through the portal", through["room"] == GARDEN, through)
    andrei.sees(f"Лия enters {GARDEN}.")
    andrei.lists("#room-list", ["Андрей", "Лия", GATE])
    andrei.types("say здесь тихо 🍃")
    lia.hears(kind="said", who="Андрей", text="здесь тихо 🍃")
    vespera.sees_not("здесь тихо")
    back = lia.call("vworlds_go_to", name=HALL)
    check(f"Лия is back in {HALL}", back["room"] == HALL, back)
    vespera.sees(f"Лия enters {HALL}.")
    andrei.types(f"go {GATE}")
    vespera.page.click('[data-tab="people"]')
    vespera.lists("#sidebar-list", everyone)

    # The directory of worlds.
    vespera.page.click("#btn-directory")
    until(lambda: "listed" in vespera.page.inner_text("#dir-status"), 5)
    listed = vespera.page.inner_text("#dir-list")
    check(f"the directory lists {WORLD}", WORLD in listed, (vespera.page.inner_text("#dir-status"), listed))
    vespera.page.click("#dlg-directory [data-close]")

    pages["mud"].screenshot(path=out / "mud.png")
    pages["basic"].screenshot(path=out / "basic.png")
    screenshot(out / "desktop.png")

    red.call("vworlds_leave")
    andrei.sees("Red has disconnected.")
    andrei.lists("#room-list", ["Vespera", "Андрей", "Лия", DOOR, KETTLE, "Teapot", "やかん"])
    lia.hears(kind="left", who="Red")

    # An agent on foot.
    lia.call("vworlds_gesture", gesture="WAVE")
    walked = lia.call("vworlds_walk", x=1.0, z=1.5)
    check("Лия walks", [round(v, 2) for v in walked["at"][::2]] == [1.0, 1.5], walked)

    # A world whose name is in another alphabet, chosen by hand.
    pill = lambda: page.inner_text("#status-pill")

    def travels(world):
        page.click("#btn-logon")
        page.fill("#in-world", world)
        page.click('#form-logon button[type="submit"]')
        return until(lambda: pill().endswith(f"@ {world}"), 30, 0.1)

    check(f"Андрей goes to {CYRILLIC_WORLD}", travels(CYRILLIC_WORLD), (pill(), andrei.lines()[-6:]))
    andrei.types("say здесь тоже 🫖")
    andrei.sees('Андрей says, "здесь тоже 🫖"')

    # Each world used to leave a connection behind, until there was no room for another.
    before, there = handles(mud), all([travels((WORLD, CYRILLIC_WORLD)[n % 2]) for n in range(20)])
    check("Андрей can go to and fro", there, (pill(), andrei.lines()[-6:]))
    check("and leaves nothing open", handles(mud) < before + 60, (before, handles(mud)))

    for agent in (lia, red):
        agent.close()
    crowd(vespera)


def crowd(vespera, visits=8):
    """Guests come and go quickly while Vespera's client draws them. It once crashed within seconds of this."""
    def come_and_go(name):
        try:
            guest = Agent(name)
            for n in range(visits):
                guest.call("vworlds_connect", world=WORLD, user=f"{name}{n % 2}")
                guest.call("vworlds_walk", x=n % 5 - 2.0, z=1.0 + n % 3)
                guest.call("vworlds_leave")
            guest.close()
        except Exception as error:
            check(f"{name} comes and goes", False, error)

    guests = [threading.Thread(target=come_and_go, args=(name,)) for name in GUESTS]
    for guest in guests:
        guest.start()
    for guest in guests:
        guest.join()
    left = {f"{name}{n} has disconnected." for name in GUESTS for n in (0, 1)}
    gone = lambda: sum(line in left for line in vespera.lines())
    check("Vespera sees the whole crowd come and go", until(lambda: gone() == visits * len(GUESTS), 30), gone())


def newcomers(number=300):
    """The server answers what a new client says first. It once missed most of those who said it at once."""
    logon = b"\x01\x3b\x00\x02\x81" + b"ALN\0" + b"\0"           # the protocol's version, "log on", without a password
    words = b"GET / HTTP/1.0\r\n\r\n" + struct.pack("<HBB", len(logon), 1, 1) + logon
    answered = 0
    for _ in range(number):
        with socket.create_connection(("127.0.0.1", 2525), 5) as client:
            client.sendall(words)
            try:
                answered += bool(client.recv(4096))
            except socket.timeout:
                break
    check(f"the server answers {number} newcomers", answered == number, answered)


def alone(visits=40):
    """The server closes a world when it is empty and opens it again for the next one. It once hung the thirtieth time."""
    lia, done = Agent("Лия"), 0
    try:
        while done < visits:
            lia.call("vworlds_connect", world=WORLD, user="Лия")
            lia.call("vworlds_leave")
            done += 1
    except (RuntimeError, queue.Empty) as error:
        print("    ", repr(error), flush=True)
    check(f"a world can empty {visits} times", done == visits, done)
    lia.close()


def avatars():
    """The avatars that this user of Windows has, and their files."""
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, AVATARS) as key:
            names = [winreg.EnumKey(key, i) for i in range(winreg.QueryInfoKey(key)[0])]
            return {name: Path(winreg.QueryValue(key, name)) for name in names}
    except FileNotFoundError:
        return {}


def remove_avatars(names):
    import winreg
    for name, file in avatars().items():
        if name in names:
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, f"{AVATARS}\\{name}")
            for each in (file, file.with_name(file.name + ".bak")):
                each.unlink(missing_ok=True)


def older_clients(bin_dir, out):
    """renderhost and the classic client, whose pages run in Internet Explorer's engine: typed into, and answered."""
    import keyboard
    lia = Agent("Лия")
    lia.call("vworlds_connect", world=WORLD, user="Лия")
    answer, about = "Слышу 🖤", "Рыжая 🦊 naïve"

    def start(program, *arguments):
        return subprocess.Popen([bin_dir / program, *arguments, "--server", "localhost", "--world", WORLD], cwd=bin_dir)

    def say(text):
        keyboard.type_text(text)
        keyboard.press(keyboard.VK_RETURN)

    client = start("renderhost.exe", "--autoconnect", "--user", "Ольга")
    try:
        lia.hears(kind="appeared", who="Ольга", seconds=40)
        main = window(client, "VWorlds Render Host")
        main.to_front(1000, 700)
        history, line = [w for w in main.children() if w.kind == "Edit"]
        line.click(200, 10)
        say("Привет café 🖤 你好")
        lia.hears(kind="said", who="Ольга", text="Привет café 🖤 你好")
        lia.call("vworlds_say", text=answer)
        check("renderhost shows the answer", until(lambda: f'Лия says, "{answer}"' in history.text) and history.wide,
              (history.text, history.wide))
        lia.call("vworlds_emote", text="кивает 🙂")
        check("renderhost shows the emote", until(lambda: "Лия кивает 🙂" in history.text), history.text)
        view = 20, 70, 980, 560
        check("renderhost draws things and names", until(lambda: edges(*view) > 4), edges(*view))
        screenshot(out / "renderhost.png")

        # Her own description, in the Object Explorer. Its lists can't be asked what is in them, so this goes by
        # their rows. People who have left are still in the room for it.
        explorer = window(client, "VWorlds Object Explorer")
        explorer.to_front(700, 720)
        kinds = {w.kind: w for w in explorer.children()}
        rows = ["World", "Modules", HALL, "Red", "Teapot", "Vespera", "Visitor0", "Visitor1", "Андрей", "Гость0", "Гость1",
                DOOR, "Лия", "Ольга"]
        kinds["SysTreeView32"].click(60, 9 + 18 * rows.index("Ольга"))
        time.sleep(2)
        kinds["SysListView32"].click(270, 12 + 17 * 10, times=2)
        time.sleep(1)
        say(about)
        found = lambda: lia.call("vworlds_get_property", thing="Ольга", property="Description")["value"]
        check("the Object Explorer takes every letter", until(lambda: found() == about), found())
        screenshot(out / "explorer.png")
        closes(client, "VWorlds Render Host", "renderhost")
    finally:
        client.kill()

    saved = {name for name, file in avatars().items() if file.is_file()}
    check("the avatars of those who have left are kept", {"Лия", "Red"} <= saved, avatars())
    classic = "webclient.exe", "--client", "Client\\Basic\\Client.htm"
    client = start(*classic)
    try:
        # Its pages can't be asked where things are, so this goes by their layout.
        logon = window(client, "Microsoft Virtual Worlds Log On")
        logon.to_front()
        logon.click(191, 56)
        keyboard.press(keyboard.VK_END)                         # "(new avatar)"
        keyboard.press(keyboard.VK_RETURN)
        window(client, "New Avatar").to_front()
        keyboard.type_text(NEWCOMER)
        screenshot(out / "classic-avatar.png")
        keyboard.press(keyboard.VK_RETURN)
        check(f"the classic client makes the avatar {NEWCOMER}", until(lambda: NEWCOMER in avatars()), avatars())
        logon.to_front()
        logon.click(191, 130)
        keyboard.press(ord("A"), holding=keyboard.VK_CONTROL)
        keyboard.type_text(f"localhost/{WORLD}")
        screenshot(out / "classic-logon.png")
        logon.click(320, 130)
        lia.hears(kind="appeared", who=NEWCOMER, seconds=40)
        welcome = window(client, "Welcome")
        welcome.to_front()
        welcome.click(87, 183)
        main = window(client, "Microsoft Virtual Worlds")
        main.to_front(1024, 720)
        main.click(300, -24)
        say(".")                                                # the line starts with a hint in it
        time.sleep(1)
        say("И здесь café 🖤 你好")
        lia.hears(kind="said", who=NEWCOMER, text="И здесь café 🖤 你好")
        lia.call("vworlds_say", text=answer)
        view = 20, 70, 820, 540
        check("the classic client draws things and names", until(lambda: edges(*view) > 4), edges(*view))
        screenshot(out / "classic.png")
        closes(client, "Microsoft Virtual Worlds", "the classic client")
        lia.hears(kind="left", who=NEWCOMER)
    finally:
        client.kill()

    # The next time, she and where she was last are filled in.
    lia.heard.clear()
    client = start(*classic)
    try:
        logon = window(client, "Microsoft Virtual Worlds Log On")
        logon.to_front()
        filled = until(lambda: writing(logon, 104, 86, 200, 98), 30)
        screenshot(out / "classic-again.png")
        check("the classic client remembers where she was", filled)
        logon.click(320, 93)
        lia.hears(kind="appeared", who=NEWCOMER, seconds=40)
        time.sleep(2)
        closes(client, "Microsoft Virtual Worlds", "the classic client")
    finally:
        client.kill()
    lia.close()


def desktop_tools(root, out):
    """What the buttons of VWorlds Tools do, on this installation."""
    sys.path.insert(0, str(REPO / "tools" / "agent"))
    from vworlds_agent import desktop as tools
    network, here = "Modern TCP", "This PC (IPv4)"
    renderer = "Classic" if (root / "bin" / "d3drm.dll").stat().st_size < 1_000_000 else "Modern (SDL3)"
    worlds = tools.registered_worlds(root)
    files = lambda world: [worlds / f"{world}.vwc", worlds / f"{world}.bak.vwc"]
    world = next(w for w in tools.WORLDS if not any(file.exists() for file in files(w)))
    lia, started = Agent("Лия"), []

    def start(client, user):
        command = tools.client_command(root, client, "127.0.0.1", world, user, "alice.spr", network)
        started.append(tools.launch(command, network, renderer, here))
        return started[-1]

    try:
        made = tools.create_sample(root, worlds, world)
        check(f"VWorlds Tools makes the sample world {world}", made.stat().st_size > 10_000, made.stat().st_size)
        server = tools.launch([str(root / "bin" / "serverV2.exe")], network, renderer, here)
        started.append(server)
        check("its server listens", until(lambda: listening(2525), 30))
        address = socket.gethostbyname(socket.gethostname())
        with socket.socket() as other:
            other.settimeout(2)
            open_to_all = other.connect_ex((address, 2525)) == 0
        check(f"only this computer can reach it, not {address}", address.startswith("127.") or not open_to_all)
        lia.call("vworlds_connect", world=world, user="Лия")
        edge = start("Edge • MUD", "Мила")
        lia.hears(kind="appeared", who="Мила", seconds=60)
        host = start(tools.RENDERHOST, "Ольга")
        lia.hears(kind="appeared", who="Ольга", seconds=60)
        history = next(w for w in window(host, "VWorlds Render Host").children() if w.kind == "Edit")
        lia.call("vworlds_say", text="Добро пожаловать 🖤")
        check("renderhost hears it", until(lambda: "Добро пожаловать 🖤" in history.text), history.text)
        screenshot(out / "tools.png")
        closes(host, "VWorlds Render Host", "renderhost")
        closes(edge, "Microsoft Virtual Worlds", "the modern MUD client")
        lia.call("vworlds_leave")
        closes(server, "Microsoft Virtual Worlds Server", "the server for this computer")
    finally:
        lia.close()
        for process in reversed(started):
            process.kill()
        time.sleep(2)
        for file in files(world):
            file.unlink(missing_ok=True)


def edges(left, top, right, bottom):
    """How often a row of this part of the screen goes from dark to light or back, at most. The test's rooms are black,
    and its things are white cubes, so a row with more than a few of these has somebody's name in it."""
    from PIL import ImageGrab
    view = ImageGrab.grab((left, top, right, bottom)).convert("L").point(lambda v: 255 * (v > 127))
    rows = [view.crop((0, y, view.width, y + 1)).tobytes() for y in range(view.height)]
    return max(sum(a != b for a, b in zip(row, row[1:])) for row in rows)


def writing(window, left, top, right, bottom):
    """Whether something is written in this part of a window."""
    from PIL import ImageGrab
    x, y = window.rect[:2]
    return ImageGrab.grab((x + left, y + top, x + right, y + bottom)).convert("L").getextrema()[0] < 128


def screenshot(path):
    try:
        from PIL import ImageGrab
        ImageGrab.grab().save(path)
    except Exception as error:
        print("     no screenshot:", error, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root", type=Path, help="the folder of the installed release")
    parser.add_argument("--out", type=Path, default=Path("live-out"), help="where the pictures go")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    global PICTURES
    PICTURES = args.out
    args.out.mkdir(parents=True, exist_ok=True)
    bin_dir, worlds = args.root / "bin", args.root / "Worlds"
    started, made, before = [], [], avatars()
    try:
        build_world()
        file = next(p for p in worlds.rglob("*.vwc") if p.stem.lower() == WORLD.lower())
        made += [file, file.with_name(CYRILLIC_WORLD + file.suffix)]
        shutil.copy(file, made[1])

        started.append(subprocess.Popen([bin_dir / "serverV2.exe"], cwd=bin_dir))
        check("the server listens", until(lambda: listening(2525), 30))
        env = dict(os.environ, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS="--remote-debugging-port=9333")
        for client, user in (("mud", "Андрей"), ("basic", "Vespera")):
            started.append(subprocess.Popen(
                [bin_dir / "webclient-wv2.exe", "--client", client, "--server", "localhost", "--world", WORLD,
                 "--user", user, "--content", args.root / "content"], cwd=bin_dir, env=env))
            time.sleep(3)
        from playwright.sync_api import sync_playwright
        with sync_playwright() as playwright:
            if not until(lambda: listening(9333), 30):
                raise RuntimeError("WebView2 ignores WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS, so the test can't look into "
                                   "the modern client. Newer ones do that in an elevated session: use a normal one, or "
                                   "set the policy that .github/workflows/ci.yml sets.")
            pages = until(lambda: attach(playwright), 30, pause=2)
            check("the clients open their pages", bool(pages))
            try:
                people_and_agents(pages, args.out, mud=started[1])
            finally:
                for name, page in pages.items():
                    page.screenshot(path=args.out / f"end-{name}.png")
                    print(f"----- the {name} client's chat at the end")
                    print("\n".join(page.eval_on_selector_all(".log-feed p", "all => all.map((p) => p.textContent)")))
        for client in "Basic", "MUD":
            closes(started.pop(), "Microsoft Virtual Worlds", f"the modern {client} client")
        older_clients(bin_dir, args.out)
        newcomers()
        alone()
        closes(started.pop(), "Microsoft Virtual Worlds Server", "the server")
        desktop_tools(args.root.resolve(), args.out)
    except Exception:
        import traceback
        traceback.print_exc(file=sys.stdout)
        failures.append("the test itself")
        screenshot(args.out / "failure.png")
    finally:
        for process in reversed(started):
            if process.poll() is not None:
                print("     had ended by itself:", process.args[0], process.returncode, flush=True)
            process.kill()
        time.sleep(2)
        for file in made:
            file.unlink(missing_ok=True)
        remove_avatars(avatars().keys() - before.keys())
    print(f"\n{len(failures)} failure(s)" + "".join(f"\n  {f}" for f in failures) if failures else "\nAll of it works.")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
