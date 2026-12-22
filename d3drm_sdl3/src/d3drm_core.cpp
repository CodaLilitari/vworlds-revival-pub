#include "d3drm_internal.h"
#include "xloader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

namespace d3drm {

// Defined in d3drm_device.cpp
HRESULT RayPickHierarchy(FrameImpl* root, const D3DVECTOR& worldOrig, const D3DVECTOR& worldDir, DWORD flags, bool frontOnly, std::vector<PickEntry>& out);

namespace {

inline bool StrIEq(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a; ++b;
    }
    return *a == *b;
}

D3DRMQUATERNION MatrixToQuat(const Mat4& m) {
    // Extract normalized upper-left 3x3 rotation part
    D3DVECTOR r0{ m.m[0][0], m.m[0][1], m.m[0][2] };
    D3DVECTOR r1{ m.m[1][0], m.m[1][1], m.m[1][2] };
    D3DVECTOR r2{ m.m[2][0], m.m[2][1], m.m[2][2] };
    if (!D3DRMVectorNormalize(&r0)) r0 = { 1, 0, 0 };
    if (!D3DRMVectorNormalize(&r1)) r1 = { 0, 1, 0 };
    if (!D3DRMVectorNormalize(&r2)) r2 = { 0, 0, 1 };

    // Matches our row-vector D3DRMMatrixFromQuaternion convention
    float m00 = r0.x, m01 = r0.y, m02 = r0.z;
    float m10 = r1.x, m11 = r1.y, m12 = r1.z;
    float m20 = r2.x, m21 = r2.y, m22 = r2.z;
    float trace = m00 + m11 + m22;
    D3DRMQUATERNION q{ 1.0f, { 0.0f, 0.0f, 0.0f } };
    if (trace > 0.0f) {
        float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.s = 0.25f * s;
        q.v.x = (m12 - m21) / s;
        q.v.y = (m20 - m02) / s;
        q.v.z = (m01 - m10) / s;
    } else if (m00 > m11 && m00 > m22) {
        float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.s = (m12 - m21) / s;
        q.v.x = 0.25f * s;
        q.v.y = (m01 + m10) / s;
        q.v.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.s = (m20 - m02) / s;
        q.v.x = (m01 + m10) / s;
        q.v.y = 0.25f * s;
        q.v.z = (m12 + m21) / s;
    } else {
        float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.s = (m01 - m10) / s;
        q.v.x = (m02 + m20) / s;
        q.v.y = (m12 + m21) / s;
        q.v.z = 0.25f * s;
    }
    return q;
}

void MakeOrientationBasis(D3DVECTOR dir, D3DVECTOR up, D3DVECTOR& outRight, D3DVECTOR& outUp, D3DVECTOR& outDir) {
    // No direction at all counts as (1, 0, 0), which D3DRMVectorNormalize makes of it. Microsoft's d3drm.dll does so, and
    // V-Worlds' sample worlds have such things: their skies and grounds would be turned by 90 degrees otherwise.
    D3DRMVectorNormalize(&dir);
    if (!D3DRMVectorNormalize(&up)) up = { 0.0f, 1.0f, 0.0f };
    // Left-handed: right = up x dir, trueUp = dir x right
    D3DRMVectorCrossProduct(&outRight, &up, &dir);
    if (!D3DRMVectorNormalize(&outRight)) {
        // Fallback when dir || up
        D3DVECTOR alt = (std::fabs(dir.y) < 0.9f) ? D3DVECTOR{ 0.0f, 1.0f, 0.0f } : D3DVECTOR{ 1.0f, 0.0f, 0.0f };
        D3DRMVectorCrossProduct(&outRight, &alt, &dir);
        D3DRMVectorNormalize(&outRight);
    }
    D3DRMVectorCrossProduct(&outUp, &dir, &outRight);
    D3DRMVectorNormalize(&outUp);
    outDir = dir;
}

void ExpandBoxWithPoint(D3DRMBOX& box, bool& any, const D3DVECTOR& p) {
    if (!any) {
        box.min = p;
        box.max = p;
        any = true;
    } else {
        box.min.x = std::min(box.min.x, p.x);
        box.min.y = std::min(box.min.y, p.y);
        box.min.z = std::min(box.min.z, p.z);
        box.max.x = std::max(box.max.x, p.x);
        box.max.y = std::max(box.max.y, p.y);
        box.max.z = std::max(box.max.z, p.z);
    }
}

void ExpandBoxWithTransformedBox(D3DRMBOX& dst, bool& any, const D3DRMBOX& src, const Mat4& xform) {
    for (int i = 0; i < 8; ++i) {
        D3DVECTOR c{
            (i & 1) ? src.max.x : src.min.x,
            (i & 2) ? src.max.y : src.min.y,
            (i & 4) ? src.max.z : src.min.z
        };
        ExpandBoxWithPoint(dst, any, xform.TransformPoint(c));
    }
}

} // namespace

// =============================================================================
// LightImpl
// =============================================================================
LightImpl::LightImpl(Direct3DRMImpl* owner, D3DRMLIGHTTYPE type, D3DCOLOR color)
    : ObjectBase(owner, ObjKind::Light, "Light"), type_(type), color_(color) {}

LightImpl::~LightImpl() = default;

HRESULT LightImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMLight) {
        *ppv = static_cast<IDirect3DRMLight*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) {
        *ppv = AsObject2();
        BaseAddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

HRESULT LightImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new LightImpl(owner_, type_, color_);
    CopyObjectStateTo(c);
    c->range_ = range_;
    c->umbra_ = umbra_;
    c->penumbra_ = penumbra_;
    c->constAtten_ = constAtten_;
    c->linAtten_ = linAtten_;
    c->quadAtten_ = quadAtten_;
    c->enableFrame_ = enableFrame_;
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP LightImpl::SetEnableFrame(LPDIRECT3DRMFRAME f) {
    SceneLock lock;
    enableFrame_ = UnwrapAs<FrameImpl>(f, ObjKind::Frame);
    return D3DRM_OK;
}

STDMETHODIMP LightImpl::GetEnableFrame(LPDIRECT3DRMFRAME* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (enableFrame_) {
        *out = enableFrame_->AsFrame1();
        enableFrame_->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

// =============================================================================
// FrameImpl
// =============================================================================
FrameImpl::FrameImpl(Direct3DRMImpl* owner, FrameImpl* parent)
    : ObjectBase(owner, ObjKind::Frame, "Frame") {
    if (parent) {
        parent->AddChild(AsFrame1());
    }
}

FrameImpl::~FrameImpl() {
    for (auto* ch : children_) {
        ch->parent_ = nullptr;
        ch->BaseRelease();
    }
    children_.clear();
    for (auto* v : visuals_) {
        if (v) v->Release();
    }
    visuals_.clear();
    for (auto* l : lights_) {
        if (l) l->BaseRelease();
    }
    lights_.clear();
    if (texture_) texture_->BaseRelease();
    if (material_) material_->BaseRelease();
    if (sceneBgImg_) sceneBgImg_->BaseRelease();
}

HRESULT FrameImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMVisual || riid == D3DRM_IID_IDirect3DRMFrame ||
        riid == D3DRM_IID_IDirect3DRMFrame2) {
        *ppv = static_cast<IDirect3DRMFrame2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMFrame3) {
        *ppv = AsFrame3();
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) {
        *ppv = AsObject2();
        BaseAddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

HRESULT FrameImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new FrameImpl(owner_, nullptr);
    CopyObjectStateTo(c);
    c->local_ = local_;
    c->vel_ = vel_;
    c->velWithRot_ = velWithRot_;
    c->rotAxis_ = rotAxis_;
    c->rotTheta_ = rotTheta_;
    c->sceneBg_ = sceneBg_;
    if (sceneBgImg_) { c->sceneBgImg_ = sceneBgImg_; sceneBgImg_->BaseAddRef(); }
    c->fogColor_ = fogColor_;
    c->fogEnable_ = fogEnable_;
    c->fogMode_ = fogMode_;
    c->fogStart_ = fogStart_;
    c->fogEnd_ = fogEnd_;
    c->fogDensity_ = fogDensity_;
    c->fogMethod_ = fogMethod_;
    c->color_ = color_;
    c->materialMode_ = materialMode_;
    c->zbufMode_ = zbufMode_;
    c->sortMode_ = sortMode_;
    if (texture_) { c->texture_ = texture_; texture_->BaseAddRef(); }
    if (material_) { c->material_ = material_; material_->BaseAddRef(); }
    c->wrapU_ = wrapU_;
    c->wrapV_ = wrapV_;
    c->box_ = box_;
    c->hasBox_ = hasBox_;
    c->boxEnable_ = boxEnable_;
    c->axisDir_ = axisDir_;
    c->axisUp_ = axisUp_;
    c->inheritAxes_ = inheritAxes_;
    c->traversalFlags_ = traversalFlags_;
    c->matOverride_ = matOverride_;
    c->hasMatOverride_ = hasMatOverride_;

    // Real Direct3DRM IDirect3DRMFrame::Clone does NOT copy visuals, lights, or
    // child frames (V-Worlds' D3DFrameCopy explicitly iterates GetVisuals/GetLights/
    // GetChildren, clones each one, and adds them to the cloned frame). Sharing the
    // source frame's MeshBuilder here caused doubled visuals/lights AND let copied
    // frames overwrite cached Face AppData with -1, crashing SysFreeString on exit.

    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

Mat4 FrameImpl::GetWorldMatrix() const {
    Mat4 r = local_;
    const FrameImpl* p = parent_;
    int guard = 0;
    while (p && guard++ < 256) {
        r = Mat4::Mul(r, p->local_);
        p = p->parent_;
    }
    return r;
}

Mat4 FrameImpl::GetMatrixRelativeTo(const FrameImpl* ref) const {
    if (!ref) return local_;
    if (ref == parent_) return local_;
    if (ref == this) return Mat4::Identity();
    Mat4 myWorld = GetWorldMatrix();
    Mat4 refWorld = ref->GetWorldMatrix();
    Mat4 refInv;
    refWorld.Invert(refInv);
    return Mat4::Mul(myWorld, refInv);
}

FrameImpl* FrameImpl::GetRootScene() {
    FrameImpl* cur = this;
    int guard = 0;
    while (cur->parent_ && guard++ < 256) cur = cur->parent_;
    return cur;
}

const FrameImpl* FrameImpl::GetRootScene() const {
    const FrameImpl* cur = this;
    int guard = 0;
    while (cur->parent_ && guard++ < 256) cur = cur->parent_;
    return cur;
}

void FrameImpl::CombineTransform(D3DRMCOMBINETYPE type, const Mat4& t) {
    if (type == D3DRMCOMBINE_REPLACE) {
        local_ = t;
    } else if (type == D3DRMCOMBINE_BEFORE) {
        // Applied before existing local transform: v * (t * local)
        local_ = Mat4::Mul(t, local_);
    } else {
        // D3DRMCOMBINE_AFTER: v * (local * t)
        local_ = Mat4::Mul(local_, t);
    }
    BumpAge();
}

STDMETHODIMP FrameImpl::AddChild(LPDIRECT3DRMFRAME child) {
    SceneLock lock;
    auto* cf = UnwrapAs<FrameImpl>(child, ObjKind::Frame);
    if (!cf || cf == this) return D3DRMERR_BADOBJECT;
    if (cf->parent_ == this) return D3DRM_OK;
    // Detach from old parent if any
    if (cf->parent_) {
        FrameImpl* oldP = cf->parent_;
        auto it = std::find(oldP->children_.begin(), oldP->children_.end(), cf);
        if (it != oldP->children_.end()) {
            oldP->children_.erase(it);
            cf->parent_ = nullptr;
            // Keep ref alive while re-attaching
            cf->BaseAddRef();
            cf->BaseRelease();
        }
    }
    cf->BaseAddRef();
    cf->parent_ = this;
    children_.push_back(cf);
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::DeleteChild(LPDIRECT3DRMFRAME child) {
    SceneLock lock;
    auto* cf = UnwrapAs<FrameImpl>(child, ObjKind::Frame);
    if (!cf) return D3DRMERR_BADOBJECT;
    auto it = std::find(children_.begin(), children_.end(), cf);
    if (it == children_.end()) return D3DRMERR_NOTFOUND;
    children_.erase(it);
    cf->parent_ = nullptr;
    cf->BaseRelease();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::AddLight(LPDIRECT3DRMLIGHT light) {
    SceneLock lock;
    auto* li = UnwrapAs<LightImpl>(light, ObjKind::Light);
    if (!li) return D3DRMERR_BADOBJECT;
    if (std::find(lights_.begin(), lights_.end(), li) == lights_.end()) {
        li->BaseAddRef();
        lights_.push_back(li);
    }
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::DeleteLight(LPDIRECT3DRMLIGHT light) {
    SceneLock lock;
    auto* li = UnwrapAs<LightImpl>(light, ObjKind::Light);
    if (!li) return D3DRMERR_BADOBJECT;
    auto it = std::find(lights_.begin(), lights_.end(), li);
    if (it == lights_.end()) return D3DRMERR_NOTFOUND;
    lights_.erase(it);
    li->BaseRelease();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::AddMoveCallback(D3DRMFRAMEMOVECALLBACK cb, VOID* arg) {
    SceneLock lock;
    return AddMoveCallback2(cb, arg, 0);
}

STDMETHODIMP FrameImpl::AddMoveCallback2(D3DRMFRAMEMOVECALLBACK cb, VOID* arg, DWORD flags) {
    SceneLock lock;
    if (!cb) return D3DRMERR_BADVALUE;
    moveCB1_.push_back({ cb, arg, flags });
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::DeleteMoveCallback(D3DRMFRAMEMOVECALLBACK cb, VOID* arg) {
    SceneLock lock;
    for (auto it = moveCB1_.begin(); it != moveCB1_.end(); ++it) {
        if (it->cb == cb && it->arg == arg) {
            moveCB1_.erase(it);
            return D3DRM_OK;
        }
    }
    return D3DRMERR_NOTFOUND;
}

STDMETHODIMP FrameImpl::AddTransform(D3DRMCOMBINETYPE type, D3DRMMATRIX4D mat) {
    SceneLock lock;
    CombineTransform(type, Mat4::FromD3DRM(mat));
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::AddTranslation(D3DRMCOMBINETYPE type, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    CombineTransform(type, Mat4::Translation(x, y, z));
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::AddScale(D3DRMCOMBINETYPE type, D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) {
    SceneLock lock;
    CombineTransform(type, Mat4::Scale(sx, sy, sz));
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::AddRotation(D3DRMCOMBINETYPE type, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) {
    SceneLock lock;
    CombineTransform(type, Mat4::Rotation(x, y, z, theta));
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::AddVisual(LPDIRECT3DRMVISUAL vis) {
    SceneLock lock;
    if (!vis) return D3DRMERR_BADOBJECT;
    if (std::find(visuals_.begin(), visuals_.end(), vis) == visuals_.end()) {
        vis->AddRef();
        visuals_.push_back(vis);
    }
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::DeleteVisual(LPDIRECT3DRMVISUAL vis) {
    SceneLock lock;
    if (!vis) return D3DRMERR_BADOBJECT;
    ObjectBase* targetObj = UnwrapObject(vis);
    for (auto it = visuals_.begin(); it != visuals_.end(); ++it) {
        if (*it == vis || (targetObj && UnwrapObject(*it) == targetObj)) {
            LPDIRECT3DRMVISUAL v = *it;
            visuals_.erase(it);
            v->Release();
            return D3DRM_OK;
        }
    }
    return D3DRMERR_NOTFOUND;
}

STDMETHODIMP FrameImpl::GetChildren(LPDIRECT3DRMFRAMEARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMFrameArray, LPDIRECT3DRMFRAME, D3DRM_IID_IDirect3DRMFrameArray>();
    for (auto* ch : children_) arr->PushAddRef(ch->AsFrame1());
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetLights(LPDIRECT3DRMLIGHTARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMLightArray, LPDIRECT3DRMLIGHT, D3DRM_IID_IDirect3DRMLightArray>();
    for (auto* l : lights_) arr->PushAddRef(l);
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetVisuals(LPDIRECT3DRMVISUALARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMVisualArray, LPDIRECT3DRMVISUAL, D3DRM_IID_IDirect3DRMVisualArray>();
    for (auto* v : visuals_) arr->PushAddRef(v);
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetParent(LPDIRECT3DRMFRAME* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (parent_) {
        *out = parent_->AsFrame1();
        parent_->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetScene(LPDIRECT3DRMFRAME* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    FrameImpl* root = GetRootScene();
    *out = root->AsFrame1();
    root->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetTexture(LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (texture_) {
        *out = texture_->AsTexture1();
        texture_->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetTexture(LPDIRECT3DRMTEXTURE t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    if (texture_) texture_->BaseRelease();
    texture_ = tex;
    if (texture_) texture_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetSceneBackgroundImage(LPDIRECT3DRMTEXTURE t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    if (sceneBgImg_) sceneBgImg_->BaseRelease();
    sceneBgImg_ = tex;
    if (sceneBgImg_) sceneBgImg_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetMaterial(LPDIRECT3DRMMATERIAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (material_) {
        *out = material_->AsMaterial1();
        material_->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetMaterial(LPDIRECT3DRMMATERIAL m) {
    SceneLock lock;
    auto* mat = UnwrapAs<MaterialImpl>(m, ObjKind::Material);
    if (material_) material_->BaseRelease();
    material_ = mat;
    if (material_) material_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetTransform(D3DRMMATRIX4D out) {
    SceneLock lock;
    local_.ToD3DRM(out);
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetPosition(LPDIRECT3DRMFRAME ref, LPD3DVECTOR out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    Mat4 m = GetMatrixRelativeTo(rf);
    *out = { m.m[3][0], m.m[3][1], m.m[3][2] };
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetPosition(LPDIRECT3DRMFRAME ref, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    D3DVECTOR pos{ x, y, z };
    if (rf && rf != parent_) {
        // Transform pos from ref space into parent space
        Mat4 refWorld = rf->GetWorldMatrix();
        D3DVECTOR worldPos = refWorld.TransformPoint(pos);
        if (parent_) {
            Mat4 parInv;
            parent_->GetWorldMatrix().Invert(parInv);
            pos = parInv.TransformPoint(worldPos);
        } else {
            pos = worldPos;
        }
    }
    local_.m[3][0] = pos.x;
    local_.m[3][1] = pos.y;
    local_.m[3][2] = pos.z;
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetOrientation(LPDIRECT3DRMFRAME ref, LPD3DVECTOR dir, LPD3DVECTOR up) {
    SceneLock lock;
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    Mat4 m = GetMatrixRelativeTo(rf);
    D3DVECTOR d{ m.m[2][0], m.m[2][1], m.m[2][2] };
    D3DVECTOR u{ m.m[1][0], m.m[1][1], m.m[1][2] };
    D3DRMVectorNormalize(&d);
    D3DRMVectorNormalize(&u);
    if (dir) *dir = d;
    if (up) *up = u;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetOrientation(LPDIRECT3DRMFRAME ref, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) {
    SceneLock lock;
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    D3DVECTOR dir{ dx, dy, dz };
    D3DVECTOR up{ ux, uy, uz };
    if (rf && rf != parent_) {
        Mat4 refWorld = rf->GetWorldMatrix();
        dir = refWorld.TransformDir(dir);
        up = refWorld.TransformDir(up);
        if (parent_) {
            Mat4 parInv;
            parent_->GetWorldMatrix().Invert(parInv);
            dir = parInv.TransformDir(dir);
            up = parInv.TransformDir(up);
        }
    }
    D3DVECTOR rx, ry, rz;
    MakeOrientationBasis(dir, up, rx, ry, rz);
    // Preserve existing local scale magnitudes on each axis
    float sx = D3DRMVectorModulus(reinterpret_cast<D3DVECTOR*>(&local_.m[0][0]));
    float sy = D3DRMVectorModulus(reinterpret_cast<D3DVECTOR*>(&local_.m[1][0]));
    float sz = D3DRMVectorModulus(reinterpret_cast<D3DVECTOR*>(&local_.m[2][0]));
    if (sx < 1e-6f) sx = 1.0f;
    if (sy < 1e-6f) sy = 1.0f;
    if (sz < 1e-6f) sz = 1.0f;
    local_.m[0][0] = rx.x * sx; local_.m[0][1] = rx.y * sx; local_.m[0][2] = rx.z * sx; local_.m[0][3] = 0.0f;
    local_.m[1][0] = ry.x * sy; local_.m[1][1] = ry.y * sy; local_.m[1][2] = ry.z * sy; local_.m[1][3] = 0.0f;
    local_.m[2][0] = rz.x * sz; local_.m[2][1] = rz.y * sz; local_.m[2][2] = rz.z * sz; local_.m[2][3] = 0.0f;
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetQuaternion(LPDIRECT3DRMFRAME ref, D3DRMQUATERNION* q) {
    SceneLock lock;
    if (!q) return E_POINTER;
    D3DRMMATRIX4D raw;
    D3DRMMatrixFromQuaternion(raw, q);
    D3DVECTOR dir{ raw[2][0], raw[2][1], raw[2][2] };
    D3DVECTOR up{ raw[1][0], raw[1][1], raw[1][2] };
    return SetOrientation(ref, dir.x, dir.y, dir.z, up.x, up.y, up.z);
}

STDMETHODIMP FrameImpl::GetRotation(LPDIRECT3DRMFRAME, LPD3DVECTOR axis, LPD3DVALUE theta) {
    SceneLock lock;
    if (axis) *axis = rotAxis_;
    if (theta) *theta = rotTheta_;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetRotation(LPDIRECT3DRMFRAME ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) {
    SceneLock lock;
    D3DVECTOR ax{ x, y, z };
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    if (rf && rf != parent_) {
        ax = rf->GetWorldMatrix().TransformDir(ax);
        if (parent_) {
            Mat4 parInv;
            parent_->GetWorldMatrix().Invert(parInv);
            ax = parInv.TransformDir(ax);
        }
    }
    D3DRMVectorNormalize(&ax);
    rotAxis_ = ax;
    rotTheta_ = theta;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetVelocity(LPDIRECT3DRMFRAME, LPD3DVECTOR out, BOOL with_rot) {
    SceneLock lock;
    (void)with_rot;
    if (out) *out = vel_;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::SetVelocity(LPDIRECT3DRMFRAME ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL with_rot) {
    SceneLock lock;
    D3DVECTOR v{ x, y, z };
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    if (rf && rf != parent_) {
        v = rf->GetWorldMatrix().TransformDir(v);
        if (parent_) {
            Mat4 parInv;
            parent_->GetWorldMatrix().Invert(parInv);
            v = parInv.TransformDir(v);
        }
    }
    vel_ = v;
    velWithRot_ = with_rot;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::Transform(D3DVECTOR* d, D3DVECTOR* s) {
    SceneLock lock;
    if (!d || !s) return E_POINTER;
    *d = GetWorldMatrix().TransformPoint(*s);
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::InverseTransform(D3DVECTOR* d, D3DVECTOR* s) {
    SceneLock lock;
    if (!d || !s) return E_POINTER;
    Mat4 inv;
    GetWorldMatrix().Invert(inv);
    *d = inv.TransformPoint(*s);
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::LookAt(LPDIRECT3DRMFRAME target, LPDIRECT3DRMFRAME ref, D3DRMFRAMECONSTRAINT constraint) {
    SceneLock lock;
    const FrameImpl* tf = UnwrapAs<FrameImpl>(target, ObjKind::Frame);
    if (!tf) return D3DRMERR_BADOBJECT;
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);

    D3DVECTOR myPos{}, tgtPos{};
    GetPosition(rf ? const_cast<FrameImpl*>(rf)->AsFrame1() : nullptr, &myPos);
    const_cast<FrameImpl*>(tf)->GetPosition(rf ? const_cast<FrameImpl*>(rf)->AsFrame1() : nullptr, &tgtPos);

    D3DVECTOR dir{ tgtPos.x - myPos.x, tgtPos.y - myPos.y, tgtPos.z - myPos.z };
    if (!D3DRMVectorNormalize(&dir)) return D3DRM_OK;

    D3DVECTOR up{ 0.0f, 1.0f, 0.0f };
    if (constraint == D3DRMCONSTRAIN_X) {
        dir.x = 0.0f;
        D3DRMVectorNormalize(&dir);
    } else if (constraint == D3DRMCONSTRAIN_Y) {
        dir.y = 0.0f;
        D3DRMVectorNormalize(&dir);
    }
    if (std::fabs(D3DRMVectorDotProduct(&dir, &up)) > 0.999f) {
        up = { 0.0f, 0.0f, (dir.y > 0.0f) ? -1.0f : 1.0f };
    }
    return SetOrientation(rf ? const_cast<FrameImpl*>(rf)->AsFrame1() : nullptr, dir.x, dir.y, dir.z, up.x, up.y, up.z);
}

STDMETHODIMP FrameImpl::Move(D3DVALUE delta) {
    SceneLock lock;
    // Apply angular velocity
    if (std::fabs(rotTheta_) > 1e-8f) {
        AddRotation(D3DRMCOMBINE_BEFORE, rotAxis_.x, rotAxis_.y, rotAxis_.z, rotTheta_ * delta);
    }
    // Apply linear velocity
    if (std::fabs(vel_.x) > 1e-8f || std::fabs(vel_.y) > 1e-8f || std::fabs(vel_.z) > 1e-8f) {
        AddTranslation(D3DRMCOMBINE_AFTER, vel_.x * delta, vel_.y * delta, vel_.z * delta);
    }
    // Invoke callbacks (copy lists in case callback mutates them)
    auto cbs1 = moveCB1_;
    for (const auto& e : cbs1) {
        if (e.cb) e.cb(AsFrame1(), e.arg, delta);
    }
    auto cbs3 = moveCB3_;
    for (const auto& e : cbs3) {
        if (e.cb) e.cb(AsFrame3(), e.arg, delta);
    }
    // Recurse into children
    auto kids = children_;
    for (auto* ch : kids) ch->BaseAddRef();
    for (auto* ch : kids) {
        ch->Move(delta);
        ch->BaseRelease();
    }
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::Load(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS flags, D3DRMLOADTEXTURECALLBACK cb, LPVOID arg) {
    return LoadXIntoFrame(owner_, this, filename, name, flags, cb, arg);
}

STDMETHODIMP FrameImpl::GetBox(LPD3DRMBOX b) {
    SceneLock lock;
    if (!b) return E_POINTER;
    if (hasBox_) {
        *b = box_;
        return D3DRM_OK;
    }
    D3DRMBOX res{ { 0, 0, 0 }, { 0, 0, 0 } };
    bool any = false;
    for (auto* v : visuals_) {
        ObjectBase* ob = UnwrapObject(v);
        if (!ob) continue;
        D3DRMBOX vb{};
        if (ob->Kind() == ObjKind::MeshBuilder) {
            static_cast<MeshBuilderImpl*>(ob)->GetBox(&vb);
            ExpandBoxWithPoint(res, any, vb.min);
            ExpandBoxWithPoint(res, any, vb.max);
        } else if (ob->Kind() == ObjKind::Mesh) {
            static_cast<MeshImpl*>(ob)->GetBox(&vb);
            ExpandBoxWithPoint(res, any, vb.min);
            ExpandBoxWithPoint(res, any, vb.max);
        } else if (ob->Kind() == ObjKind::ProgressiveMesh) {
            static_cast<ProgressiveMeshImpl*>(ob)->GetBox(&vb);
            ExpandBoxWithPoint(res, any, vb.min);
            ExpandBoxWithPoint(res, any, vb.max);
        }
    }
    *b = res;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::GetHierarchyBox(LPD3DRMBOX b) {
    SceneLock lock;
    if (!b) return E_POINTER;
    D3DRMBOX res{ { 0, 0, 0 }, { 0, 0, 0 } };
    bool any = false;
    auto collect = [&](auto&& selfRef, FrameImpl* f, const Mat4& rel) -> void {
        D3DRMBOX fb{};
        f->GetBox(&fb);
        if (fb.min.x != 0 || fb.min.y != 0 || fb.min.z != 0 || fb.max.x != 0 || fb.max.y != 0 || fb.max.z != 0 || !f->visuals_.empty()) {
            ExpandBoxWithTransformedBox(res, any, fb, rel);
        }
        for (auto* ch : f->children_) {
            selfRef(selfRef, ch, Mat4::Mul(ch->local_, rel));
        }
    };
    collect(collect, this, Mat4::Identity());
    *b = res;
    return D3DRM_OK;
}

STDMETHODIMP FrameImpl::RayPick(LPDIRECT3DRMFRAME ref, LPD3DRMRAY ray, DWORD flags, LPDIRECT3DRMPICKED2ARRAY* out) {
    SceneLock lock;
    if (!ray || !out) return E_POINTER;
    *out = nullptr;
    const FrameImpl* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    Mat4 refWorld = rf ? rf->GetWorldMatrix() : Mat4::Identity();
    D3DVECTOR wOrig = refWorld.TransformPoint(ray->dvPos);
    D3DVECTOR wDir = refWorld.TransformDir(ray->dvDir);
    D3DRMVectorNormalize(&wDir);
    std::vector<PickEntry> hits;
    RayPickHierarchy(this, wOrig, wDir, flags, false, hits);
    *out = new Picked2ArrayImpl(std::move(hits));
    return D3DRM_OK;
}

// Frame3Shim forwarding
STDMETHODIMP FrameImpl::Frame3Shim::AddChild(LPDIRECT3DRMFRAME3 c) {
    SceneLock lock;
    auto* f = UnwrapAs<FrameImpl>(c, ObjKind::Frame);
    return f ? self->AddChild(f->AsFrame1()) : D3DRMERR_BADOBJECT;
}
STDMETHODIMP FrameImpl::Frame3Shim::DeleteChild(LPDIRECT3DRMFRAME3 c) {
    SceneLock lock;
    auto* f = UnwrapAs<FrameImpl>(c, ObjKind::Frame);
    return f ? self->DeleteChild(f->AsFrame1()) : D3DRMERR_BADOBJECT;
}
STDMETHODIMP FrameImpl::Frame3Shim::AddMoveCallback(D3DRMFRAME3MOVECALLBACK cb, VOID* arg, DWORD flags) {
    SceneLock lock;
    if (!cb) return D3DRMERR_BADVALUE;
    self->moveCB3_.push_back({ cb, arg, flags });
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::DeleteMoveCallback(D3DRMFRAME3MOVECALLBACK cb, VOID* arg) {
    SceneLock lock;
    for (auto it = self->moveCB3_.begin(); it != self->moveCB3_.end(); ++it) {
        if (it->cb == cb && it->arg == arg) { self->moveCB3_.erase(it); return D3DRM_OK; }
    }
    return D3DRMERR_NOTFOUND;
}
STDMETHODIMP FrameImpl::Frame3Shim::AddVisual(LPUNKNOWN u) {
    SceneLock lock;
    if (!u) return D3DRMERR_BADOBJECT;
    LPDIRECT3DRMVISUAL v = nullptr;
    if (SUCCEEDED(u->QueryInterface(D3DRM_IID_IDirect3DRMVisual, reinterpret_cast<void**>(&v))) && v) {
        HRESULT hr = self->AddVisual(v);
        v->Release();
        return hr;
    }
    return D3DRMERR_BADOBJECT;
}
STDMETHODIMP FrameImpl::Frame3Shim::DeleteVisual(LPUNKNOWN u) {
    SceneLock lock;
    if (!u) return D3DRMERR_BADOBJECT;
    LPDIRECT3DRMVISUAL v = nullptr;
    if (SUCCEEDED(u->QueryInterface(D3DRM_IID_IDirect3DRMVisual, reinterpret_cast<void**>(&v))) && v) {
        HRESULT hr = self->DeleteVisual(v);
        v->Release();
        return hr;
    }
    return D3DRMERR_NOTFOUND;
}
STDMETHODIMP FrameImpl::Frame3Shim::GetParent(LPDIRECT3DRMFRAME3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->parent_) { *out = self->parent_->AsFrame3(); self->parent_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::GetScene(LPDIRECT3DRMFRAME3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    FrameImpl* root = self->GetRootScene();
    *out = root->AsFrame3();
    root->BaseAddRef();
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::GetPosition(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR out) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->GetPosition(rf ? rf->AsFrame1() : nullptr, out);
}
STDMETHODIMP FrameImpl::Frame3Shim::SetPosition(LPDIRECT3DRMFRAME3 ref, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->SetPosition(rf ? rf->AsFrame1() : nullptr, x, y, z);
}
STDMETHODIMP FrameImpl::Frame3Shim::GetRotation(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR axis, LPD3DVALUE th) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->GetRotation(rf ? rf->AsFrame1() : nullptr, axis, th);
}
STDMETHODIMP FrameImpl::Frame3Shim::SetRotation(LPDIRECT3DRMFRAME3 ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE th) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->SetRotation(rf ? rf->AsFrame1() : nullptr, x, y, z, th);
}
STDMETHODIMP FrameImpl::Frame3Shim::GetVelocity(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR out, BOOL wr) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->GetVelocity(rf ? rf->AsFrame1() : nullptr, out, wr);
}
STDMETHODIMP FrameImpl::Frame3Shim::SetVelocity(LPDIRECT3DRMFRAME3 ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL wr) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->SetVelocity(rf ? rf->AsFrame1() : nullptr, x, y, z, wr);
}
STDMETHODIMP FrameImpl::Frame3Shim::GetOrientation(LPDIRECT3DRMFRAME3 ref, LPD3DVECTOR dir, LPD3DVECTOR up) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->GetOrientation(rf ? rf->AsFrame1() : nullptr, dir, up);
}
STDMETHODIMP FrameImpl::Frame3Shim::SetOrientation(LPDIRECT3DRMFRAME3 ref, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->SetOrientation(rf ? rf->AsFrame1() : nullptr, dx, dy, dz, ux, uy, uz);
}
STDMETHODIMP FrameImpl::Frame3Shim::GetTransform(LPDIRECT3DRMFRAME3 ref, D3DRMMATRIX4D out) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    self->GetMatrixRelativeTo(rf).ToD3DRM(out);
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::GetTexture(LPDIRECT3DRMTEXTURE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->texture_) { *out = self->texture_->AsTexture3(); self->texture_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::SetTexture(LPDIRECT3DRMTEXTURE3 t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    return self->SetTexture(tex ? tex->AsTexture1() : nullptr);
}
STDMETHODIMP FrameImpl::Frame3Shim::SetSceneBackgroundImage(LPDIRECT3DRMTEXTURE3 t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    return self->SetSceneBackgroundImage(tex ? tex->AsTexture1() : nullptr);
}
STDMETHODIMP FrameImpl::Frame3Shim::GetMaterial(LPDIRECT3DRMMATERIAL2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->material_) { *out = static_cast<LPDIRECT3DRMMATERIAL2>(self->material_); self->material_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::SetMaterial(LPDIRECT3DRMMATERIAL2 m) {
    SceneLock lock;
    auto* mat = UnwrapAs<MaterialImpl>(m, ObjKind::Material);
    return self->SetMaterial(mat ? mat->AsMaterial1() : nullptr);
}
STDMETHODIMP FrameImpl::Frame3Shim::SetQuaternion(LPDIRECT3DRMFRAME3 ref, D3DRMQUATERNION* q) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->SetQuaternion(rf ? rf->AsFrame1() : nullptr, q);
}
STDMETHODIMP FrameImpl::Frame3Shim::LookAt(LPDIRECT3DRMFRAME3 target, LPDIRECT3DRMFRAME3 ref, D3DRMFRAMECONSTRAINT c) {
    SceneLock lock;
    auto* tf = UnwrapAs<FrameImpl>(target, ObjKind::Frame);
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->LookAt(tf ? tf->AsFrame1() : nullptr, rf ? rf->AsFrame1() : nullptr, c);
}
STDMETHODIMP FrameImpl::Frame3Shim::RayPick(LPDIRECT3DRMFRAME3 ref, LPD3DRMRAY ray, DWORD flags, LPDIRECT3DRMPICKED2ARRAY* out) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    return self->RayPick(rf ? rf->AsFrame1() : nullptr, ray, flags, out);
}
STDMETHODIMP FrameImpl::Frame3Shim::GetVisuals(LPDWORD count, LPUNKNOWN* out) {
    SceneLock lock;
    if (!count) return E_POINTER;
    DWORD avail = static_cast<DWORD>(self->visuals_.size());
    if (!out) {
        *count = avail;
        return D3DRM_OK;
    }
    DWORD n = std::min(*count, avail);
    for (DWORD i = 0; i < n; ++i) {
        out[i] = self->visuals_[i];
        if (out[i]) out[i]->AddRef();
    }
    *count = n;
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::Load(LPVOID fn, LPVOID name, D3DRMLOADOPTIONS fl, D3DRMLOADTEXTURE3CALLBACK cb3, LPVOID arg) {
    struct Bridge { D3DRMLOADTEXTURE3CALLBACK cb3; LPVOID arg; } br{ cb3, arg };
    auto thunk = [](char* texName, void* a, LPDIRECT3DRMTEXTURE* out) -> HRESULT {
        auto* b = static_cast<Bridge*>(a);
        if (!b->cb3) return D3DRMERR_NOTFOUND;
        LPDIRECT3DRMTEXTURE3 t3 = nullptr;
        HRESULT hr = b->cb3(texName, b->arg, &t3);
        if (SUCCEEDED(hr) && t3) {
            if (auto* ti = UnwrapAs<TextureImpl>(t3, ObjKind::Texture)) {
                *out = ti->AsTexture1();
                ti->BaseAddRef();
            }
            t3->Release();
        }
        return hr;
    };
    return self->Load(fn, name, fl, cb3 ? +thunk : nullptr, cb3 ? &br : nullptr);
}
STDMETHODIMP FrameImpl::Frame3Shim::TransformVectors(LPDIRECT3DRMFRAME3 ref, DWORD count, LPD3DVECTOR dst, LPD3DVECTOR src) {
    SceneLock lock;
    if (!dst || !src) return E_POINTER;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    Mat4 m = rf ? self->GetMatrixRelativeTo(rf) : self->GetWorldMatrix();
    for (DWORD i = 0; i < count; ++i) dst[i] = m.TransformPoint(src[i]);
    return D3DRM_OK;
}
STDMETHODIMP FrameImpl::Frame3Shim::InverseTransformVectors(LPDIRECT3DRMFRAME3 ref, DWORD count, LPD3DVECTOR dst, LPD3DVECTOR src) {
    SceneLock lock;
    if (!dst || !src) return E_POINTER;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    Mat4 m = rf ? self->GetMatrixRelativeTo(rf) : self->GetWorldMatrix();
    Mat4 inv;
    m.Invert(inv);
    for (DWORD i = 0; i < count; ++i) dst[i] = inv.TransformPoint(src[i]);
    return D3DRM_OK;
}

// =============================================================================
// AnimationImpl
// =============================================================================
AnimationImpl::AnimationImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::Animation, "Animation") {}

AnimationImpl::~AnimationImpl() {
    if (targetFrame_) targetFrame_->BaseRelease();
}

HRESULT AnimationImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMAnimation2) {
        *ppv = static_cast<IDirect3DRMAnimation2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMAnimation) {
        *ppv = AsAnim1();
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) {
        *ppv = AsObject2();
        BaseAddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

HRESULT AnimationImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new AnimationImpl(owner_);
    CopyObjectStateTo(c);
    c->keys_ = keys_;
    c->matrixKeys_ = matrixKeys_;
    c->nextKeyId_ = nextKeyId_;
    c->options_ = options_;
    if (targetFrame_) {
        c->targetFrame_ = targetFrame_;
        c->targetFrame_->BaseAddRef();
    }
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP AnimationImpl::AddRotateKey(D3DVALUE time, D3DRMQUATERNION* q) {
    SceneLock lock;
    if (!q) return E_POINTER;
    D3DRMANIMATIONKEY k{};
    k.dwSize = sizeof(D3DRMANIMATIONKEY);
    k.dwKeyType = D3DRMANIMATION_ROTATEKEY;
    k.dvTime = time;
    k.dwID = nextKeyId_++;
    k.dqRotateKey = *q;
    keys_.push_back(k);
    return D3DRM_OK;
}

STDMETHODIMP AnimationImpl::AddPositionKey(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    D3DRMANIMATIONKEY k{};
    k.dwSize = sizeof(D3DRMANIMATIONKEY);
    k.dwKeyType = D3DRMANIMATION_POSITIONKEY;
    k.dvTime = time;
    k.dwID = nextKeyId_++;
    k.dvPositionKey = { x, y, z };
    keys_.push_back(k);
    return D3DRM_OK;
}

STDMETHODIMP AnimationImpl::AddScaleKey(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    D3DRMANIMATIONKEY k{};
    k.dwSize = sizeof(D3DRMANIMATIONKEY);
    k.dwKeyType = D3DRMANIMATION_SCALEKEY;
    k.dvTime = time;
    k.dwID = nextKeyId_++;
    k.dvScaleKey = { x, y, z };
    keys_.push_back(k);
    return D3DRM_OK;
}

void AnimationImpl::AddMatrixKey(D3DVALUE time, const Mat4& mat) {
    matrixKeys_.push_back({ time, mat, nextKeyId_++ });
}

STDMETHODIMP AnimationImpl::DeleteKey(D3DVALUE time) {
    SceneLock lock;
    bool removed = false;
    keys_.erase(std::remove_if(keys_.begin(), keys_.end(), [&](const D3DRMANIMATIONKEY& k) {
        if (std::fabs(k.dvTime - time) < 1e-5f) { removed = true; return true; }
        return false;
    }), keys_.end());
    matrixKeys_.erase(std::remove_if(matrixKeys_.begin(), matrixKeys_.end(), [&](const MatrixKey& k) {
        if (std::fabs(k.time - time) < 1e-5f) { removed = true; return true; }
        return false;
    }), matrixKeys_.end());
    return removed ? D3DRM_OK : D3DRMERR_NOTFOUND;
}

STDMETHODIMP AnimationImpl::DeleteKeyByID(DWORD dwID) {
    SceneLock lock;
    for (auto it = keys_.begin(); it != keys_.end(); ++it) {
        if (it->dwID == dwID) { keys_.erase(it); return D3DRM_OK; }
    }
    for (auto it = matrixKeys_.begin(); it != matrixKeys_.end(); ++it) {
        if (it->id == dwID) { matrixKeys_.erase(it); return D3DRM_OK; }
    }
    return D3DRMERR_NOTFOUND;
}

STDMETHODIMP AnimationImpl::AddKey(LPD3DRMANIMATIONKEY lpKey) {
    SceneLock lock;
    if (!lpKey) return E_POINTER;
    D3DRMANIMATIONKEY k = *lpKey;
    k.dwSize = sizeof(D3DRMANIMATIONKEY);
    if (k.dwID == 0) k.dwID = nextKeyId_++;
    else nextKeyId_ = std::max(nextKeyId_, k.dwID + 1);
    keys_.push_back(k);
    return D3DRM_OK;
}

STDMETHODIMP AnimationImpl::ModifyKey(LPD3DRMANIMATIONKEY lpKey) {
    SceneLock lock;
    if (!lpKey) return E_POINTER;
    for (auto& k : keys_) {
        if (k.dwID == lpKey->dwID) {
            k = *lpKey;
            k.dwSize = sizeof(D3DRMANIMATIONKEY);
            return D3DRM_OK;
        }
    }
    return D3DRMERR_NOTFOUND;
}

STDMETHODIMP AnimationImpl::GetKeys(D3DVALUE dvTimeMin, D3DVALUE dvTimeMax, LPDWORD lpdwNumKeys, LPD3DRMANIMATIONKEY lpKey) {
    SceneLock lock;
    if (!lpdwNumKeys) return E_POINTER;
    std::vector<D3DRMANIMATIONKEY> matched;
    for (const auto& k : keys_) {
        if (k.dvTime >= dvTimeMin && k.dvTime <= dvTimeMax) {
            matched.push_back(k);
        }
    }
    std::sort(matched.begin(), matched.end(), [](const D3DRMANIMATIONKEY& a, const D3DRMANIMATIONKEY& b) {
        if (a.dvTime != b.dvTime) return a.dvTime < b.dvTime;
        return a.dwKeyType < b.dwKeyType;
    });
    if (!lpKey) {
        *lpdwNumKeys = static_cast<DWORD>(matched.size());
        return D3DRM_OK;
    }
    DWORD n = std::min(*lpdwNumKeys, static_cast<DWORD>(matched.size()));
    for (DWORD i = 0; i < n; ++i) lpKey[i] = matched[i];
    *lpdwNumKeys = n;
    return D3DRM_OK;
}

STDMETHODIMP AnimationImpl::SetFrame(LPDIRECT3DRMFRAME3 frame) {
    SceneLock lock;
    auto* f = UnwrapAs<FrameImpl>(frame, ObjKind::Frame);
    if (targetFrame_) targetFrame_->BaseRelease();
    targetFrame_ = f;
    if (targetFrame_) targetFrame_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP AnimationImpl::GetFrame(LPDIRECT3DRMFRAME3* lpD3DFrame) {
    SceneLock lock;
    if (!lpD3DFrame) return E_POINTER;
    if (targetFrame_) {
        *lpD3DFrame = targetFrame_->AsFrame3();
        targetFrame_->BaseAddRef();
    } else {
        *lpD3DFrame = nullptr;
    }
    return D3DRM_OK;
}

STDMETHODIMP AnimationImpl::Anim1Shim::SetFrame(LPDIRECT3DRMFRAME f) {
    SceneLock lock;
    auto* fi = UnwrapAs<FrameImpl>(f, ObjKind::Frame);
    return self->SetFrame(fi ? fi->AsFrame3() : nullptr);
}

STDMETHODIMP AnimationImpl::SetTime(D3DVALUE time) {
    SceneLock lock;
    if (!targetFrame_) return D3DRM_OK;

    const bool closed = (options_ & D3DRMANIMATION_CLOSED) != 0;

    if (!matrixKeys_.empty()) {
        auto sorted = matrixKeys_;
        std::sort(sorted.begin(), sorted.end(), [](const MatrixKey& a, const MatrixKey& b) { return a.time < b.time; });
        float t = time;
        float minT = sorted.front().time, maxT = sorted.back().time;
        if (closed && maxT > minT) {
            t = minT + std::fmod(std::fmod(t - minT, maxT - minT) + (maxT - minT), maxT - minT);
        }
        if (t <= minT) { targetFrame_->SetLocalMatrix(sorted.front().mat); return D3DRM_OK; }
        if (t >= maxT) { targetFrame_->SetLocalMatrix(sorted.back().mat); return D3DRM_OK; }
        for (size_t i = 0; i + 1 < sorted.size(); ++i) {
            if (t >= sorted[i].time && t <= sorted[i + 1].time) {
                float span = sorted[i + 1].time - sorted[i].time;
                float alpha = (span > 1e-6f) ? (t - sorted[i].time) / span : 0.0f;
                Mat4 out{};
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        out.m[r][c] = sorted[i].mat.m[r][c] * (1.0f - alpha) + sorted[i + 1].mat.m[r][c] * alpha;
                targetFrame_->SetLocalMatrix(out);
                return D3DRM_OK;
            }
        }
        return D3DRM_OK;
    }

    std::vector<const D3DRMANIMATIONKEY*> rotKeys, scaleKeys, posKeys;
    for (const auto& k : keys_) {
        if (k.dwKeyType == D3DRMANIMATION_ROTATEKEY) rotKeys.push_back(&k);
        else if (k.dwKeyType == D3DRMANIMATION_SCALEKEY) scaleKeys.push_back(&k);
        else if (k.dwKeyType == D3DRMANIMATION_POSITIONKEY) posKeys.push_back(&k);
    }
    auto byTime = [](const D3DRMANIMATIONKEY* a, const D3DRMANIMATIONKEY* b) { return a->dvTime < b->dvTime; };
    std::sort(rotKeys.begin(), rotKeys.end(), byTime);
    std::sort(scaleKeys.begin(), scaleKeys.end(), byTime);
    std::sort(posKeys.begin(), posKeys.end(), byTime);

    auto wrapTime = [&](const std::vector<const D3DRMANIMATIONKEY*>& v, float rawT) -> float {
        if (v.size() < 2) return rawT;
        float mn = v.front()->dvTime, mx = v.back()->dvTime;
        if (closed && mx > mn) {
            return mn + std::fmod(std::fmod(rawT - mn, mx - mn) + (mx - mn), mx - mn);
        }
        return std::max(mn, std::min(mx, rawT));
    };

    auto evalVec = [&](const std::vector<const D3DRMANIMATIONKEY*>& v, bool isScale, D3DVECTOR def) -> D3DVECTOR {
        if (v.empty()) return def;
        if (v.size() == 1) return isScale ? v[0]->dvScaleKey : v[0]->dvPositionKey;
        float t = wrapTime(v, time);
        for (size_t i = 0; i + 1 < v.size(); ++i) {
            if (t <= v[i + 1]->dvTime || i + 2 == v.size()) {
                float span = v[i + 1]->dvTime - v[i]->dvTime;
                float a = (span > 1e-6f) ? std::max(0.0f, std::min(1.0f, (t - v[i]->dvTime) / span)) : 0.0f;
                D3DVECTOR p0 = isScale ? v[i]->dvScaleKey : v[i]->dvPositionKey;
                D3DVECTOR p1 = isScale ? v[i + 1]->dvScaleKey : v[i + 1]->dvPositionKey;
                return { p0.x + (p1.x - p0.x) * a, p0.y + (p1.y - p0.y) * a, p0.z + (p1.z - p0.z) * a };
            }
        }
        return def;
    };

    auto evalQuat = [&](const std::vector<const D3DRMANIMATIONKEY*>& v) -> D3DRMQUATERNION {
        if (v.empty()) return { 1.0f, { 0.0f, 0.0f, 0.0f } };
        if (v.size() == 1) return v[0]->dqRotateKey;
        float t = wrapTime(v, time);
        for (size_t i = 0; i + 1 < v.size(); ++i) {
            if (t <= v[i + 1]->dvTime || i + 2 == v.size()) {
                float span = v[i + 1]->dvTime - v[i]->dvTime;
                float a = (span > 1e-6f) ? std::max(0.0f, std::min(1.0f, (t - v[i]->dvTime) / span)) : 0.0f;
                D3DRMQUATERNION q0 = v[i]->dqRotateKey;
                D3DRMQUATERNION q1 = v[i + 1]->dqRotateKey;
                D3DRMQUATERNION out{};
                D3DRMQuaternionSlerp(&out, &q0, &q1, a);
                return out;
            }
        }
        return { 1.0f, { 0.0f, 0.0f, 0.0f } };
    };

    if (rotKeys.empty() && scaleKeys.empty() && posKeys.empty()) {
        return D3DRM_OK;
    }

    // Preserve existing frame components for channels not animated
    const Mat4& cur = targetFrame_->local_;
    D3DVECTOR curPos{ cur.m[3][0], cur.m[3][1], cur.m[3][2] };
    D3DVECTOR curScale{
        D3DRMVectorModulus(const_cast<D3DVECTOR*>(reinterpret_cast<const D3DVECTOR*>(&cur.m[0][0]))),
        D3DRMVectorModulus(const_cast<D3DVECTOR*>(reinterpret_cast<const D3DVECTOR*>(&cur.m[1][0]))),
        D3DRMVectorModulus(const_cast<D3DVECTOR*>(reinterpret_cast<const D3DVECTOR*>(&cur.m[2][0])))
    };
    if (curScale.x < 1e-6f) curScale.x = 1.0f;
    if (curScale.y < 1e-6f) curScale.y = 1.0f;
    if (curScale.z < 1e-6f) curScale.z = 1.0f;

    D3DVECTOR scale = scaleKeys.empty() ? curScale : evalVec(scaleKeys, true, { 1, 1, 1 });
    D3DRMQUATERNION rot = rotKeys.empty() ? MatrixToQuat(cur) : evalQuat(rotKeys);
    D3DVECTOR pos = posKeys.empty() ? curPos : evalVec(posKeys, false, { 0, 0, 0 });

    D3DRMMATRIX4D rRaw;
    D3DRMMatrixFromQuaternion(rRaw, &rot);
    Mat4 M = Mat4::Mul(Mat4::Scale(scale.x, scale.y, scale.z), Mat4::FromD3DRM(rRaw));
    M.m[3][0] = pos.x;
    M.m[3][1] = pos.y;
    M.m[3][2] = pos.z;
    targetFrame_->SetLocalMatrix(M);
    return D3DRM_OK;
}

// =============================================================================
// AnimationSetImpl
// =============================================================================
AnimationSetImpl::AnimationSetImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::AnimationSet, "AnimationSet") {}

AnimationSetImpl::~AnimationSetImpl() {
    for (auto* a : animations_) a->BaseRelease();
}

HRESULT AnimationSetImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMAnimationSet2) {
        *ppv = static_cast<IDirect3DRMAnimationSet2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMAnimationSet) {
        *ppv = AsSet1();
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) {
        *ppv = AsObject2();
        BaseAddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

HRESULT AnimationSetImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new AnimationSetImpl(owner_);
    CopyObjectStateTo(c);
    for (auto* a : animations_) {
        LPDIRECT3DRMANIMATION2 cloned = nullptr;
        if (SUCCEEDED(a->BaseClone(nullptr, D3DRM_IID_IDirect3DRMAnimation2, reinterpret_cast<void**>(&cloned))) && cloned) {
            c->AddAnimation(cloned);
            cloned->Release();
        }
    }
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP AnimationSetImpl::AddAnimation(LPDIRECT3DRMANIMATION2 aid) {
    SceneLock lock;
    auto* a = UnwrapAs<AnimationImpl>(aid, ObjKind::Animation);
    if (!a) return D3DRMERR_BADOBJECT;
    if (std::find(animations_.begin(), animations_.end(), a) == animations_.end()) {
        a->BaseAddRef();
        animations_.push_back(a);
    }
    return D3DRM_OK;
}

STDMETHODIMP AnimationSetImpl::DeleteAnimation(LPDIRECT3DRMANIMATION2 aid) {
    SceneLock lock;
    auto* a = UnwrapAs<AnimationImpl>(aid, ObjKind::Animation);
    if (!a) return D3DRMERR_BADOBJECT;
    auto it = std::find(animations_.begin(), animations_.end(), a);
    if (it == animations_.end()) return D3DRMERR_NOTFOUND;
    animations_.erase(it);
    a->BaseRelease();
    return D3DRM_OK;
}

STDMETHODIMP AnimationSetImpl::SetTime(D3DVALUE time) {
    SceneLock lock;
    for (auto* a : animations_) {
        a->SetTime(time);
    }
    return D3DRM_OK;
}

STDMETHODIMP AnimationSetImpl::GetAnimations(LPDIRECT3DRMANIMATIONARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMAnimationArray, LPDIRECT3DRMANIMATION2, D3DRM_IID_IDirect3DRMAnimationArray>();
    for (auto* a : animations_) arr->PushAddRef(a->AsAnim2());
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP AnimationSetImpl::Load(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS flags, D3DRMLOADTEXTURE3CALLBACK cb3, LPVOID arg, LPDIRECT3DRMFRAME3 parent) {
    auto* pf = UnwrapAs<FrameImpl>(parent, ObjKind::Frame);
    struct Bridge { D3DRMLOADTEXTURE3CALLBACK cb3; LPVOID arg; } br{ cb3, arg };
    auto thunk = [](char* texName, void* a, LPDIRECT3DRMTEXTURE* out) -> HRESULT {
        auto* b = static_cast<Bridge*>(a);
        if (!b->cb3) return D3DRMERR_NOTFOUND;
        LPDIRECT3DRMTEXTURE3 t3 = nullptr;
        HRESULT hr = b->cb3(texName, b->arg, &t3);
        if (SUCCEEDED(hr) && t3) {
            if (auto* ti = UnwrapAs<TextureImpl>(t3, ObjKind::Texture)) {
                *out = ti->AsTexture1();
                ti->BaseAddRef();
            }
            t3->Release();
        }
        return hr;
    };
    return LoadXIntoAnimationSet(owner_, this, filename, name, flags, cb3 ? +thunk : nullptr, cb3 ? &br : nullptr, pf);
}

STDMETHODIMP AnimationSetImpl::AnimSet1Shim::AddAnimation(LPDIRECT3DRMANIMATION a) {
    SceneLock lock;
    auto* ai = UnwrapAs<AnimationImpl>(a, ObjKind::Animation);
    return ai ? self->AddAnimation(ai->AsAnim2()) : D3DRMERR_BADOBJECT;
}
STDMETHODIMP AnimationSetImpl::AnimSet1Shim::DeleteAnimation(LPDIRECT3DRMANIMATION a) {
    SceneLock lock;
    auto* ai = UnwrapAs<AnimationImpl>(a, ObjKind::Animation);
    return ai ? self->DeleteAnimation(ai->AsAnim2()) : D3DRMERR_BADOBJECT;
}
STDMETHODIMP AnimationSetImpl::AnimSet1Shim::Load(LPVOID fn, LPVOID name, D3DRMLOADOPTIONS fl, D3DRMLOADTEXTURECALLBACK cb, LPVOID arg, LPDIRECT3DRMFRAME parent) {
    auto* pf = UnwrapAs<FrameImpl>(parent, ObjKind::Frame);
    return LoadXIntoAnimationSet(self->owner_, self, fn, name, fl, cb, arg, pf);
}

// =============================================================================
// ShadowImpl, WrapImpl, UserVisualImpl, ClippedVisualImpl
// =============================================================================
ShadowImpl::ShadowImpl(Direct3DRMImpl* owner) : ObjectBase(owner, ObjKind::Shadow, "Shadow") {}
ShadowImpl::~ShadowImpl() {
    if (visual_) visual_->Release();
    if (light_) light_->BaseRelease();
}
HRESULT ShadowImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) { *ppv = static_cast<ObjectBase*>(this); return S_OK; }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMVisual ||
        riid == D3DRM_IID_IDirect3DRMShadow || riid == D3DRM_IID_IDirect3DRMShadow2) {
        *ppv = static_cast<IDirect3DRMShadow2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) { *ppv = AsObject2(); BaseAddRef(); return S_OK; }
    return E_NOINTERFACE;
}
STDMETHODIMP ShadowImpl::Init(LPUNKNOWN vis, LPDIRECT3DRMLIGHT light, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz) {
    SceneLock lock;
    SetVisual(vis, 0);
    SetLight(light, 0);
    return SetPlane(px, py, pz, nx, ny, nz, 0);
}
STDMETHODIMP ShadowImpl::GetVisual(LPDIRECT3DRMVISUAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = visual_;
    if (*out) (*out)->AddRef();
    return D3DRM_OK;
}
STDMETHODIMP ShadowImpl::SetVisual(LPUNKNOWN vis, DWORD) {
    SceneLock lock;
    if (visual_) { visual_->Release(); visual_ = nullptr; }
    if (vis) vis->QueryInterface(D3DRM_IID_IDirect3DRMVisual, reinterpret_cast<void**>(&visual_));
    return D3DRM_OK;
}
STDMETHODIMP ShadowImpl::GetLight(LPDIRECT3DRMLIGHT* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = light_;
    if (*out) (*out)->AddRef();
    return D3DRM_OK;
}
STDMETHODIMP ShadowImpl::SetLight(LPDIRECT3DRMLIGHT l, DWORD) {
    SceneLock lock;
    auto* li = UnwrapAs<LightImpl>(l, ObjKind::Light);
    if (light_) light_->BaseRelease();
    light_ = li;
    if (light_) light_->BaseAddRef();
    return D3DRM_OK;
}
STDMETHODIMP ShadowImpl::GetPlane(LPD3DVALUE px, LPD3DVALUE py, LPD3DVALUE pz, LPD3DVALUE nx, LPD3DVALUE ny, LPD3DVALUE nz) {
    SceneLock lock;
    if (px) { *px = planePos_.x; }
    if (py) { *py = planePos_.y; }
    if (pz) { *pz = planePos_.z; }
    if (nx) { *nx = planeNorm_.x; }
    if (ny) { *ny = planeNorm_.y; }
    if (nz) { *nz = planeNorm_.z; }
    return D3DRM_OK;
}
STDMETHODIMP ShadowImpl::SetPlane(D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, DWORD) {
    SceneLock lock;
    planePos_ = { px, py, pz };
    planeNorm_ = { nx, ny, nz };
    return D3DRM_OK;
}

WrapImpl::WrapImpl(Direct3DRMImpl* owner) : ObjectBase(owner, ObjKind::Wrap, "Wrap") {}
WrapImpl::~WrapImpl() { if (ref_) ref_->BaseRelease(); }
HRESULT WrapImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) { *ppv = static_cast<ObjectBase*>(this); return S_OK; }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMWrap) {
        *ppv = static_cast<IDirect3DRMWrap*>(this); BaseAddRef(); return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) { *ppv = AsObject2(); BaseAddRef(); return S_OK; }
    return E_NOINTERFACE;
}
STDMETHODIMP WrapImpl::Init(D3DRMWRAPTYPE type, LPDIRECT3DRMFRAME ref, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv) {
    SceneLock lock;
    type_ = type;
    auto* rf = UnwrapAs<FrameImpl>(ref, ObjKind::Frame);
    if (ref_) ref_->BaseRelease();
    ref_ = rf;
    if (ref_) ref_->BaseAddRef();
    orig_ = { ox, oy, oz }; dir_ = { dx, dy, dz }; up_ = { ux, uy, uz };
    ou_ = ou; ov_ = ov; su_ = su; sv_ = sv;
    return D3DRM_OK;
}
STDMETHODIMP WrapImpl::Apply(LPDIRECT3DRMOBJECT obj) { SceneLock lock; return ApplyRelative(nullptr, obj); }
STDMETHODIMP WrapImpl::ApplyRelative(LPDIRECT3DRMFRAME frame, LPDIRECT3DRMOBJECT obj) {
    SceneLock lock;
    if (!obj) return D3DRMERR_BADOBJECT;
    D3DVECTOR rx, ry, rz;
    MakeOrientationBasis(dir_, up_, rx, ry, rz);
    auto* fr = UnwrapAs<FrameImpl>(frame, ObjKind::Frame);
    Mat4 toWrap = Mat4::Identity();
    if (fr) toWrap = fr->GetWorldMatrix();
    if (ref_) {
        Mat4 invRef;
        ref_->GetWorldMatrix().Invert(invRef);
        toWrap = Mat4::Mul(toWrap, invRef);
    }
    auto computeUV = [&](const D3DVECTOR& p, float& u, float& v) {
        D3DVECTOR tp = toWrap.TransformPoint(p);
        D3DVECTOR d{ tp.x - orig_.x, tp.y - orig_.y, tp.z - orig_.z };
        float lx = D3DRMVectorDotProduct(&d, &rx);
        float ly = D3DRMVectorDotProduct(&d, &ry);
        float lz = D3DRMVectorDotProduct(&d, &rz);
        constexpr float kPi = 3.1415926535f;
        if (type_ == D3DRMWRAP_CYLINDER) {
            u = ou_ + su_ * (std::atan2(lx, ly) / (2.0f * kPi) + 0.5f);
            v = ov_ + sv_ * lz;
        } else if (type_ == D3DRMWRAP_SPHERE) {
            float len = std::sqrt(lx * lx + ly * ly + lz * lz);
            u = ou_ + su_ * (std::atan2(lx, ly) / (2.0f * kPi) + 0.5f);
            v = ov_ + sv_ * (len > 1e-6f ? (std::acos(std::max(-1.0f, std::min(1.0f, lz / len))) / kPi) : 0.5f);
        } else {
            u = ou_ + su_ * lx;
            v = ov_ + sv_ * ly;
        }
    };
    ObjectBase* ob = UnwrapObject(obj);
    if (ob && ob->Kind() == ObjKind::MeshBuilder) {
        auto* mb = static_cast<MeshBuilderImpl*>(ob);
        for (size_t i = 0; i < mb->vertices_.size(); ++i) {
            float u = 0, v = 0;
            computeUV(mb->vertices_[i], u, v);
            mb->SetTextureCoordinates(static_cast<DWORD>(i), u, v);
        }
    } else if (ob && ob->Kind() == ObjKind::Face) {
        auto* f = static_cast<FaceImpl*>(ob);
        for (DWORD i = 0; i < static_cast<DWORD>(f->GetVertexCount()); ++i) {
            D3DVECTOR pos{};
            f->GetVertex(i, &pos, nullptr);
            float u = 0, v = 0;
            computeUV(pos, u, v);
            f->SetTextureCoordinates(i, u, v);
        }
    }
    return D3DRM_OK;
}

UserVisualImpl::UserVisualImpl(Direct3DRMImpl* owner) : ObjectBase(owner, ObjKind::UserVisual, "UserVisual") {}
HRESULT UserVisualImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) { *ppv = static_cast<ObjectBase*>(this); return S_OK; }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMVisual ||
        riid == D3DRM_IID_IDirect3DRMUserVisual) {
        *ppv = static_cast<IDirect3DRMUserVisual*>(this); BaseAddRef(); return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) { *ppv = AsObject2(); BaseAddRef(); return S_OK; }
    return E_NOINTERFACE;
}

ClippedVisualImpl::ClippedVisualImpl(Direct3DRMImpl* owner) : ObjectBase(owner, ObjKind::ClippedVisual, "ClippedVisual") {}
ClippedVisualImpl::~ClippedVisualImpl() { if (visual_) visual_->Release(); }
HRESULT ClippedVisualImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) { *ppv = static_cast<ObjectBase*>(this); return S_OK; }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMVisual ||
        riid == D3DRM_IID_IDirect3DRMClippedVisual) {
        *ppv = static_cast<IDirect3DRMClippedVisual*>(this); BaseAddRef(); return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMObject2) { *ppv = AsObject2(); BaseAddRef(); return S_OK; }
    return E_NOINTERFACE;
}
STDMETHODIMP ClippedVisualImpl::Init(LPDIRECT3DRMVISUAL v) {
    SceneLock lock;
    if (visual_) visual_->Release();
    visual_ = v;
    if (visual_) visual_->AddRef();
    return D3DRM_OK;
}

// =============================================================================
// FrameInterpolatorImpl & LightInterpolatorImpl (used by V-Worlds mmthing.cpp)
// =============================================================================

class FrameInterpolatorImpl final : public ObjectBase, public IDirect3DRMInterpolator {
public:
    explicit FrameInterpolatorImpl(Direct3DRMImpl* owner)
        : ObjectBase(owner, ObjKind::FrameInterpolator, "FrameInterpolator") {
        proxyFrame_ = new FrameImpl(owner, nullptr);
    }
    ~FrameInterpolatorImpl() override {
        for (auto* o : attached_) o->Release();
        if (proxyFrame_) proxyFrame_->BaseRelease();
    }
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == D3DRM_IID_InternalObjectBase) { *ppv = static_cast<ObjectBase*>(this); return S_OK; }
        if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMInterpolator) {
            *ppv = static_cast<IDirect3DRMInterpolator*>(this); BaseAddRef(); return S_OK;
        }
        if (riid == D3DRM_IID_IDirect3DRMObject2) { *ppv = AsObject2(); BaseAddRef(); return S_OK; }
        if (riid == D3DRM_IID_IDirect3DRMFrame || riid == D3DRM_IID_IDirect3DRMFrame2) {
            *ppv = &frameProxy_; BaseAddRef(); return S_OK;
        }
        return E_NOINTERFACE;
    }
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMInterpolator*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP AttachObject(LPDIRECT3DRMOBJECT obj) override {
        if (!obj) return D3DRMERR_BADOBJECT;
        if (std::find(attached_.begin(), attached_.end(), obj) == attached_.end()) {
            obj->AddRef();
            attached_.push_back(obj);
        }
        return D3DRM_OK;
    }
    STDMETHODIMP GetAttachedObjects(LPDIRECT3DRMOBJECTARRAY* out) override {
        if (!out) return E_POINTER;
        auto* arr = new ArrayImpl<IDirect3DRMObjectArray, LPDIRECT3DRMOBJECT, D3DRM_IID_IDirect3DRMObjectArray>();
        for (auto* o : attached_) arr->PushAddRef(o);
        *out = arr;
        return D3DRM_OK;
    }
    STDMETHODIMP DetachObject(LPDIRECT3DRMOBJECT obj) override {
        auto it = std::find(attached_.begin(), attached_.end(), obj);
        if (it == attached_.end()) return D3DRMERR_NOTFOUND;
        (*it)->Release();
        attached_.erase(it);
        return D3DRM_OK;
    }
    STDMETHODIMP SetIndex(D3DVALUE idx) override { index_ = idx; return D3DRM_OK; }
    STDMETHODIMP_(D3DVALUE) GetIndex() override { return index_; }
    STDMETHODIMP Interpolate(D3DVALUE val, LPDIRECT3DRMOBJECT obj, D3DRMINTERPOLATIONOPTIONS opts) override {
        auto applyTo = [&](LPDIRECT3DRMOBJECT target) {
            auto* f = UnwrapAs<FrameImpl>(target, ObjKind::Frame);
            if (!f) return;
            if (!posKeys_.empty()) {
                D3DVECTOR p = EvalVec(posKeys_, val, opts);
                f->SetPosition(nullptr, p.x, p.y, p.z);
            }
            if (!rotKeys_.empty()) {
                D3DRMQUATERNION q = EvalQuat(rotKeys_, val, opts);
                f->SetQuaternion(nullptr, &q);
            }
            if (!colorKeys_.empty()) {
                D3DCOLOR c = EvalColor(colorKeys_, val, opts);
                f->SetColor(c);
            }
        };
        if (obj) applyTo(obj);
        else for (auto* o : attached_) applyTo(o);
        return D3DRM_OK;
    }

    // Minimal IDirect3DRMFrame2 recording proxy for SetPosition/SetOrientation/SetQuaternion/SetColor
    struct FrameRecProxy final : public IDirect3DRMFrame2 {
        FrameInterpolatorImpl* owner;
        explicit FrameRecProxy(FrameInterpolatorImpl* o) : owner(o) {}
        D3DRM_IMPL_OBJECT_METHODS(owner)
        STDMETHODIMP AddChild(LPDIRECT3DRMFRAME) override { return D3DRM_OK; }
        STDMETHODIMP AddLight(LPDIRECT3DRMLIGHT) override { return D3DRM_OK; }
        STDMETHODIMP AddMoveCallback(D3DRMFRAMEMOVECALLBACK, VOID*) override { return D3DRM_OK; }
        STDMETHODIMP AddTransform(D3DRMCOMBINETYPE, D3DRMMATRIX4D) override { return D3DRM_OK; }
        STDMETHODIMP AddTranslation(D3DRMCOMBINETYPE, D3DVALUE, D3DVALUE, D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP AddScale(D3DRMCOMBINETYPE, D3DVALUE, D3DVALUE, D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP AddRotation(D3DRMCOMBINETYPE, D3DVALUE, D3DVALUE, D3DVALUE, D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP AddVisual(LPDIRECT3DRMVISUAL) override { return D3DRM_OK; }
        STDMETHODIMP GetChildren(LPDIRECT3DRMFRAMEARRAY* o) override { return owner->proxyFrame_->GetChildren(o); }
        STDMETHODIMP_(D3DCOLOR) GetColor() override { return owner->proxyFrame_->GetColor(); }
        STDMETHODIMP GetLights(LPDIRECT3DRMLIGHTARRAY* o) override { return owner->proxyFrame_->GetLights(o); }
        STDMETHODIMP_(D3DRMMATERIALMODE) GetMaterialMode() override { return owner->proxyFrame_->GetMaterialMode(); }
        STDMETHODIMP GetParent(LPDIRECT3DRMFRAME* o) override { return owner->proxyFrame_->GetParent(o); }
        STDMETHODIMP GetPosition(LPDIRECT3DRMFRAME r, LPD3DVECTOR o) override { return owner->proxyFrame_->GetPosition(r, o); }
        STDMETHODIMP GetRotation(LPDIRECT3DRMFRAME r, LPD3DVECTOR a, LPD3DVALUE t) override { return owner->proxyFrame_->GetRotation(r, a, t); }
        STDMETHODIMP GetScene(LPDIRECT3DRMFRAME* o) override { return owner->proxyFrame_->GetScene(o); }
        STDMETHODIMP_(D3DRMSORTMODE) GetSortMode() override { return owner->proxyFrame_->GetSortMode(); }
        STDMETHODIMP GetTexture(LPDIRECT3DRMTEXTURE* o) override { return owner->proxyFrame_->GetTexture(o); }
        STDMETHODIMP GetTransform(D3DRMMATRIX4D o) override { return owner->proxyFrame_->GetTransform(o); }
        STDMETHODIMP GetVelocity(LPDIRECT3DRMFRAME r, LPD3DVECTOR o, BOOL w) override { return owner->proxyFrame_->GetVelocity(r, o, w); }
        STDMETHODIMP GetOrientation(LPDIRECT3DRMFRAME r, LPD3DVECTOR d, LPD3DVECTOR u) override { return owner->proxyFrame_->GetOrientation(r, d, u); }
        STDMETHODIMP GetVisuals(LPDIRECT3DRMVISUALARRAY* o) override { return owner->proxyFrame_->GetVisuals(o); }
        STDMETHODIMP GetTextureTopology(BOOL* u, BOOL* v) override { return owner->proxyFrame_->GetTextureTopology(u, v); }
        STDMETHODIMP InverseTransform(D3DVECTOR* d, D3DVECTOR* s) override { return owner->proxyFrame_->InverseTransform(d, s); }
        STDMETHODIMP Load(LPVOID, LPVOID, D3DRMLOADOPTIONS, D3DRMLOADTEXTURECALLBACK, LPVOID) override { return D3DRM_OK; }
        STDMETHODIMP LookAt(LPDIRECT3DRMFRAME, LPDIRECT3DRMFRAME, D3DRMFRAMECONSTRAINT) override { return D3DRM_OK; }
        STDMETHODIMP Move(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP DeleteChild(LPDIRECT3DRMFRAME) override { return D3DRM_OK; }
        STDMETHODIMP DeleteLight(LPDIRECT3DRMLIGHT) override { return D3DRM_OK; }
        STDMETHODIMP DeleteMoveCallback(D3DRMFRAMEMOVECALLBACK, VOID*) override { return D3DRM_OK; }
        STDMETHODIMP DeleteVisual(LPDIRECT3DRMVISUAL) override { return D3DRM_OK; }
        STDMETHODIMP_(D3DCOLOR) GetSceneBackground() override { return owner->proxyFrame_->GetSceneBackground(); }
        STDMETHODIMP GetSceneBackgroundDepth(LPDIRECTDRAWSURFACE* o) override { return owner->proxyFrame_->GetSceneBackgroundDepth(o); }
        STDMETHODIMP_(D3DCOLOR) GetSceneFogColor() override { return owner->proxyFrame_->GetSceneFogColor(); }
        STDMETHODIMP_(BOOL) GetSceneFogEnable() override { return owner->proxyFrame_->GetSceneFogEnable(); }
        STDMETHODIMP_(D3DRMFOGMODE) GetSceneFogMode() override { return owner->proxyFrame_->GetSceneFogMode(); }
        STDMETHODIMP GetSceneFogParams(D3DVALUE* s, D3DVALUE* e, D3DVALUE* d) override { return owner->proxyFrame_->GetSceneFogParams(s, e, d); }
        STDMETHODIMP SetSceneBackground(D3DCOLOR c) override { return owner->proxyFrame_->SetSceneBackground(c); }
        STDMETHODIMP SetSceneBackgroundRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return owner->proxyFrame_->SetSceneBackgroundRGB(r, g, b); }
        STDMETHODIMP SetSceneBackgroundDepth(LPDIRECTDRAWSURFACE s) override { return owner->proxyFrame_->SetSceneBackgroundDepth(s); }
        STDMETHODIMP SetSceneBackgroundImage(LPDIRECT3DRMTEXTURE t) override { return owner->proxyFrame_->SetSceneBackgroundImage(t); }
        STDMETHODIMP SetSceneFogEnable(BOOL e) override { return owner->proxyFrame_->SetSceneFogEnable(e); }
        STDMETHODIMP SetSceneFogColor(D3DCOLOR c) override { return owner->proxyFrame_->SetSceneFogColor(c); }
        STDMETHODIMP SetSceneFogMode(D3DRMFOGMODE m) override { return owner->proxyFrame_->SetSceneFogMode(m); }
        STDMETHODIMP SetSceneFogParams(D3DVALUE s, D3DVALUE e, D3DVALUE d) override { return owner->proxyFrame_->SetSceneFogParams(s, e, d); }
        STDMETHODIMP SetColor(D3DCOLOR c) override { owner->colorKeys_[owner->index_] = c; return owner->proxyFrame_->SetColor(c); }
        STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return SetColor(D3DRMCreateColorRGB(r, g, b)); }
        STDMETHODIMP_(D3DRMZBUFFERMODE) GetZbufferMode() override { return owner->proxyFrame_->GetZbufferMode(); }
        STDMETHODIMP SetMaterialMode(D3DRMMATERIALMODE m) override { return owner->proxyFrame_->SetMaterialMode(m); }
        STDMETHODIMP SetOrientation(LPDIRECT3DRMFRAME r, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) override {
            owner->proxyFrame_->SetOrientation(r, dx, dy, dz, ux, uy, uz);
            owner->rotKeys_[owner->index_] = MatrixToQuat(owner->proxyFrame_->local_);
            return D3DRM_OK;
        }
        STDMETHODIMP SetPosition(LPDIRECT3DRMFRAME r, D3DVALUE x, D3DVALUE y, D3DVALUE z) override {
            owner->proxyFrame_->SetPosition(r, x, y, z);
            owner->posKeys_[owner->index_] = { x, y, z };
            return D3DRM_OK;
        }
        STDMETHODIMP SetRotation(LPDIRECT3DRMFRAME r, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE t) override { return owner->proxyFrame_->SetRotation(r, x, y, z, t); }
        STDMETHODIMP SetSortMode(D3DRMSORTMODE m) override { return owner->proxyFrame_->SetSortMode(m); }
        STDMETHODIMP SetTexture(LPDIRECT3DRMTEXTURE t) override { return owner->proxyFrame_->SetTexture(t); }
        STDMETHODIMP SetTextureTopology(BOOL u, BOOL v) override { return owner->proxyFrame_->SetTextureTopology(u, v); }
        STDMETHODIMP SetVelocity(LPDIRECT3DRMFRAME r, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL w) override { return owner->proxyFrame_->SetVelocity(r, x, y, z, w); }
        STDMETHODIMP SetZbufferMode(D3DRMZBUFFERMODE m) override { return owner->proxyFrame_->SetZbufferMode(m); }
        STDMETHODIMP Transform(D3DVECTOR* d, D3DVECTOR* s) override { return owner->proxyFrame_->Transform(d, s); }
        STDMETHODIMP AddMoveCallback2(D3DRMFRAMEMOVECALLBACK, VOID*, DWORD) override { return D3DRM_OK; }
        STDMETHODIMP GetBox(LPD3DRMBOX b) override { return owner->proxyFrame_->GetBox(b); }
        STDMETHODIMP_(BOOL) GetBoxEnable() override { return owner->proxyFrame_->GetBoxEnable(); }
        STDMETHODIMP GetAxes(LPD3DVECTOR d, LPD3DVECTOR u) override { return owner->proxyFrame_->GetAxes(d, u); }
        STDMETHODIMP GetMaterial(LPDIRECT3DRMMATERIAL* m) override { return owner->proxyFrame_->GetMaterial(m); }
        STDMETHODIMP_(BOOL) GetInheritAxes() override { return owner->proxyFrame_->GetInheritAxes(); }
        STDMETHODIMP GetHierarchyBox(LPD3DRMBOX b) override { return owner->proxyFrame_->GetHierarchyBox(b); }
        STDMETHODIMP SetBox(LPD3DRMBOX b) override { return owner->proxyFrame_->SetBox(b); }
        STDMETHODIMP SetBoxEnable(BOOL e) override { return owner->proxyFrame_->SetBoxEnable(e); }
        STDMETHODIMP SetAxes(D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) override { return owner->proxyFrame_->SetAxes(dx, dy, dz, ux, uy, uz); }
        STDMETHODIMP SetInheritAxes(BOOL i) override { return owner->proxyFrame_->SetInheritAxes(i); }
        STDMETHODIMP SetMaterial(LPDIRECT3DRMMATERIAL m) override { return owner->proxyFrame_->SetMaterial(m); }
        STDMETHODIMP SetQuaternion(LPDIRECT3DRMFRAME r, D3DRMQUATERNION* q) override {
            if (q) owner->rotKeys_[owner->index_] = *q;
            return owner->proxyFrame_->SetQuaternion(r, q);
        }
        STDMETHODIMP RayPick(LPDIRECT3DRMFRAME r, LPD3DRMRAY ray, DWORD f, LPDIRECT3DRMPICKED2ARRAY* o) override { return owner->proxyFrame_->RayPick(r, ray, f, o); }
        STDMETHODIMP Save(LPCSTR, D3DRMXOFFORMAT, D3DRMSAVEOPTIONS) override { return E_NOTIMPL; }
    } frameProxy_{ this };

    static D3DVECTOR EvalVec(const std::map<float, D3DVECTOR>& m, float t, D3DRMINTERPOLATIONOPTIONS opts) {
        if (m.size() == 1) return m.begin()->second;
        float mn = m.begin()->first, mx = m.rbegin()->first;
        if ((opts & D3DRMINTERPOLATION_CLOSED) && mx > mn) t = mn + std::fmod(std::fmod(t - mn, mx - mn) + (mx - mn), mx - mn);
        if (t <= mn) return m.begin()->second;
        if (t >= mx) return m.rbegin()->second;
        auto hi = m.upper_bound(t);
        auto lo = std::prev(hi);
        float a = (t - lo->first) / std::max(1e-6f, hi->first - lo->first);
        return { lo->second.x + (hi->second.x - lo->second.x) * a, lo->second.y + (hi->second.y - lo->second.y) * a, lo->second.z + (hi->second.z - lo->second.z) * a };
    }
    static D3DRMQUATERNION EvalQuat(const std::map<float, D3DRMQUATERNION>& m, float t, D3DRMINTERPOLATIONOPTIONS opts) {
        if (m.size() == 1) return m.begin()->second;
        float mn = m.begin()->first, mx = m.rbegin()->first;
        if ((opts & D3DRMINTERPOLATION_CLOSED) && mx > mn) t = mn + std::fmod(std::fmod(t - mn, mx - mn) + (mx - mn), mx - mn);
        if (t <= mn) return m.begin()->second;
        if (t >= mx) return m.rbegin()->second;
        auto hi = m.upper_bound(t);
        auto lo = std::prev(hi);
        float a = (t - lo->first) / std::max(1e-6f, hi->first - lo->first);
        D3DRMQUATERNION q0 = lo->second, q1 = hi->second, out{};
        D3DRMQuaternionSlerp(&out, &q0, &q1, a);
        return out;
    }
    static D3DCOLOR EvalColor(const std::map<float, D3DCOLOR>& m, float t, D3DRMINTERPOLATIONOPTIONS opts) {
        if (m.size() == 1) return m.begin()->second;
        float mn = m.begin()->first, mx = m.rbegin()->first;
        if ((opts & D3DRMINTERPOLATION_CLOSED) && mx > mn) t = mn + std::fmod(std::fmod(t - mn, mx - mn) + (mx - mn), mx - mn);
        if (t <= mn) return m.begin()->second;
        if (t >= mx) return m.rbegin()->second;
        auto hi = m.upper_bound(t);
        auto lo = std::prev(hi);
        float a = (t - lo->first) / std::max(1e-6f, hi->first - lo->first);
        return D3DRMCreateColorRGBA(
            D3DRMColorGetRed(lo->second) + (D3DRMColorGetRed(hi->second) - D3DRMColorGetRed(lo->second)) * a,
            D3DRMColorGetGreen(lo->second) + (D3DRMColorGetGreen(hi->second) - D3DRMColorGetGreen(lo->second)) * a,
            D3DRMColorGetBlue(lo->second) + (D3DRMColorGetBlue(hi->second) - D3DRMColorGetBlue(lo->second)) * a,
            D3DRMColorGetAlpha(lo->second) + (D3DRMColorGetAlpha(hi->second) - D3DRMColorGetAlpha(lo->second)) * a);
    }

    FrameImpl* proxyFrame_ = nullptr;
    std::vector<LPDIRECT3DRMOBJECT> attached_;
    D3DVALUE index_ = 0.0f;
    std::map<float, D3DVECTOR> posKeys_;
    std::map<float, D3DRMQUATERNION> rotKeys_;
    std::map<float, D3DCOLOR> colorKeys_;
};

class LightInterpolatorImpl final : public ObjectBase, public IDirect3DRMInterpolator {
public:
    explicit LightInterpolatorImpl(Direct3DRMImpl* owner)
        : ObjectBase(owner, ObjKind::LightInterpolator, "LightInterpolator") {}
    ~LightInterpolatorImpl() override {
        for (auto* o : attached_) o->Release();
    }
    HRESULT BaseQueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == D3DRM_IID_InternalObjectBase) { *ppv = static_cast<ObjectBase*>(this); return S_OK; }
        if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMInterpolator) {
            *ppv = static_cast<IDirect3DRMInterpolator*>(this); BaseAddRef(); return S_OK;
        }
        if (riid == D3DRM_IID_IDirect3DRMObject2) { *ppv = AsObject2(); BaseAddRef(); return S_OK; }
        if (riid == D3DRM_IID_IDirect3DRMLight) { *ppv = &lightProxy_; BaseAddRef(); return S_OK; }
        return E_NOINTERFACE;
    }
    LPDIRECT3DRMOBJECT AsObject() override { return static_cast<IDirect3DRMInterpolator*>(this); }
    D3DRM_IMPL_OBJECT_METHODS(this)

    STDMETHODIMP AttachObject(LPDIRECT3DRMOBJECT obj) override {
        if (!obj) return D3DRMERR_BADOBJECT;
        if (std::find(attached_.begin(), attached_.end(), obj) == attached_.end()) { obj->AddRef(); attached_.push_back(obj); }
        return D3DRM_OK;
    }
    STDMETHODIMP GetAttachedObjects(LPDIRECT3DRMOBJECTARRAY* out) override {
        if (!out) return E_POINTER;
        auto* arr = new ArrayImpl<IDirect3DRMObjectArray, LPDIRECT3DRMOBJECT, D3DRM_IID_IDirect3DRMObjectArray>();
        for (auto* o : attached_) arr->PushAddRef(o);
        *out = arr;
        return D3DRM_OK;
    }
    STDMETHODIMP DetachObject(LPDIRECT3DRMOBJECT obj) override {
        auto it = std::find(attached_.begin(), attached_.end(), obj);
        if (it == attached_.end()) return D3DRMERR_NOTFOUND;
        (*it)->Release();
        attached_.erase(it);
        return D3DRM_OK;
    }
    STDMETHODIMP SetIndex(D3DVALUE idx) override { index_ = idx; return D3DRM_OK; }
    STDMETHODIMP_(D3DVALUE) GetIndex() override { return index_; }
    STDMETHODIMP Interpolate(D3DVALUE val, LPDIRECT3DRMOBJECT obj, D3DRMINTERPOLATIONOPTIONS opts) override {
        auto applyTo = [&](LPDIRECT3DRMOBJECT target) {
            auto* l = UnwrapAs<LightImpl>(target, ObjKind::Light);
            if (!l || colorKeys_.empty()) return;
            l->SetColor(FrameInterpolatorImpl::EvalColor(colorKeys_, val, opts));
        };
        if (obj) applyTo(obj);
        else for (auto* o : attached_) applyTo(o);
        return D3DRM_OK;
    }

    struct LightRecProxy final : public IDirect3DRMLight {
        LightInterpolatorImpl* owner;
        explicit LightRecProxy(LightInterpolatorImpl* o) : owner(o) {}
        D3DRM_IMPL_OBJECT_METHODS(owner)
        STDMETHODIMP SetType(D3DRMLIGHTTYPE) override { return D3DRM_OK; }
        STDMETHODIMP SetColor(D3DCOLOR c) override { owner->colorKeys_[owner->index_] = c; return D3DRM_OK; }
        STDMETHODIMP SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) override { return SetColor(D3DRMCreateColorRGB(r, g, b)); }
        STDMETHODIMP SetRange(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP SetUmbra(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP SetPenumbra(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP SetConstantAttenuation(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP SetLinearAttenuation(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP SetQuadraticAttenuation(D3DVALUE) override { return D3DRM_OK; }
        STDMETHODIMP_(D3DVALUE) GetRange() override { return 1e6f; }
        STDMETHODIMP_(D3DVALUE) GetUmbra() override { return 0.5f; }
        STDMETHODIMP_(D3DVALUE) GetPenumbra() override { return 0.8f; }
        STDMETHODIMP_(D3DVALUE) GetConstantAttenuation() override { return 1.0f; }
        STDMETHODIMP_(D3DVALUE) GetLinearAttenuation() override { return 0.0f; }
        STDMETHODIMP_(D3DVALUE) GetQuadraticAttenuation() override { return 0.0f; }
        STDMETHODIMP_(D3DCOLOR) GetColor() override { return 0xFFFFFFFFu; }
        STDMETHODIMP_(D3DRMLIGHTTYPE) GetType() override { return D3DRMLIGHT_POINT; }
        STDMETHODIMP SetEnableFrame(LPDIRECT3DRMFRAME) override { return D3DRM_OK; }
        STDMETHODIMP GetEnableFrame(LPDIRECT3DRMFRAME* o) override { if (o) *o = nullptr; return D3DRM_OK; }
    } lightProxy_{ this };

    std::vector<LPDIRECT3DRMOBJECT> attached_;
    D3DVALUE index_ = 0.0f;
    std::map<float, D3DCOLOR> colorKeys_;
};

HRESULT CreateFrameInterpolator(Direct3DRMImpl* owner, REFIID riid, void** ppv) {
    auto* interp = new FrameInterpolatorImpl(owner);
    HRESULT hr = interp->BaseQueryInterface(riid, ppv);
    interp->BaseRelease();
    return hr;
}

HRESULT CreateLightInterpolator(Direct3DRMImpl* owner, REFIID riid, void** ppv) {
    auto* interp = new LightInterpolatorImpl(owner);
    HRESULT hr = interp->BaseQueryInterface(riid, ppv);
    interp->BaseRelease();
    return hr;
}

// =============================================================================
// Direct3DRMImpl
// =============================================================================
Direct3DRMImpl::Direct3DRMImpl() = default;

Direct3DRMImpl::~Direct3DRMImpl() {
    SceneLock lock;
    for (auto* o : objects_) o->ClearOwner();
    objects_.clear();
    devices_.clear();
}

void Direct3DRMImpl::RegisterObject(ObjectBase* obj) {
    SceneLock lock;
    objects_.push_back(obj);
}

void Direct3DRMImpl::UnregisterObject(ObjectBase* obj) {
    SceneLock lock;
    auto it = std::find(objects_.begin(), objects_.end(), obj);
    if (it != objects_.end()) objects_.erase(it);
}

void Direct3DRMImpl::RegisterDevice(DeviceImpl* dev) {
    SceneLock lock;
    devices_.push_back(dev);
}

void Direct3DRMImpl::UnregisterDevice(DeviceImpl* dev) {
    SceneLock lock;
    auto it = std::find(devices_.begin(), devices_.end(), dev);
    if (it != devices_.end()) devices_.erase(it);
}

FrameImpl* Direct3DRMImpl::FindFrameByName(const char* name) {
    if (!name || !name[0]) return nullptr;
    SceneLock lock;
    for (auto* o : objects_) {
        if (o->Kind() == ObjKind::Frame && StrIEq(o->Name().c_str(), name)) {
            return static_cast<FrameImpl*>(o);
        }
    }
    return nullptr;
}

HRESULT Direct3DRMImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRM) {
        *ppv = static_cast<IDirect3DRM*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRM2) {
        *ppv = &rm2_;
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRM3) {
        *ppv = &rm3_;
        BaseAddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP Direct3DRMImpl::CreateObject(REFCLSID rclsid, LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppv) {
    SceneLock lock;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!ppv) return E_POINTER;
    *ppv = nullptr;

    if (rclsid == D3DRM_CLSID_CDirect3DRM) return BaseQueryInterface(riid, ppv);
    if (rclsid == D3DRM_CLSID_CDirect3DRMFrame) {
        auto* o = new FrameImpl(this, nullptr);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMMesh) {
        auto* o = new MeshImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMMeshBuilder) {
        auto* o = new MeshBuilderImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMProgressiveMesh) {
        auto* o = new ProgressiveMeshImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMFace) {
        auto* o = new FaceImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMLight) {
        auto* o = new LightImpl(this, D3DRMLIGHT_AMBIENT, 0xFFFFFFFFu);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMTexture) {
        auto* o = new TextureImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMMaterial) {
        auto* o = new MaterialImpl(this, 0.0f);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMAnimation) {
        auto* o = new AnimationImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMAnimationSet) {
        auto* o = new AnimationSetImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMDevice) {
        auto* o = new DeviceImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMViewport) {
        auto* o = new ViewportImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMShadow) {
        auto* o = new ShadowImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMWrap) {
        auto* o = new WrapImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMUserVisual) {
        auto* o = new UserVisualImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMClippedVisual) {
        auto* o = new ClippedVisualImpl(this);
        HRESULT hr = o->BaseQueryInterface(riid, ppv);
        o->BaseRelease();
        return hr;
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMFrameInterpolator ||
        rclsid == D3DRM_CLSID_CDirect3DRMMeshInterpolator ||
        rclsid == D3DRM_CLSID_CDirect3DRMMaterialInterpolator ||
        rclsid == D3DRM_CLSID_CDirect3DRMTextureInterpolator ||
        rclsid == D3DRM_CLSID_CDirect3DRMViewportInterpolator) {
        return CreateFrameInterpolator(this, riid, ppv);
    }
    if (rclsid == D3DRM_CLSID_CDirect3DRMLightInterpolator) {
        return CreateLightInterpolator(this, riid, ppv);
    }
    return D3DRMERR_BADTYPE;
}

STDMETHODIMP Direct3DRMImpl::CreateFrame(LPDIRECT3DRMFRAME parent, LPDIRECT3DRMFRAME* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* pf = UnwrapAs<FrameImpl>(parent, ObjKind::Frame);
    auto* f = new FrameImpl(this, pf);
    *out = f->AsFrame1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateMesh(LPDIRECT3DRMMESH* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new MeshImpl(this);
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateMeshBuilder(LPDIRECT3DRMMESHBUILDER* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* mb = new MeshBuilderImpl(this);
    *out = mb->AsMB1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateFace(LPDIRECT3DRMFACE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new FaceImpl(this, nullptr);
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateAnimation(LPDIRECT3DRMANIMATION* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* a = new AnimationImpl(this);
    *out = a->AsAnim1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateAnimationSet(LPDIRECT3DRMANIMATIONSET* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* s = new AnimationSetImpl(this);
    *out = s->AsSet1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateTexture(LPD3DRMIMAGE img, LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(this);
    t->SetColors(defaultTexColors_);
    t->SetShades(defaultTexShades_);
    if (img) {
        HRESULT hr = t->InitFromImage(img);
        if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    }
    *out = t->AsTexture1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateLight(D3DRMLIGHTTYPE type, D3DCOLOR color, LPDIRECT3DRMLIGHT* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new LightImpl(this, type, color);
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateLightRGB(D3DRMLIGHTTYPE type, D3DVALUE r, D3DVALUE g, D3DVALUE b, LPDIRECT3DRMLIGHT* out) {
    SceneLock lock;
    return CreateLight(type, D3DRMCreateColorRGB(r, g, b), out);
}

STDMETHODIMP Direct3DRMImpl::CreateMaterial(D3DVALUE power, LPDIRECT3DRMMATERIAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* m = new MaterialImpl(this, power);
    *out = m->AsMaterial1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateDevice(DWORD w, DWORD h, LPDIRECT3DRMDEVICE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(this);
    HRESULT hr = d->Init(w, h);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateDeviceFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, LPDIRECT3DRMDEVICE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(this);
    HRESULT hr = d->InitFromSurface(g, dd, s);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateDeviceFromD3D(LPDIRECT3D d3d, LPDIRECT3DDEVICE dev, LPDIRECT3DRMDEVICE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(this);
    HRESULT hr = d->InitFromD3D(d3d, dev);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateDeviceFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h, LPDIRECT3DRMDEVICE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(this);
    HRESULT hr = d->InitFromClipper(c, g, w, h);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateTextureFromSurface(LPDIRECTDRAWSURFACE s, LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(this);
    HRESULT hr = t->InitFromSurface(s);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t->AsTexture1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateShadow(LPDIRECT3DRMVISUAL v, LPDIRECT3DRMLIGHT l, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMVISUAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* sh = new ShadowImpl(this);
    sh->Init(v, l, px, py, pz, nx, ny, nz);
    *out = sh;
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateViewport(LPDIRECT3DRMDEVICE dev, LPDIRECT3DRMFRAME cam, DWORD x, DWORD y, DWORD w, DWORD h, LPDIRECT3DRMVIEWPORT* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* vp = new ViewportImpl(this);
    HRESULT hr = vp->Init(dev, cam, x, y, w, h);
    if (FAILED(hr)) { vp->BaseRelease(); *out = nullptr; return hr; }
    *out = vp->AsVP1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateWrap(D3DRMWRAPTYPE type, LPDIRECT3DRMFRAME ref, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* w = new WrapImpl(this);
    w->Init(type, ref, ox, oy, oz, dx, dy, dz, ux, uy, uz, ou, ov, su, sv);
    *out = w;
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::CreateUserVisual(D3DRMUSERVISUALCALLBACK fn, LPVOID arg, LPDIRECT3DRMUSERVISUAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* uv = new UserVisualImpl(this);
    uv->Init(fn, arg);
    *out = uv;
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::LoadTexture(const char* filename, LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(this);
    HRESULT hr = t->InitFromFile(filename);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t->AsTexture1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::LoadTextureFromResource(HRSRC rs, LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(this);
    HRESULT hr = t->InitFromResource(rs);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t->AsTexture1();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::SetSearchPath(LPCSTR path) {
    SceneLock lock;
    searchPath_ = path ? path : "";
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::AddSearchPath(LPCSTR path) {
    SceneLock lock;
    if (!path || !path[0]) return D3DRM_OK;
    if (!searchPath_.empty()) searchPath_.push_back(';');
    searchPath_ += path;
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::GetSearchPath(DWORD* size_return, LPSTR path_return) {
    SceneLock lock;
    if (!size_return) return E_POINTER;
    DWORD needed = static_cast<DWORD>(searchPath_.size() + 1);
    if (!path_return) {
        *size_return = needed;
        return D3DRM_OK;
    }
    if (*size_return < needed) {
        *size_return = needed;
        return D3DRMERR_BADVALUE;
    }
    std::memcpy(path_return, searchPath_.c_str(), needed);
    *size_return = needed;
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::GetDevices(LPDIRECT3DRMDEVICEARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMDeviceArray, LPDIRECT3DRMDEVICE, D3DRM_IID_IDirect3DRMDeviceArray>();
    for (auto* d : devices_) arr->PushAddRef(d->AsDevice1());
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::GetNamedObject(const char* name, LPDIRECT3DRMOBJECT* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!name || !name[0]) return D3DRMERR_NOTFOUND;
    for (auto* o : objects_) {
        if (StrIEq(o->Name().c_str(), name)) {
            LPDIRECT3DRMOBJECT obj = o->AsObject();
            obj->AddRef();
            *out = obj;
            return D3DRM_OK;
        }
    }
    return D3DRMERR_NOTFOUND;
}

STDMETHODIMP Direct3DRMImpl::EnumerateObjects(D3DRMOBJECTCALLBACK cb, LPVOID arg) {
    SceneLock lock;
    if (!cb) return D3DRMERR_BADVALUE;
    std::vector<ObjectBase*> snapshot = objects_;
    for (auto* o : snapshot) o->BaseAddRef();
    for (auto* o : snapshot) {
        // D3DRM spec & V-Worlds vwgcacho.cpp: caller receives an AddRef'd reference and calls Release()!
        LPDIRECT3DRMOBJECT obj = o->AsObject();
        obj->AddRef();
        cb(obj, arg);
    }
    for (auto* o : snapshot) o->BaseRelease();
    return D3DRM_OK;
}

STDMETHODIMP Direct3DRMImpl::Load(LPVOID src, LPVOID objId, LPIID* iids, DWORD iidCount, D3DRMLOADOPTIONS flags, D3DRMLOADCALLBACK loadCb, LPVOID loadArg, D3DRMLOADTEXTURECALLBACK texCb, LPVOID texArg, LPDIRECT3DRMFRAME parent) {
    auto* pf = UnwrapAs<FrameImpl>(parent, ObjKind::Frame);
    return LoadXFile(this, src, objId, iids, iidCount, flags, loadCb, loadArg, texCb, texArg, pf);
}

STDMETHODIMP Direct3DRMImpl::Tick(D3DVALUE delta) {
    SceneLock lock;
    // Move all root frames and update all devices (matching D3DRM::Tick)
    std::vector<FrameImpl*> roots;
    std::vector<DeviceImpl*> devs;
    for (auto* o : objects_) {
        if (o->Kind() == ObjKind::Frame) {
            auto* f = static_cast<FrameImpl*>(o);
            if (!f->parent_) {
                f->BaseAddRef();
                roots.push_back(f);
            }
        }
    }
    devs = devices_;
    for (auto* d : devs) d->BaseAddRef();
    for (auto* f : roots) {
        f->Move(delta);
        f->BaseRelease();
    }
    for (auto* d : devs) {
        for (auto* vp : d->viewports_) {
            if (vp->lastScene_) {
                vp->Clear();
                vp->Render(vp->lastScene_->AsFrame1());
            }
        }
        d->Update();
        d->BaseRelease();
    }
    return D3DRM_OK;
}

// RM2Shim forwarding
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateFrame(LPDIRECT3DRMFRAME p, LPDIRECT3DRMFRAME2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* pf = UnwrapAs<FrameImpl>(p, ObjKind::Frame);
    auto* f = new FrameImpl(self, pf);
    *out = f->AsFrame2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateMeshBuilder(LPDIRECT3DRMMESHBUILDER2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new MeshBuilderImpl(self);
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateTexture(LPD3DRMIMAGE i, LPDIRECT3DRMTEXTURE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    if (i) {
        HRESULT hr = t->InitFromImage(i);
        if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    }
    *out = t;
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateDevice(DWORD w, DWORD h, LPDIRECT3DRMDEVICE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->Init(w, h);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateDeviceFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, LPDIRECT3DRMDEVICE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->InitFromSurface(g, dd, s);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateDeviceFromD3D(LPDIRECT3D2 dd, LPDIRECT3DDEVICE2 dev, LPDIRECT3DRMDEVICE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->InitFromD3D2(dd, dev);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateDeviceFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h, LPDIRECT3DRMDEVICE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->InitFromClipper(c, g, w, h);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateTextureFromSurface(LPDIRECTDRAWSURFACE s, LPDIRECT3DRMTEXTURE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    HRESULT hr = t->InitFromSurface(s);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t;
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::LoadTexture(const char* f, LPDIRECT3DRMTEXTURE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    HRESULT hr = t->InitFromFile(f);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t;
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::LoadTextureFromResource(HMODULE m, LPCTSTR n, LPCTSTR ty, LPDIRECT3DRMTEXTURE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    HRESULT hr = t->InitFromResource2(m, n, ty);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t;
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM2Shim::CreateProgressiveMesh(LPDIRECT3DRMPROGRESSIVEMESH* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new ProgressiveMeshImpl(self);
    return D3DRM_OK;
}

// RM3Shim forwarding
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateFrame(LPDIRECT3DRMFRAME3 p, LPDIRECT3DRMFRAME3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* pf = UnwrapAs<FrameImpl>(p, ObjKind::Frame);
    auto* f = new FrameImpl(self, pf);
    *out = f->AsFrame3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateMeshBuilder(LPDIRECT3DRMMESHBUILDER3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* mb = new MeshBuilderImpl(self);
    *out = mb->AsMB3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateFace(LPDIRECT3DRMFACE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* f = new FaceImpl(self, nullptr);
    *out = f->AsFace2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateAnimation(LPDIRECT3DRMANIMATION2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* a = new AnimationImpl(self);
    *out = a->AsAnim2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateAnimationSet(LPDIRECT3DRMANIMATIONSET2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* s = new AnimationSetImpl(self);
    *out = s->AsSet2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateTexture(LPD3DRMIMAGE i, LPDIRECT3DRMTEXTURE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    if (i) {
        HRESULT hr = t->InitFromImage(i);
        if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    }
    *out = t->AsTexture3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateMaterial(D3DVALUE p, LPDIRECT3DRMMATERIAL2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new MaterialImpl(self, p);
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateDevice(DWORD w, DWORD h, LPDIRECT3DRMDEVICE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->Init(w, h);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateDeviceFromSurface(LPGUID g, LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE s, DWORD, LPDIRECT3DRMDEVICE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->InitFromSurface(g, dd, s);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateDeviceFromD3D(LPDIRECT3D2 dd, LPDIRECT3DDEVICE2 dev, LPDIRECT3DRMDEVICE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->InitFromD3D2(dd, dev);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateDeviceFromClipper(LPDIRECTDRAWCLIPPER c, LPGUID g, int w, int h, LPDIRECT3DRMDEVICE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* d = new DeviceImpl(self);
    HRESULT hr = d->InitFromClipper(c, g, w, h);
    if (FAILED(hr)) { d->BaseRelease(); *out = nullptr; return hr; }
    *out = d->AsDevice3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateTextureFromSurface(LPDIRECTDRAWSURFACE s, LPDIRECT3DRMTEXTURE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    HRESULT hr = t->InitFromSurface(s);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t->AsTexture3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateShadow(LPUNKNOWN v, LPDIRECT3DRMLIGHT l, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMSHADOW2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* sh = new ShadowImpl(self);
    sh->Init(v, l, px, py, pz, nx, ny, nz);
    *out = sh;
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateViewport(LPDIRECT3DRMDEVICE3 d, LPDIRECT3DRMFRAME3 c, DWORD x, DWORD y, DWORD w, DWORD h, LPDIRECT3DRMVIEWPORT2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* vp = new ViewportImpl(self);
    HRESULT hr = vp->AsVP2()->Init(d, c, x, y, w, h);
    if (FAILED(hr)) { vp->BaseRelease(); *out = nullptr; return hr; }
    *out = vp->AsVP2();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateWrap(D3DRMWRAPTYPE t, LPDIRECT3DRMFRAME3 r, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP* out) {
    SceneLock lock;
    auto* rf = UnwrapAs<FrameImpl>(r, ObjKind::Frame);
    return self->CreateWrap(t, rf ? rf->AsFrame1() : nullptr, ox, oy, oz, dx, dy, dz, ux, uy, uz, ou, ov, su, sv, out);
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::LoadTexture(const char* f, LPDIRECT3DRMTEXTURE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    HRESULT hr = t->InitFromFile(f);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t->AsTexture3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::LoadTextureFromResource(HMODULE m, LPCTSTR n, LPCTSTR ty, LPDIRECT3DRMTEXTURE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* t = new TextureImpl(self);
    HRESULT hr = t->InitFromResource2(m, n, ty);
    if (FAILED(hr)) { t->BaseRelease(); *out = nullptr; return hr; }
    *out = t->AsTexture3();
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::Load(LPVOID s, LPVOID id, LPIID* iids, DWORD n, D3DRMLOADOPTIONS fl, D3DRMLOADCALLBACK lc, LPVOID la, D3DRMLOADTEXTURE3CALLBACK tc3, LPVOID ta, LPDIRECT3DRMFRAME3 p) {
    auto* pf = UnwrapAs<FrameImpl>(p, ObjKind::Frame);
    struct Bridge { D3DRMLOADTEXTURE3CALLBACK cb3; LPVOID arg; } br{ tc3, ta };
    auto thunk = [](char* texName, void* a, LPDIRECT3DRMTEXTURE* out) -> HRESULT {
        auto* b = static_cast<Bridge*>(a);
        if (!b->cb3) return D3DRMERR_NOTFOUND;
        LPDIRECT3DRMTEXTURE3 t3 = nullptr;
        HRESULT hr = b->cb3(texName, b->arg, &t3);
        if (SUCCEEDED(hr) && t3) {
            if (auto* ti = UnwrapAs<TextureImpl>(t3, ObjKind::Texture)) {
                *out = ti->AsTexture1();
                ti->BaseAddRef();
            }
            t3->Release();
        }
        return hr;
    };
    return LoadXFile(self, s, id, iids, n, fl, lc, la, tc3 ? +thunk : nullptr, tc3 ? &br : nullptr, pf);
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateProgressiveMesh(LPDIRECT3DRMPROGRESSIVEMESH* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = new ProgressiveMeshImpl(self);
    return D3DRM_OK;
}
STDMETHODIMP Direct3DRMImpl::RM3Shim::CreateClippedVisual(LPDIRECT3DRMVISUAL v, LPDIRECT3DRMCLIPPEDVISUAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* cv = new ClippedVisualImpl(self);
    cv->Init(v);
    *out = cv;
    return D3DRM_OK;
}

} // namespace d3drm
