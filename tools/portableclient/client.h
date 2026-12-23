// Optional registration-free RenderHost experiment. Local test worlds only.
#pragma once
#include <initializer_list>

static bool g_labSession = false;
static constexpr UINT ShowInspector = 0xa007;

static bool SessionEnding()
{
    WIN32_FILE_ATTRIBUTE_DATA pulse = {};
    if (GetFileAttributesW(L"leave") != INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(L"stop") != INVALID_FILE_ATTRIBUTES ||
        !GetFileAttributesExW(L"heartbeat", GetFileExInfoStandard, &pulse)) return true;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER a = {}, b = {};
    a.HighPart = now.dwHighDateTime;
    a.LowPart = now.dwLowDateTime;
    b.HighPart = pulse.ftLastWriteTime.dwHighDateTime;
    b.LowPart = pulse.ftLastWriteTime.dwLowDateTime;
    return a.QuadPart > b.QuadPart + 45ULL * 10000000;
}

static bool PrivateSession(const CString& world, const CString& user, const CString& avatar)
{
    wchar_t path[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, path);
    if (!n || n >= MAX_PATH || !wcsrchr(path, L'\\') ||
        wcsncmp(wcsrchr(path, L'\\') + 1, L"vwcheck-", 8) ||
        path[0] == L'\\' || SessionEnding() ||
        world != "RuntimeCheck" || user != "Visitor" || avatar != "default.spr" ||
        GetFileAttributesW(L"view-ready") != INVALID_FILE_ATTRIBUTES) return false;
    for (auto file : {L"ready", L"worlds\\RuntimeCheck.vwc", L"content\\Avatar Graphics\\default.spr",
                      L"content\\Client\\Shared\\lobby.x", L"content\\Client\\Shared\\gallery.x"}) {
        DWORD attributes = GetFileAttributesW(file);
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    }
    return true;
}

// In Lab sessions Explorer is an inspector. Keep tree selection, scrolling,
// sorting and column sizing. Legacy context menus can load modules or edit
// the world's content paths, and even a single click can start a value editor.
static bool InspectorInput(const MSG* msg)
{
    switch (msg->message) {
    case WM_CONTEXTMENU: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK: case WM_CHAR: case WM_SYSCHAR:
    case WM_PASTE: case WM_CUT: case WM_CLEAR: case WM_DROPFILES:
        return true;
    case WM_KEYDOWN: case WM_KEYUP:
        return msg->wParam != VK_TAB &&
            (msg->wParam < VK_PRIOR || msg->wParam > VK_DOWN);
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: {
        wchar_t name[64] = {};
        GetClassNameW(msg->hwnd, name, _countof(name));
        return !_wcsicmp(name, L"SysListView32");
    }
    default:
        return false;
    }
}

static bool ArrangeInspector(HWND frame, HWND explorer)
{
    HMENU menu = CreateMenu();
    if (!menu) return false;
    if (!AppendMenuW(menu, MF_STRING, ShowInspector, L"&Object Explorer") || !SetMenu(frame, menu)) {
        DestroyMenu(menu);
        return false;
    }
    SetWindowTextW(explorer, L"VWorlds Object Explorer - Inspect only");
    SetWindowLongPtrW(explorer, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(frame));
    MONITORINFO info = {sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromWindow(frame, MONITOR_DEFAULTTONEAREST), &info)) return false;
    CRect area(info.rcWork);
    int height = min(700, max(480, area.Height() - 24));
    int width = min(800, max(640, area.Width() - 460));
    int right = min(430, max(320, area.Width() - width - 30));
    int x = area.left + max(0, (area.Width() - width - right - 6) / 2);
    int y = area.top + max(0, (area.Height() - height) / 2);
    return MoveWindow(frame, x, y, width, height, TRUE) &&
           MoveWindow(explorer, min(x + width + 6, area.right - right), y, right, height, TRUE);
}

static bool PortableClientReady()
{
    // The unattended fixture sets an exact desktop name. Never show a frame
    // on the interactive desktop if the fixture's CreateProcess call failed.
    wchar_t required[128] = {};
    DWORD n = GetEnvironmentVariableW(L"VW_TEST_DESKTOP", required, _countof(required));
    if (n) {
        wchar_t actual[128] = {};
        DWORD needed = 0;
        if (n >= _countof(required) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                                       actual, sizeof actual, &needed) ||
            wcscmp(required, actual)) return false;
    }
    if (!LabLocalModule(L"renderhost.exe") ||
        !SetEnvironmentVariableA("VWORLDS_NET_MODE", "modern") ||
        !SetEnvironmentVariableA("VWORLDS_NET_BIND", "127.0.0.1")) return false;
    const wchar_t* ids[] = {
        L"VWSYSTEM.Client.1", L"VWSYSTEM.Room.1", L"VWSYSTEM.MultimediaEx.1",
        L"VWSTUDIO.StudioEx.1", L"VWEXEMP.FoundationExemplars.1",
        L"VWSYSTEM.RenderRoot.1", L"VWSYSTEM.Render3D.1", L"VWSYSTEM.Render2D.1",
        L"VWSYSTEM.Frame.1", L"VWSYSTEM.PickData.1", L"VWSYSTEM.PickTool.1",
        L"VWSYSTEM.NavigationTool3D.1"
    };
    for (auto id : ids) {
        ACTCTX_SECTION_KEYED_DATA data = {};
        data.cbSize = sizeof data;
        if (!FindActCtxSectionStringW(0, nullptr, ACTIVATION_CONTEXT_SECTION_COM_PROGID_REDIRECTION,
                                     id, &data)) return false;
    }
    const CLSID* controls[] = { &CLSID_VWRenderView, &CLSID_ThingTree, &CLSID_TPList };
    for (auto clsid : controls) {
        ACTCTX_SECTION_KEYED_DATA data = {};
        data.cbSize = sizeof data;
        if (!FindActCtxSectionGuid(0, nullptr, ACTIVATION_CONTEXT_SECTION_COM_SERVER_REDIRECTION,
                                   clsid, &data)) return false;
    }
    return true;
}

static bool PortableClientArgs(const CString& server, const CString& world,
                               const CString& user, const CString& avatar)
{
    auto valid = [](const CString& name) {
        return !name.IsEmpty() && name.GetLength() <= 48 &&
               name.SpanIncluding("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == name;
    };
    const CString prefix = "127.0.0.1:";
    if (server.Left(prefix.GetLength()) != prefix || !valid(world) || !valid(user))
        return false;
    const CString port = server.Mid(prefix.GetLength());
    if (port.IsEmpty() || port.GetLength() > 5 || port.SpanIncluding("0123456789") != port ||
        atoi(port) < 1 || atoi(port) > 65535) return false;
    return avatar.IsEmpty() || (avatar.Right(4).CompareNoCase(".spr") == 0 &&
                               valid(avatar.Left(avatar.GetLength() - 4)));
}

static bool PortableClientModules()
{
    return LabLocalModule(L"vwsystem.dll") && LabLocalModule(L"vwmm.dll") &&
           LabLocalModule(L"vwrendvw.dll") && LabLocalModule(L"d3drm.dll") &&
           LabLocalModule(L"objexplr.dll");
}
