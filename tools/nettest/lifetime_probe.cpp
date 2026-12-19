// Internal VWorlds worker lifetime regression. See the repository license.
// Built only into vwsystem_lifetime.dll. Run with a Release configuration.
#include "stdafx.h"
#include <vwcomm.h>
#include "commobj.h"
#include <cstdio>
#include <thread>

namespace {
class ReadProbe : public CReadThreadInfo {
public:
    bool stopped() const {
        return !m_pthread && !m_heventStart && !m_heventFinished &&
               !m_pcomm && !m_pconn && m_iOperation == opUninitialized &&
               m_cConnection == 0;
    }
    void prepare(int operation) {
        m_iOperation = operation;
        if (m_heventStart)
            SetEvent(m_heventStart);
    }
    bool canAcquireFromPeer() {
        // A same-thread attempt succeeds even when Terminate leaked a lock.
        bool entered = false;
        std::thread peer([&] {
            if (TryEnterCriticalSection(&m_lock.m_sect)) {
                entered = true;
                LeaveCriticalSection(&m_lock.m_sect);
            }
        });
        peer.join();
        if (!entered)
            Unlock();  // balance the single missed release on a failing build
        return entered;
    }
};

struct WorkerProbe : CVWCommObject {
    static bool stopReader() {
        ReadProbe info;
        if (FAILED(info.Initialize(nullptr))) return false;
        CWinThread* reader = AfxBeginThread(CommNTReadThread, &info,
            THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED);
        if (!reader) return false;
        reader->m_bAutoDelete = FALSE;
        HANDLE joined = nullptr;
        DuplicateHandle(GetCurrentProcess(), reader->m_hThread,
                        GetCurrentProcess(), &joined, SYNCHRONIZE, FALSE, 0);
        info.SetThread(reader, FALSE);
        reader->ResumeThread();
        const HRESULT hr = info.Terminate();
        const bool stopped = joined && WaitForSingleObject(joined, 0) == WAIT_OBJECT_0;
        if (joined) CloseHandle(joined);
        return hr == S_OK && stopped && info.stopped() && info.canAcquireFromPeer()
            && info.Terminate() == S_OK && info.stopped() && info.canAcquireFromPeer();
    }

    static bool nt() {
        ReadProbe info;
        if (FAILED(info.Initialize(nullptr))) return false;
        info.prepare(ReadProbe::opTerminate);
        return CommNTReadThread(&info) == 0;
    }
    static bool cancelledAccept() {
        // A cancelled listener returns INVALID_SOCKET without binding a port.
        CComObject<WorkerProbe> server;
        server.m_state = stateTerminating;
        server.m_sockBase = INVALID_SOCKET;
        return CommAcceptThread(static_cast<CVWCommObject*>(&server)) == 1;
    }
    static bool cancelledLegacy() {
        // Exercise the early return when the assigned connection is gone.
        ReadProbe info;
        if (FAILED(info.Initialize(nullptr))) return false;
        info.prepare(ReadProbe::opAddRead);
        return CommW95ReadThread(&info) == 1;
    }
};

int check(const char* name, bool result) {
    std::printf("%s %s\n", result ? "PASS" : "FAIL", name);
    return result ? 0 : 1;
}

int checkApartment(const char* name, bool (*worker)()) {
    // A worker called on an existing STA must balance even an S_FALSE from
    // CoInitialize. After our own release a new MTA must be possible.
    bool balanced = false;
    std::thread thread([&] {
        if (FAILED(CoInitialize(nullptr))) return;
        const bool ran = worker();
        const HRESULT before = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(before)) CoUninitialize();
        CoUninitialize();
        const HRESULT after = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        balanced = ran && before == RPC_E_CHANGED_MODE && after == S_OK;
        std::printf("%s: worker=%d MTA before release=%08lx after=%08lx\n",
                    name, int(ran), before, after);
        if (SUCCEEDED(after) || after == RPC_E_CHANGED_MODE) CoUninitialize();
    });
    thread.join();
    return check(name, balanced);
}
}

extern "C" __declspec(dllexport) int RunCommLifetimeProbe() {
    AFX_MANAGE_STATE(AfxGetStaticModuleState());
    int failures = 0;
    ReadProbe info;
    // Cover both an initialized slot with no worker (failed launch) and
    // another attempt on the same slot. Neither may retain event handles.
    for (int i = 0; i < 2; ++i) {
        failures += check("reserve reader events only once",
                          info.Initialize(nullptr) == S_OK && info.Initialize(nullptr) == E_FAIL);
        HRESULT hr = info.Terminate();
        failures += check("peer acquires after idle termination",
                          info.canAcquireFromPeer() && hr == S_OK && info.stopped());
    }
    info.prepare(ReadProbe::opAddRead);
    const HRESULT hr = info.Terminate();
    failures += check("peer acquires after busy termination",
                      info.canAcquireFromPeer() && hr == E_FAIL);
    failures += checkApartment("NT read termination", WorkerProbe::nt);
#ifndef _DEBUG
    // The historical entry points assert on deliberately cancelled work.
    failures += checkApartment("legacy read cancellation", WorkerProbe::cancelledLegacy);
#endif
    failures += checkApartment("cancelled accept", WorkerProbe::cancelledAccept);
    failures += check("live MFC reader joined before repeated termination",
                      WorkerProbe::stopReader());
    return failures;
}
