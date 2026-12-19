// FastComm's pools outlive individual listeners. Exercise their DLL unload
// path in one process without touching COM registration.
#include <winsock2.h>
#include <atlbase.h>
#include <vwcomm.h>
#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Line %d: %s failed\n", __LINE__, #expr); exit(1); } } while (0)

// A listener with no clients still posts pending AcceptEx requests.
class Site : public IVWCommSite {
    LONG refs = 1;
public:
    ~Site() { CHECK(refs == 1); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override
    {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != __uuidof(IVWCommSite)) return E_NOINTERFACE;
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return InterlockedDecrement(&refs); }
    HRESULT STDMETHODCALLTYPE OnMessageAvailable(IVWComm*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnMessageAvailable_T2(IVWComm*) override { return S_OK; }
};

static void listenOnce(HMODULE module, bool v6)
{
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", v6 ? "::1" : "127.0.0.1"));
    static constexpr CLSID serverClass = {0x00F5F3D4,0x95A0,0x4e8e,{0x88,0xBA,0xC7,0xDB,0x1F,0x83,0x6C,0xCB}};
    using Factory = HRESULT (WINAPI *)(REFCLSID, REFIID, void**);
    auto getClass = reinterpret_cast<Factory>(GetProcAddress(module, "DllGetClassObject"));
    CHECK(getClass);
    Site site;
    CComPtr<IClassFactory> factory;
    CComPtr<IVWComm> server;
    CHECK(SUCCEEDED(getClass(serverClass, IID_PPV_ARGS(&factory))));
    CHECK(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&server))));
    CHECK(SUCCEEDED(server->Initialize(&site)));
    CHECK(SUCCEEDED(server->Accept(0))); // Let Windows assign a port.
    CHECK(SUCCEEDED(server->Terminate()));
}

static size_t busyNodeSizes()
{
    // CLockFreeStackNode holds the two stack links and one data pointer.
    // HeapWalk cannot distinguish unrelated blocks of the same size.
    const HANDLE heap = GetProcessHeap();
    size_t count = 0;
    PROCESS_HEAP_ENTRY entry{};
    CHECK(HeapLock(heap));
    while (HeapWalk(heap, &entry)) {
        if ((entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) && entry.cbData == 3 * sizeof(void*))
            ++count;
    }
    DWORD error = GetLastError();
    CHECK(HeapUnlock(heap));
    CHECK(error == ERROR_NO_MORE_ITEMS);
    return count;
}

int wmain(int argc, wchar_t** argv)
{
    CHECK(argc == 2);
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", "modern"));
    size_t warm = 0, last = 0;
    for (int i = 0; i < 8; ++i) {
        CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        auto module = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        CHECK(module);
        listenOnce(module, i % 2 != 0);
        using Unload = HRESULT (WINAPI *)();
        auto canUnload = reinterpret_cast<Unload>(GetProcAddress(module, "DllCanUnloadNow"));
        CHECK(canUnload && canUnload() == S_OK);
        CoUninitialize();
        CHECK(FreeLibrary(module));
        CHECK(!GetModuleHandleW(L"vwsystem.dll"));
        last = busyNodeSizes();
        printf("IPv%d unload %d: %zu busy %zu-byte blocks\n", i % 2 ? 6 : 4, i + 1, last, 3 * sizeof(void*));
        if (i == 1) warm = last;
    }
    // Allow normal first-use noise. A leaked listener pool per reload adds
    // hundreds of blocks across the three remaining address-family pairs.
    CHECK(last <= warm + 32);
    puts("PASS FastComm listener DLL reloads");
    return 0;
}
