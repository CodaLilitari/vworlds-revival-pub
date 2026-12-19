// VWorlds TCP transport. Released under the Microsoft Research Source License.
#include "vw_tcp.h"
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <cstdio>
#include <cstring>

namespace VWNet {
bool ModernEnabled()
{
    char mode[16] = {};
    const DWORD len = GetEnvironmentVariableA("VWORLDS_NET_MODE", mode, sizeof(mode));
    return len == 6 && _stricmp(mode, "modern") == 0;
}

bool SplitAuthority(const char* authority, int& hostLength, int& port)
{
    if (!authority || !*authority)
        return false;
    const char* end = authority;
    if (*end == '[') {
        const char* close = strchr(authority, ']');
        const char* colon = strchr(authority, ':');
        if (!close || !colon || colon >= close)
            return false;
        end = close + 1;
        if (*end && *end != ':')
            return false;
    } else {
        end += strcspn(authority, ":");
        if (end == authority)
            return false;
    }
    hostLength = static_cast<int>(end - authority);
    if (!*end)
        return true;

    int parsed = 0;
    for (++end; *end; ++end) {
        if (*end < '0' || *end > '9')
            return false;
        parsed = parsed * 10 + (*end - '0');
        if (parsed > 65535)
            return false;
    }
    if (!parsed)
        return false;
    port = parsed;
    return true;
}

SOCKET OpenSocket(SocketKind& kind)
{
    if (kind == SocketKind::Legacy)
        return socket(AF_INET, SOCK_STREAM, 0);
    if (kind == SocketKind::ModernListener) {
        char bindMode[16] = {};
        const DWORD len = GetEnvironmentVariableA("VWORLDS_NET_BIND", bindMode, sizeof(bindMode));
        if (len >= sizeof(bindMode)) {
            WSASetLastError(WSAEINVAL);
            return INVALID_SOCKET;
        }
        if (strcmp(bindMode, "127.0.0.1") == 0)
            kind = SocketKind::ModernLocal4;
        else if (strcmp(bindMode, "::1") == 0)
            kind = SocketKind::ModernLocal6;
        else if (len && _stricmp(bindMode, "any") != 0) {
            // Do not widen a misspelled local bind to all interfaces.
            WSASetLastError(WSAEINVAL);
            return INVALID_SOCKET;
        }
    }
    if (kind == SocketKind::ModernLocal6)
        return socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    if (kind == SocketKind::ModernListener || kind == SocketKind::ModernDual) {
        SOCKET s = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
        if (s != INVALID_SOCKET) {
            DWORD off = 0;
            if (setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY,
                           reinterpret_cast<const char*>(&off), sizeof(off)) == 0) {
                kind = SocketKind::ModernDual;
                return s;
            }
            const int error = WSAGetLastError();
            closesocket(s);
            WSASetLastError(error);
        }
        // A pending accept must never silently change address families.
        if (kind == SocketKind::ModernDual)
            return INVALID_SOCKET;
        kind = SocketKind::ModernIPv4;
    }
    return socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
}

int BindListener(SOCKET s, SocketKind kind, unsigned short port)
{
    if (kind == SocketKind::ModernDual || kind == SocketKind::ModernLocal6) {
        sockaddr_in6 local = {};
        local.sin6_family = AF_INET6;
        local.sin6_port = htons(port);
        if (kind == SocketKind::ModernLocal6)
            local.sin6_addr = in6addr_loopback;
        return bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local));
    }
    sockaddr_in local = {};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    if (kind == SocketKind::ModernLocal4)
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local));
}

int AddressSize(int family)
{
    return family == AF_INET6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
}

int NumericHost(const sockaddr_storage& peer, char* host, DWORD length)
{
    return getnameinfo(reinterpret_cast<const sockaddr*>(&peer), AddressSize(peer.ss_family),
                       host, length, nullptr, 0, NI_NUMERICHOST);
}

void TuneConnectedSocket(SOCKET s)
{
    // Best effort. A provider with limited support must not drop a usable
    // connection merely because it cannot adjust a keepalive interval.
    BOOL on = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof(on));
    setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&on), sizeof(on));
    tcp_keepalive timers = {1, 30000, 5000};
    DWORD returned = 0;
    WSAIoctl(s, SIO_KEEPALIVE_VALS, &timers, sizeof(timers),
             nullptr, 0, &returned, nullptr, nullptr);
}

static int TryConnect(SOCKET s, const addrinfo& entry, DWORD waitMs)
{
    u_long nonblocking = 1;
    if (ioctlsocket(s, FIONBIO, &nonblocking) == SOCKET_ERROR)
        return WSAGetLastError();
    if (connect(s, entry.ai_addr, static_cast<int>(entry.ai_addrlen)) == SOCKET_ERROR) {
        const int error = WSAGetLastError();
        if (error != WSAEWOULDBLOCK)
            return error;

        fd_set ready, failed;
        FD_ZERO(&ready);
        FD_ZERO(&failed);
        FD_SET(s, &ready);
        FD_SET(s, &failed);
        timeval timeout = {static_cast<long>(waitMs / 1000),
                           static_cast<long>(waitMs % 1000) * 1000};
        const int result = select(0, nullptr, &ready, &failed, &timeout);
        if (result == SOCKET_ERROR)
            return WSAGetLastError();
        if (!result)
            return WSAETIMEDOUT;

        int pending = 0, length = sizeof(pending);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&pending),
                       &length) == SOCKET_ERROR)
            return WSAGetLastError();
        if (pending || !FD_ISSET(s, &ready))
            return pending ? pending : WSAECONNREFUSED;
    }
    nonblocking = 0;
    return ioctlsocket(s, FIONBIO, &nonblocking) == 0 ? 0 : WSAGetLastError();
}

SOCKET Connect(const char* host, int port, sockaddr_storage& peer)
{
    peer = {};
    if (!host || !*host || port < 1 || port > 65535) {
        WSASetLastError(WSAEINVAL);
        return INVALID_SOCKET;
    }
    addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_NUMERICSERV;
    char literal[NI_MAXHOST];
    if (*host == '[') {
        const size_t n = strlen(host);
        if (n < 4 || host[n - 1] != ']' || n - 2 >= sizeof(literal)) {
            WSASetLastError(WSAEINVAL);
            return INVALID_SOCKET;
        }
        memcpy(literal, host + 1, n - 2);
        literal[n - 2] = '\0';
        host = literal;
        hints.ai_family = AF_INET6;
        hints.ai_flags |= AI_NUMERICHOST;
    }
    char service[6];
    sprintf_s(service, "%d", port);
    addrinfo* addresses = nullptr;
    int error = getaddrinfo(host, service, &hints, &addresses);
    if (error) {
        WSASetLastError(error);
        return INVALID_SOCKET;
    }

    // Bound the TCP wait separately from the system resolver. Reserve time
    // for alternate addresses when the first family is unreachable.
    constexpr DWORD totalMs = 8000;
    const ULONGLONG start = GetTickCount64();
    SOCKET s = INVALID_SOCKET;
    error = WSAEHOSTUNREACH;
    for (auto* p = addresses; p; p = p->ai_next) {
        if ((p->ai_family != AF_INET && p->ai_family != AF_INET6) ||
            p->ai_addrlen > sizeof(peer))
            continue;
        const ULONGLONG elapsed = GetTickCount64() - start;
        if (elapsed >= totalMs) {
            error = WSAETIMEDOUT;
            break;
        }
        const DWORD left = totalMs - static_cast<DWORD>(elapsed);
        s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s == INVALID_SOCKET) {
            error = WSAGetLastError();
            continue;
        }
        error = TryConnect(s, *p, p->ai_next && left > 2000 ? 2000 : left);
        if (!error) {
            memcpy(&peer, p->ai_addr, p->ai_addrlen);
            TuneConnectedSocket(s);
            break;
        }
        closesocket(s);
        s = INVALID_SOCKET;
    }
    freeaddrinfo(addresses);
    if (s == INVALID_SOCKET)
        WSASetLastError(error);
    return s;
}
}
