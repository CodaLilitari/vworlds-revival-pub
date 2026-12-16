#pragma once
// Clean-room, ABI-exact Direct3D Retained Mode (D3DRM) COM interface definitions.
// Vtable slot order, calling conventions, GUIDs, and struct layouts match
// Microsoft's DirectX 6 d3drm.h / d3drmobj.h / d3drmdef.h / d3drmwin.h verbatim.

#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef DIRECT3D_VERSION
#    define DIRECT3D_VERSION 0x0700
#  endif
#  include <windows.h>
#  include <objbase.h>
#  include <ddraw.h>
#  define D3DRM_ABI_API __stdcall
#  ifndef D3DRM_NOVTABLE
#    if defined(_MSC_VER)
#      define D3DRM_NOVTABLE __declspec(novtable)
#    else
#      define D3DRM_NOVTABLE
#    endif
#  endif

typedef float D3DVALUE, *LPD3DVALUE;
#  ifndef D3DCOLOR_DEFINED
typedef DWORD D3DCOLOR, *LPD3DCOLOR;
#    define D3DCOLOR_DEFINED
#  endif
typedef DWORD D3DCOLORMODEL;
typedef DWORD D3DRENDERSTATETYPE;
typedef DWORD D3DLIGHTSTATETYPE;

#  ifndef D3DVECTOR_DEFINED
typedef struct _D3DVECTOR {
    D3DVALUE x, y, z;
} D3DVECTOR, *LPD3DVECTOR;
#    define D3DVECTOR_DEFINED
#  endif

#  ifndef D3DCOLORVALUE_DEFINED
typedef struct _D3DCOLORVALUE {
    D3DVALUE r, g, b, a;
} D3DCOLORVALUE, *LPD3DCOLORVALUE;
#    define D3DCOLORVALUE_DEFINED
#  endif

#  ifndef D3DRECT_DEFINED
typedef struct _D3DRECT {
    LONG x1, y1, x2, y2;
} D3DRECT, *LPD3DRECT;
#    define D3DRECT_DEFINED
#  endif

#  ifndef D3DCOLOR_MONO
#    define D3DCOLOR_MONO 1
#    define D3DCOLOR_RGB  2
#  endif

struct IDirect3D;
struct IDirect3D2;
struct IDirect3DDevice;
struct IDirect3DDevice2;
struct IDirect3DViewport;
typedef IDirect3D* LPDIRECT3D;
typedef IDirect3D2* LPDIRECT3D2;
typedef IDirect3DDevice* LPDIRECT3DDEVICE;
typedef IDirect3DDevice2* LPDIRECT3DDEVICE2;
typedef IDirect3DViewport* LPDIRECT3DVIEWPORT;
#else
// Cross-platform Linux/POSIX COM ABI compatibility layer
#  define D3DRM_ABI_API
#  define STDMETHODCALLTYPE
#  define WINAPI
#  define STDAPI extern "C" HRESULT
#  define STDMETHOD(method) virtual HRESULT method
#  define STDMETHOD_(type, method) virtual type method
#  define STDMETHODIMP HRESULT
#  define STDMETHODIMP_(type) type
#  define PURE = 0
#  define D3DRM_NOVTABLE
#  define FAR

typedef int32_t HRESULT;
typedef uint32_t ULONG;
typedef uint32_t DWORD;
typedef DWORD* LPDWORD;
typedef uintptr_t DWORD_PTR;
typedef int32_t LONG;
typedef LONG* LPLONG;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef int BOOL;
typedef void VOID;
typedef void* LPVOID;
typedef const void* LPCVOID;
typedef char* LPSTR;
typedef const char* LPCSTR;
typedef const char* LPCTSTR;
typedef void* HANDLE;
typedef void* HWND;
typedef void* HDC;
typedef void* HMODULE;
typedef void* HRSRC;
typedef uintptr_t WPARAM;

#  ifndef TRUE
#    define TRUE 1
#  endif
#  ifndef FALSE
#    define FALSE 0
#  endif

#  define S_OK                 ((HRESULT)0x00000000L)
#  define S_FALSE              ((HRESULT)0x00000001L)
#  define E_NOTIMPL            ((HRESULT)0x80004001L)
#  define E_NOINTERFACE        ((HRESULT)0x80004002L)
#  define E_POINTER            ((HRESULT)0x80004003L)
#  define E_ABORT              ((HRESULT)0x80004004L)
#  define E_FAIL               ((HRESULT)0x80004005L)
#  define E_OUTOFMEMORY        ((HRESULT)0x8007000EL)
#  define E_INVALIDARG         ((HRESULT)0x80070057L)
#  define CLASS_E_NOAGGREGATION ((HRESULT)0x80040110L)
#  define CLASS_E_CLASSNOTAVAILABLE ((HRESULT)0x80040111L)
#  define SUCCEEDED(hr)        (((HRESULT)(hr)) >= 0)
#  define FAILED(hr)           (((HRESULT)(hr)) < 0)

struct GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
};
typedef GUID IID;
typedef GUID CLSID;
typedef GUID* LPGUID;
typedef IID* LPIID;
typedef const GUID& REFGUID;
typedef const IID& REFIID;
typedef const CLSID& REFCLSID;

inline bool operator==(const GUID& a, const GUID& b) {
    return std::memcmp(&a, &b, sizeof(GUID)) == 0;
}
inline bool operator!=(const GUID& a, const GUID& b) {
    return !(a == b);
}
inline int IsEqualGUID(REFGUID a, REFGUID b) { return a == b ? 1 : 0; }
inline int IsEqualIID(REFIID a, REFIID b) { return a == b ? 1 : 0; }
inline int IsEqualCLSID(REFCLSID a, REFCLSID b) { return a == b ? 1 : 0; }

struct RECT { LONG left, top, right, bottom; };
typedef RECT* LPRECT;

struct IUnknown {
    virtual HRESULT QueryInterface(REFIID riid, void** ppvObj) = 0;
    virtual ULONG AddRef() = 0;
    virtual ULONG Release() = 0;
};
typedef IUnknown* LPUNKNOWN;

struct IClassFactory : public IUnknown {
    virtual HRESULT CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppvObj) = 0;
    virtual HRESULT LockServer(BOOL fLock) = 0;
};

static const IID IID_IUnknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const IID IID_IClassFactory = { 0x00000001, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

typedef float D3DVALUE, *LPD3DVALUE;
typedef DWORD D3DCOLOR, *LPD3DCOLOR;
typedef DWORD D3DCOLORMODEL;
typedef DWORD D3DRENDERSTATETYPE;
typedef DWORD D3DLIGHTSTATETYPE;

struct D3DVECTOR {
    D3DVALUE x, y, z;
};
typedef D3DVECTOR* LPD3DVECTOR;

struct D3DCOLORVALUE {
    D3DVALUE r, g, b, a;
};

struct D3DRECT {
    LONG x1, y1, x2, y2;
};
typedef D3DRECT* LPD3DRECT;

struct DDPIXELFORMAT {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwFourCC;
    DWORD dwRGBBitCount;
    DWORD dwRBitMask;
    DWORD dwGBitMask;
    DWORD dwBBitMask;
    DWORD dwRGBAlphaBitMask;
};
typedef DDPIXELFORMAT* LPDDPIXELFORMAT;

#  define DD_OK S_OK
#  define D3DCOLOR_MONO 1
#  define D3DCOLOR_RGB  2

// Forward declarations for DirectDraw / Direct3D IM pointers
struct IDirectDraw;
struct IDirectDrawSurface;
struct IDirectDrawClipper;
struct IDirect3D;
struct IDirect3D2;
struct IDirect3DDevice;
struct IDirect3DDevice2;
struct IDirect3DViewport;
typedef IDirectDraw* LPDIRECTDRAW;
typedef IDirectDrawSurface* LPDIRECTDRAWSURFACE;
typedef IDirectDrawClipper* LPDIRECTDRAWCLIPPER;
typedef IDirect3D* LPDIRECT3D;
typedef IDirect3D2* LPDIRECT3D2;
typedef IDirect3DDevice* LPDIRECT3DDEVICE;
typedef IDirect3DDevice2* LPDIRECT3DDEVICE2;
typedef IDirect3DViewport* LPDIRECT3DVIEWPORT;
#endif // !_WIN32

// Error codes
#define D3DRM_OK                        ((HRESULT)0x00000000L)
#ifndef MAKE_DDHRESULT
#  define MAKE_DDHRESULT(code)          ((HRESULT)((1U << 31) | (0x876U << 16) | (uint32_t)(code)))
#endif
#define D3DRMERR_BADOBJECT              MAKE_DDHRESULT(781)
#define D3DRMERR_BADTYPE                MAKE_DDHRESULT(782)
#define D3DRMERR_BADALLOC               MAKE_DDHRESULT(783)
#define D3DRMERR_FACEUSED               MAKE_DDHRESULT(784)
#define D3DRMERR_NOTFOUND               MAKE_DDHRESULT(785)
#define D3DRMERR_NOTDONEYET             MAKE_DDHRESULT(786)
#define D3DRMERR_FILENOTFOUND           MAKE_DDHRESULT(787)
#define D3DRMERR_BADFILE                MAKE_DDHRESULT(788)
#define D3DRMERR_BADDEVICE              MAKE_DDHRESULT(789)
#define D3DRMERR_BADVALUE               MAKE_DDHRESULT(790)
#define D3DRMERR_BADMAJORVERSION        MAKE_DDHRESULT(791)
#define D3DRMERR_BADMINORVERSION        MAKE_DDHRESULT(792)
#define D3DRMERR_UNABLETOEXECUTE        MAKE_DDHRESULT(793)
#define D3DRMERR_LIBRARYNOTFOUND        MAKE_DDHRESULT(794)
#define D3DRMERR_INVALIDLIBRARY         MAKE_DDHRESULT(795)
#define D3DRMERR_PENDING                MAKE_DDHRESULT(796)
#define D3DRMERR_NOTENOUGHDATA          MAKE_DDHRESULT(797)
#define D3DRMERR_REQUESTTOOLARGE        MAKE_DDHRESULT(798)
#define D3DRMERR_REQUESTTOOSMALL        MAKE_DDHRESULT(799)
#define D3DRMERR_CONNECTIONLOST         MAKE_DDHRESULT(800)
#define D3DRMERR_LOADABORTED            MAKE_DDHRESULT(801)
#define D3DRMERR_NOINTERNET             MAKE_DDHRESULT(802)
#define D3DRMERR_BADCACHEFILE           MAKE_DDHRESULT(803)
#define D3DRMERR_BOXNOTSET              MAKE_DDHRESULT(804)
#define D3DRMERR_BADPMDATA              MAKE_DDHRESULT(805)
#define D3DRMERR_CLIENTNOTREGISTERED    MAKE_DDHRESULT(806)
#define D3DRMERR_NOTCREATEDFROMDDS      MAKE_DDHRESULT(807)
#define D3DRMERR_NOSUCHKEY              MAKE_DDHRESULT(808)
#define D3DRMERR_INCOMPATABLEKEY        MAKE_DDHRESULT(809)
#define D3DRMERR_ELEMENTINUSE           MAKE_DDHRESULT(810)
#define D3DRMERR_TEXTUREFORMATNOTFOUND  MAKE_DDHRESULT(811)
#define D3DRMERR_NOTAGGREGATED          MAKE_DDHRESULT(812)

// =============================================================================
// Exact D3DRM GUIDs (from d3drm.h, d3drmobj.h, d3drmwin.h)
// =============================================================================
inline constexpr GUID D3DRM_IID_IDirect3DRM                = { 0x2bc49361, 0x8327, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRM2               = { 0x4516ecc8, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRM3               = { 0x4516ec83, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRM              = { 0x4516ec41, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };

inline constexpr GUID D3DRM_CLSID_CDirect3DRMDevice        = { 0x4fa3568e, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMViewport      = { 0x4fa3568f, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMFrame         = { 0x4fa35690, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMMesh          = { 0x4fa35691, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMMeshBuilder   = { 0x4fa35692, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMFace          = { 0x4fa35693, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMLight         = { 0x4fa35694, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMTexture       = { 0x4fa35695, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMWrap          = { 0x4fa35696, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMMaterial      = { 0x4fa35697, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMAnimation     = { 0x4fa35698, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMAnimationSet  = { 0x4fa35699, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMUserVisual    = { 0x4fa3569a, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMShadow        = { 0x4fa3569b, 0x623f, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMViewportInterpolator = { 0x0de9eaa1, 0x3b84, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMFrameInterpolator    = { 0x0de9eaa2, 0x3b84, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMMeshInterpolator     = { 0x0de9eaa3, 0x3b84, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMLightInterpolator    = { 0x0de9eaa6, 0x3b84, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMMaterialInterpolator = { 0x0de9eaa7, 0x3b84, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMTextureInterpolator  = { 0x0de9eaa8, 0x3b84, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMProgressiveMesh      = { 0x4516ec40, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_CLSID_CDirect3DRMClippedVisual        = { 0x5434e72d, 0x6d66, 0x11d1, { 0xbb, 0x0b, 0x00, 0x00, 0xf8, 0x75, 0x86, 0x5a } };

inline constexpr GUID D3DRM_IID_IDirect3DRMObject          = { 0xeb16cb00, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMObject2         = { 0x4516ec7c, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMDevice          = { 0xe9e19280, 0x6e05, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMDevice2         = { 0x4516ec78, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMDevice3         = { 0x549f498b, 0xbfeb, 0x11d1, { 0x8e, 0xd8, 0x00, 0xa0, 0xc9, 0x67, 0xa4, 0x82 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMWinDevice       = { 0xc5016cc0, 0xd273, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMViewport        = { 0xeb16cb02, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMViewport2       = { 0x4a1b1be6, 0xbfed, 0x11d1, { 0x8e, 0xd8, 0x00, 0xa0, 0xc9, 0x67, 0xa4, 0x82 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFrame           = { 0xeb16cb03, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFrame2          = { 0xc3dfbd60, 0x3988, 0x11d0, { 0x9e, 0xc2, 0x00, 0x00, 0xc0, 0x29, 0x1a, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFrame3          = { 0xff6b7f70, 0xa40e, 0x11d1, { 0x91, 0xf9, 0x00, 0x00, 0xf8, 0x75, 0x8e, 0x66 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMVisual          = { 0xeb16cb04, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMMesh            = { 0xa3a80d01, 0x6e12, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMMeshBuilder     = { 0xa3a80d02, 0x6e12, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMMeshBuilder2    = { 0x4516ec77, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMMeshBuilder3    = { 0x4516ec82, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFace            = { 0xeb16cb07, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFace2           = { 0x4516ec81, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMLight           = { 0xeb16cb08, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMTexture         = { 0xeb16cb09, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMTexture2        = { 0x120f30c0, 0x1629, 0x11d0, { 0x94, 0x1c, 0x00, 0x80, 0xc8, 0x0c, 0xfa, 0x7b } };
inline constexpr GUID D3DRM_IID_IDirect3DRMTexture3        = { 0xff6b7f73, 0xa40e, 0x11d1, { 0x91, 0xf9, 0x00, 0x00, 0xf8, 0x75, 0x8e, 0x66 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMWrap            = { 0xeb16cb0a, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMMaterial        = { 0xeb16cb0b, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMMaterial2       = { 0xff6b7f75, 0xa40e, 0x11d1, { 0x91, 0xf9, 0x00, 0x00, 0xf8, 0x75, 0x8e, 0x66 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMAnimation       = { 0xeb16cb0d, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMAnimation2      = { 0xff6b7f77, 0xa40e, 0x11d1, { 0x91, 0xf9, 0x00, 0x00, 0xf8, 0x75, 0x8e, 0x66 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMAnimationSet    = { 0xeb16cb0e, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMAnimationSet2   = { 0xff6b7f79, 0xa40e, 0x11d1, { 0x91, 0xf9, 0x00, 0x00, 0xf8, 0x75, 0x8e, 0x66 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMObjectArray     = { 0x242f6bc2, 0x3849, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMDeviceArray     = { 0xeb16cb10, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMViewportArray   = { 0xeb16cb11, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFrameArray      = { 0xeb16cb12, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMVisualArray     = { 0xeb16cb13, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMLightArray      = { 0xeb16cb14, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMPickedArray     = { 0xeb16cb16, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMFaceArray       = { 0xeb16cb17, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMAnimationArray  = { 0xd5f1cae0, 0x4bd7, 0x11d1, { 0xb9, 0x74, 0x00, 0x60, 0x08, 0x3e, 0x45, 0xf3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMUserVisual      = { 0x59163de0, 0x6d43, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMShadow          = { 0xaf359780, 0x6ba3, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMShadow2         = { 0x86b44e25, 0x9c82, 0x11d1, { 0xbb, 0x0b, 0x00, 0xa0, 0xc9, 0x81, 0xa0, 0xa6 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMInterpolator    = { 0x242f6bc1, 0x3849, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMProgressiveMesh = { 0x4516ec79, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMPicked2Array    = { 0x4516ec7b, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
inline constexpr GUID D3DRM_IID_IDirect3DRMClippedVisual   = { 0x5434e733, 0x6d66, 0x11d1, { 0xbb, 0x0b, 0x00, 0x00, 0xf8, 0x75, 0x86, 0x5a } };

// =============================================================================
// Scalar types, enums, and structs matching d3drmdef.h
// =============================================================================
struct D3DRMVECTOR4D { D3DVALUE x, y, z, w; };
typedef D3DRMVECTOR4D* LPD3DRMVECTOR4D;

typedef D3DVALUE D3DRMMATRIX4D[4][4];

struct D3DRMQUATERNION {
    D3DVALUE s;
    D3DVECTOR v;
};
typedef D3DRMQUATERNION* LPD3DRMQUATERNION;

struct D3DRMRAY {
    D3DVECTOR dvDir;
    D3DVECTOR dvPos;
};
typedef D3DRMRAY* LPD3DRMRAY;

struct D3DRMBOX {
    D3DVECTOR min, max;
};
typedef D3DRMBOX* LPD3DRMBOX;

enum D3DRMLIGHTTYPE {
    D3DRMLIGHT_AMBIENT = 0,
    D3DRMLIGHT_POINT = 1,
    D3DRMLIGHT_SPOT = 2,
    D3DRMLIGHT_DIRECTIONAL = 3,
    D3DRMLIGHT_PARALLELPOINT = 4
};
typedef D3DRMLIGHTTYPE* LPD3DRMLIGHTTYPE;

enum D3DRMSHADEMODE {
    D3DRMSHADE_FLAT    = 0,
    D3DRMSHADE_GOURAUD = 1,
    D3DRMSHADE_PHONG   = 2,
    D3DRMSHADE_MASK    = 7,
    D3DRMSHADE_MAX     = 8
};

enum D3DRMLIGHTMODE {
    D3DRMLIGHT_OFF  = 0 * D3DRMSHADE_MAX,
    D3DRMLIGHT_ON   = 1 * D3DRMSHADE_MAX,
    D3DRMLIGHT_MASK = 7 * D3DRMSHADE_MAX,
    D3DRMLIGHT_MAX  = 8 * D3DRMSHADE_MAX
};

enum D3DRMFILLMODE {
    D3DRMFILL_POINTS    = 0 * D3DRMLIGHT_MAX,
    D3DRMFILL_WIREFRAME = 1 * D3DRMLIGHT_MAX,
    D3DRMFILL_SOLID     = 2 * D3DRMLIGHT_MAX,
    D3DRMFILL_MASK      = 7 * D3DRMLIGHT_MAX,
    D3DRMFILL_MAX       = 8 * D3DRMLIGHT_MAX
};

typedef DWORD D3DRMRENDERQUALITY, *LPD3DRMRENDERQUALITY;
#define D3DRMRENDER_WIREFRAME   (D3DRMSHADE_FLAT + D3DRMLIGHT_OFF + D3DRMFILL_WIREFRAME)
#define D3DRMRENDER_UNLITFLAT   (D3DRMSHADE_FLAT + D3DRMLIGHT_OFF + D3DRMFILL_SOLID)
#define D3DRMRENDER_FLAT        (D3DRMSHADE_FLAT + D3DRMLIGHT_ON  + D3DRMFILL_SOLID)
#define D3DRMRENDER_GOURAUD     (D3DRMSHADE_GOURAUD + D3DRMLIGHT_ON + D3DRMFILL_SOLID)
#define D3DRMRENDER_PHONG       (D3DRMSHADE_PHONG + D3DRMLIGHT_ON + D3DRMFILL_SOLID)

enum D3DRMTEXTUREQUALITY {
    D3DRMTEXTURE_NEAREST = 0,
    D3DRMTEXTURE_LINEAR = 1,
    D3DRMTEXTURE_MIPNEAREST = 2,
    D3DRMTEXTURE_MIPLINEAR = 3,
    D3DRMTEXTURE_LINEARMIPNEAREST = 4,
    D3DRMTEXTURE_LINEARMIPLINEAR = 5
};

#define D3DRMTEXTURE_FORCERESIDENT          0x00000001
#define D3DRMTEXTURE_STATIC                 0x00000002
#define D3DRMTEXTURE_CHANGEDPIXELS          0x00000040
#define D3DRMTEXTURE_CHANGEDPALETTE         0x00000080

enum D3DRMCOMBINETYPE {
    D3DRMCOMBINE_REPLACE = 0,
    D3DRMCOMBINE_BEFORE = 1,
    D3DRMCOMBINE_AFTER = 2
};

typedef D3DCOLORMODEL D3DRMCOLORMODEL, *LPD3DRMCOLORMODEL;

enum D3DRMPALETTEFLAGS {
    D3DRMPALETTE_FREE = 0,
    D3DRMPALETTE_READONLY = 1,
    D3DRMPALETTE_RESERVED = 2
};

struct D3DRMPALETTEENTRY {
    unsigned char red;
    unsigned char green;
    unsigned char blue;
    unsigned char flags;
};

struct D3DRMIMAGE {
    int width, height;
    int aspectx, aspecty;
    int depth;
    int rgb;
    int bytes_per_line;
    void* buffer1;
    void* buffer2;
    unsigned long red_mask;
    unsigned long green_mask;
    unsigned long blue_mask;
    unsigned long alpha_mask;
    int palette_size;
    D3DRMPALETTEENTRY* palette;
};
typedef D3DRMIMAGE* LPD3DRMIMAGE;

enum D3DRMWRAPTYPE {
    D3DRMWRAP_FLAT = 0,
    D3DRMWRAP_CYLINDER = 1,
    D3DRMWRAP_SPHERE = 2,
    D3DRMWRAP_CHROME = 3,
    D3DRMWRAP_SHEET = 4,
    D3DRMWRAP_BOX = 5
};

enum D3DRMPROJECTIONTYPE {
    D3DRMPROJECT_PERSPECTIVE = 0,
    D3DRMPROJECT_ORTHOGRAPHIC = 1,
    D3DRMPROJECT_RIGHTHANDPERSPECTIVE = 2,
    D3DRMPROJECT_RIGHTHANDORTHOGRAPHIC = 3
};

#define D3DRMOPTIONS_LEFTHANDED  0x00000001L
#define D3DRMOPTIONS_RIGHTHANDED 0x00000002L

enum D3DRMXOFFORMAT {
    D3DRMXOF_BINARY = 0,
    D3DRMXOF_COMPRESSED = 1,
    D3DRMXOF_TEXT = 2
};
typedef DWORD D3DRMSAVEOPTIONS;

enum D3DRMCOLORSOURCE {
    D3DRMCOLOR_FROMFACE = 0,
    D3DRMCOLOR_FROMVERTEX = 1
};

enum D3DRMFRAMECONSTRAINT {
    D3DRMCONSTRAIN_Z = 0,
    D3DRMCONSTRAIN_Y = 1,
    D3DRMCONSTRAIN_X = 2
};

enum D3DRMMATERIALMODE {
    D3DRMMATERIAL_FROMMESH = 0,
    D3DRMMATERIAL_FROMPARENT = 1,
    D3DRMMATERIAL_FROMFRAME = 2
};

enum D3DRMFOGMODE {
    D3DRMFOG_LINEAR = 0,
    D3DRMFOG_EXPONENTIAL = 1,
    D3DRMFOG_EXPONENTIALSQUARED = 2
};

enum D3DRMZBUFFERMODE {
    D3DRMZBUFFER_FROMPARENT = 0,
    D3DRMZBUFFER_ENABLE = 1,
    D3DRMZBUFFER_DISABLE = 2
};

enum D3DRMSORTMODE {
    D3DRMSORT_FROMPARENT = 0,
    D3DRMSORT_NONE = 1,
    D3DRMSORT_FRONTTOBACK = 2,
    D3DRMSORT_BACKTOFRONT = 3
};

struct D3DRMMATERIALOVERRIDE {
    DWORD         dwSize;
    DWORD         dwFlags;
    D3DCOLORVALUE dcDiffuse;
    D3DCOLORVALUE dcAmbient;
    D3DCOLORVALUE dcEmissive;
    D3DCOLORVALUE dcSpecular;
    D3DVALUE      dvPower;
    LPUNKNOWN     lpD3DRMTex;
};
typedef D3DRMMATERIALOVERRIDE* LPD3DRMMATERIALOVERRIDE;

#define D3DRMCLEAR_TARGET               0x00000001L
#define D3DRMCLEAR_ZBUFFER              0x00000002L
#define D3DRMCLEAR_DIRTYRECTS           0x00000004L
#define D3DRMCLEAR_ALL                  (D3DRMCLEAR_TARGET | D3DRMCLEAR_ZBUFFER | D3DRMCLEAR_DIRTYRECTS)

#define D3DRMFRAME_RENDERENABLE         0x00000001L
#define D3DRMFRAME_PICKENABLE           0x00000002L
#define D3DRMMESHBUILDER_RENDERENABLE   0x00000001L
#define D3DRMMESHBUILDER_PICKENABLE     0x00000002L

typedef DWORD D3DRMANIMATIONOPTIONS;
#define D3DRMANIMATION_OPEN             0x01L
#define D3DRMANIMATION_CLOSED           0x02L
#define D3DRMANIMATION_LINEARPOSITION   0x04L
#define D3DRMANIMATION_SPLINEPOSITION   0x08L
#define D3DRMANIMATION_SCALEANDROTATION 0x10L
#define D3DRMANIMATION_POSITION         0x20L

typedef DWORD D3DRMINTERPOLATIONOPTIONS;
#define D3DRMINTERPOLATION_OPEN         0x01L
#define D3DRMINTERPOLATION_CLOSED       0x02L
#define D3DRMINTERPOLATION_LINEAR       0x04L
#define D3DRMINTERPOLATION_SPLINE       0x08L
#define D3DRMINTERPOLATION_VERTEXCOLOR  0x40L
#define D3DRMINTERPOLATION_SLERPNORMALS 0x80L
#define D3DRMINTERPOLATION_NEAREST      0x0100L

typedef DWORD D3DRMLOADOPTIONS;
#define D3DRMLOAD_FROMFILE              0x00L
#define D3DRMLOAD_FROMRESOURCE          0x01L
#define D3DRMLOAD_FROMMEMORY            0x02L
#define D3DRMLOAD_FROMSTREAM            0x04L
#define D3DRMLOAD_FROMURL               0x08L
#define D3DRMLOAD_BYNAME                0x10L
#define D3DRMLOAD_BYPOSITION            0x20L
#define D3DRMLOAD_BYGUID                0x40L
#define D3DRMLOAD_FIRST                 0x80L
#define D3DRMLOAD_INSTANCEBYREFERENCE   0x100L
#define D3DRMLOAD_INSTANCEBYCOPYING     0x200L
#define D3DRMLOAD_ASYNCHRONOUS          0x400L

struct D3DRMLOADMEMORY {
    LPVOID lpMemory;
    DWORD dSize;
};

#define D3DRMPMESHSTATUS_VALID            0x01L
#define D3DRMPMESHSTATUS_INTERRUPTED      0x02L
#define D3DRMPMESHSTATUS_BASEMESHCOMPLETE 0x04L
#define D3DRMPMESHSTATUS_COMPLETE         0x08L
#define D3DRMPMESHSTATUS_RENDERABLE       0x10L

struct D3DRMPMESHLOADSTATUS {
    DWORD   dwSize;
    DWORD   dwPMeshSize;
    DWORD   dwBaseMeshSize;
    DWORD   dwBytesLoaded;
    DWORD   dwVerticesLoaded;
    DWORD   dwFacesLoaded;
    HRESULT dwLoadResult;
    DWORD   dwFlags;
};
typedef D3DRMPMESHLOADSTATUS* LPD3DRMPMESHLOADSTATUS;

enum D3DRMUSERVISUALREASON {
    D3DRMUSERVISUAL_CANSEE = 0,
    D3DRMUSERVISUAL_RENDER = 1
};

#define D3DRMANIMATION_ROTATEKEY   0x01
#define D3DRMANIMATION_SCALEKEY    0x02
#define D3DRMANIMATION_POSITIONKEY 0x03

struct D3DRMANIMATIONKEY {
    DWORD dwSize;
    DWORD dwKeyType;
    D3DVALUE dvTime;
    DWORD dwID;
    union {
        D3DRMQUATERNION dqRotateKey;
        D3DVECTOR dvScaleKey;
        D3DVECTOR dvPositionKey;
        D3DVALUE dvK[4];
    };
};
typedef D3DRMANIMATIONKEY* LPD3DRMANIMATIONKEY;

typedef DWORD D3DRMMAPPING, D3DRMMAPPINGFLAG, *LPD3DRMMAPPING;
static constexpr D3DRMMAPPINGFLAG D3DRMMAP_WRAPU = 1;
static constexpr D3DRMMAPPINGFLAG D3DRMMAP_WRAPV = 2;
static constexpr D3DRMMAPPINGFLAG D3DRMMAP_PERSPCORRECT = 4;

struct D3DRMVERTEX {
    D3DVECTOR position;
    D3DVECTOR normal;
    D3DVALUE  tu, tv;
    D3DCOLOR  color;
};
typedef D3DRMVERTEX* LPD3DRMVERTEX;

typedef LONG D3DRMGROUPINDEX;
static constexpr D3DRMGROUPINDEX D3DRMGROUP_ALLGROUPS = -1;

struct D3DRMPICKDESC {
    ULONG     ulFaceIdx;
    LONG      lGroupIdx;
    D3DVECTOR vPosition;
};
typedef D3DRMPICKDESC* LPD3DRMPICKDESC;

struct D3DRMPICKDESC2 {
    ULONG     ulFaceIdx;
    LONG      lGroupIdx;
    D3DVECTOR dvPosition;
    D3DVALUE  tu;
    D3DVALUE  tv;
    D3DVECTOR dvNormal;
    D3DCOLOR  dcColor;
};
typedef D3DRMPICKDESC2* LPD3DRMPICKDESC2;

// =============================================================================
// Forward declarations of all COM interfaces
// =============================================================================
struct IDirect3DRM;               typedef IDirect3DRM* LPDIRECT3DRM;
struct IDirect3DRM2;              typedef IDirect3DRM2* LPDIRECT3DRM2;
struct IDirect3DRM3;              typedef IDirect3DRM3* LPDIRECT3DRM3;
struct IDirect3DRMObject;         typedef IDirect3DRMObject* LPDIRECT3DRMOBJECT;
struct IDirect3DRMObject2;        typedef IDirect3DRMObject2* LPDIRECT3DRMOBJECT2;
struct IDirect3DRMVisual;         typedef IDirect3DRMVisual* LPDIRECT3DRMVISUAL;
struct IDirect3DRMDevice;         typedef IDirect3DRMDevice* LPDIRECT3DRMDEVICE;
struct IDirect3DRMDevice2;        typedef IDirect3DRMDevice2* LPDIRECT3DRMDEVICE2;
struct IDirect3DRMDevice3;        typedef IDirect3DRMDevice3* LPDIRECT3DRMDEVICE3;
struct IDirect3DRMWinDevice;      typedef IDirect3DRMWinDevice* LPDIRECT3DRMWINDEVICE;
struct IDirect3DRMViewport;       typedef IDirect3DRMViewport* LPDIRECT3DRMVIEWPORT;
struct IDirect3DRMViewport2;      typedef IDirect3DRMViewport2* LPDIRECT3DRMVIEWPORT2;
struct IDirect3DRMFrame;          typedef IDirect3DRMFrame* LPDIRECT3DRMFRAME;
struct IDirect3DRMFrame2;         typedef IDirect3DRMFrame2* LPDIRECT3DRMFRAME2;
struct IDirect3DRMFrame3;         typedef IDirect3DRMFrame3* LPDIRECT3DRMFRAME3;
struct IDirect3DRMMesh;           typedef IDirect3DRMMesh* LPDIRECT3DRMMESH;
struct IDirect3DRMMeshBuilder;    typedef IDirect3DRMMeshBuilder* LPDIRECT3DRMMESHBUILDER;
struct IDirect3DRMMeshBuilder2;   typedef IDirect3DRMMeshBuilder2* LPDIRECT3DRMMESHBUILDER2;
struct IDirect3DRMMeshBuilder3;   typedef IDirect3DRMMeshBuilder3* LPDIRECT3DRMMESHBUILDER3;
struct IDirect3DRMProgressiveMesh;typedef IDirect3DRMProgressiveMesh* LPDIRECT3DRMPROGRESSIVEMESH;
struct IDirect3DRMFace;           typedef IDirect3DRMFace* LPDIRECT3DRMFACE;
struct IDirect3DRMFace2;          typedef IDirect3DRMFace2* LPDIRECT3DRMFACE2;
struct IDirect3DRMLight;          typedef IDirect3DRMLight* LPDIRECT3DRMLIGHT;
struct IDirect3DRMTexture;        typedef IDirect3DRMTexture* LPDIRECT3DRMTEXTURE;
struct IDirect3DRMTexture2;       typedef IDirect3DRMTexture2* LPDIRECT3DRMTEXTURE2;
struct IDirect3DRMTexture3;       typedef IDirect3DRMTexture3* LPDIRECT3DRMTEXTURE3;
struct IDirect3DRMWrap;           typedef IDirect3DRMWrap* LPDIRECT3DRMWRAP;
struct IDirect3DRMMaterial;       typedef IDirect3DRMMaterial* LPDIRECT3DRMMATERIAL;
struct IDirect3DRMMaterial2;      typedef IDirect3DRMMaterial2* LPDIRECT3DRMMATERIAL2;
struct IDirect3DRMAnimation;      typedef IDirect3DRMAnimation* LPDIRECT3DRMANIMATION;
struct IDirect3DRMAnimation2;     typedef IDirect3DRMAnimation2* LPDIRECT3DRMANIMATION2;
struct IDirect3DRMAnimationSet;   typedef IDirect3DRMAnimationSet* LPDIRECT3DRMANIMATIONSET;
struct IDirect3DRMAnimationSet2;  typedef IDirect3DRMAnimationSet2* LPDIRECT3DRMANIMATIONSET2;
struct IDirect3DRMUserVisual;     typedef IDirect3DRMUserVisual* LPDIRECT3DRMUSERVISUAL;
struct IDirect3DRMShadow;         typedef IDirect3DRMShadow* LPDIRECT3DRMSHADOW;
struct IDirect3DRMShadow2;        typedef IDirect3DRMShadow2* LPDIRECT3DRMSHADOW2;
struct IDirect3DRMInterpolator;   typedef IDirect3DRMInterpolator* LPDIRECT3DRMINTERPOLATOR;
struct IDirect3DRMClippedVisual;  typedef IDirect3DRMClippedVisual* LPDIRECT3DRMCLIPPEDVISUAL;
struct IDirect3DRMArray;          typedef IDirect3DRMArray* LPDIRECT3DRMARRAY;
struct IDirect3DRMObjectArray;    typedef IDirect3DRMObjectArray* LPDIRECT3DRMOBJECTARRAY;
struct IDirect3DRMDeviceArray;    typedef IDirect3DRMDeviceArray* LPDIRECT3DRMDEVICEARRAY;
struct IDirect3DRMViewportArray;  typedef IDirect3DRMViewportArray* LPDIRECT3DRMVIEWPORTARRAY;
struct IDirect3DRMFrameArray;     typedef IDirect3DRMFrameArray* LPDIRECT3DRMFRAMEARRAY;
struct IDirect3DRMVisualArray;    typedef IDirect3DRMVisualArray* LPDIRECT3DRMVISUALARRAY;
struct IDirect3DRMLightArray;     typedef IDirect3DRMLightArray* LPDIRECT3DRMLIGHTARRAY;
struct IDirect3DRMFaceArray;      typedef IDirect3DRMFaceArray* LPDIRECT3DRMFACEARRAY;
struct IDirect3DRMAnimationArray; typedef IDirect3DRMAnimationArray* LPDIRECT3DRMANIMATIONARRAY;
struct IDirect3DRMPickedArray;    typedef IDirect3DRMPickedArray* LPDIRECT3DRMPICKEDARRAY;
struct IDirect3DRMPicked2Array;   typedef IDirect3DRMPicked2Array* LPDIRECT3DRMPICKED2ARRAY;

// Callbacks (explicitly __cdecl on Windows, matching d3drmobj.h)
#if defined(_WIN32)
#  define D3DRM_CB __cdecl
#else
#  define D3DRM_CB
#endif

typedef void (D3DRM_CB *D3DRMOBJECTCALLBACK)(LPDIRECT3DRMOBJECT obj, LPVOID arg);
typedef void (D3DRM_CB *D3DRMFRAMEMOVECALLBACK)(LPDIRECT3DRMFRAME obj, LPVOID arg, D3DVALUE delta);
typedef void (D3DRM_CB *D3DRMFRAME3MOVECALLBACK)(LPDIRECT3DRMFRAME3 obj, LPVOID arg, D3DVALUE delta);
typedef void (D3DRM_CB *D3DRMUPDATECALLBACK)(LPDIRECT3DRMDEVICE obj, LPVOID arg, int, LPD3DRECT);
typedef void (D3DRM_CB *D3DRMDEVICE3UPDATECALLBACK)(LPDIRECT3DRMDEVICE3 obj, LPVOID arg, int, LPD3DRECT);
typedef int  (D3DRM_CB *D3DRMUSERVISUALCALLBACK)(LPDIRECT3DRMUSERVISUAL obj, LPVOID arg, D3DRMUSERVISUALREASON reason, LPDIRECT3DRMDEVICE dev, LPDIRECT3DRMVIEWPORT view);
typedef HRESULT (D3DRM_CB *D3DRMLOADTEXTURECALLBACK)(char* tex_name, void* arg, LPDIRECT3DRMTEXTURE*);
typedef HRESULT (D3DRM_CB *D3DRMLOADTEXTURE3CALLBACK)(char* tex_name, void* arg, LPDIRECT3DRMTEXTURE3*);
typedef void (D3DRM_CB *D3DRMLOADCALLBACK)(LPDIRECT3DRMOBJECT object, REFIID objectguid, LPVOID arg);
typedef HRESULT (D3DRM_CB *D3DRMDOWNSAMPLECALLBACK)(LPDIRECT3DRMTEXTURE3, LPVOID, LPDIRECTDRAWSURFACE, LPDIRECTDRAWSURFACE);
typedef HRESULT (D3DRM_CB *D3DRMVALIDATIONCALLBACK)(LPDIRECT3DRMTEXTURE3, LPVOID, DWORD, DWORD, LPRECT);

// =============================================================================
// Exact COM Vtable Declarations (slot-for-slot matching Microsoft D3DRM)
// =============================================================================

struct D3DRM_NOVTABLE IDirect3DRMObject : public IUnknown {
    STDMETHOD(Clone)(LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppvObj) PURE;
    STDMETHOD(AddDestroyCallback)(D3DRMOBJECTCALLBACK, LPVOID argument) PURE;
    STDMETHOD(DeleteDestroyCallback)(D3DRMOBJECTCALLBACK, LPVOID argument) PURE;
    STDMETHOD(SetAppData)(DWORD_PTR data) PURE;
    STDMETHOD_(DWORD_PTR, GetAppData)() PURE;
    STDMETHOD(SetName)(LPCSTR) PURE;
    STDMETHOD(GetName)(LPDWORD lpdwSize, LPSTR lpName) PURE;
    STDMETHOD(GetClassName)(LPDWORD lpdwSize, LPSTR lpName) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMObject2 : public IUnknown {
    STDMETHOD(AddDestroyCallback)(D3DRMOBJECTCALLBACK lpFunc, LPVOID pvArg) PURE;
    STDMETHOD(Clone)(LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppvObj) PURE;
    STDMETHOD(DeleteDestroyCallback)(D3DRMOBJECTCALLBACK lpFunc, LPVOID pvArg) PURE;
    STDMETHOD(GetClientData)(DWORD dwID, LPVOID* lplpvData) PURE;
    STDMETHOD(GetDirect3DRM)(LPDIRECT3DRM* lplpDirect3DRM) PURE;
    STDMETHOD(GetName)(LPDWORD lpdwSize, LPSTR lpName) PURE;
    STDMETHOD(SetClientData)(DWORD dwID, LPVOID lpvData, DWORD dwFlags) PURE;
    STDMETHOD(SetName)(LPCSTR lpName) PURE;
    STDMETHOD(GetAge)(DWORD dwFlags, LPDWORD pdwAge) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMVisual : public IDirect3DRMObject {};

struct D3DRM_NOVTABLE IDirect3DRM : public IUnknown {
    STDMETHOD(CreateObject)(REFCLSID rclsid, LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppv) PURE;
    STDMETHOD(CreateFrame)(LPDIRECT3DRMFRAME, LPDIRECT3DRMFRAME*) PURE;
    STDMETHOD(CreateMesh)(LPDIRECT3DRMMESH*) PURE;
    STDMETHOD(CreateMeshBuilder)(LPDIRECT3DRMMESHBUILDER*) PURE;
    STDMETHOD(CreateFace)(LPDIRECT3DRMFACE*) PURE;
    STDMETHOD(CreateAnimation)(LPDIRECT3DRMANIMATION*) PURE;
    STDMETHOD(CreateAnimationSet)(LPDIRECT3DRMANIMATIONSET*) PURE;
    STDMETHOD(CreateTexture)(LPD3DRMIMAGE, LPDIRECT3DRMTEXTURE*) PURE;
    STDMETHOD(CreateLight)(D3DRMLIGHTTYPE, D3DCOLOR, LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(CreateLightRGB)(D3DRMLIGHTTYPE, D3DVALUE, D3DVALUE, D3DVALUE, LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(CreateMaterial)(D3DVALUE, LPDIRECT3DRMMATERIAL*) PURE;
    STDMETHOD(CreateDevice)(DWORD, DWORD, LPDIRECT3DRMDEVICE*) PURE;
    STDMETHOD(CreateDeviceFromSurface)(LPGUID lpGUID, LPDIRECTDRAW lpDD, LPDIRECTDRAWSURFACE lpDDSBack, LPDIRECT3DRMDEVICE*) PURE;
    STDMETHOD(CreateDeviceFromD3D)(LPDIRECT3D lpD3D, LPDIRECT3DDEVICE lpD3DDev, LPDIRECT3DRMDEVICE*) PURE;
    STDMETHOD(CreateDeviceFromClipper)(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID lpGUID, int width, int height, LPDIRECT3DRMDEVICE*) PURE;
    STDMETHOD(CreateTextureFromSurface)(LPDIRECTDRAWSURFACE lpDDS, LPDIRECT3DRMTEXTURE*) PURE;
    STDMETHOD(CreateShadow)(LPDIRECT3DRMVISUAL, LPDIRECT3DRMLIGHT, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMVISUAL*) PURE;
    STDMETHOD(CreateViewport)(LPDIRECT3DRMDEVICE, LPDIRECT3DRMFRAME, DWORD, DWORD, DWORD, DWORD, LPDIRECT3DRMVIEWPORT*) PURE;
    STDMETHOD(CreateWrap)(D3DRMWRAPTYPE, LPDIRECT3DRMFRAME, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP*) PURE;
    STDMETHOD(CreateUserVisual)(D3DRMUSERVISUALCALLBACK, LPVOID lPArg, LPDIRECT3DRMUSERVISUAL*) PURE;
    STDMETHOD(LoadTexture)(const char*, LPDIRECT3DRMTEXTURE*) PURE;
    STDMETHOD(LoadTextureFromResource)(HRSRC rs, LPDIRECT3DRMTEXTURE*) PURE;
    STDMETHOD(SetSearchPath)(LPCSTR) PURE;
    STDMETHOD(AddSearchPath)(LPCSTR) PURE;
    STDMETHOD(GetSearchPath)(DWORD* size_return, LPSTR path_return) PURE;
    STDMETHOD(SetDefaultTextureColors)(DWORD) PURE;
    STDMETHOD(SetDefaultTextureShades)(DWORD) PURE;
    STDMETHOD(GetDevices)(LPDIRECT3DRMDEVICEARRAY*) PURE;
    STDMETHOD(GetNamedObject)(const char*, LPDIRECT3DRMOBJECT*) PURE;
    STDMETHOD(EnumerateObjects)(D3DRMOBJECTCALLBACK, LPVOID) PURE;
    STDMETHOD(Load)(LPVOID, LPVOID, LPIID*, DWORD, D3DRMLOADOPTIONS, D3DRMLOADCALLBACK, LPVOID, D3DRMLOADTEXTURECALLBACK, LPVOID, LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(Tick)(D3DVALUE) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRM2 : public IUnknown {
    STDMETHOD(CreateObject)(REFCLSID rclsid, LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppv) PURE;
    STDMETHOD(CreateFrame)(LPDIRECT3DRMFRAME, LPDIRECT3DRMFRAME2*) PURE;
    STDMETHOD(CreateMesh)(LPDIRECT3DRMMESH*) PURE;
    STDMETHOD(CreateMeshBuilder)(LPDIRECT3DRMMESHBUILDER2*) PURE;
    STDMETHOD(CreateFace)(LPDIRECT3DRMFACE*) PURE;
    STDMETHOD(CreateAnimation)(LPDIRECT3DRMANIMATION*) PURE;
    STDMETHOD(CreateAnimationSet)(LPDIRECT3DRMANIMATIONSET*) PURE;
    STDMETHOD(CreateTexture)(LPD3DRMIMAGE, LPDIRECT3DRMTEXTURE2*) PURE;
    STDMETHOD(CreateLight)(D3DRMLIGHTTYPE, D3DCOLOR, LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(CreateLightRGB)(D3DRMLIGHTTYPE, D3DVALUE, D3DVALUE, D3DVALUE, LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(CreateMaterial)(D3DVALUE, LPDIRECT3DRMMATERIAL*) PURE;
    STDMETHOD(CreateDevice)(DWORD, DWORD, LPDIRECT3DRMDEVICE2*) PURE;
    STDMETHOD(CreateDeviceFromSurface)(LPGUID lpGUID, LPDIRECTDRAW lpDD, LPDIRECTDRAWSURFACE lpDDSBack, LPDIRECT3DRMDEVICE2*) PURE;
    STDMETHOD(CreateDeviceFromD3D)(LPDIRECT3D2 lpD3D, LPDIRECT3DDEVICE2 lpD3DDev, LPDIRECT3DRMDEVICE2*) PURE;
    STDMETHOD(CreateDeviceFromClipper)(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID lpGUID, int width, int height, LPDIRECT3DRMDEVICE2*) PURE;
    STDMETHOD(CreateTextureFromSurface)(LPDIRECTDRAWSURFACE lpDDS, LPDIRECT3DRMTEXTURE2*) PURE;
    STDMETHOD(CreateShadow)(LPDIRECT3DRMVISUAL, LPDIRECT3DRMLIGHT, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMVISUAL*) PURE;
    STDMETHOD(CreateViewport)(LPDIRECT3DRMDEVICE, LPDIRECT3DRMFRAME, DWORD, DWORD, DWORD, DWORD, LPDIRECT3DRMVIEWPORT*) PURE;
    STDMETHOD(CreateWrap)(D3DRMWRAPTYPE, LPDIRECT3DRMFRAME, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP*) PURE;
    STDMETHOD(CreateUserVisual)(D3DRMUSERVISUALCALLBACK, LPVOID lPArg, LPDIRECT3DRMUSERVISUAL*) PURE;
    STDMETHOD(LoadTexture)(const char*, LPDIRECT3DRMTEXTURE2*) PURE;
    STDMETHOD(LoadTextureFromResource)(HMODULE hModule, LPCTSTR strName, LPCTSTR strType, LPDIRECT3DRMTEXTURE2*) PURE;
    STDMETHOD(SetSearchPath)(LPCSTR) PURE;
    STDMETHOD(AddSearchPath)(LPCSTR) PURE;
    STDMETHOD(GetSearchPath)(DWORD* size_return, LPSTR path_return) PURE;
    STDMETHOD(SetDefaultTextureColors)(DWORD) PURE;
    STDMETHOD(SetDefaultTextureShades)(DWORD) PURE;
    STDMETHOD(GetDevices)(LPDIRECT3DRMDEVICEARRAY*) PURE;
    STDMETHOD(GetNamedObject)(const char*, LPDIRECT3DRMOBJECT*) PURE;
    STDMETHOD(EnumerateObjects)(D3DRMOBJECTCALLBACK, LPVOID) PURE;
    STDMETHOD(Load)(LPVOID, LPVOID, LPIID*, DWORD, D3DRMLOADOPTIONS, D3DRMLOADCALLBACK, LPVOID, D3DRMLOADTEXTURECALLBACK, LPVOID, LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(Tick)(D3DVALUE) PURE;
    STDMETHOD(CreateProgressiveMesh)(LPDIRECT3DRMPROGRESSIVEMESH*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRM3 : public IUnknown {
    STDMETHOD(CreateObject)(REFCLSID rclsid, LPUNKNOWN pUnkOuter, REFIID riid, LPVOID* ppv) PURE;
    STDMETHOD(CreateFrame)(LPDIRECT3DRMFRAME3, LPDIRECT3DRMFRAME3*) PURE;
    STDMETHOD(CreateMesh)(LPDIRECT3DRMMESH*) PURE;
    STDMETHOD(CreateMeshBuilder)(LPDIRECT3DRMMESHBUILDER3*) PURE;
    STDMETHOD(CreateFace)(LPDIRECT3DRMFACE2*) PURE;
    STDMETHOD(CreateAnimation)(LPDIRECT3DRMANIMATION2*) PURE;
    STDMETHOD(CreateAnimationSet)(LPDIRECT3DRMANIMATIONSET2*) PURE;
    STDMETHOD(CreateTexture)(LPD3DRMIMAGE, LPDIRECT3DRMTEXTURE3*) PURE;
    STDMETHOD(CreateLight)(D3DRMLIGHTTYPE, D3DCOLOR, LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(CreateLightRGB)(D3DRMLIGHTTYPE, D3DVALUE, D3DVALUE, D3DVALUE, LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(CreateMaterial)(D3DVALUE, LPDIRECT3DRMMATERIAL2*) PURE;
    STDMETHOD(CreateDevice)(DWORD, DWORD, LPDIRECT3DRMDEVICE3*) PURE;
    STDMETHOD(CreateDeviceFromSurface)(LPGUID lpGUID, LPDIRECTDRAW lpDD, LPDIRECTDRAWSURFACE lpDDSBack, DWORD dwFlags, LPDIRECT3DRMDEVICE3*) PURE;
    STDMETHOD(CreateDeviceFromD3D)(LPDIRECT3D2 lpD3D, LPDIRECT3DDEVICE2 lpD3DDev, LPDIRECT3DRMDEVICE3*) PURE;
    STDMETHOD(CreateDeviceFromClipper)(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID lpGUID, int width, int height, LPDIRECT3DRMDEVICE3*) PURE;
    STDMETHOD(CreateTextureFromSurface)(LPDIRECTDRAWSURFACE lpDDS, LPDIRECT3DRMTEXTURE3*) PURE;
    STDMETHOD(CreateShadow)(LPUNKNOWN, LPDIRECT3DRMLIGHT, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, LPDIRECT3DRMSHADOW2*) PURE;
    STDMETHOD(CreateViewport)(LPDIRECT3DRMDEVICE3, LPDIRECT3DRMFRAME3, DWORD, DWORD, DWORD, DWORD, LPDIRECT3DRMVIEWPORT2*) PURE;
    STDMETHOD(CreateWrap)(D3DRMWRAPTYPE, LPDIRECT3DRMFRAME3, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv, LPDIRECT3DRMWRAP*) PURE;
    STDMETHOD(CreateUserVisual)(D3DRMUSERVISUALCALLBACK, LPVOID lPArg, LPDIRECT3DRMUSERVISUAL*) PURE;
    STDMETHOD(LoadTexture)(const char*, LPDIRECT3DRMTEXTURE3*) PURE;
    STDMETHOD(LoadTextureFromResource)(HMODULE hModule, LPCTSTR strName, LPCTSTR strType, LPDIRECT3DRMTEXTURE3*) PURE;
    STDMETHOD(SetSearchPath)(LPCSTR) PURE;
    STDMETHOD(AddSearchPath)(LPCSTR) PURE;
    STDMETHOD(GetSearchPath)(DWORD* size_return, LPSTR path_return) PURE;
    STDMETHOD(SetDefaultTextureColors)(DWORD) PURE;
    STDMETHOD(SetDefaultTextureShades)(DWORD) PURE;
    STDMETHOD(GetDevices)(LPDIRECT3DRMDEVICEARRAY*) PURE;
    STDMETHOD(GetNamedObject)(const char*, LPDIRECT3DRMOBJECT*) PURE;
    STDMETHOD(EnumerateObjects)(D3DRMOBJECTCALLBACK, LPVOID) PURE;
    STDMETHOD(Load)(LPVOID, LPVOID, LPIID*, DWORD, D3DRMLOADOPTIONS, D3DRMLOADCALLBACK, LPVOID, D3DRMLOADTEXTURE3CALLBACK, LPVOID, LPDIRECT3DRMFRAME3) PURE;
    STDMETHOD(Tick)(D3DVALUE) PURE;
    STDMETHOD(CreateProgressiveMesh)(LPDIRECT3DRMPROGRESSIVEMESH*) PURE;
    STDMETHOD(RegisterClient)(REFGUID rguid, LPDWORD lpdwID) PURE;
    STDMETHOD(UnregisterClient)(REFGUID rguid) PURE;
    STDMETHOD(CreateClippedVisual)(LPDIRECT3DRMVISUAL, LPDIRECT3DRMCLIPPEDVISUAL*) PURE;
    STDMETHOD(SetOptions)(DWORD) PURE;
    STDMETHOD(GetOptions)(LPDWORD) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMDevice : public IDirect3DRMObject {
    STDMETHOD(Init)(ULONG width, ULONG height) PURE;
    STDMETHOD(InitFromD3D)(LPDIRECT3D lpD3D, LPDIRECT3DDEVICE lpD3DDev) PURE;
    STDMETHOD(InitFromClipper)(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID lpGUID, int width, int height) PURE;
    STDMETHOD(Update)() PURE;
    STDMETHOD(AddUpdateCallback)(D3DRMUPDATECALLBACK, LPVOID arg) PURE;
    STDMETHOD(DeleteUpdateCallback)(D3DRMUPDATECALLBACK, LPVOID arg) PURE;
    STDMETHOD(SetBufferCount)(DWORD) PURE;
    STDMETHOD_(DWORD, GetBufferCount)() PURE;
    STDMETHOD(SetDither)(BOOL) PURE;
    STDMETHOD(SetShades)(DWORD) PURE;
    STDMETHOD(SetQuality)(D3DRMRENDERQUALITY) PURE;
    STDMETHOD(SetTextureQuality)(D3DRMTEXTUREQUALITY) PURE;
    STDMETHOD(GetViewports)(LPDIRECT3DRMVIEWPORTARRAY* return_views) PURE;
    STDMETHOD_(BOOL, GetDither)() PURE;
    STDMETHOD_(DWORD, GetShades)() PURE;
    STDMETHOD_(DWORD, GetHeight)() PURE;
    STDMETHOD_(DWORD, GetWidth)() PURE;
    STDMETHOD_(DWORD, GetTrianglesDrawn)() PURE;
    STDMETHOD_(DWORD, GetWireframeOptions)() PURE;
    STDMETHOD_(D3DRMRENDERQUALITY, GetQuality)() PURE;
    STDMETHOD_(D3DCOLORMODEL, GetColorModel)() PURE;
    STDMETHOD_(D3DRMTEXTUREQUALITY, GetTextureQuality)() PURE;
    STDMETHOD(GetDirect3DDevice)(LPDIRECT3DDEVICE*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMDevice2 : public IDirect3DRMDevice {
    STDMETHOD(InitFromD3D2)(LPDIRECT3D2 lpD3D, LPDIRECT3DDEVICE2 lpD3DDev) PURE;
    STDMETHOD(InitFromSurface)(LPGUID lpGUID, LPDIRECTDRAW lpDD, LPDIRECTDRAWSURFACE lpDDSBack) PURE;
    STDMETHOD(SetRenderMode)(DWORD dwFlags) PURE;
    STDMETHOD_(DWORD, GetRenderMode)() PURE;
    STDMETHOD(GetDirect3DDevice2)(LPDIRECT3DDEVICE2*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMDevice3 : public IDirect3DRMObject {
    STDMETHOD(Init)(ULONG width, ULONG height) PURE;
    STDMETHOD(InitFromD3D)(LPDIRECT3D lpD3D, LPDIRECT3DDEVICE lpD3DDev) PURE;
    STDMETHOD(InitFromClipper)(LPDIRECTDRAWCLIPPER lpDDClipper, LPGUID lpGUID, int width, int height) PURE;
    STDMETHOD(Update)() PURE;
    STDMETHOD(AddUpdateCallback)(D3DRMDEVICE3UPDATECALLBACK, LPVOID arg) PURE;
    STDMETHOD(DeleteUpdateCallback)(D3DRMDEVICE3UPDATECALLBACK, LPVOID arg) PURE;
    STDMETHOD(SetBufferCount)(DWORD) PURE;
    STDMETHOD_(DWORD, GetBufferCount)() PURE;
    STDMETHOD(SetDither)(BOOL) PURE;
    STDMETHOD(SetShades)(DWORD) PURE;
    STDMETHOD(SetQuality)(D3DRMRENDERQUALITY) PURE;
    STDMETHOD(SetTextureQuality)(D3DRMTEXTUREQUALITY) PURE;
    STDMETHOD(GetViewports)(LPDIRECT3DRMVIEWPORTARRAY* return_views) PURE;
    STDMETHOD_(BOOL, GetDither)() PURE;
    STDMETHOD_(DWORD, GetShades)() PURE;
    STDMETHOD_(DWORD, GetHeight)() PURE;
    STDMETHOD_(DWORD, GetWidth)() PURE;
    STDMETHOD_(DWORD, GetTrianglesDrawn)() PURE;
    STDMETHOD_(DWORD, GetWireframeOptions)() PURE;
    STDMETHOD_(D3DRMRENDERQUALITY, GetQuality)() PURE;
    STDMETHOD_(D3DCOLORMODEL, GetColorModel)() PURE;
    STDMETHOD_(D3DRMTEXTUREQUALITY, GetTextureQuality)() PURE;
    STDMETHOD(GetDirect3DDevice)(LPDIRECT3DDEVICE*) PURE;
    STDMETHOD(InitFromD3D2)(LPDIRECT3D2 lpD3D, LPDIRECT3DDEVICE2 lpD3DDev) PURE;
    STDMETHOD(InitFromSurface)(LPGUID lpGUID, LPDIRECTDRAW lpDD, LPDIRECTDRAWSURFACE lpDDSBack, DWORD dwFlags) PURE;
    STDMETHOD(SetRenderMode)(DWORD dwFlags) PURE;
    STDMETHOD_(DWORD, GetRenderMode)() PURE;
    STDMETHOD(GetDirect3DDevice2)(LPDIRECT3DDEVICE2*) PURE;
    STDMETHOD(FindPreferredTextureFormat)(DWORD dwBitDepths, DWORD dwFlags, LPDDPIXELFORMAT lpDDPF) PURE;
    STDMETHOD(RenderStateChange)(D3DRENDERSTATETYPE drsType, DWORD dwVal, DWORD dwFlags) PURE;
    STDMETHOD(LightStateChange)(D3DLIGHTSTATETYPE drsType, DWORD dwVal, DWORD dwFlags) PURE;
    STDMETHOD(GetStateChangeOptions)(DWORD dwStateClass, DWORD dwStateNum, LPDWORD pdwFlags) PURE;
    STDMETHOD(SetStateChangeOptions)(DWORD dwStateClass, DWORD dwStateNum, DWORD dwFlags) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMWinDevice : public IDirect3DRMObject {
    STDMETHOD(HandlePaint)(HDC hdc) PURE;
    STDMETHOD(HandleActivate)(WORD wparam) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMViewport : public IDirect3DRMObject {
    STDMETHOD(Init)(LPDIRECT3DRMDEVICE dev, LPDIRECT3DRMFRAME camera, DWORD xpos, DWORD ypos, DWORD width, DWORD height) PURE;
    STDMETHOD(Clear)() PURE;
    STDMETHOD(Render)(LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(SetFront)(D3DVALUE) PURE;
    STDMETHOD(SetBack)(D3DVALUE) PURE;
    STDMETHOD(SetField)(D3DVALUE) PURE;
    STDMETHOD(SetUniformScaling)(BOOL) PURE;
    STDMETHOD(SetCamera)(LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(SetProjection)(D3DRMPROJECTIONTYPE) PURE;
    STDMETHOD(Transform)(D3DRMVECTOR4D* d, D3DVECTOR* s) PURE;
    STDMETHOD(InverseTransform)(D3DVECTOR* d, D3DRMVECTOR4D* s) PURE;
    STDMETHOD(Configure)(LONG x, LONG y, DWORD width, DWORD height) PURE;
    STDMETHOD(ForceUpdate)(DWORD x1, DWORD y1, DWORD x2, DWORD y2) PURE;
    STDMETHOD(SetPlane)(D3DVALUE left, D3DVALUE right, D3DVALUE bottom, D3DVALUE top) PURE;
    STDMETHOD(GetCamera)(LPDIRECT3DRMFRAME*) PURE;
    STDMETHOD(GetDevice)(LPDIRECT3DRMDEVICE*) PURE;
    STDMETHOD(GetPlane)(D3DVALUE* left, D3DVALUE* right, D3DVALUE* bottom, D3DVALUE* top) PURE;
    STDMETHOD(Pick)(LONG x, LONG y, LPDIRECT3DRMPICKEDARRAY* return_visuals) PURE;
    STDMETHOD_(BOOL, GetUniformScaling)() PURE;
    STDMETHOD_(LONG, GetX)() PURE;
    STDMETHOD_(LONG, GetY)() PURE;
    STDMETHOD_(DWORD, GetWidth)() PURE;
    STDMETHOD_(DWORD, GetHeight)() PURE;
    STDMETHOD_(D3DVALUE, GetField)() PURE;
    STDMETHOD_(D3DVALUE, GetBack)() PURE;
    STDMETHOD_(D3DVALUE, GetFront)() PURE;
    STDMETHOD_(D3DRMPROJECTIONTYPE, GetProjection)() PURE;
    STDMETHOD(GetDirect3DViewport)(LPDIRECT3DVIEWPORT*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMViewport2 : public IDirect3DRMObject {
    STDMETHOD(Init)(LPDIRECT3DRMDEVICE3 dev, LPDIRECT3DRMFRAME3 camera, DWORD xpos, DWORD ypos, DWORD width, DWORD height) PURE;
    STDMETHOD(Clear)(DWORD dwFlags) PURE;
    STDMETHOD(Render)(LPDIRECT3DRMFRAME3) PURE;
    STDMETHOD(SetFront)(D3DVALUE) PURE;
    STDMETHOD(SetBack)(D3DVALUE) PURE;
    STDMETHOD(SetField)(D3DVALUE) PURE;
    STDMETHOD(SetUniformScaling)(BOOL) PURE;
    STDMETHOD(SetCamera)(LPDIRECT3DRMFRAME3) PURE;
    STDMETHOD(SetProjection)(D3DRMPROJECTIONTYPE) PURE;
    STDMETHOD(Transform)(D3DRMVECTOR4D* d, D3DVECTOR* s) PURE;
    STDMETHOD(InverseTransform)(D3DVECTOR* d, D3DRMVECTOR4D* s) PURE;
    STDMETHOD(Configure)(LONG x, LONG y, DWORD width, DWORD height) PURE;
    STDMETHOD(ForceUpdate)(DWORD x1, DWORD y1, DWORD x2, DWORD y2) PURE;
    STDMETHOD(SetPlane)(D3DVALUE left, D3DVALUE right, D3DVALUE bottom, D3DVALUE top) PURE;
    STDMETHOD(GetCamera)(LPDIRECT3DRMFRAME3*) PURE;
    STDMETHOD(GetDevice)(LPDIRECT3DRMDEVICE3*) PURE;
    STDMETHOD(GetPlane)(D3DVALUE* left, D3DVALUE* right, D3DVALUE* bottom, D3DVALUE* top) PURE;
    STDMETHOD(Pick)(LONG x, LONG y, LPDIRECT3DRMPICKEDARRAY* return_visuals) PURE;
    STDMETHOD_(BOOL, GetUniformScaling)() PURE;
    STDMETHOD_(LONG, GetX)() PURE;
    STDMETHOD_(LONG, GetY)() PURE;
    STDMETHOD_(DWORD, GetWidth)() PURE;
    STDMETHOD_(DWORD, GetHeight)() PURE;
    STDMETHOD_(D3DVALUE, GetField)() PURE;
    STDMETHOD_(D3DVALUE, GetBack)() PURE;
    STDMETHOD_(D3DVALUE, GetFront)() PURE;
    STDMETHOD_(D3DRMPROJECTIONTYPE, GetProjection)() PURE;
    STDMETHOD(GetDirect3DViewport)(LPDIRECT3DVIEWPORT*) PURE;
    STDMETHOD(TransformVectors)(DWORD dwNumVectors, LPD3DRMVECTOR4D lpDstVectors, LPD3DVECTOR lpSrcVectors) PURE;
    STDMETHOD(InverseTransformVectors)(DWORD dwNumVectors, LPD3DVECTOR lpDstVectors, LPD3DRMVECTOR4D lpSrcVectors) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFrame : public IDirect3DRMVisual {
    STDMETHOD(AddChild)(LPDIRECT3DRMFRAME child) PURE;
    STDMETHOD(AddLight)(LPDIRECT3DRMLIGHT) PURE;
    STDMETHOD(AddMoveCallback)(D3DRMFRAMEMOVECALLBACK, VOID* arg) PURE;
    STDMETHOD(AddTransform)(D3DRMCOMBINETYPE, D3DRMMATRIX4D) PURE;
    STDMETHOD(AddTranslation)(D3DRMCOMBINETYPE, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(AddScale)(D3DRMCOMBINETYPE, D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) PURE;
    STDMETHOD(AddRotation)(D3DRMCOMBINETYPE, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) PURE;
    STDMETHOD(AddVisual)(LPDIRECT3DRMVISUAL) PURE;
    STDMETHOD(GetChildren)(LPDIRECT3DRMFRAMEARRAY* children) PURE;
    STDMETHOD_(D3DCOLOR, GetColor)() PURE;
    STDMETHOD(GetLights)(LPDIRECT3DRMLIGHTARRAY* lights) PURE;
    STDMETHOD_(D3DRMMATERIALMODE, GetMaterialMode)() PURE;
    STDMETHOD(GetParent)(LPDIRECT3DRMFRAME*) PURE;
    STDMETHOD(GetPosition)(LPDIRECT3DRMFRAME reference, LPD3DVECTOR return_position) PURE;
    STDMETHOD(GetRotation)(LPDIRECT3DRMFRAME reference, LPD3DVECTOR axis, LPD3DVALUE return_theta) PURE;
    STDMETHOD(GetScene)(LPDIRECT3DRMFRAME*) PURE;
    STDMETHOD_(D3DRMSORTMODE, GetSortMode)() PURE;
    STDMETHOD(GetTexture)(LPDIRECT3DRMTEXTURE*) PURE;
    STDMETHOD(GetTransform)(D3DRMMATRIX4D return_matrix) PURE;
    STDMETHOD(GetVelocity)(LPDIRECT3DRMFRAME reference, LPD3DVECTOR return_velocity, BOOL with_rotation) PURE;
    STDMETHOD(GetOrientation)(LPDIRECT3DRMFRAME reference, LPD3DVECTOR dir, LPD3DVECTOR up) PURE;
    STDMETHOD(GetVisuals)(LPDIRECT3DRMVISUALARRAY* visuals) PURE;
    STDMETHOD(GetTextureTopology)(BOOL* wrap_u, BOOL* wrap_v) PURE;
    STDMETHOD(InverseTransform)(D3DVECTOR* d, D3DVECTOR* s) PURE;
    STDMETHOD(Load)(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURECALLBACK, LPVOID lpArg) PURE;
    STDMETHOD(LookAt)(LPDIRECT3DRMFRAME target, LPDIRECT3DRMFRAME reference, D3DRMFRAMECONSTRAINT) PURE;
    STDMETHOD(Move)(D3DVALUE delta) PURE;
    STDMETHOD(DeleteChild)(LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(DeleteLight)(LPDIRECT3DRMLIGHT) PURE;
    STDMETHOD(DeleteMoveCallback)(D3DRMFRAMEMOVECALLBACK, VOID* arg) PURE;
    STDMETHOD(DeleteVisual)(LPDIRECT3DRMVISUAL) PURE;
    STDMETHOD_(D3DCOLOR, GetSceneBackground)() PURE;
    STDMETHOD(GetSceneBackgroundDepth)(LPDIRECTDRAWSURFACE*) PURE;
    STDMETHOD_(D3DCOLOR, GetSceneFogColor)() PURE;
    STDMETHOD_(BOOL, GetSceneFogEnable)() PURE;
    STDMETHOD_(D3DRMFOGMODE, GetSceneFogMode)() PURE;
    STDMETHOD(GetSceneFogParams)(D3DVALUE* return_start, D3DVALUE* return_end, D3DVALUE* return_density) PURE;
    STDMETHOD(SetSceneBackground)(D3DCOLOR) PURE;
    STDMETHOD(SetSceneBackgroundRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(SetSceneBackgroundDepth)(LPDIRECTDRAWSURFACE) PURE;
    STDMETHOD(SetSceneBackgroundImage)(LPDIRECT3DRMTEXTURE) PURE;
    STDMETHOD(SetSceneFogEnable)(BOOL) PURE;
    STDMETHOD(SetSceneFogColor)(D3DCOLOR) PURE;
    STDMETHOD(SetSceneFogMode)(D3DRMFOGMODE) PURE;
    STDMETHOD(SetSceneFogParams)(D3DVALUE start, D3DVALUE end, D3DVALUE density) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD_(D3DRMZBUFFERMODE, GetZbufferMode)() PURE;
    STDMETHOD(SetMaterialMode)(D3DRMMATERIALMODE) PURE;
    STDMETHOD(SetOrientation)(LPDIRECT3DRMFRAME reference, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) PURE;
    STDMETHOD(SetPosition)(LPDIRECT3DRMFRAME reference, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(SetRotation)(LPDIRECT3DRMFRAME reference, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) PURE;
    STDMETHOD(SetSortMode)(D3DRMSORTMODE) PURE;
    STDMETHOD(SetTexture)(LPDIRECT3DRMTEXTURE) PURE;
    STDMETHOD(SetTextureTopology)(BOOL wrap_u, BOOL wrap_v) PURE;
    STDMETHOD(SetVelocity)(LPDIRECT3DRMFRAME reference, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL with_rotation) PURE;
    STDMETHOD(SetZbufferMode)(D3DRMZBUFFERMODE) PURE;
    STDMETHOD(Transform)(D3DVECTOR* d, D3DVECTOR* s) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFrame2 : public IDirect3DRMFrame {
    STDMETHOD(AddMoveCallback2)(D3DRMFRAMEMOVECALLBACK, VOID* arg, DWORD dwFlags) PURE;
    STDMETHOD(GetBox)(LPD3DRMBOX) PURE;
    STDMETHOD_(BOOL, GetBoxEnable)() PURE;
    STDMETHOD(GetAxes)(LPD3DVECTOR dir, LPD3DVECTOR up) PURE;
    STDMETHOD(GetMaterial)(LPDIRECT3DRMMATERIAL*) PURE;
    STDMETHOD_(BOOL, GetInheritAxes)() PURE;
    STDMETHOD(GetHierarchyBox)(LPD3DRMBOX) PURE;
    STDMETHOD(SetBox)(LPD3DRMBOX) PURE;
    STDMETHOD(SetBoxEnable)(BOOL) PURE;
    STDMETHOD(SetAxes)(D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) PURE;
    STDMETHOD(SetInheritAxes)(BOOL inherit_from_parent) PURE;
    STDMETHOD(SetMaterial)(LPDIRECT3DRMMATERIAL) PURE;
    STDMETHOD(SetQuaternion)(LPDIRECT3DRMFRAME reference, D3DRMQUATERNION* q) PURE;
    STDMETHOD(RayPick)(LPDIRECT3DRMFRAME reference, LPD3DRMRAY ray, DWORD dwFlags, LPDIRECT3DRMPICKED2ARRAY* return_visuals) PURE;
    STDMETHOD(Save)(LPCSTR filename, D3DRMXOFFORMAT d3dFormat, D3DRMSAVEOPTIONS d3dSaveFlags) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFrame3 : public IDirect3DRMVisual {
    STDMETHOD(AddChild)(LPDIRECT3DRMFRAME3 child) PURE;
    STDMETHOD(AddLight)(LPDIRECT3DRMLIGHT) PURE;
    STDMETHOD(AddMoveCallback)(D3DRMFRAME3MOVECALLBACK, VOID* arg, DWORD dwFlags) PURE;
    STDMETHOD(AddTransform)(D3DRMCOMBINETYPE, D3DRMMATRIX4D) PURE;
    STDMETHOD(AddTranslation)(D3DRMCOMBINETYPE, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(AddScale)(D3DRMCOMBINETYPE, D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) PURE;
    STDMETHOD(AddRotation)(D3DRMCOMBINETYPE, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) PURE;
    STDMETHOD(AddVisual)(LPUNKNOWN) PURE;
    STDMETHOD(GetChildren)(LPDIRECT3DRMFRAMEARRAY* children) PURE;
    STDMETHOD_(D3DCOLOR, GetColor)() PURE;
    STDMETHOD(GetLights)(LPDIRECT3DRMLIGHTARRAY* lights) PURE;
    STDMETHOD_(D3DRMMATERIALMODE, GetMaterialMode)() PURE;
    STDMETHOD(GetParent)(LPDIRECT3DRMFRAME3*) PURE;
    STDMETHOD(GetPosition)(LPDIRECT3DRMFRAME3 reference, LPD3DVECTOR return_position) PURE;
    STDMETHOD(GetRotation)(LPDIRECT3DRMFRAME3 reference, LPD3DVECTOR axis, LPD3DVALUE return_theta) PURE;
    STDMETHOD(GetScene)(LPDIRECT3DRMFRAME3*) PURE;
    STDMETHOD_(D3DRMSORTMODE, GetSortMode)() PURE;
    STDMETHOD(GetTexture)(LPDIRECT3DRMTEXTURE3*) PURE;
    STDMETHOD(GetTransform)(LPDIRECT3DRMFRAME3 reference, D3DRMMATRIX4D rmMatrix) PURE;
    STDMETHOD(GetVelocity)(LPDIRECT3DRMFRAME3 reference, LPD3DVECTOR return_velocity, BOOL with_rotation) PURE;
    STDMETHOD(GetOrientation)(LPDIRECT3DRMFRAME3 reference, LPD3DVECTOR dir, LPD3DVECTOR up) PURE;
    STDMETHOD(GetVisuals)(LPDWORD lpdwCount, LPUNKNOWN*) PURE;
    STDMETHOD(InverseTransform)(D3DVECTOR* d, D3DVECTOR* s) PURE;
    STDMETHOD(Load)(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURE3CALLBACK, LPVOID lpArg) PURE;
    STDMETHOD(LookAt)(LPDIRECT3DRMFRAME3 target, LPDIRECT3DRMFRAME3 reference, D3DRMFRAMECONSTRAINT) PURE;
    STDMETHOD(Move)(D3DVALUE delta) PURE;
    STDMETHOD(DeleteChild)(LPDIRECT3DRMFRAME3) PURE;
    STDMETHOD(DeleteLight)(LPDIRECT3DRMLIGHT) PURE;
    STDMETHOD(DeleteMoveCallback)(D3DRMFRAME3MOVECALLBACK, VOID* arg) PURE;
    STDMETHOD(DeleteVisual)(LPUNKNOWN) PURE;
    STDMETHOD_(D3DCOLOR, GetSceneBackground)() PURE;
    STDMETHOD(GetSceneBackgroundDepth)(LPDIRECTDRAWSURFACE*) PURE;
    STDMETHOD_(D3DCOLOR, GetSceneFogColor)() PURE;
    STDMETHOD_(BOOL, GetSceneFogEnable)() PURE;
    STDMETHOD_(D3DRMFOGMODE, GetSceneFogMode)() PURE;
    STDMETHOD(GetSceneFogParams)(D3DVALUE* return_start, D3DVALUE* return_end, D3DVALUE* return_density) PURE;
    STDMETHOD(SetSceneBackground)(D3DCOLOR) PURE;
    STDMETHOD(SetSceneBackgroundRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(SetSceneBackgroundDepth)(LPDIRECTDRAWSURFACE) PURE;
    STDMETHOD(SetSceneBackgroundImage)(LPDIRECT3DRMTEXTURE3) PURE;
    STDMETHOD(SetSceneFogEnable)(BOOL) PURE;
    STDMETHOD(SetSceneFogColor)(D3DCOLOR) PURE;
    STDMETHOD(SetSceneFogMode)(D3DRMFOGMODE) PURE;
    STDMETHOD(SetSceneFogParams)(D3DVALUE start, D3DVALUE end, D3DVALUE density) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD_(D3DRMZBUFFERMODE, GetZbufferMode)() PURE;
    STDMETHOD(SetMaterialMode)(D3DRMMATERIALMODE) PURE;
    STDMETHOD(SetOrientation)(LPDIRECT3DRMFRAME3 reference, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) PURE;
    STDMETHOD(SetPosition)(LPDIRECT3DRMFRAME3 reference, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(SetRotation)(LPDIRECT3DRMFRAME3 reference, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta) PURE;
    STDMETHOD(SetSortMode)(D3DRMSORTMODE) PURE;
    STDMETHOD(SetTexture)(LPDIRECT3DRMTEXTURE3) PURE;
    STDMETHOD(SetVelocity)(LPDIRECT3DRMFRAME3 reference, D3DVALUE x, D3DVALUE y, D3DVALUE z, BOOL with_rotation) PURE;
    STDMETHOD(SetZbufferMode)(D3DRMZBUFFERMODE) PURE;
    STDMETHOD(Transform)(D3DVECTOR* d, D3DVECTOR* s) PURE;
    STDMETHOD(GetBox)(LPD3DRMBOX) PURE;
    STDMETHOD_(BOOL, GetBoxEnable)() PURE;
    STDMETHOD(GetAxes)(LPD3DVECTOR dir, LPD3DVECTOR up) PURE;
    STDMETHOD(GetMaterial)(LPDIRECT3DRMMATERIAL2*) PURE;
    STDMETHOD_(BOOL, GetInheritAxes)() PURE;
    STDMETHOD(GetHierarchyBox)(LPD3DRMBOX) PURE;
    STDMETHOD(SetBox)(LPD3DRMBOX) PURE;
    STDMETHOD(SetBoxEnable)(BOOL) PURE;
    STDMETHOD(SetAxes)(D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz) PURE;
    STDMETHOD(SetInheritAxes)(BOOL inherit_from_parent) PURE;
    STDMETHOD(SetMaterial)(LPDIRECT3DRMMATERIAL2) PURE;
    STDMETHOD(SetQuaternion)(LPDIRECT3DRMFRAME3 reference, D3DRMQUATERNION* q) PURE;
    STDMETHOD(RayPick)(LPDIRECT3DRMFRAME3 reference, LPD3DRMRAY ray, DWORD dwFlags, LPDIRECT3DRMPICKED2ARRAY* return_visuals) PURE;
    STDMETHOD(Save)(LPCSTR filename, D3DRMXOFFORMAT d3dFormat, D3DRMSAVEOPTIONS d3dSaveFlags) PURE;
    STDMETHOD(TransformVectors)(LPDIRECT3DRMFRAME3 reference, DWORD dwNumVectors, LPD3DVECTOR lpDstVectors, LPD3DVECTOR lpSrcVectors) PURE;
    STDMETHOD(InverseTransformVectors)(LPDIRECT3DRMFRAME3 reference, DWORD dwNumVectors, LPD3DVECTOR lpDstVectors, LPD3DVECTOR lpSrcVectors) PURE;
    STDMETHOD(SetTraversalOptions)(DWORD dwFlags) PURE;
    STDMETHOD(GetTraversalOptions)(LPDWORD lpdwFlags) PURE;
    STDMETHOD(SetSceneFogMethod)(DWORD dwFlags) PURE;
    STDMETHOD(GetSceneFogMethod)(LPDWORD lpdwFlags) PURE;
    STDMETHOD(SetMaterialOverride)(LPD3DRMMATERIALOVERRIDE) PURE;
    STDMETHOD(GetMaterialOverride)(LPD3DRMMATERIALOVERRIDE) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMMesh : public IDirect3DRMVisual {
    STDMETHOD(Scale)(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) PURE;
    STDMETHOD(Translate)(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) PURE;
    STDMETHOD(GetBox)(D3DRMBOX*) PURE;
    STDMETHOD(AddGroup)(unsigned vCount, unsigned fCount, unsigned vPerFace, unsigned* fData, D3DRMGROUPINDEX* returnId) PURE;
    STDMETHOD(SetVertices)(D3DRMGROUPINDEX id, unsigned index, unsigned count, D3DRMVERTEX* values) PURE;
    STDMETHOD(SetGroupColor)(D3DRMGROUPINDEX id, D3DCOLOR value) PURE;
    STDMETHOD(SetGroupColorRGB)(D3DRMGROUPINDEX id, D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(SetGroupMapping)(D3DRMGROUPINDEX id, D3DRMMAPPING value) PURE;
    STDMETHOD(SetGroupQuality)(D3DRMGROUPINDEX id, D3DRMRENDERQUALITY value) PURE;
    STDMETHOD(SetGroupMaterial)(D3DRMGROUPINDEX id, LPDIRECT3DRMMATERIAL value) PURE;
    STDMETHOD(SetGroupTexture)(D3DRMGROUPINDEX id, LPDIRECT3DRMTEXTURE value) PURE;
    STDMETHOD_(unsigned, GetGroupCount)() PURE;
    STDMETHOD(GetGroup)(D3DRMGROUPINDEX id, unsigned* vCount, unsigned* fCount, unsigned* vPerFace, DWORD* fDataSize, unsigned* fData) PURE;
    STDMETHOD(GetVertices)(D3DRMGROUPINDEX id, DWORD index, DWORD count, D3DRMVERTEX* returnPtr) PURE;
    STDMETHOD_(D3DCOLOR, GetGroupColor)(D3DRMGROUPINDEX id) PURE;
    STDMETHOD_(D3DRMMAPPING, GetGroupMapping)(D3DRMGROUPINDEX id) PURE;
    STDMETHOD_(D3DRMRENDERQUALITY, GetGroupQuality)(D3DRMGROUPINDEX id) PURE;
    STDMETHOD(GetGroupMaterial)(D3DRMGROUPINDEX id, LPDIRECT3DRMMATERIAL* returnPtr) PURE;
    STDMETHOD(GetGroupTexture)(D3DRMGROUPINDEX id, LPDIRECT3DRMTEXTURE* returnPtr) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMProgressiveMesh : public IDirect3DRMVisual {
    STDMETHOD(Load)(LPVOID lpObjLocation, LPVOID lpObjId, D3DRMLOADOPTIONS dloLoadflags, D3DRMLOADTEXTURECALLBACK lpCallback, LPVOID lpArg) PURE;
    STDMETHOD(GetLoadStatus)(LPD3DRMPMESHLOADSTATUS lpStatus) PURE;
    STDMETHOD(SetMinRenderDetail)(D3DVALUE d3dVal) PURE;
    STDMETHOD(Abort)(DWORD dwFlags) PURE;
    STDMETHOD(GetFaceDetail)(LPDWORD lpdwCount) PURE;
    STDMETHOD(GetVertexDetail)(LPDWORD lpdwCount) PURE;
    STDMETHOD(SetFaceDetail)(DWORD dwCount) PURE;
    STDMETHOD(SetVertexDetail)(DWORD dwCount) PURE;
    STDMETHOD(GetFaceDetailRange)(LPDWORD lpdwMin, LPDWORD lpdwMax) PURE;
    STDMETHOD(GetVertexDetailRange)(LPDWORD lpdwMin, LPDWORD lpdwMax) PURE;
    STDMETHOD(GetDetail)(D3DVALUE* lpdvVal) PURE;
    STDMETHOD(SetDetail)(D3DVALUE d3dVal) PURE;
    STDMETHOD(RegisterEvents)(HANDLE hEvent, DWORD dwFlags, DWORD dwReserved) PURE;
    STDMETHOD(CreateMesh)(LPDIRECT3DRMMESH* lplpD3DRMMesh) PURE;
    STDMETHOD(Duplicate)(LPDIRECT3DRMPROGRESSIVEMESH* lplpD3DRMPMesh) PURE;
    STDMETHOD(GetBox)(LPD3DRMBOX lpBBox) PURE;
    STDMETHOD(SetQuality)(D3DRMRENDERQUALITY) PURE;
    STDMETHOD(GetQuality)(LPD3DRMRENDERQUALITY lpdwquality) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMShadow : public IDirect3DRMVisual {
    STDMETHOD(Init)(LPDIRECT3DRMVISUAL visual, LPDIRECT3DRMLIGHT light, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMShadow2 : public IDirect3DRMVisual {
    STDMETHOD(Init)(LPUNKNOWN pUNK, LPDIRECT3DRMLIGHT light, D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz) PURE;
    STDMETHOD(GetVisual)(LPDIRECT3DRMVISUAL*) PURE;
    STDMETHOD(SetVisual)(LPUNKNOWN pUNK, DWORD) PURE;
    STDMETHOD(GetLight)(LPDIRECT3DRMLIGHT*) PURE;
    STDMETHOD(SetLight)(LPDIRECT3DRMLIGHT, DWORD) PURE;
    STDMETHOD(GetPlane)(LPD3DVALUE px, LPD3DVALUE py, LPD3DVALUE pz, LPD3DVALUE nx, LPD3DVALUE ny, LPD3DVALUE nz) PURE;
    STDMETHOD(SetPlane)(D3DVALUE px, D3DVALUE py, D3DVALUE pz, D3DVALUE nx, D3DVALUE ny, D3DVALUE nz, DWORD) PURE;
    STDMETHOD(GetOptions)(LPDWORD) PURE;
    STDMETHOD(SetOptions)(DWORD) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFace : public IDirect3DRMObject {
    STDMETHOD(AddVertex)(D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(AddVertexAndNormalIndexed)(DWORD vertex, DWORD normal) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE, D3DVALUE, D3DVALUE) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetTexture)(LPDIRECT3DRMTEXTURE) PURE;
    STDMETHOD(SetTextureCoordinates)(DWORD vertex, D3DVALUE u, D3DVALUE v) PURE;
    STDMETHOD(SetMaterial)(LPDIRECT3DRMMATERIAL) PURE;
    STDMETHOD(SetTextureTopology)(BOOL wrap_u, BOOL wrap_v) PURE;
    STDMETHOD(GetVertex)(DWORD index, D3DVECTOR* vertex, D3DVECTOR* normal) PURE;
    STDMETHOD(GetVertices)(DWORD* vertex_count, D3DVECTOR* coords, D3DVECTOR* normals) PURE;
    STDMETHOD(GetTextureCoordinates)(DWORD vertex, D3DVALUE* u, D3DVALUE* v) PURE;
    STDMETHOD(GetTextureTopology)(BOOL* wrap_u, BOOL* wrap_v) PURE;
    STDMETHOD(GetNormal)(D3DVECTOR*) PURE;
    STDMETHOD(GetTexture)(LPDIRECT3DRMTEXTURE*) PURE;
    STDMETHOD(GetMaterial)(LPDIRECT3DRMMATERIAL*) PURE;
    STDMETHOD_(int, GetVertexCount)() PURE;
    STDMETHOD_(int, GetVertexIndex)(DWORD which) PURE;
    STDMETHOD_(int, GetTextureCoordinateIndex)(DWORD which) PURE;
    STDMETHOD_(D3DCOLOR, GetColor)() PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFace2 : public IDirect3DRMObject {
    STDMETHOD(AddVertex)(D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(AddVertexAndNormalIndexed)(DWORD vertex, DWORD normal) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE, D3DVALUE, D3DVALUE) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetTexture)(LPDIRECT3DRMTEXTURE3) PURE;
    STDMETHOD(SetTextureCoordinates)(DWORD vertex, D3DVALUE u, D3DVALUE v) PURE;
    STDMETHOD(SetMaterial)(LPDIRECT3DRMMATERIAL2) PURE;
    STDMETHOD(SetTextureTopology)(BOOL wrap_u, BOOL wrap_v) PURE;
    STDMETHOD(GetVertex)(DWORD index, D3DVECTOR* vertex, D3DVECTOR* normal) PURE;
    STDMETHOD(GetVertices)(DWORD* vertex_count, D3DVECTOR* coords, D3DVECTOR* normals) PURE;
    STDMETHOD(GetTextureCoordinates)(DWORD vertex, D3DVALUE* u, D3DVALUE* v) PURE;
    STDMETHOD(GetTextureTopology)(BOOL* wrap_u, BOOL* wrap_v) PURE;
    STDMETHOD(GetNormal)(D3DVECTOR*) PURE;
    STDMETHOD(GetTexture)(LPDIRECT3DRMTEXTURE3*) PURE;
    STDMETHOD(GetMaterial)(LPDIRECT3DRMMATERIAL2*) PURE;
    STDMETHOD_(int, GetVertexCount)() PURE;
    STDMETHOD_(int, GetVertexIndex)(DWORD which) PURE;
    STDMETHOD_(int, GetTextureCoordinateIndex)(DWORD which) PURE;
    STDMETHOD_(D3DCOLOR, GetColor)() PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMMeshBuilder : public IDirect3DRMVisual {
    STDMETHOD(Load)(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURECALLBACK, LPVOID lpArg) PURE;
    STDMETHOD(Save)(const char* filename, D3DRMXOFFORMAT, D3DRMSAVEOPTIONS save) PURE;
    STDMETHOD(Scale)(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) PURE;
    STDMETHOD(Translate)(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) PURE;
    STDMETHOD(SetColorSource)(D3DRMCOLORSOURCE) PURE;
    STDMETHOD(GetBox)(D3DRMBOX*) PURE;
    STDMETHOD(GenerateNormals)() PURE;
    STDMETHOD_(D3DRMCOLORSOURCE, GetColorSource)() PURE;
    STDMETHOD(AddMesh)(LPDIRECT3DRMMESH) PURE;
    STDMETHOD(AddMeshBuilder)(LPDIRECT3DRMMESHBUILDER) PURE;
    STDMETHOD(AddFrame)(LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(AddFace)(LPDIRECT3DRMFACE) PURE;
    STDMETHOD(AddFaces)(DWORD vcount, D3DVECTOR* vertices, DWORD ncount, D3DVECTOR* normals, DWORD* data, LPDIRECT3DRMFACEARRAY*) PURE;
    STDMETHOD(ReserveSpace)(DWORD vertex_Count, DWORD normal_count, DWORD face_count) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetTexture)(LPDIRECT3DRMTEXTURE) PURE;
    STDMETHOD(SetMaterial)(LPDIRECT3DRMMATERIAL) PURE;
    STDMETHOD(SetTextureTopology)(BOOL wrap_u, BOOL wrap_v) PURE;
    STDMETHOD(SetQuality)(D3DRMRENDERQUALITY) PURE;
    STDMETHOD(SetPerspective)(BOOL) PURE;
    STDMETHOD(SetVertex)(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(SetNormal)(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(SetTextureCoordinates)(DWORD index, D3DVALUE u, D3DVALUE v) PURE;
    STDMETHOD(SetVertexColor)(DWORD index, D3DCOLOR) PURE;
    STDMETHOD(SetVertexColorRGB)(DWORD index, D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(GetFaces)(LPDIRECT3DRMFACEARRAY*) PURE;
    STDMETHOD(GetVertices)(DWORD* vcount, D3DVECTOR* vertices, DWORD* ncount, D3DVECTOR* normals, DWORD* face_data_size, DWORD* face_data) PURE;
    STDMETHOD(GetTextureCoordinates)(DWORD index, D3DVALUE* u, D3DVALUE* v) PURE;
    STDMETHOD_(int, AddVertex)(D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD_(int, AddNormal)(D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(CreateFace)(LPDIRECT3DRMFACE*) PURE;
    STDMETHOD_(D3DRMRENDERQUALITY, GetQuality)() PURE;
    STDMETHOD_(BOOL, GetPerspective)() PURE;
    STDMETHOD_(int, GetFaceCount)() PURE;
    STDMETHOD_(int, GetVertexCount)() PURE;
    STDMETHOD_(D3DCOLOR, GetVertexColor)(DWORD index) PURE;
    STDMETHOD(CreateMesh)(LPDIRECT3DRMMESH*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMMeshBuilder2 : public IDirect3DRMMeshBuilder {
    STDMETHOD(GenerateNormals2)(D3DVALUE crease, DWORD dwFlags) PURE;
    STDMETHOD(GetFace)(DWORD index, LPDIRECT3DRMFACE*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMMeshBuilder3 : public IDirect3DRMVisual {
    STDMETHOD(Load)(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURE3CALLBACK, LPVOID lpArg) PURE;
    STDMETHOD(Save)(const char* filename, D3DRMXOFFORMAT, D3DRMSAVEOPTIONS save) PURE;
    STDMETHOD(Scale)(D3DVALUE sx, D3DVALUE sy, D3DVALUE sz) PURE;
    STDMETHOD(Translate)(D3DVALUE tx, D3DVALUE ty, D3DVALUE tz) PURE;
    STDMETHOD(SetColorSource)(D3DRMCOLORSOURCE) PURE;
    STDMETHOD(GetBox)(D3DRMBOX*) PURE;
    STDMETHOD(GenerateNormals)(D3DVALUE crease, DWORD dwFlags) PURE;
    STDMETHOD_(D3DRMCOLORSOURCE, GetColorSource)() PURE;
    STDMETHOD(AddMesh)(LPDIRECT3DRMMESH) PURE;
    STDMETHOD(AddMeshBuilder)(LPDIRECT3DRMMESHBUILDER3, DWORD dwFlags) PURE;
    STDMETHOD(AddFrame)(LPDIRECT3DRMFRAME3) PURE;
    STDMETHOD(AddFace)(LPDIRECT3DRMFACE2) PURE;
    STDMETHOD(AddFaces)(DWORD vcount, D3DVECTOR* vertices, DWORD ncount, D3DVECTOR* normals, DWORD* data, LPDIRECT3DRMFACEARRAY*) PURE;
    STDMETHOD(ReserveSpace)(DWORD vertex_Count, DWORD normal_count, DWORD face_count) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetTexture)(LPDIRECT3DRMTEXTURE3) PURE;
    STDMETHOD(SetMaterial)(LPDIRECT3DRMMATERIAL2) PURE;
    STDMETHOD(SetTextureTopology)(BOOL wrap_u, BOOL wrap_v) PURE;
    STDMETHOD(SetQuality)(D3DRMRENDERQUALITY) PURE;
    STDMETHOD(SetPerspective)(BOOL) PURE;
    STDMETHOD(SetVertex)(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(SetNormal)(DWORD index, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(SetTextureCoordinates)(DWORD index, D3DVALUE u, D3DVALUE v) PURE;
    STDMETHOD(SetVertexColor)(DWORD index, D3DCOLOR) PURE;
    STDMETHOD(SetVertexColorRGB)(DWORD index, D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(GetFaces)(LPDIRECT3DRMFACEARRAY*) PURE;
    STDMETHOD(GetGeometry)(DWORD* vcount, D3DVECTOR* vertices, DWORD* ncount, D3DVECTOR* normals, DWORD* face_data_size, DWORD* face_data) PURE;
    STDMETHOD(GetTextureCoordinates)(DWORD index, D3DVALUE* u, D3DVALUE* v) PURE;
    STDMETHOD_(int, AddVertex)(D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD_(int, AddNormal)(D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(CreateFace)(LPDIRECT3DRMFACE2*) PURE;
    STDMETHOD_(D3DRMRENDERQUALITY, GetQuality)() PURE;
    STDMETHOD_(BOOL, GetPerspective)() PURE;
    STDMETHOD_(int, GetFaceCount)() PURE;
    STDMETHOD_(int, GetVertexCount)() PURE;
    STDMETHOD_(D3DCOLOR, GetVertexColor)(DWORD index) PURE;
    STDMETHOD(CreateMesh)(LPDIRECT3DRMMESH*) PURE;
    STDMETHOD(GetFace)(DWORD index, LPDIRECT3DRMFACE2*) PURE;
    STDMETHOD(GetVertex)(DWORD dwIndex, LPD3DVECTOR lpVector) PURE;
    STDMETHOD(GetNormal)(DWORD dwIndex, LPD3DVECTOR lpVector) PURE;
    STDMETHOD(DeleteVertices)(DWORD dwIndexFirst, DWORD dwCount) PURE;
    STDMETHOD(DeleteNormals)(DWORD dwIndexFirst, DWORD dwCount) PURE;
    STDMETHOD(DeleteFace)(LPDIRECT3DRMFACE2) PURE;
    STDMETHOD(Empty)(DWORD dwFlags) PURE;
    STDMETHOD(Optimize)(DWORD dwFlags) PURE;
    STDMETHOD(AddFacesIndexed)(DWORD dwFlags, DWORD* lpdwvIndices, DWORD* dwIndexFirst, DWORD* dwCount) PURE;
    STDMETHOD(CreateSubMesh)(LPUNKNOWN*) PURE;
    STDMETHOD(GetParentMesh)(DWORD, LPUNKNOWN*) PURE;
    STDMETHOD(GetSubMeshes)(LPDWORD lpdwCount, LPUNKNOWN*) PURE;
    STDMETHOD(DeleteSubMesh)(LPUNKNOWN) PURE;
    STDMETHOD(Enable)(DWORD) PURE;
    STDMETHOD(GetEnable)(DWORD*) PURE;
    STDMETHOD(AddTriangles)(DWORD dwFlags, DWORD dwFormat, DWORD dwVertexCount, LPVOID lpvData) PURE;
    STDMETHOD(SetVertices)(DWORD dwIndexFirst, DWORD dwCount, LPD3DVECTOR) PURE;
    STDMETHOD(GetVertices)(DWORD dwIndexFirst, LPDWORD lpdwCount, LPD3DVECTOR) PURE;
    STDMETHOD(SetNormals)(DWORD dwIndexFirst, DWORD dwCount, LPD3DVECTOR) PURE;
    STDMETHOD(GetNormals)(DWORD dwIndexFirst, LPDWORD lpdwCount, LPD3DVECTOR) PURE;
    STDMETHOD_(int, GetNormalCount)() PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMLight : public IDirect3DRMObject {
    STDMETHOD(SetType)(D3DRMLIGHTTYPE) PURE;
    STDMETHOD(SetColor)(D3DCOLOR) PURE;
    STDMETHOD(SetColorRGB)(D3DVALUE red, D3DVALUE green, D3DVALUE blue) PURE;
    STDMETHOD(SetRange)(D3DVALUE) PURE;
    STDMETHOD(SetUmbra)(D3DVALUE) PURE;
    STDMETHOD(SetPenumbra)(D3DVALUE) PURE;
    STDMETHOD(SetConstantAttenuation)(D3DVALUE) PURE;
    STDMETHOD(SetLinearAttenuation)(D3DVALUE) PURE;
    STDMETHOD(SetQuadraticAttenuation)(D3DVALUE) PURE;
    STDMETHOD_(D3DVALUE, GetRange)() PURE;
    STDMETHOD_(D3DVALUE, GetUmbra)() PURE;
    STDMETHOD_(D3DVALUE, GetPenumbra)() PURE;
    STDMETHOD_(D3DVALUE, GetConstantAttenuation)() PURE;
    STDMETHOD_(D3DVALUE, GetLinearAttenuation)() PURE;
    STDMETHOD_(D3DVALUE, GetQuadraticAttenuation)() PURE;
    STDMETHOD_(D3DCOLOR, GetColor)() PURE;
    STDMETHOD_(D3DRMLIGHTTYPE, GetType)() PURE;
    STDMETHOD(SetEnableFrame)(LPDIRECT3DRMFRAME) PURE;
    STDMETHOD(GetEnableFrame)(LPDIRECT3DRMFRAME*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMTexture : public IDirect3DRMVisual {
    STDMETHOD(InitFromFile)(const char* filename) PURE;
    STDMETHOD(InitFromSurface)(LPDIRECTDRAWSURFACE lpDDS) PURE;
    STDMETHOD(InitFromResource)(HRSRC) PURE;
    STDMETHOD(Changed)(BOOL pixels, BOOL palette) PURE;
    STDMETHOD(SetColors)(DWORD) PURE;
    STDMETHOD(SetShades)(DWORD) PURE;
    STDMETHOD(SetDecalSize)(D3DVALUE width, D3DVALUE height) PURE;
    STDMETHOD(SetDecalOrigin)(LONG x, LONG y) PURE;
    STDMETHOD(SetDecalScale)(DWORD) PURE;
    STDMETHOD(SetDecalTransparency)(BOOL) PURE;
    STDMETHOD(SetDecalTransparentColor)(D3DCOLOR) PURE;
    STDMETHOD(GetDecalSize)(D3DVALUE* width_return, D3DVALUE* height_return) PURE;
    STDMETHOD(GetDecalOrigin)(LONG* x_return, LONG* y_return) PURE;
    STDMETHOD_(D3DRMIMAGE*, GetImage)() PURE;
    STDMETHOD_(DWORD, GetShades)() PURE;
    STDMETHOD_(DWORD, GetColors)() PURE;
    STDMETHOD_(DWORD, GetDecalScale)() PURE;
    STDMETHOD_(BOOL, GetDecalTransparency)() PURE;
    STDMETHOD_(D3DCOLOR, GetDecalTransparentColor)() PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMTexture2 : public IDirect3DRMTexture {
    STDMETHOD(InitFromImage)(LPD3DRMIMAGE) PURE;
    STDMETHOD(InitFromResource2)(HMODULE hModule, LPCTSTR strName, LPCTSTR strType) PURE;
    STDMETHOD(GenerateMIPMap)(DWORD) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMTexture3 : public IDirect3DRMVisual {
    STDMETHOD(InitFromFile)(const char* filename) PURE;
    STDMETHOD(InitFromSurface)(LPDIRECTDRAWSURFACE lpDDS) PURE;
    STDMETHOD(InitFromResource)(HRSRC) PURE;
    STDMETHOD(Changed)(DWORD dwFlags, DWORD dwcRects, LPRECT pRects) PURE;
    STDMETHOD(SetColors)(DWORD) PURE;
    STDMETHOD(SetShades)(DWORD) PURE;
    STDMETHOD(SetDecalSize)(D3DVALUE width, D3DVALUE height) PURE;
    STDMETHOD(SetDecalOrigin)(LONG x, LONG y) PURE;
    STDMETHOD(SetDecalScale)(DWORD) PURE;
    STDMETHOD(SetDecalTransparency)(BOOL) PURE;
    STDMETHOD(SetDecalTransparentColor)(D3DCOLOR) PURE;
    STDMETHOD(GetDecalSize)(D3DVALUE* width_return, D3DVALUE* height_return) PURE;
    STDMETHOD(GetDecalOrigin)(LONG* x_return, LONG* y_return) PURE;
    STDMETHOD_(D3DRMIMAGE*, GetImage)() PURE;
    STDMETHOD_(DWORD, GetShades)() PURE;
    STDMETHOD_(DWORD, GetColors)() PURE;
    STDMETHOD_(DWORD, GetDecalScale)() PURE;
    STDMETHOD_(BOOL, GetDecalTransparency)() PURE;
    STDMETHOD_(D3DCOLOR, GetDecalTransparentColor)() PURE;
    STDMETHOD(InitFromImage)(LPD3DRMIMAGE) PURE;
    STDMETHOD(InitFromResource2)(HMODULE hModule, LPCTSTR strName, LPCTSTR strType) PURE;
    STDMETHOD(GenerateMIPMap)(DWORD) PURE;
    STDMETHOD(GetSurface)(DWORD dwFlags, LPDIRECTDRAWSURFACE* lplpDDS) PURE;
    STDMETHOD(SetCacheOptions)(LONG lImportance, DWORD dwFlags) PURE;
    STDMETHOD(GetCacheOptions)(LPLONG lplImportance, LPDWORD lpdwFlags) PURE;
    STDMETHOD(SetDownsampleCallback)(D3DRMDOWNSAMPLECALLBACK pCallback, LPVOID pArg) PURE;
    STDMETHOD(SetValidationCallback)(D3DRMVALIDATIONCALLBACK pCallback, LPVOID pArg) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMWrap : public IDirect3DRMObject {
    STDMETHOD(Init)(D3DRMWRAPTYPE, LPDIRECT3DRMFRAME ref, D3DVALUE ox, D3DVALUE oy, D3DVALUE oz, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux, D3DVALUE uy, D3DVALUE uz, D3DVALUE ou, D3DVALUE ov, D3DVALUE su, D3DVALUE sv) PURE;
    STDMETHOD(Apply)(LPDIRECT3DRMOBJECT) PURE;
    STDMETHOD(ApplyRelative)(LPDIRECT3DRMFRAME frame, LPDIRECT3DRMOBJECT) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMMaterial : public IDirect3DRMObject {
    STDMETHOD(SetPower)(D3DVALUE power) PURE;
    STDMETHOD(SetSpecular)(D3DVALUE r, D3DVALUE g, D3DVALUE b) PURE;
    STDMETHOD(SetEmissive)(D3DVALUE r, D3DVALUE g, D3DVALUE b) PURE;
    STDMETHOD_(D3DVALUE, GetPower)() PURE;
    STDMETHOD(GetSpecular)(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) PURE;
    STDMETHOD(GetEmissive)(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMMaterial2 : public IDirect3DRMObject {
    STDMETHOD(SetPower)(D3DVALUE power) PURE;
    STDMETHOD(SetSpecular)(D3DVALUE r, D3DVALUE g, D3DVALUE b) PURE;
    STDMETHOD(SetEmissive)(D3DVALUE r, D3DVALUE g, D3DVALUE b) PURE;
    STDMETHOD_(D3DVALUE, GetPower)() PURE;
    STDMETHOD(GetSpecular)(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) PURE;
    STDMETHOD(GetEmissive)(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) PURE;
    STDMETHOD(GetAmbient)(D3DVALUE* r, D3DVALUE* g, D3DVALUE* b) PURE;
    STDMETHOD(SetAmbient)(D3DVALUE r, D3DVALUE g, D3DVALUE b) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMAnimation : public IDirect3DRMObject {
    STDMETHOD(SetOptions)(D3DRMANIMATIONOPTIONS flags) PURE;
    STDMETHOD(AddRotateKey)(D3DVALUE time, D3DRMQUATERNION* q) PURE;
    STDMETHOD(AddPositionKey)(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(AddScaleKey)(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(DeleteKey)(D3DVALUE time) PURE;
    STDMETHOD(SetFrame)(LPDIRECT3DRMFRAME frame) PURE;
    STDMETHOD(SetTime)(D3DVALUE time) PURE;
    STDMETHOD_(D3DRMANIMATIONOPTIONS, GetOptions)() PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMAnimation2 : public IDirect3DRMObject {
    STDMETHOD(SetOptions)(D3DRMANIMATIONOPTIONS flags) PURE;
    STDMETHOD(AddRotateKey)(D3DVALUE time, D3DRMQUATERNION* q) PURE;
    STDMETHOD(AddPositionKey)(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(AddScaleKey)(D3DVALUE time, D3DVALUE x, D3DVALUE y, D3DVALUE z) PURE;
    STDMETHOD(DeleteKey)(D3DVALUE time) PURE;
    STDMETHOD(SetFrame)(LPDIRECT3DRMFRAME3 frame) PURE;
    STDMETHOD(SetTime)(D3DVALUE time) PURE;
    STDMETHOD_(D3DRMANIMATIONOPTIONS, GetOptions)() PURE;
    STDMETHOD(GetFrame)(LPDIRECT3DRMFRAME3* lpD3DFrame) PURE;
    STDMETHOD(DeleteKeyByID)(DWORD dwID) PURE;
    STDMETHOD(AddKey)(LPD3DRMANIMATIONKEY lpKey) PURE;
    STDMETHOD(ModifyKey)(LPD3DRMANIMATIONKEY lpKey) PURE;
    STDMETHOD(GetKeys)(D3DVALUE dvTimeMin, D3DVALUE dvTimeMax, LPDWORD lpdwNumKeys, LPD3DRMANIMATIONKEY lpKey) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMAnimationSet : public IDirect3DRMObject {
    STDMETHOD(AddAnimation)(LPDIRECT3DRMANIMATION aid) PURE;
    STDMETHOD(Load)(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURECALLBACK, LPVOID lpArg, LPDIRECT3DRMFRAME parent) PURE;
    STDMETHOD(DeleteAnimation)(LPDIRECT3DRMANIMATION aid) PURE;
    STDMETHOD(SetTime)(D3DVALUE time) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMAnimationSet2 : public IDirect3DRMObject {
    STDMETHOD(AddAnimation)(LPDIRECT3DRMANIMATION2 aid) PURE;
    STDMETHOD(Load)(LPVOID filename, LPVOID name, D3DRMLOADOPTIONS loadflags, D3DRMLOADTEXTURE3CALLBACK, LPVOID lpArg, LPDIRECT3DRMFRAME3 parent) PURE;
    STDMETHOD(DeleteAnimation)(LPDIRECT3DRMANIMATION2 aid) PURE;
    STDMETHOD(SetTime)(D3DVALUE time) PURE;
    STDMETHOD(GetAnimations)(LPDIRECT3DRMANIMATIONARRAY*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMUserVisual : public IDirect3DRMVisual {
    STDMETHOD(Init)(D3DRMUSERVISUALCALLBACK fn, void* arg) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMArray : public IUnknown {
    STDMETHOD_(DWORD, GetSize)() PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMObjectArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMOBJECT*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMDeviceArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMDEVICE*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFrameArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMFRAME*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMViewportArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMVIEWPORT*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMVisualArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMVISUAL*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMAnimationArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMANIMATION2*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMPickedArray : public IDirect3DRMArray {
    STDMETHOD(GetPick)(DWORD index, LPDIRECT3DRMVISUAL*, LPDIRECT3DRMFRAMEARRAY*, LPD3DRMPICKDESC) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMLightArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMLIGHT*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMFaceArray : public IDirect3DRMArray {
    STDMETHOD(GetElement)(DWORD index, LPDIRECT3DRMFACE*) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMPicked2Array : public IDirect3DRMArray {
    STDMETHOD(GetPick)(DWORD index, LPDIRECT3DRMVISUAL*, LPDIRECT3DRMFRAMEARRAY*, LPD3DRMPICKDESC2) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMInterpolator : public IDirect3DRMObject {
    STDMETHOD(AttachObject)(LPDIRECT3DRMOBJECT) PURE;
    STDMETHOD(GetAttachedObjects)(LPDIRECT3DRMOBJECTARRAY*) PURE;
    STDMETHOD(DetachObject)(LPDIRECT3DRMOBJECT) PURE;
    STDMETHOD(SetIndex)(D3DVALUE) PURE;
    STDMETHOD_(D3DVALUE, GetIndex)() PURE;
    STDMETHOD(Interpolate)(D3DVALUE, LPDIRECT3DRMOBJECT, D3DRMINTERPOLATIONOPTIONS) PURE;
};

struct D3DRM_NOVTABLE IDirect3DRMClippedVisual : public IDirect3DRMVisual {
    STDMETHOD(Init)(LPDIRECT3DRMVISUAL) PURE;
    STDMETHOD(AddPlane)(LPDIRECT3DRMFRAME3, LPD3DVECTOR, LPD3DVECTOR, DWORD, LPDWORD) PURE;
    STDMETHOD(DeletePlane)(DWORD, DWORD) PURE;
    STDMETHOD(GetPlaneIDs)(LPDWORD, LPDWORD, DWORD) PURE;
    STDMETHOD(GetPlane)(DWORD, LPDIRECT3DRMFRAME3, LPD3DVECTOR, LPD3DVECTOR, DWORD) PURE;
    STDMETHOD(SetPlane)(DWORD, LPDIRECT3DRMFRAME3, LPD3DVECTOR, LPD3DVECTOR, DWORD) PURE;
};

// =============================================================================
// Exported C API (exact 21 functions matching d3drm.def + d3drmdef.h)
// =============================================================================
extern "C" {
HRESULT  D3DRM_ABI_API Direct3DRMCreate(LPDIRECT3DRM* lplpDirect3DRM);

D3DCOLOR D3DRM_ABI_API D3DRMCreateColorRGB(D3DVALUE red, D3DVALUE green, D3DVALUE blue);
D3DCOLOR D3DRM_ABI_API D3DRMCreateColorRGBA(D3DVALUE red, D3DVALUE green, D3DVALUE blue, D3DVALUE alpha);
D3DVALUE D3DRM_ABI_API D3DRMColorGetRed(D3DCOLOR color);
D3DVALUE D3DRM_ABI_API D3DRMColorGetGreen(D3DCOLOR color);
D3DVALUE D3DRM_ABI_API D3DRMColorGetBlue(D3DCOLOR color);
D3DVALUE D3DRM_ABI_API D3DRMColorGetAlpha(D3DCOLOR color);

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorAdd(LPD3DVECTOR d, LPD3DVECTOR s1, LPD3DVECTOR s2);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorSubtract(LPD3DVECTOR d, LPD3DVECTOR s1, LPD3DVECTOR s2);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorReflect(LPD3DVECTOR d, LPD3DVECTOR ray, LPD3DVECTOR norm);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorCrossProduct(LPD3DVECTOR d, LPD3DVECTOR s1, LPD3DVECTOR s2);
D3DVALUE    D3DRM_ABI_API D3DRMVectorDotProduct(LPD3DVECTOR s1, LPD3DVECTOR s2);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorNormalize(LPD3DVECTOR v);
D3DVALUE    D3DRM_ABI_API D3DRMVectorModulus(LPD3DVECTOR v);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorRotate(LPD3DVECTOR r, LPD3DVECTOR v, LPD3DVECTOR axis, D3DVALUE theta);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorScale(LPD3DVECTOR d, LPD3DVECTOR s, D3DVALUE factor);
LPD3DVECTOR D3DRM_ABI_API D3DRMVectorRandom(LPD3DVECTOR d);

LPD3DRMQUATERNION D3DRM_ABI_API D3DRMQuaternionFromRotation(LPD3DRMQUATERNION quat, LPD3DVECTOR v, D3DVALUE theta);
LPD3DRMQUATERNION D3DRM_ABI_API D3DRMQuaternionMultiply(LPD3DRMQUATERNION q, LPD3DRMQUATERNION a, LPD3DRMQUATERNION b);
LPD3DRMQUATERNION D3DRM_ABI_API D3DRMQuaternionSlerp(LPD3DRMQUATERNION q, LPD3DRMQUATERNION a, LPD3DRMQUATERNION b, D3DVALUE alpha);
void              D3DRM_ABI_API D3DRMMatrixFromQuaternion(D3DRMMATRIX4D dmMat, LPD3DRMQUATERNION lpDqQuat);
}
