# Registration-free RenderHost on Windows x64

This is an optional build of the regular MFC RenderHost. It hosts VWRenderView,
the Object Explorer tree and the TPList property control. A manifest embedded
in the client maps the V-Worlds COM classes to the adjacent DLLs. No
`regsvr32` or installed V-Worlds path is needed. The normal build remains
available separately.

## Using it with the Lab

RenderHost opens the 3D room and **Object Explorer** together. Select a
room, avatar or object in the tree to read its properties below. The list
updates after a short delay. Close the inspector to get more space. Use
**Object Explorer** in the 3D window's menu to bring it back.

Use the movement buttons or Ctrl + arrows, F6 for the portal between the Lobby
and Gallery, Ctrl + L for chat, then Enter or **Send** to speak. Use the Lab
window to save a copy. Closing the 3D window disconnects Visitor while the
other players can stay in the world.

The Lab path uses Visitor and the local RuntimeCheck world. Its Explorer
supports selection and inspection. It suppresses property editing and legacy
context menus, including module management. Use the Lab designer to change
the sample. Neither portable mode enables DirectSound, a script console,
actor imports or Studio edit mode.

## Build

Use 64-bit Python 3.10+ and a Visual Studio x64 developer prompt with MFC,
ATL, and the Windows SDK including `mt.exe`. Supply matching built x64 SDL3
runtime DLLs, including `objexplr.dll` and the modern TCP `vwsystem.dll`.
The destination must be a **new** directory under an existing folder outside
all source checkouts. For example, from the fork root in PowerShell, with
the developer environment active, run

```powershell
python -I -B tools/portableclient/build.py --bin E:\VWorldsBuild\x64 --out E:\VWTests\client
```

The helper uses the existing IDLs and ODLs for the activation manifest.
It builds the executable and stages the private DLLs, leaving the world and
content directories empty. Only `renderhost.exe` and `objexplr.dll` need
adding to a Lab runtime that already contains the matching seven shared DLLs.
Keep the executable name intact.

## Isolated checks

Use a trusted Lab runtime with the matching DLLs and a scratch folder outside
Git. The second command requires a runtime with the portable Server Manager.

```powershell
$runtime = 'E:\OpenVWorlds Lab\runtime'
$inputs = @('--client', 'E:\VWTests\client', '--runtime', $runtime, '--scratch', 'E:\VWTests')
python -I -B tools/portableclient/check.py @inputs
python -I -B tools/portableclient/check.py @inputs --manager --lab-session --close leave --capture
python -I -B tools/portableclient/check.py @inputs --manager --movement --close leave
python -I -B tools/portableclient/check.py @inputs --manager --movement --viewer --close leave
```

The default check runs the Lab server worker with a separate RenderHost
directory. The second uses the native Server Manager and the hosted inspector.
Change `--close leave` to `--close window` for ordinary disconnect or
`--close heartbeat` to simulate an abandoned session. `--capture` requires
Pillow and records only the client's named windows on the private desktop.

Each check creates a new `vwcheck-*` tree beneath the supplied scratch
folder. The tree retains temporary runtime copies, generated sample content,
process-local hives, logs and any requested captures for diagnosis. The
fixture creates and runs a local world, connects Alice and Bob as independent
peers, and uses RenderHost's real chat input and history to check two-way
delivery. It checks the tree and property controls, tests hosted selection
and navigation, and requires a clean client exit within six seconds.
It never switches to the test desktop.

The last two commands exercise movement on the same two-room sample with
the full RenderHost and the simpler Lab viewer. Use the Lab runtime path
for both `--client` and `--runtime` when testing an integrated build. With
`--viewer`, the viewer comes from `--runtime` and the shared DLLs are still
checked against `--client`. The worker moves Bob to the Gallery so that
one independent observer remains in each room. It verifies both Visitor's
coordinates reported to the observers and the 3D client's coordinate
display. The first forward step must hold for 2.25 seconds. This spans
the native navigator's one-second frame synchronization interval. The
remaining checks cover turning, walking, reversing, centering, crossing
the portal and moving in the new room.

## Launch contract

For Lab integration, run from a prepared `vwcheck-*` session directory.
Use the Lab's private environment, including `VWORLDS_NET_MODE=modern`,
`VWORLDS_NET_BIND=127.0.0.1` and session-local temp paths. Substitute the
actual loopback port for 12345. The sample command launches the two windows.

```powershell
.\renderhost.exe --autoconnect --server 127.0.0.1:12345 --world RuntimeCheck --user Visitor --avatar default.spr --lab-session
```

The parent maintains `heartbeat`, waits for `ready`, removes the preceding
`view-ready` marker and admits one viewer at a time. The client creates
`view-ready` after local module checks, login, chat hookup and renderer/tree
binding. It closes when it sees `leave`, `stop`, a missing heartbeat or a
heartbeat older than 45 seconds. Its settings go into a per-process
`client-<pid>.dat` in the session. Server and Lab storage remain separate.

For a standalone local test, omit `--lab-session`, use the client's own
working directory and provide the matching generated `content` tree. This
mode retains the regular Explorer interface, including editing controls.
It has no hosted toolbar, inspector menu or heartbeat shutdown. The server
must be `127.0.0.1` with an explicit port. Names use ASCII letters, numbers,
hyphen or underscore. An optional avatar takes a base name plus `.spr`.

Use only trusted local worlds, DLLs and assets. Registry redirection, local
launch restrictions and an inspect-only UI do not sandbox arbitrary legacy
objects, scripts, content references or server behavior. These checks do
not establish compatibility with remote hosts or arbitrary archived worlds.
