#include "d3drm_abi.h"
#include "d3drm_internal.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        ++g_passed; \
    } else { \
        ++g_failed; \
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

#define CHECK_HR(hr, msg) CHECK(SUCCEEDED(hr), msg)

constexpr float kPi = 3.1415926535f;

bool Near(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

void GetPixelRGB(const uint32_t* rgba, uint32_t w, uint32_t x, uint32_t y, uint8_t& r, uint8_t& g, uint8_t& b) {
    uint32_t p = rgba[static_cast<size_t>(y) * w + x];
    r = static_cast<uint8_t>(p & 0xFFu);
    g = static_cast<uint8_t>((p >> 8) & 0xFFu);
    b = static_cast<uint8_t>((p >> 16) & 0xFFu);
}

// =============================================================================
// Test 1: COM QI, AddRef/Release, Identity, AppData (64-bit DWORD_PTR), Vtable slots
// =============================================================================
void TestComAndVtableSlots() {
    std::printf("--- Test 1: COM ABI, vtable slots [0..4], identity, DWORD_PTR AppData ---\n");
    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate");
    CHECK(rm != nullptr, "rm non-null");

    // Exact d3drm_probe/main.cpp raw vtable check: vtbl[1] AddRef, vtbl[2] Release, vtbl[4] CreateFrame!
    using AddRefFn = ULONG (STDMETHODCALLTYPE*)(void*);
    using ReleaseFn = ULONG (STDMETHODCALLTYPE*)(void*);
    using CreateFrameFn = HRESULT (STDMETHODCALLTYPE*)(void*, LPDIRECT3DRMFRAME, LPDIRECT3DRMFRAME*);
    void** vtbl = *reinterpret_cast<void***>(rm);
    ULONG r1 = reinterpret_cast<AddRefFn>(vtbl[1])(rm);
    CHECK(r1 == 2, "raw vtbl[1] AddRef returns 2");
    ULONG r2 = reinterpret_cast<ReleaseFn>(vtbl[2])(rm);
    CHECK(r2 == 1, "raw vtbl[2] Release returns 1");

    LPDIRECT3DRMFRAME rawFrame = nullptr;
    HRESULT hrCF = reinterpret_cast<CreateFrameFn>(vtbl[4])(rm, nullptr, &rawFrame);
    CHECK_HR(hrCF, "raw vtbl[4] CreateFrame succeeds");
    CHECK(rawFrame != nullptr, "raw vtbl[4] CreateFrame produced frame");

    // QI between IDirect3DRM, IDirect3DRM2, IDirect3DRM3
    LPDIRECT3DRM2 rm2 = nullptr;
    LPDIRECT3DRM3 rm3 = nullptr;
    CHECK_HR(rm->QueryInterface(D3DRM_IID_IDirect3DRM2, reinterpret_cast<void**>(&rm2)), "QI IDirect3DRM2");
    CHECK_HR(rm->QueryInterface(D3DRM_IID_IDirect3DRM3, reinterpret_cast<void**>(&rm3)), "QI IDirect3DRM3");
    CHECK(rm2 != nullptr && rm3 != nullptr, "rm2 and rm3 non-null");

    // COM identity on Frame3 tear-off (required by V-Worlds D3DFrameCopy!)
    LPDIRECT3DRMFRAME3 f3a = nullptr, f3b = nullptr;
    CHECK_HR(rawFrame->QueryInterface(D3DRM_IID_IDirect3DRMFrame3, reinterpret_cast<void**>(&f3a)), "Frame QI Frame3 #1");
    CHECK_HR(rawFrame->QueryInterface(D3DRM_IID_IDirect3DRMFrame3, reinterpret_cast<void**>(&f3b)), "Frame QI Frame3 #2");
    CHECK(f3a == f3b, "Frame3 COM identity stable");
    f3a->Release();
    f3b->Release();

    // Full pointer-width DWORD_PTR AppData round-trip (Lane D x64 requirement!)
    int sentinel = 42;
    DWORD_PTR ptrVal = reinterpret_cast<DWORD_PTR>(&sentinel);
    CHECK_HR(rawFrame->SetAppData(ptrVal), "SetAppData(DWORD_PTR)");
    CHECK(rawFrame->GetAppData() == ptrVal, "GetAppData preserves full pointer width");

    // GetName / SetName contract (0 when unnamed, strlen+1 when named)
    DWORD nameSz = 99;
    CHECK_HR(rawFrame->GetName(&nameSz, nullptr), "GetName unnamed size");
    CHECK(nameSz == 0, "unnamed GetName size == 0");
    CHECK_HR(rawFrame->SetName("HeroFrame"), "SetName");
    CHECK_HR(rawFrame->GetName(&nameSz, nullptr), "GetName named size");
    CHECK(nameSz == 10, "named GetName size == strlen+1");
    char nameBuf[32]{};
    CHECK_HR(rawFrame->GetName(&nameSz, nameBuf), "GetName buffer");
    CHECK(std::strcmp(nameBuf, "HeroFrame") == 0, "GetName string matches");

    // GetNamedObject & EnumerateObjects (verify AddRef ownership)
    LPDIRECT3DRMOBJECT found = nullptr;
    CHECK_HR(rm->GetNamedObject("HeroFrame", &found), "GetNamedObject");
    CHECK(found != nullptr, "GetNamedObject returned object");
    if (found) found->Release();

    int enumCount = 0;
    auto enumCb = [](LPDIRECT3DRMOBJECT obj, LPVOID arg) {
        auto* cnt = static_cast<int*>(arg);
        ++(*cnt);
        if (obj) obj->Release(); // V-Worlds vwgcacho.cpp releases every enumerated object!
    };
    CHECK_HR(rm->EnumerateObjects(+enumCb, &enumCount), "EnumerateObjects");
    CHECK(enumCount >= 1, "EnumerateObjects visited created frame");

    // DestroyCallback fires on final Release
    bool destroyed = false;
    auto destroyCb = [](LPDIRECT3DRMOBJECT, LPVOID arg) {
        *static_cast<bool*>(arg) = true;
    };
    CHECK_HR(rawFrame->AddDestroyCallback(+destroyCb, &destroyed), "AddDestroyCallback");
    rawFrame->Release();
    CHECK(destroyed, "DestroyCallback fired upon final Release");

    rm3->Release();
    rm2->Release();
    rm->Release();
}

// =============================================================================
// Test 2: Exported Math & Color C API
// =============================================================================
void TestMathAndColor() {
    std::printf("--- Test 2: Exported D3DRM math & color functions ---\n");
    D3DCOLOR col = D3DRMCreateColorRGBA(1.0f, 0.5f, 0.25f, 0.75f);
    CHECK(Near(D3DRMColorGetRed(col), 1.0f, 0.01f), "ColorGetRed");
    CHECK(Near(D3DRMColorGetGreen(col), 0.5f, 0.01f), "ColorGetGreen");
    CHECK(Near(D3DRMColorGetBlue(col), 0.25f, 0.01f), "ColorGetBlue");
    CHECK(Near(D3DRMColorGetAlpha(col), 0.75f, 0.01f), "ColorGetAlpha");

    D3DVECTOR a{ 1, 0, 0 }, b{ 0, 1, 0 }, c{};
    D3DRMVectorCrossProduct(&c, &a, &b);
    CHECK(Near(c.x, 0) && Near(c.y, 0) && Near(c.z, 1), "CrossProduct X x Y = Z");
    CHECK(Near(D3DRMVectorDotProduct(&a, &b), 0.0f), "DotProduct orthogonal = 0");

    D3DVECTOR rot{};
    D3DVECTOR axisY{ 0, 1, 0 };
    D3DRMVectorRotate(&rot, &a, &axisY, kPi * 0.5f);
    CHECK(Near(D3DRMVectorModulus(&rot), 1.0f), "VectorRotate preserves length");

    D3DRMQUATERNION q0, q1, qMid;
    D3DRMQuaternionFromRotation(&q0, &axisY, 0.0f);
    D3DRMQuaternionFromRotation(&q1, &axisY, kPi * 0.5f);
    D3DRMQuaternionSlerp(&qMid, &q0, &q1, 0.5f);
    D3DRMMATRIX4D mat;
    D3DRMMatrixFromQuaternion(mat, &qMid);
    CHECK(Near(mat[1][1], 1.0f), "QuaternionSlerp Y-axis matrix preserves Y");
    CHECK(Near(mat[0][0], std::cos(kPi * 0.25f), 1e-2f), "QuaternionSlerp midpoint cos(45 deg)");
}

// =============================================================================
// Test 2b: A frame without a direction is turned the way Microsoft's d3drm.dll turns it
// =============================================================================
void TestNoDirection() {
    std::printf("--- Test 2b: SetOrientation without a direction ---\n");
    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate for orientations");
    LPDIRECT3DRMFRAME scene = nullptr, thing = nullptr;
    rm->CreateFrame(nullptr, &scene);
    rm->CreateFrame(scene, &thing);
    CHECK_HR(thing->SetOrientation(scene, 0, 0, 0, 0, 1, 0), "SetOrientation(0, 0, 0)");
    D3DVECTOR dir{}, up{};
    thing->GetOrientation(scene, &dir, &up);
    CHECK(Near(dir.x, 1) && Near(dir.y, 0) && Near(dir.z, 0), "No direction counts as (1, 0, 0)");
    CHECK(Near(up.x, 0) && Near(up.y, 1) && Near(up.z, 0), "Up stays up");
    thing->Release();
    scene->Release();
    rm->Release();
}

// =============================================================================
// Helper: Build exact d3drm_probe/cube_main.cpp colored cube
// =============================================================================
HRESULT BuildProbeCube(LPDIRECT3DRM rm, LPDIRECT3DRMMESHBUILDER* outMesh) {
    LPDIRECT3DRMMESHBUILDER mesh = nullptr;
    HRESULT hr = rm->CreateMeshBuilder(&mesh);
    if (FAILED(hr)) return hr;

    auto addQuad = [&](D3DVECTOR a, D3DVECTOR b, D3DVECTOR c, D3DVECTOR d, float r, float g, float bl) -> HRESULT {
        LPDIRECT3DRMFACE f = nullptr;
        HRESULT rhr = rm->CreateFace(&f);
        if (FAILED(rhr)) return rhr;
        f->AddVertex(a.x, a.y, a.z);
        f->AddVertex(b.x, b.y, b.z);
        f->AddVertex(c.x, c.y, c.z);
        f->AddVertex(d.x, d.y, d.z);
        f->SetColorRGB(r, g, bl);
        rhr = mesh->AddFace(f);
        f->Release();
        return rhr;
    };

    const D3DVECTOR p000{-1,-1,-1}, p001{-1,-1,1}, p010{-1,1,-1}, p011{-1,1,1};
    const D3DVECTOR p100{ 1,-1,-1}, p101{ 1,-1,1}, p110{ 1,1,-1}, p111{ 1,1,1};
    addQuad(p001, p101, p111, p011, 0.90f, 0.20f, 0.20f); // +Z red
    addQuad(p100, p000, p010, p110, 0.20f, 0.90f, 0.20f); // -Z green
    addQuad(p000, p001, p011, p010, 0.20f, 0.20f, 0.90f); // -X blue
    addQuad(p101, p100, p110, p111, 0.90f, 0.90f, 0.20f); // +X yellow
    addQuad(p010, p011, p111, p110, 0.20f, 0.90f, 0.90f); // +Y cyan
    addQuad(p000, p100, p101, p001, 0.90f, 0.20f, 0.90f); // -Y magenta

    *outMesh = mesh;
    return D3DRM_OK;
}

// =============================================================================
// Test 3: Cube scene render (Classic + Modern modes) + Viewport::Pick
// =============================================================================
void TestCubeRenderAndPick(const char* modeName) {
    std::printf("--- Test 3 (%s mode): Cube render + rotation + Viewport::Pick ---\n", modeName);
#if defined(_WIN32)
    _putenv_s("VWORLDS_RENDER_MODE", modeName);
#else
    setenv("VWORLDS_RENDER_MODE", modeName, 1);
#endif

    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate");
    LPDIRECT3DRMDEVICE dev = nullptr;
    CHECK_HR(rm->CreateDevice(640, 480, &dev), "CreateDevice(640,480)");

    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr, lightFrame = nullptr, cubeFrame = nullptr;
    CHECK_HR(rm->CreateFrame(nullptr, &scene), "CreateFrame scene");
    CHECK_HR(rm->CreateFrame(scene, &cam), "CreateFrame camera");
    CHECK_HR(rm->CreateFrame(scene, &lightFrame), "CreateFrame light");
    CHECK_HR(rm->CreateFrame(scene, &cubeFrame), "CreateFrame cube");

    LPDIRECT3DRMLIGHT amb = nullptr, dir = nullptr;
    CHECK_HR(rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 0.35f, 0.35f, 0.35f, &amb), "Create ambient");
    CHECK_HR(rm->CreateLightRGB(D3DRMLIGHT_DIRECTIONAL, 0.80f, 0.80f, 0.80f, &dir), "Create directional");
    scene->AddLight(amb);
    lightFrame->AddLight(dir);

    LPDIRECT3DRMMESHBUILDER cubeMesh = nullptr;
    CHECK_HR(BuildProbeCube(rm, &cubeMesh), "BuildProbeCube");
    cubeFrame->AddVisual(cubeMesh);

    scene->SetSceneBackgroundRGB(0.08f, 0.08f, 0.16f);
    cubeFrame->SetPosition(scene, 0.0f, 0.0f, 0.0f);
    cam->SetPosition(scene, 0.0f, 0.0f, -8.0f);
    cam->LookAt(cubeFrame, scene, D3DRMCONSTRAIN_Z);
    lightFrame->SetPosition(scene, -2.0f, 3.0f, -4.0f);
    lightFrame->LookAt(cubeFrame, scene, D3DRMCONSTRAIN_Z);

    LPDIRECT3DRMVIEWPORT vp = nullptr;
    CHECK_HR(rm->CreateViewport(dev, cam, 0, 0, 640, 480, &vp), "CreateViewport");
    vp->SetBack(100.0f);
    vp->SetFront(1.0f);
    vp->SetField(kPi / 4.0f);
    vp->SetProjection(D3DRMPROJECT_PERSPECTIVE);
    vp->SetUniformScaling(TRUE);

    CHECK_HR(vp->Clear(), "Viewport::Clear");
    CHECK_HR(vp->Render(scene), "Viewport::Render initial");
    CHECK_HR(dev->Update(), "Device::Update");
    CHECK(dev->GetTrianglesDrawn() >= 12, "Cube drew at least 12 triangles");

    const uint32_t* fb = nullptr;
    uint32_t fbW = 0, fbH = 0;
    CHECK(d3drm::GetDeviceFramebufferForTest(dev, &fb, &fbW, &fbH), "GetDeviceFramebufferForTest");
    CHECK(fbW == 640 && fbH == 480, "Framebuffer is 640x480");

    uint8_t br, bg, bb, cr, cg, cb;
    GetPixelRGB(fb, fbW, 5, 5, br, bg, bb);
    GetPixelRGB(fb, fbW, 320, 240, cr, cg, cb);
    std::printf("  [%s] corner=(%u,%u,%u) center_front=(%u,%u,%u) tris=%u\n",
                modeName, br, bg, bb, cr, cg, cb, static_cast<unsigned>(dev->GetTrianglesDrawn()));

    // Background corner should match (0.08, 0.08, 0.16) ~= (20, 20, 41)
    CHECK(std::abs(int(br) - 20) <= 3 && std::abs(int(bg) - 20) <= 3 && std::abs(int(bb) - 41) <= 3,
          "Corner matches dark blue background");
    // Center pixel hits -Z green face -> green channel dominates!
    CHECK(cg > 120 && cg > cr + 60 && cg > cb + 60, "Center pixel shows lit GREEN -Z cube face");

    // Count total non-background pixels
    size_t nonBg = 0;
    uint32_t bgSample = fb[5 * fbW + 5];
    for (size_t i = 0; i < size_t(fbW) * fbH; ++i) {
        if (fb[i] != bgSample) ++nonBg;
    }
    CHECK(nonBg > 4000, "Substantial cube coverage (>4000 non-background pixels)");

    // Rotate cube 180 deg around Y -> +Z red face now faces camera!
    cubeFrame->AddRotation(D3DRMCOMBINE_BEFORE, 0.0f, 1.0f, 0.0f, kPi);
    CHECK_HR(vp->Clear(), "Clear after rotate");
    CHECK_HR(vp->Render(scene), "Render after 180 deg Y rotate");
    GetPixelRGB(fb, fbW, 320, 240, cr, cg, cb);
    std::printf("  [%s] center_rotated_180=(%u,%u,%u)\n", modeName, cr, cg, cb);
    CHECK(cr > 120 && cr > cg + 60 && cr > cb + 60, "Rotated center pixel shows lit RED +Z cube face");

    // Viewport::Pick center (should hit cubeMesh inside [scene, cubeFrame]) vs corner (miss)
    LPDIRECT3DRMPICKEDARRAY pickedCenter = nullptr;
    CHECK_HR(vp->Pick(320, 240, &pickedCenter), "Viewport::Pick center");
    CHECK(pickedCenter && pickedCenter->GetSize() >= 1, "Pick center hit cube");
    if (pickedCenter && pickedCenter->GetSize() >= 1) {
        LPDIRECT3DRMVISUAL hitVis = nullptr;
        LPDIRECT3DRMFRAMEARRAY hitFrames = nullptr;
        D3DRMPICKDESC desc{};
        CHECK_HR(pickedCenter->GetPick(0, &hitVis, &hitFrames, &desc), "GetPick(0)");
        CHECK(hitVis != nullptr && hitFrames != nullptr, "Pick returned visual and frame path");
        CHECK(hitFrames->GetSize() == 2, "Pick frame path length == 2 (scene -> cubeFrame)");
        if (hitVis) hitVis->Release();
        if (hitFrames) hitFrames->Release();
    }
    if (pickedCenter) pickedCenter->Release();

    LPDIRECT3DRMPICKEDARRAY pickedCorner = nullptr;
    CHECK_HR(vp->Pick(5, 5, &pickedCorner), "Viewport::Pick corner");
    CHECK(pickedCorner && pickedCorner->GetSize() == 0, "Pick corner missed cube (0 hits)");
    if (pickedCorner) pickedCorner->Release();

    vp->Release();
    cubeMesh->Release();
    dir->Release();
    amb->Release();
    cubeFrame->Release();
    lightFrame->Release();
    cam->Release();
    scene->Release();
    dev->Release();
    rm->Release();
}

// =============================================================================
// Test 3b: Faces are drawn and picked from the front only, so one can look out of a thing
// =============================================================================
void TestInsideOfThings(const char* modeName) {
    std::printf("--- Test 3b (%s mode): Looking out of a cube ---\n", modeName);
#if defined(_WIN32)
    _putenv_s("VWORLDS_RENDER_MODE", modeName);
#else
    setenv("VWORLDS_RENDER_MODE", modeName, 1);
#endif
    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate for a look out of a cube");
    LPDIRECT3DRMDEVICE dev = nullptr;
    rm->CreateDevice(160, 120, &dev);
    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr, around = nullptr, ahead = nullptr;
    rm->CreateFrame(nullptr, &scene);
    rm->CreateFrame(scene, &cam);
    rm->CreateFrame(scene, &around);
    rm->CreateFrame(scene, &ahead);
    LPDIRECT3DRMLIGHT amb = nullptr;
    rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 1.0f, 1.0f, 1.0f, &amb);
    scene->AddLight(amb);
    LPDIRECT3DRMMESHBUILDER cube = nullptr;
    CHECK_HR(BuildProbeCube(rm, &cube), "BuildProbeCube");
    around->AddVisual(cube);
    ahead->AddVisual(cube);
    around->SetName("around");
    ahead->SetName("ahead");
    ahead->SetPosition(scene, 0, 0, 8.0f);

    LPDIRECT3DRMVIEWPORT vp = nullptr;
    rm->CreateViewport(dev, cam, 0, 0, 160, 120, &vp);
    vp->SetFront(0.5f); vp->SetBack(50.0f); vp->SetField(0.25f);
    vp->Clear();
    vp->Render(scene);
    const uint32_t* fb = nullptr; uint32_t w = 0, h = 0;
    uint8_t r = 0, g = 0, b = 0;
    d3drm::GetDeviceFramebufferForTest(dev, &fb, &w, &h);
    GetPixelRGB(fb, w, 80, 60, r, g, b);
    CHECK(g > 180 && r < 80 && b < 80, "The green front of the cube ahead shows through the cube around the viewer");
    GetPixelRGB(fb, w, 20, 60, r, g, b);
    CHECK(r == 0 && g == 0 && b == 0, "and nothing of the one around");

    LPDIRECT3DRMPICKEDARRAY picks = nullptr;
    CHECK_HR(vp->Pick(80, 60, &picks), "Pick out of a cube");
    CHECK(picks && picks->GetSize() == 1, "Only what can be seen is picked");
    if (picks) picks->Release();
    vp->Release();
    cube->Release();
    amb->Release();
    ahead->Release();
    around->Release();
    cam->Release();
    scene->Release();
    dev->Release();
    rm->Release();
}

// =============================================================================
// Test 4: AnimationSet2 / Animation2 keyframe interpolation + Clone round-trip
// =============================================================================
void TestAnimationSetAndInterpolators() {
    std::printf("--- Test 4: AnimationSet2/Animation2 + FrameInterpolator/LightInterpolator ---\n");
    LPDIRECT3DRM rm = nullptr;
    LPDIRECT3DRM3 rm3 = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate");
    CHECK_HR(rm->QueryInterface(D3DRM_IID_IDirect3DRM3, reinterpret_cast<void**>(&rm3)), "QI RM3");

    LPDIRECT3DRMFRAME3 scene = nullptr, node = nullptr;
    CHECK_HR(rm3->CreateFrame(nullptr, &scene), "CreateFrame3 scene");
    CHECK_HR(rm3->CreateFrame(scene, &node), "CreateFrame3 node");

    LPDIRECT3DRMANIMATIONSET2 aset = nullptr;
    LPDIRECT3DRMANIMATION2 anim = nullptr;
    CHECK_HR(rm3->CreateAnimationSet(&aset), "CreateAnimationSet2");
    CHECK_HR(rm3->CreateAnimation(&anim), "CreateAnimation2");
    CHECK_HR(anim->SetFrame(node), "Animation2::SetFrame");

    // Verify GetFrame COM identity matches node exactly (D3DFrameCopy depends on ==)
    LPDIRECT3DRMFRAME3 gotNode = nullptr;
    CHECK_HR(anim->GetFrame(&gotNode), "Animation2::GetFrame");
    CHECK(gotNode == node, "Animation2::GetFrame identity == Frame3");
    gotNode->Release();

    // Add position, scale, and rotation keys
    CHECK_HR(anim->AddPositionKey(0.0f, 0.0f, 0.0f, 0.0f), "AddPositionKey t=0");
    CHECK_HR(anim->AddPositionKey(10.0f, 10.0f, 20.0f, 30.0f), "AddPositionKey t=10");
    CHECK_HR(anim->AddScaleKey(0.0f, 1.0f, 1.0f, 1.0f), "AddScaleKey t=0");
    CHECK_HR(anim->AddScaleKey(10.0f, 3.0f, 3.0f, 3.0f), "AddScaleKey t=10");
    D3DVECTOR yAxis{ 0, 1, 0 };
    D3DRMQUATERNION q0, q1;
    D3DRMQuaternionFromRotation(&q0, &yAxis, 0.0f);
    D3DRMQuaternionFromRotation(&q1, &yAxis, kPi * 0.5f);
    CHECK_HR(anim->AddRotateKey(0.0f, &q0), "AddRotateKey t=0");
    CHECK_HR(anim->AddRotateKey(10.0f, &q1), "AddRotateKey t=10");

    // GetKeys count and retrieval
    DWORD keyCount = 0;
    CHECK_HR(anim->GetKeys(0.0f, 10.0f, &keyCount, nullptr), "GetKeys count");
    CHECK(keyCount == 6, "GetKeys count == 6");
    std::vector<D3DRMANIMATIONKEY> keys(keyCount);
    CHECK_HR(anim->GetKeys(0.0f, 10.0f, &keyCount, keys.data()), "GetKeys fill");
    CHECK(keyCount == 6, "GetKeys filled 6 keys");

    CHECK_HR(aset->AddAnimation(anim), "AddAnimation");
    CHECK_HR(aset->SetTime(5.0f), "AnimationSet2::SetTime(5.0)");

    D3DVECTOR pos{};
    node->GetPosition(scene, &pos);
    CHECK(Near(pos.x, 5.0f) && Near(pos.y, 10.0f) && Near(pos.z, 15.0f), "Position interpolated to midpoint (5,10,15)");

    // Clone AnimationSet2 round-trip (D3DFrameCopy pattern)
    LPDIRECT3DRMANIMATIONSET2 clonedSet = nullptr;
    CHECK_HR(aset->Clone(nullptr, D3DRM_IID_IDirect3DRMAnimationSet2, reinterpret_cast<void**>(&clonedSet)), "AnimationSet2::Clone");
    LPDIRECT3DRMANIMATIONARRAY anims = nullptr;
    CHECK_HR(clonedSet->GetAnimations(&anims), "Cloned GetAnimations");
    CHECK(anims && anims->GetSize() == 1, "Cloned set has 1 animation");
    if (anims) anims->Release();
    clonedSet->Release();

    // Frame::Clone must NOT share source visuals or lights (matches Microsoft D3DRM & V-Worlds D3DFrameCopy)
    {
        LPDIRECT3DRMFRAME srcF = nullptr, dstF = nullptr;
        LPDIRECT3DRMMESHBUILDER srcMb = nullptr;
        LPDIRECT3DRMLIGHT srcLt = nullptr;
        CHECK_HR(rm->CreateFrame(nullptr, &srcF), "Frame::Clone srcFrame");
        CHECK_HR(rm->CreateMeshBuilder(&srcMb), "Frame::Clone srcMesh");
        CHECK_HR(rm->CreateLightRGB(D3DRMLIGHT_POINT, 1.0f, 1.0f, 1.0f, &srcLt), "Frame::Clone srcLight");
        CHECK_HR(srcF->AddVisual(srcMb), "Frame::Clone AddVisual");
        CHECK_HR(srcF->AddLight(srcLt), "Frame::Clone AddLight");
        CHECK_HR(srcF->SetPosition(nullptr, 3.0f, 4.0f, 5.0f), "Frame::Clone SetPosition");
        CHECK_HR(srcF->Clone(nullptr, D3DRM_IID_IDirect3DRMFrame, reinterpret_cast<void**>(&dstF)), "Frame::Clone");
        LPDIRECT3DRMVISUALARRAY dstVis = nullptr;
        LPDIRECT3DRMLIGHTARRAY dstLts = nullptr;
        CHECK_HR(dstF->GetVisuals(&dstVis), "Frame::Clone GetVisuals");
        CHECK_HR(dstF->GetLights(&dstLts), "Frame::Clone GetLights");
        CHECK(dstVis && dstVis->GetSize() == 0, "Frame::Clone does not share source visuals");
        CHECK(dstLts && dstLts->GetSize() == 0, "Frame::Clone does not share source lights");
        D3DVECTOR cpos{};
        CHECK_HR(dstF->GetPosition(nullptr, &cpos), "Frame::Clone GetPosition");
        CHECK(Near(cpos.x, 3.0f) && Near(cpos.y, 4.0f) && Near(cpos.z, 5.0f), "Frame::Clone preserves transform");
        if (dstVis) dstVis->Release();
        if (dstLts) dstLts->Release();
        dstF->Release();
        srcLt->Release();
        srcMb->Release();
        srcF->Release();
    }

    // FrameInterpolator + LightInterpolator (V-Worlds mmthing.cpp pattern)
    LPDIRECT3DRMINTERPOLATOR fi = nullptr;
    CHECK_HR(rm->CreateObject(D3DRM_CLSID_CDirect3DRMFrameInterpolator, nullptr, D3DRM_IID_IDirect3DRMInterpolator, reinterpret_cast<void**>(&fi)),
             "CreateObject FrameInterpolator");
    LPDIRECT3DRMFRAME fiFrame = nullptr;
    CHECK_HR(fi->QueryInterface(D3DRM_IID_IDirect3DRMFrame, reinterpret_cast<void**>(&fiFrame)), "QI Frame on FrameInterpolator");
    fi->SetIndex(0.0f);
    fiFrame->SetPosition(nullptr, 0.0f, 0.0f, 0.0f);
    fi->SetIndex(1.0f);
    fiFrame->SetPosition(nullptr, 4.0f, 8.0f, 12.0f);
    fiFrame->Release();

    LPDIRECT3DRMFRAME targetF = nullptr;
    CHECK_HR(rm->CreateFrame(nullptr, &targetF), "CreateFrame target for interpolator");
    CHECK_HR(fi->AttachObject(targetF), "FrameInterpolator::AttachObject");
    CHECK_HR(fi->Interpolate(0.5f, nullptr, D3DRMINTERPOLATION_OPEN | D3DRMINTERPOLATION_LINEAR), "FrameInterpolator::Interpolate(0.5)");
    D3DVECTOR ipos{};
    targetF->GetPosition(nullptr, &ipos);
    CHECK(Near(ipos.x, 2.0f) && Near(ipos.y, 4.0f) && Near(ipos.z, 6.0f), "FrameInterpolator midpoint (2,4,6)");

    LPDIRECT3DRMINTERPOLATOR li = nullptr;
    CHECK_HR(rm->CreateObject(D3DRM_CLSID_CDirect3DRMLightInterpolator, nullptr, D3DRM_IID_IDirect3DRMInterpolator, reinterpret_cast<void**>(&li)),
             "CreateObject LightInterpolator");
    LPDIRECT3DRMLIGHT liLight = nullptr;
    CHECK_HR(li->QueryInterface(D3DRM_IID_IDirect3DRMLight, reinterpret_cast<void**>(&liLight)), "QI Light on LightInterpolator");
    li->SetIndex(0.0f);
    liLight->SetColorRGB(0.0f, 0.0f, 0.0f);
    li->SetIndex(1.0f);
    liLight->SetColorRGB(1.0f, 0.5f, 0.0f);
    liLight->Release();

    LPDIRECT3DRMLIGHT realLight = nullptr;
    CHECK_HR(rm->CreateLightRGB(D3DRMLIGHT_POINT, 0, 0, 0, &realLight), "CreateLight target");
    CHECK_HR(li->AttachObject(realLight), "LightInterpolator::AttachObject");
    CHECK_HR(li->Interpolate(0.5f, nullptr, D3DRMINTERPOLATION_OPEN | D3DRMINTERPOLATION_LINEAR), "LightInterpolator::Interpolate(0.5)");
    CHECK(Near(D3DRMColorGetRed(realLight->GetColor()), 0.5f, 0.02f), "LightInterpolator midpoint red=0.5");

    realLight->Release();
    li->Release();
    targetF->Release();
    fi->Release();
    anim->Release();
    aset->Release();
    node->Release();
    scene->Release();
    rm3->Release();
    rm->Release();
}

// =============================================================================
// Test 5: ProgressiveMesh, Texture, Wrap, UserVisual callback
// =============================================================================
void TestProgressiveMeshTextureAndUserVisual() {
    std::printf("--- Test 5: ProgressiveMesh + Texture + Wrap + UserVisual ---\n");
    LPDIRECT3DRM rm = nullptr;
    LPDIRECT3DRM2 rm2 = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate");
    CHECK_HR(rm->QueryInterface(D3DRM_IID_IDirect3DRM2, reinterpret_cast<void**>(&rm2)), "QI RM2");

    // In-memory text .x quad for ProgressiveMesh::Load
    static const char kQuadX[] =
        "xof 0302txt 0032\n"
        "Mesh QuadMesh {\n"
        "  4;\n"
        "  -1.0; -1.0; 0.0;,\n"
        "  -1.0;  1.0; 0.0;,\n"
        "   1.0;  1.0; 0.0;,\n"
        "   1.0; -1.0; 0.0;;\n"
        "  1;\n"
        "  4;0,1,2,3;;\n"
        "  MeshMaterialList {\n"
        "    1;\n"
        "    1;\n"
        "    0;;\n"
        "    Material {\n"
        "      0.1; 0.4; 0.95; 1.0;;\n"
        "      0.0;\n"
        "      0.0; 0.0; 0.0;;\n"
        "      0.0; 0.0; 0.0;;\n"
        "    }\n"
        "  }\n"
        "}\n";

    LPDIRECT3DRMPROGRESSIVEMESH pm = nullptr;
    CHECK_HR(rm2->CreateProgressiveMesh(&pm), "CreateProgressiveMesh");
    D3DRMLOADMEMORY mem{ const_cast<char*>(kQuadX), static_cast<DWORD>(sizeof(kQuadX) - 1) };
    CHECK_HR(pm->Load(&mem, nullptr, D3DRMLOAD_FROMMEMORY, nullptr, nullptr), "ProgressiveMesh::Load from memory");

    D3DRMPMESHLOADSTATUS st{};
    CHECK_HR(pm->GetLoadStatus(&st), "ProgressiveMesh::GetLoadStatus");
    CHECK(st.dwVerticesLoaded == 4 && st.dwFacesLoaded == 1, "PM loaded 4 verts, 1 face");
    CHECK((st.dwFlags & D3DRMPMESHSTATUS_COMPLETE) != 0, "PM status COMPLETE");

    DWORD vMin = 0, vMax = 0, fMin = 0, fMax = 0;
    CHECK_HR(pm->GetVertexDetailRange(&vMin, &vMax), "PM GetVertexDetailRange");
    CHECK_HR(pm->GetFaceDetailRange(&fMin, &fMax), "PM GetFaceDetailRange");
    CHECK(vMax == 4 && fMax == 1, "PM ranges valid");

    // Render PM + UserVisual callback verification
    LPDIRECT3DRMDEVICE dev = nullptr;
    CHECK_HR(rm->CreateDevice(160, 120, &dev), "CreateDevice(160,120)");
    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr, obj = nullptr;
    rm->CreateFrame(nullptr, &scene);
    rm->CreateFrame(scene, &cam);
    rm->CreateFrame(scene, &obj);
    cam->SetPosition(scene, 0, 0, -4);
    cam->LookAt(obj, scene, D3DRMCONSTRAIN_Z);
    scene->SetSceneBackgroundRGB(0.0f, 0.0f, 0.0f);

    LPDIRECT3DRMLIGHT amb = nullptr;
    rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 1.0f, 1.0f, 1.0f, &amb);
    scene->AddLight(amb);
    obj->AddVisual(pm);

    int uvCallbackCount = 0;
    auto uvCb = [](LPDIRECT3DRMUSERVISUAL, LPVOID arg, D3DRMUSERVISUALREASON reason, LPDIRECT3DRMDEVICE, LPDIRECT3DRMVIEWPORT) -> int {
        if (reason == D3DRMUSERVISUAL_RENDER) ++(*static_cast<int*>(arg));
        return TRUE;
    };
    LPDIRECT3DRMUSERVISUAL uv = nullptr;
    CHECK_HR(rm->CreateUserVisual(+uvCb, &uvCallbackCount, &uv), "CreateUserVisual");
    obj->AddVisual(uv);

    LPDIRECT3DRMVIEWPORT vp = nullptr;
    rm->CreateViewport(dev, cam, 0, 0, 160, 120, &vp);
    vp->SetFront(0.5f); vp->SetBack(50.0f); vp->SetField(0.5f);
    vp->Clear();
    vp->Render(scene);

    CHECK(uvCallbackCount == 1, "UserVisual RENDER callback invoked during Viewport::Render");
    const uint32_t* fb = nullptr; uint32_t w = 0, h = 0;
    d3drm::GetDeviceFramebufferForTest(dev, &fb, &w, &h);
    uint8_t r, g, b;
    GetPixelRGB(fb, w, 80, 60, r, g, b);
    CHECK(b > 180 && b > r + 100, "ProgressiveMesh quad rendered bright blue at center");

    // A callback may take its user visual out of the scene, as V-Worlds' videos do when they are over.
    struct Once { LPDIRECT3DRMFRAME frame; int calls; } once{ obj, 0 };
    auto onceCb = [](LPDIRECT3DRMUSERVISUAL self, LPVOID arg, D3DRMUSERVISUALREASON, LPDIRECT3DRMDEVICE, LPDIRECT3DRMVIEWPORT) -> int {
        auto* o = static_cast<Once*>(arg);
        ++o->calls;
        o->frame->DeleteVisual(self);
        return TRUE;
    };
    LPDIRECT3DRMUSERVISUAL uvOnce = nullptr;
    rm->CreateUserVisual(+onceCb, &once, &uvOnce);
    obj->DeleteVisual(uv);
    obj->AddVisual(uvOnce);
    obj->AddVisual(uv);
    uvOnce->Release(); // so the frame's reference is the last one
    vp->Render(scene);
    vp->Render(scene);
    CHECK(once.calls == 1, "A callback can remove its own user visual");
    CHECK(uvCallbackCount >= 2, "and the next one is still called");

    // In-memory Texture (D3DRMIMAGE 2x2 solid magenta) applied to a MeshBuilder via Wrap
    uint8_t texPixels[2 * 2 * 4] = {
        255, 0, 255, 255,  255, 0, 255, 255,
        255, 0, 255, 255,  255, 0, 255, 255
    };
    D3DRMIMAGE img{};
    img.width = 2; img.height = 2; img.aspectx = 1; img.aspecty = 1;
    img.depth = 32; img.rgb = TRUE; img.bytes_per_line = 8;
    img.buffer1 = texPixels;
    img.red_mask = 0x000000FFu; img.green_mask = 0x0000FF00u; img.blue_mask = 0x00FF0000u; img.alpha_mask = 0xFF000000u;
    LPDIRECT3DRMTEXTURE tex = nullptr;
    CHECK_HR(rm->CreateTexture(&img, &tex), "CreateTexture from 32bpp D3DRMIMAGE");

    LPDIRECT3DRMMESHBUILDER mb = nullptr;
    rm->CreateMeshBuilder(&mb);
    CHECK_HR(mb->Load(&mem, nullptr, D3DRMLOAD_FROMMEMORY, nullptr, nullptr), "MeshBuilder::Load quad");
    mb->SetColorRGB(1.0f, 1.0f, 1.0f);
    mb->SetTexture(tex);
    LPDIRECT3DRMWRAP wrap = nullptr;
    CHECK_HR(rm->CreateWrap(D3DRMWRAP_FLAT, nullptr, 0,0,0, 0,0,1, 0,1,0, 0.5f,0.5f, 0.5f,0.5f, &wrap), "CreateWrap");
    CHECK_HR(wrap->Apply(mb), "Wrap::Apply");

    obj->DeleteVisual(pm);
    obj->AddVisual(mb);
    vp->Clear();
    vp->Render(scene);
    GetPixelRGB(fb, w, 80, 60, r, g, b);
    CHECK(r > 200 && b > 200 && g < 30, "Textured quad rendered magenta from D3DRMIMAGE");

    wrap->Release();
    mb->Release();
    tex->Release();
    vp->Release();
    uv->Release();
    amb->Release();
    obj->Release();
    cam->Release();
    scene->Release();
    dev->Release();
    pm->Release();
    rm2->Release();
    rm->Release();
}

// =============================================================================
// Test 5b: Decal & DirectDraw Surface Color-Key Transparency (Classic + Modern)
// =============================================================================
#if defined(_WIN32)
class MockColorKeySurface final : public IDirectDrawSurface {
public:
    MockColorKeySurface(uint32_t w, uint32_t h, const uint32_t* xrgbPixels, DWORD keyLow, DWORD keyHigh)
        : w_(w), h_(h), pixels_(xrgbPixels, xrgbPixels + static_cast<size_t>(w) * h), keyLow_(keyLow), keyHigh_(keyHigh) {}

    bool colorKeyQueriedBeforeLock = false;
    bool colorKeyRejectedWhileLocked = false;
    const std::vector<uint32_t>& Pixels() const { return pixels_; }

    STDMETHODIMP QueryInterface(REFIID, LPVOID* ppv) override { if (ppv) *ppv = nullptr; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override { ULONG r = --refs_; if (r == 0) delete this; return r; }
    STDMETHODIMP AddAttachedSurface(LPDIRECTDRAWSURFACE) override { return E_NOTIMPL; }
    STDMETHODIMP AddOverlayDirtyRect(LPRECT) override { return E_NOTIMPL; }
    STDMETHODIMP Blt(LPRECT, LPDIRECTDRAWSURFACE, LPRECT, DWORD, LPDDBLTFX) override { return E_NOTIMPL; }
    STDMETHODIMP BltBatch(LPDDBLTBATCH, DWORD, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP BltFast(DWORD, DWORD, LPDIRECTDRAWSURFACE, LPRECT, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP DeleteAttachedSurface(DWORD, LPDIRECTDRAWSURFACE) override { return E_NOTIMPL; }
    STDMETHODIMP EnumAttachedSurfaces(LPVOID, LPDDENUMSURFACESCALLBACK) override { return E_NOTIMPL; }
    STDMETHODIMP EnumOverlayZOrders(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK) override { return E_NOTIMPL; }
    STDMETHODIMP Flip(LPDIRECTDRAWSURFACE, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetAttachedSurface(LPDDSCAPS, LPDIRECTDRAWSURFACE*) override { return E_NOTIMPL; }
    STDMETHODIMP GetBltStatus(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetCaps(LPDDSCAPS) override { return E_NOTIMPL; }
    STDMETHODIMP GetClipper(LPDIRECTDRAWCLIPPER*) override { return E_NOTIMPL; }
    STDMETHODIMP GetColorKey(DWORD flags, LPDDCOLORKEY ck) override {
        if (locked_) {
            colorKeyRejectedWhileLocked = true;
            return DDERR_SURFACEBUSY;
        }
        if ((flags & DDCKEY_SRCBLT) && ck) {
            ck->dwColorSpaceLowValue = keyLow_;
            ck->dwColorSpaceHighValue = keyHigh_;
            colorKeyQueriedBeforeLock = true;
            return DD_OK;
        }
        return DDERR_NOCOLORKEY;
    }
    STDMETHODIMP GetDC(HDC*) override { return E_NOTIMPL; }
    STDMETHODIMP GetFlipStatus(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetOverlayPosition(LPLONG, LPLONG) override { return E_NOTIMPL; }
    STDMETHODIMP GetPalette(LPDIRECTDRAWPALETTE* p) override {
        if (locked_) return DDERR_SURFACEBUSY;
        if (p) *p = nullptr;
        return DDERR_NOPALETTEATTACHED;
    }
    STDMETHODIMP GetPixelFormat(LPDDPIXELFORMAT) override { return E_NOTIMPL; }
    STDMETHODIMP GetSurfaceDesc(LPDDSURFACEDESC ddsd) override {
        if (!ddsd) return DDERR_INVALIDPARAMS;
        ddsd->dwFlags = DDSD_WIDTH | DDSD_HEIGHT;
        ddsd->dwWidth = w_;
        ddsd->dwHeight = h_;
        return DD_OK;
    }
    STDMETHODIMP Initialize(LPDIRECTDRAW, LPDDSURFACEDESC) override { return E_NOTIMPL; }
    STDMETHODIMP IsLost() override { return DD_OK; }
    STDMETHODIMP Lock(LPRECT, LPDDSURFACEDESC ddsd, DWORD, HANDLE) override {
        if (!ddsd) return DDERR_INVALIDPARAMS;
        locked_ = true;
        ddsd->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_LPSURFACE;
        ddsd->dwWidth = w_;
        ddsd->dwHeight = h_;
        ddsd->lPitch = static_cast<LONG>(w_ * 4);
        ddsd->lpSurface = pixels_.data();
        ddsd->ddpfPixelFormat = {};
        ddsd->ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
        ddsd->ddpfPixelFormat.dwFlags = DDPF_RGB;
        ddsd->ddpfPixelFormat.dwRGBBitCount = 32;
        ddsd->ddpfPixelFormat.dwRBitMask = 0x00FF0000u;
        ddsd->ddpfPixelFormat.dwGBitMask = 0x0000FF00u;
        ddsd->ddpfPixelFormat.dwBBitMask = 0x000000FFu;
        ddsd->ddpfPixelFormat.dwRGBAlphaBitMask = 0x00000000u;
        return DD_OK;
    }
    STDMETHODIMP ReleaseDC(HDC) override { return E_NOTIMPL; }
    STDMETHODIMP Restore() override { return DD_OK; }
    STDMETHODIMP SetClipper(LPDIRECTDRAWCLIPPER) override { return E_NOTIMPL; }
    STDMETHODIMP SetColorKey(DWORD, LPDDCOLORKEY) override { return E_NOTIMPL; }
    STDMETHODIMP SetOverlayPosition(LONG, LONG) override { return E_NOTIMPL; }
    STDMETHODIMP SetPalette(LPDIRECTDRAWPALETTE) override { return E_NOTIMPL; }
    STDMETHODIMP Unlock(LPVOID) override { locked_ = false; return DD_OK; }
    STDMETHODIMP UpdateOverlay(LPRECT, LPDIRECTDRAWSURFACE, LPRECT, DWORD, LPDDOVERLAYFX) override { return E_NOTIMPL; }
    STDMETHODIMP UpdateOverlayDisplay(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UpdateOverlayZOrder(DWORD, LPDIRECTDRAWSURFACE) override { return E_NOTIMPL; }

private:
    ULONG refs_ = 1;
    uint32_t w_ = 0, h_ = 0;
    std::vector<uint32_t> pixels_;
    DWORD keyLow_ = 0, keyHigh_ = 0;
    bool locked_ = false;
};
#endif

void TestColorKeyTransparency(const char* modeName) {
    std::printf("--- Test 5b (%s mode): Decal & DDCKEY_SRCBLT color-key transparency ---\n", modeName);
#if defined(_WIN32)
    _putenv_s("VWORLDS_RENDER_MODE", modeName);
#else
    setenv("VWORLDS_RENDER_MODE", modeName, 1);
#endif

    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate for transparency test");
    LPDIRECT3DRMDEVICE dev = nullptr;
    CHECK_HR(rm->CreateDevice(160, 120, &dev), "CreateDevice(160,120) for transparency");

    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr, obj = nullptr;
    rm->CreateFrame(nullptr, &scene);
    rm->CreateFrame(scene, &cam);
    rm->CreateFrame(scene, &obj);
    cam->SetPosition(scene, 0, 0, -2.0f);
    cam->LookAt(obj, scene, D3DRMCONSTRAIN_Z);
    // Bright green background so transparent cutout pixels are unmistakable.
    scene->SetSceneBackgroundRGB(0.0f, 1.0f, 0.0f);

    LPDIRECT3DRMLIGHT amb = nullptr;
    rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 1.0f, 1.0f, 1.0f, &amb);
    scene->AddLight(amb);

    // 8x8 RGBA texture: outer 2-texel border is black (0,0,0), inner 4x4 is magenta (255,0,255).
    uint8_t texPixels[8 * 8 * 4]{};
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            bool inner = (x >= 2 && x < 6 && y >= 2 && y < 6);
            size_t idx = static_cast<size_t>(y * 8 + x) * 4;
            texPixels[idx + 0] = inner ? 255 : 0;
            texPixels[idx + 1] = 0;
            texPixels[idx + 2] = inner ? 255 : 0;
            texPixels[idx + 3] = 255;
        }
    }
    D3DRMIMAGE img{};
    img.width = 8; img.height = 8; img.aspectx = 1; img.aspecty = 1;
    img.depth = 32; img.rgb = TRUE; img.bytes_per_line = 32;
    img.buffer1 = texPixels;
    img.red_mask = 0x000000FFu; img.green_mask = 0x0000FF00u;
    img.blue_mask = 0x00FF0000u; img.alpha_mask = 0xFF000000u;

    LPDIRECT3DRMTEXTURE tex = nullptr;
    CHECK_HR(rm->CreateTexture(&img, &tex), "CreateTexture(8x8) for decal transparency");

    // Unit quad [-1, 1] x [-1, 1] at z=0 with flat UV wrap [0..1].
    LPDIRECT3DRMMESHBUILDER mb = nullptr;
    rm->CreateMeshBuilder(&mb);
    LPDIRECT3DRMFACE face = nullptr;
    rm->CreateFace(&face);
    face->AddVertex(-1.0f, -1.0f, 0.0f);
    face->AddVertex(-1.0f,  1.0f, 0.0f);
    face->AddVertex( 1.0f,  1.0f, 0.0f);
    face->AddVertex( 1.0f, -1.0f, 0.0f);
    face->SetColorRGB(1.0f, 1.0f, 1.0f);
    mb->AddFace(face);
    face->Release();
    mb->SetColorRGB(1.0f, 1.0f, 1.0f);
    mb->SetTexture(tex);
    LPDIRECT3DRMWRAP wrap = nullptr;
    rm->CreateWrap(D3DRMWRAP_FLAT, nullptr, 0,0,0, 0,0,1, 0,1,0, 0.5f,0.5f, 0.5f,0.5f, &wrap);
    wrap->Apply(mb);
    obj->AddVisual(mb);

    LPDIRECT3DRMVIEWPORT vp = nullptr;
    rm->CreateViewport(dev, cam, 0, 0, 160, 120, &vp);
    vp->SetFront(0.5f); vp->SetBack(50.0f); vp->SetField(0.5f);

    const uint32_t* fb = nullptr; uint32_t w = 0, h = 0;
    d3drm::GetDeviceFramebufferForTest(dev, &fb, &w, &h);
    uint8_t r = 0, g = 0, b = 0;

    // 1) Opaque first: quad border at (50, 40) renders black, center (80, 60) renders magenta.
    vp->Clear();
    vp->Render(scene);
    GetPixelRGB(fb, w, 80, 60, r, g, b);
    CHECK(r > 180 && b > 180 && g < 40, "Opaque quad center is magenta");
    GetPixelRGB(fb, w, 50, 40, r, g, b);
    CHECK(r < 30 && g < 30 && b < 30, "Opaque quad border covers background with black");

    // 2) Enable decal color-key transparency for black (0,0,0): border punches through to green!
    CHECK_HR(tex->SetDecalTransparentColor(D3DRMCreateColorRGB(0.0f, 0.0f, 0.0f)), "SetDecalTransparentColor(black)");
    CHECK_HR(tex->SetDecalTransparency(TRUE), "SetDecalTransparency(TRUE)");
    vp->Clear();
    vp->Render(scene);
    GetPixelRGB(fb, w, 80, 60, r, g, b);
    CHECK(r > 180 && b > 180 && g < 40, "Color-keyed quad center stays magenta");
    GetPixelRGB(fb, w, 50, 40, r, g, b);
    CHECK(g > 180 && r < 40 && b < 40, "Color-keyed quad border discards black to reveal green background");

#if defined(_WIN32)
    // 3) DirectDraw DDCKEY_SRCBLT surface path (X8R8G8B8 with 0xFF unused alpha bits,
    //    strict pre-Lock GetColorKey ordering check).
    uint32_t xrgb[8 * 8]{};
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            bool inner = (x >= 2 && x < 6 && y >= 2 && y < 6);
            xrgb[y * 8 + x] = inner ? 0xFFFF00FFu : 0xFF000000u;
        }
    }
    auto* mockSurf = new MockColorKeySurface(8, 8, xrgb, 0x00000000u, 0x00000000u);
    LPDIRECT3DRMTEXTURE surfTex = nullptr;
    CHECK_HR(rm->CreateTextureFromSurface(mockSurf, &surfTex), "CreateTextureFromSurface with DDCKEY_SRCBLT");
    CHECK(mockSurf->colorKeyQueriedBeforeLock, "GetColorKey(DDCKEY_SRCBLT) queried before Lock()");
    CHECK(!mockSurf->colorKeyRejectedWhileLocked, "GetColorKey never called while surface locked");

    mb->SetTexture(surfTex);
    vp->Clear();
    vp->Render(scene);
    GetPixelRGB(fb, w, 80, 60, r, g, b);
    CHECK(r > 180 && b > 180 && g < 40, "Surface color-keyed sprite center is magenta");
    GetPixelRGB(fb, w, 50, 40, r, g, b);
    CHECK(g > 180 && r < 40 && b < 40, "Surface color-keyed sprite border discards X8R8G8B8 black to green");
    surfTex->Release();
    mockSurf->Release();
#endif

    vp->Release();
    wrap->Release();
    mb->Release();
    tex->Release();
    amb->Release();
    obj->Release();
    cam->Release();
    scene->Release();
    dev->Release();
    rm->Release();
}

// =============================================================================
// Test 5c: Decals: textures in the scene by themselves, such as the names of people
// =============================================================================
void TestDecals(const char* modeName) {
    std::printf("--- Test 5c (%s mode): Decals that face the viewer ---\n", modeName);
#if defined(_WIN32)
    _putenv_s("VWORLDS_RENDER_MODE", modeName);
#else
    setenv("VWORLDS_RENDER_MODE", modeName, 1);
#endif

    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate for decals");
    LPDIRECT3DRMDEVICE dev = nullptr;
    CHECK_HR(rm->CreateDevice(160, 120, &dev), "CreateDevice(160,120) for decals");

    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr, obj = nullptr;
    rm->CreateFrame(nullptr, &scene);
    rm->CreateFrame(scene, &cam);
    rm->CreateFrame(scene, &obj);
    scene->SetSceneBackgroundRGB(0.0f, 1.0f, 0.0f);
    cam->SetPosition(scene, 0, 0, -4.0f);
    // Neither of these may show: a decal looks the same from everywhere, in the size it was given.
    obj->AddRotation(D3DRMCOMBINE_REPLACE, 0, 1, 0, kPi / 2);
    obj->AddScale(D3DRMCOMBINE_BEFORE, 3.0f, 3.0f, 3.0f);

    // The left half is red. The right half is blue above and white below.
    uint8_t texPixels[8 * 8 * 4]{};
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            uint8_t* p = texPixels + static_cast<size_t>(y * 8 + x) * 4;
            p[0] = (x < 4 || y >= 4) ? 255 : 0;
            p[1] = (x >= 4 && y >= 4) ? 255 : 0;
            p[2] = x >= 4 ? 255 : 0;
            p[3] = 255;
        }
    }
    D3DRMIMAGE img{};
    img.width = 8; img.height = 8; img.aspectx = 1; img.aspecty = 1;
    img.depth = 32; img.rgb = TRUE; img.bytes_per_line = 32;
    img.buffer1 = texPixels;
    img.red_mask = 0x000000FFu; img.green_mask = 0x0000FF00u;
    img.blue_mask = 0x00FF0000u; img.alpha_mask = 0xFF000000u;
    LPDIRECT3DRMTEXTURE tex = nullptr;
    CHECK_HR(rm->CreateTexture(&img, &tex), "CreateTexture(8x8) for a decal");
    CHECK(tex->GetDecalScale() != 0, "Decals get smaller with the distance unless told otherwise");
    CHECK_HR(obj->AddVisual(tex), "A texture can be a visual");

    LPDIRECT3DRMVIEWPORT vp = nullptr;
    rm->CreateViewport(dev, cam, 0, 0, 160, 120, &vp);
    vp->SetFront(1.0f); vp->SetBack(50.0f); vp->SetField(0.5f); // at 4 units, 40 pixels are one unit

    const uint32_t* fb = nullptr; uint32_t w = 0, h = 0;
    uint8_t r = 0, g = 0, b = 0;
    auto at = [&](uint32_t x, uint32_t y) {
        d3drm::GetDeviceFramebufferForTest(dev, &fb, &w, &h);
        GetPixelRGB(fb, w, x, y, r, g, b);
        return (r > 180 ? 100 : 0) + (g > 180 ? 10 : 0) + (b > 180 ? 1 : 0);
    };
    enum { kRed = 100, kGreen = 10, kBlue = 1, kWhite = 111 };

    // 1) One unit wide and high, with the middle of its lower edge at the frame's place: 40x40 pixels above the center.
    tex->SetDecalSize(1.0f, 1.0f);
    tex->SetDecalOrigin(4, 8);
    vp->Clear();
    vp->Render(scene);
    CHECK(at(70, 25) == kRed && at(70, 55) == kRed, "The decal's left half is on the left");
    CHECK(at(90, 25) == kBlue, "Its upper right quarter is blue");
    CHECK(at(90, 55) == kWhite, "Its lower right quarter is white");
    CHECK(at(80, 65) == kGreen, "Nothing below the origin");
    CHECK(at(55, 40) == kGreen && at(105, 40) == kGreen && at(80, 15) == kGreen, "Nothing outside of its size");

    // 2) Twice as far away, it is half as big. Without scaling, it keeps its own 8x8 pixels.
    obj->SetPosition(scene, 0, 0, 4.0f);
    vp->Clear();
    vp->Render(scene);
    CHECK(at(75, 45) == kRed && at(85, 45) == kBlue && at(85, 57) == kWhite, "A decal further away is smaller");
    CHECK(at(65, 50) == kGreen && at(80, 35) == kGreen, "and covers less");
    tex->SetDecalScale(FALSE);
    vp->Clear();
    vp->Render(scene);
    CHECK(at(78, 54) == kRed && at(82, 54) == kBlue && at(82, 58) == kWhite, "An unscaled decal has its own size");
    CHECK(at(74, 56) == kGreen && at(86, 56) == kGreen && at(80, 50) == kGreen, "and not a pixel more");
    tex->SetDecalScale(TRUE);

    // 3) Behind the viewer there is nothing to see.
    obj->SetPosition(scene, 0, 0, -8.0f);
    vp->Clear();
    vp->Render(scene);
    CHECK(at(75, 45) == kGreen && at(85, 57) == kGreen && at(80, 65) == kGreen, "A decal behind the viewer isn't drawn");
    obj->SetPosition(scene, 0, 0, 0);

#if defined(_WIN32)
    // 4) A name as V-Worlds makes it: white letters on a surface whose background color is the transparent one.
    uint32_t name[8 * 8]{};
    for (int i = 0; i < 64; ++i) name[i] = (i % 8 < 4) ? 0x00FFFFFFu : 0x00808080u;
    auto* nameSurf = new MockColorKeySurface(8, 8, name, 0x00808080u, 0x00808080u);
    LPDIRECT3DRMTEXTURE nameTex = nullptr;
    CHECK_HR(rm->CreateTextureFromSurface(nameSurf, &nameTex), "CreateTextureFromSurface for a name");
    nameTex->SetDecalOrigin(4, 8);
    obj->DeleteVisual(tex);
    obj->AddVisual(nameTex);

    // The device draws into a surface, too, and V-Worlds never calls Update() on such a one.
    std::vector<uint32_t> empty(160 * 120);
    auto* backBuffer = new MockColorKeySurface(160, 120, empty.data(), 0, 0);
    LPDIRECT3DRMDEVICE surfDev = nullptr;
    LPDIRECT3DRMVIEWPORT surfVp = nullptr;
    CHECK_HR(rm->CreateDeviceFromSurface(nullptr, nullptr, backBuffer, &surfDev), "CreateDeviceFromSurface");
    rm->CreateViewport(surfDev, cam, 0, 0, 160, 120, &surfVp);
    surfVp->SetFront(1.0f); surfVp->SetBack(50.0f); surfVp->SetField(0.5f);
    surfVp->Clear();
    surfVp->Render(scene);
    const auto& shown = backBuffer->Pixels();
    CHECK((shown[40 * 160 + 70] & 0xFFFFFFu) == 0xFFFFFFu, "The letters reach the surface as soon as they are drawn");
    CHECK((shown[40 * 160 + 90] & 0xFFFFFFu) == 0x00FF00u, "and the scene shows between them");
    surfVp->Release();
    surfDev->Release();
    backBuffer->Release();
    nameTex->Release();
    nameSurf->Release();
#endif

    vp->Release();
    tex->Release();
    obj->Release();
    cam->Release();
    scene->Release();
    dev->Release();
    rm->Release();
}

// =============================================================================
// Test 6: Full real .x content corpus test (ALL files under content/)
// =============================================================================
void TestTwoThreads(const char* modeName) {
    std::printf("--- Test 5d (%s mode): One thread draws while another changes the scene ---\n", modeName);
#if defined(_WIN32)
    _putenv_s("VWORLDS_RENDER_MODE", modeName);
#else
    setenv("VWORLDS_RENDER_MODE", modeName, 1);
#endif
    // V-Worlds does this without any lock of its own: people come and go, and get new names, while they are drawn.
    // Without the library's lock, this test crashes.
    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate for two threads");
    LPDIRECT3DRMDEVICE dev = nullptr;
    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr;
    LPDIRECT3DRMVIEWPORT vp = nullptr;
    CHECK_HR(rm->CreateDevice(160, 120, &dev), "CreateDevice(160,120) for two threads");
    rm->CreateFrame(nullptr, &scene);
    rm->CreateFrame(scene, &cam);
    cam->SetPosition(scene, 0, 0, -6.0f);
    LPDIRECT3DRMLIGHT light = nullptr;
    rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 1.0f, 1.0f, 1.0f, &light);
    scene->AddLight(light);
    rm->CreateViewport(dev, cam, 0, 0, 160, 120, &vp);

    std::atomic<bool> stop{ false };
    std::atomic<int> pictures{ 0 }, wrong{ 0 };
    std::thread painter([&] {
        while (!stop) {
            if (FAILED(vp->Clear()) || FAILED(vp->Render(scene)) || FAILED(dev->Update())) ++wrong;
            LPDIRECT3DRMPICKEDARRAY picked = nullptr;
            if (SUCCEEDED(vp->Pick(80, 60, &picked)) && picked) {
                for (DWORD i = 0; i < picked->GetSize(); ++i) {
                    LPDIRECT3DRMVISUAL visual = nullptr;
                    LPDIRECT3DRMFRAMEARRAY frames = nullptr;
                    D3DRMPICKDESC desc{};
                    if (SUCCEEDED(picked->GetPick(i, &visual, &frames, &desc))) {
                        if (visual) visual->Release();
                        if (frames) frames->Release();
                    }
                }
                picked->Release();
            }
            ++pictures;
        }
    });

    auto name = [&](uint32_t color) {
        std::vector<uint32_t> pixels(64 * 16, color);
        D3DRMIMAGE img{};
        img.width = 64; img.height = 16; img.aspectx = 1; img.aspecty = 1;
        img.depth = 32; img.rgb = TRUE; img.bytes_per_line = 64 * 4;
        img.buffer1 = pixels.data();
        img.red_mask = 0x000000FFu; img.green_mask = 0x0000FF00u;
        img.blue_mask = 0x00FF0000u; img.alpha_mask = 0xFF000000u;
        LPDIRECT3DRMTEXTURE tex = nullptr;
        rm->CreateTexture(&img, &tex);
        tex->SetDecalSize(2.0f, 0.5f);
        tex->SetDecalOrigin(32, 16);
        return tex;
    };
    for (int visit = 0; visit < 400 || pictures < 20; ++visit) {
        LPDIRECT3DRMFRAME person = nullptr, label = nullptr;
        LPDIRECT3DRMMESHBUILDER body = nullptr;
        LPDIRECT3DRMMATERIAL skin = nullptr;
        rm->CreateFrame(scene, &person);
        rm->CreateFrame(person, &label);
        rm->CreateMeshBuilder(&body);
        D3DVECTOR corners[4] = { { -1, -1, 0 }, { -1, 1, 0 }, { 1, 1, 0 }, { 1, -1, 0 } };
        DWORD face[6] = { 4, 0, 1, 2, 3, 0 };
        body->AddFaces(4, corners, 0, nullptr, face, nullptr);
        rm->CreateMaterial(5.0f, &skin);
        LPDIRECT3DRMTEXTURE first = name(0xFF0000FFu), second = name(0xFF00FF00u);
        person->AddVisual(body);
        label->AddVisual(first);
        for (int step = 0; step < 4; ++step) {
            person->SetPosition(scene, static_cast<float>(step - 2), 0, static_cast<float>(visit % 5));
            person->SetOrientation(scene, 0, 0, 1, 0, 1, 0);
            body->SetColorRGB(0.25f * static_cast<float>(step), 1.0f, 0.5f);
            body->Scale(0.9f, 1.1f, 1.0f);
        }
        body->SetTexture(first);
        body->SetMaterial(skin);
        label->DeleteVisual(first); // a new name
        label->AddVisual(second);
        first->Release();
        body->SetTexture(second);
        if (visit % 2) person->DeleteVisual(body);
        scene->DeleteChild(person);
        skin->Release();
        second->Release();
        body->Release();
        label->Release();
        person->Release();
    }
    stop = true;
    painter.join();
    CHECK(pictures >= 20 && wrong == 0, "Every picture was drawn while people came and went");
    LPDIRECT3DRMFRAMEARRAY left = nullptr;
    scene->GetChildren(&left);
    CHECK(left && left->GetSize() == 1, "Nobody is left behind but the camera");
    if (left) left->Release();
    vp->Release();
    light->Release();
    cam->Release();
    scene->Release();
    dev->Release();
    rm->Release();
}

void TestRealXCorpus(const fs::path& contentDir, bool exportedMesh = false) {
    std::printf("--- Test 6: %s (%s) ---\n", exportedMesh ? "Desktop mesh export" : "Real V-Worlds .x corpus", contentDir.string().c_str());
    if (exportedMesh && !fs::is_regular_file(contentDir)) {
        CHECK(false, "Expected a desktop .x export");
        return;
    }
    if (!fs::exists(contentDir)) {
        std::printf("  [SKIP] content directory not found at %s\n", contentDir.string().c_str());
        return;
    }

    std::vector<fs::path> xFiles;
    if (exportedMesh) {
        xFiles.push_back(contentDir);
    } else for (const auto& entry : fs::recursive_directory_iterator(contentDir)) {
        if (!entry.is_regular_file()) continue;
        std::string ext = entry.path().extension().string();
        if (ext == ".x" || ext == ".X") {
            xFiles.push_back(entry.path());
        }
    }
    std::sort(xFiles.begin(), xFiles.end());
    std::printf("  Discovered %zu .x files\n", xFiles.size());
    CHECK(!xFiles.empty(), "Found .x files in content/");

    LPDIRECT3DRM rm = nullptr;
    CHECK_HR(Direct3DRMCreate(&rm), "Direct3DRMCreate for corpus");

    size_t textCount = 0, binCount = 0;
    size_t loadOk = 0, loadFail = 0;
    size_t totalFrames = 0, totalMeshes = 0, totalVerts = 0, totalFaces = 0;
    size_t totalAnimSets = 0, totalAnims = 0;
    size_t renderedSampleNonBg = 0;

    std::vector<std::string> failedFiles;

    struct LoadStats {
        size_t frames = 0;
        size_t meshes = 0;
        size_t animSets = 0;
        size_t anims = 0;
        LPDIRECT3DRMANIMATIONSET2 lastAnimSet = nullptr;
    };

    auto loadCb = [](LPDIRECT3DRMOBJECT obj, REFIID iid, LPVOID arg) {
        auto* st = static_cast<LoadStats*>(arg);
        if (iid == D3DRM_IID_IDirect3DRMFrame) {
            ++st->frames;
        } else if (iid == D3DRM_IID_IDirect3DRMMeshBuilder) {
            ++st->meshes;
        } else if (iid == D3DRM_IID_IDirect3DRMAnimationSet2) {
            ++st->animSets;
            auto* aset = static_cast<LPDIRECT3DRMANIMATIONSET2>(obj);
            LPDIRECT3DRMANIMATIONARRAY arr = nullptr;
            if (SUCCEEDED(aset->GetAnimations(&arr)) && arr) {
                st->anims += arr->GetSize();
                arr->Release();
            }
            if (st->lastAnimSet) st->lastAnimSet->Release();
            st->lastAnimSet = aset;
            st->lastAnimSet->AddRef();
        }
        if (obj) obj->Release();
    };

    LPIID wantedIids[3] = {
        const_cast<LPIID>(&D3DRM_IID_IDirect3DRMFrame),
        const_cast<LPIID>(&D3DRM_IID_IDirect3DRMMeshBuilder),
        const_cast<LPIID>(&D3DRM_IID_IDirect3DRMAnimationSet2)
    };

    for (const auto& p : xFiles) {
        std::string pathStr = p.string();
        // Peek header
        {
            std::ifstream f(p, std::ios::binary);
            char hdr[16]{};
            f.read(hdr, 16);
            if (std::memcmp(hdr + 8, "bin", 3) == 0) ++binCount;
            else if (std::memcmp(hdr + 8, "txt", 3) == 0) ++textCount;
        }

        // 1) Test IDirect3DRM::Load (how vwgcache loads files!)
        LPDIRECT3DRMFRAME holder = nullptr;
        rm->CreateFrame(nullptr, &holder);
        LoadStats st{};
        HRESULT hr1 = rm->Load(
            const_cast<char*>(pathStr.c_str()), nullptr,
            wantedIids, 3,
            D3DRMLOAD_FROMFILE,
            +loadCb, &st,
            nullptr, nullptr,
            holder);

        // 2) Test IDirect3DRMMeshBuilder::Load to count total vertices & faces
        LPDIRECT3DRMMESHBUILDER mb = nullptr;
        rm->CreateMeshBuilder(&mb);
        HRESULT hr2 = mb->Load(const_cast<char*>(pathStr.c_str()), nullptr, D3DRMLOAD_FROMFILE, nullptr, nullptr);

        if (SUCCEEDED(hr1) && SUCCEEDED(hr2)) {
            ++loadOk;
            totalFrames += st.frames;
            totalMeshes += st.meshes;
            totalAnimSets += st.animSets;
            totalAnims += st.anims;
            totalVerts += static_cast<size_t>(mb->GetVertexCount());
            totalFaces += static_cast<size_t>(mb->GetFaceCount());

            // Exercise AnimationSet::SetTime on animated .x files!
            if (st.lastAnimSet) {
                st.lastAnimSet->SetTime(0.0f);
                st.lastAnimSet->SetTime(2.5f);
                st.lastAnimSet->SetTime(10.0f);
            }

            if ((exportedMesh || p.filename().string() == "ball.X") && mb->GetVertexCount() > 0) {
                D3DRMBOX box{};
                mb->GetBox(&box);
                float cx = 0.5f * (box.min.x + box.max.x);
                float cy = 0.5f * (box.min.y + box.max.y);
                float cz = 0.5f * (box.min.z + box.max.z);
                float span = std::max({ box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z, 1e-3f });

                LPDIRECT3DRMDEVICE dev = nullptr;
                rm->CreateDevice(160, 120, &dev);
                LPDIRECT3DRMFRAME sc = nullptr, cm = nullptr, mf = nullptr;
                rm->CreateFrame(nullptr, &sc);
                rm->CreateFrame(sc, &cm);
                rm->CreateFrame(sc, &mf);
                mf->AddVisual(mb);
                mf->SetPosition(sc, -cx, -cy, -cz);
                // Somewhat from above, because the desktop tools make a floor, too.
                cm->SetPosition(sc, 0, exportedMesh ? span : 0, -span * 2.0f);
                cm->LookAt(sc, sc, D3DRMCONSTRAIN_Z);
                sc->SetSceneBackgroundRGB(0.0f, 0.0f, 0.0f);
                LPDIRECT3DRMLIGHT amb = nullptr;
                rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 0.9f, 0.9f, 0.9f, &amb);
                sc->AddLight(amb);

                LPDIRECT3DRMVIEWPORT vp = nullptr;
                rm->CreateViewport(dev, cm, 0, 0, 160, 120, &vp);
                float nearP = span * 0.05f;
                vp->SetFront(nearP); vp->SetBack(span * 20.0f); vp->SetField(nearP * 0.5f);
                vp->Clear();
                vp->Render(sc);
                const uint32_t* fb = nullptr; uint32_t w = 0, h = 0;
                d3drm::GetDeviceFramebufferForTest(dev, &fb, &w, &h);
                for (size_t i = 0; i < size_t(w) * h; ++i) {
                    if (fb[i] != 0xFF000000u) ++renderedSampleNonBg;
                }
                vp->Release(); amb->Release(); mf->Release(); cm->Release(); sc->Release(); dev->Release();
            }
        } else {
            ++loadFail;
            failedFiles.push_back(pathStr);
        }

        if (st.lastAnimSet) st.lastAnimSet->Release();
        mb->Release();
        holder->Release();
    }

    std::printf("  Corpus summary: total=%zu (text=%zu, bin=%zu) ok=%zu fail=%zu\n",
                xFiles.size(), textCount, binCount, loadOk, loadFail);
    std::printf("  Totals: topFrames=%zu topMeshes=%zu verts=%zu faces=%zu animSets=%zu anims=%zu\n",
                totalFrames, totalMeshes, totalVerts, totalFaces, totalAnimSets, totalAnims);
    std::printf("  Real .x sample render (%s): nonBgPixels=%zu\n",
                exportedMesh ? contentDir.filename().string().c_str() : "ball.X", renderedSampleNonBg);
    for (const auto& ff : failedFiles) {
        std::fprintf(stderr, "  [CORPUS FAIL] %s\n", ff.c_str());
    }

    CHECK(loadFail == 0, "100% of real content/*.x files loaded without error");
    if (exportedMesh) {
        CHECK(loadOk == 1 && totalVerts && totalFaces, "Loaded desktop mesh geometry");
        CHECK(renderedSampleNonBg > 0, "Desktop mesh rendered visible pixels");
        rm->Release();
        return;
    }
    CHECK(totalVerts == 65029, "Loaded all 65,029 vertices across 688 .x files");
    CHECK(totalFaces == 51299, "Loaded all 51,299 faces across 688 .x files");
    CHECK(totalAnimSets >= 3, "Loaded >= 3 AnimationSets (logogl.x, ball.X, treeanim04.x)");
    CHECK(renderedSampleNonBg > 200, "Real .x model (ball.X) rendered visible pixels");

    rm->Release();
}

fs::path FindContentDir(int argc, char** argv) {
    if (argc > 1 && argv[1] && argv[1][0]) {
        return fs::path(argv[1]);
    }
    const char* candidates[] = {
        "content",
        "../content",
        "../../content",
        "../../../content"
    };
    for (const char* c : candidates) {
        if (fs::exists(c)) return fs::path(c);
    }
    return fs::path("content");
}

} // namespace

int main(int argc, char** argv) {
    // Only some files, such as those that the desktop tools export: --mesh a.x b.x ...
    if (argc > 2 && std::string(argv[1]) == "--mesh") {
        for (int i = 2; i < argc; ++i) TestRealXCorpus(argv[i], true);
        std::printf("\n=== d3drm_sdl3_tests: %d passed, %d failed ===\n", g_passed, g_failed);
        return (g_failed == 0) ? 0 : 1;
    }
    TestComAndVtableSlots();
    TestMathAndColor();
    TestNoDirection();
    TestCubeRenderAndPick("classic");
    TestCubeRenderAndPick("modern");
    TestInsideOfThings("classic");
    TestInsideOfThings("modern");
    TestAnimationSetAndInterpolators();
    TestProgressiveMeshTextureAndUserVisual();
    TestColorKeyTransparency("classic");
    TestColorKeyTransparency("modern");
    TestDecals("classic");
    TestDecals("modern");
    TestTwoThreads("classic");
    TestTwoThreads("modern");
    TestRealXCorpus(FindContentDir(argc, argv));

    std::printf("\n=== d3drm_sdl3_tests: %d passed, %d failed ===\n", g_passed, g_failed);
    return (g_failed == 0) ? 0 : 1;
}
