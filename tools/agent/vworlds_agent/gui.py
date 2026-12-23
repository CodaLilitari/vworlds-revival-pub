"""VWorlds desktop tools. Uses the same mesh and sprite generators as the agent bridge."""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
import math
from pathlib import Path
import tkinter as tk
from tkinter import colorchooser, filedialog, font, messagebox, ttk

from . import desktop as ops, xmesh


INK = "#162d45"
ACCENT = "#005c61"
PAPER = "#f7f9fc"
MUTED = "#465d70"
SKY = "#142942"


def configure_theme(root):
    style = ttk.Style(root)
    style.theme_use("clam")
    family = font.nametofont("TkDefaultFont").actual("family")
    style.configure(".", background=PAPER, foreground=INK, font=(family, 10))
    style.configure("TEntry", padding=5)
    style.configure("TCombobox", padding=5)
    style.map("TCombobox", fieldbackground=[("readonly", "white")])
    style.configure("TButton", background="#e2ebef", padding=(12, 6))
    style.configure("Primary.TButton", background=ACCENT, foreground="white", font=(family, 10, "bold"))
    style.map("Primary.TButton", background=[("disabled", "#637785"), ("active", "#007178")],
              foreground=[("disabled", "#ffffff")])
    style.configure("Title.TLabel", font=(family, 16, "bold"), foreground="white", background=SKY)
    style.configure("Heading.TLabel", font=(family, 11, "bold"))
    style.configure("Hint.TLabel", foreground=MUTED)
    style.configure("Status.TEntry", foreground=ACCENT, font=(family, 10, "bold"),
                    borderwidth=0, padding=(4, 5))
    style.map("Status.TEntry", fieldbackground=[("readonly", "#e3f1f0")])
    style.configure("TNotebook", background=SKY, borderwidth=0, tabmargins=0)
    style.configure("TNotebook.Tab", padding=(20, 9), font=(family, 10, "bold"))
    style.map("TNotebook.Tab", background=[("selected", PAPER), ("!selected", SKY)],
              padding=[("selected", (20, 9))],
              foreground=[("selected", ACCENT), ("!selected", "white")])


def field(parent, row, label, variable, choices=None, editable=False):
    parent.columnconfigure(1, weight=1)
    ttk.Label(parent, text=label).grid(row=row, column=0, padx=(0, 12), pady=5, sticky="w")
    if choices is None:
        widget = ttk.Entry(parent, textvariable=variable, width=19)
    else:
        widget = ttk.Combobox(parent, textvariable=variable, values=tuple(choices), width=19,
                              state="normal" if editable else "readonly")
    widget.grid(row=row, column=1, pady=5, sticky="ew")
    return widget


def directory(parent, label, path):
    line = ttk.Frame(parent)
    line.pack(fill="x", pady=(0, 10))
    field(line, 0, label, path)

    def choose():
        folder = filedialog.askdirectory(parent=line, title=label, initialdir=path.get() or None,
                                         mustexist=True)
        if folder:
            path.set(folder)

    ttk.Button(line, text="Browse…", command=choose).grid(row=0, column=2, padx=(8, 0))


class Page(ttk.Frame):
    def __init__(self, book, title, description):
        super().__init__(book, padding=(20, 11))
        book.add(self, text=title)
        ttk.Label(self, text=description, style="Hint.TLabel", wraplength=690).pack(
            anchor="w", pady=(0, 7))
        self.status = tk.StringVar(self)
        self.result = ttk.Entry(self, textvariable=self.status, style="Status.TEntry", state="readonly")
        self.result.pack(side="bottom", fill="x", pady=(7, 0))
        self.status.trace_add("write", lambda *_: self.result.xview_moveto(0))
        self.actions = ttk.Frame(self)
        self.actions.pack(side="bottom", fill="x")
        self.workers = ThreadPoolExecutor(max_workers=1)
        self.timers = set()

    def schedule(self, delay, callback):
        def fire():
            self.timers.discard(timer)
            callback()
        timer = self.after(delay, fire)
        self.timers.add(timer)

    def destroy(self):
        for timer in self.timers:
            self.after_cancel(timer)
        self.workers.shutdown(wait=False)
        super().destroy()

    def error(self, exc):
        self.status.set(str(exc).splitlines()[0])
        messagebox.showerror("VWorlds Tools", str(exc), parent=self)

    def run_task(self, buttons, work, done):
        """Poll from Tk's thread. Workers never access widgets."""
        for button in buttons:
            button.state(["disabled"])
        task = self.workers.submit(work)

        def poll():
            if not task.done():
                self.schedule(70, poll)
                return
            for button in buttons:
                button.state(["!disabled"])
            try:
                done(task.result())
            except Exception as exc:
                self.error(exc)

        self.schedule(70, poll)

    def columns(self):
        body = ttk.Frame(self)
        body.pack(fill="both", expand=True, pady=(0, 12))
        left = ttk.Frame(body)
        right = ttk.Frame(body)
        left.pack(side="left", fill="both", expand=True)
        right.pack(side="left", fill="both", padx=(24, 0), expand=True)
        return left, right


class Session(Page):
    def __init__(self, book, folder):
        super().__init__(book, "Play & host",
                         "Use an installed VWorlds release. For a new local session, create a sample "
                         "once, start the server and then open a client. For an existing server, open the client directly.")
        self.path = tk.StringVar(self, str(folder) if (folder / "bin").is_dir() else "")
        directory(self, "Release folder", self.path)
        self.network = tk.StringVar(self, next(iter(ops.NETWORKS)))
        self.renderer = tk.StringVar(self, next(iter(ops.RENDERERS)))
        self.world = tk.StringVar(self, ops.WORLDS[0])
        self.client = tk.StringVar(self, ops.CLIENTS[0])
        self.host = tk.StringVar(self, "localhost")
        self.user = tk.StringVar(self, "Explorer")
        self.sprite = tk.StringVar(self, "alice.spr")
        self.binding = tk.StringVar(self, next(iter(ops.BINDINGS)))
        self.legacy_bind = tk.StringVar(self, "All interfaces")
        self.server = None
        left, right = self.columns()
        ttk.Label(left, text="Connection", style="Heading.TLabel").grid(row=0, columnspan=2, sticky="w")
        field(left, 1, "Network", self.network, ops.NETWORKS)
        field(left, 2, "Join host", self.host)
        field(left, 3, "World", self.world, ops.WORLDS, editable=True)
        self.bind_option = field(left, 4, "Host on", self.legacy_bind, ops.BINDINGS)
        self.network_hint = ttk.Label(left, style="Hint.TLabel", wraplength=315)
        self.network_hint.grid(row=5, columnspan=2, sticky="nw", pady=(6, 0))
        ttk.Label(right, text="Client", style="Heading.TLabel").grid(row=0, columnspan=2, sticky="w")
        field(right, 1, "Interface", self.client, ops.CLIENTS)
        field(right, 2, "User", self.user)
        field(right, 3, "Renderer", self.renderer, ops.RENDERERS)
        self.sprite_input = field(right, 4, "Sprite", self.sprite, ("alice.spr", "bob.spr", "default.spr"),
                                  editable=True)
        self.client_hint = ttk.Label(right, style="Hint.TLabel", wraplength=315)
        self.client_hint.grid(row=5, columnspan=2, sticky="w", pady=(6, 0))
        self.client.trace_add("write", self.hints)
        self.network.trace_add("write", self.hints)
        self.hints()
        self.sample = ttk.Button(self.actions, text="Create sample…", command=self.create)
        self.sample.pack(side="left")
        self.host_button = ttk.Button(self.actions, text="Start local server", command=lambda: self.start(True))
        self.host_button.pack(side="left", padx=8)
        self.open_button = ttk.Button(self.actions, text="Open client", style="Primary.TButton",
                                      command=lambda: self.start(False))
        self.open_button.pack(side="right")
        self.status.set("The server runs independently. Close it in its own window when finished.")

    def hints(self, *_):
        modern = ops.NETWORKS[self.network.get()] == "modern"
        self.bind_option.configure(textvariable=self.binding if modern else self.legacy_bind,
                                   state="readonly" if modern and not self.server else "disabled")
        self.network_hint.configure(text=(
            "Choose This PC to limit the new TCP listener to loopback. Use localhost to join it."
            if modern else "Legacy TCP listens on all IPv4 interfaces. Switch to Modern TCP for a local-only listener.")
            + "\n\nSettings apply to new processes. Use trusted networks.")
        is_renderhost = self.client.get() == ops.RENDERHOST
        self.sprite_input.configure(state="normal" if is_renderhost else "disabled")
        self.client_hint.configure(text=("Select a sprite or type its .spr file name." if is_renderhost
                                         else "The sprite field is for RenderHost only.")
                                   + "\nModern rendering needs the SDL3 build.")

    def release(self):
        path = Path(self.path.get().strip())
        if not path.is_absolute() or not (path / "bin").is_dir():
            raise ValueError("Select the full release folder containing bin, content and scripts. "
                             "The asset editors also work without an installation.")
        return path

    def create(self):
        try:
            root = self.release()
            world = self.world.get().strip()
            if world not in ops.WORLDS:
                raise ValueError("Select one of the six samples from the World list.")
            worlds = ops.registered_worlds(root)
            _, target = ops.sample_command(root, worlds, world)
            if not messagebox.askokcancel("Create local sample",
                    f"Create and register a local world using the installed {world} sample script?\n\n"
                    f"{target}\n\nExisting checkpoints are skipped.", parent=self):
                return
            self.status.set(f"Creating {world}…")
            self.run_task([self.sample, self.host_button, self.open_button],
                          lambda: ops.create_sample(root, worlds, world),
                          lambda result: self.status.set(f"Created {result}. Start the server to use it."))
        except (OSError, ValueError) as exc:
            self.error(exc)

    def start(self, server):
        try:
            root = self.release()
            mode = self.network.get()
            binding = self.bind_option.get()
            if server:
                args = [str(root / "bin/serverV2.exe")]
            else:
                host = self.host.get().strip()
                if host.lower() == "localhost" and self.server and self.server_bind != "any":
                    host = self.server_bind
                args = ops.client_command(root, self.client.get(), host, self.world.get(),
                                          self.user.get(), self.sprite.get(), mode)
            process = ops.launch(args, mode, self.renderer.get(), binding)
            if server:
                self.server = process
                self.server_bind = ops.BINDINGS[binding]
                self.host_button.configure(text=f"Server • {mode} • {binding}", state="disabled")
                self.bind_option.state(["disabled"])
                self.sample.state(["disabled"])
            name = Path(args[0]).name
            self.status.set(f"Started {name} with {mode}. Check its window for connection status.")

            def watch():
                code = process.poll()
                if code is None:
                    self.schedule(800, watch)
                    return
                if server:
                    self.server = None
                    self.host_button.configure(text="Start local server", state="normal")
                    self.sample.state(["!disabled"])
                    self.hints()
                if code or server:
                    self.status.set(f"{name} exited with code {code}." +
                                    (" Check the installed package and COM registration." if code else ""))

            self.schedule(800, watch)
        except (OSError, ValueError) as exc:
            self.error(exc)


class Exporter(Page):
    def __init__(self, book, title, description, default):
        super().__init__(book, title, description)
        self.folder = tk.StringVar(self)
        self.name = tk.StringVar(self, default)
        directory(self, "Output folder", self.folder)
        field(self.actions, 0, "File name", self.name)
        self.export = ttk.Button(self.actions, text="Export files", style="Primary.TButton",
                                 command=self.save)
        self.export.grid(row=0, column=2, padx=(16, 0))
        self.status.set("Choose a folder and a name without an extension. Existing files are preserved.")

    def save(self):
        try:
            folder = Path(self.folder.get().strip())
            name = self.name.get().strip()
            options = self.options()
            work = self.writer
            self.status.set("Exporting…")
            self.run_task([self.export], lambda: work(folder, name, *options), self.saved)
        except ValueError as exc:
            self.error(exc)

    def saved(self, files):
        names = ", ".join(p.name for p in files)
        self.status.set(f"Saved {names} in {files[0].parent}")


@lru_cache(maxsize=len(xmesh.BMP_PATTERNS))
def swatch(pattern):
    pixels = xmesh.texture_pixels(pattern, 128, 128)
    return b"P6\n128 128\n255\n" + bytes(channel for p in pixels for channel in p)


class Mesh(Exporter):
    writer = staticmethod(ops.export_mesh)

    def __init__(self, book):
        super().__init__(book, "Mesh builder", "Create a DirectX mesh (.x) and its 128 × 128 texture "
                         "(.bmp). Keep them together. The preview shows geometry and the texture separately.", "arch")
        self.kind = tk.StringVar(self, "arch")
        self.pattern = tk.StringVar(self, "ashlar_stone")
        self.angle = 0.55
        self.mesh = None
        left, right = self.columns()
        field(left, 0, "Shape", self.kind, xmesh.MESH_KINDS)
        field(left, 1, "Texture", self.pattern, xmesh.BMP_PATTERNS)
        self.sizes = ttk.Frame(left)
        self.sizes.grid(row=2, column=0, columnspan=2, sticky="ew")
        self.texture = ttk.Label(left)
        self.texture.grid(row=3, column=0, columnspan=2, sticky="w", pady=(6, 0))
        self.preview = tk.Canvas(right, width=320, height=236, bg=SKY,
                                 highlightthickness=1, takefocus=True, cursor="hand2")
        self.preview.pack(fill="both", expand=True)
        self.info = ttk.Label(right, style="Hint.TLabel", wraplength=335)
        self.info.pack(anchor="w", pady=(8, 0))
        self.preview.bind("<Configure>", self.draw)
        self.preview.bind("<Button-1>", self.begin_drag)
        self.preview.bind("<B1-Motion>", self.drag)
        self.preview.bind("<Left>", lambda event: self.rotate(-0.2))
        self.preview.bind("<Right>", lambda event: self.rotate(0.2))
        self.kind.trace_add("write", self.change_kind)
        self.pattern.trace_add("write", self.change_texture)
        self.change_kind()
        self.change_texture()

    def change_kind(self, *_):
        if self.name.get() in xmesh.MESH_KINDS:
            self.name.set(self.kind.get())
        for item in self.sizes.winfo_children():
            item.destroy()
        self.dims = {}
        for row, (key, default) in enumerate(ops.DIMENSIONS[self.kind.get()].items()):
            var = tk.StringVar(self, str(default))
            self.dims[key] = var
            field(self.sizes, row, key.replace("_", " ").capitalize(), var)
            var.trace_add("write", self.change_size)
        self.change_size()

    def change_texture(self, *_):
        self.image = tk.PhotoImage(master=self, data=swatch(self.pattern.get()), format="ppm").subsample(2)
        self.texture.configure(image=self.image, compound="left", text="   Texture sample")

    def options(self):
        return self.kind.get(), {k: v.get() for k, v in self.dims.items()}, self.pattern.get()

    def change_size(self, *_):
        try:
            kind, dims, _ = self.options()
            self.mesh = ops.make_mesh(kind, dims, "preview.bmp")
            self.info.configure(text=f"{len(self.mesh.vertices)} vertices  •  {len(self.mesh.faces)} faces\n"
                                     "Drag or use the arrow keys to rotate.")
            self.draw()
        except ValueError as exc:
            self.mesh = None
            self.preview.delete("all")
            self.info.configure(text=str(exc))

    def begin_drag(self, event):
        self.last_x = event.x
        self.preview.focus_set()

    def drag(self, event):
        self.rotate((event.x - self.last_x) / 100)
        self.last_x = event.x

    def rotate(self, delta):
        self.angle += delta
        self.draw()

    def draw(self, *_):
        """Orthographic, depth-sorted view of the generated faces, fitted to the canvas."""
        if self.mesh is None:
            return
        canvas = self.preview
        canvas.delete("all")
        w, h = canvas.winfo_width(), canvas.winfo_height()
        if min(w, h) < 10:
            return
        c, s = math.cos(self.angle), math.sin(self.angle)
        cp, sp = math.cos(0.38), math.sin(0.38)

        def project(v):
            x, y, z = v
            x, z = x*c - z*s, x*s + z*c
            return x, -y*cp + z*sp, z*cp + y*sp

        mesh = self.mesh
        points = list(map(project, mesh.vertices))
        px, py, _ = zip(*points)
        cx, cy = (max(px) + min(px)) / 2, (max(py) + min(py)) / 2
        scale = 0.82 * min(w / max(1e-6, max(px) - min(px)), h / max(1e-6, max(py) - min(py)))
        order = sorted(range(len(mesh.faces)),
                       key=lambda fi: sum(points[i][2] for i in mesh.faces[fi]) / len(mesh.faces[fi]))
        for fi in order:
            nx, ny, nz = project(mesh.normals[mesh.face_normals[fi][0]])
            light = abs(-0.42*nx - 0.72*ny + 0.55*nz)
            rgb = (int(22 + light*62), int(98 + light*113), int(123 + light*101))
            coords = [(w/2 + (points[i][0]-cx)*scale, h/2 + (points[i][1]-cy)*scale)
                      for i in mesh.faces[fi]]
            canvas.create_polygon(coords, fill="#%02x%02x%02x" % rgb, outline="#b8f3ed")


class Avatar(Exporter):
    writer = staticmethod(ops.export_avatar)

    def __init__(self, book):
        super().__init__(book, "Avatar maker", "Choose a color swatch to customize the sprite. Export all 27 frames "
                         "as an animated GIF with a thumbnail and .spr file. Avatar file names are saved in lowercase.", "nova")
        self.colors = ops.COLORS.copy()
        self.sheet = tk.BooleanVar(self, True)
        self.frame = tk.StringVar(self, "1")
        left, right = self.columns()
        left.columnconfigure(1, weight=1)
        self.swatches = {}
        for row, key in enumerate(self.colors):
            ttk.Label(left, text=key.title()).grid(row=row, column=0, sticky="w", padx=(0, 12))
            button = tk.Button(left, relief="flat", width=12, cursor="hand2",
                               command=lambda k=key: self.choose_color(k))
            button.grid(row=row, column=1, pady=2, sticky="ew")
            self.swatches[key] = button
        ttk.Button(left, text="Reset colors", command=self.reset).grid(row=len(self.colors), columnspan=2,
                                                                      sticky="ew", pady=(8, 0))
        self.preview = tk.Label(right, bg=SKY, padx=12, borderwidth=0)
        self.preview.pack(fill="both", expand=True)
        controls = ttk.Frame(right)
        controls.pack(fill="x", pady=(4, 0))
        field(controls, 0, "Preview frame", self.frame, range(1, 28))
        self.frame.trace_add("write", self.draw)
        ttk.Checkbutton(right, text="Include a PNG of all 27 frames", variable=self.sheet).pack(anchor="w")
        self.draw()

    def options(self):
        return self.colors.copy(), self.sheet.get()

    def choose_color(self, key):
        color = colorchooser.askcolor(self.colors[key], title=f"Choose {key} color", parent=self)[1]
        if color:
            self.colors[key] = color
            self.draw()

    def reset(self):
        self.colors = ops.COLORS.copy()
        self.draw()

    def draw(self, *_):
        for key, color in self.colors.items():
            red, green, blue = self.winfo_rgb(color)
            ink = "white" if (red*3 + green*6 + blue) < 310000 else "black"
            self.swatches[key].configure(bg=color, fg=ink, text=color.upper())
        data = ops.avatar_frame(int(self.frame.get()) - 1, self.colors)
        self.image = tk.PhotoImage(master=self, data=data, format="gif").zoom(2)
        self.preview.configure(image=self.image)


def build(root, folder):
    configure_theme(root)
    root.title("VWorlds Revival • Tools")
    root.configure(bg=SKY)
    ttk.Label(root, text="VWorlds Revival", style="Title.TLabel", padding=(20, 9)).pack(anchor="w")
    area = ttk.Frame(root)
    area.pack(fill="both", expand=True)
    area.rowconfigure(0, weight=1)
    area.columnconfigure(0, weight=1)
    view = tk.Canvas(area, highlightthickness=0, bg=PAPER)
    view.grid(row=0, column=0, sticky="nsew")
    vertical = ttk.Scrollbar(area, command=view.yview)
    horizontal = ttk.Scrollbar(area, command=view.xview, orient="horizontal")
    view.configure(yscrollcommand=vertical.set, xscrollcommand=horizontal.set)
    book = ttk.Notebook(view)
    pages = Session(book, folder), Mesh(book), Avatar(book)
    book.enable_traversal()
    item = view.create_window((0, 0), anchor="nw", window=book)

    def fit(*_):
        # Keep every control reachable on small screens and at high display scales.
        w, h = view.winfo_width(), view.winfo_height()
        width, height = max(w, book.winfo_reqwidth()), max(h, book.winfo_reqheight())
        view.itemconfigure(item, width=width, height=height)
        view.configure(scrollregion=(0, 0, width, height))
        if width > w:
            horizontal.grid(row=1, column=0, sticky="ew")
        else:
            horizontal.grid_remove()
        if height > h:
            vertical.grid(row=0, column=1, sticky="ns")
        else:
            vertical.grid_remove()

    view.bind("<Configure>", fit)
    book.bind("<Configure>", fit)
    book.bind("<<NotebookTabChanged>>", lambda _event: view.yview_moveto(0))
    root.update_idletasks()
    width = min(max(750, book.winfo_reqwidth() + 28), root.winfo_screenwidth() - 40)
    height = min(book.winfo_reqheight() + 64, root.winfo_screenheight() - 96)
    root.geometry(f"{width}x{height}")
    root.minsize(min(width, 480), min(height, 350))
    return pages


def main(folder, smoke_test=False):
    root = tk.Tk()
    root.withdraw()
    pages = build(root, folder)
    if smoke_test:
        _, mesh, avatar = pages
        if mesh.image.width() != 64 or avatar.image.width() != 256 or not mesh.mesh.faces:
            raise RuntimeError("The asset previews did not load.")
        root.destroy()
        return
    root.deiconify()
    root.mainloop()
