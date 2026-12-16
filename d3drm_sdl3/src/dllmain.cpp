#include "d3drm_internal.h"

#include <atomic>

namespace {

std::atomic<LONG> g_serverLocks{ 0 };

#if defined(_WIN32)
class Direct3DRMClassFactory final : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++ref_; }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG c = --ref_;
        if (c == 0) delete this;
        return c;
    }
    STDMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
        if (pUnkOuter) return CLASS_E_NOAGGREGATION;
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        auto* rm = new d3drm::Direct3DRMImpl();
        HRESULT hr = rm->BaseQueryInterface(riid, ppv);
        rm->BaseRelease();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) ++g_serverLocks;
        else --g_serverLocks;
        return S_OK;
    }
private:
    std::atomic<ULONG> ref_{ 1 };
};
#endif

} // namespace

extern "C" {

HRESULT D3DRM_ABI_API Direct3DRMCreate(LPDIRECT3DRM* lplpDirect3DRM) {
    if (!lplpDirect3DRM) return E_POINTER;
    auto* rm = new d3drm::Direct3DRMImpl();
    *lplpDirect3DRM = static_cast<LPDIRECT3DRM>(rm);
    return D3DRM_OK;
}

#if defined(_WIN32)
HRESULT __stdcall DllCanUnloadNow(void) {
    return (g_serverLocks.load() == 0) ? S_OK : S_FALSE;
}

HRESULT __stdcall DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (rclsid == D3DRM_CLSID_CDirect3DRM) {
        auto* cf = new Direct3DRMClassFactory();
        HRESULT hr = cf->QueryInterface(riid, ppv);
        cf->Release();
        return hr;
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}
#endif

} // extern "C"
