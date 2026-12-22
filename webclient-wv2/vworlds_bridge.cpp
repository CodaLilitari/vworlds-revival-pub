#ifndef _ATL_ALLOW_DEPRECATED_FUNCTIONS
#define _ATL_ALLOW_DEPRECATED_FUNCTIONS
#endif
#ifndef _AFXDLL
#define _AFXDLL
#endif

#include <afxwin.h>
#include <afxdisp.h>
#include <afxctl.h>
#include <shlobj.h>

#include "vworlds_bridge.h"

#ifdef VWORLDS_ENABLE_QUICKJS
#include <vwscript_js/qjs_runtime.h>
#endif

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

std::string WideToUtf8(const wchar_t* ws, int wlen = -1) {
    if (!ws) return std::string();
    if (wlen < 0) wlen = static_cast<int>(wcslen(ws));
    if (wlen == 0) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, ws, wlen, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, wlen, out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string BstrToUtf8(BSTR b) {
    if (!b) return std::string();
    return WideToUtf8(b, static_cast<int>(SysStringLen(b)));
}

std::string ToLowerAscii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

// Names are the same whatever their case, in any alphabet, as they are for V-Worlds itself.
bool SameName(const std::string& a, const std::string& b) {
    return CompareStringOrdinal(Utf8ToWide(a).c_str(), -1, Utf8ToWide(b).c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool IsOfType(IDispatch* pThingDisp, LPCOLESTR type) {
    CComPtr<IThing> thing;
    VARIANT_BOOL yes = VARIANT_FALSE;
    return pThingDisp &&
           SUCCEEDED(pThingDisp->QueryInterface(IID_IThing, reinterpret_cast<void**>(&thing))) && thing &&
           SUCCEEDED(thing->IsOfType(CComBSTR(type), &yes)) && yes != VARIANT_FALSE;
}

HRESULT DispGetProp(IDispatch* pDisp, LPCOLESTR name, VARIANT* pOut) {
    if (!pDisp || !pOut) return E_POINTER;
    VariantInit(pOut);
    DISPID id = DISPID_UNKNOWN;
    LPOLESTR nm = const_cast<LPOLESTR>(name);
    HRESULT hr = pDisp->GetIDsOfNames(IID_NULL, &nm, 1, LOCALE_USER_DEFAULT, &id);
    if (FAILED(hr)) return hr;
    DISPPARAMS dp{};
    return pDisp->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT,
                         DISPATCH_PROPERTYGET | DISPATCH_METHOD, &dp, pOut, nullptr, nullptr);
}

HRESULT DispPutProp(IDispatch* pDisp, LPCOLESTR name, VARIANT val) {
    if (!pDisp) return E_POINTER;
    DISPID id = DISPID_UNKNOWN;
    LPOLESTR nm = const_cast<LPOLESTR>(name);
    HRESULT hr = pDisp->GetIDsOfNames(IID_NULL, &nm, 1, LOCALE_USER_DEFAULT, &id);
    if (FAILED(hr)) return hr;
    DISPID putId = DISPID_PROPERTYPUT;
    DISPPARAMS dp{};
    dp.rgvarg = &val;
    dp.rgdispidNamedArgs = &putId;
    dp.cArgs = 1;
    dp.cNamedArgs = 1;
    WORD flag = (val.vt == VT_DISPATCH || val.vt == VT_UNKNOWN)
                    ? DISPATCH_PROPERTYPUTREF
                    : DISPATCH_PROPERTYPUT;
    hr = pDisp->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flag, &dp, nullptr, nullptr, nullptr);
    if (FAILED(hr) && flag == DISPATCH_PROPERTYPUTREF) {
        hr = pDisp->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT,
                           DISPATCH_PROPERTYPUT, &dp, nullptr, nullptr, nullptr);
    }
    return hr;
}

HRESULT DispCall(IDispatch* pDisp, LPCOLESTR name,
                 const std::vector<CComVariant>& args_in_order,
                 VARIANT* pOut = nullptr) {
    if (!pDisp) return E_POINTER;
    if (pOut) VariantInit(pOut);
    DISPID id = DISPID_UNKNOWN;
    LPOLESTR nm = const_cast<LPOLESTR>(name);
    HRESULT hr = pDisp->GetIDsOfNames(IID_NULL, &nm, 1, LOCALE_USER_DEFAULT, &id);
    if (FAILED(hr)) return hr;

    std::vector<VARIANT> rev(args_in_order.size());
    for (size_t i = 0; i < args_in_order.size(); ++i) {
        rev[i] = args_in_order[args_in_order.size() - 1 - i];
    }
    DISPPARAMS dp{};
    dp.rgvarg = rev.empty() ? nullptr : rev.data();
    dp.cArgs = static_cast<UINT>(rev.size());
    return pDisp->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT,
                         DISPATCH_METHOD | DISPATCH_PROPERTYGET, &dp, pOut, nullptr, nullptr);
}

std::string DispGetString(IDispatch* pDisp, LPCOLESTR name) {
    CComVariant v;
    if (SUCCEEDED(DispGetProp(pDisp, name, &v))) {
        if (v.vt == VT_BSTR && v.bstrVal) return BstrToUtf8(v.bstrVal);
        if (SUCCEEDED(v.ChangeType(VT_BSTR)) && v.bstrVal) return BstrToUtf8(v.bstrVal);
    }
    return std::string();
}

long DispGetLong(IDispatch* pDisp, LPCOLESTR name, long def = 0) {
    CComVariant v;
    if (SUCCEEDED(DispGetProp(pDisp, name, &v)) && SUCCEEDED(v.ChangeType(VT_I4))) {
        return v.lVal;
    }
    return def;
}

double DispGetDouble(IDispatch* pDisp, LPCOLESTR name, double def = 0.0) {
    CComVariant v;
    if (SUCCEEDED(DispGetProp(pDisp, name, &v)) && SUCCEEDED(v.ChangeType(VT_R8))) {
        return v.dblVal;
    }
    return def;
}

bool DispGetBool(IDispatch* pDisp, LPCOLESTR name, bool def = false) {
    CComVariant v;
    if (SUCCEEDED(DispGetProp(pDisp, name, &v)) && SUCCEEDED(v.ChangeType(VT_BOOL))) {
        return v.boolVal != VARIANT_FALSE;
    }
    return def;
}

CComPtr<IDispatch> DispGetObj(IDispatch* pDisp, LPCOLESTR name) {
    CComVariant v;
    if (SUCCEEDED(DispGetProp(pDisp, name, &v))) {
        if (v.vt == VT_DISPATCH && v.pdispVal) return CComPtr<IDispatch>(v.pdispVal);
        if (v.vt == VT_UNKNOWN && v.punkVal) {
            CComPtr<IDispatch> d;
            v.punkVal->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
            return d;
        }
    }
    return nullptr;
}

std::vector<CComPtr<IDispatch>> EnumCollectionDispatches(IDispatch* pColl) {
    std::vector<CComPtr<IDispatch>> out;
    if (!pColl) return out;

    // Try Count + Thing(i) / Property(i) first (fast path for VWorlds IPropertyList)
    long count = DispGetLong(pColl, L"Count", -1);
    if (count >= 0 && count < 10000) {
        for (long i = 0; i < count; ++i) {
            CComVariant vItem;
            std::vector<CComVariant> idx = { CComVariant(i) };
            HRESULT hr = DispCall(pColl, L"Thing", idx, &vItem);
            if (FAILED(hr)) hr = DispCall(pColl, L"Property", idx, &vItem);
            if (FAILED(hr)) hr = DispCall(pColl, L"Item", idx, &vItem);
            if (SUCCEEDED(hr) && vItem.vt == VT_DISPATCH && vItem.pdispVal) {
                out.push_back(CComPtr<IDispatch>(vItem.pdispVal));
            }
        }
        return out;
    }

    // Fallback: IEnumVARIANT via DISPID_NEWENUM
    DISPPARAMS dp{};
    CComVariant vEnum;
    if (SUCCEEDED(pColl->Invoke(DISPID_NEWENUM, IID_NULL, LOCALE_USER_DEFAULT,
                                DISPATCH_PROPERTYGET | DISPATCH_METHOD, &dp, &vEnum, nullptr, nullptr))) {
        IUnknown* punk = (vEnum.vt == VT_DISPATCH) ? static_cast<IUnknown*>(vEnum.pdispVal) : vEnum.punkVal;
        CComPtr<IEnumVARIANT> penum;
        if (punk && SUCCEEDED(punk->QueryInterface(IID_IEnumVARIANT, reinterpret_cast<void**>(&penum))) && penum) {
            for (int guard = 0; guard < 10000; ++guard) {
                CComVariant item;
                ULONG fetched = 0;
                if (penum->Next(1, &item, &fetched) != S_OK || fetched == 0) break;
                if (item.vt == VT_DISPATCH && item.pdispVal) {
                    out.push_back(CComPtr<IDispatch>(item.pdispVal));
                }
            }
        }
    }
    return out;
}

wv2json::Value ReadVectorJson(IDispatch* pVec) {
    wv2json::Value arr = wv2json::Value::MakeArray();
    if (!pVec) {
        arr.Push(0.0); arr.Push(0.0); arr.Push(0.0);
        return arr;
    }
    arr.Push(DispGetDouble(pVec, L"X", 0.0));
    arr.Push(DispGetDouble(pVec, L"Y", 0.0));
    arr.Push(DispGetDouble(pVec, L"Z", 0.0));
    return arr;
}

}  // namespace

// ============================================================================
// IVWClientSite COM Event Sink
// ============================================================================
class VWorldsBridge::ClientSiteSink : public IVWClientSite {
public:
    explicit ClientSiteSink(VWorldsBridge* owner) : m_cRef(1), m_owner(owner) {}
    void Detach() { m_owner = nullptr; }

    STDMETHOD(QueryInterface)(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IVWClientSite) {
            *ppv = static_cast<IVWClientSite*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return ++m_cRef; }
    STDMETHOD_(ULONG, Release)() override {
        ULONG c = --m_cRef;
        if (c == 0) delete this;
        return c;
    }

    STDMETHOD(OnConnect)(IWorld* pWorld) override {
        if (m_owner) m_owner->OnClientConnect(pWorld);
        return S_OK;
    }
    STDMETHOD(OnDisconnect)(IWorld* pWorld) override {
        if (m_owner) m_owner->OnClientDisconnect(pWorld);
        return S_OK;
    }
    STDMETHOD(OnUserConnect)(IThing* pThing) override {
        if (m_owner) m_owner->OnClientUserConnect(pThing);
        return S_OK;
    }
    STDMETHOD(OnUserDisconnect)(IThing* pThing) override {
        if (m_owner) m_owner->OnClientUserDisconnect(pThing);
        return S_OK;
    }
    STDMETHOD(OnUserReconnect)(IVWClient* pNewClient, IWorld* pNewWorld, IThing* pNewThing) override {
        if (m_owner) m_owner->OnClientUserReconnect(pNewClient, pNewWorld, pNewThing);
        return S_OK;
    }
    STDMETHOD(OnTrace)(BSTR bstr) override {
        if (m_owner) m_owner->OnClientTrace(bstr);
        return S_OK;
    }
    STDMETHOD(OnReport)(BSTR bstr, long lVal) override {
        if (m_owner) m_owner->OnClientReport(bstr, lVal);
        return S_OK;
    }
    STDMETHOD(OnUIEvent)(IThing* pThing, BSTR bstrEventName, VARIANT varArg) override {
        if (m_owner) m_owner->OnClientUIEvent(pThing, bstrEventName, varArg);
        return S_OK;
    }

private:
    ULONG m_cRef;
    VWorldsBridge* m_owner;
};

// ============================================================================
// VWorldsBridge Implementation
// ============================================================================

VWorldsBridge::VWorldsBridge(const BridgeConfig& cfg,
                             EmitJsonCallback emit_cb,
                             ViewportRectCallback viewport_cb)
    : m_cfg(cfg),
      m_emitCb(std::move(emit_cb)),
      m_viewportCb(std::move(viewport_cb)) {}

VWorldsBridge::~VWorldsBridge() {
    Shutdown();
}

void VWorldsBridge::SetRenderViewDispatch(IDispatch* pdisp) {
    m_pRenderView = pdisp;
    if (m_connected && m_pClient) {
        AttachRendererAndSound();
    }
}

void VWorldsBridge::SetSoundDispatch(IDispatch* pdisp) {
    m_pSound = pdisp;
    if (m_connected && m_pClient) {
        AttachRendererAndSound();
    }
}

bool VWorldsBridge::InitializeClient(std::string* out_error) {
    if (m_pClient) return true;

    CLSID clsid{};
    HRESULT hr = CLSIDFromProgID(L"VWSYSTEM.Client.1", &clsid);
    if (FAILED(hr)) {
        if (out_error) {
            *out_error = "VWSYSTEM.Client.1 is not registered in COM for this architecture. "
                         "Run regsvr32 vwsystem.dll matching this binary's bitness.";
        }
        return false;
    }

    hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER,
                          IID_IVWClient, reinterpret_cast<void**>(&m_pClient));
    if (FAILED(hr) || !m_pClient) {
        if (out_error) *out_error = "CoCreateInstance(VWSYSTEM.Client.1) failed.";
        return false;
    }

    m_pClient->Initialize();

    // Advise IVWClientSite connection point (same pattern as renderhost.cpp)
    CComPtr<IConnectionPointContainer> pCpc;
    if (SUCCEEDED(m_pClient->QueryInterface(IID_IConnectionPointContainer,
                                            reinterpret_cast<void**>(&pCpc))) && pCpc) {
        CComPtr<IConnectionPoint> pCp;
        if (SUCCEEDED(pCpc->FindConnectionPoint(IID_IVWClientSite, &pCp)) && pCp) {
            m_pSink = new ClientSiteSink(this);
            if (FAILED(pCp->Advise(static_cast<IUnknown*>(m_pSink), &m_dwSinkCookie))) {
                m_pSink->Detach();
                m_pSink->Release();
                m_pSink = nullptr;
                m_dwSinkCookie = 0;
            }
        }
    }
    return true;
}

void VWorldsBridge::Shutdown() {
    // 1. Detach & unadvise event sink FIRST so disconnect never re-enters teardown.
    if (m_pSink) {
        m_pSink->Detach();
    }
    if (m_pClient && m_dwSinkCookie != 0) {
        CComPtr<IConnectionPointContainer> pCpc;
        if (SUCCEEDED(m_pClient->QueryInterface(IID_IConnectionPointContainer,
                                                reinterpret_cast<void**>(&pCpc))) && pCpc) {
            CComPtr<IConnectionPoint> pCp;
            if (SUCCEEDED(pCpc->FindConnectionPoint(IID_IVWClientSite, &pCp)) && pCp) {
                pCp->Unadvise(m_dwSinkCookie);
            }
        }
        m_dwSinkCookie = 0;
    }
    if (m_pSink) {
        m_pSink->Release();
        m_pSink = nullptr;
    }

    // 2. Drop OCX dispatch refs before disconnecting world/client (avoids OLEAUT32
    //    Dispatch invoke faults when child OCX windows are being torn down).
    m_pRenderView.Release();
    m_pSound.Release();
    m_menuItems.clear();

#ifdef VWORLDS_ENABLE_QUICKJS
    if (m_qjs) {
        m_qjs->Close();
        m_qjs.reset();
    }
#endif

    if (m_pWorld) {
        m_pWorld->Disconnect();
        m_pWorld.Release();
    }
    m_pUser.Release();

    if (m_pClient) {
        m_pClient->Disconnect();
        m_pClient.Release();
    }
    m_connected = false;
}

void VWorldsBridge::AttachRendererAndSound() {
    if (!m_pClient) return;
    CComVariant vClient(static_cast<IDispatch*>(m_pClient.p));
    if (m_pSound && m_soundEnabled) {
        DispPutProp(m_pSound, L"VWClient", vClient);
        if (m_pRenderView) {
            CComVariant vRender(static_cast<IDispatch*>(m_pRenderView.p));
            DispPutProp(m_pSound, L"RenderRoot", vRender);
        }
    }
    if (m_pRenderView) {
        DispPutProp(m_pRenderView, L"VWClient", vClient);
    }
}

void VWorldsBridge::DetachRendererAndSound() {
    CComVariant vNull;
    vNull.vt = VT_DISPATCH;
    vNull.pdispVal = nullptr;
    if (m_pRenderView) DispPutProp(m_pRenderView, L"VWClient", vNull);
    if (m_pSound) DispPutProp(m_pSound, L"VWClient", vNull);
}

void VWorldsBridge::LeaveWorld() {
    m_menuItems.clear();
    DetachRendererAndSound();
    if (m_pWorld) {
        m_pWorld->Disconnect();
        m_pWorld.Release();
    }
    m_pUser.Release();
    if (m_pClient) m_pClient->Disconnect();
    m_connected = false;
}

void VWorldsBridge::EmitEvent(const std::string& event_name, const wv2json::Value& payload) {
    if (!m_emitCb) return;
    wv2json::Value msg = wv2json::Value::MakeObject();
    msg.Set("type", "event");
    msg.Set("event", event_name);
    msg.Set("data", payload);
    m_emitCb(msg.Dump());
}

// ============================================================================
// IVWClientSite callbacks -> structured JSON events
// ============================================================================

void VWorldsBridge::OnClientConnect(IWorld* pWorld) {
    if (pWorld) m_pWorld = pWorld;
    m_connected = true;
    wv2json::Value data = wv2json::Value::MakeObject();
    if (pWorld) {
        CComPtr<IDispatch> d;
        pWorld->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
        data.Set("worldName", DispGetString(d, L"WorldName"));
        data.Set("version", DispGetString(d, L"Version"));
    }
    EmitEvent("OnConnect", data);
}

void VWorldsBridge::OnClientDisconnect(IWorld* /*pWorld*/) {
    m_connected = false;
    EmitEvent("OnDisconnect", wv2json::Value::MakeObject());
}

void VWorldsBridge::OnClientUserConnect(IThing* pThing) {
    CComPtr<IDispatch> d;
    if (pThing) pThing->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
    EmitEvent("OnUserConnect", SummarizeThing(d));
}

void VWorldsBridge::OnClientUserDisconnect(IThing* pThing) {
    CComPtr<IDispatch> d;
    if (pThing) pThing->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
    EmitEvent("OnUserDisconnect", SummarizeThing(d));
}

void VWorldsBridge::OnClientUserReconnect(IVWClient* pNewClient, IWorld* pNewWorld, IThing* pNewThing) {
    if (pNewClient) m_pClient = pNewClient;
    if (pNewWorld) m_pWorld = pNewWorld;
    if (pNewThing) m_pUser = pNewThing;
    AttachRendererAndSound();
    EmitEvent("OnUserReconnect", BuildRoomSnapshot());
}

void VWorldsBridge::OnClientTrace(BSTR bstr) {
    wv2json::Value d = wv2json::Value::MakeObject();
    d.Set("text", BstrToUtf8(bstr));
    EmitEvent("OnTrace", d);
}

void VWorldsBridge::OnClientReport(BSTR bstr, long lVal) {
    wv2json::Value d = wv2json::Value::MakeObject();
    d.Set("text", BstrToUtf8(bstr));
    d.Set("level", static_cast<int>(lVal));
    EmitEvent("OnReport", d);
}

void VWorldsBridge::OnClientUIEvent(IThing* pThing, BSTR bstrEventName, VARIANT varArg) {
    wv2json::Value d = wv2json::Value::MakeObject();
    d.Set("name", BstrToUtf8(bstrEventName));
    if (pThing) {
        CComPtr<IDispatch> disp;
        pThing->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&disp));
        d.Set("fromId", static_cast<int>(DispGetLong(disp, L"ID", 0)));
        d.Set("fromName", DispGetString(disp, L"Name"));
    } else {
        d.Set("fromId", 0);
        d.Set("fromName", "");
    }
    d.Set("args", VariantToJson(varArg, 0));
    EmitEvent("OnUIEvent", d);
}

// ============================================================================
// Incoming WebView2 JSON-RPC dispatcher
// ============================================================================

void VWorldsBridge::HandleMessageJson(const std::string& json_utf8) {
    wv2json::Value req;
    if (!wv2json::Parse(json_utf8, &req) || !req.IsObject()) {
        return;
    }

    // Fast-path notification for Option 1 viewportRect messages
    if (req.Get("type").AsString() == "viewportRect" ||
        req.Get("method").AsString() == "viewportRect") {
        const wv2json::Value& p = req.Has("params") ? req.Get("params") : req;
        ViewportRect rc;
        rc.x = p.Get("x").AsInt(0);
        rc.y = p.Get("y").AsInt(0);
        rc.width = p.Get("width").AsInt(0);
        rc.height = p.Get("height").AsInt(0);
        rc.visible = p.Get("visible").AsBool(rc.width > 0 && rc.height > 0);
        if (m_viewportCb) m_viewportCb(rc);
        if (!req.Has("id")) return;
    }

    const std::string method = req.Get("method").AsString();
    const wv2json::Value& params = req.Get("params");
    const bool has_id = req.Has("id");

    std::string err;
    wv2json::Value result = DispatchRpc(method, params, &err);

    if (has_id && m_emitCb) {
        wv2json::Value resp = wv2json::Value::MakeObject();
        resp.Set("type", "response");
        resp.Set("id", req.Get("id"));
        if (err.empty()) {
            resp.Set("ok", true);
            resp.Set("result", std::move(result));
        } else {
            resp.Set("ok", false);
            resp.Set("error", err);
        }
        m_emitCb(resp.Dump());
    }
}

wv2json::Value VWorldsBridge::DispatchRpc(const std::string& method,
                                          const wv2json::Value& params,
                                          std::string* out_error) {
    if (method == "getConfig") {
        return BuildConfigJson();
    }
    if (method == "viewportRect") {
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("applied", true);
        return r;
    }
    if (method == "listAvatars") {
        return ListAvatars();
    }
    if (method == "createAvatar") {
        return CreateAvatar(params, out_error);
    }
    if (method == "getAvatarSpritePreview") {
        std::string sprite = params.Get("sprite").AsStringOr("default.spr");
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("sprite", sprite);
        std::string rel = sprite;
        std::replace(rel.begin(), rel.end(), '\\', '/');
        if (rel.find('/') == std::string::npos) {
            rel = "Client/Shared/" + rel;
        }
        r.Set("url", "https://vworlds.local/" + rel);
        return r;
    }

    if (method == "connect" || method == "connectLocal") {
        if (!InitializeClient(out_error)) return wv2json::Value();

        std::string server = params.Get("server").AsStringOr(m_cfg.server);
        std::string world_name = params.Get("world").AsStringOr(m_cfg.world);
        std::string user = params.Get("user").AsStringOr(m_cfg.user);
        std::string password = params.Get("password").AsStringOr("");
        if (world_name.empty()) {
            *out_error = "World name is required";
            return wv2json::Value();
        }

        // One world at a time: a client that has one, or a server without one, refuses the next.
        LeaveWorld();

        HRESULT hr = E_FAIL;
        if (method == "connectLocal") {
            CComBSTR bWorld(Utf8ToWide(world_name).c_str());
            hr = m_pClient->ConnectLocal(bWorld, &m_pWorld);
        } else {
            // Establish server session before world connect (mirrors renderhost.cpp)
            if (!server.empty()) {
                CComBSTR bServer(Utf8ToWide(server).c_str());
                CComPtr<IVWAdmin> pAdmin;
                (void)m_pClient->ConnectToServer(bServer, VARIANT_TRUE, &pAdmin);
            }
            std::string url = (world_name.find('/') != std::string::npos)
                                  ? world_name
                                  : (server + "/" + world_name);
            CComBSTR bUrl(Utf8ToWide(url).c_str());
            hr = m_pClient->Connect(bUrl, &m_pWorld);
        }
        if (FAILED(hr) || !m_pWorld) {
            LeaveWorld();
            char hbuf[32];
            snprintf(hbuf, sizeof(hbuf), "0x%08lX", static_cast<unsigned long>(hr));
            *out_error = "Failed to connect to world '" + world_name + "' (hr=" + std::string(hbuf) + ")";
            return wv2json::Value();
        }

        CComBSTR bUser(Utf8ToWide(user).c_str());
        CComBSTR bPass(Utf8ToWide(password).c_str());
        hr = m_pWorld->Connect(bUser, bPass, &m_pUser);
        if (FAILED(hr) || !m_pUser) {
            LeaveWorld();
            char hbuf[32];
            snprintf(hbuf, sizeof(hbuf), "0x%08lX", static_cast<unsigned long>(hr));
            *out_error = "Connected to world, but avatar login failed for '" + user + "' (hr=" + std::string(hbuf) + ")";
            return wv2json::Value();
        }
        m_pWorld->Synchronize();
        m_connected = true;
        m_cfg.server = server;
        m_cfg.world = world_name;
        m_cfg.user = user;
        AttachRendererAndSound();
        return BuildRoomSnapshot();
    }

    if (method == "disconnect") {
        LeaveWorld();
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("connected", false);
        return r;
    }

    if (method == "getRoomSnapshot") {
        return BuildRoomSnapshot();
    }

    if (method == "say") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        std::vector<CComVariant> args = { CComVariant(Utf8ToWide(params.Get("text").AsString()).c_str()) };
        HRESULT hr = DispCall(uDisp, L"Say", args);
        if (FAILED(hr)) { *out_error = "Say failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("sent", true);
        return r;
    }

    if (method == "emote") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        // What someone does, in their own words, is SayGesture. (Emote takes the name of a gesture first.)
        std::vector<CComVariant> args = { CComVariant(Utf8ToWide(params.Get("text").AsString()).c_str()) };
        HRESULT hr = DispCall(uDisp, L"SayGesture", args);
        if (FAILED(hr)) { *out_error = "Emote failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("sent", true);
        return r;
    }

    if (method == "whisper") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> targetDisp = ResolveTargetThing(params.Get("target").AsString());
        if (!targetDisp) { *out_error = "Whisper target not found"; return wv2json::Value(); }
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        // IThingExemplar::Whisper(strText, userOrList): the words come first.
        std::vector<CComVariant> args = {
            CComVariant(Utf8ToWide(params.Get("text").AsString()).c_str()),
            CComVariant(static_cast<IDispatch*>(targetDisp.p))
        };
        HRESULT hr = DispCall(uDisp, L"Whisper", args);
        if (FAILED(hr)) { *out_error = "Whisper failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("sent", true);
        return r;
    }

    if (method == "doGesture") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        std::vector<CComVariant> args = { CComVariant(Utf8ToWide(params.Get("gesture").AsString()).c_str()) };
        // DoGesture takes a number, and IAvatarExemplar::Gesture was never implemented.
        HRESULT hr = DispCall(uDisp, L"DoNamedGesture", args);
        if (FAILED(hr)) { *out_error = "Gesture failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("gesture", params.Get("gesture").AsString());
        return r;
    }

    if (method == "moveTo") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        CComPtr<IDispatch> pos = DispGetObj(uDisp, L"Position");
        if (!pos) { *out_error = "User has no Position vector"; return wv2json::Value(); }
        if (params.Has("x")) DispPutProp(pos, L"X", CComVariant(params.Get("x").AsNumber()));
        if (params.Has("y")) DispPutProp(pos, L"Y", CComVariant(params.Get("y").AsNumber()));
        if (params.Has("z")) DispPutProp(pos, L"Z", CComVariant(params.Get("z").AsNumber()));
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("position", ReadVectorJson(pos));
        return r;
    }

    if (method == "usePortal") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> portal = ResolveTargetThing(params.Get("name").AsString());
        if (!portal) { *out_error = "Portal not found"; return wv2json::Value(); }
        if (!IsOfType(portal, L"Portal")) { *out_error = "That is not a portal"; return wv2json::Value(); }
        // IPortalExemplar::Transport(pThing) runs on the server, so wait for it before looking around.
        std::vector<CComVariant> uArg = { CComVariant(static_cast<IDispatch*>(m_pUser.p)) };
        HRESULT hr = DispCall(portal, L"Transport", uArg);
        if (FAILED(hr)) { *out_error = "The portal did not let you through"; return wv2json::Value(); }
        if (m_pWorld) m_pWorld->Synchronize();
        return BuildRoomSnapshot();
    }

    if (method == "takeThing" || method == "dropThing") {
        if (!m_pUser) { *out_error = "Not connected"; return wv2json::Value(); }
        CComPtr<IDispatch> thing = ResolveTargetThing(params.Get("name").AsString());
        if (!thing) { *out_error = "Object not found"; return wv2json::Value(); }
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        CComPtr<IDispatch> dest = (method == "takeThing") ? uDisp : DispGetObj(uDisp, L"Container");
        if (!dest) { *out_error = "Destination container unavailable"; return wv2json::Value(); }
        std::vector<CComVariant> args = { CComVariant(static_cast<IDispatch*>(dest.p)) };
        HRESULT hr = DispCall(thing, L"MoveInto", args);
        if (FAILED(hr)) { *out_error = "MoveInto failed"; return wv2json::Value(); }
        return BuildRoomSnapshot();
    }

    if (method == "getThingMenu") {
        return GetThingMenu(params.Get("target").AsString());
    }

    if (method == "invokeThingMenuItem") {
        // An item of the menu that getThingMenu gave last. It knows its own method, arguments and target.
        const int index = params.Get("index").AsInt(-1);
        if (index < 0 || index >= static_cast<int>(m_menuItems.size())) {
            *out_error = "That menu is no longer there";
            return wv2json::Value();
        }
        CComPtr<IDispatch> item = m_menuItems[index];
        HRESULT hr = DispCall(item, L"Execute", {});
        if (FAILED(hr)) { *out_error = "Menu action failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("invoked", index);
        return r;
    }

    if (method == "getProperty") {
        CComPtr<IDispatch> thing = ResolveTargetThing(params.Get("target").AsString());
        if (!thing) { *out_error = "Target not found"; return wv2json::Value(); }
        std::wstring prop = Utf8ToWide(params.Get("property").AsString());
        CComVariant val;
        HRESULT hr = DispGetProp(thing, prop.c_str(), &val);
        if (FAILED(hr)) { *out_error = "Property read failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("property", params.Get("property").AsString());
        r.Set("value", VariantToJson(val, 0));
        return r;
    }

    if (method == "setProperty") {
        CComPtr<IDispatch> thing = ResolveTargetThing(params.Get("target").AsString());
        if (!thing) { *out_error = "Target not found"; return wv2json::Value(); }
        std::wstring prop = Utf8ToWide(params.Get("property").AsString());
        VARIANT v;
        JsonToVariant(params.Get("value"), &v);
        HRESULT hr = DispPutProp(thing, prop.c_str(), v);
        VariantClear(&v);
        if (FAILED(hr)) { *out_error = "Property write failed"; return wv2json::Value(); }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("ok", true);
        return r;
    }

    if (method == "listWorldTree") {
        return BuildWorldTree();
    }

    if (method == "inspectThing") {
        return InspectThing(params.Get("target").AsString());
    }

    if (method == "setSoundEnabled") {
        m_soundEnabled = params.Get("enabled").AsBool(true);
        if (m_pSound) {
            if (m_soundEnabled) AttachRendererAndSound();
            else {
                CComVariant vNull;
                vNull.vt = VT_DISPATCH;
                vNull.pdispVal = nullptr;
                DispPutProp(m_pSound, L"VWClient", vNull);
            }
        }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("enabled", m_soundEnabled);
        return r;
    }

    if (method == "setCamera") {
        bool applied = false;
        if (m_pRenderView) {
            if (params.Has("mode")) {
                applied = PlaceCamera(params.Get("mode").AsInt(0));
            }
            if (params.Has("zoom")) {
                applied = SUCCEEDED(DispPutProp(m_pRenderView, L"ZoomLevel",
                                                CComVariant(params.Get("zoom").AsNumber(1.0))));
            }
        }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("applied", applied);
        return r;
    }

    if (method == "setEditMode") {
        bool enabled = params.Get("enabled").AsBool(false);
        if (m_pRenderView) {
            // A number, not a flag: EDIT_OFF, EDIT_ON or EDIT_BOUNDARIES (vwrnedit.h).
            DispPutProp(m_pRenderView, L"EditMode", CComVariant(static_cast<long>(enabled ? 1 : 0)));
        }
        wv2json::Value r = wv2json::Value::MakeObject();
        r.Set("editMode", enabled);
        return r;
    }

    if (method == "evalScript") {
        return EvalScript(params, out_error);
    }

    *out_error = "Unknown VWorldsBridge RPC method: " + method;
    return wv2json::Value();
}

// The classic client's three views (content/Client/Basic/Scripts/Render.vbs, UpdateUserCamera and
// SetCamera): 0 through my eyes, 1 over my shoulder, 2 facing me. The camera is attached to the avatar
// and then placed relative to it.
bool VWorldsBridge::PlaceCamera(int mode) {
    if (!m_pRenderView || !m_pUser) return false;
    static const double kPlaces[3][3] = { {0.0, 0.7, 0.0}, {0.5, 1.0, -3.0}, {0.0, 0.0, 3.0} };
    if (mode < 0 || mode > 2) return false;

    const CComVariant user(static_cast<IDispatch*>(m_pUser.p));
    if (FAILED(DispCall(m_pRenderView, L"SetCamera", { user }))) return false;
    CComPtr<IDispatch> camera = DispGetObj(DispGetObj(m_pRenderView, L"RenderRoot"), L"Camera");
    CComPtr<IDispatch> frame = DispGetObj(static_cast<IDispatch*>(m_pUser.p), L"GetFrame");
    if (!camera || !frame) return false;

    const CComVariant around(static_cast<IDispatch*>(frame.p));
    const double* at = kPlaces[mode];
    if (FAILED(DispCall(camera, L"SetPositionEx",
                        { around, CComVariant(at[0]), CComVariant(at[1]), CComVariant(at[2]) }))) return false;
    const double look = mode == 2 ? -1.0 : 1.0;
    return SUCCEEDED(DispCall(camera, L"SetOrientationEx",
                              { around, CComVariant(0.0), CComVariant(0.0), CComVariant(look),
                                CComVariant(0.0), CComVariant(1.0), CComVariant(0.0) }));
}

wv2json::Value VWorldsBridge::BuildConfigJson() const {
    wv2json::Value cfg = wv2json::Value::MakeObject();
    cfg.Set("clientMode", m_cfg.client_mode);
    cfg.Set("server", m_cfg.server);
    cfg.Set("world", m_cfg.world);
    cfg.Set("user", m_cfg.user);
    cfg.Set("contentPath", m_cfg.content_path);
    cfg.Set("connected", m_connected);
    cfg.Set("has3DViewport", m_pRenderView != nullptr);
#ifdef VWORLDS_ENABLE_QUICKJS
    cfg.Set("hasQuickJS", true);
#else
    cfg.Set("hasQuickJS", false);
#endif
    return cfg;
}

wv2json::Value VWorldsBridge::SummarizeThing(IDispatch* pThingDisp) {
    wv2json::Value obj = wv2json::Value::MakeObject();
    if (!pThingDisp) return obj;
    obj.Set("id", static_cast<int>(DispGetLong(pThingDisp, L"ID", 0)));
    obj.Set("name", DispGetString(pThingDisp, L"Name"));
    obj.Set("description", DispGetString(pThingDisp, L"Description"));
    obj.Set("geometry", DispGetString(pThingDisp, L"GeometryName"));
    obj.Set("isAvatar", IsOfType(pThingDisp, L"Avatar"));
    obj.Set("isPortal", IsOfType(pThingDisp, L"Portal"));
    // Whether it belongs in a list of what is in a room. (IsVisible is about its picture.)
    obj.Set("isVisible", DispGetBool(pThingDisp, L"IsUIVisible", true));
    CComPtr<IDispatch> pos = DispGetObj(pThingDisp, L"Position");
    if (pos) obj.Set("position", ReadVectorJson(pos));
    return obj;
}

wv2json::Value VWorldsBridge::BuildRoomSnapshot() {
    wv2json::Value snap = wv2json::Value::MakeObject();
    snap.Set("connected", m_connected);
    if (!m_pWorld || !m_pUser) return snap;

    CComPtr<IDispatch> wDisp, uDisp;
    m_pWorld->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&wDisp));
    m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));

    snap.Set("worldName", DispGetString(wDisp, L"WorldName"));
    snap.Set("version", DispGetString(wDisp, L"Version"));

    wv2json::Value userObj = SummarizeThing(uDisp);
    userObj.Set("isAuthor", DispGetBool(uDisp, L"IsAuthor", false));
    userObj.Set("isWizard", DispGetBool(uDisp, L"IsWizard", false));
    snap.Set("user", std::move(userObj));

    CComPtr<IDispatch> roomDisp = DispGetObj(uDisp, L"Container");
    wv2json::Value roomObj = SummarizeThing(roomDisp);
    snap.Set("room", std::move(roomObj));

    wv2json::Value people = wv2json::Value::MakeArray();
    wv2json::Value things = wv2json::Value::MakeArray();
    wv2json::Value portals = wv2json::Value::MakeArray();
    if (roomDisp) {
        CComPtr<IDispatch> contents = DispGetObj(roomDisp, L"Contents");
        for (const auto& item : EnumCollectionDispatches(contents)) {
            wv2json::Value s = SummarizeThing(item);
            if (s.Get("isAvatar").AsBool(false)) {
                // Somebody who has logged off stays in the room, without this property.
                if (DispGetBool(item, L"IsConnected", false)) people.Push(std::move(s));
            }
            else if (s.Get("isPortal").AsBool(false)) portals.Push(std::move(s));
            else things.Push(std::move(s));
        }
    }
    snap.Set("people", std::move(people));
    snap.Set("things", std::move(things));
    snap.Set("portals", std::move(portals));

    wv2json::Value inv = wv2json::Value::MakeArray();
    CComPtr<IDispatch> myContents = DispGetObj(uDisp, L"Contents");
    for (const auto& item : EnumCollectionDispatches(myContents)) {
        inv.Push(SummarizeThing(item));
    }
    snap.Set("inventory", std::move(inv));
    return snap;
}

wv2json::Value VWorldsBridge::BuildWorldTree() {
    wv2json::Value tree = wv2json::Value::MakeObject();
    if (!m_pWorld) return tree;

    CComPtr<IDispatch> wDisp;
    m_pWorld->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&wDisp));
    tree.Set("name", DispGetString(wDisp, L"WorldName"));
    tree.Set("version", DispGetString(wDisp, L"Version"));

    wv2json::Value children = wv2json::Value::MakeArray();
    if (CComPtr<IDispatch> gDisp = DispGetObj(wDisp, L"Global")) {
        wv2json::Value gn = SummarizeThing(gDisp);
        gn.Set("kind", "Global");
        children.Push(std::move(gn));
    }
    if (m_pUser) {
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        if (CComPtr<IDispatch> rDisp = DispGetObj(uDisp, L"Container")) {
            wv2json::Value rn = SummarizeThing(rDisp);
            rn.Set("kind", "Room");
            wv2json::Value rKids = wv2json::Value::MakeArray();
            for (const auto& item : EnumCollectionDispatches(DispGetObj(rDisp, L"Contents"))) {
                wv2json::Value s = SummarizeThing(item);
                s.Set("kind", s.Get("isAvatar").AsBool() ? "Avatar" : (s.Get("isPortal").AsBool() ? "Portal" : "Artifact"));
                rKids.Push(std::move(s));
            }
            rn.Set("children", std::move(rKids));
            children.Push(std::move(rn));
        }
    }
    tree.Set("children", std::move(children));
    return tree;
}

wv2json::Value VWorldsBridge::InspectThing(const std::string& target) {
    wv2json::Value out = wv2json::Value::MakeObject();
    CComPtr<IDispatch> disp = ResolveTargetThing(target);
    if (!disp) return out;

    out = SummarizeThing(disp);
    wv2json::Value props = wv2json::Value::MakeArray();

    // Resolve IThing::get_Properties -> IPropertyMap::FirstItem/NextItem ([out] BSTR*, [out] VARIANT*) natively in C++!
    CComPtr<IPropertyMap> pMap;
    CComPtr<IThing> pThing;
    if (SUCCEEDED(disp->QueryInterface(IID_IThing, reinterpret_cast<void**>(&pThing))) && pThing) {
        pThing->get_Properties(&pMap);
    }
    if (!pMap) {
        disp->QueryInterface(IID_IPropertyMap, reinterpret_cast<void**>(&pMap));
    }
    if (pMap) {
        BSTR bName = nullptr;
        VARIANT vVal;
        VariantInit(&vVal);
        VARIANT_BOOL hasItem = VARIANT_FALSE;
        HRESULT hr = pMap->FirstItem(&bName, &vVal, &hasItem);
        int guard = 0;
        while (SUCCEEDED(hr) && hasItem != VARIANT_FALSE && guard++ < 512) {
            wv2json::Value entry = wv2json::Value::MakeObject();
            entry.Set("name", BstrToUtf8(bName));
            entry.Set("value", VariantToJson(vVal, 0));
            props.Push(std::move(entry));
            SysFreeString(bName);
            bName = nullptr;
            VariantClear(&vVal);
            hasItem = VARIANT_FALSE;
            hr = pMap->NextItem(&bName, &vVal, &hasItem);
        }
        if (bName) SysFreeString(bName);
        VariantClear(&vVal);
    }
    out.Set("properties", std::move(props));
    return out;
}

// The menu that a thing offers this user: GetMenuList gathers it from the thing, its type, its room and the user, and
// lets every item update itself first.
wv2json::Value VWorldsBridge::GetThingMenu(const std::string& target) {
    m_menuItems.clear();
    CComPtr<IDispatch> disp = ResolveTargetThing(target);
    if (!disp) return wv2json::Value::MakeArray();
    CComVariant list;
    if (FAILED(DispCall(disp, L"GetMenuList", {}, &list)) || list.vt != VT_DISPATCH) {
        return wv2json::Value::MakeArray();
    }
    return MenuToJson(list.pdispVal, 0);
}

wv2json::Value VWorldsBridge::MenuToJson(IDispatch* menu, int depth) {
    enum { kGrayed = 0x1, kDisabled = 0x2, kInvisible = 0x4, kChecked = 0x8, kSeparator = 0x800 };  // menuitem.idl
    wv2json::Value items = wv2json::Value::MakeArray();
    if (depth > 3) return items;
    for (const auto& entry : EnumCollectionDispatches(menu)) {
        const long flags = DispGetLong(entry, L"Flags", 0);
        if (flags & kInvisible) continue;
        std::string text;
        for (char c : DispGetString(entry, L"MenuText")) {
            if (c != '&') text.push_back(c);    // marks the letter to press, in a Windows menu
        }
        wv2json::Value mi = wv2json::Value::MakeObject();
        mi.Set("name", text);
        mi.Set("index", static_cast<int>(m_menuItems.size()));
        mi.Set("enabled", (flags & (kGrayed | kDisabled)) == 0);
        mi.Set("checked", (flags & kChecked) != 0);
        mi.Set("separator", (flags & kSeparator) != 0);
        m_menuItems.push_back(entry);
        if (CComPtr<IDispatch> sub = DispGetObj(entry, L"SubMenu")) mi.Set("items", MenuToJson(sub, depth + 1));
        items.Push(std::move(mi));
    }
    return items;
}

CComPtr<IDispatch> VWorldsBridge::ResolveTargetThing(const std::string& target) {
    if (!m_pWorld) return nullptr;
    std::string low = ToLowerAscii(target);
    if (low.empty() || low == "user" || low == "self" || low == "me") {
        if (!m_pUser) return nullptr;
        CComPtr<IDispatch> d;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
        return d;
    }
    if (low == "global") {
        CComPtr<IDispatch> wDisp;
        m_pWorld->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&wDisp));
        return DispGetObj(wDisp, L"Global");
    }
    if (low == "room" && m_pUser) {
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        return DispGetObj(uDisp, L"Container");
    }

    // Numeric ID lookup
    bool all_digits = !target.empty() && std::all_of(target.begin(), target.end(), [](unsigned char c) {
        return std::isdigit(c) != 0;
    });
    if (all_digits) {
        long id = std::atol(target.c_str());
        CComPtr<IThing> thing;
        if (SUCCEEDED(m_pWorld->get_ObjectByID(id, &thing)) && thing) {
            CComPtr<IDispatch> d;
            thing->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
            return d;
        }
    }

    // Direct lookup by name in current room & inventory
    if (m_pUser) {
        CComPtr<IDispatch> uDisp;
        m_pUser->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&uDisp));
        CComPtr<IDispatch> roomDisp = DispGetObj(uDisp, L"Container");
        if (roomDisp) {
            for (const auto& item : EnumCollectionDispatches(DispGetObj(roomDisp, L"Contents"))) {
                if (SameName(DispGetString(item, L"Name"), target)) return item;
            }
        }
        for (const auto& item : EnumCollectionDispatches(DispGetObj(uDisp, L"Contents"))) {
            if (SameName(DispGetString(item, L"Name"), target)) return item;
        }
    }

    // World-wide name lookup
    CComBSTR bName(Utf8ToWide(target).c_str());
    CComPtr<IThing> found;
    if (SUCCEEDED(m_pWorld->get_ObjectByName(bName, &found)) && found) {
        CComPtr<IDispatch> d;
        found->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
        return d;
    }
    return nullptr;
}

std::filesystem::path VWorldsBridge::GetAvatarStorePath() const {
    wchar_t appData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData))) {
        std::filesystem::path dir = std::filesystem::path(appData) / L"VWorlds";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir / L"avatars.json";
    }
    return "avatars.json";
}

wv2json::Value VWorldsBridge::ListAvatars() {
    std::ifstream ifs(GetAvatarStorePath(), std::ios::binary);
    if (ifs) {
        std::ostringstream oss;
        oss << ifs.rdbuf();
        wv2json::Value parsed;
        if (wv2json::Parse(oss.str(), &parsed) && parsed.IsArray()) {
            return parsed;
        }
    }
    wv2json::Value def = wv2json::Value::MakeArray();
    wv2json::Value a = wv2json::Value::MakeObject();
    a.Set("name", m_cfg.user.empty() ? "Explorer" : m_cfg.user);
    a.Set("sprite", "default.spr");
    a.Set("description", "A visitor to Virtual Worlds.");
    def.Push(std::move(a));
    return def;
}

wv2json::Value VWorldsBridge::CreateAvatar(const wv2json::Value& params, std::string* out_error) {
    std::string name = params.Get("name").AsString();
    if (name.empty()) {
        *out_error = "Avatar name is required";
        return wv2json::Value();
    }
    wv2json::Value list = ListAvatars();
    wv2json::Value entry = wv2json::Value::MakeObject();
    entry.Set("name", name);
    entry.Set("sprite", params.Get("sprite").AsStringOr("default.spr"));
    entry.Set("description", params.Get("description").AsStringOr(""));
    list.Push(entry);

    std::ofstream ofs(GetAvatarStorePath(), std::ios::binary | std::ios::trunc);
    if (ofs) {
        ofs << list.Dump();
    }
    return list;
}

wv2json::Value VWorldsBridge::EvalScript(const wv2json::Value& params, std::string* out_error) {
    std::string code = params.Get("code").AsString();
    std::string lang_str = ToLowerAscii(params.Get("language").AsStringOr("javascript"));
#ifdef VWORLDS_ENABLE_QUICKJS
    if (!m_qjs) {
        m_qjs = std::make_unique<vwscript::QjsRuntime>();
        if (!m_qjs->Initialize()) {
            *out_error = "Failed to initialize QuickJS-ng runtime";
            return wv2json::Value();
        }
    }
    if (m_pWorld) m_qjs->AddNamedComObject("World", m_pWorld);
    if (m_pUser) m_qjs->AddNamedComObject("User", m_pUser);
    if (m_pClient) m_qjs->AddNamedComObject("Client", m_pClient);

    vwscript::ScriptLanguage lang =
        (lang_str == "vbscript" || lang_str == "vbs")
            ? vwscript::ScriptLanguage::VBScript
            : vwscript::ScriptLanguage::JavaScript;

    VARIANT vres;
    VariantInit(&vres);
    HRESULT hr = m_qjs->EvalScriptletCom(code, lang, &vres, 2000);
    if (FAILED(hr)) {
        VariantClear(&vres);
        *out_error = m_qjs->GetLastError().message;
        return wv2json::Value();
    }
    wv2json::Value out = wv2json::Value::MakeObject();
    out.Set("language", lang_str);
    out.Set("value", VariantToJson(vres, 0));
    VariantClear(&vres);
    return out;
#else
    (void)code;
    (void)lang_str;
    *out_error = "QuickJS-ng script engine is disabled in this build";
    return wv2json::Value();
#endif
}

wv2json::Value VWorldsBridge::VariantToJson(const VARIANT& var, int depth) {
    if (depth > 4) return wv2json::Value("[MaxDepth]");
    VARTYPE vt = var.vt;
    if (vt & VT_BYREF) {
        VARTYPE base = vt & ~VT_BYREF;
        if (base == VT_VARIANT && var.pvarVal) return VariantToJson(*var.pvarVal, depth + 1);
        if (base == VT_I4 && var.plVal) return wv2json::Value(static_cast<int>(*var.plVal));
        if (base == VT_R8 && var.pdblVal) return wv2json::Value(*var.pdblVal);
        if (base == VT_BOOL && var.pboolVal) return wv2json::Value(*var.pboolVal != VARIANT_FALSE);
        if (base == VT_BSTR && var.pbstrVal) return wv2json::Value(BstrToUtf8(*var.pbstrVal));
    }
    if (vt & VT_ARRAY) {
        SAFEARRAY* psa = (vt & VT_BYREF) ? (var.pparray ? *var.pparray : nullptr) : var.parray;
        wv2json::Value arr = wv2json::Value::MakeArray();
        if (!psa) return arr;
        LONG lb = 0, ub = -1;
        if (SUCCEEDED(SafeArrayGetLBound(psa, 1, &lb)) &&
            SUCCEEDED(SafeArrayGetUBound(psa, 1, &ub))) {
            VARTYPE elem = vt & ~(VT_ARRAY | VT_BYREF);
            for (LONG i = lb; i <= ub; ++i) {
                if (elem == VT_VARIANT) {
                    VARIANT el;
                    VariantInit(&el);
                    if (SUCCEEDED(SafeArrayGetElement(psa, &i, &el))) {
                        arr.Push(VariantToJson(el, depth + 1));
                        VariantClear(&el);
                    }
                } else if (elem == VT_BSTR) {
                    BSTR b = nullptr;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &i, &b))) {
                        arr.Push(wv2json::Value(BstrToUtf8(b)));
                        SysFreeString(b);
                    }
                } else if (elem == VT_I4) {
                    LONG v = 0;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &i, &v))) arr.Push(wv2json::Value(static_cast<int>(v)));
                } else if (elem == VT_R8) {
                    double v = 0.0;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &i, &v))) arr.Push(wv2json::Value(v));
                }
            }
        }
        return arr;
    }
    switch (vt) {
        case VT_EMPTY:
        case VT_NULL:   return wv2json::Value(nullptr);
        case VT_BOOL:   return wv2json::Value(var.boolVal != VARIANT_FALSE);
        case VT_I2:     return wv2json::Value(static_cast<int>(var.iVal));
        case VT_I4:     return wv2json::Value(static_cast<int>(var.lVal));
        case VT_R4:     return wv2json::Value(static_cast<double>(var.fltVal));
        case VT_R8:     return wv2json::Value(var.dblVal);
        case VT_BSTR:   return wv2json::Value(BstrToUtf8(var.bstrVal));
        case VT_DISPATCH: {
            if (!var.pdispVal) return wv2json::Value(nullptr);
            // Unpack V-Worlds IPropertyList (used by OnTell, OnLogOff, OnShowDialog, etc.)
            // into a JSON array instead of summarizing it as an empty IThing.
            CComPtr<IPropertyList> pList;
            if (SUCCEEDED(var.pdispVal->QueryInterface(IID_IPropertyList,
                                                       reinterpret_cast<void**>(&pList))) && pList) {
                wv2json::Value arr = wv2json::Value::MakeArray();
                long count = 0;
                if (SUCCEEDED(pList->get_Count(&count))) {
                    if (count > 256) count = 256;
                    for (long i = 0; i < count; ++i) {
                        CComVariant item;
                        if (SUCCEEDED(pList->get_Property(i, &item))) {
                            arr.Push(VariantToJson(item, depth + 1));
                        } else {
                            CComPtr<IObjectProperty> pObj;
                            if (SUCCEEDED(pList->get_ObjectProperty(i, &pObj)) && pObj) {
                                CComPtr<IDispatch> pObjDisp;
                                if (SUCCEEDED(pObj->QueryInterface(IID_IDispatch,
                                                                   reinterpret_cast<void**>(&pObjDisp))) && pObjDisp) {
                                    arr.Push(SummarizeThing(pObjDisp));
                                } else {
                                    arr.Push(wv2json::Value(nullptr));
                                }
                            } else {
                                arr.Push(wv2json::Value(nullptr));
                            }
                        }
                    }
                }
                return arr;
            }
            return SummarizeThing(var.pdispVal);
        }
        default: {
            CComVariant tmp;
            if (SUCCEEDED(VariantChangeType(&tmp, const_cast<VARIANT*>(&var), 0, VT_BSTR)) && tmp.bstrVal) {
                return wv2json::Value(BstrToUtf8(tmp.bstrVal));
            }
            return wv2json::Value(nullptr);
        }
    }
}

void VWorldsBridge::JsonToVariant(const wv2json::Value& val, VARIANT* out) {
    VariantInit(out);
    switch (val.GetType()) {
        case wv2json::Value::Type::Null:
            out->vt = VT_EMPTY;
            break;
        case wv2json::Value::Type::Bool:
            out->vt = VT_BOOL;
            out->boolVal = val.AsBool() ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case wv2json::Value::Type::Number: {
            double d = val.AsNumber();
            int iv = static_cast<int>(d);
            if (static_cast<double>(iv) == d) {
                out->vt = VT_I4;
                out->lVal = iv;
            } else {
                out->vt = VT_R8;
                out->dblVal = d;
            }
            break;
        }
        case wv2json::Value::Type::String: {
            std::wstring ws = Utf8ToWide(val.AsString());
            out->vt = VT_BSTR;
            out->bstrVal = SysAllocStringLen(ws.data(), static_cast<UINT>(ws.size()));
            break;
        }
        default: {
            std::wstring ws = Utf8ToWide(val.Dump());
            out->vt = VT_BSTR;
            out->bstrVal = SysAllocStringLen(ws.data(), static_cast<UINT>(ws.size()));
            break;
        }
    }
}
