#pragma once

// A ProgID resolved through an application manifest can produce a synthetic
// CLSID specific to the host executable. Never persist that alias in a world
// or send it to another client. Use the IDL identities for our built-in
// exemplar modules, leaving installed COM and third-party modules alone.
#include <objbase.h>
#include <wchar.h>

namespace vwmodule {
#ifdef VWSYSTEM_BUILD
extern "C" {
    extern const CLSID CLSID_SystemExemplar, CLSID_ThingExemplar,
        CLSID_ArtifactExemplar, CLSID_AvatarExemplar, CLSID_HostExemplar,
        CLSID_PortalExemplar, CLSID_IWPortalExemplar, CLSID_RoomExemplar,
        CLSID_StateMachineExemplar, CLSID_WebPageExemplar;
}

// These three coclasses live in separately built, optional DLLs.
static const CLSID multimedia = {0x717b5a94,0x7267,0x11d1,{0x95,0x9f,0x00,0xc0,0x4f,0xd9,0x1f,0x4d}};
static const CLSID studio = {0x717b5aa4,0x7267,0x11d1,{0x95,0x9f,0x00,0xc0,0x4f,0xd9,0x1f,0x4d}};
static const CLSID foundation = {0xdeecc2c1,0x7866,0x11d0,{0xa0,0x0e,0x00,0xa0,0x24,0xa8,0x5a,0x2c}};

struct Entry { LPCOLESTR versioned, base; const CLSID* id; };
#define VW_EXEMPLAR(name, id) {L##name L".1", L##name, &id}
static const Entry modules[] = {
    VW_EXEMPLAR("VWSYSTEM.SystemEx", CLSID_SystemExemplar),
    VW_EXEMPLAR("VWSYSTEM.Thing", CLSID_ThingExemplar),
    VW_EXEMPLAR("VWSYSTEM.Artifact", CLSID_ArtifactExemplar),
    VW_EXEMPLAR("VWSYSTEM.Avatar", CLSID_AvatarExemplar),
    VW_EXEMPLAR("VWSYSTEM.Host", CLSID_HostExemplar),
    VW_EXEMPLAR("VWSYSTEM.Portal", CLSID_PortalExemplar),
    VW_EXEMPLAR("VWSYSTEM.IWPortal", CLSID_IWPortalExemplar),
    VW_EXEMPLAR("VWSYSTEM.Room", CLSID_RoomExemplar),
    VW_EXEMPLAR("VWSYSTEM.StateMachine", CLSID_StateMachineExemplar),
    VW_EXEMPLAR("VWSYSTEM.WebPage", CLSID_WebPageExemplar),
    VW_EXEMPLAR("VWSYSTEM.MultimediaEx", multimedia),
    VW_EXEMPLAR("VWSTUDIO.StudioEx", studio),
    VW_EXEMPLAR("VWEXEMP.FoundationExemplars", foundation)
};
#undef VW_EXEMPLAR

static bool redirected(LPCOLESTR name)
{
    ACTCTX_SECTION_KEYED_DATA data = {};
    data.cbSize = sizeof(data);
    return FindActCtxSectionStringW(0, nullptr,
        ACTIVATION_CONTEXT_SECTION_COM_PROGID_REDIRECTION, name, &data) != FALSE;
}
#endif

static HRESULT resolve(LPCOLESTR name, CLSID* out)
{
#ifdef VWSYSTEM_BUILD
    if (name && redirected(name)) {
        for (const auto& m : modules) {
            if (!_wcsicmp(name, m.versioned) || !_wcsicmp(name, m.base)) {
                *out = *m.id;
                return S_OK;
            }
        }
    }
#endif
    return ::CLSIDFromProgID(name, out);
}

static HRESULT progID(REFCLSID id, LPOLESTR* out)
{
#ifdef VWSYSTEM_BUILD
    for (const auto& m : modules) {
        if (IsEqualCLSID(id, *m.id) && redirected(m.versioned)) {
            const size_t bytes = (wcslen(m.versioned) + 1) * sizeof(OLECHAR);
            *out = static_cast<LPOLESTR>(CoTaskMemAlloc(bytes));
            if (!*out) return E_OUTOFMEMORY;
            memcpy(*out, m.versioned, bytes);
            return S_OK;
        }
    }
#endif
    return ::ProgIDFromCLSID(id, out);
}
}
