#pragma once

#include "d3drm_internal.h"

namespace d3drm {

HRESULT LoadXFile(
    Direct3DRMImpl* owner,
    LPVOID src,
    LPVOID objId,
    LPIID* iids,
    DWORD iidCount,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADCALLBACK loadCb,
    LPVOID loadArg,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg,
    FrameImpl* parentFrame);

HRESULT LoadXIntoFrame(
    Direct3DRMImpl* owner,
    FrameImpl* targetFrame,
    LPVOID src,
    LPVOID name,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg);

HRESULT LoadXIntoMeshBuilder(
    Direct3DRMImpl* owner,
    MeshBuilderImpl* targetMB,
    LPVOID src,
    LPVOID name,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg);

HRESULT LoadXIntoAnimationSet(
    Direct3DRMImpl* owner,
    AnimationSetImpl* targetSet,
    LPVOID src,
    LPVOID name,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg,
    FrameImpl* parentFrame);

} // namespace d3drm
