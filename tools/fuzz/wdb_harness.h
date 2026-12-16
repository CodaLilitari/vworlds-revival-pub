// wdb_harness.h : Portable .wdb V4 binary parser faithfully mirroring
// vwgcache/readwdb.cpp + vwcommon/vw_wire_guard.h, driving real d3drm_sdl3
// FrameImpl / MeshBuilderImpl / LightImpl / MaterialImpl objects under
// Clang libFuzzer + ASan + UBSan and standalone regression tests.

#pragma once

#include "d3drm_internal.h"
#include "vw_wire_guard.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace vwfuzz {

struct WdbParseStats {
    uint32_t frames = 0;
    uint32_t meshes = 0;
    uint32_t vertices = 0;
    uint32_t faces = 0;
    uint32_t lights = 0;
    uint32_t materials = 0;
};

namespace detail {

class WdbReader {
public:
    WdbReader(const uint8_t* data, size_t size)
        : data_(data), size_(data ? size : 0u), pos_(0u) {}

    bool ReadExact(void* dst, size_t cb) {
        if (cb == 0u) return true;
        if (!dst || cb > size_ - pos_) return false;
        std::memcpy(dst, data_ + pos_, cb);
        pos_ += cb;
        return true;
    }

    bool ReadU8(uint8_t* out) { return ReadExact(out, 1u); }

    bool ReadU16(uint16_t* out) {
        uint8_t b[2];
        if (!ReadExact(b, 2u)) return false;
        *out = static_cast<uint16_t>(static_cast<uint16_t>(b[0]) | (static_cast<uint16_t>(b[1]) << 8));
        return true;
    }

    bool ReadU32(uint32_t* out) {
        uint8_t b[4];
        if (!ReadExact(b, 4u)) return false;
        *out = static_cast<uint32_t>(b[0]) |
               (static_cast<uint32_t>(b[1]) << 8) |
               (static_cast<uint32_t>(b[2]) << 16) |
               (static_cast<uint32_t>(b[3]) << 24);
        return true;
    }

    bool ReadF32(float* out) {
        uint32_t bits = 0u;
        if (!ReadU32(&bits)) return false;
        std::memcpy(out, &bits, 4u);
        return true;
    }

    bool ReadF64(double* out) {
        uint8_t b[8];
        if (!ReadExact(b, 8u)) return false;
        std::memcpy(out, b, 8u);
        return true;
    }

private:
    const uint8_t* data_;
    size_t         size_;
    size_t         pos_;
};

struct WdbLimits {
    int cTotalFrames = 0;
    int cTotalVisuals = 0;
    int cTotalLights = 0;
};

struct WdbMatEntry {
    D3DCOLOR rlc = 0xFFFFFFFFu;
    IDirect3DRMMaterial* prlm = nullptr;
};

inline bool ReadWdbMesh(
    WdbReader& rd,
    d3drm::Direct3DRMImpl* pd3drm,
    IDirect3DRMFrame* parentFrame,
    WdbLimits& limits,
    WdbParseStats* stats)
{
    if (!parentFrame || ++limits.cTotalVisuals > vwguard::kWdbMaxTotalVisuals) return false;

    IDirect3DRMMeshBuilder* mb = nullptr;
    if (FAILED(pd3drm->CreateMeshBuilder(&mb)) || !mb) return false;

    bool ok = true;
    IDirect3DRMFaceArray* faceArray = nullptr;
    std::vector<WdbMatEntry> materials;

    auto cleanup = [&]() {
        for (auto& m : materials) {
            if (m.prlm) m.prlm->Release();
        }
        materials.clear();
        if (faceArray) faceArray->Release();
        if (mb) mb->Release();
    };

    // Vertices
    uint16_t cVertex = 0u;
    if (!rd.ReadU16(&cVertex)) { cleanup(); return false; }
    std::vector<D3DVECTOR> verts(cVertex);
    for (uint16_t i = 0u; i < cVertex; ++i) {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!rd.ReadF32(&x) || !rd.ReadF32(&y) || !rd.ReadF32(&z)) { cleanup(); return false; }
        verts[i].x = vwguard::SanitizeFloat(x, 0.0f);
        verts[i].y = vwguard::SanitizeFloat(y, 0.0f);
        verts[i].z = vwguard::SanitizeFloat(z, 0.0f);
    }

    // Normals
    uint16_t cNormal = 0u;
    if (!rd.ReadU16(&cNormal)) { cleanup(); return false; }
    std::vector<D3DVECTOR> norms(cNormal);
    for (uint16_t i = 0u; i < cNormal; ++i) {
        float x = 0.0f, y = 1.0f, z = 0.0f;
        if (!rd.ReadF32(&x) || !rd.ReadF32(&y) || !rd.ReadF32(&z)) { cleanup(); return false; }
        norms[i].x = vwguard::SanitizeFloat(x, 0.0f);
        norms[i].y = vwguard::SanitizeFloat(y, 1.0f);
        norms[i].z = vwguard::SanitizeFloat(z, 0.0f);
    }

    // Faces + packed WORD face data
    uint16_t cFace = 0u;
    uint16_t cFaceDataBytes = 0u;
    if (!rd.ReadU16(&cFace) || !rd.ReadU16(&cFaceDataBytes)) { cleanup(); return false; }

    if (cFace > 0u && (cVertex == 0u || cFaceDataBytes < 2u || (cFaceDataBytes & 1u) != 0u)) {
        cleanup();
        return false;
    }

    std::vector<uint16_t> wFaceData;
    std::vector<uint32_t> u32FaceData;
    std::vector<ULONG>    ulFaceData;
    if (cFaceDataBytes > 0u) {
        if ((cFaceDataBytes & 1u) != 0u) { cleanup(); return false; }
        const size_t nWords = static_cast<size_t>(cFaceDataBytes / 2u);
        wFaceData.resize(nWords);
        for (size_t i = 0u; i < nWords; ++i) {
            if (!rd.ReadU16(&wFaceData[i])) { cleanup(); return false; }
        }
        u32FaceData.resize(nWords + 1u, 0u);
        size_t written = 0u;
        if (!vwguard::ExpandAndValidateWdbFaceData(
                wFaceData.data(),
                static_cast<uint32_t>(cFaceDataBytes),
                static_cast<uint32_t>(cVertex),
                static_cast<uint32_t>(cNormal),
                static_cast<uint32_t>(cFace),
                u32FaceData.data(),
                u32FaceData.size(),
                &written)) {
            cleanup();
            return false;
        }
        ulFaceData.resize(written);
        for (size_t i = 0u; i < written; ++i) {
            ulFaceData[i] = static_cast<ULONG>(u32FaceData[i]);
        }
    }

    if (cVertex > 0u && cFace > 0u) {
        if (FAILED(mb->AddFaces(
                static_cast<DWORD>(cVertex),
                verts.data(),
                static_cast<DWORD>(cNormal),
                cNormal > 0u ? norms.data() : nullptr,
                ulFaceData.data(),
                &faceArray)) ||
            !faceArray ||
            faceArray->GetSize() != static_cast<DWORD>(cFace)) {
            cleanup();
            return false;
        }
    }

    // Color source and quality
    uint8_t chColorSrc = 0u, chQuality = 0u;
    if (!rd.ReadU8(&chColorSrc) || !rd.ReadU8(&chQuality)) { cleanup(); return false; }
    mb->SetColorSource(chColorSrc == 1u ? D3DRMCOLOR_FROMVERTEX : D3DRMCOLOR_FROMFACE);
    D3DRMRENDERQUALITY rq = D3DRMRENDER_GOURAUD;
    switch (chQuality) {
        case 0u: rq = D3DRMRENDER_WIREFRAME; break;
        case 1u: rq = D3DRMRENDER_UNLITFLAT; break;
        case 2u: rq = D3DRMRENDER_FLAT; break;
        case 3u: rq = D3DRMRENDER_GOURAUD; break;
        case 4u: rq = D3DRMRENDER_PHONG; break;
        default: rq = D3DRMRENDER_GOURAUD; break;
    }
    mb->SetQuality(rq);

    // UVs + vertex colors
    if (cVertex > 0u) {
        std::vector<float> uvs(static_cast<size_t>(cVertex) * 2u);
        for (size_t i = 0u; i < uvs.size(); ++i) {
            if (!rd.ReadF32(&uvs[i])) { cleanup(); return false; }
        }
        std::vector<uint32_t> colors(cVertex);
        for (uint16_t i = 0u; i < cVertex; ++i) {
            if (!rd.ReadU32(&colors[i])) { cleanup(); return false; }
        }
        for (uint16_t i = 0u; i < cVertex; ++i) {
            float u = vwguard::SanitizeFloat(uvs[static_cast<size_t>(i) * 2u], 0.0f);
            float v = vwguard::SanitizeFloat(uvs[static_cast<size_t>(i) * 2u + 1u], 0.0f);
            mb->SetTextureCoordinates(i, u, -v);
            mb->SetVertexColor(i, static_cast<D3DCOLOR>(colors[i]));
        }
    }

    // Material list (CMatList::Read)
    uint8_t cMat = 0u;
    if (!rd.ReadU8(&cMat)) { cleanup(); return false; }
    materials.reserve(cMat);
    for (uint8_t i = 0u; i < cMat; ++i) {
        uint32_t rlc = 0u;
        uint8_t cchTex = 0u;
        if (!rd.ReadU32(&rlc) || !rd.ReadU8(&cchTex)) { cleanup(); return false; }
        if (cchTex > 0u) {
            char texName[256];
            if (!rd.ReadExact(texName, cchTex)) { cleanup(); return false; }
            texName[cchTex] = '\0';
        }
        uint8_t bMatFlag = 0u;
        if (!rd.ReadU8(&bMatFlag)) { cleanup(); return false; }
        WdbMatEntry entry{};
        entry.rlc = static_cast<D3DCOLOR>(rlc);
        if (bMatFlag) {
            float fKs = 0.0f, fPower = 0.0f;
            if (!rd.ReadF32(&fKs) || !rd.ReadF32(&fPower)) { cleanup(); return false; }
            fKs = vwguard::SanitizeFloat(fKs, 0.0f);
            fPower = vwguard::SanitizeFloat(fPower, 0.0f);
            if (FAILED(pd3drm->CreateMaterial(fPower, &entry.prlm)) || !entry.prlm) {
                cleanup();
                return false;
            }
            entry.prlm->SetEmissive(fKs, fKs, fKs);
        }
        materials.push_back(entry);
    }

    // FaceInfo array (2 bytes per face: m_iMaterial, m_chProperties)
    if (cFace > 0u) {
        for (uint16_t iFace = 0u; iFace < cFace; ++iFace) {
            uint8_t iMat = 0u, props = 0u;
            if (!rd.ReadU8(&iMat) || !rd.ReadU8(&props)) { cleanup(); return false; }
            if (static_cast<size_t>(iMat) >= materials.size()) { cleanup(); return false; }

            IDirect3DRMFace* face = nullptr;
            if (!faceArray || FAILED(faceArray->GetElement(iFace, &face)) || !face) {
                cleanup();
                return false;
            }
            face->SetColor(materials[iMat].rlc);
            if (materials[iMat].prlm) face->SetMaterial(materials[iMat].prlm);
            face->SetTextureTopology((props & 1u) ? TRUE : FALSE, (props & 2u) ? TRUE : FALSE);
            face->Release();
        }
    }

    parentFrame->AddVisual(mb);

    // Exercise downstream mesh build + batch build (catches NaN/OOB issues)
    IDirect3DRMMesh* builtMesh = nullptr;
    if (SUCCEEDED(mb->CreateMesh(&builtMesh)) && builtMesh) {
        D3DRMBOX box{};
        (void)builtMesh->GetBox(&box);
        std::vector<d3drm::RenderBatch> batches;
        static_cast<d3drm::MeshImpl*>(builtMesh)->BuildRenderBatches(
            batches, 0xFFFFFFFFu, nullptr, nullptr, D3DRMMATERIAL_FROMMESH, true);
        builtMesh->Release();
    }

    if (stats) {
        stats->meshes++;
        stats->vertices += cVertex;
        stats->faces += cFace;
        stats->materials += cMat;
    }

    cleanup();
    return ok;
}

inline bool ReadWdbFrame(
    WdbReader& rd,
    d3drm::Direct3DRMImpl* pd3drm,
    IDirect3DRMFrame* frame,
    int depth,
    WdbLimits& limits,
    WdbParseStats* stats)
{
    if (!frame || depth >= vwguard::kWdbMaxFrameDepth) return false;
    if (++limits.cTotalFrames > vwguard::kWdbMaxTotalFrames) return false;

    IDirect3DRMFrame* parent = nullptr;
    if (FAILED(frame->GetParent(&parent))) parent = nullptr;

    auto releaseParent = [&]() {
        if (parent) {
            parent->Release();
            parent = nullptr;
        }
    };

    // Frame name
    uint8_t cch = 0u;
    if (!rd.ReadU8(&cch)) { releaseParent(); return false; }
    if (cch > 0u) {
        char szName[256];
        if (!rd.ReadExact(szName, cch)) { releaseParent(); return false; }
        szName[cch] = '\0';
        frame->SetName(szName);
    }

    // 4x4 transform matrix
    D3DRMMATRIX4D rlm{};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float v = 0.0f;
            if (!rd.ReadF32(&v)) { releaseParent(); return false; }
            rlm[r][c] = vwguard::SanitizeFloat(v, (r == c) ? 1.0f : 0.0f);
        }
    }
    frame->AddTransform(D3DRMCOMBINE_REPLACE, rlm);

    // Velocity (3f), axis (3f), theta (1f)
    float vx = 0, vy = 0, vz = 0, ax = 0, ay = 1, az = 0, theta = 0;
    if (!rd.ReadF32(&vx) || !rd.ReadF32(&vy) || !rd.ReadF32(&vz) ||
        !rd.ReadF32(&ax) || !rd.ReadF32(&ay) || !rd.ReadF32(&az) ||
        !rd.ReadF32(&theta)) {
        releaseParent();
        return false;
    }
    frame->SetVelocity(parent,
                       vwguard::SanitizeFloat(vx, 0.0f),
                       vwguard::SanitizeFloat(vy, 0.0f),
                       vwguard::SanitizeFloat(vz, 0.0f),
                       FALSE);
    frame->SetRotation(parent,
                       vwguard::SanitizeFloat(ax, 0.0f),
                       vwguard::SanitizeFloat(ay, 1.0f),
                       vwguard::SanitizeFloat(az, 0.0f),
                       vwguard::SanitizeFloat(theta, 0.0f));

    // Visuals (meshes)
    uint16_t cVisual = 0u;
    if (!rd.ReadU16(&cVisual)) { releaseParent(); return false; }
    if (static_cast<int>(cVisual) > vwguard::kWdbMaxVisualsPerFrame ||
        static_cast<int>(cVisual) > vwguard::kWdbMaxTotalVisuals - limits.cTotalVisuals) {
        releaseParent();
        return false;
    }
    for (uint16_t i = 0u; i < cVisual; ++i) {
        if (!ReadWdbMesh(rd, pd3drm, frame, limits, stats)) {
            releaseParent();
            return false;
        }
    }

    // Lights (28 bytes each: uint16 type, uint16 pad, uint32 color, 5 floats)
    uint16_t cLight = 0u;
    if (!rd.ReadU16(&cLight)) { releaseParent(); return false; }
    if (static_cast<int>(cLight) > vwguard::kWdbMaxLightsPerFrame ||
        static_cast<int>(cLight) > vwguard::kWdbMaxTotalLights - limits.cTotalLights) {
        releaseParent();
        return false;
    }
    limits.cTotalLights += static_cast<int>(cLight);
    for (uint16_t i = 0u; i < cLight; ++i) {
        uint16_t wType = 0u, wPad = 0u;
        uint32_t dwColor = 0u;
        float attC = 1.0f, attL = 0.0f, attQ = 0.0f, pen = 0.0f, umb = 0.0f;
        if (!rd.ReadU16(&wType) || !rd.ReadU16(&wPad) || !rd.ReadU32(&dwColor) ||
            !rd.ReadF32(&attC) || !rd.ReadF32(&attL) || !rd.ReadF32(&attQ) ||
            !rd.ReadF32(&pen) || !rd.ReadF32(&umb)) {
            releaseParent();
            return false;
        }
        if (wType > vwguard::kWdbMaxLightType) {
            releaseParent();
            return false;
        }
        IDirect3DRMLight* light = nullptr;
        if (FAILED(pd3drm->CreateLight(static_cast<D3DRMLIGHTTYPE>(wType),
                                       static_cast<D3DCOLOR>(dwColor),
                                       &light)) || !light) {
            releaseParent();
            return false;
        }
        light->SetConstantAttenuation(vwguard::SanitizeFloat(attC, 1.0f));
        light->SetLinearAttenuation(vwguard::SanitizeFloat(attL, 0.0f));
        light->SetQuadraticAttenuation(vwguard::SanitizeFloat(attQ, 0.0f));
        light->SetPenumbra(vwguard::SanitizeFloat(pen, 0.0f));
        light->SetUmbra(vwguard::SanitizeFloat(umb, 0.0f));
        frame->AddLight(light);
        light->Release();
        if (stats) stats->lights++;
    }

    // Children
    uint16_t cChildren = 0u;
    if (!rd.ReadU16(&cChildren)) { releaseParent(); return false; }
    if (static_cast<int>(cChildren) > vwguard::kWdbMaxTotalFrames - limits.cTotalFrames) {
        releaseParent();
        return false;
    }
    for (uint16_t i = 0u; i < cChildren; ++i) {
        IDirect3DRMFrame* child = nullptr;
        if (FAILED(pd3drm->CreateFrame(frame, &child)) || !child) {
            releaseParent();
            return false;
        }
        bool childOk = ReadWdbFrame(rd, pd3drm, child, depth + 1, limits, stats);
        child->Release();
        if (!childOk) {
            releaseParent();
            return false;
        }
    }

    if (stats) stats->frames++;
    releaseParent();
    return true;
}

} // namespace detail

// Parses a V4 .wdb memory buffer mirroring vwgcache/readwdb.cpp.
inline bool FuzzWdbInput(const uint8_t* data, size_t size, WdbParseStats* outStats = nullptr) {
    WdbParseStats stats{};
    detail::WdbReader rd(data, size);

    uint32_t stamp = 0u, version = 0u, bgColor = 0u;
    if (!rd.ReadU32(&stamp) || stamp != vwguard::kWdbStamp) return false;
    if (!rd.ReadU32(&version) || version != vwguard::kWdbVersion) return false;
    if (!rd.ReadU32(&bgColor)) return false;

    uint16_t ccd = 0u;
    if (!rd.ReadU16(&ccd)) return false;
    for (uint16_t i = 0u; i < ccd; ++i) {
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (!rd.ReadF64(&x1) || !rd.ReadF64(&y1) || !rd.ReadF64(&x2) || !rd.ReadF64(&y2)) {
            return false;
        }
    }
    double yMax = 0.0, yMin = 0.0;
    if (!rd.ReadF64(&yMax) || !rd.ReadF64(&yMin)) return false;

    auto* pd3drm = new d3drm::Direct3DRMImpl();
    IDirect3DRMFrame* rootFrame = nullptr;
    if (FAILED(pd3drm->CreateFrame(nullptr, &rootFrame)) || !rootFrame) {
        pd3drm->Release();
        return false;
    }

    detail::WdbLimits limits{};
    bool ok = detail::ReadWdbFrame(rd, pd3drm, rootFrame, 0, limits, &stats);

    rootFrame->Release();
    pd3drm->Release();

    if (outStats) *outStats = stats;
    return ok;
}

} // namespace vwfuzz
