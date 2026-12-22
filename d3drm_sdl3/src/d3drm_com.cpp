#include "d3drm_internal.h"

namespace d3drm {

std::recursive_mutex& SceneLock::Mutex() {
    static auto* mutex = new std::recursive_mutex; // never deleted, as other threads may still draw when the program ends
    return *mutex;
}

ObjectBase::ObjectBase(Direct3DRMImpl* owner, ObjKind kind, const char* className)
    : owner_(owner), kind_(kind), className_(className ? className : "") {
    if (owner_) {
        owner_->RegisterObject(this);
    }
}

ObjectBase::~ObjectBase() {
    if (owner_) {
        owner_->UnregisterObject(this);
    }
}

ULONG ObjectBase::BaseAddRef() {
    return ++refCount_;
}

ULONG ObjectBase::BaseRelease() {
    ULONG c = refCount_.load();
    while (c > 1) {
        if (refCount_.compare_exchange_weak(c, c - 1)) return c - 1;
    }
    SceneLock lock;
    c = --refCount_; // more than 0, if somebody has taken a reference while we were waiting
    if (c == 0) {
        // Guard against re-entrancy inside destroy callbacks by keeping refCount >= 1
        refCount_.store(1);
        std::vector<DestroyEntry> cbs;
        cbs.swap(destroyCallbacks_);
        LPDIRECT3DRMOBJECT selfObj = AsObject();
        for (const auto& entry : cbs) {
            if (entry.cb) {
                entry.cb(selfObj, entry.arg);
            }
        }
        // Release IUnknown client data if any
        for (auto& kv : clientData_) {
            if ((kv.second.flags & 0x04) && kv.second.data) {
                static_cast<IUnknown*>(kv.second.data)->Release();
            }
        }
        clientData_.clear();
        delete this;
        return 0;
    }
    return c;
}

HRESULT ObjectBase::BaseClone(LPUNKNOWN, REFIID, void** ppv) {
    if (ppv) *ppv = nullptr;
    return E_NOTIMPL;
}

HRESULT ObjectBase::ObjAddDestroyCallback(D3DRMOBJECTCALLBACK cb, LPVOID arg) {
    if (!cb) return D3DRMERR_BADVALUE;
    SceneLock lock;
    destroyCallbacks_.push_back({ cb, arg });
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjDeleteDestroyCallback(D3DRMOBJECTCALLBACK cb, LPVOID arg) {
    SceneLock lock;
    for (auto it = destroyCallbacks_.begin(); it != destroyCallbacks_.end(); ++it) {
        if (it->cb == cb && it->arg == arg) {
            destroyCallbacks_.erase(it);
            return D3DRM_OK;
        }
    }
    return D3DRMERR_NOTFOUND;
}

HRESULT ObjectBase::ObjSetAppData(DWORD_PTR data) {
    appData_ = data;
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjSetName(LPCSTR name) {
    SceneLock lock;
    if (!name) {
        name_.clear();
    } else {
        name_ = name;
    }
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjGetName(LPDWORD lpdwSize, LPSTR lpName) const {
    if (!lpdwSize) return E_POINTER;
    SceneLock lock;
    if (name_.empty()) {
        if (!lpName) {
            *lpdwSize = 0;
            return D3DRM_OK;
        }
        if (*lpdwSize > 0) lpName[0] = '\0';
        *lpdwSize = 0;
        return D3DRM_OK;
    }
    const DWORD needed = static_cast<DWORD>(name_.size() + 1);
    if (!lpName) {
        *lpdwSize = needed;
        return D3DRM_OK;
    }
    if (*lpdwSize < needed) {
        if (*lpdwSize > 0) {
            std::memcpy(lpName, name_.c_str(), *lpdwSize - 1);
            lpName[*lpdwSize - 1] = '\0';
        }
        *lpdwSize = needed;
        return D3DRMERR_BADVALUE;
    }
    std::memcpy(lpName, name_.c_str(), needed);
    *lpdwSize = needed;
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjGetClassName(LPDWORD lpdwSize, LPSTR lpName) const {
    if (!lpdwSize) return E_POINTER;
    const DWORD needed = static_cast<DWORD>(className_.size() + 1);
    if (!lpName) {
        *lpdwSize = needed;
        return D3DRM_OK;
    }
    if (*lpdwSize < needed) {
        if (*lpdwSize > 0) {
            std::memcpy(lpName, className_.c_str(), *lpdwSize - 1);
            lpName[*lpdwSize - 1] = '\0';
        }
        *lpdwSize = needed;
        return D3DRMERR_BADVALUE;
    }
    std::memcpy(lpName, className_.c_str(), needed);
    *lpdwSize = needed;
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjGetClientData(DWORD id, LPVOID* out) const {
    if (!out) return E_POINTER;
    SceneLock lock;
    auto it = clientData_.find(id);
    if (it == clientData_.end()) {
        *out = nullptr;
        return D3DRMERR_NOTFOUND;
    }
    *out = it->second.data;
    if ((it->second.flags & 0x04) && *out) {
        static_cast<IUnknown*>(*out)->AddRef();
    }
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjSetClientData(DWORD id, LPVOID data, DWORD flags) {
    SceneLock lock;
    auto it = clientData_.find(id);
    if (it != clientData_.end()) {
        if ((it->second.flags & 0x04) && it->second.data) {
            static_cast<IUnknown*>(it->second.data)->Release();
        }
        clientData_.erase(it);
    }
    if (data) {
        if (flags & 0x04) {
            static_cast<IUnknown*>(data)->AddRef();
        }
        clientData_[id] = { data, flags };
    }
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjGetDirect3DRM(LPDIRECT3DRM* out) const {
    if (!out) return E_POINTER;
    if (!owner_) {
        *out = nullptr;
        return E_FAIL;
    }
    *out = static_cast<LPDIRECT3DRM>(owner_);
    owner_->AddRef();
    return D3DRM_OK;
}

HRESULT ObjectBase::ObjGetAge(DWORD, LPDWORD out) const {
    if (!out) return E_POINTER;
    *out = age_;
    return D3DRM_OK;
}

void ObjectBase::CopyObjectStateTo(ObjectBase* dst) const {
    if (!dst) return;
    dst->appData_ = appData_;
    // D3DRM Clone does not duplicate name (avoid name collision) unless caller explicitly copies it
}

// =============================================================================
// PickedArrayImpl & Picked2ArrayImpl
// =============================================================================
PickedArrayImpl::PickedArrayImpl(std::vector<PickEntry>&& entries)
    : entries_(std::move(entries)) {
    for (auto& e : entries_) {
        if (e.visual) e.visual->AddRef();
        for (auto* f : e.framePath) {
            if (f) f->BaseAddRef();
        }
    }
}

PickedArrayImpl::~PickedArrayImpl() {
    for (auto& e : entries_) {
        if (e.visual) e.visual->Release();
        for (auto* f : e.framePath) {
            if (f) f->BaseRelease();
        }
    }
}

STDMETHODIMP PickedArrayImpl::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMPickedArray) {
        *ppv = static_cast<IDirect3DRMPickedArray*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP PickedArrayImpl::GetPick(DWORD index, LPDIRECT3DRMVISUAL* vis, LPDIRECT3DRMFRAMEARRAY* frames, LPD3DRMPICKDESC desc) {
    SceneLock lock;
    if (index >= entries_.size()) return D3DRMERR_BADVALUE;
    const auto& e = entries_[index];
    if (vis) {
        *vis = e.visual;
        if (*vis) (*vis)->AddRef();
    }
    if (frames) {
        auto* arr = new ArrayImpl<IDirect3DRMFrameArray, LPDIRECT3DRMFRAME, D3DRM_IID_IDirect3DRMFrameArray>();
        for (auto* f : e.framePath) {
            arr->PushAddRef(f->AsFrame1());
        }
        *frames = arr;
    }
    if (desc) {
        desc->ulFaceIdx = e.desc.ulFaceIdx;
        desc->lGroupIdx = e.desc.lGroupIdx;
        desc->vPosition = e.desc.dvPosition;
    }
    return D3DRM_OK;
}

Picked2ArrayImpl::Picked2ArrayImpl(std::vector<PickEntry>&& entries)
    : entries_(std::move(entries)) {
    for (auto& e : entries_) {
        if (e.visual) e.visual->AddRef();
        for (auto* f : e.framePath) {
            if (f) f->BaseAddRef();
        }
    }
}

Picked2ArrayImpl::~Picked2ArrayImpl() {
    for (auto& e : entries_) {
        if (e.visual) e.visual->Release();
        for (auto* f : e.framePath) {
            if (f) f->BaseRelease();
        }
    }
}

STDMETHODIMP Picked2ArrayImpl::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMPicked2Array) {
        *ppv = static_cast<IDirect3DRMPicked2Array*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP Picked2ArrayImpl::GetPick(DWORD index, LPDIRECT3DRMVISUAL* vis, LPDIRECT3DRMFRAMEARRAY* frames, LPD3DRMPICKDESC2 desc) {
    SceneLock lock;
    if (index >= entries_.size()) return D3DRMERR_BADVALUE;
    const auto& e = entries_[index];
    if (vis) {
        *vis = e.visual;
        if (*vis) (*vis)->AddRef();
    }
    if (frames) {
        auto* arr = new ArrayImpl<IDirect3DRMFrameArray, LPDIRECT3DRMFRAME, D3DRM_IID_IDirect3DRMFrameArray>();
        for (auto* f : e.framePath) {
            arr->PushAddRef(f->AsFrame1());
        }
        *frames = arr;
    }
    if (desc) {
        *desc = e.desc;
    }
    return D3DRM_OK;
}

} // namespace d3drm
