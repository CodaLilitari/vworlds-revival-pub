// Copyright © 2000 Microsoft Corporation.  All rights reserved.
// In installing/viewing this source code, you agree to the terms of the
// Microsoft Research Source License (MSRSL) included in the root of this source tree
// and available from http://www.vworlds.org/license.asp.

#include <d3drmwin.h>
#include <inetfile.h>
// #include <d2d.h>

// Texture callback used by the headless ReadWDB overload below. It has
// the same shape as LoadTextureCB; returning S_OK with a NULL texture
// is accepted (the mesh then loads without that texture).
typedef HRESULT (*WDBLoadTextureFn)(char *szName, void *pvArg, LPDIRECT3DRMTEXTURE *ppTexture);

class CWDBReader
{
public:
	static BOOL ReadWDB(const char* psz,
						const char* szPath,
						IDirect3DRMFrame* prlfGeometry,
						CVWGeometryCacheObject *pGeometryCacheObject);

	// Headless overload for tools/wdbtest: reads with a caller-supplied
	// D3DRM instance and texture callback instead of a geometry cache.
	// pInternetFileManager and pD2DRM may be NULL.
	static BOOL ReadWDB(const char* psz,
						const char* szPath,
						IDirect3DRMFrame* prlfGeometry,
						IDirect3DRM *pD3DRM,
						IInternetFileManager *pInternetFileManager,
						LPDIRECT2DRM pD2DRM,
						WDBLoadTextureFn pfnLoadTexture,
						void *pvLoadTextureArg);

private:
	struct WDBReadLimits
	{
		int cTotalFrames;
		int cTotalVisuals;
		int cTotalLights;
	};
	static BOOL ReadWDBFile(const char* psz,
						const char* szPath,
						IDirect3DRMFrame* prlfGeometry);
	static BOOL ReadFrame( CArchive& ar, IDirect3DRMFrame *prlFrame, int iDepth, WDBReadLimits& limits );
	static BOOL ReadMesh( CArchive& ar, IDirect3DRMFrame *prlfParent, int cFrames, int nPeriod, WDBReadLimits& limits );
};

HRESULT LoadTextureCB(char *szName, void *pvArg, LPDIRECT3DRMTEXTURE *ppTexture);
