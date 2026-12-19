# TCP options for Virtual Worlds

In **VWorlds Tools → Play & host**, choose **Modern TCP**. For a session on one PC, choose **This PC (IPv4)** under **Host on** and type `127.0.0.1` under **Join host**. Start the local server, then open a client. For IPv6 on the same machine choose **This PC (IPv6)** and use `[::1]`. To join a server that is already running, just open a client.

Use the matching installed build of `vwsystem.dll`. The launcher checks Modern TCP support and the registered runtime path before starting a process. Launching an older runtime from a shell can silently ignore both options and still listen on all IPv4 interfaces. These controls apply to new processes. Restart a running server to change its listener. Rendering and networking are independent.

| Network | Host on | New VWorlds TCP listener |
| --- | --- | --- |
| Legacy TCP (default) | All interfaces | IPv4, original server buffer settings |
| Modern TCP | This PC (IPv4) | Only `127.0.0.1` |
| Modern TCP | This PC (IPv6) | Only `::1` |
| Modern TCP | All interfaces | IPv6 and IPv4 on a dual-stack socket, with IPv4 fallback if a dual-stack socket cannot be created |

The listener setting covers the VWorlds session port, usually 2525. It does not control any separate services. Use local or trusted networks. Modern TCP keeps the existing application protocol and authentication, and adds no transport encryption. **All interfaces** can expose the service beyond the local machine.

## Starting processes from PowerShell

These settings affect child processes of the current shell. From a release folder with a matching installed runtime and an existing Gallery world, start a local modern IPv4 session.

```powershell
$env:VWORLDS_NET_MODE = 'modern'
$env:VWORLDS_NET_BIND = '127.0.0.1'
$bin = (Resolve-Path -LiteralPath .\bin).Path
Start-Process -FilePath "$bin\serverV2.exe" -WorkingDirectory $bin
# Once the server is ready
Start-Process -FilePath "$bin\renderhost.exe" -WorkingDirectory $bin -ArgumentList '--autoconnect --server 127.0.0.1 --world Gallery --user Explorer --avatar alice.spr'
```

Use `VWORLDS_NET_BIND=::1` for IPv6 loopback. In modern mode, `any` or an unset bind variable requests all interfaces. Unknown nonempty bind values fail server startup. The legacy server ignores the bind variable. Set `VWORLDS_NET_MODE` to `legacy` or close the shell to return to the default. Only the exact word `modern` (case insensitive) opts in.

The client accepts a DNS hostname, an IPv4 address or a bracketed IPv6 literal, such as `vworld://[::1]:2525/Gallery` in an API that takes a full world URL. The desktop **Join host** field takes only the host. Legacy clients require IPv4.

## Implementation

The VWorlds client opens its connection through VWComm. Modern mode requests Winsock 2.2, resolves IPv4 and IPv6 with `getaddrinfo`, and tries candidates in resolver order. The TCP attempts share an eight-second budget. Each nonfinal candidate gets up to two seconds. DNS resolution, login and world loading are separate and can take longer. A successful socket returns to blocking mode for the existing client I/O. The native request preamble, message framing, session authentication and marshalling stay intact.

The Windows server uses FastComm. Each pending `AcceptEx` socket inherits its listener's family. Modern mode keeps the operating system's socket buffers, requests `TCP_NODELAY` for interactive traffic and enables TCP keepalives on both ends. The requested idle time is 30 seconds and the probe interval is five seconds where supported.

Both modes now avoid reverse DNS for a numeric IPv4 destination. FastComm reports a new connection before reading its first packet, preserving notification order even when a client sends immediately. On shutdown the server drains outstanding accept callbacks before disposing of their locks and retains process-wide allocators for the next server session.

## Running the network tests

Use a Visual Studio Developer PowerShell prompt for the matching architecture with CMake, Ninja and the Windows SDK. Run from the repository root. The optional COM tests also need ATL, the generated interface headers and a matching build of `vwsystem.dll`. Substitute the absolute DLL path below, or omit the entire `-DVWSYSTEM_DLL` argument to run just the socket suite in a fresh build directory. Use a separate output directory and matching DLL for Win32.

```powershell
$out = Join-Path $env:TEMP 'vworlds-nettest-x64'
cmake -S tools/nettest -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DVWSYSTEM_DLL:FILEPATH=C:/build/vworlds/vwsystem.dll
cmake --build $out --parallel 2
ctest --test-dir $out --verbose
```

- `tcp` checks mode and URL parsing, legacy IPv4 bind behavior, named and numeric loopback connections, IPv6, mapped IPv4 on a dual-stack listener, `AcceptEx`, socket options and traffic in both directions. It requires IPv6 loopback. No test listens on a wildcard address.
- `tcp_com` calls the supplied DLL's class factory directly without changing COM registration. It creates a modern FastComm server and VWComm clients with the mode unset, legacy and modern. It sends marshalled values in both directions, checks notification order and peer addresses, then disconnects and restarts in the same process. It reports process handles, thread counts and private memory after each group of four sessions.
- `tcp_traffic` connects three modern clients to one modern server. All three send and receive asynchronous bursts. Between bursts, one client disconnects and rejoins with a fresh VWComm object while the other two stay connected. Each client takes a turn. The test checks the server's disconnect notifications, message routing, per-connection order, encoded lengths and every payload value. It runs first on IPv4 and then IPv6, checking 768 messages per round with payloads of 1, 16, 128 or 2,051 variable-length integers.
- `tcp_server_close` runs the same traffic and reconnect checks with the server initiating each disconnection before a rejoin. It verifies that the affected client receives the native VWComm end-of-stream notification (`mscReadError`) for the correct connection.

For a bounded endurance run, enable `tcp_endurance` on the same COM test build.

```powershell
cmake -S tools/nettest -B $out -DNETTEST_ENDURANCE=ON
ctest --test-dir $out -R '^tcp_endurance$' --verbose
```

This repeats the traffic test 32 times in one process, alternating between client and server disconnects. It checks 24,576 messages and 384 client connections across 64 server lifetimes. CTest stops the run after 180 seconds. The resource samples after each round are diagnostic. These tests do not establish leak-free operation or cover full world login, GUI clients, remote networks or sustained production load.
