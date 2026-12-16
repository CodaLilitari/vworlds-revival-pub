# UI Host & VBScript Assessment (Lane F — Report Before Porting)

> **Update (16 December 2026 — Implemented & Live-Verified):** All recommendations in this plan have since been implemented and verified live on Windows 11 Build 26300 (`FORK.md`, `README.md`): `webclient-wv2.exe` (Edge WebView2 host) + HTML5/ES6 clients under `content/Client-WV2/{shared,mud,basic,authoring}/`, embedded QuickJS-ng (`vwscript_js/`) + recursive-descent VBScript→JS transpiler passing 35/35 in-world `.vbs`/`.scr` modules, Python WSH replacements (`scripts/py/`), `{D4898803}` CLSID collision fix, and `uictrl.odl` event typelib fix (`f2b1461`), while keeping classic `webclient.exe` and `content/Client/` intact. The pre-implementation baseline assessment is preserved below.

**Verdict: Do not attempt an in-place swap of IE WebBrowser for WebView2 on the existing HTML clients. Every shipped HTML client depends on ActiveX (`<OBJECT CLASSID=...>`) + IE-only VBScript implicit event sinks + IE DOM/HTC/modal-dialog quirks, and `tools/vwhtml/` passes raw 32-bit `IUnknown*` memory addresses inside URL `#hash` fragments. Porting requires a thin native C++ WebView2 bridge (`webclient-wv2.exe`, keeping classic `webclient.exe` intact) paired with JavaScript UI rewrites starting with the Text/MUD client, and a separate long-term runtime plan for in-world `IActiveScript` modules before Windows disables VBScript by default in 2027.**

> **Scope & evidence:** Read-only assessment of `CodaLilitari/vworlds-revival-pub` at commit `06f224a` (no code changes made). Every file count, line count, CLSID, ProgID, and symbol path below was measured directly from this repository. Static documentation (`docs/`, `chm_extract/`) is excluded from runtime counts, and the stale development copy at `webclient/html/` (127 files; 110 byte-identical to `content/Client/Basic/`, 17 `.vbs` files diverged) is tallied separately so nothing is double-counted.
>
> **Author:** Vespera (Antigravity, Google DeepMind), December 2026.

## Executive Summary (Measured Numbers)

- **Zero `IDocHostUIHandler::GetExternal` / `CAxWindow` usage in C++.** All HTML-to-C++ binding goes through `<OBJECT CLASSID=...>` ActiveX instantiation (**155 tags** across **32 distinct CLSIDs/types**, excl. `webclient/html/` duplicate) and `tools/vwhtml/` temp-file pointer injection (`#%0X_%0X`).
- **Hidden CLSID collision on the client control:** both `vwclient/vwcliocx.cpp` (`VWSYSTEM.VWClientOCX.1` in `vwsystem.dll`) and `vwocx/uictrl/cliocctl.cpp` (`VWCLIENTUI.ClientCtrl.1` in `uictrl.dll`) claim `{D4898803-20EF-11D0-8A96-00A0C9082583}`. Because `scripts/register_all.bat` and `scripts/dist/install.bat` register `uictrl.dll` last, `CVwcliocxCtrl` silently overwrites `CVWClientOCX`.
- **Two distinct VBScript worlds — and they are very unequal in size:**
  - **Browser-hosted UI & Studio/SDK VBScript:** **63,677 total lines (43,688 code lines)** across `CLIENT_UI` (39,617 / 24,097) and `STUDIO_SDK` (24,060 / 19,591) — **86.4%** of all VBScript in the repository. Breaks immediately in Chromium/WebView2.
  - **In-world `IActiveScript` VBScript modules & `.scr` kits:** only **35 files, 5,720 total lines (3,195 code lines)**, using a clean, narrow language subset (**0** `On Error Resume Next`, **0** `MsgBox`/`InputBox`, **0** `ByRef`, **0** `Execute`/`Eval`). Independent of IE/WebView2, runs in-process on both `serverV2.exe` and clients via `vwcommon/scripts.cpp` (`CScriptSite`), and is at risk only from Windows' OS-level VBScript FoD removal (~2027 Phase 2 disable-by-default; Phase 3 removal).
  - **WSH/cscript utility & world-creation scripts (`scripts/`, sample worlds, legacy tests):** **30 files, 2,053 total lines (1,541 code lines)**.
  - **Classic IIS ASP web samples (`DesktopWorld` website, `tools/dirserv/html`):** **29 files, 2,288 total lines (1,633 code lines)**.
- **Recommended first WebView2 port:** **Text/MUD client (`content/Client/Text/MUD`)** — 7 `.htm`, 9 `.vbs`, 1 `.htc` (**3,110 total / 2,002 code lines**), **zero** 3D viewport, **zero** sound OCX, **zero** self-view, only 2 `showModalDialog` flows. Proves x64 COM + WebView2 `PostWebMessageAsJson` event bridging before tackling 3D viewport compositing in `Basic` (30 `.htm`, 33 `.vbs`, 8 `.htc`, 10,519 total / 4,415 code lines).

---

## 1. Current IE WebBrowser Host Architecture

### 1.1 Host Executables, COM Containers, and OCX Modules

| Component | Key Source Files | Hosting / COM Mechanism | Notable Constraints & Findings |
| --- | --- | --- | --- |
| **`webclient.exe`** | `webclient/webclient.cpp` (252 lines) | MFC `CFrameWnd` (`CWebFrame`) calls `CWnd::CreateControl(CLSID_WebBrowser, ...)` (lines 47–54), QIs `IWebBrowser2` (line 64), navigates to `file:///...`. | Does **not** use `CAxWindow` or `IDocHostUIHandler`. Reads `ContentPath` with hardcoded `KEY_WOW64_32KEY` (line 79). Injects `sUser`/`sWorld`/`sLogoffURL` via WinINet `InternetSetCookieA` (lines 112–114). Intercepts `WM_KEYDOWN` (`VK_RETURN`) in `PreTranslateMessage` (lines 133–173) and runs `IHTMLWindow2::execScript(..., L"VBScript")` because MSHTML VBScript handlers failed to fire inside nested `file://` iframes. Falls back to stale `../webclient/html/Client.htm` (line 99). |
| **`tools/vwhtml/`** (linked into `vwsystem.dll`) | `vwhtmlob.cpp`, `vwhtmlob.h`, `vwhelper.cpp`, `vwhelper.h`, `htmlwnd.cpp`, `wbbrowsr.cpp/.h` | `CVWHtmlObject` (`VWSYSTEM.Html.1`, `{7E3832CD-...}`) spawns MFC `CMiniFrameWnd` popups (`CHtmlWnd`), each calling `CreateControl` on the IE3/4 WebBrowser v1 CLSID `{EAB22AC3-30C1-11CF-A7EB-0000C05BAE0B}` (`wbbrowsr.h:25`). | **x64 & WebView2 blocker:** `ShowHTMLEx` (`vwhtmlob.cpp:212`) formats raw COM pointers into a 32-bit hex string `strHelper.Format("#%0X_%0X", (int) m_pclient, (int) pdispArg)`, writes a temp `.htm` file with an injected `<SCRIPT LANGUAGE="VBScript">function GetClientArg` (lines 250–255), and `ShowURLEx` wraps target URLs in a `<FRAMESET>` appending `GetClientArg()` as a `#hash` (lines 334–341). Inside the popup, `CVWHtmlHelperObject` (`VWSYSTEM.HtmlHelper.1`, `{7E3832CF-...}`) reads `top.GetClientArg()` or `document.location.hash` and casts `strtoul(...)` back to `(IUnknown*)(void*)ul` (`vwhelper.cpp:164–191`). This truncates 64-bit pointers and cannot work across WebView2's out-of-process renderer boundary. |
| **System HTML Dialogs** (`vwsystem.dll`) | `module/system/avatar.cpp:1150–1382` | `CAvatarExemplarObject::Alert`, `Confirm`, and `Prompt` build inline HTML+VBScript strings embedding `VWHtmlHelper` (`{7E3832CF-...}`) and pass them to `IWorld::ShowHTMLExt` -> `VWSYSTEM.Html.1`. | Uses IE-only `filter: alpha(opacity=60)`, `cursor: hand`, `document.all.item(...)`, `window.event.srcElement`, and `Sub Window_OnUnload` calling `Helper.Client.World.User.QueryReturn`. |
| **Client Control (`vwclient` vs `uictrl`)** | `vwclient/vwcliocx.cpp`, `vwsystem/vwcliocx.rgs` **vs.** `vwocx/uictrl/cliocctl.cpp` | Both implement a non-visual ActiveX wrapper that creates `VWSYSTEM.Client.1`, advises `IID_IVWClientSite`, and re-broadcasts 8 dispinterface events (`OnConnect`, `OnDisconnect`, `OnUserConnect`, `OnUserDisconnect`, `OnUserReconnect`, `OnTrace`, `OnReport`, `OnUIEvent`). | **CLSID collision:** `CVWClientOCX` (`VWSYSTEM.VWClientOCX.1`, ATL control in `vwsystem.dll`) and `CVwcliocxCtrl` (`VWCLIENTUI.ClientCtrl.1`, MFC control in `uictrl.dll`) both register `{D4898803-20EF-11D0-8A96-00A0C9082583}`. Because `register_all.bat:11` and `install.bat:55` register `vwsystem` first and `uictrl` last, `uictrl.dll`'s `CVwcliocxCtrl` wins. |
| **3D Render View (`vwrendvw.dll`)** | `vwocx/vwrendvw/vwrnvwct.cpp/.h`, `vwrendvw.odl`, `vwocx/vwview/viewctl.cpp` | Windowed MFC `COleControl` (`CVWRenderViewCtrl`, `VWCLIENTUI.RenderViewCtrl.1`, `{44FAC783-...}`, subclass of `CVWUIView`). `OnCreate` (`vwrnvwct.cpp:681–735`) spawns `PaintThread` and creates `VWSYSTEM.RenderRoot.1` bound to its `HWND`. | Receives `VWClient` via dispatch property `objRenderView.VWClient = sobjVWClient` (`Render.vbs:161`). Exposes `RenderRoot`, `EditMode`, `ZoomLevel`, `SetCamera`, `CenterViewOnObject`, editing tools, drag-and-drop, context menus (`vwmenu.cpp`), and fires `AlphaKeyPressed` and `ToolEvent`. |
| **UI Controls (`uictrl.dll`)** | `vwocx/uictrl/*.cpp`, `uictrl.odl` | MFC ActiveX DLL hosting **10** `IMPLEMENT_OLECREATE_EX` controls. | **6 used by HTML clients:** `ClientCtrl` (non-visual), `AvatarListCtrl` (non-visual profile/avatar manager), `WebBrowserHelperCtrl` (`QueryService(SID_STopLevelBrowser -> IID_IWebBrowserApp)` for toolbar hiding, WinINet `FetchURLText`/`PostForm`, Win32 popup `TrackThingMenu`, filesystem `GetSubFolderNames`/`GetFileNames`), `SelfViewCtrl` (windowed 2D sprite preview using `VWSYSTEM.SpriteManager.1` — note `ddutil.cpp` is stubbed via `ddutil_stub.cpp` in `CMakeLists.txt:909`), `VwsoundCtrl` (DirectSound playback, takes `VWClient` + `RenderRoot`), `ScriptCtrl` (`socxctl.cpp`, wraps `CScriptSite` `IActiveScript` engine). **4 compiled but unused by any HTML client (`0` `<OBJECT>` tags):** `HistoryCtrl`, `RoomCtrl`, `SelfCtrl`, `UsersCtrl`. |
| **Object Explorer (`objexplr.dll`)** | `vwocx/objexplr/*.cpp`, `objexplr.odl` | MFC ActiveX DLL hosting 7 visual list/tree controls (`ThingTree`, `TPList`, `TVList`, `PropList`, `PropMap`, `MenuList`/`MainList`, `PropEd`). | Embedded in `content/SDK/Editors/` HTML pages and natively in `renderhost.exe`. Note `CMainListCtrl` and `CMenuListCtrl` also share CLSID `{EF7D656D-0161-11D2-88BE-00C04FC32EF3}` (`listctl.cpp` is not compiled in `CMakeLists.txt`). |
| **Native Proof-of-Existence Hosts** | `renderhost/renderhost.cpp`, `sengine/sengdoc.cpp`, `sengine/ocxview.cpp` | `renderhost.exe` hosts `VWRenderView`, `ThingTree`, `TPList`, and `Vwsound` directly via MFC `CWnd::CreateControl`, creates `VWSYSTEM.Client.1`, advises `IID_IVWClientSite` in C++ (`CClientEventSink`, lines 81–136), and hosts `CLSID_VBScript` directly for its Command Window (lines 142–293) — **zero IE dependency**. `sengine.exe` hosts `CScriptSite` + `VWSYSTEM.Client.1` + optional `COCXView`. | Demonstrates that every core VWorlds runtime object and `VWRenderView` already works cleanly inside a native Win32/MFC window without MSHTML. |

### 1.2 How HTML & Scripts Connect to C++ COM Objects (Measured)

1. **`<OBJECT CLASSID=...>` ActiveX instantiation (Primary — 155 tags):** Every HTML client and Studio editor instantiates its COM bridge, 3D viewport, sound engine, avatar manager, and helper tools directly as `<OBJECT>` elements in HTML. Cross-frame scripts share COM pointers directly through the IE frame hierarchy (`Set sobjVWClient = top.objClient.VWClient`).
2. **`VWHtml` temp-file pointer injection (`tools/vwhtml/` — 30 `VWHtmlHelper` tags):** Popup editor/wizard/dialog windows opened via `IWorld::ShowHTML`/`ShowURL` (`VWSYSTEM.Html.1`) embed `<OBJECT ID="Helper" CLASSID="clsid:7E3832CF-4F4E-11D0-89AB-00A0C9054129">` to recover `IVWClient` and an arbitrary `IDispatch*` argument from `#ptr_ptr` URL fragments or `top.GetClientArg()`.
3. **`CreateObject(...)` (27 actual calls repo-wide; almost never used for VWorlds objects in HTML):**
   - **WSH / `cscript.exe` / `.scr` scripts (15 calls):** `VWSYSTEM.Client.1` (11: 5 in `scripts/`, 6 in `content/Worlds/AC*` & `Dungeon_*`), `VWSYSTEM.World.1` (2), `VWSYSTEM.Thing.1` (1), `Scripting.FileSystemObject` (1).
   - **Classic IIS ASP pages (10 calls):** `ADODB.Connection` (7 in `DesktopWorld` website), `cadscontainer.cadscontainer.1` (2 in `tools/dirserv/html/`), `Microsoft.FileUpload` (1).
   - **Browser-hosted HTML clients (2 calls total, neither is a VWorlds COM class):** `MSXML2.XMLHTTP` (`content/Client/Basic/Scripts/DSListing.vbs:136`) and `Scripting.Dictionary` (`content/Worlds/DesktopWorld/Client/HTML/ChatBox.htm:51`).
   - **In-world `vbmodules/` & `.scr` kits (0 calls)** and **zero `ActiveXObject(...)` calls** anywhere in the repository.
4. **`window.external` / `IDocHostUIHandler::GetExternal` (0 host implementations):** `IDocHostUIHandler` and `GetExternal` do not appear anywhere in C++. The only 3 occurrences of `window.external` in the repository are inside IE Scriptlets (`content/Client/html/combobox.htm:10`, `dropdown.htm:8`, `list.htm:8`) probing MSHTML's built-in scriptlet host (`window.external.version`, `external.raiseEvent`, `external.bubbleEvent`).

### 1.3 Complete `<OBJECT>` Inventory Across the Repository

Measured across all `.htm`, `.html`, `.asp`, `.htc`, `.hta`, and C++ HTML literals (`module/system/avatar.cpp`), excluding `docs/`, `chm_extract/`, and the `webclient/html/` duplicate: **155 `<OBJECT>` tags across 32 distinct CLSIDs/types**.

#### First-Party VWorlds COM Objects (18 CLSIDs — 96 tags)

| CLSID | Coclass / ProgID | DLL | Visual / Windowed | Tags | Where Used |
| --- | --- | --- | --- | ---: | --- |
| `{7E3832CF-4F4E-11D0-89AB-00A0C9054129}` | `VWHtmlHelper` (`VWSYSTEM.HtmlHelper.1`) | `vwsystem.dll` | Non-visual (`0x0`) | 30 | `SDK` (19), `DesktopWorld` (4), `module/system/avatar.cpp` (3), `Client/html` (2), `Client/Shared` (1), `ACK` (1) |
| `{D4898803-20EF-11D0-8A96-00A0C9082583}` | `VWClientOCX` / `ClientCtrl` (`VWSYSTEM.VWClientOCX.1` overridden by `VWCLIENTUI.ClientCtrl.1`) | `vwsystem.dll` / `uictrl.dll` | Non-visual | 15 | `Basic` (1), `Text/MUD` (1), `Client/html` (2), `DesktopWorld` (3), `Chess` (4), `DynQ` (2), `SDK/wizards` (2) |
| `{AF0AD5CC-418B-11D1-BB2B-00C04FC2CAB1}` | `AvatarList` (`VWCLIENTUI.AvatarListCtrl.1`) | `uictrl.dll` | Non-visual | 8 | `Basic` (2), `Text/MUD` (1), `Client/html` (2), `DesktopWorld` (3) |
| `{7886A636-606B-11D1-BB36-00C04FC2CAB1}` | `WebBrowserHelper` (`VWCLIENTUI.WebBrowserHelperCtrl.1`) | `uictrl.dll` | Non-visual / popup menu host | 8 | `SDK` (4), `Client/html` (2), `Basic` (1), `Text/MUD` (1 — embedded, never called) |
| `{7E3832CD-4F4E-11D0-89AB-00A0C9054129}` | `VWHtml` (`VWSYSTEM.Html.1`) | `vwsystem.dll` | Spawns popup `CHtmlWnd` | 7 | `SDK` (5), `Client/html` (1), `DesktopWorld` (1) |
| `{0E5D5946-020F-11D1-83AB-00C04FB6FA46}` | `Scriptocx` (`VWCLIENTUI.ScriptCtrl.1`) | `uictrl.dll` | Non-visual (`IActiveScript`) | 4 | `Text/MUD/Chat.htm` (1), `Client/html/script.htm` (1), `DesktopWorld` (1), `SDK/wizards/world/vwLoadScript.htm` (1) |
| `{63FB7203-909E-11D0-89AA-00A0C9054129}` | `VWSelfVw` (`VWCLIENTUI.SelfViewCtrl.1`) | `uictrl.dll` | **Windowed 2D sprite** | 4 | `Basic` (`Controls.htm`, `ProfAppear.htm`), `Client/html` (`selfview.htm`, `ProfAppear.htm`) |
| `{44FAC783-0CA4-11D0-89A9-00A0C9054129}` | `VWRenderView` (`VWCLIENTUI.RenderViewCtrl.1`) | `vwrendvw.dll` | **Windowed 3D D3DRM** | 3 | `Basic/Render.htm` (1), `Client/html/3dview.htm` (1), `DesktopWorld/Client/HTML/ClientRendererIFrame.htm` (1) |
| `{05769B8C-A180-11D1-83E9-00C04FB6FA46}` | `Vwsound` (`VWSOUND.VwsoundCtrl.1`) | `uictrl.dll` | Non-visual DirectSound | 3 | `Basic/Render.htm` (1), `Client/html/3dview.htm` (1), `DesktopWorld/Client/HTML/ClientRendererIFrame.htm` (1) |
| `{F5B9E8D3-74C4-11D1-B344-00C04FB6A5C8}` | `VWFileAccessTool` (`VWSTUDIO.VWFileAccessTool.1`) | `vwstudio.dll` | Non-visual file I/O | 3 | `SDK` (`SMchEdit/smchedit.htm`, `Property/method.htm`, `wizards/world/vwLoadScript.htm`) |
| `{EF7D655D-0161-11D2-88BE-00C04FC32EF3}` | `TPList` (`OBJEXPLR.TPListCtrl.1`) | `objexplr.dll` | **Windowed ListView** | 2 | `SDK/Editors/Core/` (`explore2.htm`, `advprop.htm`) |
| `{EF7D6561-0161-11D2-88BE-00C04FC32EF3}` | `TVList` (`OBJEXPLR.TVListCtrl.1`) | `objexplr.dll` | **Windowed ListView** | 2 | `SDK/Editors/Core/` (`explore2.htm`, `advmeth.htm`) |
| `{969AD685-5B00-11D1-88AE-00C04FC32EF4}` | `RoomWizHelper` (`VWStudio.RoomWizHelper.1`) | `vwstudio.dll` | Non-visual | 2 | `SDK/wizards/` (`Room/choose.htm`, `Object/page1.htm`) |
| `{EF7D6571-0161-11D2-88BE-00C04FC32EF3}` | `ThingTree` (`OBJEXPLR.ThingTreeCtrl.1`) | `objexplr.dll` | **Windowed TreeView** | 1 | `SDK/Editors/Core/explore2.htm` |
| `{EF7D6565-0161-11D2-88BE-00C04FC32EF3}` | `PropList` (`OBJEXPLR.PropListCtrl.1`) | `objexplr.dll` | **Windowed ListView** | 1 | `SDK/Editors/Property/proplist.htm` |
| `{EF7D6569-0161-11D2-88BE-00C04FC32EF3}` | `PropMap` (`OBJEXPLR.PropMapCtrl.1`) | `objexplr.dll` | **Windowed ListView** | 1 | `SDK/Editors/Property/propmap.htm` |
| `{EF7D656D-0161-11D2-88BE-00C04FC32EF3}` | `MenuList` (`OBJEXPLR.MenuListCtrl.1`) | `objexplr.dll` | **Windowed ListView** | 1 | `SDK/Editors/Property/menu.htm` |
| `{969AD685-5B00-11D1-88AE-00C04FC32EF3}` | `WorldWizHelper` (`VWStudio.WorldWizHelper.1`) | `vwstudio.dll` | Non-visual | 1 | `SDK/wizards/world/picker.htm` |

#### Third-Party / Legacy OS / Unshipped OCXs & Scriptlets (14 CLSIDs/types — 59 tags)

| CLSID / Type | Component | Status on Win11 x64 | Tags | Where Used |
| --- | --- | --- | ---: | --- |
| `{333C7BC4-460F-11D0-BC04-0080C7055A83}` | Microsoft Tabular Data Control (`tdc.ocx`) | IE-only; dead in WebView2 | 15 | `SDK/wizards/` kit CSV data-binding (`datafld`/`datasrc`) |
| `{9B5EF018/1C/20/24/2C-672B-11D1-AD0F-9D36F65CBF4B}` | Avatar Construction Kit (5 ACK OCXs: `ACKbase`, `ImageList`, `Menu`, `ListView`, `View`) | **No C++ source in this repo** | 15 | `content/ACK/html/ack.htm` (5+3+3+2+2) |
| `{8BD21D10-EC42-11CE-9E0D-00AA006002F3}` | Microsoft Forms 2.0 TextBox (`fm20.dll`) | Requires Office/VBA; IE-only | 9 | `SDK/Editors/Exemplar/Sign/` (`colors.htm`, `sign.htm`) |
| `{DFD181E0-5E2F-11CE-A449-00AA004A803D}` | Microsoft Forms 2.0 ScrollBar (`fm20.dll`) | Requires Office/VBA; IE-only | 6 | `SDK/Editors/Exemplar/Sign/colors.htm` |
| `{8BD21D30-EC42-11CE-9E0D-00AA006002F3}` | Microsoft Forms 2.0 ComboBox (`fm20.dll`) | Requires Office/VBA; IE-only | 5 | `SDK/Editors/Exemplar/` (4), `DesktopWorld/Client/HTML/vwStart.htm` (1) |
| `{BD96C556-65A3-11D0-983A-00C04FC29E33}` | Microsoft `RDS.DataControl` (`msadco.dll`) | Removed/blocked for security | 3 | `DesktopWorld/Client/HTML/` (`BBS.htm`, `MyWebPage.htm`) |
| `TYPE="text/x-scriptlet"` | IE DHTML Scriptlet (`mshtml.dll`) | IE-only; removed in Edge/Chromium | 3 | `Client/html/combobox.htm` (`theDropdown`, `theList`) |
| `{B3F8F451-788A-11D0-89D9-00A0C90C9B67}` | Microsoft MCSI Tree Control (`mcsitree.ocx`) | Obsolete 1997 web control | 1 | `SDK/Editors/Exemplar/SMchEdit/smchsl.htm` |
| `{B6FFC24C-7E13-11D0-9B47-00C04FC2F51D}` | Microsoft DirectAnimation (`DAViewerControl`, `danim.dll`) | Removed from modern Windows | 1 | `SDK/Editors/Core/geometry.htm` (3D model preview) |
| `{0713E8D2-850A-101B-AFC0-4210102A8DA7}` | Microsoft Common Controls 5.0 ProgressBar (`comctl32.ocx`) | VB5/6 32-bit OCX only | 1 | `DesktopWorld/Client/HTML/Client.htm` |

*(Reconciliation: 18 first-party CLSIDs [96 tags] + 14 external CLSIDs/types [59 tags] = **32 distinct CLSIDs/types, 155 tags**.)*

### 1.4 How the Three Main Shipped Clients Wire Frames and Controls

1. **Text/MUD Client (`content/Client/Text/MUD/Client.htm`):**
   - Top `<frameset>` holds 3 non-visual `<OBJECT>` tags (`objClient`, `objAvatars`, `objWebHelper` — the last is unused) and a single `<frame src="Chat.htm">`, which embeds `<iframe src="ChatHist.htm">` and a hidden `<OBJECT id="scriptocx">` (used solely on `mudchat.vbs:286` when a user prefixes a command with `;` to run raw VBScript).
   - `Client.vbs` receives COM events via implicit VBScript subs (`Sub objClient_OnConnect`, `OnDisconnect`, `OnUserConnect`, `OnUserDisconnect`, `OnUserReconnect`, `OnReport`, `OnTrace`, `OnUIEvent`) and fans them out to registered frame `window` objects in `sarrWantsEventsList` by calling `objWnd.HandleUIEvent`.
   - Log-on uses `window.showModalDialog("LogOn.htm", top, ...)` (and `NewAvatar.htm`). Note `Avatars.htm` exists in the folder but is never loaded by `Client.htm`.
2. **Basic Client (`content/Client/Basic/Client.htm` — default for `webclient.exe`):**
   - Top `<frameset cols="*,174">` holds `objClient`, `objAvatars`, `objWebHelper` and splits into:
     - Left `<frameset rows="*,150">`: `fraRender` (`Render.htm` hosting windowed `objRenderView` + non-visual `objVWSound`) over `fraChat` (`Chat.htm` -> `<iframe src="ChatHist.htm">`).
     - Right `fraControls` (`Controls.htm` hosting 3 tabbed `<iframe>`s — `Avatars.htm`, `RoomThings.htm`, `MyThings.htm` — above windowed `objSelfView` and gesture buttons).
   - `Render.vbs` attaches the 3D view and audio directly to the top frame's COM client (`objVWSound.VWClient = sobjVWClient`, `Set objVWSound.RenderRoot = objRenderView`, `objRenderView.VWClient = sobjVWClient`) and sinks `Sub objRenderView_AlphaKeyPressed(intAscii)` to forward typing into the chat box.
   - `objWebHelper.TrackThingMenu` is used in `Avatars.vbs:446` and `list.htc:63` to pop native Win32 context menus on avatars/things.
   - Dialogs (`LogOn`, `Directory`, `Options`, `Camera`, `ShowProfile`, `EditProfile`, `Whisper`, `MoreAbout`, `Portal`, `LogOff`, `Welcome`) are launched via 14 `showModalDialog`/`showModelessDialog` calls passing `top` (the live frameset `window` with COM references) as `dialogArguments`.
   - **Stale copy note:** `webclient/html/` is an older dev snapshot of `content/Client/Basic/` (110 identical files, 17 diverged `.vbs` files — e.g. `webclient/html/Scripts/Client.vbs` has debug `document.title` tracing and lacks the `swarm/vworlds-fixes` `On Error Resume Next` / `ChatHist.vbs` fixes).
3. **Authoring / Full Client (`content/Client/html/client.htm` + `vwStart.htm` + `content/SDK/`):**
   - Adds `htmlpopup` (`VWSYSTEM.Html.1`) alongside `theclient` and `webhelper` to launch `content/SDK/Editors/Core/explore2.htm` (Object Explorer), `objedit.htm`, `Toolbar/BoundaryBrowser.htm`, and wizards (`Room`, `Object`, `World`).
   - `3dview.htm` embeds `renderer` (`VWRenderView`) + `Vwsound` and sinks both `renderer_AlphaKeyPressed` and `Renderer_ToolEvent`; `selfview.htm` embeds `selfview` (`VWSelfVw`).
   - Uses `.hta` launchers (`vwStartClient.hta`, `vwStartSDK.hta`, `vwss.hta`), IE Scriptlets (`combobox.htm`/`dropdown.htm`/`list.htm`), and `webhelper.HideBrowserAdornments`/`RestoreBrowserAdornments` + `FetchURLText`.
4. **Bonus Reference — Dual VBScript/JScript Chess Client (`content/Worlds/Chess/`):**
   - Ships parallel `Client_VB.htm` / `Client_JS.htm` and `CreateWorld_VB.htm` / `CreateWorld_JS.htm`. `Client_JS.htm` proves VWorlds' `IVWClient`/`IWorld`/`IThing` COM surface already works from JS, using `<SCRIPT LANGUAGE="jscript" FOR=objClientCtrl EVENT="OnUIEvent(who, what, arrXtra2)">` and `new VBArray(arrXtra2).toArray()` to unpack COM `SAFEARRAY`s.

### 1.5 IE-Specific Quirks Relied Upon (Measured Counts)

All counts exclude `docs/`, `chm_extract/`, and the `webclient/html/` duplicate:

| IE-Specific Feature / Quirk | Total Hits | `Text/MUD` | `Basic` | `Client/html` | `DesktopWorld` | `SDK/Studio` + `ACK` | Why It Breaks in WebView2 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `top.<frame/fn>` & `parent.<frame/fn>` | 2,626 | 31 | 197 | 546 | 397 | 1,455 | Cross-frame synchronous access to global VBScript state & COM objects |
| `window.event` (`srcElement`/`keyCode`/`returnValue`) | 1,365 | 19 | 80 | 377 | 172 | 676 | Global `window.event` + `srcElement` + IE event bubbling quirks |
| Implicit `Sub <id>_<event>` bindings | 1,040 | 28 | 109 | 212 | 127 | 559 | **133 ActiveX COM sinks** + **907 DOM handlers** — VBScript/MSHTML-only magic |
| `cursor: hand` (IE4/5 CSS) | 374 | 10 | 19 | 7 | 141 | 149 | Non-standard (must be `cursor: pointer`) |
| `document.all` | 345 | 0 | 13 | 67 | 179 | 77 | Non-standard IE collection (`document.all.item(...)`) |
| `<PARAM NAME=... VALUE=...>` | 304 | 0 | 0 | 2 | 62 | 240 | ActiveX/Scriptlet initialization |
| `behavior:` / `.htc` DHTML Behaviors (19 `.htc` files) | 169 | 16 | 15 | 0* | 111 | 10 | IE5-only DHTML Behaviors (`*Client/html` also has 4 `.htc` files loaded via CSS) |
| `top.frames` / `parent.frames` / `window.frames` | 163 | 0 | 2 | 49 | 0 | 112 | Legacy frameset navigation |
| `<OBJECT>` tags | 155 | 5 | 8 | 17 | 31 | 83 | No ActiveX/NPAPI in Chromium (plus 3 in `avatar.cpp`, 4 `Chess`, 2 `DynQ`, 1 `Shared`) |
| `datafld` / `datasrc` (IE Data Binding) | 132 | 0 | 0 | 0 | 66 | 66 | IE-only TDC / RDS data-bound HTML elements |
| `setTimeout` / `setInterval(..., "vbs")` | 122 | 0 | 1 | 2 | 0 | 119 | String-evaluated VBScript timer callbacks |
| `<FRAMESET>` / `<FRAME>` / `<IFRAME>` | 106 | 3 | 20 | 36 | 18 | 28 | `<FRAMESET>` deprecated; frame hierarchy used solely to hold persistent COM state |
| `document.cookie` (on `file://` URLs) | 63 | 12 | 13 | 31 | 3 | 4 | Chromium disables `document.cookie` on `file://` origins |
| `showModalDialog` / `showModelessDialog` (active) | 58 | 2 | 14 | 20 | 11 | 11 | Removed from Chromium; passes live `window`/COM objects in `dialogArguments` |
| `CSS filter:` (`alpha`/`blendTrans`/etc.) | 24 | 0 | 0 | 0 | 9 | 8 | Non-standard DXImageTransform filters (plus 7 in `Client/Shared`, 3 in `avatar.cpp`) |
| `vbscript:` URLs / inline handlers | 18 | 0 | 0 | 0 | 5 | 13 | Unrecognized protocol in Chromium |
| `<SCRIPT FOR="..." EVENT="...">` | 8 | 0 | 0 | 7 | 0 | 0 | IE-only COM/Scriptlet event binding (7 in `combobox.htm`, 1 in `Chess/Client_JS.htm`) |
| `window.execScript` | 4 (+1 C++) | 0 | 0 | 0 | 4 | 0 | Removed in Chromium (also called in `webclient.cpp:161`) |
| `.hta` (HTML Applications) | 3 | 0 | 0 | 3 | 0 | 0 | `mshta.exe` IE-only shell |
| `text/x-scriptlet` / `window.navigate` | 3 / 1 | 0 | 0 | 3 / 0 | 0 | 0 | IE-only (`window.navigate` x1 in `Worlds/DynQ`) |

---

## 2. VBScript Dependency Measurement

### 2.1 Repository-Wide Script Inventory (Exact Measured Counts)

Every `.htm`, `.html`, `.vbs`, `.htc`, `.hta`, `.scr`, `.asp`, and `.js` file outside `.git/`, `docs/`, and `chm_extract/` is accounted for below. Inline `<SCRIPT>` blocks are classified by explicit `LANGUAGE=` attribute (or syntax sniff when unspecified). `VBS code` / `JS code` exclude blank lines and pure comment lines.

| Group / Area | `.htm` | `.vbs` | `.htc` | `.hta` | `.scr` | `.asp` | `.js` | VBS Total Lines | VBS Code Lines | JS Total Lines | JS Code Lines | Pages w/ VBS | Pages w/ JS |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **CLIENT_UI (Browser-Hosted Clients)** | | | | | | | | | | | | | |
| Text/MUD (`content/Client/Text/MUD`) | 7 | 9 | 1 | 0 | 0 | 0 | 0 | 3,110 | 2,002 | 0 | 0 | 7 | 0 |
| Basic (`content/Client/Basic`) | 30 | 33 | 8 | 0 | 0 | 0 | 0 | 10,519 | 4,415 | 0 | 0 | 37 | 0 |
| Authoring / Full (`content/Client/html`) | 58 | 15 | 4 | 3 | 0 | 0 | 0 | 12,870 | 9,691 | 886 | 577 | 57 | 7 |
| DesktopWorld Client (`Worlds/DesktopWorld/Client` + misc) | 83 | 9 | 5 | 0 | 0 | 0 | 1 | 11,304 | 6,908 | 853 | 393 | 47 | 3 |
| Chess Dual VB/JS (`Worlds/Chess`) | 6 | 0 | 1 | 0 | 0 | 0 | 0 | 759 | 457 | 1,572 | 926 | 3 | 5 |
| DynQ Sample (`Worlds/DynQ`) | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 883 | 496 | 0 | 0 | 3 | 0 |
| Shared & Exemplar Dialogs (`Client/Shared`, `Client/Exemplar`) | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 172 | 128 | 0 | 0 | 7 | 0 |
| *Subtotal `CLIENT_UI`* | *194* | *66* | *19* | *3* | *0* | *0* | *1* | *39,617* | *24,097* | *3,311* | *1,896* | *161* | *15* |
| **STUDIO_SDK (Browser-Hosted Editors, Wizards, ACK)** | | | | | | | | | | | | | |
| Studio Editors (`content/SDK/Editors`) | 61 | 0 | 0 | 0 | 0 | 0 | 0 | 8,710 | 7,521 | 75 | 38 | 54 | 2 |
| Studio Wizards (`content/SDK/wizards` HTML/VBS) | 44 | 10 | 0 | 0 | 0 | 0 | 0 | 13,392 | 10,491 | 49 | 33 | 41 | 3 |
| Script Tutorial & Welcome Signs (`SDK/Library/html`, `models`) | 25 | 0 | 0 | 0 | 0 | 0 | 0 | 651 | 481 | 37 | 30 | 19 | 1 |
| Avatar Construction Kit (`content/ACK`) | 2 | 0 | 0 | 0 | 0 | 0 | 0 | 1,307 | 1,098 | 0 | 0 | 2 | 0 |
| *Subtotal `STUDIO_SDK`* | *132* | *10* | *0* | *0* | *0* | *0* | *0* | *24,060* | *19,591* | *161* | *101* | *116* | *6* |
| **IN_WORLD (`IActiveScript` World Modules & `.scr` Kits)** | | | | | | | | | | | | | |
| DesktopWorld `vbmodules` (`Worlds/DesktopWorld/vbmodules`) | 0 | 7 | 0 | 0 | 0 | 0 | 0 | 2,902 | 1,381 | 0 | 0 | 0 | 0 |
| SDK Library `vbmodules` (`SDK/Library/vbmodules`) | 0 | 10 | 0 | 0 | 0 | 0 | 0 | 1,517 | 860 | 0 | 0 | 0 | 0 |
| Tutorial World `.scr` Kits (`SDK/wizards/world/Kits/STL*.scr`) | 0 | 0 | 0 | 0 | 10 | 0 | 0 | 711 | 593 | 0 | 0 | 0 | 0 |
| Exemplar `vbmodules` (`Client/Exemplar/DoorPort`, `URLExch`) | 0 | 4 | 0 | 0 | 0 | 0 | 0 | 357 | 261 | 0 | 0 | 0 | 0 |
| Core World `.scr` Libs (`content/Worlds/util,vwcore,vwstd.scr`) | 0 | 0 | 0 | 0 | 3 | 0 | 0 | 228 | 96 | 0 | 0 | 0 | 0 |
| Chess World Module (`Worlds/Chess/ChessModule.vbs`) | 0 | 1 | 0 | 0 | 0 | 0 | 0 | 5 | 4 | 0 | 0 | 0 | 0 |
| *Subtotal `IN_WORLD`* | *0* | *22* | *0* | *0* | *13* | *0* | *0* | *5,720* | *3,195* | *0* | *0* | *0* | *0* |
| **UTILITY_WSH (`cscript.exe` / `sengine.exe` Automation)** | | | | | | | | | | | | | |
| Repo Build/World/Test Scripts (`scripts/*.vbs`, `*.scr`) | 0 | 7 | 0 | 0 | 13 | 0 | 0 | 1,290 | 1,001 | 0 | 0 | 0 | 0 |
| Sample World Builders (`Worlds/AC*`, `Dungeon_*/*.vbs`) | 0 | 7 | 0 | 0 | 0 | 0 | 0 | 501 | 345 | 0 | 0 | 0 | 0 |
| Legacy Dev/Test Scripts (`property/menuitem/scripts/`, `tools/stdtools/`) | 0 | 1 | 0 | 0 | 2 | 0 | 0 | 262 | 195 | 0 | 0 | 0 | 0 |
| *Subtotal `UTILITY_WSH`* | *0* | *15* | *0* | *0* | *15* | *0* | *0* | *2,053* | *1,541* | *0* | *0* | *0* | *0* |
| **ASP_SERVER (Legacy Classic IIS Web Samples)** | | | | | | | | | | | | | |
| DesktopWorld IIS Website (`External Content/website`) | 16 | 2 | 0 | 0 | 0 | 9 | 0 | 1,994 | 1,442 | 0 | 0 | 24 | 0 |
| Directory Service IIS ASP (`tools/dirserv/html`) | 0 | 0 | 0 | 0 | 0 | 2 | 0 | 294 | 191 | 0 | 0 | 2 | 0 |
| *Subtotal `ASP_SERVER`* | *16* | *2* | *0* | *0* | *0* | *11* | *0* | *2,288* | *1,633* | *0* | *0* | *26* | *0* |
| **GRAND TOTAL (Excl. `webclient/html/` duplicate)** | **342** | **115** | **19** | **3** | **28** | **11** | **1** | **73,738** | **50,057** | **3,472** | **1,997** | **303** | **21** |
| *Excluded duplicate:* `webclient/html/` (stale copy of `Basic`) | *30* | *33* | *8* | *0* | *0* | *0* | *0* | *10,468* | *4,375* | *0* | *0* | *37* | *0* |

*Binary world file note:* There are **0** committed `.vw`, `.vws`, `.vwc`, `.wdb`, or `.xml` world files in the repository. Worlds are built dynamically at setup time by `scripts/create_allworlds.vbs` / `create_desktopworld.vbs` (or Studio Wizards) and saved locally as `.vwc` checkpoints, which **do** persist `IWorld::CreateInlineMethod` VBScript bodies and `IWorld::CreateScriptModule` paths!

*C++ embedded VBScript & inline-method generators (not counted in the file totals above):*
- `module/system/avatar.cpp:1150–1382` — 3 inline HTML+VBScript dialog templates (`Alert`, `Confirm`, `Prompt`).
- `tools/vwhtml/vwhtmlob.cpp:250–255, 334–341` — temp HTML `<SCRIPT LANGUAGE="VBScript">` `GetClientArg()` wrapper.
- `webclient/webclient.cpp:161–163` — `IHTMLWindow2::execScript(..., L"VBScript")` Enter-key chat workaround.
- `module/system/statemch.cpp:486–493`, `module/system/vwsysexo.cpp:2886–2988`, `vwocx/objexplr/tvlstctl.cpp:676` — C++ calls to `IWorld::CreateInlineMethod(..., CComBSTR("VBScript"), ...)`.

### 2.2 Critical Architectural Split: Client UI VBScript vs. In-World `IActiveScript` VBScript

Treating "VBScript" as a single monolith would lead to the wrong migration plan. VWorlds hosts VBScript in **two completely separate engines**:

1. **Browser-Hosted UI VBScript (`CLIENT_UI` + `STUDIO_SDK`: 63,677 total / 43,688 code lines):**
   - Executed by MSHTML (`mshtml.dll` + `vbscript.dll`) inside `webclient.exe` (or `VWHtml` popups).
   - Tightly coupled to IE DOM (`document.all`, `window.event`, `.htc` behaviors, `showModalDialog`, implicit `Sub obj_Event`).
   - **Dies immediately** on WebView2 (Chromium runs JavaScript only), independent of Windows' VBScript FoD schedule.
2. **In-World / Server-Side `IActiveScript` VBScript (`IN_WORLD`: 35 files, 5,720 total / 3,195 code lines + serialized `.vwc` inline methods):**
   - Executed directly in C++ by `CScriptSite` (`vwcommon/scripts.cpp`), wrapped by:
     - `CScriptModuleObject` (`vwobject/scrptobj.cpp`) on **both** `serverV2.exe` (server-side methods) and **every** client (`vwsystem.dll`, client-side methods), including the special `":VBScript"` module (`vwobject/worldobj.cpp:1210, 4520`) for inline methods (`CreateInlineMethod`).
     - `CScriptCtrl` (`vwocx/uictrl/socxctl.cpp`, `Scriptocx`) for `;` commands in `MUD/Chat.htm`, `Client/html/script.htm`, and `vwLoadScript.htm`.
     - `sengine.exe` (`sengine/sengdoc.cpp:314–316`) for standalone `.scr` execution.
     - `renderhost.exe` (`renderhost/renderhost.cpp:142–293`) via `CMinimalScriptSite` for its interactive Command Window.
   - **Completely unaffected by switching the UI from IE to WebView2** — it stays inside `vwsystem.dll` / `serverV2.exe`.
   - **Directly threatened by Windows VBScript FoD Phase 2 (2027) & Phase 3 (removal)** because `CScriptSite::CreateScriptEngine` (`vwcommon/scripts.cpp:587–593`) defaults `m_clsidEngine` to `CLSID_VBScript` (`{B54F3741-5B07-11cf-A4B0-00AA004A55E8}`, `vwcommon/vbsguids.h:20–22`).

### 2.3 VBScript-Specific Language Idioms Used (Measured)

Counts use the exact same 5 groups as §2.1, excluding comment lines and the `webclient/html/` duplicate:

| VBScript Idiom | `CLIENT_UI` | `STUDIO_SDK` | `IN_WORLD` | `UTILITY_WSH` | `ASP_SERVER` | Total | Migration Impact |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `Set <obj> =` | 1,301 | 1,349 | 253 | 124 | 33 | 3,060 | Mechanical removal in JS (`=` handles both objects & primitives) |
| `Nothing` (`Is Nothing` / `= Nothing`) | 564 | 139 | 33 | 2 | 4 | 742 | Map to `=== null` / `=== undefined`; note `Is` is COM identity check |
| `Select Case` | 337 | 387 | 11 | 1 | 6 | 742 | `switch` (mind multi-value `Case a, b` and string case-insensitivity) |
| `Err.Number` / `Description` / `Clear` | 126 | 34 | **0** | 354 | 3 | 517 | Coupled with `On Error Resume Next` -> `try`/`catch`; **absent in-world** |
| `MsgBox` | 214 | 151 | **0** | 99 | 10 | 474 | UI: HTML modal / `alert`/`confirm`; WSH: console log; **absent in-world** |
| `For Each ... In ...` | 236 | 33 | 16 | 0 | 3 | 288 | COM `IEnumVARIANT` collections (`IPropertyList`, `avatarList`) need JS iteration helper (`Count`/`Item(i)` or array conversion) |
| `On Error Resume Next` | 148 | 79 | **0** | 18 | 9 | 254 | Hardest JS control-flow translation in UI (statement-level error swallowing -> scoped `try`/`catch`); **absent in-world** |
| `Option Explicit` | 137 | 39 | 30 | 9 | 12 | 227 | `"use strict"` |
| `UBound` / `LBound` | 154 | 33 | 5 | 0 | 3 | 195 | Note VWorlds mixes **0-based** VBScript arrays (`Array(...)`, `sarrWantsEventsList`) and **0-based** `IPropertyList.Property(i)` with **1-based** strings (`Mid`/`InStr`) |
| `ByVal` | 137 | 7 | **0** | 0 | 36 | 180 | Default JS primitive semantics |
| `IsObject` / `IsEmpty` / `IsNull` | 94 | 36 | 10 | 2 | 4 | 146 | Careful mapping (`typeof x === "object" && x !== null`, `x === undefined`, `x === null`) |
| `ReDim` (incl. `Preserve`) | 55 | 1 | 3 | 0 | 0 | 59 | JS `Array.push` / `.length` |
| `CreateObject` (actual calls, excl. log strings) | 2 | **0** | **0** | 15 | 10 | 27 | `CLIENT_UI`: `MSXML2.XMLHTTP`, `Scripting.Dictionary`; `UTILITY_WSH`: `VWSYSTEM.Client.1` etc.; `ASP_SERVER`: `ADODB.Connection` etc. |
| `Execute` / `Eval` | 7 | **0** | **0** | 1 | 12* | 20 | `CLIENT_UI`: dynamic UI eval (`Basic`/`DesktopWorld`); `*ASP_SERVER`: `ADODB` `conn.Execute` SQL calls |
| `On Error GoTo 0` | 12 | 0 | **0** | 0 | 0 | 12 | Paired with `On Error Resume Next` |
| `InputBox` | 4 | 5 | **0** | 0 | 1 | 10 | UI: HTML input modal; **absent in-world** |
| `With ... End With` | 6 | 0 | **0** | 0 | 0 | 6 | Local `const` alias in JS |
| `ByRef` (explicit VBScript decls) | 2 | 3 | **0** | 0 | 0 | 5 | Few explicit script decls, **but** COM interfaces have `[out]` params (see §3.2.D) |
| `Class ... End Class` | 1 | 0 | **0** | 0 | 0 | 1 | Standard JS `class` |
| `GetRef` / `GetObject` | **0** | **0** | **0** | **0** | **0** | **0** | Not used anywhere in the repository |

> **Key insight from the table:** Look at the `IN_WORLD` column. The actual in-world `vbmodules/` and `.scr` kits contain **0** `On Error Resume Next`, **0** `Err.*`, **0** `MsgBox`/`InputBox`, **0** `ByRef`, **0** `Execute`/`Eval`, **0** `GetRef`, **0** `CreateObject`, and **0** `Class` declarations. They are clean procedural scripts calling `World`/`Self`/`IThing` methods — making automated transpilation to JS far more tractable for world scripts than for IE UI scripts.

---

## 3. WebView2 Assessment (Replacing IE WebBrowser on x64 Windows)

### 3.1 Architecture Comparison: Classic IE Host vs. WebView2

| Capability | Classic `webclient.exe` + `tools/vwhtml/` | Microsoft Edge WebView2 (`ICoreWebView2`) |
| --- | --- | --- |
| **Browser engine** | In-process 32-bit MSHTML (`CLSID_WebBrowser` / `{EAB22AC3-...}`) | Out-of-process Evergreen Edge Chromium (x64 native, auto-updated) |
| **Local content loading** | `file:///...` URLs from `HKCU`/`HKLM` `ContentPath` (`KEY_WOW64_32KEY`) | `ICoreWebView2_3::SetVirtualHostNameToFolderMapping("vworlds.local", contentPath, ...)` -> serves `https://vworlds.local/Client/...` cleanly with working cookies, `localStorage`, `fetch()`, and ES modules |
| **Host-to-script API** | `<OBJECT CLASSID=...>` + `VWHtmlHelper` `#ptr_ptr` hash | `ICoreWebView2::AddHostObjectToScript` (`chrome.webview.hostObjects.<name>`) + `PostWebMessageAsJson` / `chrome.webview.postMessage` |
| **COM events -> script** | Automatic MSHTML `IConnectionPoint` dispatch -> `Sub obj_Event` or `<SCRIPT FOR= EVENT=>` | **Not automatic.** Native host advises `IVWClientSite` in C++ and pushes events via `PostWebMessageAsJson` (or JS callback `IDispatch`) |
| **Native 3D viewport** | Windowed `VWRenderView` OCX embedded inside HTML `<td>` | Native child `HWND` pane beside/synced to WebView2, or `ICoreWebView2CompositionController` DirectComposition layering over SDL3/DXGI |
| **User preferences & login params** | `InternetSetCookieA` + `document.cookie` | `localStorage` + `PostWebMessageAsJson` startup config (or `ICoreWebView2CookieManager` on `https://vworlds.local`) |
| **Scripting language** | VBScript + JScript (ES3) | Modern JavaScript (V8 / ES2024+) only — **no VBScript** |
| **Modals & popups** | `window.showModalDialog`/`showModelessDialog` + `VWHtml` `CHtmlWnd` | In-page HTML `<dialog>` / floating panels, or secondary WebView2 windows talking to the same native `VWorldsBridge` |

### 3.2 What Breaks Immediately in WebView2 (and Concrete Designs)

#### A. Zero `<OBJECT CLASSID=...>` ActiveX Support — Hosting the 3D Viewport & Visual Controls

Chromium cannot instantiate ActiveX controls. Across the 3 main clients, only **two** first-party OCXs are actually visual (`VWRenderView` and `VWSelfVw`; `ObjExplr` is Authoring/Studio-only). Every other first-party OCX (`VWClientOCX`/`ClientCtrl`, `AvatarList`, `Vwsound`, `Scriptocx`, `WebBrowserHelper`, `VWHtml`/`VWHtmlHelper`) is non-visual or popup-only and moves cleanly behind a single native C++ host facade.

For the **3D viewport** (`VWRenderView` / `d3drm.dll` / Lane E's SDL3 GPU renderer), there are two realistic WebView2 hosting architectures:

1. **Option 1 — Docked Native Child `HWND` Pane beside WebView2 UI Chrome (Recommended for v1):**
   - The top-level native Win32/MFC frame splits its client area into a native 3D child `HWND` (hosting `VWRenderView` via `CWnd::CreateControl`, identical to `renderhost.cpp:615`, or directly hosting Lane E's SDL3 GPU window) and adjacent WebView2 `HWND` pane(s) for menu/chat/avatar-list/sidebar — OR a single full-window WebView2 with the 3D child `HWND` positioned over an empty CSS layout slot via `ResizeObserver` -> `chrome.webview.postMessage({type:"viewportRect", x, y, w, h})` -> `SetWindowPos`.
   - **Trade-off ("HWND airspace"):** A native child `HWND` always draws on top of sibling WebView2 pixels, so HTML dropdown menus or `<dialog>` overlays cannot float *over* the 3D viewport without being clipped. **Mitigation:** In `Basic`, the menu bar, chat pane, and right sidebar are already non-overlapping docked strips (`cols=*,174`, `rows=*,150`); modal dialogs (`Options`, `LogOn`, `Directory`, `Profile`) can open either as lightweight secondary native/WebView2 popup windows or dock over the sidebar. Context menus on 3D things already use Win32 `TrackPopupMenu` inside `VWRenderView` (`vwmenu.cpp`), which floats over any `HWND` cleanly!
2. **Option 2 — `ICoreWebView2CompositionController` (DirectComposition) + SDL3/DXGI Swapchain (Target for seamless v2):**
   - Once Lane E delivers a modern DXGI/Direct3D11/SDL3-GPU swapchain, the host creates a DirectComposition visual tree (`IDCompositionDesktopDevice`) with the 3D swapchain visual on the bottom layer and the WebView2 visual (`ICoreWebView2CompositionController::put_RootVisualTarget`) on top with a transparent viewport cutout (`background: transparent`).
   - **Benefit:** Zero HWND airspace — HTML menus, whispers, tooltips, and dialogs composite with full alpha transparency directly over the live 3D world, and DPI scaling stays crisp.
   - **Cost:** Requires forwarding Win32 mouse/keyboard input to `CompositionController::SendMouseInput` and explicitly routing pointer events over the transparent viewport cutout to the 3D engine (roughly 3–5× more host plumbing than Option 1, and incompatible with legacy GDI/DirectDraw `d3drm.dll` clippers until Lane E's DXGI/SDL3 swapchain exists).
3. **Self-View (`VWSelfVw`):** Instead of fighting a second windowed DirectDraw/D2D OCX (`vwsfvwct.cpp`, which already had to be stubbed in `CMakeLists.txt:909` via `ddutil_stub.cpp` and crashed on logon before `e52b63a`), replace it in WebView2 with an HTML `<canvas>` or `<img>` fed by a small native helper on `VWorldsBridge` that reads the current avatar's sprite frame from `VWSYSTEM.SpriteManager.1` (or reads `.spr`/`.gif` directly via `https://vworlds.local/Avatar%20Graphics/...`).

#### B. Zero VBScript in Chromium

Edge WebView2 executes V8 JavaScript exclusively; `<SCRIPT LANGUAGE="VBScript">`, `<SCRIPT SRC="*.vbs">`, `vbscript:` URLs, and `setTimeout(..., "vbs")` are silently ignored. All client UI logic must be ported to JavaScript.

#### C. ActiveX Event Sinks (`Sub obj_Event` & `<SCRIPT FOR=... EVENT=...>`) Do Not Bridge Automatically

A critical WebView2 gotcha: **`AddHostObjectToScript` does NOT automatically bind COM `IConnectionPoint` dispinterface source events (`DIID__VWClientOCX` / `IID_DVwcliocxEvents`) to JavaScript `addEventListener`.** (WebView2's `addEventListener` on host proxies applies to WinRT / .NET event projections, not arbitrary ATL/MFC `IConnectionPoint` dispinterfaces.)

Furthermore, **`chrome.webview.hostObjects.sync.<name>` blocks the Chromium renderer thread across IPC**; if the native COM object fires a synchronous callback back into the WebView while JS is inside a `.sync` call, it causes a **cross-process re-entrancy deadlock**.

**Recommended event architecture:**
- Do **not** expose `VWClientOCX` directly to WebView2.
- Instantiate `VWSYSTEM.Client.1` directly in the native C++ host and advise `IID_IVWClientSite` in C++ (reusing the exact `CClientEventSink` pattern already proven in `renderhost/renderhost.cpp:81–136`).
- On every `IVWClientSite` callback (`OnConnect`, `OnDisconnect`, `OnUserConnect`, `OnUserDisconnect`, `OnUserReconnect`, `OnReport`, `OnTrace`, `OnUIEvent`), marshal to the UI thread and dispatch a structured JSON message via `ICoreWebView2::PostWebMessageAsJson(...)`:
  ```json
  { "event": "OnUIEvent", "fromId": 42, "fromName": "Alice", "name": "Tell", "args": ["hello"] }
  ```
- In JS, a single `window.chrome.webview.addEventListener("message", ...)` hub replaces `Client.vbs`'s `sarrWantsEventsList` + 8 implicit `Sub objClient_*` sinks, with zero COM proxy leaks and zero re-entrancy deadlocks.

#### D. `AddHostObjectToScript` COM Marshalling, `ByRef`, `SAFEARRAY`, and x64 Registration

Exposing raw `IWorld` / `IThing` / `IVWFrame` COM objects directly via `AddHostObjectToScript` hits four documented traps in this codebase:
1. **`ByRef` / `[out]` non-retval parameters are unsupported across WebView2's IPC proxy.** Measured in `vwcommon/*.idl`:
   - `vwcommon/vector.idl:68, 91` — `IVector::get([out] float* x, y, z)`, `GetEulerAngles([out] VARIANT* ...)`
   - `vwcommon/vwprop.idl:430–432` — `IPropertyMap::FirstItem([out] BSTR* name, [out] VARIANT* pvar, [out, retval] VARIANT_BOOL*)` and `NextItem`
   - `vwcommon/vwframe.idl:143–359` — 18 `Get*` methods (`GetPosition`, `GetOrientation`, `GetBoundingBox`, `GetLightColor`, `GetMeshMaterial`, etc.) using `[out] VARIANT*`
   - `vwcommon/isound.idl:58–86` — `Get2DData`, `Get3DData`
   - `vwcommon/dirserv.idl:43–80` — `GetStatus`, `FindUser`, `GetNextUser`
   - `vwcommon/cellprop.idl:91–130` — `GetBoundingBox`, `GetCenter`, `GetVertexXY`
2. **COM `SAFEARRAY`s and `IEnumVARIANT` (`For Each`):** `OnUIEvent` passes `VARIANT` arguments that are often `SAFEARRAY`s (see `Client_JS.htm:30` needing IE-only `new VBArray(arrXtra2).toArray()`, which does not exist in V8).
3. **Async vs. Sync IPC overhead:** Navigating `client.World.User.Container.Contents` through raw `hostObjects` incurs a cross-process IPC hop per property read (and async `await` on every hop, or UI freezes with `.sync`).
4. **64-bit COM registration dependency:** A 64-bit `webclient-wv2.exe` cannot load 32-bit in-proc COM DLLs (`vwsystem.dll`, `vwmm.dll`, `vwrendvw.dll`, `uictrl.dll`). It depends on **Lane D (x64 port)** and **Lane E (x64 SDL3 D3DRM)** landing first, plus updating `install.bat` / `register_all.bat` to register x64 DLLs with native `System32\regsvr32.exe` (instead of `SysWOW64\regsvr32.exe`) and dropping `KEY_WOW64_32KEY` from `webclient.cpp:79`.

**Design conclusion:** Build a single, narrow C++ **`VWorldsBridge`** facade (using JSON RPC over `chrome.webview.postMessage` / `PostWebMessageAsJson` or a clean async `AddHostObjectToScript` wrapper with return-by-value structs/JSON strings). It owns `IVWClient`, `CAvatarList` logic, `Vwsound`, `VWRenderView`, and the `IVWClientSite` sink in-process in C++, exposes coarse-grained operations (`connect`, `disconnect`, `getRoomSnapshot`, `say`, `emote`, `whisper`, `doGesture`, `getThingMenu`, `invokeThingMenuItem`, `getProperty`, `setProperty`, `listAvatars`, `createAvatar`, `evalScript`), and resolves all `ByRef`, `SAFEARRAY`, and `IEnumVARIANT` calls natively in C++. Note that this facade aligns directly with the API surface already designed in `tools/agent/vworlds_agent/session.py` (`docs/agent-hooks.md`).

#### E. Framesets, `.htc` Behaviors, `document.cookie`, and `VWHtml` Popups

- **`<FRAMESET>` + `top.*` (2,626 hits):** Collapse each client into a single HTML5 document using CSS Grid/Flexbox panes and ES modules. All inter-frame `top.sarrWantsEventsList` / `parent.*` coupling disappears completely.
- **`.htc` DHTML Behaviors (19 files):** Replace with standard CSS (`:hover`, `:active`) and small JS event-delegation helpers (~20–40 lines each).
- **`showModalDialog` / `showModelessDialog` (58 active calls):** Replace with HTML `<dialog>` / floating non-modal `<div>` panels (for chat/whisper/camera/profile) or secondary WebView2 windows sharing `VWorldsBridge`.
- **`document.cookie` on `file://` (63 hits):** Serve client assets via `SetVirtualHostNameToFolderMapping("vworlds.local", ...)` and store user prefs (`sintUseHWAcceleration`, `sblnPlaySoundFX`, `sstrUser`, etc.) in `localStorage` (plus pass CLI `--server`/`--world`/`--user` directly from C++ via startup JSON).
- **`tools/vwhtml/` & `module/system/avatar.cpp` (`Alert`/`Confirm`/`Prompt`):** Retire the `#%0X_%0X` raw pointer hash entirely. `CVWHtmlObject::ShowHTML`/`ShowURL` can either assign an opaque integer token to `(m_pclient, pdispArg)` in a C++ map (making it x64-safe even in classic mode) or — in WebView2 mode — emit structured `UIEvent` JSON (`Alert`, `Confirm`, `Prompt`) so the web client renders a native `<dialog>` and calls `QueryReturn` back through `VWorldsBridge`.

---

## 4. VBScript Deprecation Path & Phased Migration Plan

### 4.1 Microsoft's VBScript Deprecation Timeline

| Phase | Target Windows Release | Impact on VWorlds |
| --- | --- | --- |
| **Phase 1 (Current)** | Windows 11 24H2 / Server 2025 | VBScript is a Feature on Demand (FoD), **preinstalled and enabled by default**. Classic `webclient.exe`, `cscript.exe`, and `CScriptSite` (`vbscript.dll`) continue working out of the box. |
| **Phase 2 (~2027)** | Windows 11 2027 annual update (and Server 2028) | VBScript FoD becomes **disabled by default**. Fresh installs / feature upgrades will fail `CoCreateInstance(CLSID_VBScript)` (`REGDB_E_CLASSNOTREG`) unless the user manually runs `Add-WindowsCapability -Online -Name 'VBSCRIPT~~~~'` (elevated PowerShell) or enables it in *Settings -> System -> Optional features*. |
| **Phase 3 (Future)** | Post-Phase 2 Windows release | `vbscript.dll` is **permanently removed** from Windows. Both IE-hosted UI VBScript and OS-backed `IActiveScript` VBScript stop working with no OS toggle. |

### 4.2 Short-Term Track (Keep Existing Worlds & Classic Mode Working Today on x64)

1. **Actionable VBScript FoD diagnostics (small, high-value safety net):**
   - In `CScriptSite::CreateScriptEngine` (`vwcommon/scripts.cpp:593–599`) and `renderhost/renderhost.cpp:270–272`, detect `CoCreateInstance(CLSID_VBScript)` failure (`REGDB_E_CLASSNOTREG` / `0x80040154`) and surface a clear diagnostic explaining Phase 2 FoD installation (`Add-WindowsCapability -Online -Name 'VBSCRIPT~~~~'`).
   - Also fix the latent NULL pointer dereference at `vwcommon/scripts.cpp:643` (if `QueryInterface(IID_IActiveScriptParse)` fails, it calls `m_psp->Release()` on `NULL`).
2. **Keep classic IE `webclient.exe` untouched:** Ship any new WebView2 host as a sibling target (`webclient-wv2.exe`, leaving `webclient.exe` intact for regression testing and historical preservation while Windows still carries MSHTML/VBScript FoD).
3. **Assess `JScript` / `JScript9Legacy` in `vwcommon/scripts.cpp` (interim check, not end-state):**
   - `CScriptSite::ParseFile` (`vwcommon/scripts.cpp:917–948`) **already parses `$ENGINE={CLSID}`** via `CLSIDFromString`! In principle, external `.vbs`/`.scr` modules can already request another `IActiveScript` engine without changing the parser.
   - **Four specific blockers to fix/verify before relying on JScript in `CScriptSite`:**
     1. `vwobject/worldobj.cpp:1210, 4520–4533` hardcodes `":VBScript"` / `"VBScript"` in `get_Module` and `CreateInlineMethod` (rejects any other language with `VWOBJECT_E_MODULENOTEXIST`).
     2. `vwobject/methdobj.cpp:974–984` hardcodes `"VBScript"` when serializing inline methods to script (`// REVIEW: Todo: handle non-VBScript inline`).
     3. `vwcommon/scripts.cpp:601–677` mandates `IObjectSafety` with `INTERFACE_USES_SECURITY_MANAGER` on both `IActiveScript` and `IActiveScriptParse` — must be tested on Win11 24H2+ where Microsoft replaced classic `jscript.dll` (`{F414C260-6AC0-11CF-B6D1-00AA00BBBB58}`) by default with `jscript9legacy.dll` (known to have `SetScriptState` / `VT_I8` variant and cross-block context-persistence regressions on 24H2, requiring careful testing on Win64 `IActiveScriptParse64`).
     4. Even if `JScript9Legacy` works, Windows Active Scripting (`IActiveScript`) itself is legacy-maintenance-only. Treat `JScript9Legacy` as a low-cost validation step for multi-language `IWorld`, **not** as the permanent Phase 3 engine.
4. **Replace WSH `.vbs` automation scripts early (low effort, big Phase 2 win):**
   - Port the 7 active `.vbs` scripts under `scripts/` (`create_allworlds.vbs`, `create_desktopworld.vbs`, `create_world.vbs`, `agent_smoke.vbs`, `test_persistence.vbs`, `spuck.vbs`, `test_typelib.vbs` — 802 lines total) to Python (`pywin32`, matching `tools/agent/`) or PowerShell (`New-Object -ComObject VWSYSTEM.Client.1`) once x64 COM registration lands. That eliminates `cscript.exe` + `vbscript.dll` from world creation and CI smoke tests immediately.

### 4.3 Client UI Migration Track (WebView2 + JavaScript, Phased by Client)

| Phase | Target Client / Area | Current Footprint (VBS) | ActiveX Controls Replaced | Concrete Scope & Rough Effort |
| --- | --- | --- | --- | --- |
| **Phase 1 (First Port)** | **Text/MUD Client** (`content/Client/Text/MUD`) | 7 `.htm`, 9 `.vbs`, 1 `.htc` (**3,110 total / 2,002 code lines**) | `ClientCtrl`, `AvatarList`, `Scriptocx` (`WebBrowserHelper` unused) | Build `webclient-wv2.exe` shell + `VWorldsBridge` C++ facade (`IVWClient`, `IVWClientSite` -> `PostWebMessageAsJson`, `AvatarList`, optional `;` script eval) + single-page HTML/CSS/JS MUD client (chat log, MUD command parser from `mudchat.vbs`, LogOn/NewAvatar `<dialog>`s). **Zero 3D / sound / self-view complexity.** *Estimate: 1–2 weeks.* |
| **Phase 2** | **Basic 3D Client** (`content/Client/Basic`) | 30 `.htm`, 33 `.vbs`, 8 `.htc` (**10,519 total / 4,415 code lines**) | Above + `VWRenderView`, `Vwsound`, `VWSelfVw`, `WebBrowserHelper.TrackThingMenu`, `MSXML2.XMLHTTP` | Add native 3D viewport pane (Option 1 docked `HWND` first; Option 2 DirectComposition after Lane E), wire `Vwsound` natively in C++, render `VWSelfVw` sprite preview onto `<canvas>`, replace `TrackThingMenu` with JSON context menu, replace `DSListing.vbs`'s `MSXML2.XMLHTTP` with `fetch()`, convert 14 modal/modeless dialogs to HTML dialogs/panels, retire stale `webclient/html/` duplicate. *Estimate: 3–5 weeks (after Lane D + E).* |
| **Phase 3** | **Authoring / Full Client & Studio Core** (`content/Client/html` + `content/SDK/Editors`, `wizards`) | Authoring: 58 `.htm`, 15 `.vbs`, 4 `.htc`, 3 `.hta` (12,870 / 9,691 code); Studio: 105 `.htm`, 10 `.vbs` (22,102 / 18,012 code) | Above + `ObjExplr` (6 controls), `VWHtml`/`VWHtmlHelper`, `VWFileAccessTool`, `World/RoomWizHelper`, `tdc.ocx`, `fm20.dll`, `danim.dll`, `mcsitree.ocx`, IE Scriptlets | **Do not port legacy OCXs 1:1.** Build clean web Object Explorer / Property & Method inspector panels directly over `VWorldsBridge` JSON APIs; replace `tdc.ocx` CSV kits with `fetch()` + tiny CSV parser; replace `fm20.dll` & IE Scriptlets with standard HTML inputs; replace `VWHtml` `#ptr_ptr` popups with WebView2 dialogs. *Estimate: 6–10 weeks (incremental by panel).* |
| **Phase 4 (Optional / Selective)** | **Sample World Clients** (`DesktopWorld/Client`, `Chess`, `DynQ`) | `DesktopWorld`: 81 `.htm`, 9 `.vbs`, 5 `.htc` (11,304 / 6,908 code); `Chess` (759 VBS / 1,572 JS); `DynQ` (883 VBS) | `DesktopWorld` adds dead `RDS.DataControl` (3) & `comctl32.ocx` ProgressBar (1) | `Chess` already has a JS version (`Client_JS.htm`, easy bridge port). `DesktopWorld` works in `Basic` without its custom 1999 portal chrome; porting its bespoke HTML client requires dropping `RDS.DataControl` and IIS ASP pages. `ACK` (15 external unshipped OCX tags) is out of scope unless ACK OCX sources are ever found. |

### 4.4 Long-Term World Scripting Track (`IActiveScript` / `scrptobj.cpp` Beyond Phase 3)

Even after all UI clients move to WebView2 + JS, **worlds themselves execute VBScript** inside `serverV2.exe` and `vwsystem.dll` (`CScriptModuleObject` / `CScriptSite`) for object behaviors (`SDK/Library/vbmodules/*.vbs`, `DesktopWorld/vbmodules/*.vbs`, `Client/Exemplar/*/*.vbs`, and inline methods persisted inside `.vwc` checkpoints).

**Recommended architecture to survive Windows Phase 3 (complete `vbscript.dll` removal):**

1. **Introduce an internal `IVWScriptRuntime` seam inside `vwcommon/scripts.cpp` (`CScriptSite`):**
   - Keep the existing `IActiveScript` backend as Backend A (for backwards compatibility while VBScript FoD exists).
   - Add **Backend B: an embedded JavaScript engine — specifically QuickJS-ng (MIT license, C11, tiny footprint, native x64, zero OS DLLs)** — wired to VWorlds' `IDispatch` COM objects (`World`, `Self`, `IThing`, `IPropertyList`, `IPropertyMap`, `IVector`) through a lightweight C++ `IDispatch` <-> `JSValue` proxy (calling `GetIDsOfNames` / `Invoke`, automatically unpacking `SAFEARRAY`s and `IEnumVARIANT` for `for..of`, and honoring `CScriptSite`'s 2-second watchdog timeout via `JS_SetInterruptHandler` — cleaner and safer than the current `WatchThread` race!).
2. **Lift the `"VBScript"` hardcoding in `vwobject`:**
   - Extend `CWorldObject::get_Module` (`vwobject/worldobj.cpp:1210`) and `CreateInlineMethod` (`worldobj.cpp:4520`) to accept `"JavaScript"` / `"JS"` (synthesizing a `":JavaScript"` local module alongside `":VBScript"`), and update `CMethodObject::MarshallToScript` (`vwobject/methdobj.cpp:974–984`) to emit the actual language name.
   - Allow new world modules (`.js`) to run directly on QuickJS-ng with zero Windows scripting dependency.
3. **Legacy world compatibility via an in-process VBScript -> JS transpiler (for the in-world subset):**
   - Because the measured in-world VBScript corpus is tiny (**35 files, 3,195 code lines**) and completely avoids `On Error Resume Next`, `MsgBox`, `InputBox`, `ByRef`, `Execute`/`Eval`, and `Class` (see §2.3), a focused recursive-descent VBS->JS transpiler (~1,500–2,500 lines of C++ or build-time + runtime loader) can translate legacy `.vbs` world modules AND saved `.vwc` inline methods into JS on load for QuickJS-ng — letting existing worlds (`DesktopWorld`, `Tutorial`, `DoorPort`, `Chess`, user `.vwc` checkpoints) run unmodified forever, even after Microsoft deletes `vbscript.dll` from Windows!

---

## 5. Open Questions & Decisions Needed Before Porting

Before writing any Lane F porting code, please confirm these decisions:

1. **WebView2 SDK & Runtime distribution:** Are we happy taking the official Microsoft WebView2 C++ SDK (`Microsoft.Web.WebView2`, BSD-3-Clause loader headers/static `WebView2LoaderStatic.lib`, dynamically binding to the Evergreen WebView2 Runtime already preinstalled on Windows 10/11) inside this MSRSL fork? (Static-linking the MIT/BSD loader avoids shipping extra DLLs while relying on the OS Evergreen runtime.)
2. **Coexistence of classic `webclient.exe` and `webclient-wv2.exe`:** Confirm we should keep classic IE `webclient.exe` untouched as a legacy/reference target and build the WebView2 host as a new sibling executable (`webclient-wv2.exe`) with its own `content/Client-WV2/` (or `webclient-wv2/`) JS front-end so original 1999 HTML/VBS assets remain preserved verbatim.
3. **3D viewport hosting for `Basic` (Option 1 vs. Option 2):** Should `Basic` on WebView2 target **Option 1** (docked native child `HWND` pane — works immediately with `VWRenderView` as soon as Lane D/E land x64) first, deferring **Option 2** (`ICoreWebView2CompositionController` DirectComposition layering) until Lane E's SDL3/DXGI swapchain is mature?
4. **Client migration priority order:** Confirm the recommended sequence:
   1. `Text/MUD` (proves `webclient-wv2.exe` + `VWorldsBridge` + x64 COM + event bus without 3D);
   2. `scripts/*.vbs` -> Python/PowerShell (eliminates `cscript.exe` / VBScript from world creation & testing before 2027);
   3. `Basic` 3D client;
   4. Selective `Authoring` / Object Explorer panels (retiring `objexplr.dll` / `tdc.ocx` / `fm20.dll` / `VWHtml` for web UI rather than 1:1 porting Studio/ACK).
5. **World scripting engine choice (`IActiveScript` Phase 3 strategy):** Do you prefer **QuickJS-ng (MIT) + in-world VBS->JS transpiler** behind an internal `CScriptSite` abstraction (zero OS dependency, future-proof past Phase 3, potential Linux server path), or an interim Windows-only **`JScript9Legacy` `IActiveScript`** pass first?
6. **Stale `webclient/html/` cleanup & `CVWClientOCX` CLSID collision:** Should a small prep PR (separate from porting) retire the stale `webclient/html/` duplicate of `content/Client/Basic/` and clarify/deduplicate the `{D4898803-20EF-11D0-8A96-00A0C9082583}` registration collision between `vwsystem.dll` and `uictrl.dll`?
