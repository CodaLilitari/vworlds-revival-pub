// VWorlds COM loopback tests. Released under the Microsoft Research Source License.
// Use the matching DLL supplied by CMake. No registration or world data needed.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <atlbase.h>
#include <tlhelp32.h>
#include <psapi.h>
#if __has_include(<processsnapshot.h>)
#include <processsnapshot.h>
#define VW_HAVE_PROCESS_SNAPSHOT 1
#endif
#include <vwcomm.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <algorithm>
#include <vector>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d %s failed\n", __FILE__, __LINE__, #expr); exit(1); } } while (0)
#define HR(expr) do { HRESULT result_ = (expr); if (FAILED(result_)) { \
    fprintf(stderr, "%s:%d %s failed (0x%08lx)\n", __FILE__, __LINE__, #expr, result_); \
    exit(2); } } while (0)

using Factory = HRESULT (WINAPI *)(REFCLSID, REFIID, void**);
static Factory factory;
static HMODULE runtimeModule;
// vwsystem/vwsystem.idl
static constexpr CLSID bufferClass = {0x590D9881,0xA417,0x11CF,{0x9B,0xF0,0x00,0x80,0xC7,0xA5,0x6A,0x8A}};
static constexpr CLSID clientClass = {0x7736D441,0xDBD6,0x11CF,{0xA5,0x16,0x00,0xAA,0x00,0xB5,0x95,0xDB}};
static constexpr CLSID serverClass = {0x00F5F3D4,0x95A0,0x4e8e,{0x88,0xBA,0xC7,0xDB,0x1F,0x83,0x6C,0xCB}};

template<class T>
static CComPtr<T> create(REFCLSID id)
{
    CComPtr<IClassFactory> cf;
    HR(factory(id, IID_PPV_ARGS(&cf)));
    CComPtr<T> result;
    HR(cf->CreateInstance(nullptr, IID_PPV_ARGS(&result)));
    return result;
}

// Stack-owned notification sink. Each session checks that COM released its refs.
class Site : public IVWCommSite {
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    LONG refs = 1;
public:
    Site() { CHECK(ready); }
    ~Site() { CHECK(refs == 1); CloseHandle(ready); }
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
    HRESULT STDMETHODCALLTYPE OnMessageAvailable(IVWComm*) override { SetEvent(ready); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnMessageAvailable_T2(IVWComm*) override { SetEvent(ready); return S_OK; }

    CComPtr<IVWCommMessage> next(IVWComm* comm, int expected)
    {
        for (int i = 0; i < 6; ++i) {
            CComPtr<IVWCommMessage> msg;
            HR(comm->GetMessage(&msg));
            if (msg) {
                int status = -1;
                HR(msg->GetStatus(&status));
                if (status != expected) {
                    fprintf(stderr, "Expected status %d, received %d\n", expected, status);
                    exit(3);
                }
                return msg;
            }
            WaitForSingleObject(ready, 1000);
        }
        fprintf(stderr, "Timed out waiting for message status %d\n", expected);
        exit(3);
    }
};

static void sendValue(IVWCommConnection* conn, ULONG value)
{
    auto buf = create<IMarshallBuffer>(bufferClass);
    HR(buf->put_ULong(value));
    HR(conn->SendAsync(buf));
}

static void expectValue(Site& site, IVWComm* comm, ULONG expected)
{
    auto msg = site.next(comm, mscOk);
    CComPtr<IUnMarshallBuffer> in;
    HR(msg->GetData(&in));
    ULONG value = 0;
    HR(in->get_ULong(&value));
    CHECK(value == expected);
}

static int unusedPort(bool v6)
{
    SOCKET s = socket(v6 ? AF_INET6 : AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHECK(s != INVALID_SOCKET);
    sockaddr_in6 local6 = {};
    local6.sin6_family = AF_INET6;
    local6.sin6_addr = in6addr_loopback;
    sockaddr_in local4 = {};
    local4.sin_family = AF_INET;
    local4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    auto local = v6 ? reinterpret_cast<sockaddr*>(&local6) : reinterpret_cast<sockaddr*>(&local4);
    int size = v6 ? sizeof(local6) : sizeof(local4);
    CHECK(bind(s, local, size) == 0);
    CHECK(getsockname(s, local, &size) == 0);
    CHECK(closesocket(s) == 0);
    return ntohs(v6 ? local6.sin6_port : local4.sin_port);
}

static void session(bool v6, const char* mode)
{
    Site serverSite, clientSite;
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", "modern"));
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", v6 ? "::1" : "127.0.0.1"));
    auto server = create<IVWComm>(serverClass);
    HR(server->Initialize(&serverSite));
    const int port = unusedPort(v6);
    HR(server->Accept(port));

    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", mode));
    auto client = create<IVWComm>(clientClass);
    HR(client->Initialize(&clientSite));
    CComPtr<IVWCommConnection> conn;
    char host6[] = "[::1]", host4[] = "127.0.0.1";
    HR(client->Connect(v6 ? host6 : host4, port, VARIANT_FALSE, &conn));
    CComBSTR peer;
    HR(conn->get_SocketAddress(&peer));
    CHECK(peer && wcscmp(peer, v6 ? L"::1" : L"127.0.0.1") == 0);

    // Send immediately, before draining the server's connect notification.
    sendValue(conn, 0x01234567);
    auto msg = serverSite.next(server, mscConnect);
    CComPtr<IVWCommConnection> accepted;
    HR(msg->GetConnection(&accepted));
    msg.Release();
    expectValue(serverSite, server, 0x01234567);
    sendValue(accepted, 0x89abcdef);
    expectValue(clientSite, client, 0x89abcdef);

    HR(conn->Disconnect());
    conn.Release();
    accepted.Release();
    HR(client->Terminate());
    client.Release();
    HR(server->DisconnectAll());
    HR(server->Terminate());
    server.Release();
    printf("PASS %s client, modern IPv%d server, port %d\n", mode ? mode : "default", v6 ? 6 : 4, port);
}

// Connect clients one at a time so each accept is unambiguous. Keep all sockets
// active while the asynchronous workers exchange overlapping bursts.
struct Client {
    Site site;
    CComPtr<IVWComm> comm;
    CComPtr<IVWCommConnection> outgoing, incoming;

    void join(bool v6, int port, Site& siteOnServer, IVWComm* server, IVWComm* reuse = nullptr)
    {
        // A VWComm client accepts one Connect per initialization.
        if (reuse)
            comm = reuse;
        else
            comm = create<IVWComm>(clientClass);
        HR(comm->Initialize(&site));
        char host6[] = "[::1]", host4[] = "127.0.0.1";
        HR(comm->Connect(v6 ? host6 : host4, port, VARIANT_FALSE, &outgoing));
        auto notice = siteOnServer.next(server, mscConnect);
        HR(notice->GetConnection(&incoming));
        CHECK(incoming && outgoing);
    }

    void leave(Site& siteOnServer, IVWComm* server, bool serverCloses = false)
    {
        if (serverCloses) {
            HR(incoming->Disconnect());
            // VWComm reports EOF at the client as a read error.
            auto notice = site.next(comm, mscReadError);
            CComPtr<IVWCommConnection> peer;
            HR(notice->GetConnection(&peer));
            CHECK(peer == outgoing);
        } else {
            HR(outgoing->Disconnect());
            // A client-side transport close is a remote close to FastComm.
            auto notice = siteOnServer.next(server, mscDirtyDisconnect);
            CComPtr<IVWCommConnection> peer;
            HR(notice->GetConnection(&peer));
            CHECK(peer == incoming);
        }
        outgoing.Release();
        incoming.Release();
        HR(comm->Terminate());
        comm.Release();
    }
};

// Keep the COM identity across more lifetimes than VWComm's 32 reader slots.
// Each successful Connect must still have a working reader in both directions.
static void reuseClient()
{
    Site serverSite;
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", "modern"));
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", "127.0.0.1"));
    auto server = create<IVWComm>(serverClass);
    HR(server->Initialize(&serverSite));
    const int port = unusedPort(false);
    HR(server->Accept(port));

    Client client;
    auto same = create<IVWComm>(clientClass);
    for (ULONG n = 1; n <= 36; ++n) {
        CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", n % 2 ? "modern" : "legacy"));
        client.join(false, port, serverSite, server, same);
        CHECK(client.comm == same);
        sendValue(client.outgoing, 0x12340000UL + n);
        expectValue(serverSite, server, 0x12340000UL + n);
        sendValue(client.incoming, 0x45670000UL + n);
        expectValue(client.site, same, 0x45670000UL + n);
        client.leave(serverSite, server, (n % 4) >= 2);
    }
    HR(same->Terminate());
    same.Release();
    HR(server->Terminate());
    printf("PASS 36 lifetimes of one VWComm client, both close directions, 72 messages\n");
}

// Include messages that cross receive-buffer boundaries. The first word
// identifies direction, wave, client and sequence number, even across rejoins.
static ULONG payloadWords(ULONG tag)
{
    constexpr ULONG sizes[] = {1, 16, 128, 2051};
    return sizes[tag % 4];
}

static DWORD sendPacket(IVWCommConnection* conn, ULONG tag)
{
    auto out = create<IMarshallBuffer>(bufferClass);
    for (ULONG i = 0; i < payloadWords(tag); ++i)
        HR(out->put_ULong(tag + i));
    // VWComm encodes unsigned integers with a variable number of bytes.
    DWORD bytes = 0;
    HR(out->get_Length(&bytes));
    HR(conn->SendAsync(out));
    return bytes;
}

static void checkPacket(IVWCommMessage* msg, ULONG tag, DWORD expectedBytes)
{
    CComPtr<IUnMarshallBuffer> in;
    HR(msg->GetData(&in));
    CHECK(in);
    DWORD bytes = 0;
    HR(in->get_Length(&bytes));
    CHECK(bytes == expectedBytes);
    for (ULONG i = 0; i < payloadWords(tag); ++i) {
        ULONG word = 0;
        HR(in->get_ULong(&word));
        if (word != tag + i) {
            fprintf(stderr, "Packet %08lx, word %lu expected %08lx, received %08lx\n",
                    tag, i, tag + i, word);
            exit(4);
        }
    }
}

static void reportResources(const char* phase, bool details = false);

static void traffic(bool v6, bool serverCloses, int sessionSeconds, bool steady)
{
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", "modern"));
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", v6 ? "::1" : "127.0.0.1"));
    Site serverSite;
    auto server = create<IVWComm>(serverClass);
    HR(server->Initialize(&serverSite));
    const int port = unusedPort(v6);
    HR(server->Accept(port));
    constexpr int count = 3, burst = 16;
    // 4 bits for the burst index, 2 for the client and 25 for the wave.
    // Do not wrap packet identities after 128 seconds on long runs.
    static_assert(count <= 4 && burst <= 16);
    constexpr int reconnectInterval = 24;
    const bool paced = sessionSeconds > 0;
    const int waves = paced ? sessionSeconds + 1 : count + 1;
    Client clients[count];
    for (auto& c : clients)
        c.join(v6, port, serverSite, server);
    int rejoins = 0;
    const ULONGLONG start = GetTickCount64();
    for (int wave = 0; wave < waves; ++wave) {
        if (paced && wave)
            Sleep(1000);
        if (!steady && wave && (!paced || (wave % reconnectInterval == 0 && wave < waves - 1))) {
            // In a paced session keep the first connection up throughout.
            // Cycle both other clients before switching close direction.
            auto& c = clients[paced ? 1 + rejoins % (count - 1) : wave - 1];
            c.leave(serverSite, server, paced ? (rejoins / (count - 1)) % 2 != 0 : serverCloses);
            c.join(v6, port, serverSite, server);
            ++rejoins;
        }
        auto tag = [wave](int client, int seq) -> ULONG {
            return (static_cast<ULONG>(wave) << 6) | (client << 4) | seq;
        };
        constexpr ULONG fromServer = 0x80000000UL;
        DWORD toServerBytes[count][burst] = {}, toClientBytes[count][burst] = {};
        for (int seq = 0; seq < burst; ++seq) {
            for (int n = 0; n < count; ++n) {
                toServerBytes[n][seq] = sendPacket(clients[n].outgoing, tag(n, seq));
                toClientBytes[n][seq] = sendPacket(clients[n].incoming, fromServer | tag(n, seq));
            }
        }
        // TCP preserves each stream's order. Interleaving across peers is free.
        int received[count] = {};
        for (int i = 0; i < count * burst; ++i) {
            auto msg = serverSite.next(server, mscOk);
            CComPtr<IVWCommConnection> peer;
            HR(msg->GetConnection(&peer));
            int n = 0;
            while (n < count && clients[n].incoming != peer)
                ++n;
            CHECK(n < count && received[n] < burst);
            const int seq = received[n]++;
            checkPacket(msg, tag(n, seq), toServerBytes[n][seq]);
        }
        for (int n = 0; n < count; ++n) {
            auto& c = clients[n];
            for (int seq = 0; seq < burst; ++seq)
                checkPacket(c.site.next(c.comm, mscOk), fromServer | tag(n, seq), toClientBytes[n][seq]);
        }
        if (paced && (wave % reconnectInterval == 0 || wave == waves - 1)) {
            printf("IPv%d wave %d at %llu ms, %d rejoins\n", v6 ? 6 : 4,
                   wave, GetTickCount64() - start, rejoins);
            reportResources("Connected", true);
        }
    }
    const int expected = paced ? (sessionSeconds - 1) / reconnectInterval : count;
    CHECK(rejoins == (steady ? 0 : expected));
    for (auto& c : clients)
        c.leave(serverSite, server);
    HR(server->DisconnectAll());
    HR(server->Terminate());
    server.Release();
    const char* closes = steady ? "" : paced ? " after client and server closes" :
                         serverCloses ? " after server closes" : " after client closes";
    printf("PASS IPv%d port %d, %d clients, %d rejoins%s, %d packets each way\n",
           v6 ? 6 : 4, port, count, rejoins, closes, waves * count * burst);
}

struct HandleSample {
    DWORD threads = 0, events = 0, manual = 0, threadHandles = 0, sections = 0, other = 0;
    DWORD runtimeThreads = 0, represented = 0, extra = 0, otherLive = 0, unmatched = 0, unknown = 0;
    bool mapped = false;
};

// Keep the Windows 7 target. Resolve optional Windows 8.1+ snapshot APIs at
// runtime. Only walk the current process's handles. Never request object names.
static bool sampleHandles(HandleSample& result)
{
#ifdef VW_HAVE_PROCESS_SNAPSHOT
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    using Capture = DWORD (WINAPI*)(HANDLE, PSS_CAPTURE_FLAGS, DWORD, HPSS*);
    using Free = DWORD (WINAPI*)(HANDLE, HPSS);
    using CreateMarker = DWORD (WINAPI*)(const PSS_ALLOCATOR*, HPSSWALK*);
    using FreeMarker = DWORD (WINAPI*)(HPSSWALK);
    using Walk = DWORD (WINAPI*)(HPSS, PSS_WALK_INFORMATION_CLASS, HPSSWALK, void*, DWORD);
    using Query = DWORD (WINAPI*)(HPSS, PSS_QUERY_INFORMATION_CLASS, void*, DWORD);
    const auto capture = reinterpret_cast<Capture>(GetProcAddress(kernel, "PssCaptureSnapshot"));
    const auto release = reinterpret_cast<Free>(GetProcAddress(kernel, "PssFreeSnapshot"));
    const auto createMarker = reinterpret_cast<CreateMarker>(GetProcAddress(kernel, "PssWalkMarkerCreate"));
    const auto freeMarker = reinterpret_cast<FreeMarker>(GetProcAddress(kernel, "PssWalkMarkerFree"));
    const auto walk = reinterpret_cast<Walk>(GetProcAddress(kernel, "PssWalkSnapshot"));
    const auto query = reinterpret_cast<Query>(GetProcAddress(kernel, "PssQuerySnapshot"));
    if (!capture || !release || !createMarker || !freeMarker || !walk || !query)
        return false;

    HANDLE self = GetCurrentProcess();
    HPSS snapshot = nullptr;
    const auto flags = PSS_CAPTURE_HANDLES | PSS_CAPTURE_HANDLE_BASIC_INFORMATION |
                       PSS_CAPTURE_HANDLE_TYPE_SPECIFIC_INFORMATION | PSS_CAPTURE_THREADS;
    if (capture(self, flags, 0, &snapshot) != ERROR_SUCCESS)
        return false;
    PSS_THREAD_INFORMATION info = {};
    HPSSWALK marker = nullptr;
    bool complete = false;
    if (query(snapshot, PSS_QUERY_THREAD_INFORMATION, &info, sizeof(info)) == ERROR_SUCCESS &&
        createMarker(nullptr, &marker) == ERROR_SUCCESS) {
        result.threads = info.ThreadsCaptured;
        // Count handles to distinct live threads whose entry point belongs
        // to this test DLL. Snapshot both lists at once to avoid ID reuse
        // between observations. Do not open thread handles or log addresses.
        struct LiveThread { DWORD id; bool runtime; bool seen; };
        std::vector<LiveThread> live;
        for (DWORD i = 0; i < info.ThreadsCaptured && i < 16384; ++i) {
            PSS_THREAD_ENTRY row = {};
            if (walk(snapshot, PSS_WALK_THREADS, marker, &row, sizeof(row)) != ERROR_SUCCESS)
                break;
            HMODULE module = nullptr;
            bool inRuntime = row.Win32StartAddress &&
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCWSTR>(row.Win32StartAddress), &module) &&
                module == runtimeModule;
            live.push_back({row.ThreadId, inRuntime, false});
            if (inRuntime)
                ++result.runtimeThreads;
        }
        result.mapped = live.size() == info.ThreadsCaptured;
        CHECK(freeMarker(marker) == ERROR_SUCCESS);
        marker = nullptr;
        if (createMarker(nullptr, &marker) != ERROR_SUCCESS) {
            CHECK(release(self, snapshot) == ERROR_SUCCESS);
            return false;
        }
        // Upper limit even if a broken provider repeatedly returns entries.
        for (int i = 0; i < 16384; ++i) {
            PSS_HANDLE_ENTRY entry = {};
            DWORD status = walk(snapshot, PSS_WALK_HANDLES, marker, &entry, sizeof(entry));
            if (status != ERROR_SUCCESS) {
                complete = status == ERROR_NO_MORE_ITEMS;
                break;
            }
            if (entry.ObjectType == PSS_OBJECT_TYPE_EVENT) {
                ++result.events;
                if ((entry.Flags & PSS_HANDLE_HAVE_TYPE_SPECIFIC_INFORMATION) &&
                    entry.TypeSpecificInformation.Event.ManualReset)
                    ++result.manual;
            } else if (entry.ObjectType == PSS_OBJECT_TYPE_THREAD) {
                ++result.threadHandles;
                if (!(entry.Flags & PSS_HANDLE_HAVE_TYPE_SPECIFIC_INFORMATION)) {
                    ++result.unknown;
                    continue;
                }
                const auto& thread = entry.TypeSpecificInformation.Thread;
                auto it = std::find_if(live.begin(), live.end(),
                    [&](const LiveThread& t) { return t.id == thread.ThreadId; });
                if (thread.ProcessId != GetCurrentProcessId() || it == live.end())
                    ++result.unmatched;
                else if (!it->runtime)
                    ++result.otherLive;
                else if (it->seen)
                    ++result.extra;
                else {
                    ++result.represented;
                    it->seen = true;
                }
            } else if (entry.ObjectType == PSS_OBJECT_TYPE_SECTION)
                ++result.sections;
            else
                ++result.other;
        }
        CHECK(freeMarker(marker) == ERROR_SUCCESS);
    }
    CHECK(release(self, snapshot) == ERROR_SUCCESS);
    return complete;
#else
    return false;
#endif
}

static DWORD threadCount()
{
    DWORD threads = 0;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    CHECK(snapshot != INVALID_HANDLE_VALUE);
    THREADENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    CHECK(Thread32First(snapshot, &entry));
    do {
        if (entry.th32OwnerProcessID == GetCurrentProcessId())
            ++threads;
    } while (Thread32Next(snapshot, &entry));
    CloseHandle(snapshot);
    return threads;
}

static void reportResources(const char* phase, bool details)
{
    DWORD handles = 0;
    CHECK(GetProcessHandleCount(GetCurrentProcess(), &handles));
    PROCESS_MEMORY_COUNTERS_EX memory = {};
    CHECK(GetProcessMemoryInfo(GetCurrentProcess(),
          reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)));
    HandleSample sample;
    const bool measured = details && sampleHandles(sample);
    printf("%s: %lu handles, %lu threads, %zu KiB private\n",
           phase, handles, measured ? sample.threads : threadCount(), memory.PrivateUsage / 1024);
    if (measured)
        printf("Handle types: %lu events (%lu known manual), %lu thread handles, %lu sections, %lu other\n",
               sample.events, sample.manual, sample.threadHandles, sample.sections, sample.other);
    else if (details)
        printf("Handle types unavailable\n");
    if (measured && sample.mapped) {
        CHECK(sample.represented <= sample.runtimeThreads);
        CHECK(sample.represented + sample.extra + sample.otherLive +
              sample.unmatched + sample.unknown == sample.threadHandles);
        printf("Thread targets: %lu/%lu runtime threads represented, %lu duplicates, "
               "%lu other live, %lu unmatched, %lu unknown\n",
               sample.represented, sample.runtimeThreads, sample.extra,
               sample.otherLive, sample.unmatched, sample.unknown);
    }
}

// FastComm workers signal queue completion just before their thread returns.
// A final snapshot may catch that short interval. Check for actual survivors
// before starting another session or unloading the DLL in this test process.
static void checkDrain(bool v6)
{
    const ULONGLONG start = GetTickCount64();
    DWORD initial = 0, samples = 0;
    for (;;) {
        HandleSample current;
        if (!sampleHandles(current) || !current.mapped) {
            printf("SKIP thread drain: Windows snapshot data unavailable\n");
            return;
        }
        if (++samples == 1)
            initial = current.runtimeThreads;
        const auto elapsed = GetTickCount64() - start;
        if (!current.runtimeThreads) {
            printf("Drain IPv%d: %lu initial, 0 remaining in %llu ms (%lu samples)\n",
                   v6 ? 6 : 4, initial, elapsed, samples);
            // A shutdown measurement can include workers still exiting.
            // Record a comparable sample only after observing zero workers.
            reportResources(v6 ? "Post-drain IPv6" : "Post-drain IPv4", true);
            return;
        }
        if (elapsed >= 3000) {
            fprintf(stderr, "IPv%d: %lu runtime threads still present after %llu ms\n",
                    v6 ? 6 : 4, current.runtimeThreads, elapsed);
            exit(4);
        }
        Sleep(10);
    }
}

int wmain(int argc, wchar_t** argv)
{
    const bool soak = argc == 3 && wcscmp(argv[2], L"--soak") == 0;
    const bool steady = (argc == 3 || argc == 4) && wcscmp(argv[2], L"--steady") == 0;
    const bool paced = steady || ((argc == 3 || argc == 4) && wcscmp(argv[2], L"--session") == 0);
    int sessionSeconds = paced ? 120 : 0;
    if (paced && argc == 4) {
        wchar_t* end = nullptr;
        const long seconds = wcstol(argv[3], &end, 10);
        if (*end || seconds < 120 || seconds > 86400) {
            fprintf(stderr, "Use --session or --steady with 120 to 86400 seconds per address family.\n");
            return 1;
        }
        sessionSeconds = static_cast<int>(seconds);
    }
    const bool endurance = soak || (argc == 3 && wcscmp(argv[2], L"--endurance") == 0);
    const bool serverCloses = argc == 3 && wcscmp(argv[2], L"--server-close") == 0;
    CHECK(argc == 2 || paced || endurance || serverCloses || (argc == 3 && wcscmp(argv[2], L"--traffic") == 0));
    setvbuf(stdout, nullptr, _IONBF, 0);
    HR(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    auto dll = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    CHECK(dll);
    runtimeModule = dll;
    factory = reinterpret_cast<Factory>(GetProcAddress(dll, "DllGetClassObject"));
    CHECK(factory);
    if (paced)
        reportResources("Before IPv4", true);
    const int iterations = argc == 2 ? 3 : (soak ? 96 : endurance ? 32 : 1);
    for (int i = 0; i < iterations; ++i) {
        printf("Iteration %d/%d\n", i + 1, iterations);
        if (argc == 2) {
            session(false, nullptr);
            session(false, "legacy");
            session(false, "modern");
            session(true, "modern");
        } else {
            const bool dropFromServer = serverCloses || (endurance && i % 2 == 1);
            traffic(false, dropFromServer, sessionSeconds, steady);
            if (paced)
                reportResources("After IPv4 shutdown", true);
            if (paced || endurance)
                checkDrain(false);
            traffic(true, dropFromServer, sessionSeconds, steady);
        }
        reportResources(paced ? "After IPv6 shutdown" : "After shutdown", paced);
        if (paced || endurance)
            checkDrain(true);
    }
    if (argc == 2)
        reuseClient();
    CoUninitialize();
    FreeLibrary(dll);
}
