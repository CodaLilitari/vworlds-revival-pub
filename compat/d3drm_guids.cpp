// Defines Direct3DRM interface, class, and X-file template GUIDs for x64 builds,
// where the legacy x86 dxguid.lib cannot be linked and the modern Windows SDK
// dxguid.lib omits Direct3DRM GUIDs. Marked __declspec(selectany) so targets
// that also define individual IIDs via INITGUID (e.g. vwmm, uictrl) link cleanly.
#define DIRECT3D_VERSION 0x0700
#include <windows.h>
#include <objbase.h>
#include <guiddef.h>
#include <ddraw.h>
#include <d3d.h>

#undef DEFINE_GUID
#define DEFINE_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
    EXTERN_C const GUID __declspec(selectany) name \
        = { l, w1, w2, { b1, b2, b3, b4, b5, b6, b7, b8 } }

#include <d3drm.h>
#include <d3drmwin.h>
#include <rmxfguid.h>
