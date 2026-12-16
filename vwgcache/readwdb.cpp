// Copyright © 2000 Microsoft Corporation.  All rights reserved.
// In installing/viewing this source code, you agree to the terms of the
// Microsoft Research Source License (MSRSL) included in the root of this source tree
// and available from http://www.vworlds.org/license.asp.

// readwdb.cpp : Read 3D studio .3ds files into scene
//
#include "stdafx.h"
#include <string.h>
#include <math.h>
#include <d2d.h>
#include <VWGCache.h>
#include "vwgcacho.h"
#include "readwdb.h"
#include <new>
#include <vw_wire_guard.h>

static BOOL ReadExact(CArchive& ar, void* pBuf, UINT cb)
{
	if (cb == 0)
		return TRUE;
	if (pBuf == NULL)
		return FALSE;
	return ar.Read(pBuf, cb) == cb;
}

//---------------------------------------------------------------
// Parameters
//---------------------------------------------------------------

#define cchNameMax			255

#define dwArchiveStamp		('W' + ('D'<<8) + ('B'<<16) + ('V'<<24) )
#define dwArchiveVersion	0x00000004

//---------------------------------------------------------------
// Types
//---------------------------------------------------------------

enum
{
	ePropWrapU=1,
	ePropWrapV=2
};

struct FaceInfo
{
	BYTE		m_iMaterial;
	BYTE		m_chProperties;
};

struct MatEntry
{
	D3DCOLOR 			m_rlc;
	IDirect3DRMTexture	*m_prlt;
	IDirect3DRMMaterial	*m_prlm;
};

class CMatList
{
protected:
	CPtrList	m_listMat;
public:
	CMatList();
	~CMatList();
	BOOL GetMaterial( int iMaterial, MatEntry *pmat );
	BOOL Read(CArchive& ar,
			  int cFrames,
			  int nPeriod,
			  IInternetFileManager *pInternetFileManager,
			  LPDIRECT2DRM pD2DRM);
};

struct LightInfo
{
	WORD	wLightType;
	DWORD	dwColour;
	float	fConstantAttenuation;
	float	fLinearAttenuation;
	float	fQuadraticAttenuation;
	float	fPenumbra;
	float	fUmbra;
}; 

//---------------------------------------------------------------
// Static data.
//---------------------------------------------------------------

IDirect3DRM		*pd3drm = NULL;
IInternetFileManager	*pInternetFileManager;
LPDIRECT2DRM	pD2DRM;
CVWGeometryCacheObject *pGeometryCacheObject;
// Set only by the headless ReadWDB overload; NULL means "use
// LoadTextureCB with the geometry cache" (the original path).
WDBLoadTextureFn	pfnWDBLoadTexture = NULL;
void	*pvWDBLoadTextureArg = NULL;

/////////////////////////////////////////////////////////////////////////////
// CMatList support class

CMatList::CMatList()
{
}

CMatList::~CMatList()
{
	POSITION pos;

	// iterate through material list, freeing up contents
	for( pos=m_listMat.GetHeadPosition(); pos!=0; )
	{
		MatEntry *pmat;
		int iRet;
		
		pmat = (MatEntry *) m_listMat.GetNext(pos);
		ASSERT( pmat != NULL );

		// Release interfaces.
		if (pmat->m_prlt != NULL)
		{
			iRet = pmat->m_prlt->Release();
		}
		if (pmat->m_prlm != NULL)
		{
			iRet = pmat->m_prlm->Release();
		}

		delete pmat;
	}
}

BOOL CMatList::GetMaterial( int iMaterial, MatEntry *pmat )
{
	POSITION pos;

	pos = m_listMat.FindIndex( iMaterial );
	if( pos == NULL )
		return FALSE;

	// copy
	*pmat = *((MatEntry *) m_listMat.GetAt( pos ) );

	return TRUE;
}

BOOL CMatList::Read(CArchive& ar,
					int cFrames,
					int nPeriod,
					IInternetFileManager* pInternetFileManager,
					LPDIRECT2DRM pD2DRM)
{
	HRESULT hr;
	BYTE cMat;
	int iMat;

	// get count
	ar >> (BYTE) cMat;

	for( iMat=0; iMat < cMat; iMat++ )
	{
		D3DCOLOR	rlc;
		IDirect3DRMTexture	*prlt;
		IDirect3DRMMaterial *prlm;
		float		fKs, fPower;
		BYTE		cch;
		MatEntry	*pmat;
		BYTE		bMatFlag;

		// read color
		ar >> (DWORD) rlc;

		// read texture filename size
		ar >> (BYTE) cch;
		prlt = NULL;

		// if have filename, read it and reconstruct it
		if( cch > 0 )
		{
			char sz[256];
			if (!ReadExact(ar, sz, cch))
				return FALSE;
			sz[cch] = '\0';

			hr = pfnWDBLoadTexture
				? pfnWDBLoadTexture(sz, pvWDBLoadTextureArg, &prlt)
				: LoadTextureCB(sz, (void *)pGeometryCacheObject, &prlt);
			if (FAILED(hr)) {
				return FALSE;
			}
		}

		// read material flag
		ar >> (BYTE) bMatFlag;

		prlm = NULL;
		if( bMatFlag )
		{
			// read material info
			ar >> (float) fKs;
			ar >> (float) fPower;
			fKs = vwguard::SanitizeFloat(fKs, 0.0f);
			fPower = vwguard::SanitizeFloat(fPower, 0.0f);

			// create material
			if (pd3drm == NULL || FAILED(pd3drm->CreateMaterial(fPower, &prlm)) || prlm == NULL)
			{
				if (prlt != NULL) prlt->Release();
				return FALSE;
			}
			prlm->SetEmissive(fKs, fKs, fKs);
		}

		// add material to list
		pmat = new (std::nothrow) MatEntry;
		if( pmat==NULL )
		{
			if (prlt != NULL) prlt->Release();
			if (prlm != NULL) prlm->Release();
			return FALSE;
		}

		pmat->m_rlc = rlc;
		pmat->m_prlt = prlt;
		pmat->m_prlm = prlm;

		m_listMat.AddTail( pmat );
	}

 	return TRUE;
}
 
/////////////////////////////////////////////////////////////////
// CWDBReader

BOOL CWDBReader::ReadWDB(const char* psz, 
						 const char* szPath,
						 IDirect3DRMFrame* prlfGeometry,
						 CVWGeometryCacheObject *pGeometryCacheObject)
{
	if (psz == NULL || prlfGeometry == NULL || pGeometryCacheObject == NULL || pGeometryCacheObject->m_pD3DRM == NULL)
		return FALSE;

	// Store the locally required stuff in static data.
	::pd3drm = pGeometryCacheObject->m_pD3DRM;
	::pInternetFileManager = pGeometryCacheObject->m_pInternetFileManager;
	::pD2DRM = pGeometryCacheObject->m_pD2DRM;
	::pGeometryCacheObject = pGeometryCacheObject;
	::pfnWDBLoadTexture = NULL;
	::pvWDBLoadTextureArg = NULL;

	return ReadWDBFile(psz, szPath, prlfGeometry);
}

BOOL CWDBReader::ReadWDB(const char* psz,
					 const char* szPath,
					 IDirect3DRMFrame* prlfGeometry,
					 IDirect3DRM *pD3DRM,
					 IInternetFileManager *pIFM,
					 LPDIRECT2DRM pD2,
					 WDBLoadTextureFn pfnLoadTexture,
					 void *pvLoadTextureArg)
{
	if (psz == NULL || prlfGeometry == NULL || pD3DRM == NULL)
		return FALSE;

	::pd3drm = pD3DRM;
	::pInternetFileManager = pIFM;
	::pD2DRM = pD2;
	::pGeometryCacheObject = NULL;
	::pfnWDBLoadTexture = pfnLoadTexture;
	::pvWDBLoadTextureArg = pvLoadTextureArg;

	return ReadWDBFile(psz, szPath, prlfGeometry);
}

BOOL CWDBReader::ReadWDBFile(const char* psz,
					 const char* szPath,
					 IDirect3DRMFrame* prlfGeometry)
{
	CString 	strFile, strPath;
	CFile		fileIn;
	DWORD		dw;

	strPath = CString(szPath);
	if (strPath.GetLength() > 0)
	{
		// make the full path filename from the fullname and path.
		strFile = (CString)szPath + "\\" + (CString)psz;
	}
	else
	{
		strFile = (CString)psz;
	}

	// open it
	if( !fileIn.Open( strFile, CFile::modeRead | CFile::shareDenyWrite | CFile::typeBinary ) )
	{
		return FALSE;
	}

	// create an archive with the file
	CArchive ar( &fileIn, CArchive::load, 16*1024 );

	TRY
	{

	// get and check the stamp
	ar >> (DWORD) dw;
	if (dw != dwArchiveStamp)
	{
		return FALSE;
	}

	// read version # and check
	ar >> (DWORD) dw;
	if (dw != dwArchiveVersion )
	{
		return FALSE;
	}

	// read background color
	D3DCOLOR rlc;
	ar >> (DWORD) rlc;
	// REVIEW: Don't use scene background color.

	// REVIEW: read past collision detection stuff
	WORD w;
	int iccd, ccd;
	double d;
	ar >> (WORD) w;
	ccd = w;
	for( iccd=0; iccd<ccd; iccd++ )
	{
		double x1, y1, x2, y2;

		ar >> (double) x1;
		ar >> (double) y1;
		ar >> (double) x2;
		ar >> (double) y2;
	}
	ar >> (double) d;
	float fYMax = (float) d;
	ar >> (double) d;
	float fYMin = (float) d;

	// read in user-added stuff
	WDBReadLimits limits = { 0, 0, 0 };
	if (!ReadFrame( ar, prlfGeometry, 0, limits ))
	{
		return FALSE;
	}

	}
	CATCH_ALL(e)
	{
		return FALSE;
	}
	END_CATCH_ALL

	return TRUE;
}

BOOL CWDBReader::ReadFrame( CArchive& ar, IDirect3DRMFrame* prlFrame, int iDepth, WDBReadLimits& limits )
{
	if (prlFrame == NULL || iDepth >= vwguard::kWdbMaxFrameDepth)
		return FALSE;
	if (++limits.cTotalFrames > vwguard::kWdbMaxTotalFrames)
		return FALSE;

	BOOL		bOk = TRUE;
	WORD		c = 0;
	IDirect3DRMFrame	*prlfParent = NULL;
	LightInfo	*prgLI = NULL;
	int			cFrames = 1;
	int			nPeriod = 0;

	TRY
	{
		// get this frame's parent for a reference
		if (FAILED(prlFrame->GetParent(&prlfParent)))
			prlfParent = NULL;

		// read object name length
		BYTE cch = 0;
		char szName[cchNameMax+1];

		ar >> (BYTE) cch;
		if( cch > 0 )
		{
			if (!ReadExact(ar, szName, cch))
			{
				bOk = FALSE;
			}
			else
			{
				szName[cch] = '\0';
				prlFrame->SetName( szName );

				// see if we have an animated object
				if( _strnicmp( szName, "anim", 4 ) == 0 && cch > 7 )
				{
					CString str(szName);
					int parsedFrames = atoi(str.Mid(4, 2));
					int parsedPeriod = atoi(str.Mid(6, 2));
					if (parsedFrames > 0) cFrames = parsedFrames;
					if (parsedPeriod > 0) nPeriod = parsedPeriod;
				}
			}
		}

		if (bOk)
		{
			// read the transform
			D3DRMMATRIX4D rlm;
			if (!ReadExact(ar, rlm, sizeof(D3DRMMATRIX4D)))
			{
				bOk = FALSE;
			}
			else
			{
				for (int r = 0; r < 4; r++)
					for (int col = 0; col < 4; col++)
						rlm[r][col] = vwguard::SanitizeFloat(rlm[r][col], (r == col) ? 1.0f : 0.0f);
				prlFrame->AddTransform( D3DRMCOMBINE_REPLACE, rlm );
			}
		}

		if (bOk)
		{
			// read the velocity and rotation
			D3DVECTOR rlvVelocity;
			D3DVECTOR rlvAxis;
			D3DVALUE	fTheta = 0.0f;
			if (!ReadExact(ar, &rlvVelocity, sizeof(D3DVECTOR)) ||
			    !ReadExact(ar, &rlvAxis, sizeof(D3DVECTOR)))
			{
				bOk = FALSE;
			}
			else
			{
				ar >> (float) fTheta;
				rlvVelocity.x = vwguard::SanitizeFloat(rlvVelocity.x, 0.0f);
				rlvVelocity.y = vwguard::SanitizeFloat(rlvVelocity.y, 0.0f);
				rlvVelocity.z = vwguard::SanitizeFloat(rlvVelocity.z, 0.0f);
				rlvAxis.x = vwguard::SanitizeFloat(rlvAxis.x, 0.0f);
				rlvAxis.y = vwguard::SanitizeFloat(rlvAxis.y, 1.0f);
				rlvAxis.z = vwguard::SanitizeFloat(rlvAxis.z, 0.0f);
				fTheta = vwguard::SanitizeFloat(fTheta, 0.0f);
				prlFrame->SetVelocity( prlfParent, rlvVelocity.x, rlvVelocity.y, rlvVelocity.z, FALSE );
				prlFrame->SetRotation( prlfParent, rlvAxis.x, rlvAxis.y, rlvAxis.z, fTheta );
			}
		}

		if (bOk)
		{
			// read out the visuals
			ar >> (WORD) c;
			int cVisual = c;
			if (cVisual > vwguard::kWdbMaxVisualsPerFrame ||
			    cVisual > vwguard::kWdbMaxTotalVisuals - limits.cTotalVisuals)
			{
				bOk = FALSE;
			}
			for( int iVisual=0; bOk && iVisual<cVisual; iVisual++ )
			{
				if (!ReadMesh( ar, prlFrame, cFrames, nPeriod, limits ))
					bOk = FALSE;
			}
		}

		if (bOk)
		{
			// collect light information
			ar >> (WORD) c;
			if( c != 0 )
			{
				int cLight = c;
				if (cLight > vwguard::kWdbMaxLightsPerFrame ||
				    cLight > vwguard::kWdbMaxTotalLights - limits.cTotalLights)
				{
					bOk = FALSE;
				}
				else
				{
					limits.cTotalLights += cLight;
					prgLI = (LightInfo*)malloc( sizeof(LightInfo) * (size_t)cLight );
					if (prgLI == NULL || !ReadExact(ar, prgLI, (UINT)(sizeof(LightInfo) * (size_t)cLight)))
					{
						bOk = FALSE;
					}
					for( int iLight=0; bOk && iLight<cLight; iLight++ )
					{
						if (prgLI[iLight].wLightType > vwguard::kWdbMaxLightType)
						{
							bOk = FALSE;
							break;
						}
						IDirect3DRMLight *prll = NULL;
						if (FAILED(pd3drm->CreateLight((D3DRMLIGHTTYPE) prgLI[iLight].wLightType,
								  (D3DCOLOR) prgLI[iLight].dwColour,
								  &prll)) || prll == NULL)
						{
							bOk = FALSE;
							break;
						}

						prll->SetConstantAttenuation( vwguard::SanitizeFloat(prgLI[iLight].fConstantAttenuation, 1.0f) );
						prll->SetLinearAttenuation( vwguard::SanitizeFloat(prgLI[iLight].fLinearAttenuation, 0.0f) );
						prll->SetQuadraticAttenuation( vwguard::SanitizeFloat(prgLI[iLight].fQuadraticAttenuation, 0.0f) );
						prll->SetPenumbra( vwguard::SanitizeFloat(prgLI[iLight].fPenumbra, 0.0f) );
						prll->SetUmbra( vwguard::SanitizeFloat(prgLI[iLight].fUmbra, 0.0f) );

						prlFrame->AddLight( prll );
						prll->Release();
					}
					free( prgLI );
					prgLI = NULL;
				}
			}
		}

		if (bOk)
		{
			// read the children
			ar >> (WORD) c;
			int cChildren = c;
			if (cChildren > vwguard::kWdbMaxTotalFrames - limits.cTotalFrames)
			{
				bOk = FALSE;
			}
			for( int iChild=0; bOk && iChild<cChildren; iChild++ )
			{
				IDirect3DRMFrame *prlfChild = NULL;
				if (FAILED(pd3drm->CreateFrame(prlFrame, &prlfChild)) || prlfChild == NULL)
				{
					bOk = FALSE;
					break;
				}
				prlfChild->Release();
				if (!ReadFrame( ar, prlfChild, iDepth + 1, limits ))
					bOk = FALSE;
			}
		}
	}
	CATCH_ALL(e)
	{
		bOk = FALSE;
	}
	END_CATCH_ALL

	if (prgLI != NULL)
		free( prgLI );
	if (prlfParent != NULL)
		prlfParent->Release();

	return bOk;
}

BOOL CWDBReader::ReadMesh( CArchive& ar, IDirect3DRMFrame* prlfParent, int cFrames, int nPeriod, WDBReadLimits& limits )
{
	if (prlfParent == NULL || ++limits.cTotalVisuals > vwguard::kWdbMaxTotalVisuals)
		return FALSE;

	BOOL			bOk = TRUE;
	int				iVertex, cVertex = 0;
	D3DVECTOR		*prgVertex = NULL;
	int				cNormal = 0;
	D3DVECTOR		*prgNormal = NULL;
	int				iFace, cFace = 0;
	WORD			c = 0;
	WORD			cFaceDataBytes = 0;
	WORD			*pwFaceData = NULL;
	ULONG			*pnFaceData = NULL;
	D3DVALUE		*prgUV = NULL;
	D3DCOLOR		*prgColour = NULL;
	FaceInfo		*prgFaceInfo = NULL;
	BOOL			bHaveTexture = FALSE;
	IDirect3DRMMeshBuilder	*prlMeshBuilder = NULL;
	IDirect3DRMFaceArray	*prlFaceArray = NULL;

	TRY
	{
		if (FAILED(pd3drm->CreateMeshBuilder(&prlMeshBuilder)) || prlMeshBuilder == NULL)
		{
			bOk = FALSE;
		}

		// read vertex count and array
		if (bOk)
		{
			ar >> (WORD) c;
			if( c != 0 )
			{
				cVertex = c;
				prgVertex = (D3DVECTOR*)malloc( sizeof(D3DVECTOR) * (size_t)cVertex );
				if (prgVertex == NULL || !ReadExact(ar, prgVertex, (UINT)(sizeof(D3DVECTOR) * (size_t)cVertex)))
					bOk = FALSE;
				else
				{
					for (iVertex = 0; iVertex < cVertex; iVertex++)
					{
						prgVertex[iVertex].x = vwguard::SanitizeFloat(prgVertex[iVertex].x, 0.0f);
						prgVertex[iVertex].y = vwguard::SanitizeFloat(prgVertex[iVertex].y, 0.0f);
						prgVertex[iVertex].z = vwguard::SanitizeFloat(prgVertex[iVertex].z, 0.0f);
					}
				}
			}
		}

		// read normals
		if (bOk)
		{
			ar >> (WORD) c;
			if( c != 0 )
			{
				cNormal = c;
				prgNormal = (D3DVECTOR*)malloc( sizeof(D3DVECTOR) * (size_t)cNormal );
				if (prgNormal == NULL || !ReadExact(ar, prgNormal, (UINT)(sizeof(D3DVECTOR) * (size_t)cNormal)))
					bOk = FALSE;
				else
				{
					for (int iNorm = 0; iNorm < cNormal; iNorm++)
					{
						prgNormal[iNorm].x = vwguard::SanitizeFloat(prgNormal[iNorm].x, 0.0f);
						prgNormal[iNorm].y = vwguard::SanitizeFloat(prgNormal[iNorm].y, 1.0f);
						prgNormal[iNorm].z = vwguard::SanitizeFloat(prgNormal[iNorm].z, 0.0f);
					}
				}
			}
		}

		// read face count and face data array size
		if (bOk)
		{
			ar >> (WORD) c;
			cFace = c;
			ar >> (WORD) cFaceDataBytes;

			if (cFace > 0 && (cVertex == 0 || cFaceDataBytes < 2 || (cFaceDataBytes & 1) != 0))
			{
				bOk = FALSE;
			}
			else if (cFaceDataBytes > 0)
			{
				if ((cFaceDataBytes & 1) != 0)
				{
					bOk = FALSE;
				}
				else
				{
					pwFaceData = (WORD*)malloc( (size_t)cFaceDataBytes );
					size_t nLongCap = (size_t)(cFaceDataBytes / 2u) + 1u;
					pnFaceData = (ULONG*)malloc( nLongCap * sizeof(ULONG) );
					if (pwFaceData == NULL || pnFaceData == NULL || !ReadExact(ar, pwFaceData, cFaceDataBytes))
					{
						bOk = FALSE;
					}
					else if (!vwguard::ExpandAndValidateWdbFaceData(
								pwFaceData, (uint32_t)cFaceDataBytes,
								(uint32_t)cVertex, (uint32_t)cNormal, (uint32_t)cFace,
								(uint32_t*)pnFaceData, nLongCap))
					{
						bOk = FALSE;
					}
				}
			}
		}

		// create faces (AddFaces/D3DRM does not accept an empty mesh, and
		// leaves prlFaceArray unset, so guard both)
		if (bOk && cVertex > 0 && cFace > 0)
		{
			if (FAILED(prlMeshBuilder->AddFaces(cVertex,
								  prgVertex,
								  cNormal,
								  prgNormal,
								  pnFaceData,
								  &prlFaceArray)) ||
			    prlFaceArray == NULL ||
			    prlFaceArray->GetSize() != (DWORD)cFace)
			{
				bOk = FALSE;
			}
		}

		// read color source and render quality flags
		if (bOk)
		{
			BYTE ch = 0;
			ar >> (BYTE) ch;
			D3DRMCOLORSOURCE rlcs = (ch == 1) ? D3DRMCOLOR_FROMVERTEX : D3DRMCOLOR_FROMFACE;
			prlMeshBuilder->SetColorSource( rlcs );

			D3DRMRENDERQUALITY rq;
			ar >> (BYTE) ch;
			switch (ch) {
				case 0: rq = D3DRMRENDER_WIREFRAME; break;
				case 1: rq = D3DRMRENDER_UNLITFLAT; break;
				case 2: rq = D3DRMRENDER_FLAT; break;
				case 3: rq = D3DRMRENDER_GOURAUD; break;
				case 4: rq = D3DRMRENDER_PHONG; break;
				default: rq = D3DRMRENDER_GOURAUD; break;
			}
			prlMeshBuilder->SetQuality(rq);
		}

		// allocate and read UV and colour arrays
		if (bOk && cVertex > 0)
		{
			prgUV = (D3DVALUE*)malloc( sizeof(D3DVALUE) * (size_t)cVertex * 2u );
			prgColour = (D3DCOLOR*)malloc( sizeof(D3DCOLOR) * (size_t)cVertex );
			if (prgUV == NULL || prgColour == NULL ||
			    !ReadExact(ar, prgUV, (UINT)(sizeof(D3DVALUE) * (size_t)cVertex * 2u)) ||
			    !ReadExact(ar, prgColour, (UINT)(sizeof(D3DCOLOR) * (size_t)cVertex)))
			{
				bOk = FALSE;
			}
			else
			{
				D3DVALUE *pUV = prgUV;
				D3DCOLOR *pColour = prgColour;
				for( iVertex=0; iVertex<cVertex; iVertex++ )
				{
					D3DVALUE u = vwguard::SanitizeFloat(*pUV++, 0.0f);
					D3DVALUE v = vwguard::SanitizeFloat(*pUV++, 0.0f);
					prlMeshBuilder->SetTextureCoordinates( iVertex, u, -v );
					prlMeshBuilder->SetVertexColor( iVertex, *pColour++ );
				}
			}
		}

		// read the material list
		CMatList listMat;
		if (bOk && !listMat.Read(ar, cFrames, nPeriod, pInternetFileManager, pD2DRM))
		{
			bOk = FALSE;
		}

		// alloc and read face info
		if (bOk && cFace > 0)
		{
			prgFaceInfo = (FaceInfo*)malloc( sizeof(FaceInfo) * (size_t)cFace );
			if (prgFaceInfo == NULL || !ReadExact(ar, prgFaceInfo, (UINT)(sizeof(FaceInfo) * (size_t)cFace)))
			{
				bOk = FALSE;
			}
			else
			{
				// go through faces assigning colors, materials, topology and texture
				for( iFace=0; iFace<cFace; iFace++ )
				{
					MatEntry mat;
					if( !listMat.GetMaterial( prgFaceInfo[iFace].m_iMaterial, &mat ) )
					{
						bOk = FALSE;
						break;
					}

					IDirect3DRMFace *prlFace = NULL;
					if( !prlFaceArray || FAILED(prlFaceArray->GetElement(iFace, &prlFace)) || prlFace == NULL )
					{
						bOk = FALSE;
						break;
					}
					if( mat.m_prlt != NULL )
					{
						prlFace->SetTexture( mat.m_prlt );
						bHaveTexture = TRUE;
					}
					prlFace->SetColor( mat.m_rlc );

					if( mat.m_prlm != NULL )
						prlFace->SetMaterial( mat.m_prlm );

					prlFace->SetTextureTopology(!!(prgFaceInfo[iFace].m_chProperties & ePropWrapU),
												!!(prgFaceInfo[iFace].m_chProperties & ePropWrapV));
					prlFace->Release();
				}
			}
		}

		if (bOk)
		{
			if( bHaveTexture )
				prlMeshBuilder->SetPerspective( TRUE );
			prlfParent->AddVisual( prlMeshBuilder );
		}
	}
	CATCH_ALL(e)
	{
		bOk = FALSE;
	}
	END_CATCH_ALL

	// Release interfaces and free all buffers cleanly on every exit path
	if( prlFaceArray != NULL )
		prlFaceArray->Release();
	if( prlMeshBuilder != NULL )
		prlMeshBuilder->Release();
	free( prgVertex );
	free( prgNormal );
	free( pwFaceData );
	free( pnFaceData );
	free( prgUV );
	free( prgColour );
	free( prgFaceInfo );

	return bOk;
}
