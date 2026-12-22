#pragma once

#include "json_mini.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <atlbase.h>
#include <atlcom.h>

#include <vwclient.h>
#include <vwobject.h>
#include <vwprop.h>

#ifdef VWORLDS_ENABLE_QUICKJS
namespace vwscript { class QjsRuntime; }
#endif

struct BridgeConfig {
    std::string client_mode = "basic";  // mud | basic | authoring
    std::string server = "localhost";
    std::string world;
    std::string user = "Explorer";
    std::string content_path;
};

struct ViewportRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool visible = false;
};

class VWorldsBridge {
public:
    using EmitJsonCallback = std::function<void(const std::string& json_utf8)>;
    using ViewportRectCallback = std::function<void(const ViewportRect& rect)>;

    VWorldsBridge(const BridgeConfig& cfg,
                  EmitJsonCallback emit_cb,
                  ViewportRectCallback viewport_cb);
    ~VWorldsBridge();

    VWorldsBridge(const VWorldsBridge&) = delete;
    VWorldsBridge& operator=(const VWorldsBridge&) = delete;

    // Attach optional docked 3D renderer and audio OCX IDispatch instances
    void SetRenderViewDispatch(IDispatch* pdisp);
    void SetSoundDispatch(IDispatch* pdisp);

    // Initialize VWSYSTEM.Client.1 and advise IVWClientSite
    bool InitializeClient(std::string* out_error = nullptr);
    void Shutdown();

    // Handle an incoming JSON message from WebView2 (either JSON-RPC request or notification)
    void HandleMessageJson(const std::string& json_utf8);

    // Emit a structured event notification to WebView2
    void EmitEvent(const std::string& event_name, const wv2json::Value& payload);

    // Event sink callbacks forwarded from IVWClientSite
    void OnClientConnect(IWorld* pWorld);
    void OnClientDisconnect(IWorld* pWorld);
    void OnClientUserConnect(IThing* pThing);
    void OnClientUserDisconnect(IThing* pThing);
    void OnClientUserReconnect(IVWClient* pNewClient, IWorld* pNewWorld, IThing* pNewThing);
    void OnClientTrace(BSTR bstr);
    void OnClientReport(BSTR bstr, long lVal);
    void OnClientUIEvent(IThing* pThing, BSTR bstrEventName, VARIANT varArg);

    bool IsConnected() const { return m_connected; }
    const BridgeConfig& Config() const { return m_cfg; }

private:
    class ClientSiteSink;

    wv2json::Value DispatchRpc(const std::string& method,
                               const wv2json::Value& params,
                               std::string* out_error);

    wv2json::Value BuildConfigJson() const;
    wv2json::Value BuildRoomSnapshot();
    wv2json::Value BuildWorldTree();
    wv2json::Value InspectThing(const std::string& target);
    wv2json::Value GetThingMenu(const std::string& target);
    wv2json::Value MenuToJson(IDispatch* menu, int depth);
    wv2json::Value ListAvatars();
    wv2json::Value CreateAvatar(const wv2json::Value& params, std::string* out_error);
    wv2json::Value EvalScript(const wv2json::Value& params, std::string* out_error);

    bool PlaceCamera(int mode);
    CComPtr<IDispatch> ResolveTargetThing(const std::string& target);
    void AttachRendererAndSound();
    void DetachRendererAndSound();
    void LeaveWorld();
    std::filesystem::path GetAvatarStorePath() const;

    // COM IDispatch & VARIANT helpers (resolves ByRef, SAFEARRAY, IEnumVARIANT natively)
    static wv2json::Value VariantToJson(const VARIANT& var, int depth = 0);
    static void JsonToVariant(const wv2json::Value& val, VARIANT* out);
    static wv2json::Value SummarizeThing(IDispatch* pThingDisp);

    BridgeConfig m_cfg;
    EmitJsonCallback m_emitCb;
    ViewportRectCallback m_viewportCb;

    CComPtr<IVWClient> m_pClient;
    CComPtr<IWorld> m_pWorld;
    CComPtr<IThing> m_pUser;
    CComPtr<IDispatch> m_pRenderView;
    CComPtr<IDispatch> m_pSound;

    // The items of the menu that was asked for last, so that one of them can be chosen.
    std::vector<CComPtr<IDispatch>> m_menuItems;

    ClientSiteSink* m_pSink = nullptr;
    DWORD m_dwSinkCookie = 0;
    bool m_connected = false;
    bool m_soundEnabled = true;

#ifdef VWORLDS_ENABLE_QUICKJS
    std::unique_ptr<vwscript::QjsRuntime> m_qjs;
#endif
};
