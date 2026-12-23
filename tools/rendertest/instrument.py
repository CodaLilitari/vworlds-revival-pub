"""Add two fault cases to a fresh private copy of the render control."""
import sys
from pathlib import Path
import shutil
source, stage = map(Path, sys.argv[1:3])
stage = stage.resolve()
if stage.exists() or any((v/'.git').exists() for v in (stage, *stage.parents)):
    sys.exit('Use a fresh external stage')
control = Path('vwocx/vwrendvw')
target = stage / control
target.mkdir(parents=True)
shutil.copy2(source / control / 'vwrnvwct.h', target)
filename = source / control / 'vwrnvwct.cpp'
original = filename.read_text(encoding='utf8')
i = original.index('UINT PaintThread(void *pvParam)\n{')
h, body = original[:i], original[i:]
assert 'if (FAILED(CoInitialize(NULL)))' in body and '\n\tCoUninitialize();' in body
body = body.replace('if (FAILED(CoInitialize(NULL)))', r"""
    char probe[32] = {};
    GetEnvironmentVariableA("LAB_JOIN_PROBE", probe, sizeof(probe));
    bool early = !strcmp(probe, "early");
    if (early) {
        FILE* fp = fopen("join.log","w");
        if (fp) { fprintf(fp, "pid=%lu Simulated paint CoInitialize failure\n", GetCurrentProcessId()); fclose(fp); }
    }
    if (FAILED(early ? E_FAIL : CoInitialize(NULL)))""", 1)
body = body.replace('\n\tCoUninitialize();', r"""
    if (!strcmp(probe, "sync")) {
        DWORD begin = GetTickCount();
        DWORD_PTR result = 0;
        BOOL valid = ::IsWindow(pctrl->m_hWnd);
        LRESULT sent = ::SendMessageTimeout(pctrl->m_hWnd, WM_NULL, 0, 0,
                                            SMTO_BLOCK, 1800, &result);
        DWORD ms = GetTickCount() - begin;
        FILE* fp = fopen("join.log", "w");
        if (fp) {
            fprintf(fp, "pid=%lu Final synchronous call valid=%u delivered=%u elapsed=%lu ms\n",
                    GetCurrentProcessId(), (unsigned)valid, (unsigned)!!sent, ms);
            fclose(fp);
        }
    }
    CoUninitialize();""",1)
(target/filename.name).write_text(h+body,encoding='utf8',newline='\r\n')
