# VWorlds desktop tools

Open **VWorlds.exe** in a package that includes the standalone launcher. From source, double-click **VWorlds.pyw** or run `python VWorlds.pyw` with Python 3.10+ and Tk 8.6. The two asset editors work offline without COM, a server, Pillow or a build of VWorlds. Press Ctrl+Tab to switch tabs.

## Start a world on this computer

1. Install the matching Windows release, or extract its full portable package and run `install.bat` as administrator once. The game requires its COM components to be registered. The launcher does not register DLLs, install dependencies or request elevation.
2. Under **Play & host**, choose the **Release folder** containing `bin`, `content` and `scripts`. This defaults to the folder next to the launcher when those binaries are present.
3. To try the updated transport on one machine, select **Modern TCP** and leave **Host on** at **This PC (IPv4)**. Leave **Join host** at `localhost`.
4. Pick a **World**. For a fresh installation, use **Create sample** once for Gallery, Home, Landscape, Office, Spuck or DesktopWorld. This runs a bundled Windows VBScript under the architecture matching the installed runtime. It checks the registered paths first and refuses existing checkpoints and backups. When using an existing world, skip creation and select or type the world name.
5. Click **Start local server**. Wait for the server window to finish loading the world. Choose **Edge • Basic**, **Edge • Authoring**, **Edge • MUD**, **RenderHost** or one of the three classic IE clients, then click **Open client**. In Edge Authoring, click **Connect** in the client. Check the client window to confirm sign-in.
6. To add another client, change **User** and click **Open client** again. Close clients and the server from their own windows when finished. The launcher leaves them running when closed, and so do the release folder's launch scripts, which use a server that is running already.

For an existing server, enter the server's host name, IPv4 address or a modern IPv6 address such as `[::1]`, choose the world and user, then click **Open client**. The field takes a host without a port or URL. World and user names take up to 48 letters of any language, digits, emoji, underscores or single hyphens, without spaces, dots or a leading hyphen. The classic IE clients only open names in the letters of Windows' own alphabet. File names, such as an avatar's or a mesh's, take the letters A–Z.

**Network** and **Renderer** are independent. Classic rendering works with either transport. The modern renderer, with smooth textures, requires an SDL3 release. For RenderHost, the **Sprite** field accepts an installed sprite file name. The Edge clients require the WebView2 runtime, while the classic IE clients depend on the legacy browser and VBScript.

| Network | Host on | New server's VWorlds TCP listener |
| --- | --- | --- |
| Legacy TCP (default) | All interfaces | Original IPv4 behavior |
| Modern TCP | This PC (IPv4) | `127.0.0.1` |
| Modern TCP | This PC (IPv6) | `::1` |
| Modern TCP | All interfaces | Dual-stack when available, with IPv4 fallback |

**Host on** only controls the TCP listener of a newly started, updated server. When this launcher starts a loopback server and you enter `localhost`, it passes the corresponding numeric loopback address to the client. The choices are per process. Existing sessions, older binaries and auxiliary services are unaffected. Use builds with matching, updated COM registration. These modes use the existing protocol without adding encryption. Keep testing on trusted networks. See [Modern TCP](modern-network.md).

If sample creation fails, check the registered content and world folders, write permissions and Windows VBScript availability. Reusing an existing checkpoint avoids running the sample scripts. A successful creation message confirms the script exit status and a nonempty checkpoint. Check the scenery in the running client to confirm rendering.

## Make an object

1. Under **Mesh builder**, choose an existing writable output folder.
2. Select any of the eleven shapes. Edit its dimensions in world units. The pedestal uses a uniform scale. Drag the preview or select it and use Left and Right to turn the object.
3. Pick one of nine textures. The swatch comes from the same pixels as the exported bitmap. The shaded shape preview shows the geometry separately.
4. Enter a file name such as `garden_arch` without an extension, then click **Export files**. Keep `garden_arch.x` and `garden_arch.bmp` together when adding them to your world content.

## Make an avatar

1. Under **Avatar maker**, choose an existing writable output folder. Click a color swatch to customize the built-in sprite. Use **Preview frame** to inspect each of the 27 poses and angles. **Reset colors** restores the original palette.
2. Enter a name such as `nova` and click **Export files**. The generator uses lowercase stems. Keep `nova.spr`, `nova.gif` and `tnova.gif` together. The optional `nova-frames.png` is a contact sheet for inspection.
3. To use it in RenderHost, place the three runtime files in the installed `content\Avatar Graphics` folder and enter `nova.spr` under **Play & host**.

Exports use the production mesh and sprite generators and refuse to replace existing files. The result line lists generated files and can be selected and copied. Exporting leaves running worlds unchanged.

## Local checks

```text
python VWorlds.pyw --smoke-test
python -m unittest discover -s tools/agent/tests -p test_desktop.py -v
node --test tools/wv2_tests/test_wv2_clients.mjs
```

The smoke test builds the three pages without showing a window. Desktop tests cover file generation and validation, child-process arguments and the network and renderer environment. The Tk tests use a withdrawn window and skip when Tk or a display is unavailable. They invoke real export controls, with client and server process launch mocked. The WebView2 test supplies a simulated host and checks the Authoring page's connection parameters. Full live use still requires a registered Windows build.
