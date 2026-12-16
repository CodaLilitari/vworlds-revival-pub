#pragma once

#include "d3drm_internal.h"

#include <memory>
#include <vector>

namespace d3drm {

enum class RenderMode {
    Classic = 0, // Nearest filtering, classic Gouraud/flat/unlit/wireframe feel
    Modern  = 1, // SDL3 GPU (when available) with linear filtering + depth buffer + smooth shading
};

struct RenderDrawCall {
    const RenderBatch* batch = nullptr;
    Mat4 world;
    Mat4 worldView;
    Mat4 mvp;
    D3DVECTOR cameraWorldPos{ 0, 0, 0 };
};

struct RenderFrameParams {
    uint32_t fbWidth = 0;
    uint32_t fbHeight = 0;
    uint32_t* colorBuf = nullptr; // 0xAABBGGRR
    float* depthBuf = nullptr;
    LONG vpX = 0;
    LONG vpY = 0;
    DWORD vpWidth = 0;
    DWORD vpHeight = 0;
    D3DCOLOR bgColor = 0xFF000000u;
    TextureImpl* bgImage = nullptr;
    bool fogEnable = false;
    D3DCOLOR fogColor = 0xFF000000u;
    float fogStart = 1.0f;
    float fogEnd = 100.0f;
    D3DRMRENDERQUALITY deviceQuality = D3DRMRENDER_GOURAUD;
    D3DRMTEXTUREQUALITY deviceTexQuality = D3DRMTEXTURE_NEAREST;
    RenderMode mode = RenderMode::Classic;
};

// Shared CPU lighting helper used by both SW and SDL3 GPU backends
void ComputeVertexLitColor(
    const RenderVertex& v,
    const D3DVECTOR& worldPos,
    const D3DVECTOR& worldNormal,
    const RenderBatch& batch,
    D3DRMRENDERQUALITY effectiveQuality,
    const D3DVECTOR& cameraWorldPos,
    const std::vector<RenderSceneLight>& lights,
    float& outR, float& outG, float& outB, float& outA);

class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;
    virtual const char* Name() const = 0;
    virtual bool IsHardwareGPU() const = 0;
    virtual void Resize(uint32_t width, uint32_t height) = 0;
    virtual void Clear(const RenderFrameParams& params, DWORD clearFlags) = 0;
    virtual DWORD Render(
        const RenderFrameParams& params,
        const std::vector<RenderDrawCall>& drawCalls,
        const std::vector<RenderSceneLight>& lights) = 0;
};

RenderMode GetConfiguredRenderMode();
std::unique_ptr<IRenderBackend> CreateSoftwareBackend();
std::unique_ptr<IRenderBackend> CreateBestRenderBackend();

} // namespace d3drm
