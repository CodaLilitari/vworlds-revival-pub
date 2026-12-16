// Windows binary-ABI verification test: compiles against Microsoft's official
// DirectX 6 <d3drmwin.h> / <d3drm.h> / <d3drmobj.h> / <d3drmdef.h> headers
// and links directly against our clean-room SDL3-backed d3drm.dll!

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define DIRECT3D_VERSION 0x0700
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <d3drmwin.h>

#include <cmath>
#include <cstdio>

namespace {

int g_pass = 0;
int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { ++g_pass; } \
    else { ++g_fail; std::fprintf(stderr, "[ABI FAIL] %s\n", (msg)); } \
} while (0)

} // namespace

int main() {
    std::printf("=== d3drm_ms_header_abi_test (Microsoft d3drmwin.h -> d3drm_sdl3 d3drm.dll) ===\n");

    // 1. Exported C math/color functions via Microsoft <d3drmdef.h> prototypes
    D3DCOLOR col = D3DRMCreateColorRGBA(1.0f, 0.5f, 0.25f, 1.0f);
    CHECK(std::fabs(D3DRMColorGetRed(col) - 1.0f) < 0.01f, "D3DRMColorGetRed");
    CHECK(std::fabs(D3DRMColorGetGreen(col) - 0.5f) < 0.01f, "D3DRMColorGetGreen");
    CHECK(std::fabs(D3DRMColorGetBlue(col) - 0.25f) < 0.01f, "D3DRMColorGetBlue");

    D3DVECTOR vx{ 1, 0, 0 }, vy{ 0, 1, 0 }, vz{};
    D3DRMVectorCrossProduct(&vz, &vx, &vy);
    CHECK(std::fabs(vz.z - 1.0f) < 1e-4f, "D3DRMVectorCrossProduct");

    D3DRMQUATERNION qa, qb, qm;
    D3DRMQuaternionFromRotation(&qa, &vy, 0.0f);
    D3DRMQuaternionFromRotation(&qb, &vy, 1.5707963f);
    D3DRMQuaternionSlerp(&qm, &qa, &qb, 0.5f);
    D3DRMMATRIX4D mat;
    D3DRMMatrixFromQuaternion(mat, &qm);
    CHECK(std::fabs(mat[1][1] - 1.0f) < 1e-4f, "D3DRMMatrixFromQuaternion");

    // 2. COM factory + QI across IDirect3DRM / IDirect3DRM2 / IDirect3DRM3
    LPDIRECT3DRM rm = nullptr;
    CHECK(SUCCEEDED(Direct3DRMCreate(&rm)) && rm != nullptr, "Direct3DRMCreate");

    LPDIRECT3DRM2 rm2 = nullptr;
    LPDIRECT3DRM3 rm3 = nullptr;
    CHECK(SUCCEEDED(rm->QueryInterface(IID_IDirect3DRM2, reinterpret_cast<void**>(&rm2))) && rm2, "QI IDirect3DRM2");
    CHECK(SUCCEEDED(rm->QueryInterface(IID_IDirect3DRM3, reinterpret_cast<void**>(&rm3))) && rm3, "QI IDirect3DRM3");

    // 3. Full scene graph + Device + WinDevice + Viewport + Render + Pick via MS headers!
    LPDIRECT3DRMDEVICE dev = nullptr;
    CHECK(SUCCEEDED(rm->CreateDevice(320, 240, &dev)) && dev, "CreateDevice(320,240)");
    LPDIRECT3DRMWINDEVICE winDev = nullptr;
    CHECK(SUCCEEDED(dev->QueryInterface(IID_IDirect3DRMWinDevice, reinterpret_cast<void**>(&winDev))) && winDev, "QI IDirect3DRMWinDevice");

    LPDIRECT3DRMFRAME scene = nullptr, cam = nullptr, obj = nullptr;
    CHECK(SUCCEEDED(rm->CreateFrame(nullptr, &scene)) && scene, "CreateFrame scene");
    CHECK(SUCCEEDED(rm->CreateFrame(scene, &cam)) && cam, "CreateFrame cam");
    CHECK(SUCCEEDED(rm->CreateFrame(scene, &obj)) && obj, "CreateFrame obj");

    LPDIRECT3DRMFRAME3 obj3a = nullptr, obj3b = nullptr;
    CHECK(SUCCEEDED(obj->QueryInterface(IID_IDirect3DRMFrame3, reinterpret_cast<void**>(&obj3a))), "QI Frame3 #1");
    CHECK(SUCCEEDED(obj->QueryInterface(IID_IDirect3DRMFrame3, reinterpret_cast<void**>(&obj3b))), "QI Frame3 #2");
    CHECK(obj3a == obj3b, "Frame3 COM identity via MS headers");
    obj3a->Release();
    obj3b->Release();

    LPDIRECT3DRMLIGHT amb = nullptr;
    CHECK(SUCCEEDED(rm->CreateLightRGB(D3DRMLIGHT_AMBIENT, 0.8f, 0.8f, 0.8f, &amb)) && amb, "CreateLightRGB");
    CHECK(SUCCEEDED(scene->AddLight(amb)), "Frame::AddLight");

    LPDIRECT3DRMMESHBUILDER mb = nullptr;
    CHECK(SUCCEEDED(rm->CreateMeshBuilder(&mb)) && mb, "CreateMeshBuilder");
    LPDIRECT3DRMFACE face = nullptr;
    CHECK(SUCCEEDED(rm->CreateFace(&face)) && face, "CreateFace");
    face->AddVertex(-1.0f, -1.0f, 0.0f);
    face->AddVertex(-1.0f,  1.0f, 0.0f);
    face->AddVertex( 1.0f,  1.0f, 0.0f);
    face->AddVertex( 1.0f, -1.0f, 0.0f);
    face->SetColorRGB(0.2f, 0.9f, 0.3f);
    CHECK(SUCCEEDED(mb->AddFace(face)), "MeshBuilder::AddFace");
    face->Release();
    CHECK(SUCCEEDED(obj->AddVisual(mb)), "Frame::AddVisual");

    cam->SetPosition(scene, 0.0f, 0.0f, -5.0f);
    cam->LookAt(obj, scene, D3DRMCONSTRAIN_Z);
    scene->SetSceneBackgroundRGB(0.1f, 0.1f, 0.2f);

    LPDIRECT3DRMVIEWPORT vp = nullptr;
    CHECK(SUCCEEDED(rm->CreateViewport(dev, cam, 0, 0, 320, 240, &vp)) && vp, "CreateViewport");
    vp->SetFront(0.5f);
    vp->SetBack(100.0f);
    vp->SetField(0.5f);
    CHECK(SUCCEEDED(vp->Clear()), "Viewport::Clear");
    CHECK(SUCCEEDED(vp->Render(scene)), "Viewport::Render");
    CHECK(SUCCEEDED(dev->Update()), "Device::Update");
    CHECK(dev->GetTrianglesDrawn() >= 2, "TrianglesDrawn >= 2");

    LPDIRECT3DRMPICKEDARRAY picked = nullptr;
    CHECK(SUCCEEDED(vp->Pick(160, 120, &picked)) && picked && picked->GetSize() >= 1, "Viewport::Pick center hit");
    if (picked) picked->Release();

    // 4. ProgressiveMesh & AnimationSet2 via RM2 / RM3 MS headers
    LPDIRECT3DRMPROGRESSIVEMESH pm = nullptr;
    CHECK(SUCCEEDED(rm2->CreateProgressiveMesh(&pm)) && pm, "RM2::CreateProgressiveMesh");
    pm->Release();

    LPDIRECT3DRMANIMATIONSET2 aset2 = nullptr;
    LPDIRECT3DRMANIMATION2 anim2 = nullptr;
    CHECK(SUCCEEDED(rm3->CreateAnimationSet(&aset2)) && aset2, "RM3::CreateAnimationSet");
    CHECK(SUCCEEDED(rm3->CreateAnimation(&anim2)) && anim2, "RM3::CreateAnimation");
    CHECK(SUCCEEDED(aset2->AddAnimation(anim2)), "AnimationSet2::AddAnimation");
    CHECK(SUCCEEDED(aset2->SetTime(1.0f)), "AnimationSet2::SetTime");
    anim2->Release();
    aset2->Release();

    vp->Release();
    mb->Release();
    amb->Release();
    obj->Release();
    cam->Release();
    scene->Release();
    winDev->Release();
    dev->Release();
    rm3->Release();
    rm2->Release();
    rm->Release();

    std::printf("=== d3drm_ms_header_abi_test: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
