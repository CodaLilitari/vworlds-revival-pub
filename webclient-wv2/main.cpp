// webclient-wv2/main.cpp - Modern Microsoft Edge WebView2 host for V-Worlds
// Coexists alongside classic IE webclient.exe without modifying legacy 1999 assets.
// CLI: webclient-wv2.exe [--client mud|basic|authoring] [--server HOST] [--world NAME] [--user NAME] [--content PATH]

#ifndef _ATL_ALLOW_DEPRECATED_FUNCTIONS
#define _ATL_ALLOW_DEPRECATED_FUNCTIONS
#endif
#ifndef _AFXDLL
#define _AFXDLL
#endif

#include <afxwin.h>
#include <afxdisp.h>
#include <afxctl.h>
#include <atlbase.h>
#include <shellapi.h>
#include <shlobj.h>

CComModule _Module;
#include <atlcom.h>

#include <WebView2.h>
#include "vworlds_bridge.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

namespace {

constexpr UINT WM_WV2_POST_JSON = WM_APP + 101;

// VWRenderView CLSID ({44FAC783-0CA4-11D0-89A9-00A0C9054129})
const CLSID CLSID_VWRenderView =
    { 0x44fac783, 0x0ca4, 0x11d0, { 0x89, 0xa9, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 } };

// Vwsound CLSID ({05769B8C-A180-11D1-83E9-00C04FB6FA46})
const CLSID CLSID_Vwsound =
    { 0x05769b8c, 0xa180, 0x11d1, { 0x83, 0xe9, 0x00, 0xc0, 0x4f, 0xb6, 0xfa, 0x46 } };

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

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

// Lightweight COM callback helper (avoids WRL/MFC header conflicts)
template <typename Interface, typename... Args>
class ComCallback final : public Interface {
public:
    using Fn = std::function<HRESULT(Args...)>;
    explicit ComCallback(Fn fn) : m_ref(1), m_fn(std::move(fn)) {}

    STDMETHOD(QueryInterface)(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(Interface)) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return ++m_ref; }
    STDMETHOD_(ULONG, Release)() override {
        ULONG c = --m_ref;
        if (c == 0) delete this;
        return c;
    }
    STDMETHOD(Invoke)(Args... args) override {
        return m_fn ? m_fn(args...) : S_OK;
    }

private:
    std::atomic<ULONG> m_ref;
    Fn m_fn;
};

// The pages that may talk to the bridge, which can act as the user and run scripts: the ones that came
// with this program. The rest of vworlds.local is world content, and that comes from strangers.
bool IsClientPage(const wchar_t* uri) {
    static const wchar_t kClientPages[] = L"https://vworlds.local/Client-WV2/";
    return uri && _wcsnicmp(uri, kClientPages, wcslen(kClientPages)) == 0;
}

void OpenInBrowser(const wchar_t* uri) {
    if (uri && (_wcsnicmp(uri, L"https://", 8) == 0 || _wcsnicmp(uri, L"http://", 7) == 0) &&
        _wcsnicmp(uri, L"https://vworlds.local", 21) != 0) {
        ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// Paths are UTF-8 in this program, like all its text. std::filesystem's own 8-bit strings are in the code page.
std::string CanonicalUtf8(const std::filesystem::path& p) {
    std::error_code ec;
    std::filesystem::path full = std::filesystem::weakly_canonical(p, ec);
    return WideToUtf8((ec ? p : full).c_str());
}

std::string ResolveContentPath(const std::string& explicit_path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!explicit_path.empty() && fs::exists(Utf8ToWide(explicit_path), ec)) {
        return CanonicalUtf8(Utf8ToWide(explicit_path));
    }

    // Native registry view (NO hardcoded KEY_WOW64_32KEY so x64 reads native 64-bit hive!)
    HKEY roots[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    for (HKEY root : roots) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, L"Software\\Microsoft\\V-Worlds\\Paths", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            wchar_t buf[MAX_PATH] = {};
            DWORD cb = sizeof(buf);
            if (RegQueryValueExW(hKey, L"ContentPath", nullptr, nullptr,
                                 reinterpret_cast<LPBYTE>(buf), &cb) == ERROR_SUCCESS) {
                RegCloseKey(hKey);
                if (fs::exists(buf, ec)) return CanonicalUtf8(buf);
            } else {
                RegCloseKey(hKey);
            }
        }
    }

    // Fall back relative to executable directory
    wchar_t exeBuf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    fs::path exeDir = fs::path(exeBuf).parent_path();
    const fs::path candidates[] = {
        exeDir / L"content",
        exeDir / L".." / L"content",
        exeDir / L".." / L".." / L"content",
        fs::current_path() / L"content",
    };
    for (const auto& c : candidates) {
        if (fs::exists(c, ec)) return CanonicalUtf8(c);
    }
    return CanonicalUtf8(exeDir / L".." / L"content");
}

std::wstring GetWebView2UserDataFolder() {
    wchar_t appData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData))) {
        std::filesystem::path dir = std::filesystem::path(appData) / L"VWorlds" / L"WebView2";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir.wstring();
    }
    return L".\\WebView2UserData";
}

}  // namespace

class CWebView2Frame : public CFrameWnd {
public:
    explicit CWebView2Frame(const BridgeConfig& cfg) : m_cfg(cfg) {}

    BOOL CreateAndHost() {
        std::string title = "Microsoft Virtual Worlds (WebView2 - " + m_cfg.client_mode + ")";
        if (!Create(nullptr, title.c_str(),
                    WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                    CRect(60, 60, 1260, 860))) {
            return FALSE;
        }

        m_bridge = std::make_unique<VWorldsBridge>(
            m_cfg,
            [this](const std::string& json) { QueuePostJsonToWebView(json); },
            [this](const ViewportRect& rc) { ApplyViewportRect(rc); });

        // Option 1: docked native child HWND for 3D VWRenderView + hidden Vwsound in 3D modes
        if (m_cfg.client_mode != "mud") {
            CreateNativeControls();
        }

        InitWebView2();
        return TRUE;
    }

protected:
    void CreateNativeControls() {
        // Hidden initially until CSS ResizeObserver posts `viewportRect`
        BOOL ok3d = m_renderWnd.CreateControl(
            CLSID_VWRenderView,
            "VWRenderView",
            WS_CHILD | WS_CLIPSIBLINGS,
            CRect(0, 0, 1, 1),
            this,
            301);
        if (ok3d) {
            LPUNKNOWN pUnk = m_renderWnd.GetControlUnknown();
            if (pUnk) {
                CComPtr<IDispatch> d;
                if (SUCCEEDED(pUnk->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d))) && d) {
                    m_bridge->SetRenderViewDispatch(d);
                }
            }
        }

        BOOL okSnd = m_soundWnd.CreateControl(
            CLSID_Vwsound,
            "Vwsound",
            WS_CHILD,
            CRect(0, 0, 1, 1),
            this,
            302);
        if (okSnd) {
            LPUNKNOWN pUnk = m_soundWnd.GetControlUnknown();
            if (pUnk) {
                CComPtr<IDispatch> d;
                if (SUCCEEDED(pUnk->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d))) && d) {
                    m_bridge->SetSoundDispatch(d);
                }
            }
        }
    }

    void ApplyViewportRect(const ViewportRect& rc) {
        if (!m_renderWnd.m_hWnd) return;
        if (!rc.visible || rc.width <= 0 || rc.height <= 0) {
            m_renderWnd.ShowWindow(SW_HIDE);
            return;
        }
        m_renderWnd.SetWindowPos(&CWnd::wndTop, rc.x, rc.y, rc.width, rc.height,
                                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    void InitWebView2() {
        std::wstring userData = GetWebView2UserDataFolder();
        auto* envHandler = new ComCallback<
            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            HRESULT, ICoreWebView2Environment*>(
            [this](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(hr) || !env) {
                    AfxMessageBox("Failed to initialize Microsoft Edge WebView2 Runtime.\n"
                                  "Ensure the Evergreen WebView2 Runtime is installed.");
                    return hr;
                }
                m_env = env;
                auto* ctrlHandler = new ComCallback<
                    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                    HRESULT, ICoreWebView2Controller*>(
                    [this](HRESULT chr, ICoreWebView2Controller* controller) -> HRESULT {
                        if (FAILED(chr) || !controller) return chr;
                        OnWebViewReady(controller);
                        return S_OK;
                    });
                HRESULT r = m_env->CreateCoreWebView2Controller(m_hWnd, ctrlHandler);
                ctrlHandler->Release();
                return r;
            });

        HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, userData.c_str(), nullptr, envHandler);
        envHandler->Release();
        if (FAILED(hr)) {
            AfxMessageBox("CreateCoreWebView2EnvironmentWithOptions failed.");
        }
    }

    void OnWebViewReady(ICoreWebView2Controller* controller) {
        m_controller = controller;
        m_controller->get_CoreWebView2(&m_webView);
        if (!m_webView) return;

        CRect rc;
        GetClientRect(&rc);
        m_controller->put_Bounds(rc);

        // Map virtual host `https://vworlds.local/` -> local ContentPath
        CComPtr<ICoreWebView2_3> webView3;
        if (SUCCEEDED(m_webView->QueryInterface(__uuidof(ICoreWebView2_3),
                                                reinterpret_cast<void**>(&webView3))) && webView3) {
            std::wstring wContent = Utf8ToWide(m_cfg.content_path);
            webView3->SetVirtualHostNameToFolderMapping(
                L"vworlds.local",
                wContent.c_str(),
                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
        }
        KeepToClientPages();

        // Receive JSON-RPC messages from JS
        auto* msgHandler = new ComCallback<
            ICoreWebView2WebMessageReceivedEventHandler,
            ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
            [this](ICoreWebView2* /*sender*/, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                LPWSTR source = nullptr;
                const bool ours = SUCCEEDED(args->get_Source(&source)) && IsClientPage(source);
                CoTaskMemFree(source);
                if (!ours) return S_OK;
                LPWSTR rawJson = nullptr;
                if (SUCCEEDED(args->get_WebMessageAsJson(&rawJson)) && rawJson) {
                    std::string utf8 = WideToUtf8(rawJson);
                    CoTaskMemFree(rawJson);
                    if (m_bridge) m_bridge->HandleMessageJson(utf8);
                }
                return S_OK;
            });
        EventRegistrationToken tok{};
        m_webView->add_WebMessageReceived(msgHandler, &tok);
        msgHandler->Release();

        std::string mode = m_cfg.client_mode;
        if (mode != "mud" && mode != "basic" && mode != "authoring") mode = "basic";
        std::wstring url = L"https://vworlds.local/Client-WV2/" + Utf8ToWide(mode) + L"/index.html";
        m_webView->Navigate(url.c_str());
    }

    // This window shows the client and nothing else. A link that the user follows opens in their browser.
    void KeepToClientPages() {
        CComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(m_webView->get_Settings(&settings)) && settings) {
            settings->put_AreHostObjectsAllowed(FALSE);
        }
        EventRegistrationToken token{};
        auto* onNavigate = new ComCallback<
            ICoreWebView2NavigationStartingEventHandler,
            ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(
            [](ICoreWebView2* /*sender*/, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                LPWSTR uri = nullptr;
                BOOL byUser = FALSE;
                args->get_Uri(&uri);
                args->get_IsUserInitiated(&byUser);
                if (!IsClientPage(uri)) {
                    args->put_Cancel(TRUE);
                    if (byUser) OpenInBrowser(uri);
                }
                CoTaskMemFree(uri);
                return S_OK;
            });
        m_webView->add_NavigationStarting(onNavigate, &token);
        onNavigate->Release();
        auto* onNewWindow = new ComCallback<
            ICoreWebView2NewWindowRequestedEventHandler,
            ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
            [](ICoreWebView2* /*sender*/, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                LPWSTR uri = nullptr;
                BOOL byUser = FALSE;
                args->get_Uri(&uri);
                args->get_IsUserInitiated(&byUser);
                args->put_Handled(TRUE);
                if (byUser) OpenInBrowser(uri);
                CoTaskMemFree(uri);
                return S_OK;
            });
        m_webView->add_NewWindowRequested(onNewWindow, &token);
        onNewWindow->Release();
    }

    void QueuePostJsonToWebView(const std::string& json) {
        {
            std::lock_guard<std::mutex> lk(m_queueMu);
            m_pendingJson.push(json);
        }
        if (m_hWnd) {
            ::PostMessageW(m_hWnd, WM_WV2_POST_JSON, 0, 0);
        }
    }

    afx_msg LRESULT OnPostJson(WPARAM, LPARAM) {
        std::queue<std::string> batch;
        {
            std::lock_guard<std::mutex> lk(m_queueMu);
            std::swap(batch, m_pendingJson);
        }
        while (!batch.empty()) {
            if (m_webView) {
                std::wstring w = Utf8ToWide(batch.front());
                m_webView->PostWebMessageAsJson(w.c_str());
            }
            batch.pop();
        }
        return 0;
    }

    afx_msg void OnSize(UINT nType, int cx, int cy) {
        CFrameWnd::OnSize(nType, cx, cy);
        if (m_controller) {
            RECT rc{ 0, 0, cx, cy };
            m_controller->put_Bounds(rc);
        }
    }

    afx_msg void OnDestroy() {
        // Destroy Vwsound BEFORE VWRenderView (Vwsound holds RenderRoot -> VWRenderView),
        // then tear down VWClient and WebView2.
        if (m_soundWnd.m_hWnd) m_soundWnd.DestroyWindow();
        if (m_renderWnd.m_hWnd) m_renderWnd.DestroyWindow();
        if (m_bridge) {
            m_bridge->Shutdown();
            m_bridge.reset();
        }
        if (m_controller) {
            m_controller->Close();
            m_controller.Release();
        }
        m_webView.Release();
        m_env.Release();
        CFrameWnd::OnDestroy();
    }

    DECLARE_MESSAGE_MAP()

private:
    BridgeConfig m_cfg;
    std::unique_ptr<VWorldsBridge> m_bridge;

    CWnd m_renderWnd;
    CWnd m_soundWnd;

    CComPtr<ICoreWebView2Environment> m_env;
    CComPtr<ICoreWebView2Controller> m_controller;
    CComPtr<ICoreWebView2> m_webView;

    std::mutex m_queueMu;
    std::queue<std::string> m_pendingJson;
};

BEGIN_MESSAGE_MAP(CWebView2Frame, CFrameWnd)
    ON_WM_SIZE()
    ON_WM_DESTROY()
    ON_MESSAGE(WM_WV2_POST_JSON, OnPostJson)
END_MESSAGE_MAP()

class CWebClientWv2App : public CWinApp {
public:
    BOOL InitInstance() override {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        AfxEnableControlContainer();
        _Module.Init(nullptr, m_hInstance);

        BridgeConfig cfg;
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                std::string flag = WideToUtf8(argv[i]);
                std::string val = WideToUtf8(argv[i + 1]);
                if (flag == "--client") { cfg.client_mode = val; ++i; }
                else if (flag == "--server") { cfg.server = val; ++i; }
                else if (flag == "--world") { cfg.world = val; ++i; }
                else if (flag == "--user") { cfg.user = val; ++i; }
                else if (flag == "--content") { cfg.content_path = val; ++i; }
            }
            LocalFree(argv);
        }
        cfg.content_path = ResolveContentPath(cfg.content_path);

        auto* pFrame = new CWebView2Frame(cfg);
        if (!pFrame->CreateAndHost()) {
            delete pFrame;
            return FALSE;
        }
        m_pMainWnd = pFrame;
        return TRUE;
    }

    int ExitInstance() override {
        _Module.Term();
        CoUninitialize();
        return CWinApp::ExitInstance();
    }
};

CWebClientWv2App theApp;
