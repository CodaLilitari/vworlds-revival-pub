// VWorlds TCP transport. Released under the Microsoft Research Source License.
#pragma once

#include <winsock2.h>

namespace VWNet {
// An unrecognized setting must never change the default listener.
bool ModernEnabled();

// Parse a VWorlds authority, retaining brackets for the native HTTP preamble.
// A missing port leaves the caller's default intact.
bool SplitAuthority(const char* authority, int& hostLength, int& port);

// OpenSocket resolves ModernListener to the actual socket kind. Every
// AcceptEx socket must use that same family, even if the environment changes.
enum class SocketKind { Legacy, ModernListener, ModernIPv4, ModernDual,
                        ModernLocal4, ModernLocal6 };
SOCKET OpenSocket(SocketKind& kind);
int BindListener(SOCKET s, SocketKind kind, unsigned short port);
int AddressSize(int family);
int NumericHost(const sockaddr_storage& peer, char* host, DWORD length);
void TuneConnectedSocket(SOCKET s);

// Returns a connected, blocking socket suitable for VWComm's existing I/O.
// Caller owns the socket. Name lookup and TCP attempts use the Winsock 2 API.
SOCKET Connect(const char* host, int port, sockaddr_storage& peer);
}
