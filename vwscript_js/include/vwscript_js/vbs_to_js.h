#pragma once

#include <string>
#include <vector>

namespace vwscript {

struct TranspileOptions {
    // Emit export registration into globalThis.__vbs_exports for case-insensitive
    // C++ InvokeByName() lookup.
    bool register_exports = true;
    // Wrap single-expression evaluation (for InvokeScriptlet expression mode).
    bool expression_mode = false;
    // Optional source filename for diagnostic messages.
    std::string filename;
};

struct TranspileResult {
    bool ok = false;
    std::string js_code;
    std::string error_message;
    int error_line = 0;
    int error_col = 0;
    std::string detected_engine;             // From $ENGINE=... directive if present
    std::vector<std::string> includes;       // From $INCLUDE=... or #include directives
    std::vector<std::string> procedures;     // Top-level Sub/Function names (lowercase)
};

// Transpiles V-Worlds in-world VBScript source (UTF-8 or CP1252) to JavaScript
// targeting QuickJS-ng with the __vbs_* runtime prelude installed by QjsRuntime.
TranspileResult TranspileVBScriptToJS(const std::string& vbs_source,
                                      const TranspileOptions& options = {});

// Returns true if the given identifier (ASCII) is a JS reserved word that
// needs escaping when emitted as a local/global variable or parameter name.
bool IsJsReservedIdentifier(const std::string& lower_ident);

// Canonicalizes a VBScript identifier to a safe lowercase JS identifier.
std::string MangleVbsIdentifier(const std::string& ident);

// Converts CP1252 / Latin-1 raw bytes into valid UTF-8 (preserving already-valid UTF-8).
std::string EnsureUtf8(const std::string& raw);

}  // namespace vwscript
