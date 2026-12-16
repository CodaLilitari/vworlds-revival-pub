#include "vwscript_js/vbs_to_js.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace vwscript {

namespace {

std::string ToLowerAscii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool IsIdentStart(unsigned char c) {
    return std::isalpha(c) || c == '_';
}

bool IsIdentChar(unsigned char c) {
    return std::isalnum(c) || c == '_';
}

bool IsHexDigit(unsigned char c) {
    return std::isxdigit(c) != 0;
}

bool IsOctDigit(unsigned char c) {
    return c >= '0' && c <= '7';
}

bool IsValidUtf8(const std::string& s) {
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            ++i;
        } else if ((c & 0xE0) == 0xC0) {
            if (i + 1 >= n || (static_cast<unsigned char>(s[i + 1]) & 0xC0) != 0x80 || c < 0xC2)
                return false;
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            if (i + 2 >= n) return false;
            unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
            unsigned char c2 = static_cast<unsigned char>(s[i + 2]);
            if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80) return false;
            if (c == 0xE0 && c1 < 0xA0) return false;
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            if (i + 3 >= n) return false;
            unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
            unsigned char c2 = static_cast<unsigned char>(s[i + 2]);
            unsigned char c3 = static_cast<unsigned char>(s[i + 3]);
            if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 || (c3 & 0xC0) != 0x80) return false;
            if (c > 0xF4 || (c == 0xF0 && c1 < 0x90) || (c == 0xF4 && c1 >= 0x90)) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

void AppendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string EscapeJsString(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 2);
    out.push_back('"');
    for (unsigned char c : raw) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\0': out += "\\0"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\x%02x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

const std::unordered_set<std::string>& JsReservedWords() {
    static const std::unordered_set<std::string> kSet = {
        "arguments", "await", "break", "case", "catch", "class", "const", "continue",
        "debugger", "default", "delete", "do", "else", "enum", "eval", "export",
        "extends", "false", "finally", "for", "function", "if", "implements", "import",
        "in", "instanceof", "interface", "let", "new", "null", "package", "private",
        "protected", "public", "return", "static", "super", "switch", "this", "throw",
        "true", "try", "typeof", "var", "void", "while", "with", "yield",
    };
    return kSet;
}

const std::unordered_set<std::string>& VbsBuiltinFunctions() {
    static const std::unordered_set<std::string> kSet = {
        "len", "left", "right", "mid", "instr", "instrrev",
        "ucase", "lcase", "trim", "ltrim", "rtrim", "space", "string",
        "strreverse", "strcomp", "replace", "split", "join",
        "chr", "chrw", "asc", "ascw", "hex", "oct",
        "cstr", "cint", "clng", "cdbl", "csng", "cbool", "cbyte", "cdate",
        "isempty", "isnull", "isobject", "isnumeric", "isarray", "isdate",
        "typename", "vartype",
        "array", "ubound", "lbound",
        "int", "fix", "abs", "sqr", "sin", "cos", "tan", "atn", "exp", "log",
        "sgn", "round", "rnd", "randomize",
        "now", "date", "time", "timer", "year", "month", "day", "hour", "minute", "second",
        "rgb", "msgbox", "inputbox", "createobject",
    };
    return kSet;
}

const std::unordered_set<std::string>& VbsZeroArgBuiltins() {
    static const std::unordered_set<std::string> kSet = {
        "rnd", "now", "date", "time", "timer",
    };
    return kSet;
}

const std::unordered_map<std::string, std::string>& VbsBuiltinConstants() {
    static const std::unordered_map<std::string, std::string> kMap = {
        {"vbcrlf", "\"\\r\\n\""},
        {"vbcr", "\"\\r\""},
        {"vblf", "\"\\n\""},
        {"vbnewline", "\"\\r\\n\""},
        {"vbtab", "\"\\t\""},
        {"vbnullstring", "\"\""},
        {"vbnullchar", "\"\\0\""},
        {"vbformfeed", "\"\\f\""},
        {"vbverticaltab", "\"\\v\""},
        {"vbbinarycompare", "0"},
        {"vbtextcompare", "1"},
        {"vbobjecterror", "-2147221504"},
        {"vbempty", "0"},
        {"vbnull", "1"},
        {"vbinteger", "2"},
        {"vblong", "3"},
        {"vbsingle", "4"},
        {"vbdouble", "5"},
        {"vbcurrency", "6"},
        {"vbdate", "7"},
        {"vbstring", "8"},
        {"vbobject", "9"},
        {"vberror", "10"},
        {"vbboolean", "11"},
        {"vbvariant", "12"},
        {"vbdataobject", "13"},
        {"vbdecimal", "14"},
        {"vbbyte", "17"},
        {"vbarray", "8192"},
    };
    return kMap;
}

enum class TokKind {
    Eof,
    Newline,
    Colon,
    Ident,
    Number,
    String,
    DateLit,
    LParen,
    RParen,
    Comma,
    Dot,
    Plus,
    Minus,
    Star,
    Slash,
    Backslash,
    Caret,
    Amp,
    Eq,
    Neq,
    Lt,
    Le,
    Gt,
    Ge,
};

struct Token {
    TokKind kind = TokKind::Eof;
    std::string text;
    std::string lower;
    int line = 1;
    int col = 1;
};

struct PreprocessOutput {
    std::string source;
    std::string detected_engine;
    std::vector<std::string> includes;
};

std::string TrimWhitespace(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

std::string UnquoteArg(const std::string& s) {
    std::string t = TrimWhitespace(s);
    if (t.size() >= 2) {
        if ((t.front() == '"' && t.back() == '"') ||
            (t.front() == '\'' && t.back() == '\'') ||
            (t.front() == '<' && t.back() == '>')) {
            return t.substr(1, t.size() - 2);
        }
    }
    return t;
}

// Extracts $ENGINE=, $INCLUDE=, and #include directives, normalizes CRLF to LF,
// and joins VBScript line continuations (`_` before newline).
PreprocessOutput PreprocessVbs(const std::string& utf8_src) {
    PreprocessOutput out;

    // Step 1: normalize CRLF/CR to LF and process line-leading directives.
    std::string normalized;
    normalized.reserve(utf8_src.size());
    size_t i = 0;
    const size_t n = utf8_src.size();
    while (i < n) {
        size_t line_start = i;
        while (i < n && utf8_src[i] != '\n' && utf8_src[i] != '\r') ++i;
        std::string line = utf8_src.substr(line_start, i - line_start);
        if (i < n && utf8_src[i] == '\r') ++i;
        if (i < n && utf8_src[i] == '\n') ++i;

        std::string trimmed = TrimWhitespace(line);
        std::string lower_trim = ToLowerAscii(trimmed);

        if (lower_trim.rfind("$engine", 0) == 0) {
            size_t eq = trimmed.find('=');
            if (eq != std::string::npos) {
                out.detected_engine = UnquoteArg(trimmed.substr(eq + 1));
            }
            normalized.push_back('\n');
            continue;
        }
        if (lower_trim.rfind("$include", 0) == 0) {
            size_t eq = trimmed.find('=');
            if (eq != std::string::npos) {
                out.includes.push_back(UnquoteArg(trimmed.substr(eq + 1)));
            }
            normalized.push_back('\n');
            continue;
        }
        if (lower_trim.rfind("#include", 0) == 0) {
            std::string arg = TrimWhitespace(trimmed.substr(8));
            if (!arg.empty()) {
                out.includes.push_back(UnquoteArg(arg));
            }
            normalized.push_back('\n');
            continue;
        }

        normalized += line;
        normalized.push_back('\n');
    }

    // Step 2: join VBScript line continuations `_` before newline outside strings/comments.
    std::string joined;
    joined.reserve(normalized.size());
    bool in_string = false;
    bool in_comment = false;
    const size_t m = normalized.size();
    for (size_t pos = 0; pos < m; ++pos) {
        char c = normalized[pos];
        if (c == '\n') {
            in_string = false;
            in_comment = false;
            joined.push_back('\n');
            continue;
        }
        if (in_comment) {
            joined.push_back(c);
            continue;
        }
        if (in_string) {
            joined.push_back(c);
            if (c == '"') {
                if (pos + 1 < m && normalized[pos + 1] == '"') {
                    joined.push_back('"');
                    ++pos;
                } else {
                    in_string = false;
                }
            }
            continue;
        }
        if (c == '"') {
            in_string = true;
            joined.push_back(c);
            continue;
        }
        if (c == '\'') {
            in_comment = true;
            joined.push_back(c);
            continue;
        }
        if (c == '_') {
            bool prev_is_ident = !joined.empty() && IsIdentChar(static_cast<unsigned char>(joined.back()));
            if (!prev_is_ident) {
                size_t scan = pos + 1;
                while (scan < m && (normalized[scan] == ' ' || normalized[scan] == '\t')) ++scan;
                if (scan < m && normalized[scan] == '\n') {
                    // Join continuation: replace `_ ... \n` with a space.
                    joined.push_back(' ');
                    pos = scan;
                    continue;
                }
            }
        }
        joined.push_back(c);
    }

    out.source = std::move(joined);
    return out;
}

struct LexResult {
    bool ok = true;
    std::vector<Token> tokens;
    std::string error;
    int error_line = 0;
    int error_col = 0;
};

LexResult LexVbs(const std::string& src) {
    LexResult res;
    int line = 1;
    int col = 1;
    size_t i = 0;
    const size_t n = src.size();

    auto prev_kind = [&]() -> TokKind {
        return res.tokens.empty() ? TokKind::Newline : res.tokens.back().kind;
    };

    while (i < n) {
        unsigned char c = static_cast<unsigned char>(src[i]);

        // Horizontal whitespace
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
            ++i;
            ++col;
            continue;
        }

        // Newline
        if (c == '\n') {
            if (!res.tokens.empty() && res.tokens.back().kind != TokKind::Newline) {
                res.tokens.push_back({TokKind::Newline, "\n", "\n", line, col});
            }
            ++i;
            ++line;
            col = 1;
            continue;
        }

        // Single-quote comment
        if (c == '\'') {
            while (i < n && src[i] != '\n') ++i;
            continue;
        }

        // String literal
        if (c == '"') {
            int start_line = line;
            int start_col = col;
            ++i;
            ++col;
            std::string val;
            bool closed = false;
            while (i < n && src[i] != '\n') {
                if (src[i] == '"') {
                    if (i + 1 < n && src[i + 1] == '"') {
                        val.push_back('"');
                        i += 2;
                        col += 2;
                    } else {
                        ++i;
                        ++col;
                        closed = true;
                        break;
                    }
                } else {
                    val.push_back(src[i]);
                    ++i;
                    ++col;
                }
            }
            if (!closed) {
                res.ok = false;
                res.error = "Unterminated string literal";
                res.error_line = start_line;
                res.error_col = start_col;
                return res;
            }
            res.tokens.push_back({TokKind::String, val, "", start_line, start_col});
            continue;
        }

        // Date literal #...#
        if (c == '#') {
            int start_line = line;
            int start_col = col;
            ++i;
            ++col;
            std::string val;
            bool closed = false;
            while (i < n && src[i] != '\n') {
                if (src[i] == '#') {
                    ++i;
                    ++col;
                    closed = true;
                    break;
                }
                val.push_back(src[i]);
                ++i;
                ++col;
            }
            if (!closed) {
                res.ok = false;
                res.error = "Unterminated date literal";
                res.error_line = start_line;
                res.error_col = start_col;
                return res;
            }
            res.tokens.push_back({TokKind::DateLit, val, "", start_line, start_col});
            continue;
        }

        // Hex (&H...) / Octal (&O...) literal vs `&` string concatenation
        if (c == '&') {
            int start_col = col;
            if (i + 2 < n && (src[i + 1] == 'H' || src[i + 1] == 'h') &&
                IsHexDigit(static_cast<unsigned char>(src[i + 2]))) {
                size_t j = i + 2;
                while (j < n && IsHexDigit(static_cast<unsigned char>(src[j]))) ++j;
                std::string digits = src.substr(i + 2, j - (i + 2));
                if (j < n && src[j] == '&') ++j;  // optional long suffix
                res.tokens.push_back({TokKind::Number, "0x" + digits, "", line, start_col});
                col += static_cast<int>(j - i);
                i = j;
                continue;
            }
            if (i + 2 < n && (src[i + 1] == 'O' || src[i + 1] == 'o') &&
                IsOctDigit(static_cast<unsigned char>(src[i + 2]))) {
                size_t j = i + 2;
                while (j < n && IsOctDigit(static_cast<unsigned char>(src[j]))) ++j;
                std::string digits = src.substr(i + 2, j - (i + 2));
                if (j < n && src[j] == '&') ++j;
                res.tokens.push_back({TokKind::Number, "0o" + digits, "", line, start_col});
                col += static_cast<int>(j - i);
                i = j;
                continue;
            }
            res.tokens.push_back({TokKind::Amp, "&", "&", line, start_col});
            ++i;
            ++col;
            continue;
        }

        // Numbers (including leading-dot decimals like `.014`; member names never start with a digit)
        if (std::isdigit(c) ||
            (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(src[i + 1])))) {
            int start_col = col;
            size_t j = i;
            bool has_dot = false;
            while (j < n) {
                unsigned char ch = static_cast<unsigned char>(src[j]);
                if (std::isdigit(ch)) {
                    ++j;
                } else if (ch == '.' && !has_dot) {
                    has_dot = true;
                    ++j;
                } else {
                    break;
                }
            }
            if (j < n && (src[j] == 'e' || src[j] == 'E')) {
                size_t k = j + 1;
                if (k < n && (src[k] == '+' || src[k] == '-')) ++k;
                if (k < n && std::isdigit(static_cast<unsigned char>(src[k]))) {
                    while (k < n && std::isdigit(static_cast<unsigned char>(src[k]))) ++k;
                    j = k;
                }
            }
            std::string num = src.substr(i, j - i);
            if (num[0] == '.') num = "0" + num;
            res.tokens.push_back({TokKind::Number, num, "", line, start_col});
            col += static_cast<int>(j - i);
            i = j;
            continue;
        }

        // Escaped bracket identifier [foo bar]
        if (c == '[') {
            int start_col = col;
            size_t j = i + 1;
            while (j < n && src[j] != ']' && src[j] != '\n') ++j;
            if (j < n && src[j] == ']') {
                std::string id = src.substr(i + 1, j - (i + 1));
                res.tokens.push_back({TokKind::Ident, id, ToLowerAscii(id), line, start_col});
                col += static_cast<int>((j + 1) - i);
                i = j + 1;
                continue;
            }
        }

        // Identifiers & keywords (including REM comment)
        if (IsIdentStart(c)) {
            int start_col = col;
            size_t j = i + 1;
            while (j < n && IsIdentChar(static_cast<unsigned char>(src[j]))) ++j;
            std::string id = src.substr(i, j - i);
            std::string low = ToLowerAscii(id);

            // Handle `Rem` comment at statement start (after newline/colon/then/else)
            if (low == "rem") {
                bool stmt_pos = res.tokens.empty() ||
                                prev_kind() == TokKind::Newline ||
                                prev_kind() == TokKind::Colon ||
                                (prev_kind() == TokKind::Ident &&
                                 (res.tokens.back().lower == "then" || res.tokens.back().lower == "else"));
                if (stmt_pos && (j >= n || !IsIdentChar(static_cast<unsigned char>(src[j])))) {
                    while (i < n && src[i] != '\n') ++i;
                    continue;
                }
            }

            res.tokens.push_back({TokKind::Ident, id, low, line, start_col});
            col += static_cast<int>(j - i);
            i = j;
            continue;
        }

        // Two-character relational operators
        if (c == '<' && i + 1 < n) {
            if (src[i + 1] == '>') {
                res.tokens.push_back({TokKind::Neq, "<>", "<>", line, col});
                i += 2; col += 2; continue;
            }
            if (src[i + 1] == '=') {
                res.tokens.push_back({TokKind::Le, "<=", "<=", line, col});
                i += 2; col += 2; continue;
            }
        }
        if (c == '>' && i + 1 < n && src[i + 1] == '=') {
            res.tokens.push_back({TokKind::Ge, ">=", ">=", line, col});
            i += 2; col += 2; continue;
        }

        // Single-character punctuation/operators
        TokKind k = TokKind::Eof;
        switch (c) {
            case '(': k = TokKind::LParen; break;
            case ')': k = TokKind::RParen; break;
            case ',': k = TokKind::Comma; break;
            case '.': k = TokKind::Dot; break;
            case ':': k = TokKind::Colon; break;
            case '+': k = TokKind::Plus; break;
            case '-': k = TokKind::Minus; break;
            case '*': k = TokKind::Star; break;
            case '/': k = TokKind::Slash; break;
            case '\\': k = TokKind::Backslash; break;
            case '^': k = TokKind::Caret; break;
            case '=': k = TokKind::Eq; break;
            case '<': k = TokKind::Lt; break;
            case '>': k = TokKind::Gt; break;
            default:
                res.ok = false;
                res.error = std::string("Unexpected character '") + static_cast<char>(c) + "'";
                res.error_line = line;
                res.error_col = col;
                return res;
        }
        std::string s(1, static_cast<char>(c));
        res.tokens.push_back({k, s, s, line, col});
        ++i;
        ++col;
    }

    res.tokens.push_back({TokKind::Eof, "", "", line, col});
    return res;
}

class Parser {
public:
    Parser(const std::vector<Token>& tokens, const TranspileOptions& opts)
        : tokens_(tokens), opts_(opts) {
        CollectTopLevelProcedures();
    }

    bool ParseProgram(std::string* out_js, std::vector<std::string>* out_procs) {
        if (opts_.expression_mode) {
            SkipSeparators();
            std::string expr = ParseExpr();
            if (!ok_) return false;
            *out_js = expr;
            return true;
        }

        emit_ << "// Transpiled from VBScript by vwscript_js\n";
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (AtEof()) break;
            ParseTopLevelOrStatement();
        }
        if (!ok_) return false;

        if (opts_.register_exports && !exported_procs_.empty()) {
            emit_ << "if (typeof globalThis.__vbs_exports === 'object') {\n";
            for (const auto& proc : exported_procs_) {
                emit_ << "  globalThis.__vbs_exports[" << EscapeJsString(proc)
                      << "] = " << MangleVbsIdentifier(proc) << ";\n";
            }
            emit_ << "}\n";
        }

        *out_js = emit_.str();
        *out_procs = exported_procs_;
        return true;
    }

    bool Ok() const { return ok_; }
    const std::string& Error() const { return error_; }
    int ErrorLine() const { return error_line_; }
    int ErrorCol() const { return error_col_; }

private:
    const std::vector<Token>& tokens_;
    const TranspileOptions& opts_;
    size_t pos_ = 0;
    std::ostringstream emit_;
    int indent_ = 0;
    int temp_id_ = 0;

    bool ok_ = true;
    std::string error_;
    int error_line_ = 0;
    int error_col_ = 0;

    bool in_proc_ = false;
    bool in_function_ = false;
    std::string current_func_lower_;
    std::unordered_set<std::string> top_level_procs_;
    std::vector<std::string> exported_procs_;
    std::unordered_set<std::string> local_vars_;
    std::vector<std::string> with_stack_;

    const Token& Cur() const { return tokens_[pos_]; }
    const Token& Peek(size_t offset) const {
        size_t idx = pos_ + offset;
        if (idx >= tokens_.size()) return tokens_.back();
        return tokens_[idx];
    }
    bool AtEof() const { return Cur().kind == TokKind::Eof; }

    void Fail(const std::string& msg) {
        if (!ok_) return;
        ok_ = false;
        error_ = msg;
        error_line_ = Cur().line;
        error_col_ = Cur().col;
    }

    void Advance() {
        if (!AtEof()) ++pos_;
    }

    bool Check(TokKind k) const { return Cur().kind == k; }
    bool CheckKw(const char* kw) const {
        return Cur().kind == TokKind::Ident && Cur().lower == kw;
    }
    bool PeekKw(size_t offset, const char* kw) const {
        const Token& t = Peek(offset);
        return t.kind == TokKind::Ident && t.lower == kw;
    }

    bool Match(TokKind k) {
        if (Check(k)) {
            Advance();
            return true;
        }
        return false;
    }

    bool MatchKw(const char* kw) {
        if (CheckKw(kw)) {
            Advance();
            return true;
        }
        return false;
    }

    void SkipSeparators() {
        while (Check(TokKind::Newline) || Check(TokKind::Colon)) {
            Advance();
        }
    }

    bool AtStmtEnd() const {
        return Check(TokKind::Newline) || Check(TokKind::Colon) || Check(TokKind::Eof);
    }

    bool AtInlineIfStop() const {
        if (AtStmtEnd()) return true;
        if (CheckKw("else")) return true;
        if (CheckKw("end") && PeekKw(1, "if")) return true;
        return false;
    }

    std::string Indent() const {
        return std::string(static_cast<size_t>(indent_ * 2), ' ');
    }

    std::string NextTemp(const char* prefix) {
        return std::string("__") + prefix + "_" + std::to_string(++temp_id_);
    }

    // Pre-scan for top-level Sub/Function declarations so forward calls resolve cleanly.
    void CollectTopLevelProcedures() {
        for (size_t i = 0; i + 1 < tokens_.size(); ++i) {
            bool at_line_start = (i == 0 || tokens_[i - 1].kind == TokKind::Newline ||
                                  tokens_[i - 1].kind == TokKind::Colon);
            if (!at_line_start) continue;
            size_t j = i;
            if (tokens_[j].kind == TokKind::Ident &&
                (tokens_[j].lower == "public" || tokens_[j].lower == "private")) {
                ++j;
                if (j < tokens_.size() && tokens_[j].kind == TokKind::Ident &&
                    tokens_[j].lower == "default") {
                    ++j;
                }
            }
            if (j + 1 < tokens_.size() && tokens_[j].kind == TokKind::Ident &&
                (tokens_[j].lower == "sub" || tokens_[j].lower == "function") &&
                tokens_[j + 1].kind == TokKind::Ident) {
                const std::string& name = tokens_[j + 1].lower;
                if (top_level_procs_.insert(name).second) {
                    exported_procs_.push_back(name);
                }
            }
        }
    }

    void ParseTopLevelOrStatement() {
        // Optional Public / Private modifier
        if ((CheckKw("public") || CheckKw("private")) &&
            (PeekKw(1, "sub") || PeekKw(1, "function") || PeekKw(1, "const") ||
             PeekKw(1, "dim") || PeekKw(1, "default") || Peek(1).kind == TokKind::Ident)) {
            Advance();
            if (CheckKw("default")) Advance();
            if (CheckKw("sub") || CheckKw("function")) {
                ParseProcedure();
                return;
            }
            if (CheckKw("const")) {
                ParseConst();
                return;
            }
            if (CheckKw("dim")) {
                ParseDim();
                return;
            }
            // Public/Private variable declaration (same syntax as Dim)
            ParseDimBody();
            return;
        }

        if (CheckKw("sub") || CheckKw("function")) {
            ParseProcedure();
            return;
        }

        ParseStatement(false);
    }

    void ParseProcedure() {
        bool is_func = CheckKw("function");
        Advance();  // sub / function

        if (!Check(TokKind::Ident)) {
            Fail("Expected procedure name after Sub/Function");
            return;
        }
        std::string raw_name = Cur().text;
        std::string low_name = Cur().lower;
        Advance();

        std::vector<std::string> params;
        if (Match(TokKind::LParen)) {
            if (!Check(TokKind::RParen)) {
                while (ok_) {
                    if (CheckKw("byval") || CheckKw("byref")) Advance();
                    if (!Check(TokKind::Ident)) {
                        Fail("Expected parameter name");
                        return;
                    }
                    std::string p = Cur().lower;
                    Advance();
                    // Optional array param `p()`
                    if (Match(TokKind::LParen)) {
                        if (!Match(TokKind::RParen)) {
                            Fail("Expected ')' after array parameter");
                            return;
                        }
                    }
                    params.push_back(p);
                    if (!Match(TokKind::Comma)) break;
                }
            }
            if (!Match(TokKind::RParen)) {
                Fail("Expected ')' after parameter list");
                return;
            }
        }

        // Allow optional inline colon before body
        if (Check(TokKind::Newline) || Check(TokKind::Colon)) Advance();

        bool prev_in_proc = in_proc_;
        bool prev_in_func = in_function_;
        std::string prev_func_name = current_func_lower_;
        auto prev_locals = local_vars_;

        in_proc_ = true;
        in_function_ = is_func;
        current_func_lower_ = is_func ? low_name : "";
        local_vars_.clear();
        for (const auto& p : params) local_vars_.insert(p);

        emit_ << Indent() << "function " << MangleVbsIdentifier(low_name) << "(";
        for (size_t i = 0; i < params.size(); ++i) {
            if (i > 0) emit_ << ", ";
            emit_ << MangleVbsIdentifier(params[i]);
        }
        emit_ << ") {\n";
        ++indent_;
        if (is_func) {
            emit_ << Indent() << "let __vbs_ret = undefined;\n";
        }

        const char* end_kw = is_func ? "function" : "sub";
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (CheckKw("end") && PeekKw(1, end_kw)) {
                Advance();
                Advance();
                break;
            }
            if (AtEof()) {
                Fail(std::string("Unterminated ") + (is_func ? "Function " : "Sub ") + raw_name);
                return;
            }
            ParseStatement(false);
        }

        if (is_func) {
            emit_ << Indent() << "return __vbs_ret;\n";
        }
        --indent_;
        emit_ << Indent() << "}\n";

        in_proc_ = prev_in_proc;
        in_function_ = prev_in_func;
        current_func_lower_ = prev_func_name;
        local_vars_ = std::move(prev_locals);
    }

    void ParseStatement(bool inline_if) {
        if (!ok_) return;
        if (inline_if && AtInlineIfStop()) return;
        if (AtStmtEnd()) return;

        if (CheckKw("option")) {
            Advance();
            if (CheckKw("explicit") || CheckKw("compare")) {
                Advance();
                if (CheckKw("text") || CheckKw("binary")) Advance();
            }
            emit_ << Indent() << "/* Option Explicit */\n";
            return;
        }
        if (CheckKw("dim")) {
            ParseDim();
            return;
        }
        if (CheckKw("redim")) {
            ParseReDim();
            return;
        }
        if (CheckKw("const")) {
            ParseConst();
            return;
        }
        if (CheckKw("if")) {
            ParseIf(inline_if);
            return;
        }
        if (CheckKw("select")) {
            ParseSelectCase();
            return;
        }
        if (CheckKw("for")) {
            ParseFor();
            return;
        }
        if (CheckKw("do")) {
            ParseDoLoop();
            return;
        }
        if (CheckKw("while")) {
            ParseWhileWend();
            return;
        }
        if (CheckKw("with")) {
            ParseWith();
            return;
        }
        if (CheckKw("exit")) {
            ParseExit();
            return;
        }
        if (CheckKw("on")) {
            ParseOnError();
            return;
        }
        if (CheckKw("randomize")) {
            Advance();
            if (inline_if ? AtInlineIfStop() : AtStmtEnd()) {
                emit_ << Indent() << "__vbs_fn_randomize();\n";
            } else {
                std::string seed = ParseExpr();
                emit_ << Indent() << "__vbs_fn_randomize(" << seed << ");\n";
            }
            return;
        }
        if (CheckKw("erase")) {
            Advance();
            if (Check(TokKind::Ident)) {
                std::string name = MangleVbsIdentifier(Cur().lower);
                Advance();
                emit_ << Indent() << name << " = [];\n";
            }
            return;
        }
        if (CheckKw("call")) {
            Advance();
            std::string call_expr = ParseCallTargetAsExpr(true);
            emit_ << Indent() << call_expr << ";\n";
            return;
        }
        if (CheckKw("set") || CheckKw("let")) {
            Advance();
            ParseAssignmentOrCall(true, inline_if);
            return;
        }

        ParseAssignmentOrCall(false, inline_if);
    }

    void ParseDim() {
        Advance();  // dim
        ParseDimBody();
    }

    void ParseDimBody() {
        while (ok_) {
            if (!Check(TokKind::Ident)) {
                Fail("Expected variable name in Dim");
                return;
            }
            std::string low = Cur().lower;
            std::string js_name = MangleVbsIdentifier(low);
            Advance();

            bool is_array = false;
            std::vector<std::string> dims;
            if (Match(TokKind::LParen)) {
                is_array = true;
                if (!Check(TokKind::RParen)) {
                    while (ok_) {
                        dims.push_back(ParseExpr());
                        if (!Match(TokKind::Comma)) break;
                    }
                }
                if (!Match(TokKind::RParen)) {
                    Fail("Expected ')' in Dim array declaration");
                    return;
                }
            }

            std::string init_expr;
            if (is_array) {
                if (dims.empty()) {
                    init_expr = "[]";
                } else {
                    init_expr = "__vbs_dim(";
                    for (size_t i = 0; i < dims.size(); ++i) {
                        if (i > 0) init_expr += ", ";
                        init_expr += dims[i];
                    }
                    init_expr += ")";
                }
            } else {
                init_expr = "undefined";
            }

            if (in_proc_) {
                if (local_vars_.insert(low).second) {
                    emit_ << Indent() << "let " << js_name << " = " << init_expr << ";\n";
                } else {
                    emit_ << Indent() << js_name << " = " << init_expr << ";\n";
                }
            } else {
                emit_ << Indent() << "var " << js_name << " = " << init_expr << ";\n";
            }

            if (!Match(TokKind::Comma)) break;
        }
    }

    void ParseReDim() {
        Advance();  // redim
        bool preserve = MatchKw("preserve");
        while (ok_) {
            if (!Check(TokKind::Ident)) {
                Fail("Expected variable name in ReDim");
                return;
            }
            std::string low = Cur().lower;
            std::string js_name = MangleVbsIdentifier(low);
            Advance();

            std::vector<std::string> dims;
            if (!Match(TokKind::LParen)) {
                Fail("Expected '(' in ReDim");
                return;
            }
            if (!Check(TokKind::RParen)) {
                while (ok_) {
                    dims.push_back(ParseExpr());
                    if (!Match(TokKind::Comma)) break;
                }
            }
            if (!Match(TokKind::RParen)) {
                Fail("Expected ')' in ReDim");
                return;
            }

            std::ostringstream rhs;
            rhs << "__vbs_redim(" << js_name << ", " << (preserve ? "true" : "false");
            for (const auto& d : dims) rhs << ", " << d;
            rhs << ")";

            if (in_proc_ && local_vars_.insert(low).second) {
                emit_ << Indent() << "let " << js_name << " = " << rhs.str() << ";\n";
            } else {
                emit_ << Indent() << js_name << " = " << rhs.str() << ";\n";
            }

            if (!Match(TokKind::Comma)) break;
        }
    }

    void ParseConst() {
        Advance();  // const
        while (ok_) {
            if (!Check(TokKind::Ident)) {
                Fail("Expected identifier in Const");
                return;
            }
            std::string low = Cur().lower;
            std::string js_name = MangleVbsIdentifier(low);
            Advance();
            if (!Match(TokKind::Eq)) {
                Fail("Expected '=' in Const");
                return;
            }
            std::string val = ParseExpr();
            if (in_proc_) {
                if (local_vars_.insert(low).second) {
                    emit_ << Indent() << "const " << js_name << " = " << val << ";\n";
                } else {
                    emit_ << Indent() << js_name << " = " << val << ";\n";
                }
            } else {
                // Use `var` at top-level so module reloads do not throw RedeclarationError.
                emit_ << Indent() << "var " << js_name << " = " << val << ";\n";
            }
            if (!Match(TokKind::Comma)) break;
        }
    }

    void ParseIf(bool parent_inline) {
        Advance();  // if
        std::string cond = ParseExpr();
        if (!MatchKw("then")) {
            Fail("Expected 'Then' after If condition");
            return;
        }

        // Block If: newline immediately follows Then
        if (Check(TokKind::Newline)) {
            Advance();
            emit_ << Indent() << "if (__vbs_bool(" << cond << ")) {\n";
            ++indent_;
            while (!AtEof() && ok_) {
                SkipSeparators();
                if (CheckKw("elseif")) {
                    --indent_;
                    Advance();
                    std::string econd = ParseExpr();
                    if (!MatchKw("then")) {
                        Fail("Expected 'Then' after ElseIf condition");
                        return;
                    }
                    Match(TokKind::Newline);
                    emit_ << Indent() << "} else if (__vbs_bool(" << econd << ")) {\n";
                    ++indent_;
                    continue;
                }
                if (CheckKw("else")) {
                    --indent_;
                    Advance();
                    if (Check(TokKind::Newline)) Advance();
                    emit_ << Indent() << "} else {\n";
                    ++indent_;
                    continue;
                }
                if (CheckKw("end") && PeekKw(1, "if")) {
                    Advance();
                    Advance();
                    break;
                }
                if (AtEof()) {
                    Fail("Unterminated If block (missing End If)");
                    return;
                }
                ParseStatement(false);
            }
            --indent_;
            emit_ << Indent() << "}\n";
            return;
        }

        // Single-line If (may contain `:` separated statements, optional `Else`, and optional trailing `End If`)
        emit_ << Indent() << "if (__vbs_bool(" << cond << ")) {\n";
        ++indent_;
        while (ok_ && !Check(TokKind::Newline) && !AtEof()) {
            while (Match(TokKind::Colon)) {}
            if (Check(TokKind::Newline) || AtEof()) break;
            if (CheckKw("else")) break;
            if (CheckKw("end") && PeekKw(1, "if")) break;
            ParseStatement(true);
            if (!Check(TokKind::Colon)) break;
        }
        --indent_;

        if (MatchKw("else")) {
            emit_ << Indent() << "} else {\n";
            ++indent_;
            while (ok_ && !Check(TokKind::Newline) && !AtEof()) {
                while (Match(TokKind::Colon)) {}
                if (Check(TokKind::Newline) || AtEof()) break;
                if (CheckKw("end") && PeekKw(1, "if")) break;
                if (parent_inline && CheckKw("else")) break;
                ParseStatement(true);
                if (!Check(TokKind::Colon)) break;
            }
            --indent_;
        }

        while (Match(TokKind::Colon)) {}
        if (CheckKw("end") && PeekKw(1, "if")) {
            Advance();
            Advance();
        }
        emit_ << Indent() << "}\n";
    }

    void ParseSelectCase() {
        Advance();  // select
        if (!MatchKw("case")) {
            Fail("Expected 'Case' after 'Select'");
            return;
        }
        std::string expr = ParseExpr();
        std::string tmp = NextTemp("sc");
        emit_ << Indent() << "{\n";
        ++indent_;
        emit_ << Indent() << "const " << tmp << " = (" << expr << ");\n";

        bool first_case = true;
        bool in_case_block = false;
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (CheckKw("end") && PeekKw(1, "select")) {
                Advance();
                Advance();
                break;
            }
            if (CheckKw("case")) {
                Advance();
                if (in_case_block) {
                    --indent_;
                    emit_ << Indent() << "} ";
                } else {
                    emit_ << Indent();
                }

                if (MatchKw("else")) {
                    if (first_case) {
                        emit_ << "if (true) {\n";
                    } else {
                        emit_ << "else {\n";
                    }
                } else {
                    std::vector<std::string> tests;
                    while (ok_) {
                        std::string v = ParseExpr();
                        tests.push_back("__vbs_eq(" + tmp + ", " + v + ")");
                        if (!Match(TokKind::Comma)) break;
                    }
                    emit_ << (first_case ? "if (" : "else if (");
                    for (size_t i = 0; i < tests.size(); ++i) {
                        if (i > 0) emit_ << " || ";
                        emit_ << tests[i];
                    }
                    emit_ << ") {\n";
                }
                first_case = false;
                in_case_block = true;
                ++indent_;
                if (Check(TokKind::Colon) || Check(TokKind::Newline)) Advance();
                continue;
            }
            if (AtEof()) {
                Fail("Unterminated Select Case block");
                return;
            }
            if (!in_case_block) {
                Fail("Expected 'Case' inside Select Case");
                return;
            }
            ParseStatement(false);
        }
        if (in_case_block) {
            --indent_;
            emit_ << Indent() << "}\n";
        }
        --indent_;
        emit_ << Indent() << "}\n";
    }

    void ParseFor() {
        Advance();  // for
        if (MatchKw("each")) {
            if (!Check(TokKind::Ident)) {
                Fail("Expected variable name after For Each");
                return;
            }
            std::string var_js = MangleVbsIdentifier(Cur().lower);
            Advance();
            if (!MatchKw("in")) {
                Fail("Expected 'In' in For Each loop");
                return;
            }
            std::string coll = ParseExpr();
            if (Check(TokKind::Colon) || Check(TokKind::Newline)) Advance();

            std::string it = NextTemp("it");
            emit_ << Indent() << "for (const " << it << " of __vbs_iter(" << coll << ")) {\n";
            ++indent_;
            emit_ << Indent() << var_js << " = " << it << ";\n";
            ParseLoopBodyUntilNext();
            --indent_;
            emit_ << Indent() << "}\n";
            return;
        }

        // Numeric For var = start To end [Step step]
        if (!Check(TokKind::Ident)) {
            Fail("Expected loop variable after For");
            return;
        }
        std::string var_js = MangleVbsIdentifier(Cur().lower);
        Advance();
        if (!Match(TokKind::Eq)) {
            Fail("Expected '=' in For loop");
            return;
        }
        std::string start_expr = ParseExpr();
        if (!MatchKw("to")) {
            Fail("Expected 'To' in For loop");
            return;
        }
        std::string end_expr = ParseExpr();
        std::string step_expr;
        bool has_step = false;
        if (MatchKw("step")) {
            has_step = true;
            step_expr = ParseExpr();
        }
        if (Check(TokKind::Colon) || Check(TokKind::Newline)) Advance();

        std::string fe = NextTemp("fe");
        emit_ << Indent() << "{\n";
        ++indent_;
        emit_ << Indent() << "const " << fe << " = Number(" << end_expr << ");\n";
        if (has_step) {
            std::string fs = NextTemp("fs");
            emit_ << Indent() << "const " << fs << " = Number(" << step_expr << ");\n";
            emit_ << Indent() << "for (" << var_js << " = Number(" << start_expr << "); "
                  << fs << " >= 0 ? " << var_js << " <= " << fe << " : " << var_js << " >= " << fe
                  << "; " << var_js << " += " << fs << ") {\n";
        } else {
            emit_ << Indent() << "for (" << var_js << " = Number(" << start_expr << "); "
                  << var_js << " <= " << fe << "; " << var_js << " += 1) {\n";
        }
        ++indent_;
        ParseLoopBodyUntilNext();
        --indent_;
        emit_ << Indent() << "}\n";
        --indent_;
        emit_ << Indent() << "}\n";
    }

    void ParseLoopBodyUntilNext() {
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (CheckKw("next")) {
                Advance();
                // Optional loop variable after Next (e.g. `Next i`)
                if (Check(TokKind::Ident) && !AtStmtEnd()) {
                    Advance();
                }
                return;
            }
            if (AtEof()) {
                Fail("Unterminated For loop (missing Next)");
                return;
            }
            ParseStatement(false);
        }
    }

    void ParseDoLoop() {
        Advance();  // do
        bool pre_while = false;
        bool pre_until = false;
        std::string pre_cond;
        if (MatchKw("while")) {
            pre_while = true;
            pre_cond = ParseExpr();
        } else if (MatchKw("until")) {
            pre_until = true;
            pre_cond = ParseExpr();
        }
        if (Check(TokKind::Colon) || Check(TokKind::Newline)) Advance();

        if (pre_while) {
            emit_ << Indent() << "while (__vbs_bool(" << pre_cond << ")) {\n";
        } else if (pre_until) {
            emit_ << Indent() << "while (!__vbs_bool(" << pre_cond << ")) {\n";
        } else {
            emit_ << Indent() << "do {\n";
        }

        ++indent_;
        bool post_while = false;
        bool post_until = false;
        std::string post_cond;
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (CheckKw("loop")) {
                Advance();
                if (MatchKw("while")) {
                    post_while = true;
                    post_cond = ParseExpr();
                } else if (MatchKw("until")) {
                    post_until = true;
                    post_cond = ParseExpr();
                }
                break;
            }
            if (AtEof()) {
                Fail("Unterminated Do loop (missing Loop)");
                return;
            }
            ParseStatement(false);
        }
        --indent_;

        if (pre_while || pre_until) {
            emit_ << Indent() << "}\n";
        } else if (post_while) {
            emit_ << Indent() << "} while (__vbs_bool(" << post_cond << "));\n";
        } else if (post_until) {
            emit_ << Indent() << "} while (!__vbs_bool(" << post_cond << "));\n";
        } else {
            emit_ << Indent() << "} while (true);\n";
        }
    }

    void ParseWhileWend() {
        Advance();  // while
        std::string cond = ParseExpr();
        if (Check(TokKind::Colon) || Check(TokKind::Newline)) Advance();
        emit_ << Indent() << "while (__vbs_bool(" << cond << ")) {\n";
        ++indent_;
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (CheckKw("wend")) {
                Advance();
                break;
            }
            if (AtEof()) {
                Fail("Unterminated While loop (missing Wend)");
                return;
            }
            ParseStatement(false);
        }
        --indent_;
        emit_ << Indent() << "}\n";
    }

    void ParseWith() {
        Advance();  // with
        std::string target = ParseExpr();
        std::string tmp = NextTemp("with");
        if (Check(TokKind::Colon) || Check(TokKind::Newline)) Advance();
        emit_ << Indent() << "{\n";
        ++indent_;
        emit_ << Indent() << "const " << tmp << " = (" << target << ");\n";
        with_stack_.push_back(tmp);
        while (!AtEof() && ok_) {
            SkipSeparators();
            if (CheckKw("end") && PeekKw(1, "with")) {
                Advance();
                Advance();
                break;
            }
            if (AtEof()) {
                Fail("Unterminated With block");
                return;
            }
            ParseStatement(false);
        }
        with_stack_.pop_back();
        --indent_;
        emit_ << Indent() << "}\n";
    }

    void ParseExit() {
        Advance();  // exit
        if (MatchKw("sub")) {
            emit_ << Indent() << "return;\n";
        } else if (MatchKw("function")) {
            emit_ << Indent() << "return __vbs_ret;\n";
        } else if (MatchKw("for") || MatchKw("do")) {
            emit_ << Indent() << "break;\n";
        } else if (MatchKw("property")) {
            emit_ << Indent() << "return;\n";
        } else {
            Fail("Unexpected Exit target");
        }
    }

    void ParseOnError() {
        Advance();  // on
        if (MatchKw("error")) {
            if (MatchKw("resume")) {
                MatchKw("next");
                emit_ << Indent() << "/* On Error Resume Next */\n";
                return;
            }
            if (MatchKw("goto")) {
                if (Check(TokKind::Number) || Check(TokKind::Ident)) Advance();
                emit_ << Indent() << "/* On Error GoTo 0 */\n";
                return;
            }
        }
        Fail("Unsupported 'On' statement");
    }

    // Represents an addressable LHS chain: base + steps (member or call/index)
    struct LhsStep {
        bool is_member = false;
        std::string member_name;
        std::vector<std::string> args;
    };
    struct LhsChain {
        std::string root_raw;
        std::string root_lower;
        std::string root_js;
        bool root_is_with = false;
        std::vector<LhsStep> steps;
    };

    std::string RenderChainPrefix(const LhsChain& chain, size_t step_count) const {
        std::string expr = chain.root_js;
        bool root_is_builtin = !chain.root_is_with &&
                               VbsBuiltinFunctions().count(chain.root_lower) &&
                               !top_level_procs_.count(chain.root_lower) &&
                               !local_vars_.count(chain.root_lower);
        bool root_is_proc = !chain.root_is_with &&
                            top_level_procs_.count(chain.root_lower) &&
                            !local_vars_.count(chain.root_lower);

        for (size_t i = 0; i < step_count; ++i) {
            const auto& st = chain.steps[i];
            if (st.is_member) {
                // If followed immediately by a call step, we'll handle it in the call step.
                if (i + 1 < step_count && !chain.steps[i + 1].is_member) {
                    const auto& call_st = chain.steps[i + 1];
                    std::ostringstream oss;
                    oss << "__vbs_mcall(" << expr << ", " << EscapeJsString(st.member_name);
                    for (const auto& a : call_st.args) oss << ", " << a;
                    oss << ")";
                    expr = oss.str();
                    ++i;  // consumed both member and call
                } else {
                    expr = "__vbs_get(" + expr + ", " + EscapeJsString(st.member_name) + ")";
                }
            } else {
                // Call or array index directly on expr
                std::ostringstream oss;
                if (i == 0 && root_is_builtin) {
                    oss << "__vbs_fn_" << chain.root_lower << "(";
                    for (size_t a = 0; a < st.args.size(); ++a) {
                        if (a > 0) oss << ", ";
                        oss << st.args[a];
                    }
                    oss << ")";
                } else if (i == 0 && root_is_proc) {
                    oss << expr << "(";
                    for (size_t a = 0; a < st.args.size(); ++a) {
                        if (a > 0) oss << ", ";
                        oss << st.args[a];
                    }
                    oss << ")";
                } else {
                    oss << "__vbs_call(" << expr;
                    for (const auto& a : st.args) oss << ", " << a;
                    oss << ")";
                }
                expr = oss.str();
            }
        }
        return expr;
    }

    // Parse an identifier / With-dot chain. Stops before `=` or paren-less arguments.
    // If `allow_paren_call` is true, parses `(...)` suffixes; handles VBScript's
    // `SubFoo (a), b` ambiguity in `ParseAssignmentOrCall`.
    LhsChain ParseLhsChain(bool stop_at_top_paren_if_expr_follows) {
        LhsChain chain;
        if (Check(TokKind::Dot) && !with_stack_.empty()) {
            chain.root_js = with_stack_.back();
            chain.root_is_with = true;
        } else if (Check(TokKind::Ident)) {
            chain.root_raw = Cur().text;
            chain.root_lower = Cur().lower;
            chain.root_js = MangleVbsIdentifier(chain.root_lower);
            Advance();
        } else {
            Fail("Expected identifier at start of statement");
            return chain;
        }

        while (ok_) {
            if (Match(TokKind::Dot)) {
                if (!Check(TokKind::Ident)) {
                    Fail("Expected member name after '.'");
                    return chain;
                }
                LhsStep st;
                st.is_member = true;
                st.member_name = Cur().text;
                Advance();
                chain.steps.push_back(std::move(st));
            } else if (Check(TokKind::LParen)) {
                // Speculatively look ahead for `SubFoo (a) + 1` or `SubFoo (a), b`
                size_t saved_pos = pos_;
                Advance();  // '('
                std::vector<std::string> args;
                if (!Check(TokKind::RParen)) {
                    while (ok_) {
                        if (Check(TokKind::Comma)) {
                            args.push_back("undefined");
                        } else {
                            args.push_back(ParseExpr());
                        }
                        if (!Match(TokKind::Comma)) break;
                    }
                }
                if (!Match(TokKind::RParen)) {
                    Fail("Expected ')'");
                    return chain;
                }
                if (stop_at_top_paren_if_expr_follows && args.size() == 1) {
                    // If followed by `,` or a binary operator (other than `=` which is indexed assign
                    // and `.` which is chaining), then `(arg)` was actually the start of the first
                    // paren-less argument expression, e.g. `Foo (a) + 1, b` or `Foo (a), b`!
                    TokKind nk = Cur().kind;
                    bool is_continuation_expr =
                        nk == TokKind::Comma || nk == TokKind::Plus || nk == TokKind::Minus ||
                        nk == TokKind::Star || nk == TokKind::Slash || nk == TokKind::Backslash ||
                        nk == TokKind::Caret || nk == TokKind::Amp || nk == TokKind::Neq ||
                        nk == TokKind::Lt || nk == TokKind::Le || nk == TokKind::Gt ||
                        nk == TokKind::Ge ||
                        (nk == TokKind::Ident &&
                         (Cur().lower == "and" || Cur().lower == "or" || Cur().lower == "xor" ||
                          Cur().lower == "mod" || Cur().lower == "is"));
                    if (is_continuation_expr) {
                        pos_ = saved_pos;
                        break;
                    }
                }
                LhsStep st;
                st.is_member = false;
                st.args = std::move(args);
                chain.steps.push_back(std::move(st));
            } else {
                break;
            }
        }
        return chain;
    }

    void ParseAssignmentOrCall(bool is_explicit_assign, bool inline_if) {
        LhsChain chain = ParseLhsChain(!is_explicit_assign);
        if (!ok_) return;

        // Case 1: Assignment (`=` follows LHS chain)
        if (Match(TokKind::Eq)) {
            std::string rhs = ParseExpr();
            if (!ok_) return;

            // Bare identifier assignment: check implicit function return!
            if (chain.steps.empty()) {
                if (in_function_ && chain.root_lower == current_func_lower_) {
                    emit_ << Indent() << "__vbs_ret = " << rhs << ";\n";
                } else {
                    emit_ << Indent() << chain.root_js << " = " << rhs << ";\n";
                }
                return;
            }

            // Member assignment: `obj.Prop = rhs`
            if (chain.steps.back().is_member) {
                std::string target_obj = RenderChainPrefix(chain, chain.steps.size() - 1);
                emit_ << Indent() << "__vbs_set(" << target_obj << ", "
                      << EscapeJsString(chain.steps.back().member_name) << ", " << rhs << ");\n";
                return;
            }

            // Indexed assignment: either `obj.Prop(idx...) = rhs` or `arr(idx...) = rhs`
            const auto& idx_args = chain.steps.back().args;
            if (chain.steps.size() >= 2 && chain.steps[chain.steps.size() - 2].is_member) {
                std::string target_obj = RenderChainPrefix(chain, chain.steps.size() - 2);
                const std::string& prop = chain.steps[chain.steps.size() - 2].member_name;
                emit_ << Indent() << "__vbs_set_indexed(" << target_obj << ", "
                      << EscapeJsString(prop) << ", [";
                for (size_t i = 0; i < idx_args.size(); ++i) {
                    if (i > 0) emit_ << ", ";
                    emit_ << idx_args[i];
                }
                emit_ << "], " << rhs << ");\n";
            } else {
                std::string target_arr = RenderChainPrefix(chain, chain.steps.size() - 1);
                emit_ << Indent() << "__vbs_set_elem(" << target_arr << ", [";
                for (size_t i = 0; i < idx_args.size(); ++i) {
                    if (i > 0) emit_ << ", ";
                    emit_ << idx_args[i];
                }
                emit_ << "], " << rhs << ");\n";
            }
            return;
        }

        if (is_explicit_assign) {
            Fail("Expected '=' in Set/Let assignment");
            return;
        }

        // Case 2: Statement-level call without parens (or already parenthesized call, or 0-arg sub)
        bool at_end = inline_if ? AtInlineIfStop() : AtStmtEnd();
        if (at_end) {
            if (!chain.steps.empty() && !chain.steps.back().is_member) {
                // Already ended with `(...)`
                emit_ << Indent() << RenderChainPrefix(chain, chain.steps.size()) << ";\n";
            } else if (chain.steps.empty()) {
                // Bare 0-arg procedure call `MySub`
                bool is_builtin = VbsBuiltinFunctions().count(chain.root_lower) &&
                                  !top_level_procs_.count(chain.root_lower) &&
                                  !local_vars_.count(chain.root_lower);
                if (is_builtin) {
                    emit_ << Indent() << "__vbs_fn_" << chain.root_lower << "();\n";
                } else {
                    emit_ << Indent() << chain.root_js << "();\n";
                }
            } else {
                // Member 0-arg call `obj.Method`
                std::string obj = RenderChainPrefix(chain, chain.steps.size() - 1);
                emit_ << Indent() << "__vbs_mcall(" << obj << ", "
                      << EscapeJsString(chain.steps.back().member_name) << ");\n";
            }
            return;
        }

        // Paren-less arguments follow: `obj.Method arg1, arg2` or `MySub arg1, arg2`
        std::vector<std::string> args;
        while (ok_) {
            if (Check(TokKind::Comma)) {
                args.push_back("undefined");
            } else {
                args.push_back(ParseExpr());
            }
            if (!Match(TokKind::Comma)) break;
            if (inline_if ? AtInlineIfStop() : AtStmtEnd()) {
                args.push_back("undefined");
                break;
            }
        }
        if (!ok_) return;

        LhsStep call_step;
        call_step.is_member = false;
        call_step.args = std::move(args);
        chain.steps.push_back(std::move(call_step));
        emit_ << Indent() << RenderChainPrefix(chain, chain.steps.size()) << ";\n";
    }

    std::string ParseCallTargetAsExpr(bool force_call) {
        LhsChain chain = ParseLhsChain(false);
        if (!ok_) return "";
        if (force_call && (chain.steps.empty() || chain.steps.back().is_member)) {
            LhsStep empty_call;
            empty_call.is_member = false;
            chain.steps.push_back(std::move(empty_call));
        }
        return RenderChainPrefix(chain, chain.steps.size());
    }

    // =========================================================================
    // Expression Parser (Exact VBScript operator precedence)
    // =========================================================================

    std::string ParseExpr() { return ParseImp(); }

    std::string ParseImp() {
        std::string left = ParseEqv();
        while (ok_ && MatchKw("imp")) {
            std::string right = ParseEqv();
            left = "(!__vbs_bool(" + left + ") || __vbs_bool(" + right + "))";
        }
        return left;
    }

    std::string ParseEqv() {
        std::string left = ParseXor();
        while (ok_ && MatchKw("eqv")) {
            std::string right = ParseXor();
            left = "(__vbs_bool(" + left + ") === __vbs_bool(" + right + "))";
        }
        return left;
    }

    std::string ParseXor() {
        std::string left = ParseOr();
        while (ok_ && MatchKw("xor")) {
            std::string right = ParseOr();
            left = "__vbs_xor(" + left + ", " + right + ")";
        }
        return left;
    }

    std::string ParseOr() {
        std::string left = ParseAnd();
        while (ok_ && MatchKw("or")) {
            std::string right = ParseAnd();
            left = "__vbs_or(" + left + ", " + right + ")";
        }
        return left;
    }

    std::string ParseAnd() {
        std::string left = ParseNot();
        while (ok_ && MatchKw("and")) {
            std::string right = ParseNot();
            left = "__vbs_and(" + left + ", " + right + ")";
        }
        return left;
    }

    // `Not` sits BELOW comparison operators (`=`, `<>`, `Is`, `<`, `>`),
    // so `Not obj Is Nothing` parses as `Not (obj Is Nothing)`.
    std::string ParseNot() {
        if (MatchKw("not")) {
            std::string operand = ParseNot();
            return "__vbs_not(" + operand + ")";
        }
        return ParseComparison();
    }

    std::string ParseComparison() {
        std::string left = ParseConcat();
        while (ok_) {
            if (Match(TokKind::Eq)) {
                std::string right = ParseConcat();
                left = "__vbs_eq(" + left + ", " + right + ")";
            } else if (Match(TokKind::Neq)) {
                std::string right = ParseConcat();
                left = "(!__vbs_eq(" + left + ", " + right + "))";
            } else if (Match(TokKind::Lt)) {
                std::string right = ParseConcat();
                left = "__vbs_cmp(" + left + ", " + right + ") < 0";
            } else if (Match(TokKind::Le)) {
                std::string right = ParseConcat();
                left = "__vbs_cmp(" + left + ", " + right + ") <= 0";
            } else if (Match(TokKind::Gt)) {
                std::string right = ParseConcat();
                left = "__vbs_cmp(" + left + ", " + right + ") > 0";
            } else if (Match(TokKind::Ge)) {
                std::string right = ParseConcat();
                left = "__vbs_cmp(" + left + ", " + right + ") >= 0";
            } else if (MatchKw("is")) {
                std::string right = ParseConcat();
                left = "__vbs_is(" + left + ", " + right + ")";
            } else {
                break;
            }
        }
        return left;
    }

    std::string ParseConcat() {
        std::string left = ParseAdditive();
        while (ok_ && Match(TokKind::Amp)) {
            std::string right = ParseAdditive();
            left = "__vbs_cat(" + left + ", " + right + ")";
        }
        return left;
    }

    std::string ParseAdditive() {
        std::string left = ParseMod();
        while (ok_) {
            if (Match(TokKind::Plus)) {
                std::string right = ParseMod();
                left = "__vbs_add(" + left + ", " + right + ")";
            } else if (Match(TokKind::Minus)) {
                std::string right = ParseMod();
                left = "(Number(" + left + ") - Number(" + right + "))";
            } else {
                break;
            }
        }
        return left;
    }

    std::string ParseMod() {
        std::string left = ParseIntDiv();
        while (ok_ && MatchKw("mod")) {
            std::string right = ParseIntDiv();
            left = "(Math.trunc(Number(" + left + ")) % Math.trunc(Number(" + right + ")))";
        }
        return left;
    }

    std::string ParseIntDiv() {
        std::string left = ParseMult();
        while (ok_ && Match(TokKind::Backslash)) {
            std::string right = ParseMult();
            left = "Math.trunc(Math.round(Number(" + left + ")) / Math.round(Number(" + right + ")))";
        }
        return left;
    }

    std::string ParseMult() {
        std::string left = ParseUnary();
        while (ok_) {
            if (Match(TokKind::Star)) {
                std::string right = ParseUnary();
                left = "(Number(" + left + ") * Number(" + right + "))";
            } else if (Match(TokKind::Slash)) {
                std::string right = ParseUnary();
                left = "(Number(" + left + ") / Number(" + right + "))";
            } else {
                break;
            }
        }
        return left;
    }

    std::string ParseUnary() {
        if (Match(TokKind::Minus)) {
            return "(-Number(" + ParseUnary() + "))";
        }
        if (Match(TokKind::Plus)) {
            return "(+Number(" + ParseUnary() + "))";
        }
        return ParsePower();
    }

    std::string ParsePower() {
        std::string left = ParsePostfix();
        while (ok_ && Match(TokKind::Caret)) {
            std::string right = ParseUnary();
            left = "Math.pow(Number(" + left + "), Number(" + right + "))";
        }
        return left;
    }

    std::string ParsePostfix() {
        std::string expr;
        bool is_bare_builtin = false;
        bool is_bare_proc = false;
        std::string bare_lower;

        if (Check(TokKind::Number)) {
            expr = Cur().text;
            Advance();
        } else if (Check(TokKind::String)) {
            expr = EscapeJsString(Cur().text);
            Advance();
        } else if (Check(TokKind::DateLit)) {
            expr = "__vbs_fn_cdate(" + EscapeJsString(Cur().text) + ")";
            Advance();
        } else if (Match(TokKind::LParen)) {
            expr = "(" + ParseExpr() + ")";
            if (!Match(TokKind::RParen)) {
                Fail("Expected ')'");
                return "";
            }
        } else if (Check(TokKind::Dot) && !with_stack_.empty()) {
            expr = with_stack_.back();
        } else if (Check(TokKind::Ident)) {
            const std::string low = Cur().lower;
            Advance();

            if (low == "true") {
                expr = "true";
            } else if (low == "false") {
                expr = "false";
            } else if (low == "nothing" || low == "null") {
                expr = "null";
            } else if (low == "empty") {
                expr = "undefined";
            } else if (low == "new") {
                if (!Check(TokKind::Ident)) {
                    Fail("Expected class name after New");
                    return "";
                }
                std::string cls = MangleVbsIdentifier(Cur().lower);
                Advance();
                expr = "(new " + cls + "())";
            } else {
                auto cit = VbsBuiltinConstants().find(low);
                if (cit != VbsBuiltinConstants().end() && !local_vars_.count(low)) {
                    expr = cit->second;
                } else if (in_function_ && low == current_func_lower_ && !Check(TokKind::LParen)) {
                    expr = "__vbs_ret";
                } else if (VbsZeroArgBuiltins().count(low) && !Check(TokKind::LParen) &&
                           !local_vars_.count(low) && !top_level_procs_.count(low)) {
                    expr = "__vbs_fn_" + low + "()";
                } else {
                    bare_lower = low;
                    is_bare_builtin = VbsBuiltinFunctions().count(low) &&
                                      !top_level_procs_.count(low) &&
                                      !local_vars_.count(low);
                    is_bare_proc = top_level_procs_.count(low) && !local_vars_.count(low);
                    expr = MangleVbsIdentifier(low);
                    // Zero-arg function reference in expression position (no parens, no dot)
                    if (is_bare_proc && !Check(TokKind::LParen) && !Check(TokKind::Dot)) {
                        expr += "()";
                        is_bare_proc = false;
                    }
                }
            }
        } else {
            Fail("Unexpected token '" + Cur().text + "' in expression");
            return "";
        }

        // Postfix chaining: `.Member`, `.Method(args...)`, `(args...)`
        bool first_postfix = true;
        while (ok_) {
            if (Match(TokKind::Dot)) {
                first_postfix = false;
                if (!Check(TokKind::Ident)) {
                    Fail("Expected member identifier after '.'");
                    return "";
                }
                std::string member = Cur().text;
                Advance();
                if (Match(TokKind::LParen)) {
                    std::vector<std::string> args = ParseArgList();
                    if (!ok_) return "";
                    std::ostringstream oss;
                    oss << "__vbs_mcall(" << expr << ", " << EscapeJsString(member);
                    for (const auto& a : args) oss << ", " << a;
                    oss << ")";
                    expr = oss.str();
                } else {
                    expr = "__vbs_get(" + expr + ", " + EscapeJsString(member) + ")";
                }
            } else if (Match(TokKind::LParen)) {
                std::vector<std::string> args = ParseArgList();
                if (!ok_) return "";
                std::ostringstream oss;
                if (first_postfix && is_bare_builtin) {
                    oss << "__vbs_fn_" << bare_lower << "(";
                    for (size_t i = 0; i < args.size(); ++i) {
                        if (i > 0) oss << ", ";
                        oss << args[i];
                    }
                    oss << ")";
                } else if (first_postfix && is_bare_proc) {
                    oss << expr << "(";
                    for (size_t i = 0; i < args.size(); ++i) {
                        if (i > 0) oss << ", ";
                        oss << args[i];
                    }
                    oss << ")";
                } else {
                    oss << "__vbs_call(" << expr;
                    for (const auto& a : args) oss << ", " << a;
                    oss << ")";
                }
                expr = oss.str();
                first_postfix = false;
            } else {
                break;
            }
        }

        return expr;
    }

    std::vector<std::string> ParseArgList() {
        std::vector<std::string> args;
        if (!Check(TokKind::RParen)) {
            while (ok_) {
                if (Check(TokKind::Comma)) {
                    args.push_back("undefined");
                } else {
                    args.push_back(ParseExpr());
                }
                if (!Match(TokKind::Comma)) break;
            }
        }
        if (!Match(TokKind::RParen)) {
            Fail("Expected ')' closing argument list");
        }
        return args;
    }
};

}  // namespace

std::string EnsureUtf8(const std::string& raw) {
    size_t start = 0;
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        start = 3;
    }
    std::string view = (start == 0) ? raw : raw.substr(start);
    if (IsValidUtf8(view)) return view;

    // CP1252 0x80..0x9F mapping table
    static const uint16_t kCp1252[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };

    std::string out;
    out.reserve(view.size() + 32);
    for (unsigned char c : view) {
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c < 0xA0) {
            AppendUtf8Codepoint(out, kCp1252[c - 0x80]);
        } else {
            AppendUtf8Codepoint(out, c);
        }
    }
    return out;
}

bool IsJsReservedIdentifier(const std::string& lower_ident) {
    return JsReservedWords().count(lower_ident) != 0;
}

std::string MangleVbsIdentifier(const std::string& ident) {
    std::string low = ToLowerAscii(ident);
    if (IsJsReservedIdentifier(low)) {
        return "_vbs_" + low;
    }
    return low;
}

TranspileResult TranspileVBScriptToJS(const std::string& vbs_source,
                                      const TranspileOptions& options) {
    TranspileResult result;
    std::string utf8 = EnsureUtf8(vbs_source);
    PreprocessOutput pre = PreprocessVbs(utf8);
    result.detected_engine = pre.detected_engine;
    result.includes = std::move(pre.includes);

    LexResult lexed = LexVbs(pre.source);
    if (!lexed.ok) {
        result.ok = false;
        result.error_message = lexed.error;
        result.error_line = lexed.error_line;
        result.error_col = lexed.error_col;
        return result;
    }

    Parser parser(lexed.tokens, options);
    if (!parser.ParseProgram(&result.js_code, &result.procedures)) {
        result.ok = false;
        result.error_message = parser.Error();
        result.error_line = parser.ErrorLine();
        result.error_col = parser.ErrorCol();
        return result;
    }

    result.ok = true;
    return result;
}

}  // namespace vwscript
