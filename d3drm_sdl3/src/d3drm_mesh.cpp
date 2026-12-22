#include "d3drm_internal.h"
#include "xloader.h"

#ifndef D3DRM_SDL3_NO_SDL
#include <SDL3/SDL.h>
#endif

#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>

namespace d3drm {

namespace {

inline uint32_t PackRGBA(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(r);
}

inline uint8_t ExtractChannel(uint32_t pixel, uint32_t mask) {
    if (mask == 0) return 255;
    unsigned shift = 0;
    uint32_t m = mask;
    while ((m & 1u) == 0u) { m >>= 1; ++shift; }
    uint32_t val = (pixel & mask) >> shift;
    if (m == 255u) return static_cast<uint8_t>(val);
    return static_cast<uint8_t>((val * 255u + m / 2u) / m);
}

bool LoadPPM(const char* path, uint32_t& outW, uint32_t& outH, std::vector<uint32_t>& outRgba) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string magic;
    f >> magic;
    if (magic != "P6" && magic != "P3") return false;
    auto skipComments = [&]() {
        while (true) {
            f >> std::ws;
            if (f.peek() == '#') {
                std::string dummy;
                std::getline(f, dummy);
            } else {
                break;
            }
        }
    };
    skipComments();
    int w = 0, h = 0, maxv = 255;
    f >> w; skipComments(); f >> h; skipComments(); f >> maxv;
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384 || maxv <= 0 || maxv > 65535) return false;
    f.get(); // single whitespace
    outW = static_cast<uint32_t>(w);
    outH = static_cast<uint32_t>(h);
    const size_t nPix = static_cast<size_t>(outW) * static_cast<size_t>(outH);
    outRgba.resize(nPix);
    if (magic == "P6") {
        std::vector<uint8_t> rgb(nPix * 3);
        f.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        if (!f) return false;
        for (size_t i = 0; i < nPix; ++i) {
            outRgba[i] = PackRGBA(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2], 255);
        }
    } else {
        for (size_t i = 0; i < nPix; ++i) {
            int r = 0, g = 0, b = 0;
            f >> r >> g >> b;
            outRgba[i] = PackRGBA(static_cast<uint8_t>(r * 255 / maxv),
                                  static_cast<uint8_t>(g * 255 / maxv),
                                  static_cast<uint8_t>(b * 255 / maxv), 255);
        }
    }
    return true;
}

} // namespace

// =============================================================================
// MaterialImpl
// =============================================================================
MaterialImpl::MaterialImpl(Direct3DRMImpl* owner, D3DVALUE power)
    : ObjectBase(owner, ObjKind::Material, "Material"), power_(power) {}

HRESULT MaterialImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMMaterial || riid == D3DRM_IID_IDirect3DRMMaterial2) {
        *ppv = static_cast<IDirect3DRMMaterial2*>(this);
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

HRESULT MaterialImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new MaterialImpl(owner_, power_);
    CopyObjectStateTo(c);
    c->specR_ = specR_; c->specG_ = specG_; c->specB_ = specB_;
    c->emisR_ = emisR_; c->emisG_ = emisG_; c->emisB_ = emisB_;
    c->ambR_ = ambR_; c->ambG_ = ambG_; c->ambB_ = ambB_;
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

// =============================================================================
// TextureImpl
// =============================================================================
TextureImpl::TextureImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::Texture, "Texture") {}

TextureImpl::~TextureImpl() {
#if defined(_WIN32)
    if (sourceSurface_) {
        sourceSurface_->Release();
        sourceSurface_ = nullptr;
    }
#endif
}

HRESULT TextureImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMVisual ||
        riid == D3DRM_IID_IDirect3DRMTexture || riid == D3DRM_IID_IDirect3DRMTexture2) {
        *ppv = static_cast<IDirect3DRMTexture2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMTexture3) {
        *ppv = AsTexture3();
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

HRESULT TextureImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new TextureImpl(owner_);
    CopyObjectStateTo(c);
    c->width_ = width_;
    c->height_ = height_;
    c->rgba_ = rgba_;
    c->colors_ = colors_;
    c->shades_ = shades_;
    c->decalW_ = decalW_;
    c->decalH_ = decalH_;
    c->decalOriginX_ = decalOriginX_;
    c->decalOriginY_ = decalOriginY_;
    c->decalScale_ = decalScale_;
    c->decalTransparent_ = decalTransparent_;
    c->decalTransColor_ = decalTransColor_;
    c->surfaceColorKey_ = surfaceColorKey_;
    if (width_ > 0 && height_ > 0) {
        c->cachedImage_.width = static_cast<int>(width_);
        c->cachedImage_.height = static_cast<int>(height_);
        c->cachedImage_.depth = 32;
        c->cachedImage_.rgb = 1;
        c->cachedImage_.bytes_per_line = static_cast<int>(width_ * 4);
        c->cachedImage_.buffer1 = c->rgba_.data();
        c->cachedImage_.red_mask = 0x000000FFu;
        c->cachedImage_.green_mask = 0x0000FF00u;
        c->cachedImage_.blue_mask = 0x00FF0000u;
        c->cachedImage_.alpha_mask = 0xFF000000u;
        c->hasImage_ = true;
    }
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

void TextureImpl::SetPixelsRGBA(uint32_t w, uint32_t h, const uint32_t* rgba) {
    width_ = w;
    height_ = h;
    rgba_.assign(rgba, rgba + static_cast<size_t>(w) * h);
    cachedImage_ = {};
    cachedImage_.width = static_cast<int>(w);
    cachedImage_.height = static_cast<int>(h);
    cachedImage_.aspectx = 1;
    cachedImage_.aspecty = 1;
    cachedImage_.depth = 32;
    cachedImage_.rgb = 1;
    cachedImage_.bytes_per_line = static_cast<int>(w * 4);
    cachedImage_.buffer1 = rgba_.empty() ? nullptr : rgba_.data();
    cachedImage_.red_mask = 0x000000FFu;
    cachedImage_.green_mask = 0x0000FF00u;
    cachedImage_.blue_mask = 0x00FF0000u;
    cachedImage_.alpha_mask = 0xFF000000u;
    hasImage_ = !rgba_.empty();
    ++version_;
    BumpAge();
}

STDMETHODIMP TextureImpl::InitFromFile(const char* filename) {
    SceneLock lock;
    if (!filename) return D3DRMERR_BADVALUE;
#ifndef D3DRM_SDL3_NO_SDL
    // Try SDL_LoadBMP first (built into SDL3 with zero external deps)
    SDL_Surface* surf = SDL_LoadBMP(filename);
    if (surf) {
        SDL_Surface* conv = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(surf);
        if (conv) {
            std::vector<uint32_t> px(static_cast<size_t>(conv->w) * conv->h);
            for (int y = 0; y < conv->h; ++y) {
                const uint8_t* row = static_cast<const uint8_t*>(conv->pixels) + y * conv->pitch;
                std::memcpy(px.data() + static_cast<size_t>(y) * conv->w, row, static_cast<size_t>(conv->w) * 4);
            }
            SetPixelsRGBA(static_cast<uint32_t>(conv->w), static_cast<uint32_t>(conv->h), px.data());
            SDL_DestroySurface(conv);
            return D3DRM_OK;
        }
    }
#endif
    // Try PPM (standard D3DRM format)
    uint32_t w = 0, h = 0;
    std::vector<uint32_t> px;
    if (LoadPPM(filename, w, h, px)) {
        SetPixelsRGBA(w, h, px.data());
        return D3DRM_OK;
    }
    return D3DRMERR_FILENOTFOUND;
}

STDMETHODIMP TextureImpl::InitFromImage(LPD3DRMIMAGE img) {
    SceneLock lock;
    if (!img || img->width <= 0 || img->height <= 0 || !img->buffer1) {
        return D3DRMERR_BADVALUE;
    }
    const uint32_t w = static_cast<uint32_t>(img->width);
    const uint32_t h = static_cast<uint32_t>(img->height);
    std::vector<uint32_t> px(static_cast<size_t>(w) * h, 0xFFFFFFFFu);
    const uint8_t* base = static_cast<const uint8_t*>(img->buffer1);
    const int stride = img->bytes_per_line > 0 ? img->bytes_per_line : (img->width * std::max(1, img->depth / 8));
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = base + static_cast<size_t>(y) * stride;
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t r = 255, g = 255, b = 255, a = 255;
            if (!img->rgb && img->palette && img->depth == 8) {
                uint8_t idx = row[x];
                if (idx < img->palette_size) {
                    r = img->palette[idx].red;
                    g = img->palette[idx].green;
                    b = img->palette[idx].blue;
                }
            } else if (img->depth == 16) {
                uint16_t v = static_cast<uint16_t>(row[x * 2] | (row[x * 2 + 1] << 8));
                uint32_t rm = img->red_mask ? static_cast<uint32_t>(img->red_mask) : 0xF800u;
                uint32_t gm = img->green_mask ? static_cast<uint32_t>(img->green_mask) : 0x07E0u;
                uint32_t bm = img->blue_mask ? static_cast<uint32_t>(img->blue_mask) : 0x001Fu;
                r = ExtractChannel(v, rm);
                g = ExtractChannel(v, gm);
                b = ExtractChannel(v, bm);
                if (img->alpha_mask) a = ExtractChannel(v, static_cast<uint32_t>(img->alpha_mask));
            } else if (img->depth == 24) {
                // Default BGR order in D3DRM / BMP if masks not inverted
                if (img->red_mask == 0x0000FFu) {
                    r = row[x * 3]; g = row[x * 3 + 1]; b = row[x * 3 + 2];
                } else {
                    b = row[x * 3]; g = row[x * 3 + 1]; r = row[x * 3 + 2];
                }
            } else if (img->depth == 32) {
                uint32_t v;
                std::memcpy(&v, row + x * 4, 4);
                uint32_t rm = img->red_mask ? static_cast<uint32_t>(img->red_mask) : 0x00FF0000u;
                uint32_t gm = img->green_mask ? static_cast<uint32_t>(img->green_mask) : 0x0000FF00u;
                uint32_t bm = img->blue_mask ? static_cast<uint32_t>(img->blue_mask) : 0x000000FFu;
                r = ExtractChannel(v, rm);
                g = ExtractChannel(v, gm);
                b = ExtractChannel(v, bm);
                if (img->alpha_mask) a = ExtractChannel(v, static_cast<uint32_t>(img->alpha_mask));
            }
            px[static_cast<size_t>(y) * w + x] = PackRGBA(r, g, b, a);
        }
    }
    SetPixelsRGBA(w, h, px.data());
    return D3DRM_OK;
}

STDMETHODIMP TextureImpl::InitFromSurface(LPDIRECTDRAWSURFACE lpDDS) {
    SceneLock lock;
    if (!lpDDS) return D3DRMERR_BADVALUE;
#if defined(_WIN32)
    if (sourceSurface_ != lpDDS) {
        if (sourceSurface_) sourceSurface_->Release();
        sourceSurface_ = lpDDS;
        sourceSurface_->AddRef();
    }
    // Query color key and palette BEFORE Lock(): DirectDraw returns DDERR_SURFACEBUSY
    // if GetColorKey/GetPalette are called while a surface lock is held.
    DDCOLORKEY ck{};
    bool hasColorKey = SUCCEEDED(lpDDS->GetColorKey(DDCKEY_SRCBLT, &ck));
    PALETTEENTRY pal[256]{};
    bool hasPal = false;
    {
        LPDIRECTDRAWPALETTE ddPal = nullptr;
        if (SUCCEEDED(lpDDS->GetPalette(&ddPal)) && ddPal) {
            if (SUCCEEDED(ddPal->GetEntries(0, 0, 256, pal))) hasPal = true;
            ddPal->Release();
        }
    }

    DDSURFACEDESC ddsd{};
    ddsd.dwSize = sizeof(ddsd);
    HRESULT hr = lpDDS->Lock(nullptr, &ddsd, DDLOCK_READONLY | DDLOCK_WAIT, nullptr);
    if (SUCCEEDED(hr) && ddsd.lpSurface && ddsd.dwWidth > 0 && ddsd.dwHeight > 0) {
        const uint32_t w = ddsd.dwWidth;
        const uint32_t h = ddsd.dwHeight;
        std::vector<uint32_t> px(static_cast<size_t>(w) * h, 0xFFFFFFFFu);
        if (!hasColorKey && (ddsd.dwFlags & DDSD_CKSRCBLT)) {
            ck = ddsd.ddckCKSrcBlt;
            hasColorKey = true;
        }
        const uint32_t bpp = ddsd.ddpfPixelFormat.dwRGBBitCount;
        const uint32_t rm = ddsd.ddpfPixelFormat.dwRBitMask ? ddsd.ddpfPixelFormat.dwRBitMask
                            : (bpp == 16 ? 0xF800u : 0x00FF0000u);
        const uint32_t gm = ddsd.ddpfPixelFormat.dwGBitMask ? ddsd.ddpfPixelFormat.dwGBitMask
                            : (bpp == 16 ? 0x07E0u : 0x0000FF00u);
        const uint32_t bm = ddsd.ddpfPixelFormat.dwBBitMask ? ddsd.ddpfPixelFormat.dwBBitMask
                            : (bpp == 16 ? 0x001Fu : 0x000000FFu);
        const uint32_t am = ddsd.ddpfPixelFormat.dwRGBAlphaBitMask;
        const uint32_t ckMask = (bpp >= 16 && am == 0) ? (rm | gm | bm) : 0xFFFFFFFFu;
        const uint32_t ckLow = ck.dwColorSpaceLowValue & ckMask;
        const uint32_t ckHigh = ck.dwColorSpaceHighValue & ckMask;
        bool anyTransparent = false;
        const uint8_t* base = static_cast<const uint8_t*>(ddsd.lpSurface);
        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* row = base + static_cast<size_t>(y) * ddsd.lPitch;
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t r = 255, g = 255, b = 255, a = 255;
                uint32_t rawVal = 0;
                if (bpp == 8) {
                    uint8_t idx = row[x];
                    rawVal = idx;
                    if (hasPal) { r = pal[idx].peRed; g = pal[idx].peGreen; b = pal[idx].peBlue; }
                    else { r = g = b = idx; }
                } else if (bpp == 16) {
                    uint16_t v;
                    std::memcpy(&v, row + x * 2, 2);
                    rawVal = v & ckMask;
                    r = ExtractChannel(v, rm);
                    g = ExtractChannel(v, gm);
                    b = ExtractChannel(v, bm);
                    if (am) a = ExtractChannel(v, am);
                } else if (bpp == 24) {
                    b = row[x * 3]; g = row[x * 3 + 1]; r = row[x * 3 + 2];
                    rawVal = (static_cast<uint32_t>(b) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(r) << 16)) & ckMask;
                } else if (bpp == 32) {
                    uint32_t v;
                    std::memcpy(&v, row + x * 4, 4);
                    rawVal = v & ckMask;
                    r = ExtractChannel(v, rm);
                    g = ExtractChannel(v, gm);
                    b = ExtractChannel(v, bm);
                    if (am) a = ExtractChannel(v, am);
                }
                if (hasColorKey && rawVal >= ckLow && rawVal <= ckHigh) {
                    a = 0;
                    anyTransparent = true;
                }
                px[static_cast<size_t>(y) * w + x] = PackRGBA(r, g, b, a);
            }
        }
        lpDDS->Unlock(nullptr);
        surfaceColorKey_ = anyTransparent;
        SetPixelsRGBA(w, h, px.data());
        return D3DRM_OK;
    }
    return D3DRM_OK;
#else
    (void)lpDDS;
    return D3DRM_OK;
#endif
}

STDMETHODIMP TextureImpl::InitFromResource(HRSRC) {
    return E_NOTIMPL;
}

STDMETHODIMP TextureImpl::InitFromResource2(HMODULE, LPCTSTR, LPCTSTR) {
    return E_NOTIMPL;
}

STDMETHODIMP TextureImpl::Changed(BOOL pixels, BOOL) {
    SceneLock lock;
    if (pixels && sourceSurface_) {
        InitFromSurface(sourceSurface_);
    } else {
        ++version_;
        BumpAge();
    }
    return D3DRM_OK;
}

uint32_t TextureImpl::Sample(float u, float v, bool wrapU, bool wrapV, bool linear) const {
    if (width_ == 0 || height_ == 0 || rgba_.empty()) return 0xFFFFFFFFu;
    if (!std::isfinite(u)) u = 0.0f;
    if (!std::isfinite(v)) v = 0.0f;
    auto adj = [](float c, bool wrap) -> float {
        if (wrap) {
            c = c - std::floor(c);
            return c < 0.0f ? c + 1.0f : c;
        }
        if (c < 0.0f) c = c - std::floor(c); // D3DRM wraps UVs by default for tiled textures
        else if (c > 1.0f) c = c - std::floor(c);
        return std::max(0.0f, std::min(1.0f, c));
    };
    const float su = adj(u, wrapU);
    const float sv = adj(v, wrapV);

    auto fetch = [&](int ix, int iy) -> uint32_t {
        ix = ((ix % static_cast<int>(width_)) + static_cast<int>(width_)) % static_cast<int>(width_);
        iy = ((iy % static_cast<int>(height_)) + static_cast<int>(height_)) % static_cast<int>(height_);
        uint32_t col = rgba_[static_cast<size_t>(iy) * width_ + ix];
        if (decalTransparent_) {
            uint8_t tr = static_cast<uint8_t>((decalTransColor_ >> 16) & 0xFFu);
            uint8_t tg = static_cast<uint8_t>((decalTransColor_ >> 8) & 0xFFu);
            uint8_t tb = static_cast<uint8_t>(decalTransColor_ & 0xFFu);
            if ((col & 0xFFu) == tr && ((col >> 8) & 0xFFu) == tg && ((col >> 16) & 0xFFu) == tb) {
                return col & 0x00FFFFFFu;
            }
        }
        return col;
    };

    if (!linear) {
        int ix = static_cast<int>(su * static_cast<float>(width_));
        int iy = static_cast<int>(sv * static_cast<float>(height_));
        if (ix >= static_cast<int>(width_)) ix = static_cast<int>(width_) - 1;
        if (iy >= static_cast<int>(height_)) iy = static_cast<int>(height_) - 1;
        return fetch(ix, iy);
    }

    float fx = su * static_cast<float>(width_) - 0.5f;
    float fy = sv * static_cast<float>(height_) - 0.5f;
    int x0 = static_cast<int>(std::floor(fx));
    int y0 = static_cast<int>(std::floor(fy));
    float tx = fx - static_cast<float>(x0);
    float ty = fy - static_cast<float>(y0);
    uint32_t c00 = fetch(x0, y0);
    uint32_t c10 = fetch(x0 + 1, y0);
    uint32_t c01 = fetch(x0, y0 + 1);
    uint32_t c11 = fetch(x0 + 1, y0 + 1);

    auto bilerp = [&](int shift) -> uint8_t {
        float a = static_cast<float>((c00 >> shift) & 0xFFu);
        float b = static_cast<float>((c10 >> shift) & 0xFFu);
        float c = static_cast<float>((c01 >> shift) & 0xFFu);
        float d = static_cast<float>((c11 >> shift) & 0xFFu);
        float top = a + (b - a) * tx;
        float bot = c + (d - c) * tx;
        float res = top + (bot - top) * ty;
        return static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, res + 0.5f)));
    };
    return PackRGBA(bilerp(0), bilerp(8), bilerp(16), bilerp(24));
}

// =============================================================================
// FaceImpl
// =============================================================================
FaceImpl::FaceImpl(Direct3DRMImpl* owner, MeshBuilderImpl* parentBuilder)
    : ObjectBase(owner, ObjKind::Face, "Face"), builder_(parentBuilder) {}

FaceImpl::~FaceImpl() {
    if (texture_) texture_->BaseRelease();
    if (material_) material_->BaseRelease();
}

HRESULT FaceImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject || riid == D3DRM_IID_IDirect3DRMFace) {
        *ppv = static_cast<IDirect3DRMFace*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMFace2) {
        *ppv = AsFace2();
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

HRESULT FaceImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new FaceImpl(owner_, nullptr);
    CopyObjectStateTo(c);
    // Copy geometry as standalone vertices
    for (size_t i = 0; i < vIndices_.size(); ++i) {
        D3DVECTOR v{ 0, 0, 0 }, n{ 0, 1, 0 };
        GetVertex(static_cast<DWORD>(i), &v, &n);
        c->AddVertex(v.x, v.y, v.z);
        D3DVALUE u = 0, vv = 0;
        if (SUCCEEDED(GetTextureCoordinates(static_cast<DWORD>(i), &u, &vv))) {
            c->SetTextureCoordinates(static_cast<DWORD>(i), u, vv);
        }
    }
    c->color_ = color_;
    c->colorSet_ = colorSet_;
    if (texture_) { c->texture_ = texture_; texture_->BaseAddRef(); }
    if (material_) { c->material_ = material_; material_->BaseAddRef(); }
    c->wrapU_ = wrapU_;
    c->wrapV_ = wrapV_;
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP FaceImpl::AddVertex(D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    if (builder_) {
        int vi = builder_->AddVertex(x, y, z);
        vIndices_.push_back(static_cast<DWORD>(vi));
        nIndices_.push_back(UINT32_MAX);
    } else {
        DWORD vi = static_cast<DWORD>(localVertices_.size());
        localVertices_.push_back({ x, y, z });
        localNormals_.push_back({ 0, 0, 0 });
        localUVs_.push_back({ 0.0f, 0.0f });
        localUVSet_.push_back(false);
        vIndices_.push_back(vi);
        nIndices_.push_back(UINT32_MAX);
    }
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::AddVertexAndNormalIndexed(DWORD vertex, DWORD normal) {
    SceneLock lock;
    vIndices_.push_back(vertex);
    nIndices_.push_back(normal);
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) {
    SceneLock lock;
    color_ = D3DRMCreateColorRGB(r, g, b);
    colorSet_ = true;
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::SetColor(D3DCOLOR c) {
    SceneLock lock;
    color_ = c;
    colorSet_ = true;
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::SetTexture(LPDIRECT3DRMTEXTURE t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    if (texture_) texture_->BaseRelease();
    texture_ = tex;
    if (texture_) texture_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::SetTextureCoordinates(DWORD vertex, D3DVALUE u, D3DVALUE v) {
    SceneLock lock;
    if (vertex >= vIndices_.size()) return D3DRMERR_BADVALUE;
    if (builder_) {
        return builder_->SetTextureCoordinates(vIndices_[vertex], u, v);
    }
    if (vertex < localUVs_.size()) {
        localUVs_[vertex] = { u, v };
        localUVSet_[vertex] = true;
    }
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::SetMaterial(LPDIRECT3DRMMATERIAL m) {
    SceneLock lock;
    auto* mat = UnwrapAs<MaterialImpl>(m, ObjKind::Material);
    if (material_) material_->BaseRelease();
    material_ = mat;
    if (material_) material_->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::SetTextureTopology(BOOL wu, BOOL wv) {
    SceneLock lock;
    wrapU_ = wu;
    wrapV_ = wv;
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetVertex(DWORD index, D3DVECTOR* vertex, D3DVECTOR* normal) {
    SceneLock lock;
    if (index >= vIndices_.size()) return D3DRMERR_BADVALUE;
    DWORD vi = vIndices_[index];
    DWORD ni = index < nIndices_.size() ? nIndices_[index] : UINT32_MAX;
    if (builder_) {
        if (vertex) {
            *vertex = (vi < builder_->vertices_.size()) ? builder_->vertices_[vi] : D3DVECTOR{ 0, 0, 0 };
        }
        if (normal) {
            if (ni != UINT32_MAX && ni < builder_->normals_.size()) {
                *normal = builder_->normals_[ni];
            } else {
                GetNormal(normal);
            }
        }
    } else {
        if (vertex) *vertex = (vi < localVertices_.size()) ? localVertices_[vi] : D3DVECTOR{ 0, 0, 0 };
        if (normal) {
            if (ni != UINT32_MAX && ni < localNormals_.size()) *normal = localNormals_[ni];
            else GetNormal(normal);
        }
    }
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetVertices(DWORD* vertex_count, D3DVECTOR* coords, D3DVECTOR* normals) {
    SceneLock lock;
    if (!vertex_count) return E_POINTER;
    *vertex_count = static_cast<DWORD>(vIndices_.size());
    for (DWORD i = 0; i < vIndices_.size(); ++i) {
        D3DVECTOR v{}, n{};
        GetVertex(i, coords ? &v : nullptr, normals ? &n : nullptr);
        if (coords) coords[i] = v;
        if (normals) normals[i] = n;
    }
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetTextureCoordinates(DWORD vertex, D3DVALUE* u, D3DVALUE* v) {
    SceneLock lock;
    if (vertex >= vIndices_.size()) return D3DRMERR_BADVALUE;
    if (builder_) {
        return builder_->GetTextureCoordinates(vIndices_[vertex], u, v);
    }
    if (vertex < localUVs_.size()) {
        if (u) *u = localUVs_[vertex].first;
        if (v) *v = localUVs_[vertex].second;
        return D3DRM_OK;
    }
    if (u) *u = 0.0f;
    if (v) *v = 0.0f;
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetTextureTopology(BOOL* wu, BOOL* wv) {
    SceneLock lock;
    if (wu) *wu = wrapU_;
    if (wv) *wv = wrapV_;
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetNormal(D3DVECTOR* n) {
    SceneLock lock;
    if (!n) return E_POINTER;
    if (vIndices_.size() < 3) {
        *n = { 0.0f, 1.0f, 0.0f };
        return D3DRM_OK;
    }
    D3DVECTOR v0{}, v1{}, v2{};
    GetVertex(0, &v0, nullptr);
    GetVertex(1, &v1, nullptr);
    GetVertex(2, &v2, nullptr);
    D3DVECTOR e1, e2;
    D3DRMVectorSubtract(&e1, &v1, &v0);
    D3DRMVectorSubtract(&e2, &v2, &v0);
    // Left-handed CW winding: e1 x e2 points outward!
    D3DRMVectorCrossProduct(n, &e1, &e2);
    if (!D3DRMVectorNormalize(n)) {
        *n = { 0.0f, 1.0f, 0.0f };
    }
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetTexture(LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (texture_) {
        *out = texture_->AsTexture1();
        texture_->BaseAddRef();
        return D3DRM_OK;
    }
    *out = nullptr;
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::GetMaterial(LPDIRECT3DRMMATERIAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (material_) {
        *out = material_->AsMaterial1();
        material_->BaseAddRef();
        return D3DRM_OK;
    }
    *out = nullptr;
    return D3DRM_OK;
}

STDMETHODIMP_(int) FaceImpl::GetVertexIndex(DWORD which) {
    SceneLock lock;
    if (which >= vIndices_.size()) return -1;
    return static_cast<int>(vIndices_[which]);
}

STDMETHODIMP_(int) FaceImpl::GetTextureCoordinateIndex(DWORD which) {
    SceneLock lock;
    if (which >= vIndices_.size()) return -1;
    return static_cast<int>(vIndices_[which]);
}

STDMETHODIMP FaceImpl::Face2Shim::SetTexture(LPDIRECT3DRMTEXTURE3 t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    return self->SetTexture(tex ? tex->AsTexture1() : nullptr);
}

STDMETHODIMP FaceImpl::Face2Shim::SetMaterial(LPDIRECT3DRMMATERIAL2 m) {
    SceneLock lock;
    auto* mat = UnwrapAs<MaterialImpl>(m, ObjKind::Material);
    return self->SetMaterial(mat ? mat->AsMaterial1() : nullptr);
}

STDMETHODIMP FaceImpl::Face2Shim::GetTexture(LPDIRECT3DRMTEXTURE3* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->texture_) {
        *out = self->texture_->AsTexture3();
        self->texture_->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

STDMETHODIMP FaceImpl::Face2Shim::GetMaterial(LPDIRECT3DRMMATERIAL2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (self->material_) {
        *out = static_cast<LPDIRECT3DRMMATERIAL2>(self->material_);
        self->material_->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

// =============================================================================
// MeshImpl
// =============================================================================
MeshImpl::MeshImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::Mesh, "Mesh") {}

MeshImpl::~MeshImpl() {
    for (auto& g : groups_) {
        if (g.material) g.material->BaseRelease();
        if (g.texture) g.texture->BaseRelease();
    }
}

HRESULT MeshImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMVisual || riid == D3DRM_IID_IDirect3DRMMesh) {
        *ppv = static_cast<IDirect3DRMMesh*>(this);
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

HRESULT MeshImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new MeshImpl(owner_);
    CopyObjectStateTo(c);
    c->groups_ = groups_;
    for (auto& g : c->groups_) {
        if (g.material) g.material->BaseAddRef();
        if (g.texture) g.texture->BaseAddRef();
    }
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP MeshImpl::Scale(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) {
    SceneLock lock;
    for (auto& g : groups_) {
        for (auto& v : g.vertices) {
            v.position.x *= sx;
            v.position.y *= sy;
            v.position.z *= sz;
        }
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::Translate(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) {
    SceneLock lock;
    for (auto& g : groups_) {
        for (auto& v : g.vertices) {
            v.position.x += tx;
            v.position.y += ty;
            v.position.z += tz;
        }
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::GetBox(D3DRMBOX* box) {
    SceneLock lock;
    if (!box) return E_POINTER;
    bool any = false;
    D3DVECTOR mn{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
    D3DVECTOR mx{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
    for (const auto& g : groups_) {
        for (const auto& v : g.vertices) {
            any = true;
            mn.x = std::min(mn.x, v.position.x); mn.y = std::min(mn.y, v.position.y); mn.z = std::min(mn.z, v.position.z);
            mx.x = std::max(mx.x, v.position.x); mx.y = std::max(mx.y, v.position.y); mx.z = std::max(mx.z, v.position.z);
        }
    }
    if (!any) {
        box->min = { 0, 0, 0 };
        box->max = { 0, 0, 0 };
    } else {
        box->min = mn;
        box->max = mx;
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::AddGroup(unsigned vCount, unsigned fCount, unsigned vPerFace, unsigned* fData, D3DRMGROUPINDEX* returnId) {
    SceneLock lock;
    MeshGroup g;
    g.vertices.resize(vCount);
    for (auto& v : g.vertices) {
        v.position = { 0, 0, 0 };
        v.normal = { 0, 1, 0 };
        v.tu = 0.0f; v.tv = 0.0f;
        v.color = 0xFFFFFFFFu;
    }
    g.fCount = fCount;
    g.vPerFace = vPerFace;
    if (fData && fCount > 0) {
        if (vPerFace > 0) {
            g.faceData.assign(fData, fData + static_cast<size_t>(fCount) * vPerFace);
        } else {
            size_t pos = 0;
            for (unsigned f = 0; f < fCount; ++f) {
                unsigned cnt = fData[pos++];
                g.faceData.push_back(cnt);
                for (unsigned k = 0; k < cnt; ++k) {
                    g.faceData.push_back(fData[pos++]);
                }
            }
        }
    }
    D3DRMGROUPINDEX id = static_cast<D3DRMGROUPINDEX>(groups_.size());
    groups_.push_back(std::move(g));
    if (returnId) *returnId = id;
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::SetVertices(D3DRMGROUPINDEX id, unsigned index, unsigned count, D3DRMVERTEX* values) {
    SceneLock lock;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size() || !values) return D3DRMERR_BADVALUE;
    auto& g = groups_[id];
    const size_t end = static_cast<size_t>(index) + static_cast<size_t>(count);
    if (end < index || end > 2000000u) return D3DRMERR_BADVALUE;
    if (end > g.vertices.size()) g.vertices.resize(end);
    if (count > 0) std::memcpy(g.vertices.data() + index, values, static_cast<size_t>(count) * sizeof(D3DRMVERTEX));
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::SetGroupColor(D3DRMGROUPINDEX id, D3DCOLOR value) {
    SceneLock lock;
    if (id == D3DRMGROUP_ALLGROUPS) {
        for (auto& g : groups_) g.color = value;
        return D3DRM_OK;
    }
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMERR_BADVALUE;
    groups_[id].color = value;
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::SetGroupColorRGB(D3DRMGROUPINDEX id, D3DVALUE r, D3DVALUE g, D3DVALUE b) {
    SceneLock lock;
    return SetGroupColor(id, D3DRMCreateColorRGB(r, g, b));
}

STDMETHODIMP MeshImpl::SetGroupMapping(D3DRMGROUPINDEX id, D3DRMMAPPING value) {
    SceneLock lock;
    if (id == D3DRMGROUP_ALLGROUPS) {
        for (auto& g : groups_) g.mapping = value;
        return D3DRM_OK;
    }
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMERR_BADVALUE;
    groups_[id].mapping = value;
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::SetGroupQuality(D3DRMGROUPINDEX id, D3DRMRENDERQUALITY value) {
    SceneLock lock;
    if (id == D3DRMGROUP_ALLGROUPS) {
        for (auto& g : groups_) g.quality = value;
        return D3DRM_OK;
    }
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMERR_BADVALUE;
    groups_[id].quality = value;
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::SetGroupMaterial(D3DRMGROUPINDEX id, LPDIRECT3DRMMATERIAL value) {
    SceneLock lock;
    auto* mat = UnwrapAs<MaterialImpl>(value, ObjKind::Material);
    auto setOne = [&](MeshGroup& g) {
        if (g.material) g.material->BaseRelease();
        g.material = mat;
        if (g.material) g.material->BaseAddRef();
    };
    if (id == D3DRMGROUP_ALLGROUPS) {
        for (auto& g : groups_) setOne(g);
        return D3DRM_OK;
    }
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMERR_BADVALUE;
    setOne(groups_[id]);
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::SetGroupTexture(D3DRMGROUPINDEX id, LPDIRECT3DRMTEXTURE value) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(value, ObjKind::Texture);
    auto setOne = [&](MeshGroup& g) {
        if (g.texture) g.texture->BaseRelease();
        g.texture = tex;
        if (g.texture) g.texture->BaseAddRef();
    };
    if (id == D3DRMGROUP_ALLGROUPS) {
        for (auto& g : groups_) setOne(g);
        return D3DRM_OK;
    }
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMERR_BADVALUE;
    setOne(groups_[id]);
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::GetGroup(D3DRMGROUPINDEX id, unsigned* vCount, unsigned* fCount, unsigned* vPerFace, DWORD* fDataSize, unsigned* fData) {
    SceneLock lock;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMERR_BADVALUE;
    const auto& g = groups_[id];
    if (vCount) *vCount = static_cast<unsigned>(g.vertices.size());
    if (fCount) *fCount = g.fCount;
    if (vPerFace) *vPerFace = g.vPerFace;
    if (fDataSize) {
        if (fData && *fDataSize >= g.faceData.size()) {
            std::memcpy(fData, g.faceData.data(), g.faceData.size() * sizeof(unsigned));
        }
        *fDataSize = static_cast<DWORD>(g.faceData.size());
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::GetVertices(D3DRMGROUPINDEX id, DWORD index, DWORD count, D3DRMVERTEX* returnPtr) {
    SceneLock lock;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size() || !returnPtr) return D3DRMERR_BADVALUE;
    const auto& g = groups_[id];
    if (index > g.vertices.size() || count > g.vertices.size() - index) return D3DRMERR_BADVALUE;
    if (count > 0) std::memcpy(returnPtr, g.vertices.data() + index, static_cast<size_t>(count) * sizeof(D3DRMVERTEX));
    return D3DRM_OK;
}

STDMETHODIMP_(D3DCOLOR) MeshImpl::GetGroupColor(D3DRMGROUPINDEX id) {
    SceneLock lock;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return 0xFFFFFFFFu;
    return groups_[id].color;
}

STDMETHODIMP_(D3DRMMAPPING) MeshImpl::GetGroupMapping(D3DRMGROUPINDEX id) {
    SceneLock lock;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return 0;
    return groups_[id].mapping;
}

STDMETHODIMP_(D3DRMRENDERQUALITY) MeshImpl::GetGroupQuality(D3DRMGROUPINDEX id) {
    SceneLock lock;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) return D3DRMRENDER_GOURAUD;
    return groups_[id].quality;
}

STDMETHODIMP MeshImpl::GetGroupMaterial(D3DRMGROUPINDEX id, LPDIRECT3DRMMATERIAL* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) { *out = nullptr; return D3DRMERR_BADVALUE; }
    if (groups_[id].material) {
        *out = groups_[id].material->AsMaterial1();
        groups_[id].material->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshImpl::GetGroupTexture(D3DRMGROUPINDEX id, LPDIRECT3DRMTEXTURE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (id < 0 || static_cast<size_t>(id) >= groups_.size()) { *out = nullptr; return D3DRMERR_BADVALUE; }
    if (groups_[id].texture) {
        *out = groups_[id].texture->AsTexture1();
        groups_[id].texture->BaseAddRef();
    } else {
        *out = nullptr;
    }
    return D3DRM_OK;
}

void MeshImpl::BuildRenderBatches(std::vector<RenderBatch>& out, D3DCOLOR frameColor, TextureImpl* frameTex, MaterialImpl* frameMat, D3DRMMATERIALMODE matMode, bool zbuffer) const {
    for (const auto& g : groups_) {
        if (g.vertices.empty() || g.faceData.empty()) continue;
        RenderBatch batch;
        batch.quality = g.quality;
        batch.defaultColor = (matMode == D3DRMMATERIAL_FROMFRAME) ? frameColor : g.color;
        batch.texture = (matMode == D3DRMMATERIAL_FROMFRAME && frameTex) ? frameTex : g.texture;
        batch.material = (matMode == D3DRMMATERIAL_FROMFRAME && frameMat) ? frameMat : g.material;
        batch.wrapU = (g.mapping & D3DRMMAP_WRAPU) != 0;
        batch.wrapV = (g.mapping & D3DRMMAP_WRAPV) != 0;
        batch.perspective = (g.mapping & D3DRMMAP_PERSPCORRECT) != 0;
        batch.zbuffer = zbuffer;
        batch.vertices.reserve(g.vertices.size());
        for (const auto& v : g.vertices) {
            RenderVertex rv;
            rv.pos = v.position;
            rv.normal = v.normal;
            rv.u = v.tu;
            rv.v = v.tv;
            rv.color = batch.defaultColor;
            batch.vertices.push_back(rv);
        }
        if (g.vPerFace >= 3) {
            for (unsigned f = 0; f < g.fCount; ++f) {
                size_t base = static_cast<size_t>(f) * g.vPerFace;
                if (base + g.vPerFace > g.faceData.size()) break;
                for (unsigned k = 1; k + 1 < g.vPerFace; ++k) {
                    batch.indices.push_back(g.faceData[base]);
                    batch.indices.push_back(g.faceData[base + k]);
                    batch.indices.push_back(g.faceData[base + k + 1]);
                }
            }
        } else {
            size_t pos = 0;
            for (unsigned f = 0; f < g.fCount && pos < g.faceData.size(); ++f) {
                unsigned cnt = g.faceData[pos++];
                if (pos + cnt > g.faceData.size()) break;
                for (unsigned k = 1; k + 1 < cnt; ++k) {
                    batch.indices.push_back(g.faceData[pos]);
                    batch.indices.push_back(g.faceData[pos + k]);
                    batch.indices.push_back(g.faceData[pos + k + 1]);
                }
                pos += cnt;
            }
        }
        if (!batch.indices.empty()) out.push_back(std::move(batch));
    }
}

// =============================================================================
// MeshBuilderImpl
// =============================================================================
MeshBuilderImpl::MeshBuilderImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::MeshBuilder, "MeshBuilder") {}

MeshBuilderImpl::~MeshBuilderImpl() {
    for (auto* f : faces_) {
        f->builder_ = nullptr;
        f->BaseRelease();
    }
    for (auto* sm : subMeshes_) {
        sm->parentMesh_ = nullptr;
        sm->BaseRelease();
    }
    if (defaultTexture_) defaultTexture_->BaseRelease();
    if (defaultMaterial_) defaultMaterial_->BaseRelease();
}

HRESULT MeshBuilderImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMVisual ||
        riid == D3DRM_IID_IDirect3DRMMeshBuilder || riid == D3DRM_IID_IDirect3DRMMeshBuilder2) {
        *ppv = static_cast<IDirect3DRMMeshBuilder2*>(this);
        BaseAddRef();
        return S_OK;
    }
    if (riid == D3DRM_IID_IDirect3DRMMeshBuilder3) {
        *ppv = AsMB3();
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

void MeshBuilderImpl::CopyFrom(const MeshBuilderImpl& src) {
    vertices_ = src.vertices_;
    normals_ = src.normals_;
    uvs_ = src.uvs_;
    vertexColors_ = src.vertexColors_;
    colorSource_ = src.colorSource_;
    quality_ = src.quality_;
    perspective_ = src.perspective_;
    defaultColor_ = src.defaultColor_;
    wrapU_ = src.wrapU_;
    wrapV_ = src.wrapV_;
    enableFlags_ = src.enableFlags_;
    if (defaultTexture_) { defaultTexture_->BaseRelease(); defaultTexture_ = nullptr; }
    if (src.defaultTexture_) { defaultTexture_ = src.defaultTexture_; defaultTexture_->BaseAddRef(); }
    if (defaultMaterial_) { defaultMaterial_->BaseRelease(); defaultMaterial_ = nullptr; }
    if (src.defaultMaterial_) { defaultMaterial_ = src.defaultMaterial_; defaultMaterial_->BaseAddRef(); }
    for (auto* f : faces_) { f->builder_ = nullptr; f->BaseRelease(); }
    faces_.clear();
    for (auto* sf : src.faces_) {
        auto* nf = new FaceImpl(owner_, this);
        nf->vIndices_ = sf->vIndices_;
        nf->nIndices_ = sf->nIndices_;
        nf->color_ = sf->color_;
        nf->colorSet_ = sf->colorSet_;
        nf->wrapU_ = sf->wrapU_;
        nf->wrapV_ = sf->wrapV_;
        if (sf->texture_) { nf->texture_ = sf->texture_; nf->texture_->BaseAddRef(); }
        if (sf->material_) { nf->material_ = sf->material_; nf->material_->BaseAddRef(); }
        faces_.push_back(nf);
    }
    for (auto* sm : subMeshes_) { sm->parentMesh_ = nullptr; sm->BaseRelease(); }
    subMeshes_.clear();
    for (auto* ssm : src.subMeshes_) {
        auto* nsm = new MeshBuilderImpl(owner_);
        nsm->CopyFrom(*ssm);
        nsm->parentMesh_ = this;
        subMeshes_.push_back(nsm);
    }
}

HRESULT MeshBuilderImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new MeshBuilderImpl(owner_);
    CopyObjectStateTo(c);
    c->CopyFrom(*this);
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP MeshBuilderImpl::Load(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURECALLBACK cb, LPVOID lpArg) {
    return LoadXIntoMeshBuilder(owner_, this, filename, name, loadflags, cb, lpArg);
}

STDMETHODIMP MeshBuilderImpl::Save(const char*, D3DRMXOFFORMAT, D3DRMSAVEOPTIONS) {
    return E_NOTIMPL;
}

STDMETHODIMP MeshBuilderImpl::Scale(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) {
    SceneLock lock;
    for (auto& v : vertices_) {
        v.x *= sx; v.y *= sy; v.z *= sz;
    }
    for (auto* sm : subMeshes_) sm->Scale(sx, sy, sz);
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::Translate(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) {
    SceneLock lock;
    for (auto& v : vertices_) {
        v.x += tx; v.y += ty; v.z += tz;
    }
    for (auto* sm : subMeshes_) sm->Translate(tx, ty, tz);
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::GetBox(D3DRMBOX* box) {
    SceneLock lock;
    if (!box) return E_POINTER;
    bool any = false;
    D3DVECTOR mn{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
    D3DVECTOR mx{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
    for (const auto& v : vertices_) {
        any = true;
        mn.x = std::min(mn.x, v.x); mn.y = std::min(mn.y, v.y); mn.z = std::min(mn.z, v.z);
        mx.x = std::max(mx.x, v.x); mx.y = std::max(mx.y, v.y); mx.z = std::max(mx.z, v.z);
    }
    for (auto* sm : subMeshes_) {
        D3DRMBOX sb{};
        if (SUCCEEDED(sm->GetBox(&sb)) && !sm->vertices_.empty()) {
            any = true;
            mn.x = std::min(mn.x, sb.min.x); mn.y = std::min(mn.y, sb.min.y); mn.z = std::min(mn.z, sb.min.z);
            mx.x = std::max(mx.x, sb.max.x); mx.y = std::max(mx.y, sb.max.y); mx.z = std::max(mx.z, sb.max.z);
        }
    }
    if (!any) {
        box->min = { 0, 0, 0 };
        box->max = { 0, 0, 0 };
    } else {
        box->min = mn;
        box->max = mx;
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::AddMesh(LPDIRECT3DRMMESH mesh) {
    SceneLock lock;
    auto* m = UnwrapAs<MeshImpl>(mesh, ObjKind::Mesh);
    if (!m) return D3DRMERR_BADOBJECT;
    for (const auto& g : m->groups_) {
        DWORD vBase = static_cast<DWORD>(vertices_.size());
        DWORD nBase = static_cast<DWORD>(normals_.size());
        for (const auto& v : g.vertices) {
            int vi = AddVertex(v.position.x, v.position.y, v.position.z);
            AddNormal(v.normal.x, v.normal.y, v.normal.z);
            SetTextureCoordinates(static_cast<DWORD>(vi), v.tu, v.tv);
            SetVertexColor(static_cast<DWORD>(vi), v.color);
        }
        auto emitPoly = [&](const unsigned* idx, unsigned cnt) {
            if (cnt < 3) return;
            auto* f = new FaceImpl(owner_, this);
            for (unsigned k = 0; k < cnt; ++k) {
                f->vIndices_.push_back(vBase + idx[k]);
                f->nIndices_.push_back(nBase + idx[k]);
            }
            f->color_ = g.color;
            f->colorSet_ = true;
            if (g.texture) { f->texture_ = g.texture; f->texture_->BaseAddRef(); }
            if (g.material) { f->material_ = g.material; f->material_->BaseAddRef(); }
            faces_.push_back(f);
        };
        if (g.vPerFace >= 3) {
            for (unsigned fi = 0; fi < g.fCount; ++fi) {
                size_t off = static_cast<size_t>(fi) * g.vPerFace;
                if (off + g.vPerFace <= g.faceData.size()) emitPoly(&g.faceData[off], g.vPerFace);
            }
        } else {
            size_t pos = 0;
            for (unsigned fi = 0; fi < g.fCount && pos < g.faceData.size(); ++fi) {
                unsigned cnt = g.faceData[pos++];
                if (pos + cnt <= g.faceData.size()) emitPoly(&g.faceData[pos], cnt);
                pos += cnt;
            }
        }
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::AddMeshBuilder(LPDIRECT3DRMMESHBUILDER mb) {
    SceneLock lock;
    auto* src = UnwrapAs<MeshBuilderImpl>(mb, ObjKind::MeshBuilder);
    if (!src) return D3DRMERR_BADOBJECT;
    DWORD vBase = static_cast<DWORD>(vertices_.size());
    DWORD nBase = static_cast<DWORD>(normals_.size());
    for (size_t i = 0; i < src->vertices_.size(); ++i) {
        int vi = AddVertex(src->vertices_[i].x, src->vertices_[i].y, src->vertices_[i].z);
        if (i < src->uvs_.size()) uvs_[vi] = src->uvs_[i];
        if (i < src->vertexColors_.size()) vertexColors_[vi] = src->vertexColors_[i];
    }
    for (const auto& n : src->normals_) AddNormal(n.x, n.y, n.z);
    for (auto* sf : src->faces_) {
        auto* nf = new FaceImpl(owner_, this);
        for (DWORD vi : sf->vIndices_) nf->vIndices_.push_back(vBase + vi);
        for (DWORD ni : sf->nIndices_) nf->nIndices_.push_back(ni == UINT32_MAX ? UINT32_MAX : nBase + ni);
        nf->color_ = sf->color_;
        nf->colorSet_ = sf->colorSet_;
        if (sf->texture_) { nf->texture_ = sf->texture_; nf->texture_->BaseAddRef(); }
        if (sf->material_) { nf->material_ = sf->material_; nf->material_->BaseAddRef(); }
        faces_.push_back(nf);
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::AddFrame(LPDIRECT3DRMFRAME frame) {
    SceneLock lock;
    auto* f = UnwrapAs<FrameImpl>(frame, ObjKind::Frame);
    if (!f) return D3DRMERR_BADOBJECT;
    for (auto* vis : f->visuals_) {
        if (auto* mb = UnwrapAs<MeshBuilderImpl>(vis, ObjKind::MeshBuilder)) {
            AddMeshBuilder(mb->AsMB1());
        } else if (auto* m = UnwrapAs<MeshImpl>(vis, ObjKind::Mesh)) {
            AddMesh(m);
        }
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::AddFace(LPDIRECT3DRMFACE face) {
    SceneLock lock;
    auto* f = UnwrapAs<FaceImpl>(face, ObjKind::Face);
    if (!f) return D3DRMERR_BADOBJECT;
    if (f->builder_ == this) return D3DRM_OK;
    if (f->builder_ != nullptr) return D3DRMERR_FACEUSED;
    // Absorb standalone vertices into this MeshBuilder
    std::vector<DWORD> newV, newN;
    newV.reserve(f->vIndices_.size());
    newN.reserve(f->vIndices_.size());
    for (size_t i = 0; i < f->vIndices_.size(); ++i) {
        DWORD lvi = f->vIndices_[i];
        D3DVECTOR pos = lvi < f->localVertices_.size() ? f->localVertices_[lvi] : D3DVECTOR{ 0, 0, 0 };
        int vi = AddVertex(pos.x, pos.y, pos.z);
        if (lvi < f->localUVSet_.size() && f->localUVSet_[lvi]) {
            SetTextureCoordinates(static_cast<DWORD>(vi), f->localUVs_[lvi].first, f->localUVs_[lvi].second);
        }
        newV.push_back(static_cast<DWORD>(vi));
        DWORD lni = i < f->nIndices_.size() ? f->nIndices_[i] : UINT32_MAX;
        if (lni != UINT32_MAX && lni < f->localNormals_.size()) {
            int ni = AddNormal(f->localNormals_[lni].x, f->localNormals_[lni].y, f->localNormals_[lni].z);
            newN.push_back(static_cast<DWORD>(ni));
        } else {
            newN.push_back(UINT32_MAX);
        }
    }
    f->localVertices_.clear();
    f->localNormals_.clear();
    f->localUVs_.clear();
    f->localUVSet_.clear();
    f->vIndices_ = std::move(newV);
    f->nIndices_ = std::move(newN);
    f->builder_ = this;
    f->BaseAddRef();
    faces_.push_back(f);
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::AddFaces(DWORD vcount, D3DVECTOR* vertices, DWORD ncount, D3DVECTOR* normals, DWORD* data, LPDIRECT3DRMFACEARRAY* outFaces) {
    SceneLock lock;
    DWORD vBase = static_cast<DWORD>(vertices_.size());
    DWORD nBase = static_cast<DWORD>(normals_.size());
    if (vertices && vcount > 0) {
        for (DWORD i = 0; i < vcount; ++i) {
            AddVertex(vertices[i].x, vertices[i].y, vertices[i].z);
        }
    }
    if (normals && ncount > 0) {
        for (DWORD i = 0; i < ncount; ++i) {
            AddNormal(normals[i].x, normals[i].y, normals[i].z);
        }
    }
    ArrayImpl<IDirect3DRMFaceArray, LPDIRECT3DRMFACE, D3DRM_IID_IDirect3DRMFaceArray>* arr = nullptr;
    if (outFaces) {
        arr = new ArrayImpl<IDirect3DRMFaceArray, LPDIRECT3DRMFACE, D3DRM_IID_IDirect3DRMFaceArray>();
    }
    if (data) {
        size_t pos = 0;
        while (data[pos] != 0) {
            DWORD cnt = data[pos++];
            auto* f = new FaceImpl(owner_, this);
            for (DWORD k = 0; k < cnt; ++k) {
                DWORD vi = data[pos++];
                f->vIndices_.push_back(vBase + vi);
                if (ncount > 0) {
                    DWORD ni = data[pos++];
                    f->nIndices_.push_back(nBase + ni);
                } else {
                    f->nIndices_.push_back(UINT32_MAX);
                }
            }
            faces_.push_back(f);
            if (arr) arr->PushAddRef(static_cast<LPDIRECT3DRMFACE>(f));
        }
    }
    if (outFaces) *outFaces = arr;
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::ReserveSpace(DWORD vc, DWORD nc, DWORD fc) {
    SceneLock lock;
    vertices_.reserve(vc);
    uvs_.reserve(vc);
    vertexColors_.reserve(vc);
    normals_.reserve(nc);
    faces_.reserve(fc);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetColorRGB(D3DVALUE r, D3DVALUE g, D3DVALUE b) {
    SceneLock lock;
    return SetColor(D3DRMCreateColorRGB(r, g, b));
}

STDMETHODIMP MeshBuilderImpl::SetColor(D3DCOLOR c) {
    SceneLock lock;
    defaultColor_ = c;
    for (auto* f : faces_) f->SetColor(c);
    for (auto* sm : subMeshes_) sm->SetColor(c);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetTexture(LPDIRECT3DRMTEXTURE t) {
    SceneLock lock;
    auto* tex = UnwrapAs<TextureImpl>(t, ObjKind::Texture);
    if (defaultTexture_) defaultTexture_->BaseRelease();
    defaultTexture_ = tex;
    if (defaultTexture_) defaultTexture_->BaseAddRef();
    for (auto* f : faces_) f->SetTexture(t);
    for (auto* sm : subMeshes_) sm->SetTexture(t);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetMaterial(LPDIRECT3DRMMATERIAL m) {
    SceneLock lock;
    auto* mat = UnwrapAs<MaterialImpl>(m, ObjKind::Material);
    if (defaultMaterial_) defaultMaterial_->BaseRelease();
    defaultMaterial_ = mat;
    if (defaultMaterial_) defaultMaterial_->BaseAddRef();
    for (auto* f : faces_) f->SetMaterial(m);
    for (auto* sm : subMeshes_) sm->SetMaterial(m);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetTextureTopology(BOOL wu, BOOL wv) {
    SceneLock lock;
    wrapU_ = wu;
    wrapV_ = wv;
    for (auto* f : faces_) f->SetTextureTopology(wu, wv);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetVertex(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    if (index >= vertices_.size()) return D3DRMERR_BADVALUE;
    vertices_[index] = { x, y, z };
    BumpAge();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetNormal(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    if (index >= normals_.size()) return D3DRMERR_BADVALUE;
    normals_[index] = { x, y, z };
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetTextureCoordinates(DWORD index, D3DVALUE u, D3DVALUE v) {
    SceneLock lock;
    if (index >= uvs_.size()) {
        if (index < vertices_.size()) uvs_.resize(vertices_.size(), { 0.0f, 0.0f });
        else return D3DRMERR_BADVALUE;
    }
    uvs_[index] = { u, v };
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetVertexColor(DWORD index, D3DCOLOR c) {
    SceneLock lock;
    if (index >= vertexColors_.size()) return D3DRMERR_BADVALUE;
    vertexColors_[index] = c;
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::SetVertexColorRGB(DWORD index, D3DVALUE r, D3DVALUE g, D3DVALUE b) {
    SceneLock lock;
    return SetVertexColor(index, D3DRMCreateColorRGB(r, g, b));
}

STDMETHODIMP MeshBuilderImpl::GetFaces(LPDIRECT3DRMFACEARRAY* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* arr = new ArrayImpl<IDirect3DRMFaceArray, LPDIRECT3DRMFACE, D3DRM_IID_IDirect3DRMFaceArray>();
    for (auto* f : faces_) arr->PushAddRef(static_cast<LPDIRECT3DRMFACE>(f));
    *out = arr;
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::GetVertices(DWORD* vcount, D3DVECTOR* vertices, DWORD* ncount, D3DVECTOR* normals, DWORD* face_data_size, DWORD* face_data) {
    SceneLock lock;
    if (vcount) {
        if (vertices && *vcount >= vertices_.size() && !vertices_.empty()) {
            std::memcpy(vertices, vertices_.data(), vertices_.size() * sizeof(D3DVECTOR));
        }
        *vcount = static_cast<DWORD>(vertices_.size());
    }
    if (ncount) {
        if (normals && *ncount >= normals_.size() && !normals_.empty()) {
            std::memcpy(normals, normals_.data(), normals_.size() * sizeof(D3DVECTOR));
        }
        *ncount = static_cast<DWORD>(normals_.size());
    }
    if (face_data_size) {
        std::vector<DWORD> packed;
        bool hasNorms = !normals_.empty();
        for (auto* f : faces_) {
            packed.push_back(static_cast<DWORD>(f->vIndices_.size()));
            for (size_t i = 0; i < f->vIndices_.size(); ++i) {
                packed.push_back(f->vIndices_[i]);
                if (hasNorms) {
                    DWORD ni = (i < f->nIndices_.size() && f->nIndices_[i] != UINT32_MAX) ? f->nIndices_[i] : 0;
                    packed.push_back(ni);
                }
            }
        }
        packed.push_back(0);
        if (face_data && *face_data_size >= packed.size()) {
            std::memcpy(face_data, packed.data(), packed.size() * sizeof(DWORD));
        }
        *face_data_size = static_cast<DWORD>(packed.size());
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::GetTextureCoordinates(DWORD index, D3DVALUE* u, D3DVALUE* v) {
    SceneLock lock;
    if (index >= uvs_.size()) {
        if (u) *u = 0.0f;
        if (v) *v = 0.0f;
        return D3DRMERR_BADVALUE;
    }
    if (u) *u = uvs_[index].first;
    if (v) *v = uvs_[index].second;
    return D3DRM_OK;
}

STDMETHODIMP_(int) MeshBuilderImpl::AddVertex(D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    int idx = static_cast<int>(vertices_.size());
    vertices_.push_back({ x, y, z });
    uvs_.push_back({ 0.0f, 0.0f });
    vertexColors_.push_back(0xFFFFFFFFu);
    return idx;
}

STDMETHODIMP_(int) MeshBuilderImpl::AddNormal(D3DVALUE x, D3DVALUE y, D3DVALUE z) {
    SceneLock lock;
    int idx = static_cast<int>(normals_.size());
    normals_.push_back({ x, y, z });
    return idx;
}

STDMETHODIMP MeshBuilderImpl::CreateFace(LPDIRECT3DRMFACE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* f = new FaceImpl(owner_, this);
    faces_.push_back(f);
    f->BaseAddRef();
    *out = static_cast<LPDIRECT3DRMFACE>(f);
    return D3DRM_OK;
}

STDMETHODIMP_(D3DCOLOR) MeshBuilderImpl::GetVertexColor(DWORD index) {
    SceneLock lock;
    if (index >= vertexColors_.size()) return 0xFFFFFFFFu;
    return vertexColors_[index];
}

STDMETHODIMP MeshBuilderImpl::CreateMesh(LPDIRECT3DRMMESH* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* mesh = new MeshImpl(owner_);
    std::vector<RenderBatch> batches;
    BuildRenderBatches(batches, defaultColor_, defaultTexture_, defaultMaterial_, D3DRMMATERIAL_FROMMESH, true);
    for (const auto& b : batches) {
        if (b.indices.empty()) continue;
        std::vector<unsigned> fdata(b.indices.begin(), b.indices.end());
        D3DRMGROUPINDEX gid = 0;
        mesh->AddGroup(static_cast<unsigned>(b.vertices.size()),
                       static_cast<unsigned>(fdata.size() / 3),
                       3, fdata.data(), &gid);
        std::vector<D3DRMVERTEX> verts(b.vertices.size());
        for (size_t i = 0; i < b.vertices.size(); ++i) {
            verts[i].position = b.vertices[i].pos;
            verts[i].normal = b.vertices[i].normal;
            verts[i].tu = b.vertices[i].u;
            verts[i].tv = b.vertices[i].v;
            verts[i].color = b.vertices[i].color;
        }
        mesh->SetVertices(gid, 0, static_cast<unsigned>(verts.size()), verts.data());
        mesh->SetGroupColor(gid, b.defaultColor);
        mesh->SetGroupQuality(gid, b.quality);
        if (b.texture) mesh->SetGroupTexture(gid, b.texture->AsTexture1());
        if (b.material) mesh->SetGroupMaterial(gid, b.material->AsMaterial1());
    }
    *out = static_cast<LPDIRECT3DRMMESH>(mesh);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::GenerateNormals2(D3DVALUE, DWORD) {
    SceneLock lock;
    // Compute smooth per-vertex normals by averaging adjacent face normals
    normals_.assign(vertices_.size(), { 0.0f, 0.0f, 0.0f });
    for (auto* f : faces_) {
        D3DVECTOR fn{ 0, 1, 0 };
        f->GetNormal(&fn);
        f->nIndices_.resize(f->vIndices_.size());
        for (size_t i = 0; i < f->vIndices_.size(); ++i) {
            DWORD vi = f->vIndices_[i];
            if (vi < normals_.size()) {
                normals_[vi].x += fn.x;
                normals_[vi].y += fn.y;
                normals_[vi].z += fn.z;
                f->nIndices_[i] = vi;
            }
        }
    }
    for (auto& n : normals_) {
        if (!D3DRMVectorNormalize(&n)) n = { 0.0f, 1.0f, 0.0f };
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::GetFace(DWORD index, LPDIRECT3DRMFACE* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (index >= faces_.size()) { *out = nullptr; return D3DRMERR_BADVALUE; }
    *out = static_cast<LPDIRECT3DRMFACE>(faces_[index]);
    faces_[index]->BaseAddRef();
    return D3DRM_OK;
}

void MeshBuilderImpl::BuildRenderBatches(std::vector<RenderBatch>& out, D3DCOLOR frameColor, TextureImpl* frameTex, MaterialImpl* frameMat, D3DRMMATERIALMODE matMode, bool zbuffer) const {
    if (!(enableFlags_ & D3DRMMESHBUILDER_RENDERENABLE)) return;
    // Group faces by (texture, material, wrapU, wrapV) so batches stay compact
    struct Key {
        TextureImpl* tex;
        MaterialImpl* mat;
        bool wu, wv;
        bool operator<(const Key& o) const {
            if (tex != o.tex) return tex < o.tex;
            if (mat != o.mat) return mat < o.mat;
            if (wu != o.wu) return wu < o.wu;
            return wv < o.wv;
        }
    };
    std::map<Key, RenderBatch> grouped;
    for (auto* f : faces_) {
        if (f->vIndices_.size() < 3) continue;
        TextureImpl* tex = (matMode == D3DRMMATERIAL_FROMFRAME && frameTex) ? frameTex : (f->texture_ ? f->texture_ : defaultTexture_);
        MaterialImpl* mat = (matMode == D3DRMMATERIAL_FROMFRAME && frameMat) ? frameMat : (f->material_ ? f->material_ : defaultMaterial_);
        bool wu = f->wrapU_ || wrapU_;
        bool wv = f->wrapV_ || wrapV_;
        auto& batch = grouped[{ tex, mat, wu, wv }];
        if (batch.vertices.empty()) {
            batch.texture = tex;
            batch.material = mat;
            batch.quality = quality_;
            batch.defaultColor = (matMode == D3DRMMATERIAL_FROMFRAME) ? frameColor : defaultColor_;
            batch.wrapU = wu;
            batch.wrapV = wv;
            batch.perspective = (perspective_ != FALSE);
            batch.zbuffer = zbuffer;
        }
        D3DVECTOR faceNormal{ 0, 1, 0 };
        f->GetNormal(&faceNormal);
        D3DCOLOR faceCol = (matMode == D3DRMMATERIAL_FROMFRAME) ? frameColor : (f->colorSet_ ? f->color_ : defaultColor_);

        uint32_t baseIdx = static_cast<uint32_t>(batch.vertices.size());
        for (size_t i = 0; i < f->vIndices_.size(); ++i) {
            DWORD vi = f->vIndices_[i];
            DWORD ni = i < f->nIndices_.size() ? f->nIndices_[i] : UINT32_MAX;
            RenderVertex rv;
            rv.pos = (vi < vertices_.size()) ? vertices_[vi] : D3DVECTOR{ 0, 0, 0 };
            if (ni != UINT32_MAX && ni < normals_.size()) {
                rv.normal = normals_[ni];
            } else {
                rv.normal = faceNormal;
            }
            if (vi < uvs_.size()) {
                rv.u = uvs_[vi].first;
                rv.v = uvs_[vi].second;
            }
            if (colorSource_ == D3DRMCOLOR_FROMVERTEX && vi < vertexColors_.size() && matMode != D3DRMMATERIAL_FROMFRAME) {
                rv.color = vertexColors_[vi];
            } else {
                rv.color = faceCol;
            }
            batch.vertices.push_back(rv);
        }
        // Fan triangulation
        for (size_t k = 1; k + 1 < f->vIndices_.size(); ++k) {
            batch.indices.push_back(baseIdx);
            batch.indices.push_back(baseIdx + static_cast<uint32_t>(k));
            batch.indices.push_back(baseIdx + static_cast<uint32_t>(k + 1));
        }
    }
    for (auto& kv : grouped) {
        if (!kv.second.indices.empty()) {
            out.push_back(std::move(kv.second));
        }
    }
    for (auto* sm : subMeshes_) {
        sm->BuildRenderBatches(out, frameColor, frameTex, frameMat, matMode, zbuffer);
    }
}

// MB3Shim forwarding implementations
STDMETHODIMP MeshBuilderImpl::MB3Shim::Load(LPVOID fn, LPVOID name, D3DRMLOADOPTIONS fl, D3DRMLOADTEXTURE3CALLBACK cb3, LPVOID arg) {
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

STDMETHODIMP MeshBuilderImpl::MB3Shim::AddMeshBuilder(LPDIRECT3DRMMESHBUILDER3 mb3, DWORD) {
    SceneLock lock;
    auto* m = UnwrapAs<MeshBuilderImpl>(mb3, ObjKind::MeshBuilder);
    return m ? self->AddMeshBuilder(m->AsMB1()) : D3DRMERR_BADOBJECT;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::AddFrame(LPDIRECT3DRMFRAME3 fr3) {
    SceneLock lock;
    auto* f = UnwrapAs<FrameImpl>(fr3, ObjKind::Frame);
    return f ? self->AddFrame(f->AsFrame1()) : D3DRMERR_BADOBJECT;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::AddFace(LPDIRECT3DRMFACE2 f2) {
    SceneLock lock;
    auto* f = UnwrapAs<FaceImpl>(f2, ObjKind::Face);
    return f ? self->AddFace(static_cast<LPDIRECT3DRMFACE>(f)) : D3DRMERR_BADOBJECT;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::SetTexture(LPDIRECT3DRMTEXTURE3 t3) {
    SceneLock lock;
    auto* t = UnwrapAs<TextureImpl>(t3, ObjKind::Texture);
    return self->SetTexture(t ? t->AsTexture1() : nullptr);
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::SetMaterial(LPDIRECT3DRMMATERIAL2 m2) {
    SceneLock lock;
    auto* m = UnwrapAs<MaterialImpl>(m2, ObjKind::Material);
    return self->SetMaterial(m ? m->AsMaterial1() : nullptr);
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::CreateFace(LPDIRECT3DRMFACE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    LPDIRECT3DRMFACE f1 = nullptr;
    HRESULT hr = self->CreateFace(&f1);
    if (FAILED(hr)) return hr;
    auto* fi = UnwrapAs<FaceImpl>(f1, ObjKind::Face);
    *out = fi->AsFace2();
    fi->BaseAddRef();
    f1->Release();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetFace(DWORD i, LPDIRECT3DRMFACE2* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (i >= self->faces_.size()) { *out = nullptr; return D3DRMERR_BADVALUE; }
    *out = self->faces_[i]->AsFace2();
    self->faces_[i]->BaseAddRef();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetVertex(DWORD i, LPD3DVECTOR out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (i >= self->vertices_.size()) return D3DRMERR_BADVALUE;
    *out = self->vertices_[i];
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetNormal(DWORD i, LPD3DVECTOR out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    if (i >= self->normals_.size()) return D3DRMERR_BADVALUE;
    *out = self->normals_[i];
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::DeleteVertices(DWORD first, DWORD count) {
    SceneLock lock;
    if (first > self->vertices_.size() || count > self->vertices_.size() - first) return D3DRMERR_BADVALUE;
    self->vertices_.erase(self->vertices_.begin() + first, self->vertices_.begin() + first + count);
    self->uvs_.erase(self->uvs_.begin() + first, self->uvs_.begin() + first + count);
    self->vertexColors_.erase(self->vertexColors_.begin() + first, self->vertexColors_.begin() + first + count);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::DeleteNormals(DWORD first, DWORD count) {
    SceneLock lock;
    if (first > self->normals_.size() || count > self->normals_.size() - first) return D3DRMERR_BADVALUE;
    self->normals_.erase(self->normals_.begin() + first, self->normals_.begin() + first + count);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::DeleteFace(LPDIRECT3DRMFACE2 face) {
    SceneLock lock;
    auto* fi = UnwrapAs<FaceImpl>(face, ObjKind::Face);
    if (!fi) return D3DRMERR_BADOBJECT;
    auto it = std::find(self->faces_.begin(), self->faces_.end(), fi);
    if (it == self->faces_.end()) return D3DRMERR_NOTFOUND;
    (*it)->builder_ = nullptr;
    (*it)->BaseRelease();
    self->faces_.erase(it);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::Empty(DWORD) {
    SceneLock lock;
    for (auto* f : self->faces_) { f->builder_ = nullptr; f->BaseRelease(); }
    self->faces_.clear();
    self->vertices_.clear();
    self->normals_.clear();
    self->uvs_.clear();
    self->vertexColors_.clear();
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::AddFacesIndexed(DWORD flags, DWORD* indices, DWORD* first, DWORD* count) {
    SceneLock lock;
    if (!indices || !count) return E_POINTER;
    DWORD startIdx = static_cast<DWORD>(self->faces_.size());
    bool vertsOnly = (flags & 1) != 0;
    size_t pos = 0;
    DWORD added = 0;
    while (indices[pos] != 0) {
        DWORD cnt = indices[pos++];
        auto* f = new FaceImpl(self->owner_, self);
        for (DWORD k = 0; k < cnt; ++k) {
            DWORD vi = indices[pos++];
            DWORD ni = vertsOnly ? UINT32_MAX : indices[pos++];
            f->vIndices_.push_back(vi);
            f->nIndices_.push_back(ni);
        }
        self->faces_.push_back(f);
        ++added;
    }
    if (first) *first = startIdx;
    *count = added;
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::CreateSubMesh(LPUNKNOWN* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    auto* sm = new MeshBuilderImpl(self->owner_);
    sm->parentMesh_ = self;
    self->subMeshes_.push_back(sm);
    sm->BaseAddRef();
    *out = static_cast<IDirect3DRMMeshBuilder3*>(sm->AsMB3());
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetParentMesh(DWORD flags, LPUNKNOWN* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    MeshBuilderImpl* p = self->parentMesh_;
    if (flags == 2) {
        while (p && p->parentMesh_) p = p->parentMesh_;
    }
    if (!p) { *out = nullptr; return D3DRM_OK; }
    p->BaseAddRef();
    *out = static_cast<IDirect3DRMMeshBuilder3*>(p->AsMB3());
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetSubMeshes(LPDWORD count, LPUNKNOWN* out) {
    SceneLock lock;
    if (!count) return E_POINTER;
    if (!out) {
        *count = static_cast<DWORD>(self->subMeshes_.size());
        return D3DRM_OK;
    }
    DWORD n = std::min(*count, static_cast<DWORD>(self->subMeshes_.size()));
    for (DWORD i = 0; i < n; ++i) {
        self->subMeshes_[i]->BaseAddRef();
        out[i] = static_cast<IDirect3DRMMeshBuilder3*>(self->subMeshes_[i]->AsMB3());
    }
    *count = n;
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::DeleteSubMesh(LPUNKNOWN sub) {
    SceneLock lock;
    auto* sm = UnwrapAs<MeshBuilderImpl>(sub, ObjKind::MeshBuilder);
    if (!sm) return D3DRMERR_BADOBJECT;
    auto it = std::find(self->subMeshes_.begin(), self->subMeshes_.end(), sm);
    if (it == self->subMeshes_.end()) return D3DRMERR_NOTFOUND;
    (*it)->parentMesh_ = nullptr;
    (*it)->BaseRelease();
    self->subMeshes_.erase(it);
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::AddTriangles(DWORD, DWORD, DWORD vcount, LPVOID data) {
    SceneLock lock;
    if (!data || vcount < 3) return D3DRMERR_BADVALUE;
    const auto* verts = static_cast<const D3DRMVERTEX*>(data);
    DWORD vBase = static_cast<DWORD>(self->vertices_.size());
    DWORD nBase = static_cast<DWORD>(self->normals_.size());
    for (DWORD i = 0; i < vcount; ++i) {
        int vi = self->AddVertex(verts[i].position.x, verts[i].position.y, verts[i].position.z);
        self->AddNormal(verts[i].normal.x, verts[i].normal.y, verts[i].normal.z);
        self->SetTextureCoordinates(static_cast<DWORD>(vi), verts[i].tu, verts[i].tv);
        self->SetVertexColor(static_cast<DWORD>(vi), verts[i].color);
    }
    for (DWORD i = 0; i + 2 < vcount; i += 3) {
        auto* f = new FaceImpl(self->owner_, self);
        for (DWORD k = 0; k < 3; ++k) {
            f->vIndices_.push_back(vBase + i + k);
            f->nIndices_.push_back(nBase + i + k);
        }
        self->faces_.push_back(f);
    }
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::SetVertices(DWORD first, DWORD count, LPD3DVECTOR v) {
    SceneLock lock;
    if (!v || first > self->vertices_.size() || count > self->vertices_.size() - first) return D3DRMERR_BADVALUE;
    for (DWORD i = 0; i < count; ++i) self->vertices_[first + i] = v[i];
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetVertices(DWORD first, LPDWORD count, LPD3DVECTOR v) {
    SceneLock lock;
    if (!count) return E_POINTER;
    if (first > self->vertices_.size()) return D3DRMERR_BADVALUE;
    DWORD avail = static_cast<DWORD>(self->vertices_.size()) - first;
    if (!v) { *count = avail; return D3DRM_OK; }
    DWORD n = std::min(*count, avail);
    for (DWORD i = 0; i < n; ++i) v[i] = self->vertices_[first + i];
    *count = n;
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::SetNormals(DWORD first, DWORD count, LPD3DVECTOR n) {
    SceneLock lock;
    if (!n || first > self->normals_.size() || count > self->normals_.size() - first) return D3DRMERR_BADVALUE;
    for (DWORD i = 0; i < count; ++i) self->normals_[first + i] = n[i];
    return D3DRM_OK;
}

STDMETHODIMP MeshBuilderImpl::MB3Shim::GetNormals(DWORD first, LPDWORD count, LPD3DVECTOR n) {
    SceneLock lock;
    if (!count) return E_POINTER;
    if (first > self->normals_.size()) return D3DRMERR_BADVALUE;
    DWORD avail = static_cast<DWORD>(self->normals_.size()) - first;
    if (!n) { *count = avail; return D3DRM_OK; }
    DWORD cnt = std::min(*count, avail);
    for (DWORD i = 0; i < cnt; ++i) n[i] = self->normals_[first + i];
    *count = cnt;
    return D3DRM_OK;
}

// =============================================================================
// ProgressiveMeshImpl (full-detail backing mesh)
// =============================================================================
ProgressiveMeshImpl::ProgressiveMeshImpl(Direct3DRMImpl* owner)
    : ObjectBase(owner, ObjKind::ProgressiveMesh, "ProgressiveMesh") {
    backing_ = new MeshBuilderImpl(owner);
}

ProgressiveMeshImpl::~ProgressiveMeshImpl() {
    if (backing_) backing_->BaseRelease();
}

HRESULT ProgressiveMeshImpl::BaseQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == D3DRM_IID_InternalObjectBase) {
        *ppv = static_cast<ObjectBase*>(this);
        return S_OK;
    }
    if (riid == IID_IUnknown || riid == D3DRM_IID_IDirect3DRMObject ||
        riid == D3DRM_IID_IDirect3DRMVisual || riid == D3DRM_IID_IDirect3DRMProgressiveMesh) {
        *ppv = static_cast<IDirect3DRMProgressiveMesh*>(this);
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

HRESULT ProgressiveMeshImpl::BaseClone(LPUNKNOWN, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    auto* c = new ProgressiveMeshImpl(owner_);
    CopyObjectStateTo(c);
    c->backing_->CopyFrom(*backing_);
    c->detail_ = detail_;
    c->minDetail_ = minDetail_;
    c->faceDetail_ = faceDetail_;
    c->vertexDetail_ = vertexDetail_;
    c->loaded_ = loaded_;
    HRESULT hr = c->BaseQueryInterface(riid, ppv);
    c->BaseRelease();
    return hr;
}

STDMETHODIMP ProgressiveMeshImpl::Load(LPVOID lpObjLocation, LPVOID lpObjId, D3DRMLOADOPTIONS dloLoadflags, D3DRMLOADTEXTURECALLBACK lpCallback, LPVOID lpArg) {
    HRESULT hr = LoadXIntoMeshBuilder(owner_, backing_, lpObjLocation, lpObjId, dloLoadflags, lpCallback, lpArg);
    if (SUCCEEDED(hr)) {
        loaded_ = true;
        faceDetail_ = static_cast<DWORD>(backing_->GetFaceCount());
        vertexDetail_ = static_cast<DWORD>(backing_->GetVertexCount());
    }
    return hr;
}

STDMETHODIMP ProgressiveMeshImpl::GetLoadStatus(LPD3DRMPMESHLOADSTATUS lpStatus) {
    SceneLock lock;
    if (!lpStatus) return E_POINTER;
    lpStatus->dwSize = sizeof(D3DRMPMESHLOADSTATUS);
    lpStatus->dwPMeshSize = 0;
    lpStatus->dwBaseMeshSize = 0;
    lpStatus->dwBytesLoaded = 0;
    lpStatus->dwVerticesLoaded = static_cast<DWORD>(backing_->GetVertexCount());
    lpStatus->dwFacesLoaded = static_cast<DWORD>(backing_->GetFaceCount());
    lpStatus->dwLoadResult = loaded_ ? D3DRM_OK : D3DRMERR_PENDING;
    lpStatus->dwFlags = D3DRMPMESHSTATUS_VALID |
                        (loaded_ ? (D3DRMPMESHSTATUS_BASEMESHCOMPLETE | D3DRMPMESHSTATUS_COMPLETE | D3DRMPMESHSTATUS_RENDERABLE) : 0);
    return D3DRM_OK;
}

STDMETHODIMP ProgressiveMeshImpl::GetFaceDetail(LPDWORD out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = faceDetail_ ? faceDetail_ : static_cast<DWORD>(backing_->GetFaceCount());
    return D3DRM_OK;
}

STDMETHODIMP ProgressiveMeshImpl::GetVertexDetail(LPDWORD out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = vertexDetail_ ? vertexDetail_ : static_cast<DWORD>(backing_->GetVertexCount());
    return D3DRM_OK;
}

STDMETHODIMP ProgressiveMeshImpl::GetFaceDetailRange(LPDWORD mn, LPDWORD mx) {
    SceneLock lock;
    DWORD fc = static_cast<DWORD>(backing_->GetFaceCount());
    if (mn) *mn = fc > 0 ? 1 : 0;
    if (mx) *mx = fc;
    return D3DRM_OK;
}

STDMETHODIMP ProgressiveMeshImpl::GetVertexDetailRange(LPDWORD mn, LPDWORD mx) {
    SceneLock lock;
    DWORD vc = static_cast<DWORD>(backing_->GetVertexCount());
    if (mn) *mn = vc > 0 ? 1 : 0;
    if (mx) *mx = vc;
    return D3DRM_OK;
}

STDMETHODIMP ProgressiveMeshImpl::CreateMesh(LPDIRECT3DRMMESH* out) {
    SceneLock lock;
    return backing_->CreateMesh(out);
}

STDMETHODIMP ProgressiveMeshImpl::Duplicate(LPDIRECT3DRMPROGRESSIVEMESH* out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    return BaseClone(nullptr, D3DRM_IID_IDirect3DRMProgressiveMesh, reinterpret_cast<void**>(out));
}

STDMETHODIMP ProgressiveMeshImpl::GetBox(LPD3DRMBOX lpBBox) {
    SceneLock lock;
    return backing_->GetBox(lpBBox);
}

STDMETHODIMP ProgressiveMeshImpl::SetQuality(D3DRMRENDERQUALITY q) {
    SceneLock lock;
    return backing_->SetQuality(q);
}

STDMETHODIMP ProgressiveMeshImpl::GetQuality(LPD3DRMRENDERQUALITY out) {
    SceneLock lock;
    if (!out) return E_POINTER;
    *out = backing_->GetQuality();
    return D3DRM_OK;
}

} // namespace d3drm
