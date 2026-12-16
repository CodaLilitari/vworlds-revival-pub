#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#if !defined(_WINDOWS_) && !defined(__AFXWIN_H__)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <oaidl.h>
#include <oleauto.h>
#endif

namespace vwscript {

enum class ScriptLanguage {
    Auto,
    VBScript,
    JavaScript,
};

struct RuntimeError {
    bool has_error = false;
    bool timed_out = false;
    std::string message;
    std::string stack;
    int line = 0;
};

// Lightweight embedded QuickJS-ng scripting host with:
//  - VBScript runtime builtins prelude (Len, Left, Right, Mid, InStr, ...)
//  - Cooperative watchdog timeout via JS_SetInterruptHandler (default 2000 ms)
//  - Case-insensitive procedure lookup & invocation
//  - On Windows: full COM IDispatch <-> JSValue proxy with SAFEARRAY & IEnumVARIANT bridging
class QjsRuntime {
public:
    QjsRuntime();
    ~QjsRuntime();

    QjsRuntime(const QjsRuntime&) = delete;
    QjsRuntime& operator=(const QjsRuntime&) = delete;

    bool Initialize();
    void Close();
    bool IsInitialized() const;

    // Default watchdog timeout in milliseconds (<= 0 disables timeout).
    void SetDefaultTimeoutMs(int timeout_ms);
    int GetDefaultTimeoutMs() const;

    // Load & execute source code (VBScript is automatically transpiled to JS).
    bool LoadCode(const std::string& code,
                  ScriptLanguage lang = ScriptLanguage::Auto,
                  const std::string& filename = "<script>",
                  int timeout_ms = -1);

    // Load & execute a file on disk (supports $INCLUDE recursion and .vbs/.scr/.js detection).
    bool LoadFile(const std::string& path,
                  ScriptLanguage lang = ScriptLanguage::Auto,
                  int timeout_ms = -1);

    // Syntax-check / compile JS code into bytecode without executing top-level statements.
    bool CompileCheckJS(const std::string& js_code,
                        const std::string& filename = "<check>");

    // Evaluate a snippet (JS or transpiled VBS) and return stringified result.
    bool EvalToString(const std::string& code,
                      ScriptLanguage lang,
                      std::string* out_result,
                      int timeout_ms = -1);

    // Invoke a top-level JS/VBS function by name (case-insensitive) with JSON-encoded args.
    bool CallFunctionJson(const std::string& name,
                          const std::vector<std::string>& json_args,
                          std::string* out_json_result = nullptr,
                          int timeout_ms = -1);

    // Register a global JS object parsed from JSON (useful in tests & cross-platform mocks).
    bool SetGlobalJson(const std::string& name, const std::string& json_expr);

    // Register a C++ callback exposed as a global function (for cross-platform mock hosts).
    using HostCallback = std::function<std::string(const std::vector<std::string>& args)>;
    bool RegisterHostCallback(const std::string& name, HostCallback cb);

    // Returns true if a global or exported procedure with `name` (case-insensitive) exists.
    bool HasProcedure(const std::string& name) const;

    // List all exported/registered procedure names (lowercase).
    std::vector<std::string> ListProcedures() const;

    const RuntimeError& GetLastError() const;
    void ClearError();

#ifdef _WIN32
    // Bind a COM IDispatch* (or IUnknown* QI'd to IDispatch) as a named global item
    // (bound under both original casing and lowercase for VBScript case-insensitivity).
    bool AddNamedComObject(const std::string& name, IUnknown* punk);

    // Invoke a procedure by name using COM DISPPARAMS (note: DISPPARAMS::rgvarg is reversed).
    HRESULT InvokeByNameCom(const std::wstring& name,
                            DISPPARAMS* pdispparams,
                            VARIANT* pvarResult,
                            int timeout_ms = -1);

    // Evaluate a VBScript or JavaScript scriptlet and return a COM VARIANT.
    HRESULT EvalScriptletCom(const std::string& code,
                             ScriptLanguage lang,
                             VARIANT* pvarResult,
                             int timeout_ms = -1);

    // Resolve a procedure name to a synthetic DISPID (for InvokeByDispID compatibility).
    bool GetDispIdForName(const std::wstring& name, DISPID* out_dispid);
    HRESULT InvokeByDispIdCom(DISPID dispid,
                              DISPPARAMS* pdispparams,
                              VARIANT* pvarResult,
                              int timeout_ms = -1);
#endif

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Helper: checks VWORLDS_SCRIPT_ENGINE environment variable ("quickjs" / "vbs" / "auto").
std::string GetConfiguredScriptEngineMode();

}  // namespace vwscript
