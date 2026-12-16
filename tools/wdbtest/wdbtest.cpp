// wdbtest.cpp : headless .wdb load check for vwgcache/readwdb.cpp.
//
// Loads one V-Chat .wdb file through CWDBReader with a stub texture
// callback (records names, returns no texture), then prints one JSON
// object with the D3DRM tree counts. tools/wdb_harness.py compares
// those counts against OpenVChat's wdb.py parser.
//
// Usage: wdbtest <file.wdb>
// Exit codes: 0 = ReadWDB returned TRUE, 2 = ReadWDB FALSE,
//             3 = D3DRM setup failed, 4 = usage.
// Run one process per file: readwdb.cpp keeps its state in statics.

#include "stdafx.h"
#include <d3drmwin.h>
// readwdb.h names CVWGeometryCacheObject and LPDIRECT2DRM without
// declaring them; pull their headers first, as readwdb.cpp does.
#include <d2d.h>
#include <VWGCache.h>
#include "vwgcacho.h"
#include "readwdb.h"
#include <stdio.h>
#include <string.h>

// vwmm/stdafx.h declares this for every consumer; provide the instance.
CComModule _Module;

static char g_textures[512][256];
static int g_textureCount = 0;

static HRESULT RecordingTextureCB(char *szName, void *pvArg, LPDIRECT3DRMTEXTURE *ppTexture)
{
    (void)pvArg;
    if (ppTexture)
        *ppTexture = NULL;
    if (szName && g_textureCount < 512)
    {
        strncpy_s(g_textures[g_textureCount], szName, 255);
        g_textureCount++;
    }
    return S_OK;
}

// readwdb.cpp references LoadTextureCB (normally in vwgcacho.cpp).
// The headless overload never calls it; satisfy the linker here.
HRESULT LoadTextureCB(char *szName, void *pvArg, LPDIRECT3DRMTEXTURE *ppTexture)
{
    return RecordingTextureCB(szName, pvArg, ppTexture);
}

struct Counts
{
    long frames, meshes, faces, vertices, lights;
    Counts() : frames(0), meshes(0), faces(0), vertices(0), lights(0) {}
};

static void CountFrame(IDirect3DRMFrame *pFrame, Counts &counts)
{
    counts.frames++;

    LPDIRECT3DRMVISUALARRAY pVisuals = NULL;
    if (SUCCEEDED(pFrame->GetVisuals(&pVisuals)) && pVisuals)
    {
        DWORD n = pVisuals->GetSize();
        for (DWORD i = 0; i < n; i++)
        {
            LPDIRECT3DRMVISUAL pVisual = NULL;
            if (FAILED(pVisuals->GetElement(i, &pVisual)) || !pVisual)
                continue;
            LPDIRECT3DRMMESHBUILDER pMesh = NULL;
            if (SUCCEEDED(pVisual->QueryInterface(IID_IDirect3DRMMeshBuilder, (void **)&pMesh)) && pMesh)
            {
                counts.meshes++;
                counts.vertices += pMesh->GetVertexCount();
                counts.faces += pMesh->GetFaceCount();
                pMesh->Release();
            }
            pVisual->Release();
        }
        pVisuals->Release();
    }

    LPDIRECT3DRMLIGHTARRAY pLights = NULL;
    if (SUCCEEDED(pFrame->GetLights(&pLights)) && pLights)
    {
        counts.lights += pLights->GetSize();
        pLights->Release();
    }

    LPDIRECT3DRMFRAMEARRAY pChildren = NULL;
    if (SUCCEEDED(pFrame->GetChildren(&pChildren)) && pChildren)
    {
        DWORD n = pChildren->GetSize();
        for (DWORD i = 0; i < n; i++)
        {
            LPDIRECT3DRMFRAME pChild = NULL;
            if (SUCCEEDED(pChildren->GetElement(i, &pChild)) && pChild)
            {
                CountFrame(pChild, counts);
                pChild->Release();
            }
        }
        pChildren->Release();
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf(stderr, "usage: wdbtest <file.wdb>\n");
        return 4;
    }

    if (!AfxWinInit(GetModuleHandle(NULL), NULL, GetCommandLineA(), SW_HIDE))
    {
        fprintf(stderr, "AfxWinInit failed\n");
        return 3;
    }

    // No assert/abort dialogs in Debug builds.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#ifdef _DEBUG
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
#endif

    LPDIRECT3DRM pD3DRM = NULL;
    HRESULT hr = Direct3DRMCreate(&pD3DRM);
    if (FAILED(hr) || !pD3DRM)
    {
        printf("{\"ok\":false,\"error\":\"Direct3DRMCreate hr=0x%08lx\"}\n", (unsigned long)hr);
        return 3;
    }

    LPDIRECT3DRMFRAME pRoot = NULL;
    hr = pD3DRM->CreateFrame(NULL, &pRoot);
    if (FAILED(hr) || !pRoot)
    {
        printf("{\"ok\":false,\"error\":\"CreateFrame hr=0x%08lx\"}\n", (unsigned long)hr);
        pD3DRM->Release();
        return 3;
    }

    BOOL ok = CWDBReader::ReadWDB(argv[1], "", pRoot, pD3DRM, NULL, NULL,
                                  RecordingTextureCB, NULL);

    Counts counts;
    if (ok)
        CountFrame(pRoot, counts);

    printf("{\"ok\":%s,\"frames\":%ld,\"meshes\":%ld,\"faces\":%ld,\"vertices\":%ld,\"lights\":%ld,\"textures\":[",
           ok ? "true" : "false", counts.frames, counts.meshes, counts.faces,
           counts.vertices, counts.lights);
    for (int i = 0; i < g_textureCount; i++)
        printf("%s\"%s\"", i ? "," : "", g_textures[i]);
    printf("]}\n");

    pRoot->Release();
    pD3DRM->Release();
    return ok ? 0 : 2;
}
