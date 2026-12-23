// Exercise RenderView before OLE window activation. No registration or world.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <ole2.h>
#include <cstdio>
#include <cwchar>

namespace {
void check(bool ok, const char* expression, int line)
{
    if (!ok) {
        std::fprintf(stderr, "Control check failed at line %d (%s)\n", line, expression);
        ExitProcess(1);
    }
}
#define CHECK(expr) check(!!(expr), #expr, __LINE__)

void isolate(const wchar_t* directory)
{
    wchar_t label[96], file[MAX_PATH];
    swprintf_s(label, L"VWRenderCheck_%lu_%llu", GetCurrentProcessId(), GetTickCount64());
    HDESK desktop = CreateDesktopW(label, nullptr, nullptr, 0, 0x1ff, nullptr);
    CHECK(desktop && SetThreadDesktop(desktop));

    swprintf_s(file, L"%s\\%s.dat", directory, label);
    CHECK(GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES);
    HKEY hive;
    CHECK(!RegLoadAppKeyW(file, &hive, KEY_ALL_ACCESS, 0, 0));
    struct Redirect { HKEY key; const wchar_t* name; };
    Redirect roots[] = {{HKEY_CURRENT_USER, L"User"}, {HKEY_CLASSES_ROOT, L"Classes"},
                        {HKEY_LOCAL_MACHINE, L"Machine"}};
    for (const auto& root : roots) {
        HKEY proxy, mark;
        // Only create keys through the disposable hive. Verify each mapping by reading.
        CHECK(!RegCreateKeyExW(hive, root.name, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &proxy, nullptr));
        CHECK(!RegCreateKeyExW(proxy, label, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &mark, nullptr));
        RegCloseKey(mark);
        CHECK(!RegOverridePredefKey(root.key, proxy));
        CHECK(!RegOpenKeyExW(root.key, label, 0, KEY_READ, &mark));
        RegCloseKey(mark);
    }
    // The process owns this desktop, hive and redirects until it exits.
}

const CLSID renderView = {0x44fac783, 0x0ca4, 0x11d0,
                          {0x89, 0xa9, 0, 0xa0, 0xc9, 0x05, 0x41, 0x29}};

DWORD exercise(IClassFactory* factory)
{
    IOleObject* object = nullptr;
    CHECK(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&object))) && object);
    CLSID returned = {};
    CHECK(SUCCEEDED(object->GetUserClassID(&returned)) && returned == renderView);
    IDispatch* dispatch = nullptr;
    CHECK(SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&dispatch))) && dispatch);
    dispatch->Release();
    object->Release();

    DWORD count;
    CHECK(GetProcessHandleCount(GetCurrentProcess(), &count));
    return count;
}
} // namespace

int main()
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    wchar_t directory[MAX_PATH], path[MAX_PATH], loaded[MAX_PATH];
    DWORD size = GetCurrentDirectoryW(MAX_PATH, directory);
    CHECK(size && size < MAX_PATH - 60);
    const wchar_t* leaf = std::wcsrchr(directory, L'\\');
    constexpr wchar_t prefix[] = L"vwocx-check-";
    CHECK(leaf && !_wcsnicmp(leaf + 1, prefix, _countof(prefix) - 1));
    isolate(directory);
    std::printf("%u-bit private desktop and three private registry mappings verified\n",
                unsigned(sizeof(void*) * 8));
    CHECK(SUCCEEDED(OleInitialize(nullptr)));

    swprintf_s(path, L"%s\\vwrendvw.dll", directory);
    CHECK(!GetModuleHandleW(L"vwrendvw.dll"));
    HMODULE ocx = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    CHECK(ocx && GetModuleFileNameW(ocx, loaded, MAX_PATH) && !_wcsicmp(path, loaded));
    using GetFactory = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    using CanUnload = HRESULT(STDAPICALLTYPE*)();
    auto getFactory = reinterpret_cast<GetFactory>(GetProcAddress(ocx, "DllGetClassObject"));
    auto canUnload = reinterpret_cast<CanUnload>(GetProcAddress(ocx, "DllCanUnloadNow"));
    CHECK(getFactory && canUnload);
    IClassFactory* factory = nullptr;
    CHECK(SUCCEEDED(getFactory(renderView, IID_PPV_ARGS(&factory))) && factory);

    // Warm up MFC/OLE before measuring the same object lifetime repeatedly.
    DWORD baseline = 0;
    for (int i = 0; i < 4; ++i)
        baseline = exercise(factory);
    std::printf("IOleObject / CLSID / IDispatch, handles after 4 objects = %lu", baseline);
    bool stable = true;
    for (int i = 1; i <= 32; ++i) {
        DWORD count = exercise(factory);
        if (i % 8 == 0) {
            std::printf(", after %d = %lu", i + 4, count);
            if (count != baseline)
                stable = false;
        }
    }
    std::puts("");
    factory->Release();
    CHECK(canUnload() == S_OK);
    CHECK(FreeLibrary(ocx) && !GetModuleHandleW(L"vwrendvw.dll"));
    OleUninitialize();
    std::puts("PASS private class factory, 36 unhosted controls, clean OCX unload");
    std::puts(stable ? "PASS stable handle count" : "FAIL handle count changed");
    return stable ? 0 : 2;
}
