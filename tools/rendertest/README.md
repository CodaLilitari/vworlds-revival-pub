# RenderView control lifetime

`control_lifetime.cpp` checks the case where an OLE client creates the 3D control, queries it and releases it without opening a window. The control allocates an interpolation mutex in its constructor. Only a hosted window receives the usual window teardown messages, so the object destructor must release the mutex.

## Run the check

Use an x86 or x64 Visual Studio Native Tools command prompt that matches the DLLs. Choose an empty scratch directory outside the checkout. Its last path component must start with `vwocx-check-`. Substitute the paths to your checkout and matching runtime.

```cmd
set "SRC=D:\Source\vworlds-revival-pub"
set "BIN=D:\Build\portable64"
mkdir D:\Scratch\vwocx-check-01
cd /d D:\Scratch\vwocx-check-01
copy "%BIN%\vwrendvw.dll" .
copy "%BIN%\d3drm.dll" .
cl /nologo /EHsc /std:c++17 /MD /W3 /O1 "%SRC%\tools\rendertest\control_lifetime.cpp" /link user32.lib ole32.lib advapi32.lib uuid.lib
control_lifetime.exe
```

The fixture uses a private desktop and a temporary registry hive in the scratch directory. It loads the local OCX directly through `DllGetClassObject`. No COM registration, server or network connection is required. Use a fresh directory for each run.

Each iteration requests `IOleObject`, verifies its class ID, queries `IDispatch` and releases both interfaces. After four warm-up iterations, the fixture checks the process handle count every eight objects for 32 more iterations. It verifies `DllCanUnloadNow` and unloads the OCX before reporting the outcome.

| Exit code | Meaning |
| --- | --- |
| 0 | All checks passed and handle counts stayed constant |
| 1 | A prerequisite, OLE call or unload check failed |
| 2 | At least one handle sample differed from the warm baseline |

The test measures total process handles. It does not identify handle types, exercise the paint thread, host the control in a window or verify a connected viewer shutdown.

## Paint thread shutdown

Use an x64 Windows development machine with Python, Tk, the Revival
toolchain, a checkout of [OpenVWorlds](https://github.com/CodaLilitari/OpenVWorlds)
for the scripts of its Lab, and a Lab that is built. The two probes use
a disposable build. Keep the test build private. Never register the
instrumented control or ship it with the application.

From the root of this tree, create an overlay at a new external path.

```powershell
python -I -B tools\rendertest\instrument.py . E:\scratch\paint-overlay
```

Apply the overlay's `vwocx/vwrendvw/vwrnvwct.cpp` and `vwrnvwct.h` to
a separate disposable source mirror. Build its x64 `vwrendvw.dll` with
the same compiler settings as the control under test. Use a writable
scratch folder outside any Git checkout for the private sessions.

```powershell
python -I -B tools\rendertest\check_paint.py E:\OpenVWorlds\lab "E:\Lab\runtime" E:\scratch\test-build\vwrendvw.dll E:\scratch
```

The script uses a private Windows desktop and a copy of the runtime.
The `sync` case sends a final WM_NULL from the paint worker. Delivery
must succeed while the UI thread joins the worker. The `early` case
makes paint-thread COM initialization fail. Shutdown must complete even
when the worker returns immediately. Check for both PASS lines and the
expected DLL hash. A startup failure before either probe is inconclusive.
Repeat with production binaries and real viewer sessions to test normal
save and restart.
