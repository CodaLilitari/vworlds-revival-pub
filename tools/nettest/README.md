# Longer transport test

Start with the [build instructions](../../docs/modern-network.md). Enable the DLL-backed tests.

For a longer comparison, run the matching comm_test.exe with the absolute path of the same loopback-capable DLL and the option --soak. This repeats 96 rounds in one process. Compare private memory, thread and handle counts after the first 32 rounds with the final 32. Use a process timeout, for example 420 seconds. For a separate full world round trip, see the [isolated Win32 and x64 check](../runtimecheck/README.md).

## Unloading and reloading the transport

When `VWSYSTEM_DLL` is configured, run `ctest -V -R "^tcp_reload$"` in the
test build directory. The test loads the DLL eight times in one process.
Each pass starts a FastComm listener on an ephemeral loopback port, alternates
IPv4 and IPv6, shuts the listener down and verifies that the DLL unloaded.
Pending accepts alone exercise the pool cleanup path. The other transport
tests cover clients, messages and disconnects.

After each unload the test counts busy blocks the size of a FastComm stack
node on the process heap. The original defect left 77 more blocks per pass.
The check allows up to 32 additional blocks over the six reloads after both
address families have warmed up. A size match cannot identify the allocating
code. This regression targets repeated pool losses in a Release build with
the regular Windows heap. A debug allocator can change block sizes.

## Staying connected during reconnects

Run these commands in separate processes with the same DLL. Each checks
three clients on IPv4 loopback and then three on IPv6 loopback.

```cmd
comm_test.exe C:\Build\vwsystem.dll --session 120
comm_test.exe C:\Build\vwsystem.dll --steady 120
```

Both modes accept an optional duration of 120 to 86400 seconds **per address
family**, defaulting to 120. Allow about five minutes per command at the
default and set an outer timeout of 420 seconds. Increase the timeout for
longer runs. The duration counts one-second pauses between bursts, so
elapsed time also includes connection setup, traffic and shutdown.

- `--session` keeps the first client connected throughout. Every 24 bursts,
  except at the final sample, one of the other two rejoins. Both clients
  cycle through client-initiated and server-initiated disconnects.
- `--steady` keeps all three connected throughout the same traffic pattern.

Each burst checks 16 ordered messages per client in each direction. At the
default duration each command checks 121 bursts per family, totaling 23,232
messages. Expect four rejoins per family in `--session` and zero in `--steady`.

## Interpreting resource samples

The fixture reports process handles, threads and private memory before the
first listener, during connected traffic at wave zero, every 24 waves and
the final wave, and after each family's clients and server have shut down.
Compare connected samples within each family, then compare the two shutdown
samples. The initial sample precedes startup of the networking code.

Where Windows Process Snapshotting is available, a second line counts event
handles (including the subset known to use manual reset), thread handles,
sections and all other handles together. A thread can have multiple handles.
These process-wide totals include the in-process server, clients, fixture
and runtime. They cannot identify socket counts or prove a leak. The overall
count and the breakdown are sampled separately and may differ briefly.
The test requests no object names and walks at most 16,384 handle entries
in its own process. If the breakdown is unavailable, the aggregate counters
and traffic checks still run.

The thread target line joins thread handles and live entries in the same
snapshot. The first ratio counts distinct live threads with a visible handle
over all threads starting in the supplied runtime DLL. A duplicate means
another handle for an already counted runtime thread. Other live threads
include threads whose entry points are in the C runtime. Unmatched means a
handle could not be matched to a live thread in this process. Unknown means
type information was unavailable. This identifies a handle's target, not
the allocator that created it. No thread IDs, object names or addresses
are printed.

The endurance, soak and paced modes check thread exit separately after
each family. A worker may signal completion just before returning. Sampling
continues for up to three seconds if a runtime entry point is still present.
The check fails if it remains present at that deadline. Unsupported Windows
snapshot providers produce an explicit skip. Check the log for skips before
reporting this condition as tested.

After each successful drain, the test records another process sample
labelled `Post-drain IPv4` or `Post-drain IPv6`. Compare these across rounds.
The earlier shutdown snapshot may include workers still exiting. The new
sample is taken just after observing zero runtime workers. Other threads
or heap caches can remain. These counts alone cannot identify a leak.

## Checking worker shutdown

Use a disposable source copy and a separate build directory outside the
checkout. The legacy build writes some MIDL products beside its sources.
Configure your usual Windows SDK, MFC and renderer settings, then add
`-DVWORLDS_TEST_COMM_LIFETIME=ON` to the configuration. Run these commands
for each architecture from the corresponding build directory.

~~~cmd
cmake --build . --config Release --target comm_lifetime
ctest -C Release -V -R "^comm_lifetime$"
~~~

The opt-in target builds vwsystem_lifetime.dll with a private test entry
point. A second thread checks the reader lock after shutdown. The probe
also tests COM apartment balance on cancelled worker paths and verifies
that a live MFC reader has exited before a second shutdown. It needs
neither a registered DLL nor a live world. Use a normal configuration
with the option OFF to build the distribution. Run the separate traffic
suite with the uninstrumented DLL.
