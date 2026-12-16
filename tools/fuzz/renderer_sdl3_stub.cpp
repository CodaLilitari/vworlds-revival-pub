// renderer_sdl3_stub.cpp : Headless software-only backend selector for tools/fuzz.
// Avoids linking SDL3 so libFuzzer and CI regression tests compile cleanly
// on minimal Linux and Windows hosts.

#include "renderer.h"

namespace d3drm {

std::unique_ptr<IRenderBackend> CreateBestRenderBackend() {
    return CreateSoftwareBackend();
}

} // namespace d3drm
