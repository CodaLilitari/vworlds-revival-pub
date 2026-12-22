#pragma once

#include "d3drm_abi.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace d3drm {

// =============================================================================
// The scene's lock
// =============================================================================
// V-Worlds draws the scene on one thread and changes it on another, and leaves it to this library to keep the two apart
// (Microsoft's had a lock, too: see the comments in d2d/d2drm.cpp). All parts of a scene hang together, so there is one
// lock for everything. A method takes it first, unless it only reads or writes a few numbers. Render keeps it for the
// whole picture, and the last Release while the object is taken apart, so nothing goes away while it is drawn.
// It is recursive, because methods use each other, and so do the program's callbacks.
class SceneLock {
public:
    SceneLock() : lock_(Mutex()) {}
    void Unlock() { lock_.unlock(); }
private:
    static std::recursive_mutex& Mutex(); // in d3drm_com.cpp
    std::unique_lock<std::recursive_mutex> lock_;
};

// =============================================================================
// 4x4 row-vector matrix helpers (left-handed D3DRM conventions)
// =============================================================================
struct Mat4 {
    float m[4][4];

    static Mat4 Identity() {
        Mat4 r{};
        r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1.0f;
        return r;
    }
    static Mat4 FromD3DRM(const D3DRMMATRIX4D src) {
        Mat4 r;
        std::memcpy(r.m, src, sizeof(r.m));
        return r;
    }
    void ToD3DRM(D3DRMMATRIX4D dst) const {
        std::memcpy(dst, m, sizeof(m));
    }
    static Mat4 Translation(float x, float y, float z) {
        Mat4 r = Identity();
        r.m[3][0] = x; r.m[3][1] = y; r.m[3][2] = z;
        return r;
    }
    static Mat4 Scale(float sx, float sy, float sz) {
        Mat4 r = Identity();
        r.m[0][0] = sx; r.m[1][1] = sy; r.m[2][2] = sz;
        return r;
    }
    static Mat4 Rotation(float ax, float ay, float az, float theta) {
        D3DVECTOR axis{ ax, ay, az };
        D3DRMQUATERNION q;
        D3DRMQuaternionFromRotation(&q, &axis, theta);
        D3DRMMATRIX4D raw;
        D3DRMMatrixFromQuaternion(raw, &q);
        return FromD3DRM(raw);
    }
    static Mat4 Mul(const Mat4& a, const Mat4& b) {
        Mat4 r{};
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                r.m[i][j] = a.m[i][0] * b.m[0][j] +
                            a.m[i][1] * b.m[1][j] +
                            a.m[i][2] * b.m[2][j] +
                            a.m[i][3] * b.m[3][j];
            }
        }
        return r;
    }
    D3DVECTOR TransformPoint(const D3DVECTOR& v) const {
        float w = v.x * m[0][3] + v.y * m[1][3] + v.z * m[2][3] + m[3][3];
        if (std::fabs(w) < 1e-12f) w = 1.0f;
        return {
            (v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0]) / w,
            (v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1]) / w,
            (v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2]) / w
        };
    }
    D3DVECTOR TransformDir(const D3DVECTOR& v) const {
        return {
            v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0],
            v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1],
            v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2]
        };
    }
    bool Invert(Mat4& out) const {
        float a[4][8];
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                a[i][j] = m[i][j];
                a[i][j + 4] = (i == j) ? 1.0f : 0.0f;
            }
        }
        for (int col = 0; col < 4; ++col) {
            int piv = col;
            float best = std::fabs(a[col][col]);
            for (int r = col + 1; r < 4; ++r) {
                if (std::fabs(a[r][col]) > best) {
                    best = std::fabs(a[r][col]);
                    piv = r;
                }
            }
            if (best < 1e-12f) {
                out = Identity();
                return false;
            }
            if (piv != col) {
                for (int j = 0; j < 8; ++j) std::swap(a[col][j], a[piv][j]);
            }
            float diag = a[col][col];
            for (int j = 0; j < 8; ++j) a[col][j] /= diag;
            for (int r = 0; r < 4; ++r) {
                if (r == col) continue;
                float f = a[r][col];
                for (int j = 0; j < 8; ++j) a[r][j] -= f * a[col][j];
            }
        }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                out.m[i][j] = a[i][j + 4];
        return true;
    }
};

// =============================================================================
// Forward declarations of concrete implementations
// =============================================================================
class Direct3DRMImpl;
class ObjectBase;
class FrameImpl;
class MeshImpl;
class MeshBuilderImpl;
class ProgressiveMeshImpl;
class FaceImpl;
class TextureImpl;
class LightImpl;
class MaterialImpl;
class AnimationImpl;
class AnimationSetImpl;
class DeviceImpl;
class ViewportImpl;
class ShadowImpl;
class WrapImpl;
class UserVisualImpl;
class ClippedVisualImpl;
class FrameInterpolatorImpl;
class LightInterpolatorImpl;

// =============================================================================
// Object type tag for safe internal downcasting (zero RTTI cross-DLL issues)
// =============================================================================
enum class ObjKind {
    Unknown = 0,
    Frame,
    Mesh,
    MeshBuilder,
    ProgressiveMesh,
    Face,
    Texture,
    Light,
    Material,
    Animation,
    AnimationSet,
    Device,
    Viewport,
    Shadow,
    Wrap,
    UserVisual,
    ClippedVisual,
    FrameInterpolator,
    LightInterpolator,
};

// =============================================================================
// Shared COM object base (IDirect3DRMObject + IDirect3DRMObject2 support)
// =============================================================================
class ObjectBase {
public:
    ObjectBase(Direct3DRMImpl* owner, ObjKind kind, const char* className);
    virtual ~ObjectBase();

    ULONG BaseAddRef();
    ULONG BaseRelease();

    virtual HRESULT BaseQueryInterface(REFIID riid, void** ppv) = 0;
    virtual HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv);
    virtual LPDIRECT3DRMOBJECT AsObject() = 0;

    HRESULT ObjAddDestroyCallback(D3DRMOBJECTCALLBACK cb, LPVOID arg);
    HRESULT ObjDeleteDestroyCallback(D3DRMOBJECTCALLBACK cb, LPVOID arg);
    HRESULT ObjSetAppData(DWORD_PTR data);
    DWORD_PTR ObjGetAppData() const { return appData_; }
    HRESULT ObjSetName(LPCSTR name);
    HRESULT ObjGetName(LPDWORD lpdwSize, LPSTR lpName) const;
    HRESULT ObjGetClassName(LPDWORD lpdwSize, LPSTR lpName) const;

    HRESULT ObjGetClientData(DWORD id, LPVOID* out) const;
    HRESULT ObjSetClientData(DWORD id, LPVOID data, DWORD flags);
    HRESULT ObjGetDirect3DRM(LPDIRECT3DRM* out) const;
    HRESULT ObjGetAge(DWORD flags, LPDWORD out) const;

    ObjKind Kind() const { return kind_; }
    const std::string& Name() const { return name_; }
    const std::string& ClassName() const { return className_; }
    Direct3DRMImpl* Owner() const { return owner_; }
    void ClearOwner() { owner_ = nullptr; }

    // Stable IDirect3DRMObject2 tear-off (for COM identity)
    struct Obj2Shim final : public IDirect3DRMObject2 {
        ObjectBase* self;
        explicit Obj2Shim(ObjectBase* s) : self(s) {}
        STDMETHODIMP QueryInterface(REFIID r, void** p) override { return self->BaseQueryInterface(r, p); }
        STDMETHODIMP_(ULONG) AddRef() override { return self->BaseAddRef(); }
        STDMETHODIMP_(ULONG) Release() override { return self->BaseRelease(); }
        STDMETHODIMP AddDestroyCallback(D3DRMOBJECTCALLBACK f, LPVOID a) override { return self->ObjAddDestroyCallback(f, a); }
        STDMETHODIMP Clone(LPUNKNOWN o, REFIID r, LPVOID* p) override { SceneLock lock; return self->BaseClone(o, r, p); }
        STDMETHODIMP DeleteDestroyCallback(D3DRMOBJECTCALLBACK f, LPVOID a) override { return self->ObjDeleteDestroyCallback(f, a); }
        STDMETHODIMP GetClientData(DWORD id, LPVOID* out) override { return self->ObjGetClientData(id, out); }
        STDMETHODIMP GetDirect3DRM(LPDIRECT3DRM* out) override { return self->ObjGetDirect3DRM(out); }
        STDMETHODIMP GetName(LPDWORD sz, LPSTR buf) override { return self->ObjGetName(sz, buf); }
        STDMETHODIMP SetClientData(DWORD id, LPVOID d, DWORD f) override { return self->ObjSetClientData(id, d, f); }
        STDMETHODIMP SetName(LPCSTR n) override { return self->ObjSetName(n); }
        STDMETHODIMP GetAge(DWORD f, LPDWORD a) override { return self->ObjGetAge(f, a); }
    } obj2_{ this };

    IDirect3DRMObject2* AsObject2() { return &obj2_; }

protected:
    void CopyObjectStateTo(ObjectBase* dst) const;
    void BumpAge() { ++age_; }

    std::atomic<ULONG> refCount_{ 1 };
    Direct3DRMImpl* owner_ = nullptr;
    ObjKind kind_ = ObjKind::Unknown;
    std::string className_;
    std::string name_;
    DWORD_PTR appData_ = 0;
    DWORD age_ = 0;
    struct DestroyEntry { D3DRMOBJECTCALLBACK cb; LPVOID arg; };
    std::vector<DestroyEntry> destroyCallbacks_;
    struct ClientDataEntry { LPVOID data; DWORD flags; };
    std::map<DWORD, ClientDataEntry> clientData_;
};

// Convenience macro to forward IUnknown + IDirect3DRMObject methods to ObjectBase
#define D3DRM_IMPL_OBJECT_METHODS(SELF_EXPR) \
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override { return (SELF_EXPR)->BaseQueryInterface(riid, ppv); } \
    STDMETHODIMP_(ULONG) AddRef() override { return (SELF_EXPR)->BaseAddRef(); } \
    STDMETHODIMP_(ULONG) Release() override { return (SELF_EXPR)->BaseRelease(); } \
    STDMETHODIMP Clone(LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppv) override { SceneLock lock; return (SELF_EXPR)->BaseClone(pUnkOuter, riid, ppv); } \
    STDMETHODIMP AddDestroyCallback(D3DRMOBJECTCALLBACK cb, LPVOID arg) override { return (SELF_EXPR)->ObjAddDestroyCallback(cb, arg); } \
    STDMETHODIMP DeleteDestroyCallback(D3DRMOBJECTCALLBACK cb, LPVOID arg) override { return (SELF_EXPR)->ObjDeleteDestroyCallback(cb, arg); } \
    STDMETHODIMP SetAppData(DWORD_PTR data) override { return (SELF_EXPR)->ObjSetAppData(data); } \
    STDMETHODIMP_(DWORD_PTR) GetAppData() override { return (SELF_EXPR)->ObjGetAppData(); } \
    STDMETHODIMP SetName(LPCSTR name) override { return (SELF_EXPR)->ObjSetName(name); } \
    STDMETHODIMP GetName(LPDWORD sz, LPSTR buf) override { return (SELF_EXPR)->ObjGetName(sz, buf); } \
    STDMETHODIMP GetClassName(LPDWORD sz, LPSTR buf) override { return (SELF_EXPR)->ObjGetClassName(sz, buf); }

// =============================================================================
// Generic COM Array template for all IDirect3DRM*Array interfaces
// =============================================================================
template <typename Iface, typename ElemPtr, const GUID& ArrayIID>
class ArrayImpl final : public Iface {
public:
    ArrayImpl() = default;
    ~ArrayImpl() {
        for (auto* e : items_) {
            if (e) e->Release();
        }
    }
    void PushAddRef(ElemPtr e) {
        if (e) {
            e->AddRef();
            items_.push_back(e);
        }
    }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == ArrayIID) {
            *ppv = static_cast<Iface*>(this);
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
    STDMETHODIMP_(DWORD) GetSize() override { return static_cast<DWORD>(items_.size()); }
    STDMETHODIMP GetElement(DWORD index, ElemPtr* out) override {
        if (!out) return E_POINTER;
        if (index >= items_.size()) {
            *out = nullptr;
            return D3DRMERR_BADVALUE;
        }
        *out = items_[index];
        if (*out) (*out)->AddRef();
        return S_OK;
    }
private:
    std::atomic<ULONG> ref_{ 1 };
    std::vector<ElemPtr> items_;
};

// Picked arrays (PickedArray & Picked2Array)
struct PickEntry {
    LPDIRECT3DRMVISUAL visual = nullptr;
    std::vector<FrameImpl*> framePath; // root -> leaf
    D3DRMPICKDESC2 desc{};
    float distance = 0.0f;
};

class PickedArrayImpl final : public IDirect3DRMPickedArray {
public:
    explicit PickedArrayImpl(std::vector<PickEntry>&& entries);
    ~PickedArrayImpl();
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override { return ++ref_; }
    STDMETHODIMP_(ULONG) Release() override { ULONG c = --ref_; if (!c) delete this; return c; }
    STDMETHODIMP_(DWORD) GetSize() override { return static_cast<DWORD>(entries_.size()); }
    STDMETHODIMP GetPick(DWORD index, LPDIRECT3DRMVISUAL* vis, LPDIRECT3DRMFRAMEARRAY* frames, LPD3DRMPICKDESC desc) override;
private:
    std::atomic<ULONG> ref_{ 1 };
    std::vector<PickEntry> entries_;
};

class Picked2ArrayImpl final : public IDirect3DRMPicked2Array {
public:
    explicit Picked2ArrayImpl(std::vector<PickEntry>&& entries);
    ~Picked2ArrayImpl();
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override { return ++ref_; }
    STDMETHODIMP_(ULONG) Release() override { ULONG c = --ref_; if (!c) delete this; return c; }
    STDMETHODIMP_(DWORD) GetSize() override { return static_cast<DWORD>(entries_.size()); }
    STDMETHODIMP GetPick(DWORD index, LPDIRECT3DRMVISUAL* vis, LPDIRECT3DRMFRAMEARRAY* frames, LPD3DRMPICKDESC2 desc) override;
private:
    std::atomic<ULONG> ref_{ 1 };
    std::vector<PickEntry> entries_;
};

// =============================================================================
// Internal helper: recover ObjectBase* safely from any COM pointer we created
// =============================================================================
// Special private IID used only inside d3drm_sdl3 to unwrap our own COM objects!
inline constexpr GUID D3DRM_IID_InternalObjectBase = {
    0x7d3a9f10, 0x4c21, 0x4e55, { 0x9a, 0x11, 0xbe, 0xef, 0xd3, 0xdd, 0x35, 0x01 }
};

inline ObjectBase* UnwrapObject(IUnknown* unk) {
    if (!unk) return nullptr;
    void* raw = nullptr;
    if (SUCCEEDED(unk->QueryInterface(D3DRM_IID_InternalObjectBase, &raw)) && raw) {
        return static_cast<ObjectBase*>(raw);
    }
    return nullptr;
}

template <typename T>
inline T* UnwrapAs(IUnknown* unk, ObjKind expected) {
    ObjectBase* b = UnwrapObject(unk);
    if (!b || b->Kind() != expected) return nullptr;
    return static_cast<T*>(b);
}

// =============================================================================
// Concrete core object interfaces needed across translation units
// =============================================================================

class MaterialImpl final : public ObjectBase, public IDirect3DRMMaterial2 {
public:
    MaterialImpl(Direct3DRMImpl* owner, D3DVALUE power);
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMMaterial2*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP SetPower(D3DVALUE power) override { power_ = power; return D3DRM_OK; }
    STDMETHODIMP SetSpecular(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { specR_ = r; specG_ = g; specB_ = b; return D3DRM_OK; }
    STDMETHODIMP SetEmissive(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { emisR_ = r; emisG_ = g; emisB_ = b; return D3DRM_OK; }
    STDMETHODIMP_(D3DVALUE) GetPower() override { return power_; }
    STDMETHODIMP GetSpecular(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) override {
        if (r) { *r = specR_; }
        if (g) { *g = specG_; }
        if (b) { *b = specB_; }
        return D3DRM_OK;
    }
    STDMETHODIMP GetEmissive(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) override {
        if (r) { *r = emisR_; }
        if (g) { *g = emisG_; }
        if (b) { *b = emisB_; }
        return D3DRM_OK;
    }
    STDMETHODIMP GetAmbient(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) override {
        if (r) { *r = ambR_; }
        if (g) { *g = ambG_; }
        if (b) { *b = ambB_; }
        return D3DRM_OK;
    }
    STDMETHODIMP SetAmbient(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { ambR_ = r; ambG_ = g; ambB_ = b; return D3DRM_OK; }

    IDirect3DRMMaterial* AsMaterial1() { return reinterpret_cast<IDirect3DRMMaterial*>(static_cast<IDirect3DRMMaterial2*>(this)); }

    float power_ = 0.0f;
    float specR_ = 1.0f, specG_ = 1.0f, specB_ = 1.0f;
    float emisR_ = 0.0f, emisG_ = 0.0f, emisB_ = 0.0f;
    float ambR_ = 0.0f, ambG_ = 0.0f, ambB_ = 0.0f;
};

class TextureImpl final : public ObjectBase, public IDirect3DRMTexture2 {
public:
    explicit TextureImpl(Direct3DRMImpl* owner);
    ~TextureImpl() override;

    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMTexture2*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP InitFromFile(const char* filename) override;
    STDMETHODIMP InitFromSurface(LPDIRECTDRAWSURFACE lpDDS) override;
    STDMETHODIMP InitFromResource(HRSRC) override;
    STDMETHODIMP Changed(BOOL pixels, BOOL palette) override;
    STDMETHODIMP SetColors(DWORD c) override { colors_ = c; return D3DRM_OK; }
    STDMETHODIMP SetShades(DWORD s) override { shades_ = s; return D3DRM_OK; }
    STDMETHODIMP SetDecalSize(D3DVALUE w, D3DVALUE h) override { decalW_ = w; decalH_ = h; return D3DRM_OK; }
    STDMETHODIMP SetDecalOrigin(LONG x, LONG y) override { decalOriginX_ = x; decalOriginY_ = y; return D3DRM_OK; }
    STDMETHODIMP SetDecalScale(DWORD s) override { decalScale_ = s; return D3DRM_OK; }
    STDMETHODIMP SetDecalTransparency(BOOL t) override { if (decalTransparent_ != t) { decalTransparent_ = t; ++version_; } return D3DRM_OK; }
    STDMETHODIMP SetDecalTransparentColor(D3DCOLOR c) override { if (decalTransColor_ != c) { decalTransColor_ = c; ++version_; } return D3DRM_OK; }
    STDMETHODIMP GetDecalSize(D3DVALUE* w, D3DVALUE* h) override { if (w) *w = decalW_; if (h) *h = decalH_; return D3DRM_OK; }
    STDMETHODIMP GetDecalOrigin(LONG* x, LONG* y) override { if (x) *x = decalOriginX_; if (y) *y = decalOriginY_; return D3DRM_OK; }
    STDMETHODIMP_(D3DRMIMAGE*) GetImage() override { return hasImage_ ? &cachedImage_ : nullptr; }
    STDMETHODIMP_(DWORD) GetShades() override { return shades_; }
    STDMETHODIMP_(DWORD) GetColors() override { return colors_; }
    STDMETHODIMP_(DWORD) GetDecalScale() override { return decalScale_; }
    STDMETHODIMP_(BOOL) GetDecalTransparency() override { return decalTransparent_; }
    STDMETHODIMP_(D3DCOLOR) GetDecalTransparentColor() override { return decalTransColor_; }
    STDMETHODIMP InitFromImage(LPD3DRMIMAGE img) override;
    STDMETHODIMP InitFromResource2(HMODULE hModule, LPCTSTR strName, LPCTSTR strType) override;
    STDMETHODIMP GenerateMIPMap(DWORD) override { return D3DRM_OK; }

    // Texture3 tear-off
    struct Tex3Shim final : public IDirect3DRMTexture3 {
        TextureImpl* self;
        explicit Tex3Shim(TextureImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP InitFromFile(const char* f) override { return self->InitFromFile(f); }
        STDMETHODIMP InitFromSurface(LPDIRECTDRAWSURFACE s) override { return self->InitFromSurface(s); }
        STDMETHODIMP InitFromResource(HRSRC r) override { return self->InitFromResource(r); }
        STDMETHODIMP Changed(DWORD dwFlags, DWORD, LPRECT) override {
            return self->Changed((dwFlags & D3DRMTEXTURE_CHANGEDPIXELS) != 0, (dwFlags & D3DRMTEXTURE_CHANGEDPALETTE) != 0);
        }
        STDMETHODIMP SetColors(DWORD c) override { return self->SetColors(c); }
        STDMETHODIMP SetShades(DWORD s) override { return self->SetShades(s); }
        STDMETHODIMP SetDecalSize(D3DVALUE w, D3DVALUE h) override { return self->SetDecalSize(w, h); }
        STDMETHODIMP SetDecalOrigin(LONG x, LONG y) override { return self->SetDecalOrigin(x, y); }
        STDMETHODIMP SetDecalScale(DWORD s) override { return self->SetDecalScale(s); }
        STDMETHODIMP SetDecalTransparency(BOOL t) override { return self->SetDecalTransparency(t); }
        STDMETHODIMP SetDecalTransparentColor(D3DCOLOR c) override { return self->SetDecalTransparentColor(c); }
        STDMETHODIMP GetDecalSize(D3DVALUE* w, D3DVALUE* h) override { return self->GetDecalSize(w, h); }
        STDMETHODIMP GetDecalOrigin(LONG* x, LONG* y) override { return self->GetDecalOrigin(x, y); }
        STDMETHODIMP_(D3DRMIMAGE*) GetImage() override { return self->GetImage(); }
        STDMETHODIMP_(DWORD) GetShades() override { return self->GetShades(); }
        STDMETHODIMP_(DWORD) GetColors() override { return self->GetColors(); }
        STDMETHODIMP_(DWORD) GetDecalScale() override { return self->GetDecalScale(); }
        STDMETHODIMP_(BOOL) GetDecalTransparency() override { return self->GetDecalTransparency(); }
        STDMETHODIMP_(D3DCOLOR) GetDecalTransparentColor() override { return self->GetDecalTransparentColor(); }
        STDMETHODIMP InitFromImage(LPD3DRMIMAGE i) override { return self->InitFromImage(i); }
        STDMETHODIMP InitFromResource2(HMODULE m, LPCTSTR n, LPCTSTR t) override { return self->InitFromResource2(m, n, t); }
        STDMETHODIMP GenerateMIPMap(DWORD f) override { return self->GenerateMIPMap(f); }
        STDMETHODIMP GetSurface(DWORD, LPDIRECTDRAWSURFACE* out) override {
            if (!out) return E_POINTER;
            *out = self->sourceSurface_;
            if (*out) {
#if defined(_WIN32)
                (*out)->AddRef();
#endif
                return D3DRM_OK;
            }
            return D3DRMERR_NOTCREATEDFROMDDS;
        }
        STDMETHODIMP SetCacheOptions(LONG imp, DWORD f) override { self->cacheImportance_ = imp; self->cacheFlags_ = f; return D3DRM_OK; }
        STDMETHODIMP GetCacheOptions(LPLONG imp, LPDWORD f) override { if (imp) *imp = self->cacheImportance_; if (f) *f = self->cacheFlags_; return D3DRM_OK; }
        STDMETHODIMP SetDownsampleCallback(D3DRMDOWNSAMPLECALLBACK, LPVOID) override { return D3DRM_OK; }
        STDMETHODIMP SetValidationCallback(D3DRMVALIDATIONCALLBACK, LPVOID) override { return D3DRM_OK; }
    } tex3_{ this };

    IDirect3DRMTexture* AsTexture1() { return static_cast<IDirect3DRMTexture*>(this); }
    IDirect3DRMTexture3* AsTexture3() { return &tex3_; }

    void SetPixelsRGBA(uint32_t w, uint32_t h, const uint32_t* rgba);
    uint32_t Sample(float u, float v, bool wrapU, bool wrapV, bool linear) const;

    uint32_t width_ = 0;
    uint32_t height_ = 0;
    std::vector<uint32_t> rgba_; // 0xAABBGGRR (byte order R,G,B,A on little endian)
    uint64_t version_ = 1;
    bool hasImage_ = false;
    D3DRMIMAGE cachedImage_{};
    LPDIRECTDRAWSURFACE sourceSurface_ = nullptr;
    DWORD colors_ = 8;
    DWORD shades_ = 16;
    D3DVALUE decalW_ = 1.0f, decalH_ = 1.0f;
    LONG decalOriginX_ = 0, decalOriginY_ = 0;
    DWORD decalScale_ = 1;
    BOOL decalTransparent_ = FALSE;
    D3DCOLOR decalTransColor_ = 0;
    bool surfaceColorKey_ = false;
    LONG cacheImportance_ = 0;
    DWORD cacheFlags_ = 0;
};

class LightImpl final : public ObjectBase, public IDirect3DRMLight {
public:
    LightImpl(Direct3DRMImpl* owner, D3DRMLIGHTTYPE type, D3DCOLOR color);
    ~LightImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMLight*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP SetType(D3DRMLIGHTTYPE t) override { type_ = t; return D3DRM_OK; }
    STDMETHODIMP SetColor(D3DCOLOR c) override { color_ = c; return D3DRM_OK; }
    STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { color_ = D3DRMCreateColorRGB(r, g, b); return D3DRM_OK; }
    STDMETHODIMP SetRange(D3DVALUE r) override { range_ = r; return D3DRM_OK; }
    STDMETHODIMP SetUmbra(D3DVALUE u) override { umbra_ = u; return D3DRM_OK; }
    STDMETHODIMP SetPenumbra(D3DVALUE p) override { penumbra_ = p; return D3DRM_OK; }
    STDMETHODIMP SetConstantAttenuation(D3DVALUE a) override { constAtten_ = a; return D3DRM_OK; }
    STDMETHODIMP SetLinearAttenuation(D3DVALUE a) override { linAtten_ = a; return D3DRM_OK; }
    STDMETHODIMP SetQuadraticAttenuation(D3DVALUE a) override { quadAtten_ = a; return D3DRM_OK; }
    STDMETHODIMP_(D3DVALUE) GetRange() override { return range_; }
    STDMETHODIMP_(D3DVALUE) GetUmbra() override { return umbra_; }
    STDMETHODIMP_(D3DVALUE) GetPenumbra() override { return penumbra_; }
    STDMETHODIMP_(D3DVALUE) GetConstantAttenuation() override { return constAtten_; }
    STDMETHODIMP_(D3DVALUE) GetLinearAttenuation() override { return linAtten_; }
    STDMETHODIMP_(D3DVALUE) GetQuadraticAttenuation() override { return quadAtten_; }
    STDMETHODIMP_(D3DCOLOR) GetColor() override { return color_; }
    STDMETHODIMP_(D3DRMLIGHTTYPE) GetType() override { return type_; }
    STDMETHODIMP SetEnableFrame(LPDIRECT3DRMFRAME f) override;
    STDMETHODIMP GetEnableFrame(LPDIRECT3DRMFRAME* out) override;

    D3DRMLIGHTTYPE type_ = D3DRMLIGHT_AMBIENT;
    D3DCOLOR color_ = 0xFFFFFFFFu;
    D3DVALUE range_ = 1e6f;
    D3DVALUE umbra_ = 0.5f;
    D3DVALUE penumbra_ = 0.8f;
    D3DVALUE constAtten_ = 1.0f;
    D3DVALUE linAtten_ = 0.0f;
    D3DVALUE quadAtten_ = 0.0f;
    FrameImpl* enableFrame_ = nullptr; // non-owning to avoid cycles
};

// Render triangle/vertex representation shared with SW and SDL3 GPU renderers
struct RenderVertex {
    D3DVECTOR pos;
    D3DVECTOR normal;
    float u = 0.0f, v = 0.0f;
    D3DCOLOR color = 0xFFFFFFFFu;
};

struct RenderBatch {
    std::vector<RenderVertex> vertices;
    std::vector<uint32_t> indices; // triangles (3 per tri)
    TextureImpl* texture = nullptr; // non-owning for duration of frame
    MaterialImpl* material = nullptr;
    D3DRMRENDERQUALITY quality = D3DRMRENDER_GOURAUD;
    D3DCOLOR defaultColor = 0xFFFFFFFFu;
    bool wrapU = false;
    bool wrapV = false;
    bool perspective = true;
    bool zbuffer = true;
};

class FaceImpl final : public ObjectBase, public IDirect3DRMFace {
public:
    FaceImpl(Direct3DRMImpl* owner, MeshBuilderImpl* parentBuilder = nullptr);
    ~FaceImpl() override;

    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMFace*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP AddVertex(D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP AddVertexAndNormalIndexed(DWORD vertex, DWORD normal) override;
    STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override;
    STDMETHODIMP SetColor(D3DCOLOR c) override;
    STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE t) override;
    STDMETHODIMP SetTextureCoordinates(DWORD vertex, D3DVALUE u, D3DVALUE v) override;
    STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL m) override;
    STDMETHODIMP SetTextureTopology(BOOL wrap_u, BOOL wrap_v) override;
    STDMETHODIMP GetVertex(DWORD index, D3DVECTOR* vertex, D3DVECTOR* normal) override;
    STDMETHODIMP GetVertices(DWORD* vertex_count, D3DVECTOR* coords, D3DVECTOR* normals) override;
    STDMETHODIMP GetTextureCoordinates(DWORD vertex, D3DVALUE* u, D3DVALUE* v) override;
    STDMETHODIMP GetTextureTopology(BOOL* wrap_u, BOOL* wrap_v) override;
    STDMETHODIMP GetNormal(D3DVECTOR* n) override;
    STDMETHODIMP GetTexture(LPDIRECT3DRMTEXTURE* out) override;
    STDMETHODIMP GetMaterial(LPDIRECT3DRMMATERIAL* out) override;
    STDMETHODIMP_(int) GetVertexCount() override { SceneLock lock; return static_cast<int>(vIndices_.size()); }
    STDMETHODIMP_(int) GetVertexIndex(DWORD which) override;
    STDMETHODIMP_(int) GetTextureCoordinateIndex(DWORD which) override;
    STDMETHODIMP_(D3DCOLOR) GetColor() override { return color_; }

    // Face2 tear-off
    struct Face2Shim final : public IDirect3DRMFace2 {
        FaceImpl* self;
        explicit Face2Shim(FaceImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP AddVertex(D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->AddVertex(x, y, z); }
        STDMETHODIMP AddVertexAndNormalIndexed(DWORD v, DWORD n) override { return self->AddVertexAndNormalIndexed(v, n); }
        STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return self->SetColorRGB(r, g, b); }
        STDMETHODIMP SetColor(D3DCOLOR c) override { return self->SetColor(c); }
        STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE3 t) override;
        STDMETHODIMP SetTextureCoordinates(DWORD v, D3DVALUE u, D3DVALUE v2) override { return self->SetTextureCoordinates(v, u, v2); }
        STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL2 m) override;
        STDMETHODIMP SetTextureTopology(BOOL wu, BOOL wv) override { return self->SetTextureTopology(wu, wv); }
        STDMETHODIMP GetVertex(DWORD i, D3DVECTOR* v, D3DVECTOR* n) override { return self->GetVertex(i, v, n); }
        STDMETHODIMP GetVertices(DWORD* vc, D3DVECTOR* c, D3DVECTOR* n) override { return self->GetVertices(vc, c, n); }
        STDMETHODIMP GetTextureCoordinates(DWORD i, D3DVALUE* u, D3DVALUE* v) override { return self->GetTextureCoordinates(i, u, v); }
        STDMETHODIMP GetTextureTopology(BOOL* wu, BOOL* wv) override { return self->GetTextureTopology(wu, wv); }
        STDMETHODIMP GetNormal(D3DVECTOR* n) override { return self->GetNormal(n); }
        STDMETHODIMP GetTexture(LPDIRECT3DRMTEXTURE3* out) override;
        STDMETHODIMP GetMaterial(LPDIRECT3DRMMATERIAL2* out) override;
        STDMETHODIMP_(int) GetVertexCount() override { return self->GetVertexCount(); }
        STDMETHODIMP_(int) GetVertexIndex(DWORD w) override { return self->GetVertexIndex(w); }
        STDMETHODIMP_(int) GetTextureCoordinateIndex(DWORD w) override { return self->GetTextureCoordinateIndex(w); }
        STDMETHODIMP_(D3DCOLOR) GetColor() override { return self->GetColor(); }
    } face2_{ this };

    IDirect3DRMFace2* AsFace2() { return &face2_; }

    MeshBuilderImpl* builder_ = nullptr; // non-owning when owned by MeshBuilder
    // Standalone vertex/normal storage used when face is created via IDirect3DRM::CreateFace before AddFace
    std::vector<D3DVECTOR> localVertices_;
    std::vector<D3DVECTOR> localNormals_;
    std::vector<std::pair<float, float>> localUVs_;
    std::vector<bool> localUVSet_;
    std::vector<DWORD> vIndices_;
    std::vector<DWORD> nIndices_; // UINT32_MAX means none
    D3DCOLOR color_ = 0xFFFFFFFFu;
    bool colorSet_ = false;
    TextureImpl* texture_ = nullptr;   // owning AddRef
    MaterialImpl* material_ = nullptr; // owning AddRef
    BOOL wrapU_ = FALSE;
    BOOL wrapV_ = FALSE;
};

struct MeshGroup {
    std::vector<D3DRMVERTEX> vertices;
    std::vector<unsigned> faceData;
    unsigned fCount = 0;
    unsigned vPerFace = 0;
    D3DCOLOR color = 0xFFFFFFFFu;
    D3DRMMAPPING mapping = D3DRMMAP_PERSPCORRECT;
    D3DRMRENDERQUALITY quality = D3DRMRENDER_GOURAUD;
    MaterialImpl* material = nullptr;
    TextureImpl* texture = nullptr;
};

class MeshImpl final : public ObjectBase, public IDirect3DRMMesh {
public:
    explicit MeshImpl(Direct3DRMImpl* owner);
    ~MeshImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMMesh*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Scale(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) override;
    STDMETHODIMP Translate(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) override;
    STDMETHODIMP GetBox(D3DRMBOX* box) override;
    STDMETHODIMP AddGroup(unsigned vCount, unsigned fCount, unsigned vPerFace, unsigned* fData, D3DRMGROUPINDEX* returnId) override;
    STDMETHODIMP SetVertices(D3DRMGROUPINDEX id, unsigned index, unsigned count, D3DRMVERTEX* values) override;
    STDMETHODIMP SetGroupColor(D3DRMGROUPINDEX id, D3DCOLOR value) override;
    STDMETHODIMP SetGroupColorRGB(D3DRMGROUPINDEX id, D3DVALUE red, D3DVALUE green, D3DVALUE blue) override;
    STDMETHODIMP SetGroupMapping(D3DRMGROUPINDEX id, D3DRMMAPPING value) override;
    STDMETHODIMP SetGroupQuality(D3DRMGROUPINDEX id, D3DRMRENDERQUALITY value) override;
    STDMETHODIMP SetGroupMaterial(D3DRMGROUPINDEX id, LPDIRECT3DRMMATERIAL value) override;
    STDMETHODIMP SetGroupTexture(D3DRMGROUPINDEX id, LPDIRECT3DRMTEXTURE value) override;
    STDMETHODIMP_(unsigned) GetGroupCount() override { SceneLock lock; return static_cast<unsigned>(groups_.size()); }
    STDMETHODIMP GetGroup(D3DRMGROUPINDEX id, unsigned* vCount, unsigned* fCount, unsigned* vPerFace, DWORD* fDataSize, unsigned* fData) override;
    STDMETHODIMP GetVertices(D3DRMGROUPINDEX id, DWORD index, DWORD count, D3DRMVERTEX* returnPtr) override;
    STDMETHODIMP_(D3DCOLOR) GetGroupColor(D3DRMGROUPINDEX id) override;
    STDMETHODIMP_(D3DRMMAPPING) GetGroupMapping(D3DRMGROUPINDEX id) override;
    STDMETHODIMP_(D3DRMRENDERQUALITY) GetGroupQuality(D3DRMGROUPINDEX id) override;
    STDMETHODIMP GetGroupMaterial(D3DRMGROUPINDEX id, LPDIRECT3DRMMATERIAL* returnPtr) override;
    STDMETHODIMP GetGroupTexture(D3DRMGROUPINDEX id, LPDIRECT3DRMTEXTURE* returnPtr) override;

    void BuildRenderBatches(std::vector<RenderBatch>& out, D3DCOLOR frameColor, TextureImpl* frameTex, MaterialImpl* frameMat, D3DRMMATERIALMODE matMode, bool zbuffer) const;

    std::vector<MeshGroup> groups_;
};

class MeshBuilderImpl final : public ObjectBase, public IDirect3DRMMeshBuilder2 {
public:
    explicit MeshBuilderImpl(Direct3DRMImpl* owner);
    ~MeshBuilderImpl() override;

    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMMeshBuilder2*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Load(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURECALLBACK cb, LPVOID lpArg) override;
    STDMETHODIMP Save(const char* filename, D3DRMXOFFORMAT fmt, D3DRMSAVEOPTIONS save) override;
    STDMETHODIMP Scale(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) override;
    STDMETHODIMP Translate(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) override;
    STDMETHODIMP SetColorSource(D3DRMCOLORSOURCE cs) override { colorSource_ = cs; return D3DRM_OK; }
    STDMETHODIMP GetBox(D3DRMBOX* box) override;
    STDMETHODIMP GenerateNormals() override { return GenerateNormals2(0.0f, 0); }
    STDMETHODIMP_(D3DRMCOLORSOURCE) GetColorSource() override { return colorSource_; }
    STDMETHODIMP AddMesh(LPDIRECT3DRMMESH mesh) override;
    STDMETHODIMP AddMeshBuilder(LPDIRECT3DRMMESHBUILDER mb) override;
    STDMETHODIMP AddFrame(LPDIRECT3DRMFRAME frame) override;
    STDMETHODIMP AddFace(LPDIRECT3DRMFACE face) override;
    STDMETHODIMP AddFaces(DWORD vcount, D3DVECTOR* vertices, DWORD ncount, D3DVECTOR* normals, DWORD* data, LPDIRECT3DRMFACEARRAY* outFaces) override;
    STDMETHODIMP ReserveSpace(DWORD vc, DWORD nc, DWORD fc) override;
    STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override;
    STDMETHODIMP SetColor(D3DCOLOR c) override;
    STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE t) override;
    STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL m) override;
    STDMETHODIMP SetTextureTopology(BOOL wrap_u, BOOL wrap_v) override;
    STDMETHODIMP SetQuality(D3DRMRENDERQUALITY q) override { quality_ = q; return D3DRM_OK; }
    STDMETHODIMP SetPerspective(BOOL p) override { perspective_ = p; return D3DRM_OK; }
    STDMETHODIMP SetVertex(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP SetNormal(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP SetTextureCoordinates(DWORD index, D3DVALUE u, D3DVALUE v) override;
    STDMETHODIMP SetVertexColor(DWORD index, D3DCOLOR c) override;
    STDMETHODIMP SetVertexColorRGB(DWORD index, D3DVALUE r, D3DVALUE g, D3DVALUE b) override;
    STDMETHODIMP GetFaces(LPDIRECT3DRMFACEARRAY* out) override;
    STDMETHODIMP GetVertices(DWORD* vcount, D3DVECTOR* vertices, DWORD* ncount, D3DVECTOR* normals, DWORD* face_data_size, DWORD* face_data) override;
    STDMETHODIMP GetTextureCoordinates(DWORD index, D3DVALUE* u, D3DVALUE* v) override;
    STDMETHODIMP_(int) AddVertex(D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP_(int) AddNormal(D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP CreateFace(LPDIRECT3DRMFACE* out) override;
    STDMETHODIMP_(D3DRMRENDERQUALITY) GetQuality() override { return quality_; }
    STDMETHODIMP_(BOOL) GetPerspective() override { return perspective_; }
    STDMETHODIMP_(int) GetFaceCount() override { SceneLock lock; return static_cast<int>(faces_.size()); }
    STDMETHODIMP_(int) GetVertexCount() override { SceneLock lock; return static_cast<int>(vertices_.size()); }
    STDMETHODIMP_(D3DCOLOR) GetVertexColor(DWORD index) override;
    STDMETHODIMP CreateMesh(LPDIRECT3DRMMESH* out) override;
    STDMETHODIMP GenerateNormals2(D3DVALUE crease, DWORD dwFlags) override;
    STDMETHODIMP GetFace(DWORD index, LPDIRECT3DRMFACE* out) override;

    // MeshBuilder3 tear-off
    struct MB3Shim final : public IDirect3DRMMeshBuilder3 {
        MeshBuilderImpl* self;
        explicit MB3Shim(MeshBuilderImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP Load(LPVOID fn, LPVOID name, D3DRMLOADOPTIONS fl, D3DRMLOADTEXTURE3CALLBACK cb3, LPVOID arg) override;
        STDMETHODIMP Save(const char* f, D3DRMXOFFORMAT fmt, D3DRMSAVEOPTIONS s) override { return self->Save(f, fmt, s); }
        STDMETHODIMP Scale(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) override { return self->Scale(sx, sy, sz); }
        STDMETHODIMP Translate(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) override { return self->Translate(tx, ty, tz); }
        STDMETHODIMP SetColorSource(D3DRMCOLORSOURCE cs) override { return self->SetColorSource(cs); }
        STDMETHODIMP GetBox(D3DRMBOX* b) override { return self->GetBox(b); }
        STDMETHODIMP GenerateNormals(D3DVALUE crease, DWORD f) override { return self->GenerateNormals2(crease, f); }
        STDMETHODIMP_(D3DRMCOLORSOURCE) GetColorSource() override { return self->GetColorSource(); }
        STDMETHODIMP AddMesh(LPDIRECT3DRMMESH m) override { return self->AddMesh(m); }
        STDMETHODIMP AddMeshBuilder(LPDIRECT3DRMMESHBUILDER3 mb3, DWORD flags) override;
        STDMETHODIMP AddFrame(LPDIRECT3DRMFRAME3 fr3) override;
        STDMETHODIMP AddFace(LPDIRECT3DRMFACE2 f2) override;
        STDMETHODIMP AddFaces(DWORD vc, D3DVECTOR* v, DWORD nc, D3DVECTOR* n, DWORD* d, LPDIRECT3DRMFACEARRAY* fa) override { return self->AddFaces(vc, v, nc, n, d, fa); }
        STDMETHODIMP ReserveSpace(DWORD vc, DWORD nc, DWORD fc) override { return self->ReserveSpace(vc, nc, fc); }
        STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return self->SetColorRGB(r, g, b); }
        STDMETHODIMP SetColor(D3DCOLOR c) override { return self->SetColor(c); }
        STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE3 t3) override;
        STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL2 m2) override;
        STDMETHODIMP SetTextureTopology(BOOL wu, BOOL wv) override { return self->SetTextureTopology(wu, wv); }
        STDMETHODIMP SetQuality(D3DRMRENDERQUALITY q) override { return self->SetQuality(q); }
        STDMETHODIMP SetPerspective(BOOL p) override { return self->SetPerspective(p); }
        STDMETHODIMP SetVertex(DWORD i, D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->SetVertex(i, x, y, z); }
        STDMETHODIMP SetNormal(DWORD i, D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->SetNormal(i, x, y, z); }
        STDMETHODIMP SetTextureCoordinates(DWORD i, D3DVALUE u, D3DVALUE v) override { return self->SetTextureCoordinates(i, u, v); }
        STDMETHODIMP SetVertexColor(DWORD i, D3DCOLOR c) override { return self->SetVertexColor(i, c); }
        STDMETHODIMP SetVertexColorRGB(DWORD i, D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return self->SetVertexColorRGB(i, r, g, b); }
        STDMETHODIMP GetFaces(LPDIRECT3DRMFACEARRAY* fa) override { return self->GetFaces(fa); }
        STDMETHODIMP GetGeometry(DWORD* vc, D3DVECTOR* v, DWORD* nc, D3DVECTOR* n, DWORD* fs, DWORD* fd) override { return self->GetVertices(vc, v, nc, n, fs, fd); }
        STDMETHODIMP GetTextureCoordinates(DWORD i, D3DVALUE* u, D3DVALUE* v) override { return self->GetTextureCoordinates(i, u, v); }
        STDMETHODIMP_(int) AddVertex(D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->AddVertex(x, y, z); }
        STDMETHODIMP_(int) AddNormal(D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->AddNormal(x, y, z); }
        STDMETHODIMP CreateFace(LPDIRECT3DRMFACE2* out) override;
        STDMETHODIMP_(D3DRMRENDERQUALITY) GetQuality() override { return self->GetQuality(); }
        STDMETHODIMP_(BOOL) GetPerspective() override { return self->GetPerspective(); }
        STDMETHODIMP_(int) GetFaceCount() override { return self->GetFaceCount(); }
        STDMETHODIMP_(int) GetVertexCount() override { return self->GetVertexCount(); }
        STDMETHODIMP_(D3DCOLOR) GetVertexColor(DWORD i) override { return self->GetVertexColor(i); }
        STDMETHODIMP CreateMesh(LPDIRECT3DRMMESH* m) override { return self->CreateMesh(m); }
        STDMETHODIMP GetFace(DWORD i, LPDIRECT3DRMFACE2* out) override;
        STDMETHODIMP GetVertex(DWORD i, LPD3DVECTOR out) override;
        STDMETHODIMP GetNormal(DWORD i, LPD3DVECTOR out) override;
        STDMETHODIMP DeleteVertices(DWORD first, DWORD count) override;
        STDMETHODIMP DeleteNormals(DWORD first, DWORD count) override;
        STDMETHODIMP DeleteFace(LPDIRECT3DRMFACE2 face) override;
        STDMETHODIMP Empty(DWORD flags) override;
        STDMETHODIMP Optimize(DWORD) override { return D3DRM_OK; }
        STDMETHODIMP AddFacesIndexed(DWORD flags, DWORD* indices, DWORD* first, DWORD* count) override;
        STDMETHODIMP CreateSubMesh(LPUNKNOWN* out) override;
        STDMETHODIMP GetParentMesh(DWORD flags, LPUNKNOWN* out) override;
        STDMETHODIMP GetSubMeshes(LPDWORD count, LPUNKNOWN* out) override;
        STDMETHODIMP DeleteSubMesh(LPUNKNOWN sub) override;
        STDMETHODIMP Enable(DWORD flags) override { self->enableFlags_ = flags; return D3DRM_OK; }
        STDMETHODIMP GetEnable(DWORD* out) override { if (out) *out = self->enableFlags_; return D3DRM_OK; }
        STDMETHODIMP AddTriangles(DWORD flags, DWORD format, DWORD vcount, LPVOID data) override;
        STDMETHODIMP SetVertices(DWORD first, DWORD count, LPD3DVECTOR v) override;
        STDMETHODIMP GetVertices(DWORD first, LPDWORD count, LPD3DVECTOR v) override;
        STDMETHODIMP SetNormals(DWORD first, DWORD count, LPD3DVECTOR n) override;
        STDMETHODIMP GetNormals(DWORD first, LPDWORD count, LPD3DVECTOR n) override;
        STDMETHODIMP_(int) GetNormalCount() override { return static_cast<int>(self->normals_.size()); }
    } mb3_{ this };

    IDirect3DRMMeshBuilder* AsMB1() { return static_cast<IDirect3DRMMeshBuilder*>(this); }
    IDirect3DRMMeshBuilder3* AsMB3() { return &mb3_; }

    void BuildRenderBatches(std::vector<RenderBatch>& out, D3DCOLOR frameColor, TextureImpl* frameTex, MaterialImpl* frameMat, D3DRMMATERIALMODE matMode, bool zbuffer) const;
    void CopyFrom(const MeshBuilderImpl& src);

    std::vector<D3DVECTOR> vertices_;
    std::vector<D3DVECTOR> normals_;
    std::vector<std::pair<float, float>> uvs_;
    std::vector<D3DCOLOR> vertexColors_;
    std::vector<FaceImpl*> faces_; // owning AddRef
    std::vector<MeshBuilderImpl*> subMeshes_; // owning AddRef
    MeshBuilderImpl* parentMesh_ = nullptr; // non-owning
    D3DRMCOLORSOURCE colorSource_ = D3DRMCOLOR_FROMFACE;
    D3DRMRENDERQUALITY quality_ = D3DRMRENDER_GOURAUD;
    BOOL perspective_ = TRUE;
    D3DCOLOR defaultColor_ = 0xFFFFFFFFu;
    TextureImpl* defaultTexture_ = nullptr;
    MaterialImpl* defaultMaterial_ = nullptr;
    BOOL wrapU_ = FALSE;
    BOOL wrapV_ = FALSE;
    DWORD enableFlags_ = D3DRMMESHBUILDER_RENDERENABLE | D3DRMMESHBUILDER_PICKENABLE;
};

class ProgressiveMeshImpl final : public ObjectBase, public IDirect3DRMProgressiveMesh {
public:
    explicit ProgressiveMeshImpl(Direct3DRMImpl* owner);
    ~ProgressiveMeshImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMProgressiveMesh*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Load(LPVOID lpObjLocation, LPVOID lpObjId, D3DRMLOADOPTIONS dloLoadflags, D3DRMLOADTEXTURECALLBACK lpCallback, LPVOID lpArg) override;
    STDMETHODIMP GetLoadStatus(LPD3DRMPMESHLOADSTATUS lpStatus) override;
    STDMETHODIMP SetMinRenderDetail(D3DVALUE v) override { minDetail_ = v; return D3DRM_OK; }
    STDMETHODIMP Abort(DWORD) override { return D3DRM_OK; }
    STDMETHODIMP GetFaceDetail(LPDWORD out) override;
    STDMETHODIMP GetVertexDetail(LPDWORD out) override;
    STDMETHODIMP SetFaceDetail(DWORD c) override { faceDetail_ = c; return D3DRM_OK; }
    STDMETHODIMP SetVertexDetail(DWORD c) override { vertexDetail_ = c; return D3DRM_OK; }
    STDMETHODIMP GetFaceDetailRange(LPDWORD mn, LPDWORD mx) override;
    STDMETHODIMP GetVertexDetailRange(LPDWORD mn, LPDWORD mx) override;
    STDMETHODIMP GetDetail(D3DVALUE* out) override { if (!out) return E_POINTER; *out = detail_; return D3DRM_OK; }
    STDMETHODIMP SetDetail(D3DVALUE v) override { detail_ = std::max(0.0f, std::min(1.0f, v)); return D3DRM_OK; }
    STDMETHODIMP RegisterEvents(HANDLE, DWORD, DWORD) override { return D3DRM_OK; }
    STDMETHODIMP CreateMesh(LPDIRECT3DRMMESH* out) override;
    STDMETHODIMP Duplicate(LPDIRECT3DRMPROGRESSIVEMESH* out) override;
    STDMETHODIMP GetBox(LPD3DRMBOX lpBBox) override;
    STDMETHODIMP SetQuality(D3DRMRENDERQUALITY q) override;
    STDMETHODIMP GetQuality(LPD3DRMRENDERQUALITY out) override;

    MeshBuilderImpl* backing_ = nullptr; // owning AddRef
    D3DVALUE detail_ = 1.0f;
    D3DVALUE minDetail_ = 0.0f;
    DWORD faceDetail_ = 0;
    DWORD vertexDetail_ = 0;
    bool loaded_ = false;
};

// =============================================================================
// Frame, Animation, AnimationSet, Shadow, Wrap, UserVisual, Interpolator
// =============================================================================
class FrameImpl final : public ObjectBase, public IDirect3DRMFrame2 {
public:
    FrameImpl(Direct3DRMImpl* owner, FrameImpl* parent);
    ~FrameImpl() override;

    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMFrame2*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    // IDirect3DRMFrame
    STDMETHODIMP AddChild(LPDIRECT3DRMFRAME child) override;
    STDMETHODIMP AddLight(LPDIRECT3DRMLIGHT light) override;
    STDMETHODIMP AddMoveCallback(D3DRMFRAMEMOVECALLBACK cb, VOID* arg) override;
    STDMETHODIMP AddTransform(D3DRMCOMBINETYPE type, D3DRMMATRIX4D mat) override;
    STDMETHODIMP AddTranslation(D3DRMCOMBINETYPE type, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP AddScale(D3DRMCOMBINETYPE type, D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) override;
    STDMETHODIMP AddRotation(D3DRMCOMBINETYPE type, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) override;
    STDMETHODIMP AddVisual(LPDIRECT3DRMVISUAL vis) override;
    STDMETHODIMP GetChildren(LPDIRECT3DRMFRAMEARRAY* children) override;
    STDMETHODIMP_(D3DCOLOR) GetColor() override { return color_; }
    STDMETHODIMP GetLights(LPDIRECT3DRMLIGHTARRAY* lights) override;
    STDMETHODIMP_(D3DRMMATERIALMODE) GetMaterialMode() override { return materialMode_; }
    STDMETHODIMP GetParent(LPDIRECT3DRMFRAME* out) override;
    STDMETHODIMP GetPosition(LPDIRECT3DRMFRAME ref, LPD3DVECTOR out) override;
    STDMETHODIMP GetRotation(LPDIRECT3DRMFRAME ref, LPD3DVECTOR axis, LPD3DVALUE theta) override;
    STDMETHODIMP GetScene(LPDIRECT3DRMFRAME* out) override;
    STDMETHODIMP_(D3DRMSORTMODE) GetSortMode() override { return sortMode_; }
    STDMETHODIMP GetTexture(LPDIRECT3DRMTEXTURE* out) override;
    STDMETHODIMP GetTransform(D3DRMMATRIX4D out) override;
    STDMETHODIMP GetVelocity(LPDIRECT3DRMFRAME ref, LPD3DVECTOR out, BOOL with_rot) override;
    STDMETHODIMP GetOrientation(LPDIRECT3DRMFRAME ref, LPD3DVECTOR dir, LPD3DVECTOR up) override;
    STDMETHODIMP GetVisuals(LPDIRECT3DRMVISUALARRAY* visuals) override;
    STDMETHODIMP GetTextureTopology(BOOL* wu, BOOL* wv) override { if (wu) *wu = wrapU_; if (wv) *wv = wrapV_; return D3DRM_OK; }
    STDMETHODIMP InverseTransform(D3DVECTOR* d, D3DVECTOR* s) override;
    STDMETHODIMP Load(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS flags, D3DRMLOADTEXTURECALLBACK cb, LPVOID arg) override;
    STDMETHODIMP LookAt(LPDIRECT3DRMFRAME target, LPDIRECT3DRMFRAME ref, D3DRMFRAMECONSTRAINT c) override;
    STDMETHODIMP Move(D3DVALUE delta) override;
    STDMETHODIMP DeleteChild(LPDIRECT3DRMFRAME child) override;
    STDMETHODIMP DeleteLight(LPDIRECT3DRMLIGHT light) override;
    STDMETHODIMP DeleteMoveCallback(D3DRMFRAMEMOVECALLBACK cb, VOID* arg) override;
    STDMETHODIMP DeleteVisual(LPDIRECT3DRMVISUAL vis) override;
    STDMETHODIMP_(D3DCOLOR) GetSceneBackground() override { return sceneBg_; }
    STDMETHODIMP GetSceneBackgroundDepth(LPDIRECTDRAWSURFACE* out) override { if (out) *out = nullptr; return D3DRM_OK; }
    STDMETHODIMP_(D3DCOLOR) GetSceneFogColor() override { return fogColor_; }
    STDMETHODIMP_(BOOL) GetSceneFogEnable() override { return fogEnable_; }
    STDMETHODIMP_(D3DRMFOGMODE) GetSceneFogMode() override { return fogMode_; }
    STDMETHODIMP GetSceneFogParams(D3DVALUE* s, D3DVALUE* e, D3DVALUE* d) override {
        if (s) { *s = fogStart_; }
        if (e) { *e = fogEnd_; }
        if (d) { *d = fogDensity_; }
        return D3DRM_OK;
    }
    STDMETHODIMP SetSceneBackground(D3DCOLOR c) override { sceneBg_ = c; return D3DRM_OK; }
    STDMETHODIMP SetSceneBackgroundRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { sceneBg_ = D3DRMCreateColorRGB(r, g, b); return D3DRM_OK; }
    STDMETHODIMP SetSceneBackgroundDepth(LPDIRECTDRAWSURFACE) override { return D3DRM_OK; }
    STDMETHODIMP SetSceneBackgroundImage(LPDIRECT3DRMTEXTURE t) override;
    STDMETHODIMP SetSceneFogEnable(BOOL e) override { fogEnable_ = e; return D3DRM_OK; }
    STDMETHODIMP SetSceneFogColor(D3DCOLOR c) override { fogColor_ = c; return D3DRM_OK; }
    STDMETHODIMP SetSceneFogMode(D3DRMFOGMODE m) override { fogMode_ = m; return D3DRM_OK; }
    STDMETHODIMP SetSceneFogParams(D3DVALUE s, D3DVALUE e, D3DVALUE d) override { fogStart_ = s; fogEnd_ = e; fogDensity_ = d; return D3DRM_OK; }
    STDMETHODIMP SetColor(D3DCOLOR c) override { color_ = c; return D3DRM_OK; }
    STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { color_ = D3DRMCreateColorRGB(r, g, b); return D3DRM_OK; }
    STDMETHODIMP_(D3DRMZBUFFERMODE) GetZbufferMode() override { return zbufMode_; }
    STDMETHODIMP SetMaterialMode(D3DRMMATERIALMODE m) override { materialMode_ = m; return D3DRM_OK; }
    STDMETHODIMP SetOrientation(LPDIRECT3DRMFRAME ref, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) override;
    STDMETHODIMP SetPosition(LPDIRECT3DRMFRAME ref, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP SetRotation(LPDIRECT3DRMFRAME ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) override;
    STDMETHODIMP SetSortMode(D3DRMSORTMODE m) override { sortMode_ = m; return D3DRM_OK; }
    STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE t) override;
    STDMETHODIMP SetTextureTopology(BOOL wu, BOOL wv) override { wrapU_ = wu; wrapV_ = wv; return D3DRM_OK; }
    STDMETHODIMP SetVelocity(LPDIRECT3DRMFRAME ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL with_rot) override;
    STDMETHODIMP SetZbufferMode(D3DRMZBUFFERMODE m) override { zbufMode_ = m; return D3DRM_OK; }
    STDMETHODIMP Transform(D3DVECTOR* d, D3DVECTOR* s) override;

    // IDirect3DRMFrame2
    STDMETHODIMP AddMoveCallback2(D3DRMFRAMEMOVECALLBACK cb, VOID* arg, DWORD flags) override;
    STDMETHODIMP GetBox(LPD3DRMBOX b) override;
    STDMETHODIMP_(BOOL) GetBoxEnable() override { return boxEnable_; }
    STDMETHODIMP GetAxes(LPD3DVECTOR dir, LPD3DVECTOR up) override { if (dir) *dir = axisDir_; if (up) *up = axisUp_; return D3DRM_OK; }
    STDMETHODIMP GetMaterial(LPDIRECT3DRMMATERIAL* out) override;
    STDMETHODIMP_(BOOL) GetInheritAxes() override { return inheritAxes_; }
    STDMETHODIMP GetHierarchyBox(LPD3DRMBOX b) override;
    STDMETHODIMP SetBox(LPD3DRMBOX b) override { if (b) { box_ = *b; hasBox_ = true; } return D3DRM_OK; }
    STDMETHODIMP SetBoxEnable(BOOL e) override { boxEnable_ = e; return D3DRM_OK; }
    STDMETHODIMP SetAxes(D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) override {
        axisDir_ = { dx, dy, dz }; axisUp_ = { ux, uy, uz }; return D3DRM_OK;
    }
    STDMETHODIMP SetInheritAxes(BOOL inh) override { inheritAxes_ = inh; return D3DRM_OK; }
    STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL m) override;
    STDMETHODIMP SetQuaternion(LPDIRECT3DRMFRAME ref, D3DRMQUATERNION* q) override;
    STDMETHODIMP RayPick(LPDIRECT3DRMFRAME ref, LPD3DRMRAY ray, DWORD flags, LPDIRECT3DRMPICKED2ARRAY* out) override;
    STDMETHODIMP Save(LPCSTR, D3DRMXOFFORMAT, D3DRMSAVEOPTIONS) override { return E_NOTIMPL; }

    // Stable Frame3 tear-off (crucial for COM identity in D3DFrameCopy!)
    struct Frame3Shim final : public IDirect3DRMFrame3 {
        FrameImpl* self;
        explicit Frame3Shim(FrameImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP AddChild(LPDIRECT3DRMFRAME3 c) override;
        STDMETHODIMP AddLight(LPDIRECT3DRMLIGHT l) override { return self->AddLight(l); }
        STDMETHODIMP AddMoveCallback(D3DRMFRAME3MOVECALLBACK cb, VOID* arg, DWORD flags) override;
        STDMETHODIMP AddTransform(D3DRMCOMBINETYPE t, D3DRMMATRIX4D m) override { return self->AddTransform(t, m); }
        STDMETHODIMP AddTranslation(D3DRMCOMBINETYPE t, D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->AddTranslation(t, x, y, z); }
        STDMETHODIMP AddScale(D3DRMCOMBINETYPE t, D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) override { return self->AddScale(t, sx, sy, sz); }
        STDMETHODIMP AddRotation(D3DRMCOMBINETYPE t, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE th) override { return self->AddRotation(t, x, y, z, th); }
        STDMETHODIMP AddVisual(LPUNKNOWN u) override;
        STDMETHODIMP GetChildren(LPDIRECT3DRMFRAMEARRAY* c) override { return self->GetChildren(c); }
        STDMETHODIMP_(D3DCOLOR) GetColor() override { return self->GetColor(); }
        STDMETHODIMP GetLights(LPDIRECT3DRMLIGHTARRAY* l) override { return self->GetLights(l); }
        STDMETHODIMP_(D3DRMMATERIALMODE) GetMaterialMode() override { return self->GetMaterialMode(); }
        STDMETHODIMP GetParent(LPDIRECT3DRMFRAME3* out) override;
        STDMETHODIMP GetPosition(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR out) override;
        STDMETHODIMP GetRotation(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR axis, LPD3DVALUE th) override;
        STDMETHODIMP GetScene(LPDIRECT3DRMFRAME3* out) override;
        STDMETHODIMP_(D3DRMSORTMODE) GetSortMode() override { return self->GetSortMode(); }
        STDMETHODIMP GetTexture(LPDIRECT3DRMTEXTURE3* out) override;
        STDMETHODIMP GetTransform(LPDIRECT3DRMFRAME3 ref, D3DRMMATRIX4D out) override;
        STDMETHODIMP GetVelocity(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR out, BOOL wr) override;
        STDMETHODIMP GetOrientation(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR dir, LPD3DVECTOR up) override;
        STDMETHODIMP GetVisuals(LPDWORD count, LPUNKNOWN* out) override;
        STDMETHODIMP InverseTransform(D3DVECTOR* d, D3DVECTOR* s) override { return self->InverseTransform(d, s); }
        STDMETHODIMP Load(LPVOID fn, LPVOID name, D3DRMLOADOPTIONS fl, D3DRMLOADTEXTURE3CALLBACK cb, LPVOID arg) override;
        STDMETHODIMP LookAt(LPDIRECT3DRMFRAME3 target, LPDIRECT3DRMFRAME3 ref, D3DRMFRAMECONSTRAINT c) override;
        STDMETHODIMP Move(D3DVALUE delta) override { return self->Move(delta); }
        STDMETHODIMP DeleteChild(LPDIRECT3DRMFRAME3 c) override;
        STDMETHODIMP DeleteLight(LPDIRECT3DRMLIGHT l) override { return self->DeleteLight(l); }
        STDMETHODIMP DeleteMoveCallback(D3DRMFRAME3MOVECALLBACK cb, VOID* arg) override;
        STDMETHODIMP DeleteVisual(LPUNKNOWN u) override;
        STDMETHODIMP_(D3DCOLOR) GetSceneBackground() override { return self->GetSceneBackground(); }
        STDMETHODIMP GetSceneBackgroundDepth(LPDIRECTDRAWSURFACE* out) override { return self->GetSceneBackgroundDepth(out); }
        STDMETHODIMP_(D3DCOLOR) GetSceneFogColor() override { return self->GetSceneFogColor(); }
        STDMETHODIMP_(BOOL) GetSceneFogEnable() override { return self->GetSceneFogEnable(); }
        STDMETHODIMP_(D3DRMFOGMODE) GetSceneFogMode() override { return self->GetSceneFogMode(); }
        STDMETHODIMP GetSceneFogParams(D3DVALUE* s, D3DVALUE* e, D3DVALUE* d) override { return self->GetSceneFogParams(s, e, d); }
        STDMETHODIMP SetSceneBackground(D3DCOLOR c) override { return self->SetSceneBackground(c); }
        STDMETHODIMP SetSceneBackgroundRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return self->SetSceneBackgroundRGB(r, g, b); }
        STDMETHODIMP SetSceneBackgroundDepth(LPDIRECTDRAWSURFACE s) override { return self->SetSceneBackgroundDepth(s); }
        STDMETHODIMP SetSceneBackgroundImage(LPDIRECT3DRMTEXTURE3 t) override;
        STDMETHODIMP SetSceneFogEnable(BOOL e) override { return self->SetSceneFogEnable(e); }
        STDMETHODIMP SetSceneFogColor(D3DCOLOR c) override { return self->SetSceneFogColor(c); }
        STDMETHODIMP SetSceneFogMode(D3DRMFOGMODE m) override { return self->SetSceneFogMode(m); }
        STDMETHODIMP SetSceneFogParams(D3DVALUE s, D3DVALUE e, D3DVALUE d) override { return self->SetSceneFogParams(s, e, d); }
        STDMETHODIMP SetColor(D3DCOLOR c) override { return self->SetColor(c); }
        STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return self->SetColorRGB(r, g, b); }
        STDMETHODIMP_(D3DRMZBUFFERMODE) GetZbufferMode() override { return self->GetZbufferMode(); }
        STDMETHODIMP SetMaterialMode(D3DRMMATERIALMODE m) override { return self->SetMaterialMode(m); }
        STDMETHODIMP SetOrientation(LPDIRECT3DRMFRAME3 ref, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) override;
        STDMETHODIMP SetPosition(LPDIRECT3DRMFRAME3 ref, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
        STDMETHODIMP SetRotation(LPDIRECT3DRMFRAME3 ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE th) override;
        STDMETHODIMP SetSortMode(D3DRMSORTMODE m) override { return self->SetSortMode(m); }
        STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE3 t) override;
        STDMETHODIMP SetVelocity(LPDIRECT3DRMFRAME3 ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL wr) override;
        STDMETHODIMP SetZbufferMode(D3DRMZBUFFERMODE m) override { return self->SetZbufferMode(m); }
        STDMETHODIMP Transform(D3DVECTOR* d, D3DVECTOR* s) override { return self->Transform(d, s); }
        STDMETHODIMP GetBox(LPD3DRMBOX b) override { return self->GetBox(b); }
        STDMETHODIMP_(BOOL) GetBoxEnable() override { return self->GetBoxEnable(); }
        STDMETHODIMP GetAxes(LPD3DVECTOR d, LPD3DVECTOR u) override { return self->GetAxes(d, u); }
        STDMETHODIMP GetMaterial(LPDIRECT3DRMMATERIAL2* out) override;
        STDMETHODIMP_(BOOL) GetInheritAxes() override { return self->GetInheritAxes(); }
        STDMETHODIMP GetHierarchyBox(LPD3DRMBOX b) override { return self->GetHierarchyBox(b); }
        STDMETHODIMP SetBox(LPD3DRMBOX b) override { return self->SetBox(b); }
        STDMETHODIMP SetBoxEnable(BOOL e) override { return self->SetBoxEnable(e); }
        STDMETHODIMP SetAxes(D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) override { return self->SetAxes(dx, dy, dz, ux, uy, uz); }
        STDMETHODIMP SetInheritAxes(BOOL inh) override { return self->SetInheritAxes(inh); }
        STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL2 m) override;
        STDMETHODIMP SetQuaternion(LPDIRECT3DRMFRAME3 ref, D3DRMQUATERNION* q) override;
        STDMETHODIMP RayPick(LPDIRECT3DRMFRAME3 ref, LPD3DRMRAY ray, DWORD flags, LPDIRECT3DRMPICKED2ARRAY* out) override;
        STDMETHODIMP Save(LPCSTR f, D3DRMXOFFORMAT fmt, D3DRMSAVEOPTIONS s) override { return self->Save(f, fmt, s); }
        STDMETHODIMP TransformVectors(LPDIRECT3DRMFRAME3 ref, DWORD count, LPD3DVECTOR dst, LPD3DVECTOR src) override;
        STDMETHODIMP InverseTransformVectors(LPDIRECT3DRMFRAME3 ref, DWORD count, LPD3DVECTOR dst, LPD3DVECTOR src) override;
        STDMETHODIMP SetTraversalOptions(DWORD f) override { self->traversalFlags_ = f; return D3DRM_OK; }
        STDMETHODIMP GetTraversalOptions(LPDWORD out) override { if (out) *out = self->traversalFlags_; return D3DRM_OK; }
        STDMETHODIMP SetSceneFogMethod(DWORD f) override { self->fogMethod_ = f; return D3DRM_OK; }
        STDMETHODIMP GetSceneFogMethod(LPDWORD out) override { if (out) *out = self->fogMethod_; return D3DRM_OK; }
        STDMETHODIMP SetMaterialOverride(LPD3DRMMATERIALOVERRIDE ov) override {
            if (ov) { self->matOverride_ = *ov; self->hasMatOverride_ = true; } else { self->hasMatOverride_ = false; }
            return D3DRM_OK;
        }
        STDMETHODIMP GetMaterialOverride(LPD3DRMMATERIALOVERRIDE ov) override {
            if (!ov) return E_POINTER;
            *ov = self->matOverride_;
            return D3DRM_OK;
        }
    } frame3_{ this };

    IDirect3DRMFrame* AsFrame1() { return static_cast<IDirect3DRMFrame*>(this); }
    IDirect3DRMFrame2* AsFrame2() { return static_cast<IDirect3DRMFrame2*>(this); }
    IDirect3DRMFrame3* AsFrame3() { return &frame3_; }

    Mat4 GetWorldMatrix() const;
    Mat4 GetMatrixRelativeTo(const FrameImpl* ref) const;
    FrameImpl* GetRootScene();
    const FrameImpl* GetRootScene() const;
    void CombineTransform(D3DRMCOMBINETYPE type, const Mat4& t);
    void SetLocalMatrix(const Mat4& m) { local_ = m; }

    FrameImpl* parent_ = nullptr; // non-owning; parent holds AddRef on children
    std::vector<FrameImpl*> children_;
    std::vector<LPDIRECT3DRMVISUAL> visuals_;
    std::vector<LightImpl*> lights_;

    Mat4 local_ = Mat4::Identity();
    D3DVECTOR vel_{ 0.0f, 0.0f, 0.0f };
    BOOL velWithRot_ = FALSE;
    D3DVECTOR rotAxis_{ 0.0f, 1.0f, 0.0f };
    D3DVALUE rotTheta_ = 0.0f;

    struct MoveCB1 { D3DRMFRAMEMOVECALLBACK cb; void* arg; DWORD flags; };
    struct MoveCB3 { D3DRMFRAME3MOVECALLBACK cb; void* arg; DWORD flags; };
    std::vector<MoveCB1> moveCB1_;
    std::vector<MoveCB3> moveCB3_;

    D3DCOLOR sceneBg_ = 0xFF000000u;
    TextureImpl* sceneBgImg_ = nullptr;
    D3DCOLOR fogColor_ = 0xFF000000u;
    BOOL fogEnable_ = FALSE;
    D3DRMFOGMODE fogMode_ = D3DRMFOG_LINEAR;
    D3DVALUE fogStart_ = 1.0f, fogEnd_ = 100.0f, fogDensity_ = 1.0f;
    DWORD fogMethod_ = 0;

    D3DCOLOR color_ = 0xFFFFFFFFu;
    D3DRMMATERIALMODE materialMode_ = D3DRMMATERIAL_FROMMESH;
    D3DRMZBUFFERMODE zbufMode_ = D3DRMZBUFFER_FROMPARENT;
    D3DRMSORTMODE sortMode_ = D3DRMSORT_FROMPARENT;
    TextureImpl* texture_ = nullptr;
    MaterialImpl* material_ = nullptr;
    BOOL wrapU_ = FALSE, wrapV_ = FALSE;
    D3DRMBOX box_{ {0,0,0}, {0,0,0} };
    bool hasBox_ = false;
    BOOL boxEnable_ = FALSE;
    D3DVECTOR axisDir_{ 0.0f, 0.0f, 1.0f };
    D3DVECTOR axisUp_{ 0.0f, 1.0f, 0.0f };
    BOOL inheritAxes_ = TRUE;
    DWORD traversalFlags_ = D3DRMFRAME_RENDERENABLE | D3DRMFRAME_PICKENABLE;
    D3DRMMATERIALOVERRIDE matOverride_{};
    bool hasMatOverride_ = false;
};

class AnimationImpl final : public ObjectBase, public IDirect3DRMAnimation2 {
public:
    explicit AnimationImpl(Direct3DRMImpl* owner);
    ~AnimationImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMAnimation2*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP SetOptions(D3DRMANIMATIONOPTIONS flags) override { options_ = flags; return D3DRM_OK; }
    STDMETHODIMP AddRotateKey(D3DVALUE time, D3DRMQUATERNION* q) override;
    STDMETHODIMP AddPositionKey(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP AddScaleKey(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) override;
    STDMETHODIMP DeleteKey(D3DVALUE time) override;
    STDMETHODIMP SetFrame(LPDIRECT3DRMFRAME3 frame) override;
    STDMETHODIMP SetTime(D3DVALUE time) override;
    STDMETHODIMP_(D3DRMANIMATIONOPTIONS) GetOptions() override { return options_; }
    STDMETHODIMP GetFrame(LPDIRECT3DRMFRAME3* lpD3DFrame) override;
    STDMETHODIMP DeleteKeyByID(DWORD dwID) override;
    STDMETHODIMP AddKey(LPD3DRMANIMATIONKEY lpKey) override;
    STDMETHODIMP ModifyKey(LPD3DRMANIMATIONKEY lpKey) override;
    STDMETHODIMP GetKeys(D3DVALUE dvTimeMin, D3DVALUE dvTimeMax, LPDWORD lpdwNumKeys, LPD3DRMANIMATIONKEY lpKey) override;

    // Animation1 tear-off (SetFrame takes LPDIRECT3DRMFRAME instead of LPDIRECT3DRMFRAME3!)
    struct Anim1Shim final : public IDirect3DRMAnimation {
        AnimationImpl* self;
        explicit Anim1Shim(AnimationImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP SetOptions(D3DRMANIMATIONOPTIONS f) override { return self->SetOptions(f); }
        STDMETHODIMP AddRotateKey(D3DVALUE t, D3DRMQUATERNION* q) override { return self->AddRotateKey(t, q); }
        STDMETHODIMP AddPositionKey(D3DVALUE t, D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->AddPositionKey(t, x, y, z); }
        STDMETHODIMP AddScaleKey(D3DVALUE t, D3DVALUE x, D3DVALUE y, D3DVALUE z) override { return self->AddScaleKey(t, x, y, z); }
        STDMETHODIMP DeleteKey(D3DVALUE t) override { return self->DeleteKey(t); }
        STDMETHODIMP SetFrame(LPDIRECT3DRMFRAME f) override;
        STDMETHODIMP SetTime(D3DVALUE t) override { return self->SetTime(t); }
        STDMETHODIMP_(D3DRMANIMATIONOPTIONS) GetOptions() override { return self->GetOptions(); }
    } anim1_{ this };

    IDirect3DRMAnimation* AsAnim1() { return &anim1_; }
    IDirect3DRMAnimation2* AsAnim2() { return static_cast<IDirect3DRMAnimation2*>(this); }

    void AddMatrixKey(D3DVALUE time, const Mat4& mat);

    struct MatrixKey { D3DVALUE time; Mat4 mat; DWORD id; };
    std::vector<D3DRMANIMATIONKEY> keys_;
    std::vector<MatrixKey> matrixKeys_;
    DWORD nextKeyId_ = 1;
    D3DRMANIMATIONOPTIONS options_ = D3DRMANIMATION_OPEN | D3DRMANIMATION_LINEARPOSITION | D3DRMANIMATION_SCALEANDROTATION | D3DRMANIMATION_POSITION;
    FrameImpl* targetFrame_ = nullptr; // owning AddRef
};

class AnimationSetImpl final : public ObjectBase, public IDirect3DRMAnimationSet2 {
public:
    explicit AnimationSetImpl(Direct3DRMImpl* owner);
    ~AnimationSetImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    HRESULT BaseClone(LPUNKNOWN pUnkOuter, REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMAnimationSet2*>(this); }

    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP AddAnimation(LPDIRECT3DRMANIMATION2 aid) override;
    STDMETHODIMP Load(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS flags, D3DRMLOADTEXTURE3CALLBACK cb, LPVOID arg, LPDIRECT3DRMFRAME3 parent) override;
    STDMETHODIMP DeleteAnimation(LPDIRECT3DRMANIMATION2 aid) override;
    STDMETHODIMP SetTime(D3DVALUE time) override;
    STDMETHODIMP GetAnimations(LPDIRECT3DRMANIMATIONARRAY* out) override;

    struct AnimSet1Shim final : public IDirect3DRMAnimationSet {
        AnimationSetImpl* self;
        explicit AnimSet1Shim(AnimationSetImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP AddAnimation(LPDIRECT3DRMANIMATION a) override;
        STDMETHODIMP Load(LPVOID fn, LPVOID name, D3DRMLOADOPTIONS fl, D3DRMLOADTEXTURECALLBACK cb, LPVOID arg, LPDIRECT3DRMFRAME parent) override;
        STDMETHODIMP DeleteAnimation(LPDIRECT3DRMANIMATION a) override;
        STDMETHODIMP SetTime(D3DVALUE t) override { return self->SetTime(t); }
    } set1_{ this };

    IDirect3DRMAnimationSet* AsSet1() { return &set1_; }
    IDirect3DRMAnimationSet2* AsSet2() { return static_cast<IDirect3DRMAnimationSet2*>(this); }

    std::vector<AnimationImpl*> animations_;
};

class ShadowImpl final : public ObjectBase, public IDirect3DRMShadow2 {
public:
    explicit ShadowImpl(Direct3DRMImpl* owner);
    ~ShadowImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMShadow2*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Init(LPUNKNOWN vis, LPDIRECT3DRMLIGHT light, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz) override;
    STDMETHODIMP GetVisual(LPDIRECT3DRMVISUAL* out) override;
    STDMETHODIMP SetVisual(LPUNKNOWN vis, DWORD) override;
    STDMETHODIMP GetLight(LPDIRECT3DRMLIGHT* out) override;
    STDMETHODIMP SetLight(LPDIRECT3DRMLIGHT l, DWORD) override;
    STDMETHODIMP GetPlane(LPD3DVALUE px, LPD3DVALUE py, LPD3DVALUE pz, LPD3DVALUE nx, LPD3DVALUE ny, LPD3DVALUE nz) override;
    STDMETHODIMP SetPlane(D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, DWORD) override;
    STDMETHODIMP GetOptions(LPDWORD out) override { if (out) *out = options_; return D3DRM_OK; }
    STDMETHODIMP SetOptions(DWORD opts) override { options_ = opts; return D3DRM_OK; }

    IDirect3DRMShadow* AsShadow1() { return reinterpret_cast<IDirect3DRMShadow*>(static_cast<IDirect3DRMShadow2*>(this)); }

    LPDIRECT3DRMVISUAL visual_ = nullptr;
    LightImpl* light_ = nullptr;
    D3DVECTOR planePos_{ 0, 0, 0 };
    D3DVECTOR planeNorm_{ 0, 1, 0 };
    DWORD options_ = 0;
};

class WrapImpl final : public ObjectBase, public IDirect3DRMWrap {
public:
    explicit WrapImpl(Direct3DRMImpl* owner);
    ~WrapImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMWrap*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Init(D3DRMWRAPTYPE type, LPDIRECT3DRMFRAME ref, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv) override;
    STDMETHODIMP Apply(LPDIRECT3DRMOBJECT obj) override;
    STDMETHODIMP ApplyRelative(LPDIRECT3DRMFRAME frame, LPDIRECT3DRMOBJECT obj) override;

    D3DRMWRAPTYPE type_ = D3DRMWRAP_FLAT;
    FrameImpl* ref_ = nullptr;
    D3DVECTOR orig_{ 0, 0, 0 }, dir_{ 0, 0, 1 }, up_{ 0, 1, 0 };
    float ou_ = 0.0f, ov_ = 0.0f, su_ = 1.0f, sv_ = 1.0f;
};

class UserVisualImpl final : public ObjectBase, public IDirect3DRMUserVisual {
public:
    explicit UserVisualImpl(Direct3DRMImpl* owner);
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMUserVisual*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Init(D3DRMUSERVISUALCALLBACK fn, void* arg) override { fn_ = fn; arg_ = arg; return D3DRM_OK; }

    D3DRMUSERVISUALCALLBACK fn_ = nullptr;
    void* arg_ = nullptr;
};

class ClippedVisualImpl final : public ObjectBase, public IDirect3DRMClippedVisual {
public:
    explicit ClippedVisualImpl(Direct3DRMImpl* owner);
    ~ClippedVisualImpl() override;
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMClippedVisual*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Init(LPDIRECT3DRMVISUAL v) override;
    STDMETHODIMP AddPlane(LPDIRECT3DRMFRAME3, LPD3DVECTOR, LPD3DVECTOR, DWORD, LPDWORD id) override { if (id) *id = ++nextId_; return D3DRM_OK; }
    STDMETHODIMP DeletePlane(DWORD, DWORD) override { return D3DRM_OK; }
    STDMETHODIMP GetPlaneIDs(LPDWORD c, LPDWORD, DWORD) override { if (c) *c = 0; return D3DRM_OK; }
    STDMETHODIMP GetPlane(DWORD, LPDIRECT3DRMFRAME3, LPD3DVECTOR, LPD3DVECTOR, DWORD) override { return D3DRMERR_NOTFOUND; }
    STDMETHODIMP SetPlane(DWORD, LPDIRECT3DRMFRAME3, LPD3DVECTOR, LPD3DVECTOR, DWORD) override { return D3DRM_OK; }

    LPDIRECT3DRMVISUAL visual_ = nullptr;
    DWORD nextId_ = 0;
};

// =============================================================================
// Device & Viewport & Renderer bridge
// =============================================================================
struct RenderSceneLight {
    D3DRMLIGHTTYPE type;
    float r, g, b;
    D3DVECTOR pos;
    D3DVECTOR dir;
    float range;
    float constAtten, linAtten, quadAtten;
    float cosHalfUmbra, cosHalfPenumbra;
};

class IRenderBackend;

class DeviceImpl final : public ObjectBase, public IDirect3DRMDevice2 {
public:
    explicit DeviceImpl(Direct3DRMImpl* owner);
    ~DeviceImpl() override;

    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMDevice2*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Init(ULONG width, ULONG height) override;
    STDMETHODIMP InitFromD3D(LPDIRECT3D lpD3D, LPDIRECT3DDEVICE lpD3DDev) override;
    STDMETHODIMP InitFromClipper(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID lpGUID, int width, int height) override;
    STDMETHODIMP Update() override;
    STDMETHODIMP AddUpdateCallback(D3DRMUPDATECALLBACK cb, LPVOID arg) override;
    STDMETHODIMP DeleteUpdateCallback(D3DRMUPDATECALLBACK cb, LPVOID arg) override;
    STDMETHODIMP SetBufferCount(DWORD c) override { bufferCount_ = c; return D3DRM_OK; }
    STDMETHODIMP_(DWORD) GetBufferCount() override { return bufferCount_; }
    STDMETHODIMP SetDither(BOOL d) override { dither_ = d; return D3DRM_OK; }
    STDMETHODIMP SetShades(DWORD s) override { shades_ = s; return D3DRM_OK; }
    STDMETHODIMP SetQuality(D3DRMRENDERQUALITY q) override { quality_ = q; return D3DRM_OK; }
    STDMETHODIMP SetTextureQuality(D3DRMTEXTUREQUALITY q) override { texQuality_ = q; return D3DRM_OK; }
    STDMETHODIMP GetViewports(LPDIRECT3DRMVIEWPORTARRAY* out) override;
    STDMETHODIMP_(BOOL) GetDither() override { return dither_; }
    STDMETHODIMP_(DWORD) GetShades() override { return shades_; }
    STDMETHODIMP_(DWORD) GetHeight() override { return height_; }
    STDMETHODIMP_(DWORD) GetWidth() override { return width_; }
    STDMETHODIMP_(DWORD) GetTrianglesDrawn() override { return trianglesDrawn_; }
    STDMETHODIMP_(DWORD) GetWireframeOptions() override { return 0; }
    STDMETHODIMP_(D3DRMRENDERQUALITY) GetQuality() override { return quality_; }
    STDMETHODIMP_(D3DCOLORMODEL) GetColorModel() override { return D3DCOLOR_RGB; }
    STDMETHODIMP_(D3DRMTEXTUREQUALITY) GetTextureQuality() override { return texQuality_; }
    STDMETHODIMP GetDirect3DDevice(LPDIRECT3DDEVICE* out) override { if (out) *out = nullptr; return E_NOINTERFACE; }
    STDMETHODIMP InitFromD3D2(LPDIRECT3D2, LPDIRECT3DDEVICE2) override;
    STDMETHODIMP InitFromSurface(LPGUID lpGUID, LPDIRECTDRAW lpDD, LPDIRECTDRAWSURFACE lpDDSBack) override;
    STDMETHODIMP SetRenderMode(DWORD f) override { renderMode_ = f; return D3DRM_OK; }
    STDMETHODIMP_(DWORD) GetRenderMode() override { return renderMode_; }
    STDMETHODIMP GetDirect3DDevice2(LPDIRECT3DDEVICE2* out) override { if (out) *out = nullptr; return E_NOINTERFACE; }

    struct WinDeviceShim final : public IDirect3DRMWinDevice {
        DeviceImpl* self;
        explicit WinDeviceShim(DeviceImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP HandlePaint(HDC hdc) override;
        STDMETHODIMP HandleActivate(WORD wparam) override;
    } winDev_{ this };

    struct Dev3Shim final : public IDirect3DRMDevice3 {
        DeviceImpl* self;
        explicit Dev3Shim(DeviceImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP Init(ULONG w, ULONG h) override { return self->Init(w, h); }
        STDMETHODIMP InitFromD3D(LPDIRECT3D d, LPDIRECT3DDEVICE dev) override { return self->InitFromD3D(d, dev); }
        STDMETHODIMP InitFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h) override { return self->InitFromClipper(c, g, w, h); }
        STDMETHODIMP Update() override { return self->Update(); }
        STDMETHODIMP AddUpdateCallback(D3DRMDEVICE3UPDATECALLBACK, LPVOID) override { return D3DRM_OK; }
        STDMETHODIMP DeleteUpdateCallback(D3DRMDEVICE3UPDATECALLBACK, LPVOID) override { return D3DRM_OK; }
        STDMETHODIMP SetBufferCount(DWORD c) override { return self->SetBufferCount(c); }
        STDMETHODIMP_(DWORD) GetBufferCount() override { return self->GetBufferCount(); }
        STDMETHODIMP SetDither(BOOL d) override { return self->SetDither(d); }
        STDMETHODIMP SetShades(DWORD s) override { return self->SetShades(s); }
        STDMETHODIMP SetQuality(D3DRMRENDERQUALITY q) override { return self->SetQuality(q); }
        STDMETHODIMP SetTextureQuality(D3DRMTEXTUREQUALITY q) override { return self->SetTextureQuality(q); }
        STDMETHODIMP GetViewports(LPDIRECT3DRMVIEWPORTARRAY* o) override { return self->GetViewports(o); }
        STDMETHODIMP_(BOOL) GetDither() override { return self->GetDither(); }
        STDMETHODIMP_(DWORD) GetShades() override { return self->GetShades(); }
        STDMETHODIMP_(DWORD) GetHeight() override { return self->GetHeight(); }
        STDMETHODIMP_(DWORD) GetWidth() override { return self->GetWidth(); }
        STDMETHODIMP_(DWORD) GetTrianglesDrawn() override { return self->GetTrianglesDrawn(); }
        STDMETHODIMP_(DWORD) GetWireframeOptions() override { return self->GetWireframeOptions(); }
        STDMETHODIMP_(D3DRMRENDERQUALITY) GetQuality() override { return self->GetQuality(); }
        STDMETHODIMP_(D3DCOLORMODEL) GetColorModel() override { return self->GetColorModel(); }
        STDMETHODIMP_(D3DRMTEXTUREQUALITY) GetTextureQuality() override { return self->GetTextureQuality(); }
        STDMETHODIMP GetDirect3DDevice(LPDIRECT3DDEVICE* o) override { return self->GetDirect3DDevice(o); }
        STDMETHODIMP InitFromD3D2(LPDIRECT3D2 d, LPDIRECT3DDEVICE2 dev) override { return self->InitFromD3D2(d, dev); }
        STDMETHODIMP InitFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, DWORD) override { return self->InitFromSurface(g, dd, s); }
        STDMETHODIMP SetRenderMode(DWORD f) override { return self->SetRenderMode(f); }
        STDMETHODIMP_(DWORD) GetRenderMode() override { return self->GetRenderMode(); }
        STDMETHODIMP GetDirect3DDevice2(LPDIRECT3DDEVICE2* o) override { return self->GetDirect3DDevice2(o); }
        STDMETHODIMP FindPreferredTextureFormat(DWORD, DWORD, LPDDPIXELFORMAT pf) override;
        STDMETHODIMP RenderStateChange(D3DRENDERSTATETYPE, DWORD, DWORD) override { return D3DRM_OK; }
        STDMETHODIMP LightStateChange(D3DLIGHTSTATETYPE, DWORD, DWORD) override { return D3DRM_OK; }
        STDMETHODIMP GetStateChangeOptions(DWORD, DWORD, LPDWORD f) override { if (f) *f = 0; return D3DRM_OK; }
        STDMETHODIMP SetStateChangeOptions(DWORD, DWORD, DWORD) override { return D3DRM_OK; }
    } dev3_{ this };

    IDirect3DRMDevice* AsDevice1() { return static_cast<IDirect3DRMDevice*>(this); }
    IDirect3DRMDevice2* AsDevice2() { return static_cast<IDirect3DRMDevice2*>(this); }
    IDirect3DRMDevice3* AsDevice3() { return &dev3_; }
    IDirect3DRMWinDevice* AsWinDevice() { return &winDev_; }

    void AttachViewport(ViewportImpl* vp);
    void DetachViewport(ViewportImpl* vp);
    void ResizeFramebuffer(uint32_t w, uint32_t h);
    void BlitToDC(HDC hdc);
    void SyncToDirectDrawSurface();

    const uint32_t* ColorBuffer() const { return colorBuf_.data(); }
    uint32_t* ColorBufferMut() { return colorBuf_.data(); }
    float* DepthBufferMut() { return depthBuf_.data(); }

    uint32_t width_ = 0;
    uint32_t height_ = 0;
    std::vector<uint32_t> colorBuf_; // 0xAABBGGRR
    std::vector<float> depthBuf_;
    std::unique_ptr<IRenderBackend> backend_;
    HWND hwnd_ = nullptr;
    LPDIRECTDRAWCLIPPER clipper_ = nullptr;
    LPDIRECTDRAWSURFACE surface_ = nullptr;
    std::vector<ViewportImpl*> viewports_; // non-owning
    struct UpdateCB { D3DRMUPDATECALLBACK cb; LPVOID arg; };
    std::vector<UpdateCB> updateCBs_;
    DWORD bufferCount_ = 1;
    BOOL dither_ = FALSE;
    DWORD shades_ = 32;
    D3DRMRENDERQUALITY quality_ = D3DRMRENDER_GOURAUD;
    D3DRMTEXTUREQUALITY texQuality_ = D3DRMTEXTURE_NEAREST;
    DWORD renderMode_ = 0;
    DWORD trianglesDrawn_ = 0;
    std::mutex fbMutex_; // guards the finished picture; where both are needed, the scene's lock comes first
};

class ViewportImpl final : public ObjectBase, public IDirect3DRMViewport {
public:
    explicit ViewportImpl(Direct3DRMImpl* owner);
    ~ViewportImpl() override;

    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override;
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMViewport*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP Init(LPDIRECT3DRMDEVICE dev, LPDIRECT3DRMFRAME camera, DWORD xpos, DWORD ypos, DWORD width, DWORD height) override;
    STDMETHODIMP Clear() override { return ClearInternal(D3DRMCLEAR_ALL); }
    STDMETHODIMP Render(LPDIRECT3DRMFRAME scene) override;
    STDMETHODIMP SetFront(D3DVALUE v) override { front_ = v > 1e-5f ? v : 1e-5f; return D3DRM_OK; }
    STDMETHODIMP SetBack(D3DVALUE v) override { back_ = v > front_ ? v : front_ + 1.0f; return D3DRM_OK; }
    STDMETHODIMP SetField(D3DVALUE v) override {
        left_ = -v; right_ = v; bottom_ = -v; top_ = v;
        return D3DRM_OK;
    }
    STDMETHODIMP SetUniformScaling(BOOL u) override { uniformScaling_ = u; return D3DRM_OK; }
    STDMETHODIMP SetCamera(LPDIRECT3DRMFRAME cam) override;
    STDMETHODIMP SetProjection(D3DRMPROJECTIONTYPE p) override { projection_ = p; return D3DRM_OK; }
    STDMETHODIMP Transform(D3DRMVECTOR4D* d, D3DVECTOR* s) override;
    STDMETHODIMP InverseTransform(D3DVECTOR* d, D3DRMVECTOR4D* s) override;
    STDMETHODIMP Configure(LONG x, LONG y, DWORD width, DWORD height) override;
    STDMETHODIMP ForceUpdate(DWORD, DWORD, DWORD, DWORD) override { return D3DRM_OK; }
    STDMETHODIMP SetPlane(D3DVALUE l, D3DVALUE r, D3DVALUE b, D3DVALUE t) override {
        left_ = l; right_ = r; bottom_ = b; top_ = t; return D3DRM_OK;
    }
    STDMETHODIMP GetCamera(LPDIRECT3DRMFRAME* out) override;
    STDMETHODIMP GetDevice(LPDIRECT3DRMDEVICE* out) override;
    STDMETHODIMP GetPlane(D3DVALUE* l, D3DVALUE* r, D3DVALUE* b, D3DVALUE* t) override {
        if (l) { *l = left_; }
        if (r) { *r = right_; }
        if (b) { *b = bottom_; }
        if (t) { *t = top_; }
        return D3DRM_OK;
    }
    STDMETHODIMP Pick(LONG x, LONG y, LPDIRECT3DRMPICKEDARRAY* out) override;
    STDMETHODIMP_(BOOL) GetUniformScaling() override { return uniformScaling_; }
    STDMETHODIMP_(LONG) GetX() override { return x_; }
    STDMETHODIMP_(LONG) GetY() override { return y_; }
    STDMETHODIMP_(DWORD) GetWidth() override { return width_; }
    STDMETHODIMP_(DWORD) GetHeight() override { return height_; }
    STDMETHODIMP_(D3DVALUE) GetField() override { return (right_ - left_) * 0.5f; }
    STDMETHODIMP_(D3DVALUE) GetBack() override { return back_; }
    STDMETHODIMP_(D3DVALUE) GetFront() override { return front_; }
    STDMETHODIMP_(D3DRMPROJECTIONTYPE) GetProjection() override { return projection_; }
    STDMETHODIMP GetDirect3DViewport(LPDIRECT3DVIEWPORT* out) override { if (out) *out = nullptr; return E_NOINTERFACE; }

    struct VP2Shim final : public IDirect3DRMViewport2 {
        ViewportImpl* self;
        explicit VP2Shim(ViewportImpl* s) : self(s) {}
        D3DRM_IMPL_OBJECT_METHODS(self)
        STDMETHODIMP Init(LPDIRECT3DRMDEVICE3 dev, LPDIRECT3DRMFRAME3 cam, DWORD x, DWORD y, DWORD w, DWORD h) override;
        STDMETHODIMP Clear(DWORD flags) override { return self->ClearInternal(flags); }
        STDMETHODIMP Render(LPDIRECT3DRMFRAME3 scene) override;
        STDMETHODIMP SetFront(D3DVALUE v) override { return self->SetFront(v); }
        STDMETHODIMP SetBack(D3DVALUE v) override { return self->SetBack(v); }
        STDMETHODIMP SetField(D3DVALUE v) override { return self->SetField(v); }
        STDMETHODIMP SetUniformScaling(BOOL u) override { return self->SetUniformScaling(u); }
        STDMETHODIMP SetCamera(LPDIRECT3DRMFRAME3 cam) override;
        STDMETHODIMP SetProjection(D3DRMPROJECTIONTYPE p) override { return self->SetProjection(p); }
        STDMETHODIMP Transform(D3DRMVECTOR4D* d, D3DVECTOR* s) override { return self->Transform(d, s); }
        STDMETHODIMP InverseTransform(D3DVECTOR* d, D3DRMVECTOR4D* s) override { return self->InverseTransform(d, s); }
        STDMETHODIMP Configure(LONG x, LONG y, DWORD w, DWORD h) override { return self->Configure(x, y, w, h); }
        STDMETHODIMP ForceUpdate(DWORD a, DWORD b, DWORD c, DWORD d) override { return self->ForceUpdate(a, b, c, d); }
        STDMETHODIMP SetPlane(D3DVALUE l, D3DVALUE r, D3DVALUE b, D3DVALUE t) override { return self->SetPlane(l, r, b, t); }
        STDMETHODIMP GetCamera(LPDIRECT3DRMFRAME3* out) override;
        STDMETHODIMP GetDevice(LPDIRECT3DRMDEVICE3* out) override;
        STDMETHODIMP GetPlane(D3DVALUE* l, D3DVALUE* r, D3DVALUE* b, D3DVALUE* t) override { return self->GetPlane(l, r, b, t); }
        STDMETHODIMP Pick(LONG x, LONG y, LPDIRECT3DRMPICKEDARRAY* out) override { return self->Pick(x, y, out); }
        STDMETHODIMP_(BOOL) GetUniformScaling() override { return self->GetUniformScaling(); }
        STDMETHODIMP_(LONG) GetX() override { return self->GetX(); }
        STDMETHODIMP_(LONG) GetY() override { return self->GetY(); }
        STDMETHODIMP_(DWORD) GetWidth() override { return self->GetWidth(); }
        STDMETHODIMP_(DWORD) GetHeight() override { return self->GetHeight(); }
        STDMETHODIMP_(D3DVALUE) GetField() override { return self->GetField(); }
        STDMETHODIMP_(D3DVALUE) GetBack() override { return self->GetBack(); }
        STDMETHODIMP_(D3DVALUE) GetFront() override { return self->GetFront(); }
        STDMETHODIMP_(D3DRMPROJECTIONTYPE) GetProjection() override { return self->GetProjection(); }
        STDMETHODIMP GetDirect3DViewport(LPDIRECT3DVIEWPORT* o) override { return self->GetDirect3DViewport(o); }
        STDMETHODIMP TransformVectors(DWORD n, LPD3DRMVECTOR4D dst, LPD3DVECTOR src) override {
            for (DWORD i = 0; i < n; ++i) self->Transform(&dst[i], &src[i]);
            return D3DRM_OK;
        }
        STDMETHODIMP InverseTransformVectors(DWORD n, LPD3DVECTOR dst, LPD3DRMVECTOR4D src) override {
            for (DWORD i = 0; i < n; ++i) self->InverseTransform(&dst[i], &src[i]);
            return D3DRM_OK;
        }
    } vp2_{ this };

    IDirect3DRMViewport* AsVP1() { return static_cast<IDirect3DRMViewport*>(this); }
    IDirect3DRMViewport2* AsVP2() { return &vp2_; }

    HRESULT ClearInternal(DWORD flags);
    Mat4 BuildViewMatrix() const;
    Mat4 BuildProjMatrix() const;
    void ComputeEffectivePlane(float& outL, float& outR, float& outB, float& outT) const;
    bool AppendDecal(std::vector<RenderBatch>& out, TextureImpl* tex, const D3DVECTOR& pos, bool zbuffer) const;

    DeviceImpl* device_ = nullptr; // non-owning (device knows about vp, vp clears ptr on device dtor)
    FrameImpl* camera_ = nullptr;  // owning AddRef
    FrameImpl* lastScene_ = nullptr; // non-owning hint for Clear/Pick
    LONG x_ = 0, y_ = 0;
    DWORD width_ = 0, height_ = 0;
    D3DVALUE front_ = 1.0f;
    D3DVALUE back_ = 100.0f;
    D3DVALUE left_ = -0.5f, right_ = 0.5f, bottom_ = -0.5f, top_ = 0.5f;
    BOOL uniformScaling_ = TRUE;
    D3DRMPROJECTIONTYPE projection_ = D3DRMPROJECT_PERSPECTIVE;
};

// =============================================================================
// Root Direct3DRM factory/manager (IDirect3DRM + IDirect3DRM2 + IDirect3DRM3)
// =============================================================================
class Direct3DRMImpl final : public IDirect3DRM {
public:
    Direct3DRMImpl();
    ~Direct3DRMImpl();

    HRESULT BaseQueryInterface(REFIID riid, void** ppv);
    ULONG BaseAddRef() { return ++ref_; }
    ULONG BaseRelease() { ULONG c = --ref_; if (!c) delete this; return c; }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override { return BaseQueryInterface(riid, ppv); }
    STDMETHODIMP_(ULONG) AddRef() override { return BaseAddRef(); }
    STDMETHODIMP_(ULONG) Release() override { return BaseRelease(); }

    STDMETHODIMP CreateObject(REFCLSID rclsid, LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppv) override;
    STDMETHODIMP CreateFrame(LPDIRECT3DRMFRAME parent, LPDIRECT3DRMFRAME* out) override;
    STDMETHODIMP CreateMesh(LPDIRECT3DRMMESH* out) override;
    STDMETHODIMP CreateMeshBuilder(LPDIRECT3DRMMESHBUILDER* out) override;
    STDMETHODIMP CreateFace(LPDIRECT3DRMFACE* out) override;
    STDMETHODIMP CreateAnimation(LPDIRECT3DRMANIMATION* out) override;
    STDMETHODIMP CreateAnimationSet(LPDIRECT3DRMANIMATIONSET* out) override;
    STDMETHODIMP CreateTexture(LPD3DRMIMAGE img, LPDIRECT3DRMTEXTURE* out) override;
    STDMETHODIMP CreateLight(D3DRMLIGHTTYPE type, D3DCOLOR color, LPDIRECT3DRMLIGHT* out) override;
    STDMETHODIMP CreateLightRGB(D3DRMLIGHTTYPE type, D3DVALUE r, D3DVALUE g, D3DVALUE b, LPDIRECT3DRMLIGHT* out) override;
    STDMETHODIMP CreateMaterial(D3DVALUE power, LPDIRECT3DRMMATERIAL* out) override;
    STDMETHODIMP CreateDevice(DWORD w, DWORD h, LPDIRECT3DRMDEVICE* out) override;
    STDMETHODIMP CreateDeviceFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, LPDIRECT3DRMDEVICE* out) override;
    STDMETHODIMP CreateDeviceFromD3D(LPDIRECT3D d3d, LPDIRECT3DDEVICE dev, LPDIRECT3DRMDEVICE* out) override;
    STDMETHODIMP CreateDeviceFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h, LPDIRECT3DRMDEVICE* out) override;
    STDMETHODIMP CreateTextureFromSurface(LPDIRECTDRAWSURFACE s, LPDIRECT3DRMTEXTURE* out) override;
    STDMETHODIMP CreateShadow(LPDIRECT3DRMVISUAL v, LPDIRECT3DRMLIGHT l, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMVISUAL* out) override;
    STDMETHODIMP CreateViewport(LPDIRECT3DRMDEVICE dev, LPDIRECT3DRMFRAME cam, DWORD x, DWORD y, DWORD w, DWORD h, LPDIRECT3DRMVIEWPORT* out) override;
    STDMETHODIMP CreateWrap(D3DRMWRAPTYPE type, LPDIRECT3DRMFRAME ref, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP* out) override;
    STDMETHODIMP CreateUserVisual(D3DRMUSERVISUALCALLBACK fn, LPVOID arg, LPDIRECT3DRMUSERVISUAL* out) override;
    STDMETHODIMP LoadTexture(const char* filename, LPDIRECT3DRMTEXTURE* out) override;
    STDMETHODIMP LoadTextureFromResource(HRSRC rs, LPDIRECT3DRMTEXTURE* out) override;
    STDMETHODIMP SetSearchPath(LPCSTR path) override;
    STDMETHODIMP AddSearchPath(LPCSTR path) override;
    STDMETHODIMP GetSearchPath(DWORD* size_return, LPSTR path_return) override;
    STDMETHODIMP SetDefaultTextureColors(DWORD c) override { defaultTexColors_ = c; return D3DRM_OK; }
    STDMETHODIMP SetDefaultTextureShades(DWORD s) override { defaultTexShades_ = s; return D3DRM_OK; }
    STDMETHODIMP GetDevices(LPDIRECT3DRMDEVICEARRAY* out) override;
    STDMETHODIMP GetNamedObject(const char* name, LPDIRECT3DRMOBJECT* out) override;
    STDMETHODIMP EnumerateObjects(D3DRMOBJECTCALLBACK cb, LPVOID arg) override;
    STDMETHODIMP Load(LPVOID src, LPVOID objId, LPIID* iids, DWORD iidCount, D3DRMLOADOPTIONS flags, D3DRMLOADCALLBACK loadCb, LPVOID loadArg, D3DRMLOADTEXTURECALLBACK texCb, LPVOID texArg, LPDIRECT3DRMFRAME parent) override;
    STDMETHODIMP Tick(D3DVALUE delta) override;

    // Registry of all live objects created by this IDirect3DRM instance
    void RegisterObject(ObjectBase* obj);
    void UnregisterObject(ObjectBase* obj);
    void RegisterDevice(DeviceImpl* dev);
    void UnregisterDevice(DeviceImpl* dev);
    FrameImpl* FindFrameByName(const char* name);

    struct RM2Shim final : public IDirect3DRM2 {
        Direct3DRMImpl* self;
        explicit RM2Shim(Direct3DRMImpl* s) : self(s) {}
        STDMETHODIMP QueryInterface(REFIID r, void** p) override { return self->BaseQueryInterface(r, p); }
        STDMETHODIMP_(ULONG) AddRef() override { return self->BaseAddRef(); }
        STDMETHODIMP_(ULONG) Release() override { return self->BaseRelease(); }
        STDMETHODIMP CreateObject(REFCLSID c, LPUNKNOWN o, REFIID r, LPVOID* p) override { return self->CreateObject(c, o, r, p); }
        STDMETHODIMP CreateFrame(LPDIRECT3DRMFRAME p, LPDIRECT3DRMFRAME2* out) override;
        STDMETHODIMP CreateMesh(LPDIRECT3DRMMESH* o) override { return self->CreateMesh(o); }
        STDMETHODIMP CreateMeshBuilder(LPDIRECT3DRMMESHBUILDER2* out) override;
        STDMETHODIMP CreateFace(LPDIRECT3DRMFACE* o) override { return self->CreateFace(o); }
        STDMETHODIMP CreateAnimation(LPDIRECT3DRMANIMATION* o) override { return self->CreateAnimation(o); }
        STDMETHODIMP CreateAnimationSet(LPDIRECT3DRMANIMATIONSET* o) override { return self->CreateAnimationSet(o); }
        STDMETHODIMP CreateTexture(LPD3DRMIMAGE i, LPDIRECT3DRMTEXTURE2* out) override;
        STDMETHODIMP CreateLight(D3DRMLIGHTTYPE t, D3DCOLOR c, LPDIRECT3DRMLIGHT* o) override { return self->CreateLight(t, c, o); }
        STDMETHODIMP CreateLightRGB(D3DRMLIGHTTYPE t, D3DVALUE r, D3DVALUE g, D3DVALUE b, LPDIRECT3DRMLIGHT* o) override { return self->CreateLightRGB(t, r, g, b, o); }
        STDMETHODIMP CreateMaterial(D3DVALUE p, LPDIRECT3DRMMATERIAL* o) override { return self->CreateMaterial(p, o); }
        STDMETHODIMP CreateDevice(DWORD w, DWORD h, LPDIRECT3DRMDEVICE2* out) override;
        STDMETHODIMP CreateDeviceFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, LPDIRECT3DRMDEVICE2* out) override;
        STDMETHODIMP CreateDeviceFromD3D(LPDIRECT3D2 d, LPDIRECT3DDEVICE2 dev, LPDIRECT3DRMDEVICE2* out) override;
        STDMETHODIMP CreateDeviceFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h, LPDIRECT3DRMDEVICE2* out) override;
        STDMETHODIMP CreateTextureFromSurface(LPDIRECTDRAWSURFACE s, LPDIRECT3DRMTEXTURE2* out) override;
        STDMETHODIMP CreateShadow(LPDIRECT3DRMVISUAL v, LPDIRECT3DRMLIGHT l, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMVISUAL* o) override {
            return self->CreateShadow(v, l, px, py, pz, nx, ny, nz, o);
        }
        STDMETHODIMP CreateViewport(LPDIRECT3DRMDEVICE d, LPDIRECT3DRMFRAME c, DWORD x, DWORD y, DWORD w, DWORD h, LPDIRECT3DRMVIEWPORT* o) override {
            return self->CreateViewport(d, c, x, y, w, h, o);
        }
        STDMETHODIMP CreateWrap(D3DRMWRAPTYPE t, LPDIRECT3DRMFRAME r, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP* o) override {
            return self->CreateWrap(t, r, ox, oy, oz, dx, dy, dz, ux, uy, uz, ou, ov, su, sv, o);
        }
        STDMETHODIMP CreateUserVisual(D3DRMUSERVISUALCALLBACK fn, LPVOID arg, LPDIRECT3DRMUSERVISUAL* o) override { return self->CreateUserVisual(fn, arg, o); }
        STDMETHODIMP LoadTexture(const char* f, LPDIRECT3DRMTEXTURE2* out) override;
        STDMETHODIMP LoadTextureFromResource(HMODULE m, LPCTSTR n, LPCTSTR t, LPDIRECT3DRMTEXTURE2* out) override;
        STDMETHODIMP SetSearchPath(LPCSTR p) override { return self->SetSearchPath(p); }
        STDMETHODIMP AddSearchPath(LPCSTR p) override { return self->AddSearchPath(p); }
        STDMETHODIMP GetSearchPath(DWORD* sz, LPSTR p) override { return self->GetSearchPath(sz, p); }
        STDMETHODIMP SetDefaultTextureColors(DWORD c) override { return self->SetDefaultTextureColors(c); }
        STDMETHODIMP SetDefaultTextureShades(DWORD s) override { return self->SetDefaultTextureShades(s); }
        STDMETHODIMP GetDevices(LPDIRECT3DRMDEVICEARRAY* o) override { return self->GetDevices(o); }
        STDMETHODIMP GetNamedObject(const char* n, LPDIRECT3DRMOBJECT* o) override { return self->GetNamedObject(n, o); }
        STDMETHODIMP EnumerateObjects(D3DRMOBJECTCALLBACK cb, LPVOID a) override { return self->EnumerateObjects(cb, a); }
        STDMETHODIMP Load(LPVOID s, LPVOID id, LPIID* iids, DWORD n, D3DRMLOADOPTIONS fl, D3DRMLOADCALLBACK lc, LPVOID la, D3DRMLOADTEXTURECALLBACK tc, LPVOID ta, LPDIRECT3DRMFRAME p) override {
            return self->Load(s, id, iids, n, fl, lc, la, tc, ta, p);
        }
        STDMETHODIMP Tick(D3DVALUE d) override { return self->Tick(d); }
        STDMETHODIMP CreateProgressiveMesh(LPDIRECT3DRMPROGRESSIVEMESH* out) override;
    } rm2_{ this };

    struct RM3Shim final : public IDirect3DRM3 {
        Direct3DRMImpl* self;
        explicit RM3Shim(Direct3DRMImpl* s) : self(s) {}
        STDMETHODIMP QueryInterface(REFIID r, void** p) override { return self->BaseQueryInterface(r, p); }
        STDMETHODIMP_(ULONG) AddRef() override { return self->BaseAddRef(); }
        STDMETHODIMP_(ULONG) Release() override { return self->BaseRelease(); }
        STDMETHODIMP CreateObject(REFCLSID c, LPUNKNOWN o, REFIID r, LPVOID* p) override { return self->CreateObject(c, o, r, p); }
        STDMETHODIMP CreateFrame(LPDIRECT3DRMFRAME3 p, LPDIRECT3DRMFRAME3* out) override;
        STDMETHODIMP CreateMesh(LPDIRECT3DRMMESH* o) override { return self->CreateMesh(o); }
        STDMETHODIMP CreateMeshBuilder(LPDIRECT3DRMMESHBUILDER3* out) override;
        STDMETHODIMP CreateFace(LPDIRECT3DRMFACE2* out) override;
        STDMETHODIMP CreateAnimation(LPDIRECT3DRMANIMATION2* out) override;
        STDMETHODIMP CreateAnimationSet(LPDIRECT3DRMANIMATIONSET2* out) override;
        STDMETHODIMP CreateTexture(LPD3DRMIMAGE i, LPDIRECT3DRMTEXTURE3* out) override;
        STDMETHODIMP CreateLight(D3DRMLIGHTTYPE t, D3DCOLOR c, LPDIRECT3DRMLIGHT* o) override { return self->CreateLight(t, c, o); }
        STDMETHODIMP CreateLightRGB(D3DRMLIGHTTYPE t, D3DVALUE r, D3DVALUE g, D3DVALUE b, LPDIRECT3DRMLIGHT* o) override { return self->CreateLightRGB(t, r, g, b, o); }
        STDMETHODIMP CreateMaterial(D3DVALUE p, LPDIRECT3DRMMATERIAL2* out) override;
        STDMETHODIMP CreateDevice(DWORD w, DWORD h, LPDIRECT3DRMDEVICE3* out) override;
        STDMETHODIMP CreateDeviceFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, DWORD flags, LPDIRECT3DRMDEVICE3* out) override;
        STDMETHODIMP CreateDeviceFromD3D(LPDIRECT3D2 d, LPDIRECT3DDEVICE2 dev, LPDIRECT3DRMDEVICE3* out) override;
        STDMETHODIMP CreateDeviceFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h, LPDIRECT3DRMDEVICE3* out) override;
        STDMETHODIMP CreateTextureFromSurface(LPDIRECTDRAWSURFACE s, LPDIRECT3DRMTEXTURE3* out) override;
        STDMETHODIMP CreateShadow(LPUNKNOWN v, LPDIRECT3DRMLIGHT l, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMSHADOW2* out) override;
        STDMETHODIMP CreateViewport(LPDIRECT3DRMDEVICE3 d, LPDIRECT3DRMFRAME3 c, DWORD x, DWORD y, DWORD w, DWORD h, LPDIRECT3DRMVIEWPORT2* out) override;
        STDMETHODIMP CreateWrap(D3DRMWRAPTYPE t, LPDIRECT3DRMFRAME3 r, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP* o) override;
        STDMETHODIMP CreateUserVisual(D3DRMUSERVISUALCALLBACK fn, LPVOID arg, LPDIRECT3DRMUSERVISUAL* o) override { return self->CreateUserVisual(fn, arg, o); }
        STDMETHODIMP LoadTexture(const char* f, LPDIRECT3DRMTEXTURE3* out) override;
        STDMETHODIMP LoadTextureFromResource(HMODULE m, LPCTSTR n, LPCTSTR t, LPDIRECT3DRMTEXTURE3* out) override;
        STDMETHODIMP SetSearchPath(LPCSTR p) override { return self->SetSearchPath(p); }
        STDMETHODIMP AddSearchPath(LPCSTR p) override { return self->AddSearchPath(p); }
        STDMETHODIMP GetSearchPath(DWORD* sz, LPSTR p) override { return self->GetSearchPath(sz, p); }
        STDMETHODIMP SetDefaultTextureColors(DWORD c) override { return self->SetDefaultTextureColors(c); }
        STDMETHODIMP SetDefaultTextureShades(DWORD s) override { return self->SetDefaultTextureShades(s); }
        STDMETHODIMP GetDevices(LPDIRECT3DRMDEVICEARRAY* o) override { return self->GetDevices(o); }
        STDMETHODIMP GetNamedObject(const char* n, LPDIRECT3DRMOBJECT* o) override { return self->GetNamedObject(n, o); }
        STDMETHODIMP EnumerateObjects(D3DRMOBJECTCALLBACK cb, LPVOID a) override { return self->EnumerateObjects(cb, a); }
        STDMETHODIMP Load(LPVOID s, LPVOID id, LPIID* iids, DWORD n, D3DRMLOADOPTIONS fl, D3DRMLOADCALLBACK lc, LPVOID la, D3DRMLOADTEXTURE3CALLBACK tc, LPVOID ta, LPDIRECT3DRMFRAME3 p) override;
        STDMETHODIMP Tick(D3DVALUE d) override { return self->Tick(d); }
        STDMETHODIMP CreateProgressiveMesh(LPDIRECT3DRMPROGRESSIVEMESH* out) override;
        STDMETHODIMP RegisterClient(REFGUID, LPDWORD id) override { if (id) *id = ++self->nextClientId_; return D3DRM_OK; }
        STDMETHODIMP UnregisterClient(REFGUID) override { return D3DRM_OK; }
        STDMETHODIMP CreateClippedVisual(LPDIRECT3DRMVISUAL v, LPDIRECT3DRMCLIPPEDVISUAL* out) override;
        STDMETHODIMP SetOptions(DWORD opts) override { self->options_ = opts; return D3DRM_OK; }
        STDMETHODIMP GetOptions(LPDWORD opts) override { if (opts) *opts = self->options_; return D3DRM_OK; }
    } rm3_{ this };

    std::atomic<ULONG> ref_{ 1 };
    std::vector<ObjectBase*> objects_;
    std::vector<DeviceImpl*> devices_;
    std::string searchPath_;
    DWORD defaultTexColors_ = 8;
    DWORD defaultTexShades_ = 16;
    DWORD options_ = D3DRMOPTIONS_LEFTHANDED;
    DWORD nextClientId_ = 1;
};

// Internal factory for interpolators
HRESULT CreateFrameInterpolator(Direct3DRMImpl* owner, REFIID riid, void** ppv);
HRESULT CreateLightInterpolator(Direct3DRMImpl* owner, REFIID riid, void** ppv);

// Internal framebuffer readback helper for tests (not exported in d3drm.def)
bool GetDeviceFramebufferForTest(LPDIRECT3DRMDEVICE dev, const uint32_t** outRgba, uint32_t* outW, uint32_t* outH);

} // namespace d3drm
