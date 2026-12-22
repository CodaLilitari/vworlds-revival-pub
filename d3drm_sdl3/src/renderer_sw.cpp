#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace d3drm {

namespace {

inline float Clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

inline uint32_t D3DColorToABGR(D3DCOLOR c) {
    uint32_t a = (c >> 24) & 0xFFu;
    uint32_t r = (c >> 16) & 0xFFu;
    uint32_t g = (c >> 8) & 0xFFu;
    uint32_t b = c & 0xFFu;
    if (a == 0) a = 0xFFu;
    return (a << 24) | (b << 16) | (g << 8) | r;
}

inline uint32_t FloatRGBAToABGR(float r, float g, float b, float a) {
    uint32_t ur = static_cast<uint32_t>(Clamp01(r) * 255.0f + 0.5f);
    uint32_t ug = static_cast<uint32_t>(Clamp01(g) * 255.0f + 0.5f);
    uint32_t ub = static_cast<uint32_t>(Clamp01(b) * 255.0f + 0.5f);
    uint32_t ua = static_cast<uint32_t>(Clamp01(a) * 255.0f + 0.5f);
    return (ua << 24) | (ub << 16) | (ug << 8) | ur;
}

struct ClipVert {
    float x, y, z, w; // clip-space
    float r, g, b, a;
    float u, v;
};

ClipVert LerpClipVert(const ClipVert& a, const ClipVert& b, float t) {
    return {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        a.w + (b.w - a.w) * t,
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t,
        a.u + (b.u - a.u) * t,
        a.v + (b.v - a.v) * t,
    };
}

// Clip polygon against near plane (z >= 0 and w >= 1e-4)
int ClipPolygonNear(const ClipVert* inVerts, int inCount, ClipVert* outVerts) {
    int outCount = 0;
    static constexpr float kMinW = 1e-4f;
    auto eval = [](const ClipVert& v) -> float {
        // Keep z >= 0 and w >= kMinW; z >= 0 in [0,1] clip space is primary near plane
        float wDiff = v.w - kMinW;
        return (v.z < wDiff) ? v.z : wDiff;
    };
    for (int i = 0; i < inCount; ++i) {
        const ClipVert& cur = inVerts[i];
        const ClipVert& nxt = inVerts[(i + 1) % inCount];
        float dCur = eval(cur);
        float dNxt = eval(nxt);
        bool inCur = (dCur >= 0.0f);
        bool inNxt = (dNxt >= 0.0f);
        if (inCur) {
            outVerts[outCount++] = cur;
            if (!inNxt) {
                float t = dCur / (dCur - dNxt);
                outVerts[outCount++] = LerpClipVert(cur, nxt, t);
            }
        } else if (inNxt) {
            float t = dCur / (dCur - dNxt);
            outVerts[outCount++] = LerpClipVert(cur, nxt, t);
        }
    }
    return outCount;
}

struct ScreenVert {
    float sx, sy, sz;
    float invW;
    float r, g, b, a;
    float uOverW, vOverW;
};

void DrawLine(
    uint32_t* colorBuf, float* depthBuf,
    uint32_t fbW, uint32_t fbH,
    int clipX0, int clipY0, int clipX1, int clipY1,
    const ScreenVert& a, const ScreenVert& b,
    uint32_t abgr, bool zbuf)
{
    int x0 = static_cast<int>(std::floor(a.sx + 0.5f));
    int y0 = static_cast<int>(std::floor(a.sy + 0.5f));
    int x1 = static_cast<int>(std::floor(b.sx + 0.5f));
    int y1 = static_cast<int>(std::floor(b.sy + 0.5f));

    int dx = std::abs(x1 - x0);
    int dy = std::abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    int steps = std::max(dx, dy);
    int cur = 0;

    while (true) {
        if (x0 >= clipX0 && x0 < clipX1 && y0 >= clipY0 && y0 < clipY1) {
            float t = (steps > 0) ? (static_cast<float>(cur) / static_cast<float>(steps)) : 0.0f;
            float z = a.sz + (b.sz - a.sz) * t;
            size_t idx = static_cast<size_t>(y0) * fbW + static_cast<size_t>(x0);
            if (!zbuf || (z >= 0.0f && z <= 1.0f && z <= depthBuf[idx])) {
                if (zbuf) depthBuf[idx] = z;
                colorBuf[idx] = abgr;
            }
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
        ++cur;
    }
}

void RasterizeTriangle(
    const RenderFrameParams& params,
    int clipX0, int clipY0, int clipX1, int clipY1,
    const ScreenVert& v0, const ScreenVert& v1, const ScreenVert& v2,
    TextureImpl* tex, bool wrapU, bool wrapV, bool linearTex, bool zbuf, bool wireframe)
{
    if (wireframe) {
        uint32_t c = FloatRGBAToABGR(
            (v0.r + v1.r + v2.r) / 3.0f,
            (v0.g + v1.g + v2.g) / 3.0f,
            (v0.b + v1.b + v2.b) / 3.0f, 1.0f);
        DrawLine(params.colorBuf, params.depthBuf, params.fbWidth, params.fbHeight, clipX0, clipY0, clipX1, clipY1, v0, v1, c, zbuf);
        DrawLine(params.colorBuf, params.depthBuf, params.fbWidth, params.fbHeight, clipX0, clipY0, clipX1, clipY1, v1, v2, c, zbuf);
        DrawLine(params.colorBuf, params.depthBuf, params.fbWidth, params.fbHeight, clipX0, clipY0, clipX1, clipY1, v2, v0, c, zbuf);
        return;
    }

    auto edge = [](float ax, float ay, float bx, float by, float px, float py) -> float {
        return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
    };

    // A face shows only from its front, where its corners go around clockwise. Microsoft's d3drm.dll doesn't draw the
    // backs either, and V-Worlds counts on that: people can stand inside of things.
    const float area = edge(v0.sx, v0.sy, v2.sx, v2.sy, v1.sx, v1.sy);
    if (area < 1e-5f) return;

    // The other way around, so that the weights below are positive inside of the triangle.
    const ScreenVert &a = v0, &b = v2, &c = v1;
    const float invArea = 1.0f / area;

    int minX = std::max(clipX0, static_cast<int>(std::floor(std::min({ a.sx, b.sx, c.sx }))));
    int maxX = std::min(clipX1 - 1, static_cast<int>(std::ceil(std::max({ a.sx, b.sx, c.sx }))));
    int minY = std::max(clipY0, static_cast<int>(std::floor(std::min({ a.sy, b.sy, c.sy }))));
    int maxY = std::min(clipY1 - 1, static_cast<int>(std::ceil(std::max({ a.sy, b.sy, c.sy }))));
    if (minX > maxX || minY > maxY) return;

    const bool hasTex = (tex != nullptr && !tex->rgba_.empty() && tex->width_ > 0 && tex->height_ > 0);
    const bool decalTrans = hasTex && (tex->decalTransparent_ != FALSE || tex->surfaceColorKey_);
    const uint32_t fbW = params.fbWidth;

    for (int y = minY; y <= maxY; ++y) {
        float py = static_cast<float>(y) + 0.5f;
        uint32_t* rowColor = params.colorBuf + static_cast<size_t>(y) * fbW;
        float* rowDepth = params.depthBuf + static_cast<size_t>(y) * fbW;

        for (int x = minX; x <= maxX; ++x) {
            float px = static_cast<float>(x) + 0.5f;
            float w0 = edge(b.sx, b.sy, c.sx, c.sy, px, py);
            if (w0 < -1e-4f) continue;
            float w1 = edge(c.sx, c.sy, a.sx, a.sy, px, py);
            if (w1 < -1e-4f) continue;
            float w2 = edge(a.sx, a.sy, b.sx, b.sy, px, py);
            if (w2 < -1e-4f) continue;

            w0 *= invArea;
            w1 *= invArea;
            w2 *= invArea;

            float z = w0 * a.sz + w1 * b.sz + w2 * c.sz;
            if (z < 0.0f || z > 1.0f) continue;
            if (zbuf && z > rowDepth[x]) continue;

            float r = w0 * a.r + w1 * b.r + w2 * c.r;
            float g = w0 * a.g + w1 * b.g + w2 * c.g;
            float bl = w0 * a.b + w1 * b.b + w2 * c.b;
            float al = w0 * a.a + w1 * b.a + w2 * c.a;

            if (hasTex) {
                float invW = w0 * a.invW + w1 * b.invW + w2 * c.invW;
                float u = (invW > 1e-8f) ? (w0 * a.uOverW + w1 * b.uOverW + w2 * c.uOverW) / invW : 0.0f;
                float v = (invW > 1e-8f) ? (w0 * a.vOverW + w1 * b.vOverW + w2 * c.vOverW) / invW : 0.0f;
                uint32_t texel = tex->Sample(u, v, wrapU, wrapV, linearTex);
                uint32_t ta = (texel >> 24) & 0xFFu;
                if (decalTrans && ta < 128u) continue;
                float tr = static_cast<float>(texel & 0xFFu) / 255.0f;
                float tg = static_cast<float>((texel >> 8) & 0xFFu) / 255.0f;
                float tb = static_cast<float>((texel >> 16) & 0xFFu) / 255.0f;
                r *= tr;
                g *= tg;
                bl *= tb;
                al *= static_cast<float>(ta) / 255.0f;
            }

            if (zbuf) rowDepth[x] = z;
            if (al >= 0.99f) {
                rowColor[x] = FloatRGBAToABGR(r, g, bl, 1.0f);
            } else if (al > 0.01f) {
                uint32_t dst = rowColor[x];
                float dr = static_cast<float>(dst & 0xFFu) / 255.0f;
                float dg = static_cast<float>((dst >> 8) & 0xFFu) / 255.0f;
                float db = static_cast<float>((dst >> 16) & 0xFFu) / 255.0f;
                rowColor[x] = FloatRGBAToABGR(
                    r * al + dr * (1.0f - al),
                    g * al + dg * (1.0f - al),
                    bl * al + db * (1.0f - al),
                    1.0f);
            }
        }
    }
}

class SoftwareRenderBackend final : public IRenderBackend {
public:
    const char* Name() const override { return "software"; }
    bool IsHardwareGPU() const override { return false; }
    void Resize(uint32_t, uint32_t) override {}

    void Clear(const RenderFrameParams& params, DWORD clearFlags) override {
        if (!params.colorBuf || !params.depthBuf || params.fbWidth == 0 || params.fbHeight == 0) return;
        int x0 = std::max(0, static_cast<int>(params.vpX));
        int y0 = std::max(0, static_cast<int>(params.vpY));
        int x1 = std::min(static_cast<int>(params.fbWidth), static_cast<int>(params.vpX + static_cast<LONG>(params.vpWidth)));
        int y1 = std::min(static_cast<int>(params.fbHeight), static_cast<int>(params.vpY + static_cast<LONG>(params.vpHeight)));
        if (x0 >= x1 || y0 >= y1) return;

        bool clearTarget = (clearFlags & D3DRMCLEAR_TARGET) != 0;
        bool clearZ = (clearFlags & D3DRMCLEAR_ZBUFFER) != 0;
        uint32_t bg = D3DColorToABGR(params.bgColor);
        bool hasBgImg = clearTarget && params.bgImage && !params.bgImage->rgba_.empty() &&
                        params.bgImage->width_ > 0 && params.bgImage->height_ > 0;
        bool linearBg = (params.mode == RenderMode::Modern);

        for (int y = y0; y < y1; ++y) {
            size_t rowOff = static_cast<size_t>(y) * params.fbWidth;
            if (clearZ) {
                std::fill(params.depthBuf + rowOff + x0, params.depthBuf + rowOff + x1, 1.0f);
            }
            if (clearTarget) {
                if (hasBgImg) {
                    float vf = static_cast<float>(y - y0) / static_cast<float>(std::max(1, y1 - y0));
                    for (int x = x0; x < x1; ++x) {
                        float uf = static_cast<float>(x - x0) / static_cast<float>(std::max(1, x1 - x0));
                        params.colorBuf[rowOff + x] = params.bgImage->Sample(uf, vf, false, false, linearBg) | 0xFF000000u;
                    }
                } else {
                    std::fill(params.colorBuf + rowOff + x0, params.colorBuf + rowOff + x1, bg);
                }
            }
        }
    }

    DWORD Render(
        const RenderFrameParams& params,
        const std::vector<RenderDrawCall>& drawCalls,
        const std::vector<RenderSceneLight>& lights) override
    {
        if (!params.colorBuf || !params.depthBuf || params.fbWidth == 0 || params.fbHeight == 0) return 0;
        int clipX0 = std::max(0, static_cast<int>(params.vpX));
        int clipY0 = std::max(0, static_cast<int>(params.vpY));
        int clipX1 = std::min(static_cast<int>(params.fbWidth), static_cast<int>(params.vpX + static_cast<LONG>(params.vpWidth)));
        int clipY1 = std::min(static_cast<int>(params.fbHeight), static_cast<int>(params.vpY + static_cast<LONG>(params.vpHeight)));
        if (clipX0 >= clipX1 || clipY0 >= clipY1) return 0;

        DWORD trisDrawn = 0;
        const float vpXf = static_cast<float>(params.vpX);
        const float vpYf = static_cast<float>(params.vpY);
        const float vpWf = static_cast<float>(params.vpWidth);
        const float vpHf = static_cast<float>(params.vpHeight);
        const bool linearTex = (params.mode == RenderMode::Modern) ||
                               (params.deviceTexQuality >= D3DRMTEXTURE_LINEAR);

        std::vector<ClipVert> transformed;

        for (const auto& dc : drawCalls) {
            const RenderBatch* batch = dc.batch;
            if (!batch || batch->vertices.empty() || batch->indices.size() < 3) continue;

            // Combine batch & device quality
            D3DRMRENDERQUALITY q = batch->quality;
            if ((params.deviceQuality & 0x7u) == D3DRMFILL_WIREFRAME) {
                q = static_cast<D3DRMRENDERQUALITY>((q & ~0x7u) | D3DRMFILL_WIREFRAME);
            }
            const bool wireframe = ((q & 0x7u) == D3DRMFILL_WIREFRAME);
            const bool flatShade = ((q & 0x38u) == D3DRMSHADE_FLAT);

            transformed.resize(batch->vertices.size());
            for (size_t i = 0; i < batch->vertices.size(); ++i) {
                const auto& v = batch->vertices[i];
                D3DVECTOR wp = dc.world.TransformPoint(v.pos);
                D3DVECTOR wn = dc.world.TransformDir(v.normal);
                if (!D3DRMVectorNormalize(&wn)) wn = { 0, 1, 0 };

                float r = 1, g = 1, b = 1, a = 1;
                ComputeVertexLitColor(v, wp, wn, *batch, q, dc.cameraWorldPos, lights, r, g, b, a);

                ClipVert cv;
                cv.x = v.pos.x * dc.mvp.m[0][0] + v.pos.y * dc.mvp.m[1][0] + v.pos.z * dc.mvp.m[2][0] + dc.mvp.m[3][0];
                cv.y = v.pos.x * dc.mvp.m[0][1] + v.pos.y * dc.mvp.m[1][1] + v.pos.z * dc.mvp.m[2][1] + dc.mvp.m[3][1];
                cv.z = v.pos.x * dc.mvp.m[0][2] + v.pos.y * dc.mvp.m[1][2] + v.pos.z * dc.mvp.m[2][2] + dc.mvp.m[3][2];
                cv.w = v.pos.x * dc.mvp.m[0][3] + v.pos.y * dc.mvp.m[1][3] + v.pos.z * dc.mvp.m[2][3] + dc.mvp.m[3][3];
                cv.r = r; cv.g = g; cv.b = b; cv.a = a;
                cv.u = v.u; cv.v = v.v;
                transformed[i] = cv;
            }

            ClipVert clipped[8];
            for (size_t ti = 0; ti + 2 < batch->indices.size(); ti += 3) {
                uint32_t i0 = batch->indices[ti];
                uint32_t i1 = batch->indices[ti + 1];
                uint32_t i2 = batch->indices[ti + 2];
                if (i0 >= transformed.size() || i1 >= transformed.size() || i2 >= transformed.size()) continue;

                ClipVert triIn[3] = { transformed[i0], transformed[i1], transformed[i2] };
                if (flatShade) {
                    triIn[1].r = triIn[2].r = triIn[0].r;
                    triIn[1].g = triIn[2].g = triIn[0].g;
                    triIn[1].b = triIn[2].b = triIn[0].b;
                    triIn[1].a = triIn[2].a = triIn[0].a;
                }

                // Trivial reject behind near plane or far plane
                if ((triIn[0].z < 0 && triIn[1].z < 0 && triIn[2].z < 0) ||
                    (triIn[0].w <= 1e-4f && triIn[1].w <= 1e-4f && triIn[2].w <= 1e-4f)) {
                    continue;
                }

                int cnt = ClipPolygonNear(triIn, 3, clipped);
                if (cnt < 3) continue;

                auto toScreen = [&](const ClipVert& cv) -> ScreenVert {
                    float invW = (std::fabs(cv.w) > 1e-6f) ? (1.0f / cv.w) : 1.0f;
                    float ndcX = cv.x * invW;
                    float ndcY = cv.y * invW;
                    float ndcZ = cv.z * invW;
                    ScreenVert sv;
                    sv.sx = vpXf + (ndcX * 0.5f + 0.5f) * vpWf;
                    sv.sy = vpYf + (0.5f - ndcY * 0.5f) * vpHf;
                    sv.sz = ndcZ;
                    sv.invW = invW;
                    sv.r = cv.r; sv.g = cv.g; sv.b = cv.b; sv.a = cv.a;
                    sv.uOverW = cv.u * invW;
                    sv.vOverW = cv.v * invW;
                    return sv;
                };

                ScreenVert s0 = toScreen(clipped[0]);
                for (int k = 1; k + 1 < cnt; ++k) {
                    ScreenVert s1 = toScreen(clipped[k]);
                    ScreenVert s2 = toScreen(clipped[k + 1]);
                    RasterizeTriangle(
                        params, clipX0, clipY0, clipX1, clipY1,
                        s0, s1, s2,
                        batch->texture, batch->wrapU, batch->wrapV,
                        linearTex, batch->zbuffer, wireframe);
                    ++trisDrawn;
                }
            }
        }
        return trisDrawn;
    }
};

} // namespace

void ComputeVertexLitColor(
    const RenderVertex& v,
    const D3DVECTOR& worldPos,
    const D3DVECTOR& worldNormal,
    const RenderBatch& batch,
    D3DRMRENDERQUALITY effectiveQuality,
    const D3DVECTOR& cameraWorldPos,
    const std::vector<RenderSceneLight>& lights,
    float& outR, float& outG, float& outB, float& outA)
{
    const float baseR = D3DRMColorGetRed(v.color);
    const float baseG = D3DRMColorGetGreen(v.color);
    const float baseB = D3DRMColorGetBlue(v.color);
    const float baseA = D3DRMColorGetAlpha(v.color);
    outA = (baseA > 0.0f) ? baseA : 1.0f;

    const bool lit = ((effectiveQuality & D3DRMLIGHT_ON) != 0);
    if (!lit || lights.empty()) {
        outR = baseR;
        outG = baseG;
        outB = baseB;
        return;
    }

    float accR = 0.0f, accG = 0.0f, accB = 0.0f;
    float specAccR = 0.0f, specAccG = 0.0f, specAccB = 0.0f;

    const bool hasMat = (batch.material != nullptr);
    const float power = hasMat ? batch.material->power_ : 0.0f;
    const float specMR = hasMat ? batch.material->specR_ : 0.0f;
    const float specMG = hasMat ? batch.material->specG_ : 0.0f;
    const float specMB = hasMat ? batch.material->specB_ : 0.0f;
    const float emisR = hasMat ? batch.material->emisR_ : 0.0f;
    const float emisG = hasMat ? batch.material->emisG_ : 0.0f;
    const float emisB = hasMat ? batch.material->emisB_ : 0.0f;

    D3DVECTOR viewDir{ cameraWorldPos.x - worldPos.x, cameraWorldPos.y - worldPos.y, cameraWorldPos.z - worldPos.z };
    D3DRMVectorNormalize(&viewDir);

    // For double-sided lighting on thin planes, ensure normal faces viewer if strictly opposing
    D3DVECTOR N = worldNormal;
    if (D3DRMVectorDotProduct(&N, &viewDir) < -0.05f) {
        // Only flip when viewing back side of single-sided geometry
        // (closed meshes already have front faces winning the Z-test)
        N.x = -N.x; N.y = -N.y; N.z = -N.z;
    }

    for (const auto& L : lights) {
        if (L.type == D3DRMLIGHT_AMBIENT) {
            accR += L.r;
            accG += L.g;
            accB += L.b;
            continue;
        }

        D3DVECTOR toLight{};
        float atten = 1.0f;
        if (L.type == D3DRMLIGHT_DIRECTIONAL) {
            // Light shines along L.dir, so vector from surface to light is -L.dir
            toLight = { -L.dir.x, -L.dir.y, -L.dir.z };
            D3DRMVectorNormalize(&toLight);
        } else if (L.type == D3DRMLIGHT_PARALLELPOINT) {
            toLight = L.pos;
            D3DRMVectorNormalize(&toLight);
        } else {
            // Point or Spot
            toLight = { L.pos.x - worldPos.x, L.pos.y - worldPos.y, L.pos.z - worldPos.z };
            float dist = D3DRMVectorModulus(&toLight);
            if (L.range > 0.0f && dist > L.range) continue;
            if (dist > 1e-6f) {
                toLight.x /= dist; toLight.y /= dist; toLight.z /= dist;
            }
            float denom = L.constAtten + L.linAtten * dist + L.quadAtten * dist * dist;
            if (denom > 1e-6f) atten = 1.0f / denom;

            if (L.type == D3DRMLIGHT_SPOT) {
                D3DVECTOR fromLight{ -toLight.x, -toLight.y, -toLight.z };
                D3DVECTOR lightDir = L.dir;
                float cosA = D3DRMVectorDotProduct(&fromLight, &lightDir);
                if (cosA < L.cosHalfPenumbra) continue;
                if (cosA < L.cosHalfUmbra && L.cosHalfUmbra > L.cosHalfPenumbra) {
                    atten *= (cosA - L.cosHalfPenumbra) / (L.cosHalfUmbra - L.cosHalfPenumbra);
                }
            }
        }

        float ndotl = D3DRMVectorDotProduct(&N, &toLight);
        if (ndotl > 0.0f) {
            float f = ndotl * atten;
            accR += L.r * f;
            accG += L.g * f;
            accB += L.b * f;

            if (power > 0.0f && (specMR > 0.0f || specMG > 0.0f || specMB > 0.0f)) {
                D3DVECTOR H{ toLight.x + viewDir.x, toLight.y + viewDir.y, toLight.z + viewDir.z };
                if (D3DRMVectorNormalize(&H)) {
                    float ndoth = std::max(0.0f, D3DRMVectorDotProduct(&N, &H));
                    float sp = std::pow(ndoth, power) * atten;
                    specAccR += L.r * specMR * sp;
                    specAccG += L.g * specMG * sp;
                    specAccB += L.b * specMB * sp;
                }
            }
        }
    }

    outR = Clamp01(baseR * accR + specAccR + emisR);
    outG = Clamp01(baseG * accG + specAccG + emisG);
    outB = Clamp01(baseB * accB + specAccB + emisB);
}

RenderMode GetConfiguredRenderMode() {
    const char* env = std::getenv("VWORLDS_RENDER_MODE");
    if (env && (std::strcmp(env, "modern") == 0 || std::strcmp(env, "MODERN") == 0 || std::strcmp(env, "gpu") == 0)) {
        return RenderMode::Modern;
    }
    return RenderMode::Classic;
}

std::unique_ptr<IRenderBackend> CreateSoftwareBackend() {
    return std::make_unique<SoftwareRenderBackend>();
}

} // namespace d3drm
