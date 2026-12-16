// xloader_harness.h : Shared hostile-input test harness for d3drm_sdl3/src/xloader.cpp.
// Exercises LoadXFile, LoadXIntoFrame, LoadXIntoMeshBuilder, and LoadXIntoAnimationSet
// from memory without disk I/O or texture file accesses.

#pragma once

#include "d3drm_internal.h"
#include "xloader.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vwfuzz {

struct XLoaderFuzzStats {
    uint32_t objectsLoaded = 0;
    uint32_t frames = 0;
    uint32_t meshes = 0;
    uint32_t animSets = 0;
    uint32_t totalVertices = 0;
    uint32_t totalFaces = 0;
};

static inline void InspectMeshBuilderSafe(IDirect3DRMMeshBuilder* mb, XLoaderFuzzStats* stats) {
    if (!mb) return;
    DWORD vc = mb->GetVertexCount();
    DWORD fc = mb->GetFaceCount();
    if (stats) {
        stats->totalVertices += static_cast<uint32_t>(vc);
        stats->totalFaces += static_cast<uint32_t>(fc);
    }
    D3DRMBOX box{};
    (void)mb->GetBox(&box);

    // Exercise MeshImpl conversion + render batch building (catching OOB/NaN issues downstream)
    IDirect3DRMMesh* mesh = nullptr;
    if (SUCCEEDED(mb->CreateMesh(&mesh)) && mesh) {
        D3DRMBOX mbox{};
        (void)mesh->GetBox(&mbox);
        auto* meshImpl = static_cast<d3drm::MeshImpl*>(mesh);
        std::vector<d3drm::RenderBatch> batches;
        meshImpl->BuildRenderBatches(batches, 0xFFFFFFFFu, nullptr, nullptr, D3DRMMATERIAL_FROMMESH, true);
        mesh->Release();
    }
}

static inline void InspectFrameTreeSafe(IDirect3DRMFrame* frame, XLoaderFuzzStats* stats, int depth = 0) {
    if (!frame || depth > 72) return;
    IDirect3DRMVisualArray* visuals = nullptr;
    if (SUCCEEDED(frame->GetVisuals(&visuals)) && visuals) {
        DWORD n = visuals->GetSize();
        for (DWORD i = 0; i < n; ++i) {
            IDirect3DRMVisual* v = nullptr;
            if (SUCCEEDED(visuals->GetElement(i, &v)) && v) {
                IDirect3DRMMeshBuilder* mb = nullptr;
                if (SUCCEEDED(v->QueryInterface(D3DRM_IID_IDirect3DRMMeshBuilder, reinterpret_cast<void**>(&mb))) && mb) {
                    InspectMeshBuilderSafe(mb, stats);
                    mb->Release();
                }
                v->Release();
            }
        }
        visuals->Release();
    }

    IDirect3DRMFrameArray* children = nullptr;
    if (SUCCEEDED(frame->GetChildren(&children)) && children) {
        DWORD n = children->GetSize();
        for (DWORD i = 0; i < n; ++i) {
            IDirect3DRMFrame* child = nullptr;
            if (SUCCEEDED(children->GetElement(i, &child)) && child) {
                InspectFrameTreeSafe(child, stats, depth + 1);
                child->Release();
            }
        }
        children->Release();
    }
}

static HRESULT D3DRM_CB StubTextureCallback(char* /*texName*/, void* /*arg*/, LPDIRECT3DRMTEXTURE* outTex) {
    if (outTex) *outTex = nullptr;
    return D3DRM_OK;
}

static void D3DRM_CB FuzzLoadObjectCallback(LPDIRECT3DRMOBJECT obj, REFIID iid, LPVOID arg) {
    if (!obj) return;
    auto* stats = static_cast<XLoaderFuzzStats*>(arg);
    if (stats) stats->objectsLoaded++;

    if (IsEqualGUID(iid, D3DRM_IID_IDirect3DRMFrame)) {
        if (stats) stats->frames++;
        InspectFrameTreeSafe(static_cast<IDirect3DRMFrame*>(obj), stats);
    } else if (IsEqualGUID(iid, D3DRM_IID_IDirect3DRMMeshBuilder)) {
        if (stats) stats->meshes++;
        InspectMeshBuilderSafe(static_cast<IDirect3DRMMeshBuilder*>(obj), stats);
    } else if (IsEqualGUID(iid, D3DRM_IID_IDirect3DRMAnimationSet)) {
        if (stats) stats->animSets++;
        auto* animSet = static_cast<IDirect3DRMAnimationSet*>(obj);
        (void)animSet->SetTime(0.0f);
        (void)animSet->SetTime(1.5f);
        (void)animSet->SetTime(1000.0f);
    }
    obj->Release();
}

// Exercises d3drm_sdl3's .x parser across LoadXFile, LoadXIntoFrame,
// LoadXIntoMeshBuilder, and LoadXIntoAnimationSet.
inline HRESULT FuzzXLoaderInput(
    const uint8_t* data,
    size_t size,
    XLoaderFuzzStats* outStats = nullptr,
    bool exerciseAllEntryPoints = true)
{
    XLoaderFuzzStats stats{};

    auto* d3drmObj = new d3drm::Direct3DRMImpl();
    IDirect3DRMFrame* rootFrame = nullptr;
    if (FAILED(d3drmObj->CreateFrame(nullptr, &rootFrame)) || !rootFrame) {
        d3drmObj->Release();
        return D3DRMERR_BADALLOC;
    }

    D3DRMLOADMEMORY mem{};
    mem.lpMemory = const_cast<uint8_t*>(data);
    mem.dSize = static_cast<DWORD>(size);

    LPIID iids[3] = {
        const_cast<LPIID>(&D3DRM_IID_IDirect3DRMFrame),
        const_cast<LPIID>(&D3DRM_IID_IDirect3DRMMeshBuilder),
        const_cast<LPIID>(&D3DRM_IID_IDirect3DRMAnimationSet),
    };

    HRESULT hr = d3drm::LoadXFile(
        d3drmObj,
        &mem,
        nullptr,
        iids,
        3,
        D3DRMLOAD_FROMMEMORY,
        FuzzLoadObjectCallback,
        &stats,
        StubTextureCallback,
        nullptr,
        static_cast<d3drm::FrameImpl*>(rootFrame));

    if (exerciseAllEntryPoints && size <= 65536u) {
        // Exercise LoadXIntoFrame
        IDirect3DRMFrame* targetFrame = nullptr;
        if (SUCCEEDED(d3drmObj->CreateFrame(nullptr, &targetFrame)) && targetFrame) {
            (void)d3drm::LoadXIntoFrame(
                d3drmObj,
                static_cast<d3drm::FrameImpl*>(targetFrame),
                &mem,
                nullptr,
                D3DRMLOAD_FROMMEMORY,
                StubTextureCallback,
                nullptr);
            InspectFrameTreeSafe(targetFrame, nullptr);
            targetFrame->Release();
        }

        // Exercise LoadXIntoMeshBuilder (covers MergeFrameMeshesIntoBuilder & transforms)
        IDirect3DRMMeshBuilder* targetMB = nullptr;
        if (SUCCEEDED(d3drmObj->CreateMeshBuilder(&targetMB)) && targetMB) {
            HRESULT hrMB = d3drm::LoadXIntoMeshBuilder(
                d3drmObj,
                static_cast<d3drm::MeshBuilderImpl*>(targetMB),
                &mem,
                nullptr,
                D3DRMLOAD_FROMMEMORY,
                StubTextureCallback,
                nullptr);
            if (SUCCEEDED(hrMB)) {
                InspectMeshBuilderSafe(targetMB, nullptr);
            }
            targetMB->Release();
        }

        // Exercise LoadXIntoAnimationSet via public COM interface
        IDirect3DRMAnimationSet* targetAnim = nullptr;
        if (SUCCEEDED(d3drmObj->CreateAnimationSet(&targetAnim)) && targetAnim) {
            HRESULT hrAnim = targetAnim->Load(
                &mem,
                nullptr,
                D3DRMLOAD_FROMMEMORY,
                StubTextureCallback,
                nullptr,
                rootFrame);
            if (SUCCEEDED(hrAnim)) {
                (void)targetAnim->SetTime(0.0f);
                (void)targetAnim->SetTime(5.0f);
            }
            targetAnim->Release();
        }
    }

    rootFrame->Release();
    d3drmObj->Release();

    if (outStats) *outStats = stats;
    return hr;
}

} // namespace vwfuzz
