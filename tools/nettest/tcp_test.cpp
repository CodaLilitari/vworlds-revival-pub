// VWorlds TCP tests. Released under the Microsoft Research Source License.
#include <vw_tcp.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d %s failed (Winsock %d)\n", __FILE__, __LINE__, #expr, WSAGetLastError()); \
    exit(1); } } while (0)

using VWNet::SocketKind;

static void settings()
{
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", "legacy"));
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", nullptr));
    CHECK(!VWNet::ModernEnabled());
    for (auto s : {"legacy", "unknown", "modern ", "modern-but-not-exact"}) {
        CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", s));
        CHECK(!VWNet::ModernEnabled());
    }
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_MODE", "MoDeRn"));
    CHECK(VWNet::ModernEnabled());
    int length, port = 2525;
    CHECK(VWNet::SplitAuthority("localhost", length, port) && length == 9 && port == 2525);
    CHECK(VWNet::SplitAuthority("[::1]", length, port) && length == 5 && port == 2525);
    CHECK(VWNet::SplitAuthority("[::1]:4433", length, port) && length == 5 && port == 4433);
    CHECK(VWNet::SplitAuthority("127.0.0.1:65535", length, port) && length == 9 && port == 65535);
    for (auto s : {"", ":80", "[::1", "::1", "[::1]x", "host:", "host:65536", "host:0",
                   "host:-1", "host:8080abc", "[::1]:9876543210"})
        CHECK(!VWNet::SplitAuthority(s, length, port));

    for (auto s : {"local", "127.0.0.1-incorrect"}) {
        CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", s));
        auto kind = SocketKind::ModernListener;
        CHECK(VWNet::OpenSocket(kind) == INVALID_SOCKET && WSAGetLastError() == WSAEINVAL);
    }
    auto legacy = SocketKind::Legacy;
    SOCKET s = VWNet::OpenSocket(legacy);
    CHECK(s != INVALID_SOCKET && legacy == SocketKind::Legacy);
    // Check the old all-interface IPv4 bind without ever listening on it.
    CHECK(VWNet::BindListener(s, legacy, 0) == 0);
    sockaddr_in local = {};
    int size = sizeof(local);
    CHECK(getsockname(s, reinterpret_cast<sockaddr*>(&local), &size) == 0);
    CHECK(local.sin_family == AF_INET && local.sin_addr.s_addr == INADDR_ANY);
    CHECK(closesocket(s) == 0);
}

static void checkOptions(SOCKET s)
{
    int value = 0, size = sizeof(value);
    CHECK(getsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&value), &size) == 0 && value);
    CHECK(getsockopt(s, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<char*>(&value), &size) == 0 && value);
}

static void exchange(const char* binding, const char* host, int family)
{
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", binding));
    auto kind = SocketKind::ModernListener;
    SOCKET listener = VWNet::OpenSocket(kind);
    CHECK(listener != INVALID_SOCKET);
    if (!strcmp(binding, "any")) {
        // Exercise dual-stack AcceptEx on mapped IPv4 loopback only.
        CHECK(kind == SocketKind::ModernDual);
        sockaddr_in6 mapped = {};
        mapped.sin6_family = AF_INET6;
        CHECK(InetPtonA(AF_INET6, "::ffff:127.0.0.1", &mapped.sin6_addr) == 1);
        CHECK(bind(listener, reinterpret_cast<sockaddr*>(&mapped), sizeof(mapped)) == 0);
    } else {
        CHECK(VWNet::BindListener(listener, kind, 0) == 0);
    }
    sockaddr_storage local = {}, peer = {};
    int size = sizeof(local);
    CHECK(getsockname(listener, reinterpret_cast<sockaddr*>(&local), &size) == 0);
    char address[128];
    CHECK(!VWNet::NumericHost(local, address, sizeof(address)));
    CHECK(!strcmp(address, !strcmp(binding, "any") ? "::ffff:127.0.0.1" : binding));
    const int port = ntohs(local.ss_family == AF_INET6
        ? reinterpret_cast<sockaddr_in6*>(&local)->sin6_port
        : reinterpret_cast<sockaddr_in*>(&local)->sin_port);
    CHECK(listen(listener, 1) == 0);

    // The accepted socket must use the listener's family after settings change.
    CHECK(SetEnvironmentVariableA("VWORLDS_NET_BIND", "invalid"));
    SOCKET accepted = VWNet::OpenSocket(kind);
    CHECK(accepted != INVALID_SOCKET);
    OVERLAPPED op = {};
    op.hEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    CHECK(op.hEvent);
    constexpr DWORD bytes = sizeof(sockaddr_storage) + 16;
    char addresses[2 * bytes];
    DWORD received = 0, flags = 0;
    CHECK(AcceptEx(listener, accepted, addresses, 0, bytes, bytes, &received, &op)
          || WSAGetLastError() == WSA_IO_PENDING);
    SOCKET client = VWNet::Connect(host, port, peer);
    CHECK(client != INVALID_SOCKET && peer.ss_family == family);
    CHECK(WaitForSingleObject(op.hEvent, 3000) == WAIT_OBJECT_0);
    CHECK(WSAGetOverlappedResult(listener, &op, &received, FALSE, &flags));
    CHECK(setsockopt(accepted, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT,
                     reinterpret_cast<const char*>(&listener), sizeof(listener)) == 0);
    VWNet::TuneConnectedSocket(accepted);
    checkOptions(client);
    checkOptions(accepted);
    CHECK(VWNet::NumericHost(peer, address, sizeof(address)) == 0);
    CHECK(!strcmp(address, family == AF_INET6 ? "::1" : "127.0.0.1"));
    CHECK(send(client, "A", 1, 0) == 1 && recv(accepted, address, 1, 0) == 1 && address[0] == 'A');
    CHECK(send(accepted, "B", 1, 0) == 1 && recv(client, address, 1, 0) == 1 && address[0] == 'B');
    CHECK(CloseHandle(op.hEvent));
    CHECK(closesocket(client) == 0);
    CHECK(closesocket(accepted) == 0);
    CHECK(closesocket(listener) == 0);
    printf("PASS %s listener, %s client\n", binding, host);
}

int main()
{
    WSADATA wsa;
    CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    settings();
    exchange("127.0.0.1", "127.0.0.1", AF_INET);
    exchange("127.0.0.1", "localhost", AF_INET);
    exchange("::1", "[::1]", AF_INET6);
    exchange("any", "127.0.0.1", AF_INET);
    CHECK(WSACleanup() == 0);
}
