// Give the COM manifest process scope, including Windows message dispatch
// and worker threads. Run only in the disposable directory built by run.py.
#include <windows.h>

int wmain(int argc, wchar_t **argv)
{
    if (argc < 3) return 2;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const wchar_t *required[] = {
        L"VWSYSTEM.Client.1", L"VWSYSTEM.Server.1", L"VWSYSTEM.Room.1",
        L"VWSYSTEM.MultimediaEx.1", L"VWSTUDIO.StudioEx.1",
        L"VWEXEMP.FoundationExemplars.1"
    };
    for (const auto name : required) {
        ACTCTX_SECTION_KEYED_DATA data = {};
        data.cbSize = sizeof(data);
        if (!FindActCtxSectionStringW(0, nullptr, ACTIVATION_CONTEXT_SECTION_COM_PROGID_REDIRECTION,
                                     name, &data)) return 3;
    }
    HMODULE python = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!python) return 4;
    auto pyMain = reinterpret_cast<int (*)(int, wchar_t**)>(GetProcAddress(python, "Py_Main"));
    if (!pyMain) return 5;
    return pyMain(argc - 1, argv + 1);
}
