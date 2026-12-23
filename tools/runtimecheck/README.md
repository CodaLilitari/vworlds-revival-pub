# V-Worlds Win32 and x64 runtime check

Match the Native Tools prompt, CPython 3.10 or later and the DLLs from a trusted build. Use the Windows SDK and run from the repository root. Replace the example paths with local directories. The scratch folder must already exist outside all Git checkouts.

From an **x86 Native Tools** prompt, use 32-bit CPython. An extracted official Windows 32-bit embeddable distribution works without an installation.

```cmd
D:\Python32\python.exe -I -B tools\runtimecheck\run.py --bin D:\VWorlds\portable32 --scratch D:\Scratch --cross-host
```

From an **x64 Native Tools** prompt, use 64-bit CPython.

```cmd
python -I -B tools\runtimecheck\run.py --bin D:\VWorlds\portable64 --scratch D:\Scratch --cross-host
```

The check uses the standard library, `cl.exe` and `mt.exe`. It reads the PE headers of all copied DLLs and the compiled worker before launch, rejecting any mismatch with the Python interpreter. It does not require elevation, registration, pywin32 or an existing world. The scratch path should be short. It can have letters of any language: the manifest gives the programs UTF-8 for the engine's 8-bit file functions, on Windows 10 version 1903 and later.

## What passes

1. A private creator loads the copied VWSYSTEM, Multimedia, Studio and Foundation DLLs. It builds Lobby and Gallery with linked portals, adds a Marker artifact, checks object identity and scalar comparisons in a property list, then saves a fresh world.
2. A separate server process opens the world using modern TCP on `127.0.0.1` and an ephemeral port. A client process logs in Alice and Bob via the real Python agent API. Both must arrive in Lobby and see each other. A native IVWClientSite sink must deliver public speech exactly once per client.
3. A third client observes a public message after a whisper. Bob must receive the whisper while the observer's application event queue stays free of it. This checks user-visible delivery only. The transport does not provide encryption or confidentiality.
4. Bob must see Alice walk, leave for Gallery through a portal and return. Alice must see the saved Marker there. The script disconnects the clients, verifies listener cleanup and shuts down the server.
5. Fresh processes repeat the exercise against the same saved world. Alice must recover the description she set in the first session.

Use `--cross-host` for portability regressions. It gives the creator, server and client processes different executable names and separate DLL directories. Without the flag they use one worker executable. A single executable can mask a problem where Windows creates host-specific side-by-side COM aliases for the same ProgID. V-Worlds must store and exchange the canonical built-in module IDs.

## Isolation and limits

The controller creates one temporary directory under `--scratch`, compiles a small process host and embeds a manifest derived from this checkout's IDLs. Each worker uses a private desktop and a new application hive. It checks registry redirection before using scratch world and content paths. Windows COM may consult configuration outside an overridden HKCR, so the test also requires the manifest and checks loaded module paths. The server requires a build containing the modern bind setting. Processes run with timeouts, and successful or failed runs remove their temporary test directory after workers exit.

This is an integration test of the Windows COM runtime and built-in Python bridge. Each run tests one architecture. It does not test a mixed-architecture session, launch the shipped GUI executables, load personal worlds, exercise display or audio, or test a clean Windows installation. The private registry hive and worker manifest are test fixtures. Ship an application-specific manifest and data path policy separately.
