#include "renderer.h"
#include "shaders_spirv.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <vector>

namespace d3drm {
namespace {

struct GPUVertex {
    float px, py, pz;
    float r, g, b, a;
    float u, v;
};

struct CachedGPUTexture {
    SDL_GPUTexture* handle = nullptr;
    uint32_t w = 0;
    uint32_t h = 0;
    uint64_t version = 0;
};

class SDL3GPURenderBackend final : public IRenderBackend {
public:
    SDL3GPURenderBackend(SDL_GPUDevice* dev, RenderMode mode)
        : gpu_(dev), mode_(mode), swFallback_(CreateSoftwareBackend()) {
        InitPipelines();
    }

    ~SDL3GPURenderBackend() override {
        DestroyTargets();
        if (gpu_) {
            for (auto& kv : texCache_) {
                if (kv.second.handle) SDL_ReleaseGPUTexture(gpu_, kv.second.handle);
            }
            texCache_.clear();
            if (whiteTex_) SDL_ReleaseGPUTexture(gpu_, whiteTex_);
            if (samplerLinear_) SDL_ReleaseGPUSampler(gpu_, samplerLinear_);
            if (samplerNearest_) SDL_ReleaseGPUSampler(gpu_, samplerNearest_);
            if (pipelineSolid_) SDL_ReleaseGPUGraphicsPipeline(gpu_, pipelineSolid_);
            if (pipelineWire_) SDL_ReleaseGPUGraphicsPipeline(gpu_, pipelineWire_);
            if (vb_) SDL_ReleaseGPUBuffer(gpu_, vb_);
            if (ib_) SDL_ReleaseGPUBuffer(gpu_, ib_);
            if (uploadBuf_) SDL_ReleaseGPUTransferBuffer(gpu_, uploadBuf_);
            SDL_DestroyGPUDevice(gpu_);
            gpu_ = nullptr;
        }
    }

    bool IsReady() const { return ready_; }
    const char* Name() const override { return ready_ ? "sdl3-gpu" : "software-fallback"; }
    bool IsHardwareGPU() const override { return ready_; }

    void Resize(uint32_t width, uint32_t height) override {
        if (!ready_ || width == 0 || height == 0) return;
        if (width == targetW_ && height == targetH_ && colorTex_ && depthTex_ && downloadBuf_) return;
        DestroyTargets();

        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D;
        ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        ci.width = width;
        ci.height = height;
        ci.layer_count_or_depth = 1;
        ci.num_levels = 1;
        ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
        colorTex_ = SDL_CreateGPUTexture(gpu_, &ci);

        SDL_GPUTextureCreateInfo di{};
        di.type = SDL_GPU_TEXTURETYPE_2D;
        di.format = depthFmt_;
        di.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        di.width = width;
        di.height = height;
        di.layer_count_or_depth = 1;
        di.num_levels = 1;
        di.sample_count = SDL_GPU_SAMPLECOUNT_1;
        depthTex_ = SDL_CreateGPUTexture(gpu_, &di);

        SDL_GPUTransferBufferCreateInfo tbi{};
        tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        tbi.size = width * height * 4;
        downloadBuf_ = SDL_CreateGPUTransferBuffer(gpu_, &tbi);

        if (!colorTex_ || !depthTex_ || !downloadBuf_) {
            DestroyTargets();
            return;
        }
        targetW_ = width;
        targetH_ = height;
        pendingClear_ = true;
    }

    void Clear(const RenderFrameParams& params, DWORD clearFlags) override {
        swFallback_->Clear(params, clearFlags);
        if (!ready_) return;
        pendingClear_ = true;
        pendingClearFlags_ = clearFlags;
        clearR_ = D3DRMColorGetRed(params.bgColor);
        clearG_ = D3DRMColorGetGreen(params.bgColor);
        clearB_ = D3DRMColorGetBlue(params.bgColor);
    }

    DWORD Render(
        const RenderFrameParams& params,
        const std::vector<RenderDrawCall>& drawCalls,
        const std::vector<RenderSceneLight>& lights) override
    {
        if (!ready_ || params.fbWidth == 0 || params.fbHeight == 0 || !params.colorBuf) {
            return swFallback_->Render(params, drawCalls, lights);
        }
        Resize(params.fbWidth, params.fbHeight);
        if (!colorTex_ || !depthTex_ || !downloadBuf_) {
            return swFallback_->Render(params, drawCalls, lights);
        }

        // Assemble lit vertex & index data across draw calls
        struct GPUDraw {
            uint32_t firstIndex;
            uint32_t indexCount;
            Mat4 mvp;
            TextureImpl* tex;
            bool wireframe;
            bool alphaTest;
            bool linearTex;
        };
        std::vector<GPUVertex> allVerts;
        std::vector<uint32_t> allIndices;
        std::vector<GPUDraw> draws;
        DWORD trisDrawn = 0;

        for (const auto& dc : drawCalls) {
            const RenderBatch* batch = dc.batch;
            if (!batch || batch->vertices.empty() || batch->indices.size() < 3) continue;

            D3DRMRENDERQUALITY q = batch->quality;
            if ((params.deviceQuality & 0x7u) == D3DRMFILL_WIREFRAME) {
                q = static_cast<D3DRMRENDERQUALITY>((q & ~0x7u) | D3DRMFILL_WIREFRAME);
            }
            const bool wireframe = ((q & 0x7u) == D3DRMFILL_WIREFRAME);
            const bool flatShade = ((q & 0x38u) == D3DRMSHADE_FLAT);

            uint32_t vBase = static_cast<uint32_t>(allVerts.size());
            uint32_t iBase = static_cast<uint32_t>(allIndices.size());

            if (flatShade) {
                // Un-index for flat shading so each triangle uses its first vertex's lit color
                for (size_t ti = 0; ti + 2 < batch->indices.size(); ti += 3) {
                    uint32_t i0 = batch->indices[ti];
                    uint32_t i1 = batch->indices[ti + 1];
                    uint32_t i2 = batch->indices[ti + 2];
                    if (i0 >= batch->vertices.size() || i1 >= batch->vertices.size() || i2 >= batch->vertices.size()) continue;
                    const auto& v0 = batch->vertices[i0];
                    D3DVECTOR wp0 = dc.world.TransformPoint(v0.pos);
                    D3DVECTOR wn0 = dc.world.TransformDir(v0.normal);
                    if (!D3DRMVectorNormalize(&wn0)) wn0 = { 0, 1, 0 };
                    float r = 1, g = 1, b = 1, a = 1;
                    ComputeVertexLitColor(v0, wp0, wn0, *batch, q, dc.cameraWorldPos, lights, r, g, b, a);
                    uint32_t idxArr[3] = { i0, i1, i2 };
                    for (int k = 0; k < 3; ++k) {
                        const auto& vk = batch->vertices[idxArr[k]];
                        allIndices.push_back(static_cast<uint32_t>(allVerts.size()));
                        allVerts.push_back({ vk.pos.x, vk.pos.y, vk.pos.z, r, g, b, a, vk.u, vk.v });
                    }
                    ++trisDrawn;
                }
            } else {
                allVerts.reserve(allVerts.size() + batch->vertices.size());
                for (const auto& v : batch->vertices) {
                    D3DVECTOR wp = dc.world.TransformPoint(v.pos);
                    D3DVECTOR wn = dc.world.TransformDir(v.normal);
                    if (!D3DRMVectorNormalize(&wn)) wn = { 0, 1, 0 };
                    float r = 1, g = 1, b = 1, a = 1;
                    ComputeVertexLitColor(v, wp, wn, *batch, q, dc.cameraWorldPos, lights, r, g, b, a);
                    allVerts.push_back({ v.pos.x, v.pos.y, v.pos.z, r, g, b, a, v.u, v.v });
                }
                for (size_t ti = 0; ti + 2 < batch->indices.size(); ti += 3) {
                    allIndices.push_back(vBase + batch->indices[ti]);
                    allIndices.push_back(vBase + batch->indices[ti + 1]);
                    allIndices.push_back(vBase + batch->indices[ti + 2]);
                    ++trisDrawn;
                }
            }

            uint32_t addedIndices = static_cast<uint32_t>(allIndices.size()) - iBase;
            if (addedIndices > 0) {
                GPUDraw gd;
                gd.firstIndex = iBase;
                gd.indexCount = addedIndices;
                gd.mvp = dc.mvp;
                gd.tex = batch->texture;
                gd.wireframe = wireframe && (pipelineWire_ != nullptr);
                gd.alphaTest = (batch->texture && (batch->texture->decalTransparent_ != FALSE || batch->texture->surfaceColorKey_));
                gd.linearTex = (params.mode == RenderMode::Modern) || (params.deviceTexQuality >= D3DRMTEXTURE_LINEAR);
                draws.push_back(gd);
            }
        }

        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu_);
        if (!cmd) {
            return swFallback_->Render(params, drawCalls, lights);
        }

        uint32_t vbBytes = static_cast<uint32_t>(allVerts.size() * sizeof(GPUVertex));
        uint32_t ibBytes = static_cast<uint32_t>(allIndices.size() * sizeof(uint32_t));
        bool hasGeom = (vbBytes > 0 && ibBytes > 0);
        if (hasGeom && !EnsureBuffers(vbBytes, ibBytes)) {
            SDL_CancelGPUCommandBuffer(cmd);
            return swFallback_->Render(params, drawCalls, lights);
        }

        // Upload vertex/index data + any dirty textures in one copy pass
        if (hasGeom) {
            void* mapped = SDL_MapGPUTransferBuffer(gpu_, uploadBuf_, true);
            if (!mapped) {
                SDL_CancelGPUCommandBuffer(cmd);
                return swFallback_->Render(params, drawCalls, lights);
            }
            std::memcpy(mapped, allVerts.data(), vbBytes);
            std::memcpy(static_cast<uint8_t*>(mapped) + vbBytes, allIndices.data(), ibBytes);
            SDL_UnmapGPUTransferBuffer(gpu_, uploadBuf_);

            SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTransferBufferLocation vLoc{ uploadBuf_, 0 };
            SDL_GPUBufferRegion vReg{ vb_, 0, vbBytes };
            SDL_UploadToGPUBuffer(copyPass, &vLoc, &vReg, true);

            SDL_GPUTransferBufferLocation iLoc{ uploadBuf_, vbBytes };
            SDL_GPUBufferRegion iReg{ ib_, 0, ibBytes };
            SDL_UploadToGPUBuffer(copyPass, &iLoc, &iReg, true);
            SDL_EndGPUCopyPass(copyPass);

            for (const auto& gd : draws) {
                if (gd.tex && !gd.tex->rgba_.empty()) {
                    EnsureGPUTexture(cmd, gd.tex);
                }
            }
        }

        // Render pass
        SDL_GPUColorTargetInfo colorTarget{};
        colorTarget.texture = colorTex_;
        colorTarget.clear_color = { clearR_, clearG_, clearB_, 1.0f };
        colorTarget.load_op = (pendingClear_ && (pendingClearFlags_ & D3DRMCLEAR_TARGET)) ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        colorTarget.store_op = SDL_GPU_STOREOP_STORE;

        SDL_GPUDepthStencilTargetInfo depthTarget{};
        depthTarget.texture = depthTex_;
        depthTarget.clear_depth = 1.0f;
        depthTarget.load_op = (pendingClear_ && (pendingClearFlags_ & D3DRMCLEAR_ZBUFFER)) ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        depthTarget.store_op = SDL_GPU_STOREOP_STORE;
        depthTarget.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        depthTarget.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        pendingClear_ = false;

        SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &colorTarget, 1, &depthTarget);
        SDL_GPUViewport vp{};
        vp.x = static_cast<float>(params.vpX);
        vp.y = static_cast<float>(params.vpY);
        vp.w = static_cast<float>(params.vpWidth);
        vp.h = static_cast<float>(params.vpHeight);
        vp.min_depth = 0.0f;
        vp.max_depth = 1.0f;
        SDL_SetGPUViewport(rp, &vp);

        if (hasGeom) {
            SDL_GPUBufferBinding vBind{ vb_, 0 };
            SDL_GPUBufferBinding iBind{ ib_, 0 };
            SDL_BindGPUVertexBuffers(rp, 0, &vBind, 1);
            SDL_BindGPUIndexBuffer(rp, &iBind, SDL_GPU_INDEXELEMENTSIZE_32BIT);

            for (const auto& gd : draws) {
                SDL_BindGPUGraphicsPipeline(rp, gd.wireframe ? pipelineWire_ : pipelineSolid_);
                SDL_PushGPUVertexUniformData(cmd, 0, &gd.mvp.m[0][0], sizeof(gd.mvp.m));

                SDL_GPUTexture* texHandle = whiteTex_;
                bool useTex = false;
                if (gd.tex) {
                    auto it = texCache_.find(gd.tex);
                    if (it != texCache_.end() && it->second.handle) {
                        texHandle = it->second.handle;
                        useTex = true;
                    }
                }
                SDL_GPUTextureSamplerBinding tsBind{ texHandle, gd.linearTex ? samplerLinear_ : samplerNearest_ };
                SDL_BindGPUFragmentSamplers(rp, 0, &tsBind, 1);

                float fparams[4] = { useTex ? 1.0f : 0.0f, gd.alphaTest ? 1.0f : 0.0f, 0.0f, 0.0f };
                SDL_PushGPUFragmentUniformData(cmd, 0, fparams, sizeof(fparams));

                SDL_DrawGPUIndexedPrimitives(rp, gd.indexCount, 1, gd.firstIndex, 0, 0);
            }
        }
        SDL_EndGPURenderPass(rp);

        // Readback rendered RGBA target into DeviceImpl::colorBuf_
        SDL_GPUCopyPass* dlPass = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion srcReg{};
        srcReg.texture = colorTex_;
        srcReg.w = targetW_;
        srcReg.h = targetH_;
        srcReg.d = 1;
        SDL_GPUTextureTransferInfo dstInfo{};
        dstInfo.transfer_buffer = downloadBuf_;
        dstInfo.pixels_per_row = targetW_;
        dstInfo.rows_per_layer = targetH_;
        SDL_DownloadFromGPUTexture(dlPass, &srcReg, &dstInfo);
        SDL_EndGPUCopyPass(dlPass);

        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (fence) {
            SDL_WaitForGPUFences(gpu_, true, &fence, 1);
            SDL_ReleaseGPUFence(gpu_, fence);
            void* pixels = SDL_MapGPUTransferBuffer(gpu_, downloadBuf_, false);
            if (pixels) {
                std::memcpy(params.colorBuf, pixels, static_cast<size_t>(targetW_) * targetH_ * 4);
                SDL_UnmapGPUTransferBuffer(gpu_, downloadBuf_);
            }
        }
        return trisDrawn;
    }

private:
    void DestroyTargets() {
        if (!gpu_) return;
        if (colorTex_) { SDL_ReleaseGPUTexture(gpu_, colorTex_); colorTex_ = nullptr; }
        if (depthTex_) { SDL_ReleaseGPUTexture(gpu_, depthTex_); depthTex_ = nullptr; }
        if (downloadBuf_) { SDL_ReleaseGPUTransferBuffer(gpu_, downloadBuf_); downloadBuf_ = nullptr; }
        targetW_ = targetH_ = 0;
    }

    bool EnsureBuffers(uint32_t vbSize, uint32_t ibSize) {
        if (vbSize > vbCap_) {
            if (vb_) SDL_ReleaseGPUBuffer(gpu_, vb_);
            uint32_t newCap = std::max(vbSize, vbCap_ * 2 + 65536u);
            SDL_GPUBufferCreateInfo bi{};
            bi.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
            bi.size = newCap;
            vb_ = SDL_CreateGPUBuffer(gpu_, &bi);
            if (!vb_) { vbCap_ = 0; return false; }
            vbCap_ = newCap;
        }
        if (ibSize > ibCap_) {
            if (ib_) SDL_ReleaseGPUBuffer(gpu_, ib_);
            uint32_t newCap = std::max(ibSize, ibCap_ * 2 + 65536u);
            SDL_GPUBufferCreateInfo bi{};
            bi.usage = SDL_GPU_BUFFERUSAGE_INDEX;
            bi.size = newCap;
            ib_ = SDL_CreateGPUBuffer(gpu_, &bi);
            if (!ib_) { ibCap_ = 0; return false; }
            ibCap_ = newCap;
        }
        uint32_t total = vbSize + ibSize;
        if (total > uploadCap_) {
            if (uploadBuf_) SDL_ReleaseGPUTransferBuffer(gpu_, uploadBuf_);
            uint32_t newCap = std::max(total, uploadCap_ * 2 + 131072u);
            SDL_GPUTransferBufferCreateInfo ti{};
            ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            ti.size = newCap;
            uploadBuf_ = SDL_CreateGPUTransferBuffer(gpu_, &ti);
            if (!uploadBuf_) { uploadCap_ = 0; return false; }
            uploadCap_ = newCap;
        }
        return true;
    }

    void UploadTexturePixels(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* dst, uint32_t w, uint32_t h, const uint32_t* rgba) {
        uint32_t bytes = w * h * 4;
        SDL_GPUTransferBufferCreateInfo tbi{};
        tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tbi.size = bytes;
        SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(gpu_, &tbi);
        if (!tb) return;
        void* p = SDL_MapGPUTransferBuffer(gpu_, tb, false);
        if (p) {
            std::memcpy(p, rgba, bytes);
            SDL_UnmapGPUTransferBuffer(gpu_, tb);
        }
        SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = tb;
        src.pixels_per_row = w;
        src.rows_per_layer = h;
        SDL_GPUTextureRegion reg{};
        reg.texture = dst;
        reg.w = w; reg.h = h; reg.d = 1;
        SDL_UploadToGPUTexture(cp, &src, &reg, false);
        SDL_EndGPUCopyPass(cp);
        SDL_ReleaseGPUTransferBuffer(gpu_, tb);
    }

    void EnsureGPUTexture(SDL_GPUCommandBuffer* cmd, TextureImpl* tex) {
        auto& entry = texCache_[tex];
        if (entry.handle && entry.w == tex->width_ && entry.h == tex->height_ && entry.version == tex->version_) {
            return;
        }
        if (entry.handle) {
            SDL_ReleaseGPUTexture(gpu_, entry.handle);
            entry.handle = nullptr;
        }
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D;
        ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        ci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ci.width = tex->width_;
        ci.height = tex->height_;
        ci.layer_count_or_depth = 1;
        ci.num_levels = 1;
        ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
        entry.handle = SDL_CreateGPUTexture(gpu_, &ci);
        if (entry.handle) {
            entry.w = tex->width_;
            entry.h = tex->height_;
            entry.version = tex->version_;
            if (tex->decalTransparent_) {
                std::vector<uint32_t> keyed = tex->rgba_;
                const uint8_t tr = static_cast<uint8_t>((tex->decalTransColor_ >> 16) & 0xFFu);
                const uint8_t tg = static_cast<uint8_t>((tex->decalTransColor_ >> 8) & 0xFFu);
                const uint8_t tb = static_cast<uint8_t>(tex->decalTransColor_ & 0xFFu);
                for (uint32_t& col : keyed) {
                    if ((col & 0xFFu) == tr && ((col >> 8) & 0xFFu) == tg && ((col >> 16) & 0xFFu) == tb) {
                        col &= 0x00FFFFFFu;
                    }
                }
                UploadTexturePixels(cmd, entry.handle, tex->width_, tex->height_, keyed.data());
            } else {
                UploadTexturePixels(cmd, entry.handle, tex->width_, tex->height_, tex->rgba_.data());
            }
        }
    }

    void InitPipelines() {
        if (!gpu_) return;

        // Pick supported depth format
        if (SDL_GPUTextureSupportsFormat(gpu_, SDL_GPU_TEXTUREFORMAT_D24_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
            depthFmt_ = SDL_GPU_TEXTUREFORMAT_D24_UNORM;
        } else if (SDL_GPUTextureSupportsFormat(gpu_, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
            depthFmt_ = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        } else {
            depthFmt_ = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
        }

        SDL_GPUShaderCreateInfo vsi{};
        vsi.code = kVertShaderSpirv;
        vsi.code_size = kVertShaderSpirv_size;
        vsi.entrypoint = "main";
        vsi.format = SDL_GPU_SHADERFORMAT_SPIRV;
        vsi.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        vsi.num_uniform_buffers = 1;
        SDL_GPUShader* vs = SDL_CreateGPUShader(gpu_, &vsi);

        SDL_GPUShaderCreateInfo fsi{};
        fsi.code = kFragShaderSpirv;
        fsi.code_size = kFragShaderSpirv_size;
        fsi.entrypoint = "main";
        fsi.format = SDL_GPU_SHADERFORMAT_SPIRV;
        fsi.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        fsi.num_samplers = 1;
        fsi.num_uniform_buffers = 1;
        SDL_GPUShader* fs = SDL_CreateGPUShader(gpu_, &fsi);

        if (!vs || !fs) {
            if (vs) SDL_ReleaseGPUShader(gpu_, vs);
            if (fs) SDL_ReleaseGPUShader(gpu_, fs);
            return;
        }

        SDL_GPUVertexBufferDescription vbDesc{};
        vbDesc.slot = 0;
        vbDesc.pitch = sizeof(GPUVertex);
        vbDesc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

        SDL_GPUVertexAttribute attrs[3]{};
        attrs[0] = { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0 };
        attrs[1] = { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12 };
        attrs[2] = { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 28 };

        SDL_GPUColorTargetDescription ctd{};
        ctd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        ctd.blend_state.enable_blend = true;
        ctd.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        ctd.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ctd.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        ctd.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ctd.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ctd.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.vertex_input_state.vertex_buffer_descriptions = &vbDesc;
        pi.vertex_input_state.num_vertex_buffers = 1;
        pi.vertex_input_state.vertex_attributes = attrs;
        pi.vertex_input_state.num_vertex_attributes = 3;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_BACK; // as in renderer_sw.cpp
        pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = true;
        pi.target_info.color_target_descriptions = &ctd;
        pi.target_info.num_color_targets = 1;
        pi.target_info.depth_stencil_format = depthFmt_;
        pi.target_info.has_depth_stencil_target = true;

        pipelineSolid_ = SDL_CreateGPUGraphicsPipeline(gpu_, &pi);

        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_LINE;
        pipelineWire_ = SDL_CreateGPUGraphicsPipeline(gpu_, &pi);

        SDL_ReleaseGPUShader(gpu_, vs);
        SDL_ReleaseGPUShader(gpu_, fs);

        SDL_GPUSamplerCreateInfo sci{};
        sci.min_filter = SDL_GPU_FILTER_LINEAR;
        sci.mag_filter = SDL_GPU_FILTER_LINEAR;
        sci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        sci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        sci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        sci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        samplerLinear_ = SDL_CreateGPUSampler(gpu_, &sci);

        sci.min_filter = SDL_GPU_FILTER_NEAREST;
        sci.mag_filter = SDL_GPU_FILTER_NEAREST;
        samplerNearest_ = SDL_CreateGPUSampler(gpu_, &sci);

        // 1x1 white fallback texture
        SDL_GPUTextureCreateInfo wci{};
        wci.type = SDL_GPU_TEXTURETYPE_2D;
        wci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        wci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        wci.width = 1;
        wci.height = 1;
        wci.layer_count_or_depth = 1;
        wci.num_levels = 1;
        wci.sample_count = SDL_GPU_SAMPLECOUNT_1;
        whiteTex_ = SDL_CreateGPUTexture(gpu_, &wci);
        if (whiteTex_) {
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu_);
            if (cmd) {
                uint32_t white = 0xFFFFFFFFu;
                UploadTexturePixels(cmd, whiteTex_, 1, 1, &white);
                SDL_SubmitGPUCommandBuffer(cmd);
            }
        }

        ready_ = (pipelineSolid_ != nullptr && samplerLinear_ != nullptr && samplerNearest_ != nullptr && whiteTex_ != nullptr);
    }

    SDL_GPUDevice* gpu_ = nullptr;
    RenderMode mode_ = RenderMode::Modern;
    std::unique_ptr<IRenderBackend> swFallback_;
    bool ready_ = false;

    SDL_GPUTextureFormat depthFmt_ = SDL_GPU_TEXTUREFORMAT_D24_UNORM;
    SDL_GPUGraphicsPipeline* pipelineSolid_ = nullptr;
    SDL_GPUGraphicsPipeline* pipelineWire_ = nullptr;
    SDL_GPUSampler* samplerLinear_ = nullptr;
    SDL_GPUSampler* samplerNearest_ = nullptr;
    SDL_GPUTexture* whiteTex_ = nullptr;

    SDL_GPUTexture* colorTex_ = nullptr;
    SDL_GPUTexture* depthTex_ = nullptr;
    SDL_GPUTransferBuffer* downloadBuf_ = nullptr;
    uint32_t targetW_ = 0, targetH_ = 0;

    SDL_GPUBuffer* vb_ = nullptr;
    SDL_GPUBuffer* ib_ = nullptr;
    SDL_GPUTransferBuffer* uploadBuf_ = nullptr;
    uint32_t vbCap_ = 0, ibCap_ = 0, uploadCap_ = 0;

    std::map<TextureImpl*, CachedGPUTexture> texCache_;

    bool pendingClear_ = true;
    DWORD pendingClearFlags_ = D3DRMCLEAR_ALL;
    float clearR_ = 0.0f, clearG_ = 0.0f, clearB_ = 0.0f;
};

} // namespace

std::unique_ptr<IRenderBackend> CreateBestRenderBackend() {
    RenderMode mode = GetConfiguredRenderMode();
    if (mode == RenderMode::Modern) {
        SDL_GPUDevice* gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
        if (gpu) {
            auto backend = std::make_unique<SDL3GPURenderBackend>(gpu, mode);
            if (backend->IsReady()) {
                return backend;
            }
        }
    }
    return CreateSoftwareBackend();
}

} // namespace d3drm
