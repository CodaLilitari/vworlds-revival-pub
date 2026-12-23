// Private x64 build of Server Manager for OpenVWorlds Lab.
// Microsoft Research Source License, see ../license.txt.
#pragma once
#include "../vwcommon/portable_settings.h"
#include <shellapi.h>

namespace portable_server {
inline int port;
constexpr UINT_PTR watch = 0x5657;

inline bool stopping()
{
    if (GetFileAttributesW(L"stop") != INVALID_FILE_ATTRIBUTES)
        return true;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(L"heartbeat", GetFileExInfoStandard, &data))
        return true;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER a{}, b{};
    a.HighPart = now.dwHighDateTime;
    a.LowPart = now.dwLowDateTime;
    b.HighPart = data.ftLastWriteTime.dwHighDateTime;
    b.LowPart = data.ftLastWriteTime.dwLowDateTime;
    return a.QuadPart > b.QuadPart + 45ULL * 10000000;
}

inline void CALLBACK tick(HWND window, UINT, UINT_PTR timer, DWORD)
{
    if (stopping()) {
        ::KillTimer(window, timer);
        ::PostMessageW(window, WM_CLOSE, 0, 0);
    }
}

inline bool initialize()
{
    // This executable is started only inside a prepared Lab session.
    // Never try the registered server when a mapping is missing.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    wchar_t path[MAX_PATH], mode[16], bind[24];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, path);
    if (!n || n >= MAX_PATH || !wcsrchr(path, L'\\') ||
        wcsncmp(wcsrchr(path, L'\\') + 1, L"vwcheck-", 8) ||
        !LabLocalModule(L"openvworlds_server.exe") || stopping() ||
        GetFileAttributesW(L"worlds\\runtimecheck.vwc") == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(L"ready") != INVALID_FILE_ATTRIBUTES ||
        GetEnvironmentVariableW(L"VWORLDS_NET_MODE", mode, _countof(mode)) != 6 ||
        wcscmp(mode, L"modern") ||
        GetEnvironmentVariableW(L"VWORLDS_NET_BIND", bind, _countof(bind)) != 9 ||
        wcscmp(bind, L"127.0.0.1")) return false;

    int argc = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!args) return false;
    wchar_t* end = nullptr;
    long value = argc == 3 && !wcscmp(args[1], L"serve") ? wcstol(args[2], &end, 10) : 0;
    bool valid = end && !*end && value >= 1024 && value <= 65535;
    LocalFree(args);
    if (!valid) return false;
    port = static_cast<int>(value);
    const wchar_t* required[] = {L"VWSYSTEM.Server.1", L"VWSYSTEM.Room.1",
        L"VWSYSTEM.MultimediaEx.1", L"VWSTUDIO.StudioEx.1", L"VWEXEMP.FoundationExemplars.1"};
    for (auto name : required) {
        ACTCTX_SECTION_KEYED_DATA data{};
        data.cbSize = sizeof(data);
        if (!FindActCtxSectionStringW(0, nullptr, ACTIVATION_CONTEXT_SECTION_COM_PROGID_REDIRECTION,
                                     name, &data)) return false;
    }
    return LabSettings(L"server");
}

inline bool announce(HWND window)
{
    if (!LabLocalModule(L"vwsystem.dll") || !::SetTimer(window, watch, 200, tick))
        return false;
    HANDLE h = CreateFileW(L"ready", GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}
}
