#include "d3drm_internal.h"
#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace d3drm {

namespace {

// Möller-Trumbore ray-triangle intersection (both sides)
bool RayTriangleHit(
    const D3DVECTOR& orig,
    const D3DVECTOR& dir,
    const D3DVECTOR& v0,
    const D3DVECTOR& v1,
    const D3DVECTOR& v2,
    float front, // 1: only from the front, -1: the same for a mirrored thing, 0: from both sides
    float& outT)
{
    constexpr float kEps = 1e-6f;
    D3DVECTOR e1{ v1.x - v0.x, v1.y - v0.y, v1.z - v0.z };
    D3DVECTOR e2{ v2.x - v0.x, v2.y - v0.y, v2.z - v0.z };
    D3DVECTOR h{};
    D3DRMVectorCrossProduct(&h, const_cast<D3DVECTOR*>(&dir), &e2);
    float a = D3DRMVectorDotProduct(&e1, &h);
    if (std::fabs(a) < kEps || a * front < 0.0f) return false;
    float f = 1.0f / a;
    D3DVECTOR s{ orig.x - v0.x, orig.y - v0.y, orig.z - v0.z };
    float u = f * D3DRMVectorDotProduct(&s, &h);
    if (u < -kEps || u > 1.0f + kEps) return false;
    D3DVECTOR q{};
    D3DRMVectorCrossProduct(&q, &s, &e1);
    float v = f * D3DRMVectorDotProduct(const_cast<D3DVECTOR*>(&dir), &q);
    if (v < -kEps || u + v > 1.0f + kEps) return false;
    float t = f * D3DRMVectorDotProduct(&e2, &q);
    if (t > kEps) {
        outT = t;
        return true;
    }
    return false;
}

bool RayAABBHit(const D3DVECTOR& orig, const D3DVECTOR& dir, const D3DRMBOX& box, float& outMinT) {
    float tmin = 0.0f;
    float tmax = std::numeric_limits<float>::max();
    const float o[3] = { orig.x, orig.y, orig.z };
    const float d[3] = { dir.x, dir.y, dir.z };
    const float bmin[3] = { box.min.x, box.min.y, box.min.z };
    const float bmax[3] = { box.max.x, box.max.y, box.max.z };
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-8f) {
            if (o[i] < bmin[i] || o[i] > bmax[i]) return false;
        } else {
            float inv = 1.0f / d[i];
            float t1 = (bmin[i] - o[i]) * inv;
            float t2 = (bmax[i] - o[i]) * inv;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    outMinT = tmin;
    return true;
}

bool RayHitBatches(
    const std::vector<RenderBatch>& batches,
    const D3DVECTOR& localOrig,
    const D3DVECTOR& localDir,
    float front,
    float& bestLocalT,
    D3DVECTOR& bestLocalPos,
    D3DVECTOR& bestLocalNormal,
    DWORD& bestFaceIdx)
{
    bool hit = false;
    bestLocalT = std::numeric_limits<float>::max();
    DWORD faceCounter = 0;
    for (const auto& b : batches) {
        for (size_t i = 0; i + 2 < b.indices.size(); i += 3, ++faceCounter) {
            uint32_t i0 = b.indices[i];
            uint32_t i1 = b.indices[i + 1];
            uint32_t i2 = b.indices[i + 2];
            if (i0 >= b.vertices.size() || i1 >= b.vertices.size() || i2 >= b.vertices.size()) continue;
            float t = 0.0f;
            if (RayTriangleHit(localOrig, localDir, b.vertices[i0].pos, b.vertices[i1].pos, b.vertices[i2].pos, front, t)) {
                if (t < bestLocalT) {
                    hit = true;
                    bestLocalT = t;
                    bestLocalPos = {
                        localOrig.x + localDir.x * t,
                        localOrig.y + localDir.y * t,
                        localOrig.z + localDir.z * t
                    };
                    bestLocalNormal = b.vertices[i0].normal;
                    bestFaceIdx = faceCounter;
                }
            }
        }
    }
    return hit;
}

void CollectLightsRecursive(FrameImpl* frame, const Mat4& parentWorld, std::vector<RenderSceneLight>& out) {
    if (!frame) return;
    Mat4 world = Mat4::Mul(frame->local_, parentWorld);
    for (auto* l : frame->lights_) {
        RenderSceneLight rl{};
        rl.type = l->type_;
        rl.r = D3DRMColorGetRed(l->color_);
        rl.g = D3DRMColorGetGreen(l->color_);
        rl.b = D3DRMColorGetBlue(l->color_);
        rl.pos = { world.m[3][0], world.m[3][1], world.m[3][2] };
        rl.dir = { world.m[2][0], world.m[2][1], world.m[2][2] };
        if (!D3DRMVectorNormalize(&rl.dir)) rl.dir = { 0, 0, 1 };
        rl.range = l->range_;
        rl.constAtten = l->constAtten_;
        rl.linAtten = l->linAtten_;
        rl.quadAtten = l->quadAtten_;
        rl.cosHalfUmbra = std::cos(l->umbra_ * 0.5f);
        rl.cosHalfPenumbra = std::cos(l->penumbra_ * 0.5f);
        out.push_back(rl);
    }
    for (auto* ch : frame->children_) {
        CollectLightsRecursive(ch, world, out);
    }
}

#if defined(_WIN32)
inline uint32_t PackBitfieldChannel(uint8_t val, uint32_t mask) {
    if (mask == 0) return 0;
    unsigned shift = 0;
    uint32_t m = mask;
    while ((m & 1u) == 0u) { m >>= 1; ++shift; }
    return ((static_cast<uint32_t>(val) * m + 127u) / 255u) << shift;
}
#endif

} // namespace

HRESULT RayPickHierarchy(
    FrameImpl* root,
    const D3DVECTOR& worldOrig,
    const D3DVECTOR& worldDir,
    DWORD flags,
    bool frontOnly,
    std::vector<PickEntry>& out)
{
    if (!root) return D3DRM_OK;
    std::vector<FrameImpl*> path;

    auto walk = [&](auto&& self, FrameImpl* frame, const Mat4& parentWorld) -> void {
        if (!frame) return;
        if ((frame->traversalFlags_ & D3DRMFRAME_PICKENABLE) == 0) return;

        Mat4 world = Mat4::Mul(frame->local_, parentWorld);
        path.push_back(frame);

        if (!frame->visuals_.empty()) {
            Mat4 invWorld;
            if (world.Invert(invWorld)) {
                D3DVECTOR ax{ world.m[0][0], world.m[0][1], world.m[0][2] };
                D3DVECTOR ay{ world.m[1][0], world.m[1][1], world.m[1][2] };
                D3DVECTOR az{ world.m[2][0], world.m[2][1], world.m[2][2] };
                D3DVECTOR across{};
                D3DRMVectorCrossProduct(&across, &ax, &ay);
                const bool mirrored = D3DRMVectorDotProduct(&across, &az) < 0.0f;
                const float front = !frontOnly ? 0.0f : (mirrored ? -1.0f : 1.0f);

                D3DVECTOR localOrig = invWorld.TransformPoint(worldOrig);
                D3DVECTOR localDir = invWorld.TransformDir(worldDir);
                float dirLen = D3DRMVectorModulus(&localDir);
                if (dirLen > 1e-8f) {
                    localDir.x /= dirLen;
                    localDir.y /= dirLen;
                    localDir.z /= dirLen;

                    for (auto* vis : frame->visuals_) {
                        ObjectBase* ob = UnwrapObject(vis);
                        if (!ob) continue;

                        bool hit = false;
                        float localT = 0.0f;
                        D3DVECTOR localPos{}, localNorm{ 0, 1, 0 };
                        DWORD faceIdx = 0;

                        if (flags & 0x01u /* D3DRMRAYPICK_ONLYBOUNDINGBOXES */) {
                            D3DRMBOX box{};
                            if (ob->Kind() == ObjKind::MeshBuilder) static_cast<MeshBuilderImpl*>(ob)->GetBox(&box);
                            else if (ob->Kind() == ObjKind::Mesh) static_cast<MeshImpl*>(ob)->GetBox(&box);
                            else if (ob->Kind() == ObjKind::ProgressiveMesh) static_cast<ProgressiveMeshImpl*>(ob)->GetBox(&box);
                            else continue;
                            if (RayAABBHit(localOrig, localDir, box, localT)) {
                                hit = true;
                                localPos = { localOrig.x + localDir.x * localT, localOrig.y + localDir.y * localT, localOrig.z + localDir.z * localT };
                            }
                        } else {
                            std::vector<RenderBatch> batches;
                            if (ob->Kind() == ObjKind::MeshBuilder) {
                                auto* mb = static_cast<MeshBuilderImpl*>(ob);
                                D3DRMBOX box{};
                                mb->GetBox(&box);
                                float dummyT = 0.0f;
                                if (RayAABBHit(localOrig, localDir, box, dummyT)) {
                                    mb->BuildRenderBatches(batches, frame->color_, frame->texture_, frame->material_, frame->materialMode_, true);
                                }
                            } else if (ob->Kind() == ObjKind::Mesh) {
                                auto* m = static_cast<MeshImpl*>(ob);
                                D3DRMBOX box{};
                                m->GetBox(&box);
                                float dummyT = 0.0f;
                                if (RayAABBHit(localOrig, localDir, box, dummyT)) {
                                    m->BuildRenderBatches(batches, frame->color_, frame->texture_, frame->material_, frame->materialMode_, true);
                                }
                            } else if (ob->Kind() == ObjKind::ProgressiveMesh) {
                                auto* pm = static_cast<ProgressiveMeshImpl*>(ob);
                                if (pm->backing_) {
                                    D3DRMBOX box{};
                                    pm->GetBox(&box);
                                    float dummyT = 0.0f;
                                    if (RayAABBHit(localOrig, localDir, box, dummyT)) {
                                        pm->backing_->BuildRenderBatches(batches, frame->color_, frame->texture_, frame->material_, frame->materialMode_, true);
                                    }
                                }
                            }
                            if (!batches.empty()) {
                                hit = RayHitBatches(batches, localOrig, localDir, front, localT, localPos, localNorm, faceIdx);
                            }
                        }

                        if (hit) {
                            D3DVECTOR worldHit = world.TransformPoint(localPos);
                            D3DVECTOR delta{ worldHit.x - worldOrig.x, worldHit.y - worldOrig.y, worldHit.z - worldOrig.z };
                            float dist = D3DRMVectorModulus(&delta);

                            PickEntry pe{};
                            pe.visual = vis;
                            pe.visual->AddRef();
                            pe.framePath = path;
                            for (auto* pf : pe.framePath) pf->BaseAddRef();
                            pe.distance = dist;
                            pe.desc.ulFaceIdx = faceIdx;
                            pe.desc.lGroupIdx = 0;
                            pe.desc.dvPosition = localPos;
                            pe.desc.tu = 0.0f;
                            pe.desc.tv = 0.0f;
                            pe.desc.dvNormal = localNorm;
                            pe.desc.dcColor = frame->color_;
                            out.push_back(std::move(pe));
                        }
                    }
                }
            }
        }

        for (auto* ch : frame->children_) {
            self(self, ch, world);
        }
        path.pop_back();
    };

    Mat4 rootParent = root->parent_ ? root->parent_->GetWorldMatrix() : Mat4::Identity();
    walk(walk, root, rootParent);

    std::sort(out.begin(), out.end(), [](const PickEntry& a, const PickEntry& b) {
        return a.distance < b.distance;
    });
    return D3DRM_OK;
}

// =============================================================================
// DeviceImpl
// =============================================================================
DeviceImpl::DeviceImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::Device, "Device") {
    backend_ = CreateBestRenderBackend();
    if (owner_) owner_->RegisterDevice(this);
}

DeviceImpl::~DeviceImpl() {
    if (owner_) owner_->UnregisterDevice(this);
    for (auto* vp : viewports_) {
        if (vp) vp->device_ = nullptr;
    }
    viewports_.clear();
#if defined(_WIN32)
    if (clipper_) { clipper_->Release(); clipper_ = nullptr; }
    if (surface_) { surface_->Release(); surface_ = nullptr; }
#endif
}

HRESULT DeviceImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMDevice || riid == D3DRM_IID_IDirect3DRMDevice2) {
        *ppv = static_cast<IDirect3DRMDevice2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMDevice3) {
        *ppv = AsDevice3();
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMWinDevice) {
        *ppv = AsWinDevice();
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

void DeviceImpl::ResizeFramebuffer(uint32_t w, uint32_t h) {
    std::lock_guard<std::mutex> lk(fbMutex_);
    if (w == 0) w = 1;
    if (h == 0) h = 1;
    width_ = w;
    height_ = h;
    colorBuf_.assign(static_cast<size_t>(w) * h, 0xFF000000u);
    depthBuf_.assign(static_cast<size_t>(w) * h, 1.0f);
    if (backend_) backend_->Resize(w, h);
}

STDMETHODIMP DeviceImpl::Init(ULONG width, ULONG height) {
    SceneLock lock;
    ResizeFramebuffer(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::InitFromD3D(LPDIRECT3D, LPDIRECT3DDEVICE) {
    SceneLock lock;
    if (width_ == 0 || height_ == 0) ResizeFramebuffer(640, 480);
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::InitFromD3D2(LPDIRECT3D2, LPDIRECT3DDEVICE2) {
    SceneLock lock;
    if (width_ == 0 || height_ == 0) ResizeFramebuffer(640, 480);
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::InitFromClipper(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID, int width, int height) {
    SceneLock lock;
#if defined(_WIN32)
    if (clipper_) { clipper_->Release(); clipper_ = nullptr; }
    clipper_ = lpDDClipper;
    if (clipper_) {
        clipper_->AddRef();
        HWND hw = nullptr;
        if (SUCCEEDED(clipper_->GetHWnd(&hw)) && hw) {
            hwnd_ = hw;
            if (width <= 0 || height <= 0) {
                RECT rc{};
                if (GetClientRect(hwnd_, &rc)) {
                    width = rc.right - rc.left;
                    height = rc.bottom - rc.top;
                }
            }
        }
    }
#else
    (void)lpDDClipper;
#endif
    if (width <= 0) width = 640;
    if (height <= 0) height = 480;
    ResizeFramebuffer(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::InitFromSurface(LPGUID, LPDIRECTDRAW, LPDIRECTDRAWSURFACE lpDDSBack) {
    SceneLock lock;
    uint32_t w = 640, h = 480;
#if defined(_WIN32)
    if (surface_) { surface_->Release(); surface_ = nullptr; }
    surface_ = lpDDSBack;
    if (surface_) {
        surface_->AddRef();
        DDSURFACEDESC ddsd{};
        ddsd.dwSize = sizeof(ddsd);
        if (SUCCEEDED(surface_->GetSurfaceDesc(&ddsd))) {
            if (ddsd.dwWidth > 0 && ddsd.dwHeight > 0) {
                w = static_cast<uint32_t>(ddsd.dwWidth);
                h = static_cast<uint32_t>(ddsd.dwHeight);
            }
        }
    }
#else
    (void)lpDDSBack;
#endif
    ResizeFramebuffer(w, h);
    return D3DRM_OK;
}

void DeviceImpl::BlitToDC(HDC hdc) {
#if defined(_WIN32)
    if (!hdc) return;
    std::lock_guard<std::mutex> lk(fbMutex_);
    if (width_ == 0 || height_ == 0 || colorBuf_.empty()) return;

    int dstW = static_cast<int>(width_);
    int dstH = static_cast<int>(height_);
    if (hwnd_) {
        RECT rc{};
        if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
            dstW = rc.right - rc.left;
            dstH = rc.bottom - rc.top;
        }
    }

    // Convert RGBA (0xAABBGGRR) -> BGRA (0xAARRGGBB) for Windows 32bpp DIB
    std::vector<uint32_t> bgra(colorBuf_.size());
    for (size_t i = 0; i < colorBuf_.size(); ++i) {
        uint32_t p = colorBuf_[i];
        uint32_t r = p & 0xFFu;
        uint32_t g = (p >> 8) & 0xFFu;
        uint32_t b = (p >> 16) & 0xFFu;
        bgra[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(width_);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(height_); // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SetStretchBltMode(hdc, COLORONCOLOR);
    StretchDIBits(
        hdc,
        0, 0, dstW, dstH,
        0, 0, static_cast<int>(width_), static_cast<int>(height_),
        bgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
#else
    (void)hdc;
#endif
}

void DeviceImpl::SyncToDirectDrawSurface() {
#if defined(_WIN32)
    if (!surface_) return;
    std::lock_guard<std::mutex> lk(fbMutex_);
    if (width_ == 0 || height_ == 0 || colorBuf_.empty()) return;

    DDSURFACEDESC ddsd{};
    ddsd.dwSize = sizeof(ddsd);
    if (FAILED(surface_->Lock(nullptr, &ddsd, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr))) {
        return;
    }
    const uint32_t copyW = std::min(width_, static_cast<uint32_t>(ddsd.dwWidth));
    const uint32_t copyH = std::min(height_, static_cast<uint32_t>(ddsd.dwHeight));
    const uint32_t bpp = ddsd.ddpfPixelFormat.dwRGBBitCount;
    const uint32_t rMask = ddsd.ddpfPixelFormat.dwRBitMask;
    const uint32_t gMask = ddsd.ddpfPixelFormat.dwGBitMask;
    const uint32_t bMask = ddsd.ddpfPixelFormat.dwBBitMask;
    auto* dstBase = static_cast<uint8_t*>(ddsd.lpSurface);

    for (uint32_t y = 0; y < copyH; ++y) {
        const uint32_t* srcRow = colorBuf_.data() + static_cast<size_t>(y) * width_;
        uint8_t* dstRow = dstBase + static_cast<size_t>(y) * ddsd.lPitch;
        if (bpp == 32) {
            auto* dst32 = reinterpret_cast<uint32_t*>(dstRow);
            if (rMask == 0x00FF0000u && gMask == 0x0000FF00u && bMask == 0x000000FFu) {
                for (uint32_t x = 0; x < copyW; ++x) {
                    uint32_t p = srcRow[x];
                    dst32[x] = 0xFF000000u | ((p & 0xFFu) << 16) | (p & 0x0000FF00u) | ((p >> 16) & 0xFFu);
                }
            } else {
                for (uint32_t x = 0; x < copyW; ++x) {
                    uint32_t p = srcRow[x];
                    dst32[x] = PackBitfieldChannel(static_cast<uint8_t>(p & 0xFFu), rMask) |
                               PackBitfieldChannel(static_cast<uint8_t>((p >> 8) & 0xFFu), gMask) |
                               PackBitfieldChannel(static_cast<uint8_t>((p >> 16) & 0xFFu), bMask);
                }
            }
        } else if (bpp == 24) {
            for (uint32_t x = 0; x < copyW; ++x) {
                uint32_t p = srcRow[x];
                dstRow[x * 3 + 0] = static_cast<uint8_t>((p >> 16) & 0xFFu);
                dstRow[x * 3 + 1] = static_cast<uint8_t>((p >> 8) & 0xFFu);
                dstRow[x * 3 + 2] = static_cast<uint8_t>(p & 0xFFu);
            }
        } else if (bpp == 16) {
            auto* dst16 = reinterpret_cast<uint16_t*>(dstRow);
            for (uint32_t x = 0; x < copyW; ++x) {
                uint32_t p = srcRow[x];
                dst16[x] = static_cast<uint16_t>(
                    PackBitfieldChannel(static_cast<uint8_t>(p & 0xFFu), rMask) |
                    PackBitfieldChannel(static_cast<uint8_t>((p >> 8) & 0xFFu), gMask) |
                    PackBitfieldChannel(static_cast<uint8_t>((p >> 16) & 0xFFu), bMask));
            }
        }
    }
    surface_->Unlock(nullptr);
#endif
}

STDMETHODIMP DeviceImpl::Update() {
#if defined(_WIN32)
    if (hwnd_ && IsWindow(hwnd_)) {
        HDC hdc = GetDC(hwnd_);
        if (hdc) {
            BlitToDC(hdc);
            ReleaseDC(hwnd_, hdc);
        }
    }
#endif
    SceneLock lock;
    if (!updateCBs_.empty()) {
        D3DRECT rect{ 0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_) };
        auto cbs = updateCBs_;
        for (const auto& e : cbs) {
            if (e.cb) e.cb(AsDevice1(), e.arg, 1, &rect);
        }
    }
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::AddUpdateCallback(D3DRMUPDATECALLBACK cb, LPVOID arg) {
    SceneLock lock;
    if (!cb) return D3DRMERR_BADVALUE;
    updateCBs_.push_back({ cb, arg });
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::DeleteUpdateCallback(D3DRMUPDATECALLBACK cb, LPVOID arg) {
    SceneLock lock;
    for (auto it = updateCBs_.begin(); it != updateCBs_.end(); ++it) {
        if (it->cb == cb && it->arg == arg) { updateCBs_.erase(it); return D3DRM_OK; }
    }
    return D3DRMERR_NOTFOUND;
}

STDMETHODIMP DeviceImpl::GetViewports(LPDIRECT3DRMVIEWPORTARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMViewportArray, LPDIRECT3DRMVIEWPORT, D3DRM_IID_IDirect3DRMViewportArray>();
    for (auto* vp : viewports_) arr->PushAddRef(vp->AsVP1());
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::WinDeviceShim::HandlePaint(HDC hdc) {
    if (hdc) {
        self->BlitToDC(hdc);
    }
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::WinDeviceShim::HandleActivate(WORD) {
    return D3DRM_OK;
}

STDMETHODIMP DeviceImpl::Dev3Shim::FindPreferredTextureFormat(DWORD, DWORD, LPDDPIXELFORMAT pf) {
    SceneLock lock;
    if (!pf) return E_POINTER;
#if defined(_WIN32)
    std::memset(pf, 0, sizeof(DDPIXELFORMAT));
    pf->dwSize = sizeof(DDPIXELFORMAT);
    pf->dwFlags = DDPF_RGB;
    pf->dwRGBBitCount = 32;
    pf->dwRBitMask = 0x00FF0000u;
    pf->dwGBitMask = 0x0000FF00u;
    pf->dwBBitMask = 0x000000FFu;
#else
    (void)pf;
#endif
    return D3DRM_OK;
}

void DeviceImpl::AttachViewport(ViewportImpl* vp) {
    if (vp && std::find(viewports_.begin(), viewports_.end(), vp) == viewports_.end()) {
        viewports_.push_back(vp);
    }
}

void DeviceImpl::DetachViewport(ViewportImpl* vp) {
    auto it = std::find(viewports_.begin(), viewports_.end(), vp);
    if (it != viewports_.end()) viewports_.erase(it);
}

// =============================================================================
// ViewportImpl
// =============================================================================
ViewportImpl::ViewportImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::Viewport, "Viewport") {}

ViewportImpl::~ViewportImpl() {
    if (device_) device_->DetachViewport(this);
    if (camera_) camera_->BaseRelease();
}

HRESULT ViewportImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMViewport) {
        *ppv = static_cast<IDirect3DRMViewport*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMViewport2) {
        *ppv = AsVP2();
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

STDMETHODIMP ViewportImpl::Init(LPDIRECT3DRMDEVICE dev, LPDIRECT3DRMFRAME camera, DWORD xpos, DWORD ypos, DWORD width, DWORD height) {
    SceneLock lock;
    auto* d = UnwrapAs<DeviceImpl>(dev, ObjKind::Device);
    if (!d) return D3DRMERR_BADOBJECT;
    if (device_) device_->DetachViewport(this);
    device_ = d;
    device_->AttachViewport(this);

    auto* cam = UnwrapAs<FrameImpl>(camera, ObjKind::Frame);
    if (camera_) camera_->BaseRelease();
    camera_ = cam;
    if (camera_) camera_->BaseAddRef();

    x_ = static_cast<LONG>(xpos);
    y_ = static_cast<LONG>(ypos);
    width_ = width > 0 ? width : d->width_;
    height_ = height > 0 ? height : d->height_;
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::Configure(LONG x, LONG y, DWORD width, DWORD height) {
    SceneLock lock;
    x_ = x;
    y_ = y;
    width_ = width;
    height_ = height;
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::SetCamera(LPDIRECT3DRMFRAME cam) {
    SceneLock lock;
    auto* c = UnwrapAs<FrameImpl>(cam, ObjKind::Frame);
    if (camera_) camera_->BaseRelease();
    camera_ = c;
    if (camera_) camera_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::GetCamera(LPDIRECT3DRMFRAME* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (camera_) { *out = camera_->AsFrame1(); camera_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::GetDevice(LPDIRECT3DRMDEVICE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (device_) { *out = device_->AsDevice1(); device_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}

void ViewportImpl::ComputeEffectivePlane(float& outL, float& outR, float& outB, float& outT) const {
    outL = left_;
    outR = right_;
    outB = bottom_;
    outT = top_;
    if (uniformScaling_ && width_ > 0 && height_ > 0) {
        float w = static_cast<float>(width_);
        float h = static_cast<float>(height_);
        if (w > h) {
            float cy = 0.5f * (outB + outT);
            float hy = 0.5f * (outT - outB) * (h / w);
            outB = cy - hy;
            outT = cy + hy;
        } else if (h > w) {
            float cx = 0.5f * (outL + outR);
            float hx = 0.5f * (outR - outL) * (w / h);
            outL = cx - hx;
            outR = cx + hx;
        }
    }
}

Mat4 ViewportImpl::BuildViewMatrix() const {
    if (!camera_) return Mat4::Identity();
    Mat4 camWorld = camera_->GetWorldMatrix();
    Mat4 view;
    camWorld.Invert(view);
    return view;
}

Mat4 ViewportImpl::BuildProjMatrix() const {
    float L, R, B, T;
    ComputeEffectivePlane(L, R, B, T);
    float n = std::max(1e-4f, front_);
    float f = std::max(n + 1e-3f, back_);
    float rw = std::max(1e-6f, R - L);
    float th = std::max(1e-6f, T - B);

    Mat4 P{};
    if (projection_ == D3DRMPROJECT_ORTHOGRAPHIC) {
        P.m[0][0] = 2.0f / rw;
        P.m[1][1] = 2.0f / th;
        P.m[2][2] = 1.0f / (f - n);
        P.m[3][0] = -(R + L) / rw;
        P.m[3][1] = -(T + B) / th;
        P.m[3][2] = -n / (f - n);
        P.m[3][3] = 1.0f;
    } else {
        // Left-handed perspective projection, row-vector v_clip = v_view * P, z_ndc in [0, 1]
        P.m[0][0] = (2.0f * n) / rw;
        P.m[1][1] = (2.0f * n) / th;
        P.m[2][0] = -(R + L) / rw;
        P.m[2][1] = -(T + B) / th;
        P.m[2][2] = f / (f - n);
        P.m[2][3] = 1.0f;
        P.m[3][2] = -(f * n) / (f - n);
        P.m[3][3] = 0.0f;
    }
    return P;
}

// A texture that is in the scene by itself is a decal: a picture that always faces the viewer. V-Worlds writes the names
// of people and things that way. The frame gives its place, but not its rotation or scale, so the corners are in view
// space, and pos is where the frame is there.
bool ViewportImpl::AppendDecal(std::vector<RenderBatch>& out, TextureImpl* tex, const D3DVECTOR& pos, bool zbuffer) const {
    if (tex->width_ == 0 || tex->height_ == 0) return false;
    const float texW = static_cast<float>(tex->width_);
    const float texH = static_cast<float>(tex->height_);

    float w = tex->decalW_;
    float h = tex->decalH_;
    if (!tex->decalScale_) {
        // As many pixels on the screen as it has itself, no matter how far away it is.
        float L, R, B, T;
        ComputeEffectivePlane(L, R, B, T);
        const float depth = projection_ == D3DRMPROJECT_ORTHOGRAPHIC ? 1.0f : pos.z / std::max(1e-4f, front_);
        w = texW * depth * (R - L) / static_cast<float>(std::max<DWORD>(1, width_));
        h = texH * depth * (T - B) / static_cast<float>(std::max<DWORD>(1, height_));
    }

    // The origin is the pixel of the picture that is at the frame's place, counted from its top left corner.
    const float left = pos.x - w * static_cast<float>(tex->decalOriginX_) / texW;
    const float top = pos.y + h * static_cast<float>(tex->decalOriginY_) / texH;

    RenderBatch batch;
    batch.texture = tex;
    batch.quality = D3DRMRENDER_UNLITFLAT;
    batch.zbuffer = zbuffer;
    const D3DVECTOR normal{ 0.0f, 0.0f, -1.0f };
    batch.vertices = {
        { { left, top, pos.z }, normal, 0.0f, 0.0f },
        { { left + w, top, pos.z }, normal, 1.0f, 0.0f },
        { { left + w, top - h, pos.z }, normal, 1.0f, 1.0f },
        { { left, top - h, pos.z }, normal, 0.0f, 1.0f },
    };
    batch.indices = { 0, 1, 2, 0, 2, 3 };
    out.push_back(std::move(batch));
    return true;
}

HRESULT ViewportImpl::ClearInternal(DWORD flags) {
    if (!device_ || !device_->backend_) return D3DRMERR_BADDEVICE;
    std::lock_guard<std::mutex> lk(device_->fbMutex_);

    FrameImpl* sceneRoot = lastScene_ ? lastScene_->GetRootScene() : (camera_ ? camera_->GetRootScene() : nullptr);
    RenderFrameParams params{};
    params.fbWidth = device_->width_;
    params.fbHeight = device_->height_;
    params.colorBuf = device_->ColorBufferMut();
    params.depthBuf = device_->DepthBufferMut();
    params.vpX = x_;
    params.vpY = y_;
    params.vpWidth = width_;
    params.vpHeight = height_;
    params.bgColor = sceneRoot ? sceneRoot->sceneBg_ : 0xFF000000u;
    params.bgImage = sceneRoot ? sceneRoot->sceneBgImg_ : nullptr;
    params.mode = GetConfiguredRenderMode();

    device_->backend_->Clear(params, flags);
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::Render(LPDIRECT3DRMFRAME scene) {
    SceneLock sceneLock;
    if (!device_ || !device_->backend_) return D3DRMERR_BADDEVICE;
    auto* sceneFrame = UnwrapAs<FrameImpl>(scene, ObjKind::Frame);
    if (!sceneFrame) return D3DRMERR_BADOBJECT;
    lastScene_ = sceneFrame;

    FrameImpl* root = sceneFrame->GetRootScene();
    std::vector<RenderSceneLight> lights;
    CollectLightsRecursive(root, Mat4::Identity(), lights);

    Mat4 view = BuildViewMatrix();
    Mat4 proj = BuildProjMatrix();
    Mat4 viewProj = Mat4::Mul(view, proj);
    const Mat4 camWorld = camera_ ? camera_->GetWorldMatrix() : Mat4::Identity();
    const D3DVECTOR camWorldPos{ camWorld.m[3][0], camWorld.m[3][1], camWorld.m[3][2] };

    // Owned storage for batches during this Render call
    std::vector<RenderBatch> batchStorage;
    struct PendingDraw {
        size_t firstBatch;
        size_t batchCount;
        Mat4 world;
        Mat4 worldView;
        Mat4 mvp;
    };
    std::vector<PendingDraw> pending;

    auto walk = [&](auto&& self, FrameImpl* f, const Mat4& parentWorld, bool parentZBuf) -> void {
        if (!f) return;
        if ((f->traversalFlags_ & D3DRMFRAME_RENDERENABLE) == 0) return;

        Mat4 world = Mat4::Mul(f->local_, parentWorld);
        bool zbuf = parentZBuf;
        if (f->zbufMode_ == D3DRMZBUFFER_ENABLE) zbuf = true;
        else if (f->zbufMode_ == D3DRMZBUFFER_DISABLE) zbuf = false;

        // By index, because a user visual's callback may change the frame, and even take the user visual out of it.
        for (size_t i = 0; i < f->visuals_.size(); ++i) {
            ObjectBase* ob = UnwrapObject(f->visuals_[i]);
            if (!ob) continue;

            if (ob->Kind() == ObjKind::UserVisual) {
                auto* uv = static_cast<UserVisualImpl*>(ob);
                if (uv->fn_) {
                    uv->BaseAddRef();
                    uv->fn_(uv, uv->arg_, D3DRMUSERVISUAL_RENDER, nullptr, AsVP1());
                    uv->BaseRelease();
                }
                continue;
            }

            size_t startIdx = batchStorage.size();
            if (ob->Kind() == ObjKind::Texture) {
                const D3DVECTOR pos = view.TransformPoint({ world.m[3][0], world.m[3][1], world.m[3][2] });
                if (AppendDecal(batchStorage, static_cast<TextureImpl*>(ob), pos, zbuf)) {
                    pending.push_back({ startIdx, 1, camWorld, Mat4::Identity(), proj });
                }
                continue;
            }
            if (ob->Kind() == ObjKind::MeshBuilder) {
                static_cast<MeshBuilderImpl*>(ob)->BuildRenderBatches(batchStorage, f->color_, f->texture_, f->material_, f->materialMode_, zbuf);
            } else if (ob->Kind() == ObjKind::Mesh) {
                static_cast<MeshImpl*>(ob)->BuildRenderBatches(batchStorage, f->color_, f->texture_, f->material_, f->materialMode_, zbuf);
            } else if (ob->Kind() == ObjKind::ProgressiveMesh) {
                auto* pm = static_cast<ProgressiveMeshImpl*>(ob);
                if (pm->backing_) {
                    pm->backing_->BuildRenderBatches(batchStorage, f->color_, f->texture_, f->material_, f->materialMode_, zbuf);
                }
            } else if (ob->Kind() == ObjKind::ClippedVisual) {
                auto* cv = static_cast<ClippedVisualImpl*>(ob);
                if (cv->visual_) {
                    ObjectBase* inner = UnwrapObject(cv->visual_);
                    if (inner && inner->Kind() == ObjKind::MeshBuilder) {
                        static_cast<MeshBuilderImpl*>(inner)->BuildRenderBatches(batchStorage, f->color_, f->texture_, f->material_, f->materialMode_, zbuf);
                    } else if (inner && inner->Kind() == ObjKind::Mesh) {
                        static_cast<MeshImpl*>(inner)->BuildRenderBatches(batchStorage, f->color_, f->texture_, f->material_, f->materialMode_, zbuf);
                    }
                }
            }
            size_t added = batchStorage.size() - startIdx;
            if (added > 0) {
                pending.push_back({ startIdx, added, world, Mat4::Mul(world, view), Mat4::Mul(world, viewProj) });
            }
        }

        for (size_t i = 0; i < f->children_.size(); ++i) {
            self(self, f->children_[i], world, zbuf);
        }
    };

    Mat4 rootParent = sceneFrame->parent_ ? sceneFrame->parent_->GetWorldMatrix() : Mat4::Identity();
    walk(walk, sceneFrame, rootParent, true);

    std::vector<RenderDrawCall> drawCalls;
    drawCalls.reserve(batchStorage.size());
    for (const auto& pd : pending) {
        for (size_t k = 0; k < pd.batchCount; ++k) {
            RenderDrawCall dc;
            dc.batch = &batchStorage[pd.firstBatch + k];
            dc.world = pd.world;
            dc.worldView = pd.worldView;
            dc.mvp = pd.mvp;
            dc.cameraWorldPos = camWorldPos;
            drawCalls.push_back(dc);
        }
    }

    std::unique_lock<std::mutex> lk(device_->fbMutex_);
    RenderFrameParams params{};
    params.fbWidth = device_->width_;
    params.fbHeight = device_->height_;
    params.colorBuf = device_->ColorBufferMut();
    params.depthBuf = device_->DepthBufferMut();
    params.vpX = x_;
    params.vpY = y_;
    params.vpWidth = width_;
    params.vpHeight = height_;
    params.bgColor = root->sceneBg_;
    params.bgImage = root->sceneBgImg_;
    params.fogEnable = (root->fogEnable_ != FALSE);
    params.fogColor = root->fogColor_;
    params.fogStart = root->fogStart_;
    params.fogEnd = root->fogEnd_;
    params.deviceQuality = device_->quality_;
    params.deviceTexQuality = device_->texQuality_;
    params.mode = GetConfiguredRenderMode();

    device_->trianglesDrawn_ = device_->backend_->Render(params, drawCalls, lights);
    lk.unlock();
    sceneLock.Unlock();

    // A device on a surface draws right into it. V-Worlds then draws its own things on top and copies the surface to the
    // window, all without calling Update().
    device_->SyncToDirectDrawSurface();
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::Transform(D3DRMVECTOR4D* d, D3DVECTOR* s) {
    SceneLock lock;
    if (!d || !s) return E_POINTER;
    Mat4 vp = Mat4::Mul(BuildViewMatrix(), BuildProjMatrix());
    float cx = s->x * vp.m[0][0] + s->y * vp.m[1][0] + s->z * vp.m[2][0] + vp.m[3][0];
    float cy = s->x * vp.m[0][1] + s->y * vp.m[1][1] + s->z * vp.m[2][1] + vp.m[3][1];
    float cz = s->x * vp.m[0][2] + s->y * vp.m[1][2] + s->z * vp.m[2][2] + vp.m[3][2];
    float cw = s->x * vp.m[0][3] + s->y * vp.m[1][3] + s->z * vp.m[2][3] + vp.m[3][3];
    // D3DRM Viewport::Transform returns homogeneous screen coordinates (x_scr*w, y_scr*w, z*w, w)
    d->x = (static_cast<float>(x_) + 0.5f * static_cast<float>(width_)) * cw + 0.5f * static_cast<float>(width_) * cx;
    d->y = (static_cast<float>(y_) + 0.5f * static_cast<float>(height_)) * cw - 0.5f * static_cast<float>(height_) * cy;
    d->z = cz;
    d->w = cw;
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::InverseTransform(D3DVECTOR* d, D3DRMVECTOR4D* s) {
    SceneLock lock;
    if (!d || !s) return E_POINTER;
    float w = std::fabs(s->w) > 1e-8f ? s->w : 1.0f;
    float sx = s->x / w;
    float sy = s->y / w;
    float sz = s->z / w;
    float ndcX = (width_ > 0) ? ((sx - static_cast<float>(x_)) / static_cast<float>(width_) * 2.0f - 1.0f) : 0.0f;
    float ndcY = (height_ > 0) ? (1.0f - (sy - static_cast<float>(y_)) / static_cast<float>(height_) * 2.0f) : 0.0f;
    Mat4 vp = Mat4::Mul(BuildViewMatrix(), BuildProjMatrix());
    Mat4 invVP;
    vp.Invert(invVP);
    D3DVECTOR ndc{ ndcX, ndcY, sz };
    *d = invVP.TransformPoint(ndc);
    return D3DRM_OK;
}

STDMETHODIMP ViewportImpl::Pick(LONG x, LONG y, LPDIRECT3DRMPICKEDARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = nullptr;

    FrameImpl* sceneRoot = lastScene_ ? lastScene_->GetRootScene() : (camera_ ? camera_->GetRootScene() : nullptr);
    if (!sceneRoot || !camera_ || width_ == 0 || height_ == 0) {
        *out = new PickedArrayImpl({});
        return D3DRM_OK;
    }

    // Build ray in world space passing through pixel (x, y)
    float L, R, B, T;
    ComputeEffectivePlane(L, R, B, T);
    float u = (static_cast<float>(x - x_) + 0.5f) / static_cast<float>(width_);
    float v = (static_cast<float>(y - y_) + 0.5f) / static_cast<float>(height_);
    float px = L + u * (R - L);
    float py = T - v * (T - B);

    Mat4 camWorld = camera_->GetWorldMatrix();
    D3DVECTOR rayOrig{}, rayDir{};
    if (projection_ == D3DRMPROJECT_ORTHOGRAPHIC) {
        rayOrig = camWorld.TransformPoint({ px, py, front_ });
        rayDir = camWorld.TransformDir({ 0.0f, 0.0f, 1.0f });
    } else {
        rayOrig = { camWorld.m[3][0], camWorld.m[3][1], camWorld.m[3][2] };
        rayDir = camWorld.TransformDir({ px, py, front_ });
    }
    D3DRMVectorNormalize(&rayDir);

    std::vector<PickEntry> hits;
    RayPickHierarchy(sceneRoot, rayOrig, rayDir, 0, true, hits); // what can be seen there: no backs of faces
    *out = new PickedArrayImpl(std::move(hits));
    return D3DRM_OK;
}

// VP2Shim forwarding
STDMETHODIMP ViewportImpl::VP2Shim::Init(LPDIRECT3DRMDEVICE3 dev, LPDIRECT3DRMFRAME3 cam, DWORD x, DWORD y, DWORD w, DWORD h) {
    SceneLock lock;
    auto* d = UnwrapAs<DeviceImpl>(dev, ObjKind::Device);
    auto* c = UnwrapAs<FrameImpl>(cam, ObjKind::Frame);
    return self->Init(d ? d->AsDevice1() : nullptr, c ? c->AsFrame1() : nullptr, x, y, w, h);
}
STDMETHODIMP ViewportImpl::VP2Shim::Render(LPDIRECT3DRMFRAME3 scene) {
    SceneLock lock;
    auto* s = UnwrapAs<FrameImpl>(scene, ObjKind::Frame);
    return self->Render(s ? s->AsFrame1() : nullptr);
}
STDMETHODIMP ViewportImpl::VP2Shim::SetCamera(LPDIRECT3DRMFRAME3 cam) {
    SceneLock lock;
    auto* c = UnwrapAs<FrameImpl>(cam, ObjKind::Frame);
    return self->SetCamera(c ? c->AsFrame1() : nullptr);
}
STDMETHODIMP ViewportImpl::VP2Shim::GetCamera(LPDIRECT3DRMFRAME3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->camera_) { *out = self->camera_->AsFrame3(); self->camera_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}
STDMETHODIMP ViewportImpl::VP2Shim::GetDevice(LPDIRECT3DRMDEVICE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->device_) { *out = self->device_->AsDevice3(); self->device_->BaseAddRef(); }
    else *out = nullptr;
    return D3DRM_OK;
}

bool GetDeviceFramebufferForTest(LPDIRECT3DRMDEVICE dev, const uint32_t** outRgba, uint32_t* outW, uint32_t* outH) {
    auto* d = UnwrapAs<DeviceImpl>(dev, ObjKind::Device);
    if (!d) return false;
    if (outRgba) *outRgba = d->ColorBuffer();
    if (outW) *outW = d->width_;
    if (outH) *outH = d->height_;
    return true;
}

} // namespace d3drm
