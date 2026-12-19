// Process-local settings for the opt-in OpenVWorlds executables.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>

static bool LabLocalModule(const wchar_t* name)
{
    wchar_t expected[MAX_PATH], actual[MAX_PATH];
    HMODULE module = GetModuleHandleW(name);
    DWORD a = GetFullPathNameW(name, MAX_PATH, expected, nullptr);
    DWORD b = GetModuleFileNameW(module, actual, MAX_PATH);
    return module && a && b && a < MAX_PATH && b < MAX_PATH && !_wcsicmp(expected, actual);
}

static bool LabSettings(const wchar_t* role = L"view")
{
    // Load the Winsock providers before isolating the process registry.
    WSADATA ws = {};
    if (WSAStartup(MAKEWORD(2,2), &ws) != 0) return false;
    SOCKET probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (probe == INVALID_SOCKET) return false;
    closesocket(probe);
    addrinfo* result = nullptr;
    if (getaddrinfo("127.0.0.1", "0", nullptr, &result)) return false;
    freeaddrinfo(result);

    // The application hive and redirected keys live until this process exits.
    // Only use handles into this hive for writes, even during setup.
    wchar_t path[MAX_PATH];
    DWORD size = GetCurrentDirectoryW(MAX_PATH, path);
    if (!size || size > MAX_PATH - 48) return false;
    wchar_t file[MAX_PATH];
    swprintf_s(file, L"%s\\%s-%lu.dat", path, role, GetCurrentProcessId());
    HKEY hive;
    if (RegLoadAppKeyW(file, &hive, KEY_ALL_ACCESS, 0, 0)) return false;
    struct Redirect { HKEY key; const wchar_t* name; };
    Redirect roots[] = {{HKEY_CURRENT_USER,L"User"}, {HKEY_CLASSES_ROOT,L"Classes"},
                        {HKEY_LOCAL_MACHINE,L"Machine"}};
    for (const auto& root : roots) {
        HKEY proxy;
        if (RegCreateKeyExW(hive, root.name, 0, nullptr, 0, KEY_ALL_ACCESS,
                            nullptr, &proxy, nullptr) ||
            RegOverridePredefKey(root.key, proxy)) return false;
    }
    HKEY paths;
    if (RegCreateKeyExW(hive, L"User\\Software\\Microsoft\\V-Worlds\\Paths", 0, nullptr,
                        0, KEY_ALL_ACCESS, nullptr, &paths, nullptr)) return false;
    struct Setting { const wchar_t *name, *folder; };
    Setting settings[] = {{L"WorldPath", L"worlds"}, {L"ContentPath", L"content"},
                          {L"AvatarGraphicsPath", L"content\\Avatar Graphics"}};
    for (const auto& item : settings) {
        wchar_t value[MAX_PATH];
        swprintf_s(value, L"%s\\%s\\", path, item.folder);
        if (RegSetValueExW(paths, item.name, 0, REG_SZ, (BYTE*)value,
                           DWORD((wcslen(value)+1)*sizeof(wchar_t)))) return false;
    }
    RegCloseKey(paths);
    return true;
}
