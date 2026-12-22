#include "xloader.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace d3drm {
namespace {

// Security caps against hostile/malformed .x inputs (generous above all real V-Worlds assets)
constexpr size_t   kMaxXFileBytes         = 64u * 1024u * 1024u; // 64 MiB
constexpr size_t   kMaxTokens             = 2u * 1024u * 1024u;  // 2M tokens
constexpr size_t   kMaxStringLen          = 65536u;
constexpr int      kMaxRecursionDepth     = 64;
constexpr size_t   kMaxTotalFrames        = 16384u;
constexpr size_t   kMaxTotalMeshes        = 16384u;
constexpr size_t   kMaxVerticesPerMesh    = 500000u;
constexpr size_t   kMaxTotalVertices      = 2000000u;
constexpr size_t   kMaxFacesPerMesh       = 500000u;
constexpr size_t   kMaxFaceVertices       = 1024u;
constexpr size_t   kMaxTotalFaces         = 2000000u;
constexpr size_t   kMaxNormalsPerMesh     = 500000u;
constexpr size_t   kMaxUVsPerMesh         = 500000u;
constexpr size_t   kMaxVertexColorsPerMesh = 500000u;
constexpr size_t   kMaxMaterialsPerMesh   = 4096u;
constexpr size_t   kMaxNamedEntries       = 16384u;
constexpr size_t   kMaxAnimSets           = 1024u;
constexpr size_t   kMaxAnimsPerSet        = 4096u;
constexpr size_t   kMaxAnimKeys           = 100000u;
constexpr size_t   kMaxAnimKeyValues      = 64u;
constexpr size_t   kMaxFrameSearchNodes   = 65536u;

inline float SanitizeFloat(float v, float fallback = 0.0f) {
    return std::isfinite(v) ? v : fallback;
}

inline float DoubleToSafeFloat(double d, float fallback = 0.0f) {
    if (!std::isfinite(d)) return fallback;
    if (d > static_cast<double>(FLT_MAX)) return FLT_MAX;
    if (d < -static_cast<double>(FLT_MAX)) return -FLT_MAX;
    return static_cast<float>(d);
}

inline bool DoubleToSafeInt64(double d, int64_t& out) {
    if (!std::isfinite(d)) return false;
    // Stay strictly inside representable int64 range to prevent float-cast-overflow UB
    constexpr double kLo = -9223372036854774784.0;
    constexpr double kHi =  9223372036854774784.0;
    if (d < kLo || d > kHi) return false;
    out = static_cast<int64_t>(d);
    return true;
}

std::string ToLower(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::string DirName(const std::string& path) {
    size_t p = path.find_last_of("/\\");
    if (p == std::string::npos) return {};
    return path.substr(0, p + 1);
}

bool ReadFileBytes(const char* filename, const std::string& searchPath, std::vector<uint8_t>& out, std::string& resolvedPath) {
    auto tryOpen = [&](const std::string& p) -> bool {
        std::ifstream f(p, std::ios::binary | std::ios::ate);
        if (!f) return false;
        std::streamsize sz = f.tellg();
        if (sz < 0 || static_cast<uint64_t>(sz) > kMaxXFileBytes) return false;
        f.seekg(0, std::ios::beg);
        out.resize(static_cast<size_t>(sz));
        if (sz > 0) {
            f.read(reinterpret_cast<char*>(out.data()), sz);
            if (!f) return false;
        }
        resolvedPath = p;
        return true;
    };

    if (!filename || !filename[0]) return false;
    if (tryOpen(filename)) return true;

    // Try searchPath entries separated by ';'
    if (!searchPath.empty()) {
        size_t start = 0;
        while (start < searchPath.size()) {
            size_t end = searchPath.find(';', start);
            if (end == std::string::npos) end = searchPath.size();
            std::string dir = searchPath.substr(start, end - start);
            if (!dir.empty()) {
                char last = dir.back();
                if (last != '/' && last != '\\') dir.push_back('/');
                if (tryOpen(dir + filename)) return true;
            }
            start = end + 1;
        }
    }
    return false;
}

bool LoadSourceBytes(Direct3DRMImpl* owner, LPVOID src, D3DRMLOADOPTIONS flags, std::vector<uint8_t>& out, std::string& baseDir) {
    if (!src) return false;
    DWORD loc = flags & 0x0Fu;
    if (loc == D3DRMLOAD_FROMMEMORY) {
        auto* mem = static_cast<D3DRMLOADMEMORY*>(src);
        if (!mem->lpMemory || mem->dSize == 0 || mem->dSize > kMaxXFileBytes) return false;
        const auto* bytes = static_cast<const uint8_t*>(mem->lpMemory);
        out.assign(bytes, bytes + mem->dSize);
        baseDir.clear();
        return true;
    }
    // Default or D3DRMLOAD_FROMFILE
    const char* filename = static_cast<const char*>(src);
    std::string resolved;
    if (!ReadFileBytes(filename, owner ? owner->searchPath_ : std::string(), out, resolved)) {
        return false;
    }
    baseDir = DirName(resolved);
    return true;
}

// =============================================================================
// Unified Token Stream (Text & Binary DirectX .x)
// =============================================================================
enum class TokKind : uint8_t {
    Eof = 0,
    Name,
    String,
    Int,
    Float,
    OpenBrace,
    CloseBrace,
    Guid,
};

struct Token {
    TokKind kind = TokKind::Eof;
    std::string text;
    int64_t ival = 0;
    double fval = 0.0;
};

struct TokenStream {
    std::vector<Token> toks;
    size_t pos = 0;

    bool Eof() const { return pos >= toks.size(); }
    size_t Remaining() const { return pos < toks.size() ? (toks.size() - pos) : 0u; }
    const Token& Peek(size_t offset = 0) const {
        static const Token kEof{};
        if (offset >= Remaining()) return kEof;
        return toks[pos + offset];
    }
    const Token& Next() {
        static const Token kEof{};
        if (pos >= toks.size()) return kEof;
        return toks[pos++];
    }
    bool Match(TokKind k) {
        if (Peek().kind == k) {
            ++pos;
            return true;
        }
        return false;
    }
    bool ReadInt(int64_t& out) {
        if (Eof()) return false;
        const Token& t = Peek();
        if (t.kind == TokKind::Int) {
            out = t.ival;
            ++pos;
            return true;
        }
        if (t.kind == TokKind::Float) {
            ++pos;
            return DoubleToSafeInt64(t.fval, out);
        }
        return false;
    }
    bool ReadFloat(float& out, float fallback = 0.0f) {
        if (Eof()) return false;
        const Token& t = Peek();
        if (t.kind == TokKind::Float) {
            out = DoubleToSafeFloat(t.fval, fallback);
            ++pos;
            return true;
        }
        if (t.kind == TokKind::Int) {
            out = SanitizeFloat(static_cast<float>(t.ival), fallback);
            ++pos;
            return true;
        }
        return false;
    }
    bool ReadString(std::string& out) {
        if (Peek().kind == TokKind::String) {
            out = Next().text;
            return true;
        }
        return false;
    }
    void SkipBalancedBlock() {
        // Assumes OpenBrace has ALREADY been consumed; consumes until matching CloseBrace.
        int depth = 1;
        while (!Eof() && depth > 0) {
            TokKind k = Next().kind;
            if (k == TokKind::OpenBrace) {
                if (depth < (std::numeric_limits<int>::max)()) ++depth;
            } else if (k == TokKind::CloseBrace) {
                --depth;
            }
        }
    }
};

inline uint16_t ReadU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}
inline uint32_t ReadU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
inline float ReadF32LE(const uint8_t* p) {
    uint32_t u = ReadU32LE(p);
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}
inline double ReadF64LE(const uint8_t* p) {
    uint64_t lo = ReadU32LE(p);
    uint64_t hi = ReadU32LE(p + 4);
    uint64_t u = lo | (hi << 32);
    double d = 0.0;
    std::memcpy(&d, &u, sizeof(d));
    return d;
}

bool TokenizeBinaryX(const uint8_t* data, size_t size, bool float64, TokenStream& out) {
    size_t pos = 16;
    while (size - pos >= 2u) {
        if (out.toks.size() >= kMaxTokens) return false;
        uint16_t tok = ReadU16LE(data + pos);
        pos += 2;
        switch (tok) {
            case 1: { // TOKEN_NAME
                if (size - pos < 4u) return false;
                uint32_t len = ReadU32LE(data + pos); pos += 4;
                if (len > kMaxStringLen || len > size - pos) return false;
                Token t;
                t.kind = TokKind::Name;
                t.text.assign(reinterpret_cast<const char*>(data + pos), len);
                pos += len;
                out.toks.push_back(std::move(t));
                break;
            }
            case 2: { // TOKEN_STRING
                if (size - pos < 4u) return false;
                uint32_t len = ReadU32LE(data + pos); pos += 4;
                if (len > kMaxStringLen || len > size - pos || size - pos - len < 2u) return false;
                Token t;
                t.kind = TokKind::String;
                t.text.assign(reinterpret_cast<const char*>(data + pos), len);
                pos += len;
                pos += 2; // terminator token (comma or semicolon)
                out.toks.push_back(std::move(t));
                break;
            }
            case 3: { // TOKEN_INTEGER
                if (size - pos < 4u) return false;
                int32_t v = static_cast<int32_t>(ReadU32LE(data + pos)); pos += 4;
                Token t;
                t.kind = TokKind::Int;
                t.ival = v;
                out.toks.push_back(std::move(t));
                break;
            }
            case 5: { // TOKEN_GUID
                if (size - pos < 16u) return false;
                pos += 16;
                Token t;
                t.kind = TokKind::Guid;
                out.toks.push_back(std::move(t));
                break;
            }
            case 6: { // TOKEN_INTEGER_LIST
                if (size - pos < 4u) return false;
                uint32_t count = ReadU32LE(data + pos); pos += 4;
                if (count > (size - pos) / 4u) return false;
                if (count > kMaxTokens - out.toks.size()) return false;
                out.toks.reserve(out.toks.size() + count);
                for (uint32_t i = 0; i < count; ++i) {
                    int32_t v = static_cast<int32_t>(ReadU32LE(data + pos));
                    pos += 4;
                    Token t;
                    t.kind = TokKind::Int;
                    t.ival = v;
                    out.toks.push_back(t);
                }
                break;
            }
            case 7: { // TOKEN_FLOAT_LIST
                if (size - pos < 4u) return false;
                uint32_t count = ReadU32LE(data + pos); pos += 4;
                size_t elemSz = float64 ? 8u : 4u;
                if (count > (size - pos) / elemSz) return false;
                if (count > kMaxTokens - out.toks.size()) return false;
                out.toks.reserve(out.toks.size() + count);
                for (uint32_t i = 0; i < count; ++i) {
                    Token t;
                    t.kind = TokKind::Float;
                    double d = float64 ? ReadF64LE(data + pos) : static_cast<double>(ReadF32LE(data + pos));
                    t.fval = std::isfinite(d) ? d : 0.0;
                    pos += elemSz;
                    out.toks.push_back(t);
                }
                break;
            }
            case 10: { // TOKEN_OBRACE
                Token t; t.kind = TokKind::OpenBrace;
                out.toks.push_back(t);
                break;
            }
            case 11: { // TOKEN_CBRACE
                Token t; t.kind = TokKind::CloseBrace;
                out.toks.push_back(t);
                break;
            }
            case 12: case 13: case 14: case 15: case 16: case 17:
            case 18: case 19: case 20: case 21:
                // Punctuation separators (paren, bracket, angle, dot, comma, semicolon)
                break;
            case 31: { // TOKEN_TEMPLATE
                Token t; t.kind = TokKind::Name; t.text = "template";
                out.toks.push_back(std::move(t));
                break;
            }
            case 32: case 33: case 34:
            case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47:
            case 48: case 49: case 50: case 51: case 52: case 53: case 54: case 55:
                // Type keywords inside template definitions (skipped when skipping template block)
                break;
            default:
                return false;
        }
    }
    return true;
}

bool TokenizeTextX(const uint8_t* data, size_t size, size_t startPos, TokenStream& out) {
    const char* s = reinterpret_cast<const char*>(data);
    size_t pos = startPos;
    while (pos < size) {
        if (out.toks.size() >= kMaxTokens) return false;
        char c = s[pos];
        // Whitespace and separators
        if (std::isspace(static_cast<unsigned char>(c)) || c == ';' || c == ',' || c == '[' || c == ']' || c == '(' || c == ')') {
            ++pos;
            continue;
        }
        // Comments: // or #
        if (c == '#' || (c == '/' && pos + 1 < size && s[pos + 1] == '/')) {
            while (pos < size && s[pos] != '\n') ++pos;
            continue;
        }
        // Braces
        if (c == '{') {
            Token t; t.kind = TokKind::OpenBrace;
            out.toks.push_back(t);
            ++pos;
            continue;
        }
        if (c == '}') {
            Token t; t.kind = TokKind::CloseBrace;
            out.toks.push_back(t);
            ++pos;
            continue;
        }
        // GUID <...>
        if (c == '<') {
            size_t end = pos + 1;
            while (end < size && s[end] != '>') {
                if (end - pos > kMaxStringLen) return false;
                ++end;
            }
            if (end < size) ++end;
            Token t;
            t.kind = TokKind::Guid;
            t.text.assign(s + pos, end - pos);
            out.toks.push_back(std::move(t));
            pos = end;
            continue;
        }
        // Quoted string
        if (c == '"') {
            ++pos;
            std::string val;
            while (pos < size && s[pos] != '"') {
                if (val.size() >= kMaxStringLen) return false;
                if (s[pos] == '\\' && pos + 1 < size) {
                    ++pos;
                    val.push_back(s[pos++]);
                } else {
                    val.push_back(s[pos++]);
                }
            }
            if (pos < size && s[pos] == '"') ++pos;
            Token t;
            t.kind = TokKind::String;
            t.text = std::move(val);
            out.toks.push_back(std::move(t));
            continue;
        }
        // Number (starts with digit, '+', '-', or '.')
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            ((c == '-' || c == '+' || c == '.') && pos + 1 < size &&
             (std::isdigit(static_cast<unsigned char>(s[pos + 1])) || s[pos + 1] == '.'))) {
            size_t start = pos;
            bool isFloat = false;
            if (s[pos] == '-' || s[pos] == '+') ++pos;
            while (pos < size && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            if (pos < size && s[pos] == '.') {
                isFloat = true;
                ++pos;
                while (pos < size && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            }
            if (pos < size && (s[pos] == 'e' || s[pos] == 'E')) {
                isFloat = true;
                ++pos;
                if (pos < size && (s[pos] == '+' || s[pos] == '-')) ++pos;
                while (pos < size && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            }
            if (pos - start > 128u) return false;
            std::string numStr(s + start, pos - start);
            Token t;
            errno = 0;
            if (isFloat) {
                t.kind = TokKind::Float;
                double d = std::strtod(numStr.c_str(), nullptr);
                t.fval = std::isfinite(d) ? d : 0.0;
            } else {
                t.kind = TokKind::Int;
                long long v = std::strtoll(numStr.c_str(), nullptr, 10);
                t.ival = (errno == ERANGE) ? 0 : static_cast<int64_t>(v);
            }
            out.toks.push_back(t);
            continue;
        }
        // Identifier / name (may contain letters, digits, '_', '-', '.')
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t start = pos;
            while (pos < size) {
                char ch = s[pos];
                if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-' || ch == '.') {
                    if (pos - start >= kMaxStringLen) return false;
                    ++pos;
                } else {
                    break;
                }
            }
            Token t;
            t.kind = TokKind::Name;
            t.text.assign(s + start, pos - start);
            out.toks.push_back(std::move(t));
            continue;
        }
        // Skip any other punctuation (e.g. standalone '.')
        ++pos;
    }
    return true;
}

bool TokenizeXData(const std::vector<uint8_t>& bytes, TokenStream& out) {
    if (bytes.size() < 16) return false;
    if (std::memcmp(bytes.data(), "xof ", 4) != 0) return false;
    // bytes[4..7] = version ("0302", "0303", etc.)
    // bytes[8..11] = format ("txt ", "bin ", "tzip", "bzip")
    // bytes[12..15] = float bits ("0032" or "0064")
    bool float64 = (std::memcmp(bytes.data() + 12, "0064", 4) == 0);
    if (std::memcmp(bytes.data() + 8, "bin", 3) == 0) {
        return TokenizeBinaryX(bytes.data(), bytes.size(), float64, out);
    }
    if (std::memcmp(bytes.data() + 8, "txt", 3) == 0) {
        return TokenizeTextX(bytes.data(), bytes.size(), 16, out);
    }
    return false;
}

// =============================================================================
// Parsed Material & Loader Context
// =============================================================================
struct ParsedMaterial {
    std::string name;
    D3DCOLOR faceColor = 0xFFFFFFFFu;
    MaterialImpl* material = nullptr; // owning AddRef
    TextureImpl* texture = nullptr;   // owning AddRef

    ParsedMaterial() = default;
    ~ParsedMaterial() {
        if (material) material->BaseRelease();
        if (texture) texture->BaseRelease();
    }
    ParsedMaterial(const ParsedMaterial& o)
        : name(o.name), faceColor(o.faceColor), material(o.material), texture(o.texture) {
        if (material) material->BaseAddRef();
        if (texture) texture->BaseAddRef();
    }
    ParsedMaterial& operator=(const ParsedMaterial& o) {
        if (this == &o) return *this;
        if (o.material) o.material->BaseAddRef();
        if (o.texture) o.texture->BaseAddRef();
        if (material) material->BaseRelease();
        if (texture) texture->BaseRelease();
        name = o.name;
        faceColor = o.faceColor;
        material = o.material;
        texture = o.texture;
        return *this;
    }
};

struct XParserContext {
    Direct3DRMImpl* owner = nullptr;
    D3DRMLOADTEXTURECALLBACK texCb = nullptr;
    LPVOID texArg = nullptr;
    std::string baseDir;
    TokenStream ts;

    std::map<std::string, ParsedMaterial> namedMaterials;
    std::map<std::string, FrameImpl*> namedFrames; // non-owning; owned by topFrames or hierarchy
    std::vector<FrameImpl*> topFrames;             // owning AddRef
    std::vector<MeshBuilderImpl*> topMeshes;       // owning AddRef
    std::vector<AnimationSetImpl*> topAnimSets;    // owning AddRef
    std::vector<TextureImpl*> loadedTextures;      // temporary refs

    size_t totalFrames_   = 0;
    size_t totalMeshes_   = 0;
    size_t totalVertices_ = 0;
    size_t totalFaces_    = 0;
    size_t totalAnimSets_ = 0;

    ~XParserContext() {
        for (auto* f : topFrames) f->BaseRelease();
        for (auto* m : topMeshes) m->BaseRelease();
        for (auto* a : topAnimSets) a->BaseRelease();
        for (auto* t : loadedTextures) t->BaseRelease();
    }

    TextureImpl* LoadTextureByName(const std::string& rawName) {
        if (rawName.empty()) return nullptr;
        if (texCb) {
            LPDIRECT3DRMTEXTURE pTex = nullptr;
            std::string mutableName = rawName;
            HRESULT hr = texCb(mutableName.data(), texArg, &pTex);
            if (SUCCEEDED(hr) && pTex) {
                auto* impl = UnwrapAs<TextureImpl>(pTex, ObjKind::Texture);
                if (impl) {
                    // Callback gave us a ref; keep it or pass to caller
                    return impl;
                }
                pTex->Release();
            }
            return nullptr;
        }
        // Fallback: try loading from baseDir + rawName, or rawName directly
        std::string norm = rawName;
        std::replace(norm.begin(), norm.end(), '\\', '/');
        LPDIRECT3DRMTEXTURE pTex = nullptr;
        if (!baseDir.empty() && SUCCEEDED(owner->LoadTexture((baseDir + norm).c_str(), &pTex)) && pTex) {
            return UnwrapAs<TextureImpl>(pTex, ObjKind::Texture);
        }
        if (SUCCEEDED(owner->LoadTexture(norm.c_str(), &pTex)) && pTex) {
            return UnwrapAs<TextureImpl>(pTex, ObjKind::Texture);
        }
        return nullptr;
    }

    void SkipOptionalGuid() {
        if (ts.Peek().kind == TokKind::Guid) ts.Next();
    }

    bool ParseMaterialBlock(const std::string& objName, ParsedMaterial& out) {
        // Assumes OpenBrace already consumed
        SkipOptionalGuid();
        float r = 1, g = 1, b = 1, a = 1;
        float power = 0;
        float sr = 0, sg = 0, sb = 0;
        float er = 0, eg = 0, eb = 0;
        ts.ReadFloat(r, 1.0f); ts.ReadFloat(g, 1.0f); ts.ReadFloat(b, 1.0f); ts.ReadFloat(a, 1.0f);
        ts.ReadFloat(power, 0.0f);
        ts.ReadFloat(sr, 0.0f); ts.ReadFloat(sg, 0.0f); ts.ReadFloat(sb, 0.0f);
        ts.ReadFloat(er, 0.0f); ts.ReadFloat(eg, 0.0f); ts.ReadFloat(eb, 0.0f);

        out.name = objName;
        out.faceColor = D3DRMCreateColorRGBA(r, g, b, a);
        auto* mat = new MaterialImpl(owner, power);
        mat->SetSpecular(sr, sg, sb);
        mat->SetEmissive(er, eg, eb);
        if (!objName.empty()) mat->ObjSetName(objName.c_str());
        if (out.material) out.material->BaseRelease();
        out.material = mat;

        // Parse nested blocks (e.g. TextureFilename) until '}'
        while (!ts.Eof() && ts.Peek().kind != TokKind::CloseBrace) {
            if (ts.Peek().kind == TokKind::Name) {
                std::string subType = ToLower(ts.Next().text);
                std::string subName;
                if (ts.Peek().kind == TokKind::Name) subName = ts.Next().text;
                if (ts.Match(TokKind::OpenBrace)) {
                    if (subType == "texturefilename") {
                        SkipOptionalGuid();
                        std::string texFile;
                        if (ts.ReadString(texFile)) {
                            TextureImpl* tex = LoadTextureByName(texFile);
                            if (tex) {
                                if (out.texture) out.texture->BaseRelease();
                                out.texture = tex;
                            }
                        }
                        ts.SkipBalancedBlock();
                    } else {
                        ts.SkipBalancedBlock();
                    }
                }
            } else if (ts.Match(TokKind::OpenBrace)) {
                ts.SkipBalancedBlock();
            } else {
                ts.Next();
            }
        }
        ts.Match(TokKind::CloseBrace);

        if (!objName.empty() && namedMaterials.size() < kMaxNamedEntries) {
            namedMaterials[objName] = out;
            namedMaterials[ToLower(objName)] = out;
        }
        return true;
    }

    MeshBuilderImpl* ParseMeshBlock(const std::string& objName) {
        // Assumes OpenBrace already consumed
        SkipOptionalGuid();
        if (totalMeshes_ >= kMaxTotalMeshes) {
            ts.SkipBalancedBlock();
            return nullptr;
        }
        int64_t nVerts = 0;
        if (!ts.ReadInt(nVerts) || nVerts < 0 ||
            static_cast<uint64_t>(nVerts) > kMaxVerticesPerMesh ||
            static_cast<uint64_t>(nVerts) > kMaxTotalVertices - totalVertices_) {
            ts.SkipBalancedBlock();
            return nullptr;
        }
        ++totalMeshes_;
        auto* mb = new MeshBuilderImpl(owner);
        if (!objName.empty()) mb->ObjSetName(objName.c_str());

        const size_t reserveVerts = std::min<size_t>(static_cast<size_t>(nVerts), ts.Remaining() / 3u);
        mb->vertices_.reserve(reserveVerts);

        for (int64_t i = 0; i < nVerts; ++i) {
            float x = 0, y = 0, z = 0;
            if (!ts.ReadFloat(x) || !ts.ReadFloat(y) || !ts.ReadFloat(z)) break;
            mb->vertices_.push_back({ x, y, z });
        }
        totalVertices_ += mb->vertices_.size();
        mb->uvs_.resize(mb->vertices_.size(), { 0.0f, 0.0f });
        mb->vertexColors_.resize(mb->vertices_.size(), 0xFFFFFFFFu);

        int64_t nFaces = 0;
        if (!ts.ReadInt(nFaces) || nFaces < 0) {
            nFaces = 0;
        }
        if (static_cast<uint64_t>(nFaces) > kMaxFacesPerMesh) {
            nFaces = static_cast<int64_t>(kMaxFacesPerMesh);
        }
        if (static_cast<uint64_t>(nFaces) > kMaxTotalFaces - totalFaces_) {
            nFaces = static_cast<int64_t>(kMaxTotalFaces - totalFaces_);
        }
        const size_t reserveFaces = std::min<size_t>(static_cast<size_t>(nFaces), ts.Remaining());
        mb->faces_.reserve(reserveFaces);

        for (int64_t f = 0; f < nFaces; ++f) {
            int64_t nIdx = 0;
            if (!ts.ReadInt(nIdx) || nIdx < 0) break;
            if (static_cast<uint64_t>(nIdx) > kMaxFaceVertices ||
                static_cast<uint64_t>(nIdx) > ts.Remaining()) {
                break;
            }
            auto* face = new FaceImpl(owner, mb);
            face->vIndices_.reserve(static_cast<size_t>(nIdx));
            face->nIndices_.reserve(static_cast<size_t>(nIdx));
            bool faceValid = true;
            for (int64_t k = 0; k < nIdx; ++k) {
                int64_t vi = 0;
                if (!ts.ReadInt(vi)) {
                    faceValid = false;
                    break;
                }
                if (vi < 0 || static_cast<uint64_t>(vi) >= mb->vertices_.size()) {
                    faceValid = false;
                    continue;
                }
                face->vIndices_.push_back(static_cast<DWORD>(vi));
                face->nIndices_.push_back(UINT32_MAX);
            }
            if (faceValid) {
                mb->faces_.push_back(face);
                ++totalFaces_;
            } else {
                face->builder_ = nullptr;
                face->BaseRelease();
            }
        }

        // Parse child data objects inside Mesh { ... }
        while (!ts.Eof() && ts.Peek().kind != TokKind::CloseBrace) {
            if (ts.Peek().kind == TokKind::Name) {
                std::string subType = ToLower(ts.Next().text);
                std::string subName;
                if (ts.Peek().kind == TokKind::Name) subName = ts.Next().text;
                if (!ts.Match(TokKind::OpenBrace)) continue;

                if (subType == "meshnormals") {
                    SkipOptionalGuid();
                    int64_t nNorms = 0;
                    if (ts.ReadInt(nNorms) && nNorms > 0 &&
                        static_cast<uint64_t>(nNorms) <= kMaxNormalsPerMesh) {
                        mb->normals_.clear();
                        mb->normals_.reserve(std::min<size_t>(static_cast<size_t>(nNorms), ts.Remaining() / 3u));
                        for (int64_t i = 0; i < nNorms; ++i) {
                            float nx = 0, ny = 1, nz = 0;
                            if (!ts.ReadFloat(nx, 0.0f) || !ts.ReadFloat(ny, 1.0f) || !ts.ReadFloat(nz, 0.0f)) break;
                            mb->normals_.push_back({ nx, ny, nz });
                        }
                    }
                    int64_t nFaceNorms = 0;
                    if (ts.ReadInt(nFaceNorms) && nFaceNorms > 0 &&
                        static_cast<uint64_t>(nFaceNorms) <= kMaxFacesPerMesh) {
                        for (int64_t f = 0; f < nFaceNorms; ++f) {
                            int64_t cnt = 0;
                            if (!ts.ReadInt(cnt) || cnt < 0 ||
                                static_cast<uint64_t>(cnt) > kMaxFaceVertices ||
                                static_cast<uint64_t>(cnt) > ts.Remaining()) {
                                break;
                            }
                            for (int64_t k = 0; k < cnt; ++k) {
                                int64_t ni = 0;
                                if (!ts.ReadInt(ni)) break;
                                if (f < static_cast<int64_t>(mb->faces_.size()) &&
                                    k < static_cast<int64_t>(mb->faces_[static_cast<size_t>(f)]->nIndices_.size()) &&
                                    ni >= 0 && static_cast<uint64_t>(ni) < mb->normals_.size()) {
                                    mb->faces_[static_cast<size_t>(f)]->nIndices_[static_cast<size_t>(k)] = static_cast<DWORD>(ni);
                                }
                            }
                        }
                    }
                    ts.SkipBalancedBlock();
                } else if (subType == "meshtexturecoords") {
                    SkipOptionalGuid();
                    int64_t nCoords = 0;
                    if (ts.ReadInt(nCoords) && nCoords > 0 &&
                        static_cast<uint64_t>(nCoords) <= kMaxUVsPerMesh) {
                        const size_t maxReadable = std::min<size_t>(static_cast<size_t>(nCoords), ts.Remaining() / 2u);
                        if (maxReadable > mb->uvs_.size()) {
                            mb->uvs_.resize(maxReadable, { 0.0f, 0.0f });
                        }
                        for (size_t i = 0; i < maxReadable; ++i) {
                            float u = 0, v = 0;
                            if (!ts.ReadFloat(u) || !ts.ReadFloat(v)) break;
                            mb->uvs_[i] = { u, v };
                        }
                    }
                    ts.SkipBalancedBlock();
                } else if (subType == "meshvertexcolors") {
                    SkipOptionalGuid();
                    int64_t nCols = 0;
                    if (ts.ReadInt(nCols) && nCols > 0 &&
                        static_cast<uint64_t>(nCols) <= kMaxVertexColorsPerMesh) {
                        mb->colorSource_ = D3DRMCOLOR_FROMVERTEX;
                        const size_t maxReadable = std::min<size_t>(static_cast<size_t>(nCols), ts.Remaining() / 5u);
                        for (size_t i = 0; i < maxReadable; ++i) {
                            int64_t idx = 0;
                            float r = 1, g = 1, b = 1, a = 1;
                            if (!ts.ReadInt(idx) ||
                                !ts.ReadFloat(r, 1.0f) || !ts.ReadFloat(g, 1.0f) ||
                                !ts.ReadFloat(b, 1.0f) || !ts.ReadFloat(a, 1.0f)) {
                                break;
                            }
                            if (idx >= 0 && static_cast<uint64_t>(idx) < mb->vertexColors_.size()) {
                                mb->vertexColors_[static_cast<size_t>(idx)] = D3DRMCreateColorRGBA(r, g, b, a);
                            }
                        }
                    }
                    ts.SkipBalancedBlock();
                } else if (subType == "meshmateriallist") {
                    SkipOptionalGuid();
                    int64_t nMats = 0, nFaceIdx = 0;
                    ts.ReadInt(nMats);
                    ts.ReadInt(nFaceIdx);
                    std::vector<int64_t> faceMatIdx;
                    if (nFaceIdx > 0 && static_cast<uint64_t>(nFaceIdx) <= kMaxFacesPerMesh) {
                        const size_t maxReadable = std::min<size_t>(static_cast<size_t>(nFaceIdx), ts.Remaining());
                        faceMatIdx.reserve(maxReadable);
                        for (size_t i = 0; i < maxReadable; ++i) {
                            int64_t mi = 0;
                            if (!ts.ReadInt(mi)) break;
                            faceMatIdx.push_back(mi);
                        }
                    }
                    std::vector<ParsedMaterial> mats;
                    while (!ts.Eof() && ts.Peek().kind != TokKind::CloseBrace) {
                        if (ts.Peek().kind == TokKind::Name) {
                            std::string mType = ToLower(ts.Next().text);
                            std::string mName;
                            if (ts.Peek().kind == TokKind::Name) mName = ts.Next().text;
                            if (ts.Match(TokKind::OpenBrace)) {
                                if (mType == "material" && mats.size() < kMaxMaterialsPerMesh) {
                                    ParsedMaterial pm;
                                    ParseMaterialBlock(mName, pm);
                                    mats.push_back(std::move(pm));
                                } else {
                                    ts.SkipBalancedBlock();
                                }
                            }
                        } else if (ts.Match(TokKind::OpenBrace)) {
                            // Named material reference: { matName }
                            std::string refName;
                            if (ts.Peek().kind == TokKind::Name) refName = ts.Next().text;
                            ts.SkipBalancedBlock();
                            if (mats.size() < kMaxMaterialsPerMesh) {
                                auto it = namedMaterials.find(refName);
                                if (it == namedMaterials.end()) it = namedMaterials.find(ToLower(refName));
                                if (it != namedMaterials.end()) {
                                    mats.push_back(it->second);
                                } else {
                                    mats.emplace_back();
                                }
                            }
                        } else {
                            ts.Next();
                        }
                    }
                    ts.Match(TokKind::CloseBrace);

                    // Apply materials to faces
                    for (size_t fi = 0; fi < mb->faces_.size(); ++fi) {
                        int64_t mi = 0;
                        if (fi < faceMatIdx.size()) mi = faceMatIdx[fi];
                        else if (!faceMatIdx.empty()) mi = faceMatIdx.back();
                        if (mi >= 0 && static_cast<uint64_t>(mi) < mats.size()) {
                            const auto& pm = mats[static_cast<size_t>(mi)];
                            FaceImpl* face = mb->faces_[fi];
                            face->color_ = pm.faceColor;
                            face->colorSet_ = true;
                            if (pm.material) {
                                if (face->material_) face->material_->BaseRelease();
                                face->material_ = pm.material;
                                face->material_->BaseAddRef();
                            }
                            if (pm.texture) {
                                if (face->texture_) face->texture_->BaseRelease();
                                face->texture_ = pm.texture;
                                face->texture_->BaseAddRef();
                            }
                        }
                    }
                } else {
                    ts.SkipBalancedBlock();
                }
            } else if (ts.Match(TokKind::OpenBrace)) {
                ts.SkipBalancedBlock();
            } else {
                ts.Next();
            }
        }
        ts.Match(TokKind::CloseBrace);
        return mb;
    }

    FrameImpl* ParseFrameBlock(const std::string& objName, FrameImpl* parent, int depth) {
        // Assumes OpenBrace already consumed
        SkipOptionalGuid();
        if (depth >= kMaxRecursionDepth || totalFrames_ >= kMaxTotalFrames) {
            ts.SkipBalancedBlock();
            return nullptr;
        }
        ++totalFrames_;
        auto* frame = new FrameImpl(owner, parent);
        if (!objName.empty()) {
            frame->ObjSetName(objName.c_str());
            if (namedFrames.size() < kMaxNamedEntries) {
                namedFrames[objName] = frame;
                namedFrames[ToLower(objName)] = frame;
            }
        }

        while (!ts.Eof() && ts.Peek().kind != TokKind::CloseBrace) {
            if (ts.Peek().kind == TokKind::Name) {
                std::string subType = ToLower(ts.Next().text);
                std::string subName;
                if (ts.Peek().kind == TokKind::Name) subName = ts.Next().text;
                if (!ts.Match(TokKind::OpenBrace)) continue;

                if (subType == "frametransformmatrix") {
                    SkipOptionalGuid();
                    Mat4 m = Mat4::Identity();
                    for (int r = 0; r < 4; ++r) {
                        for (int c = 0; c < 4; ++c) {
                            float fallback = (r == c) ? 1.0f : 0.0f;
                            float v = fallback;
                            ts.ReadFloat(v, fallback);
                            m.m[r][c] = v;
                        }
                    }
                    frame->SetLocalMatrix(m);
                    ts.SkipBalancedBlock();
                } else if (subType == "frame") {
                    FrameImpl* child = ParseFrameBlock(subName, frame, depth + 1);
                    if (child) child->BaseRelease(); // parent holds ref via FrameImpl ctor
                } else if (subType == "mesh") {
                    MeshBuilderImpl* mb = ParseMeshBlock(subName);
                    if (mb) {
                        frame->AddVisual(mb->AsMB1());
                        mb->BaseRelease();
                    }
                } else if (subType == "material") {
                    ParsedMaterial pm;
                    ParseMaterialBlock(subName, pm);
                } else if (subType == "progressivemesh") {
                    // Parse embedded base mesh if present, else skip cleanly
                    MeshBuilderImpl* mb = ParseMeshBlock(subName);
                    if (mb) {
                        frame->AddVisual(mb->AsMB1());
                        mb->BaseRelease();
                    }
                } else {
                    ts.SkipBalancedBlock();
                }
            } else if (ts.Match(TokKind::OpenBrace)) {
                ts.SkipBalancedBlock();
            } else {
                ts.Next();
            }
        }
        ts.Match(TokKind::CloseBrace);
        return frame;
    }

    AnimationImpl* ParseAnimationBlock(const std::string& objName, FrameImpl* lookupRoot) {
        // Assumes OpenBrace already consumed
        SkipOptionalGuid();
        auto* anim = new AnimationImpl(owner);
        if (!objName.empty()) anim->ObjSetName(objName.c_str());

        while (!ts.Eof() && ts.Peek().kind != TokKind::CloseBrace) {
            if (ts.Peek().kind == TokKind::Name) {
                std::string subType = ToLower(ts.Next().text);
                std::string subName;
                if (ts.Peek().kind == TokKind::Name) subName = ts.Next().text;
                if (!ts.Match(TokKind::OpenBrace)) continue;

                if (subType == "animationkey") {
                    SkipOptionalGuid();
                    int64_t keyType = 0, nKeys = 0;
                    if (ts.ReadInt(keyType) && ts.ReadInt(nKeys) &&
                        nKeys > 0 && static_cast<uint64_t>(nKeys) <= kMaxAnimKeys) {
                        for (int64_t k = 0; k < nKeys; ++k) {
                            int64_t t = 0, nVals = 0;
                            if (!ts.ReadInt(t)) break;
                            if (!ts.ReadInt(nVals) || nVals < 0 ||
                                static_cast<uint64_t>(nVals) > kMaxAnimKeyValues ||
                                static_cast<uint64_t>(nVals) > ts.Remaining()) {
                                break;
                            }
                            std::vector<float> vals(static_cast<size_t>(nVals), 0.0f);
                            bool okVals = true;
                            for (int64_t j = 0; j < nVals; ++j) {
                                if (!ts.ReadFloat(vals[static_cast<size_t>(j)])) {
                                    okVals = false;
                                    break;
                                }
                            }
                            if (!okVals) break;
                            D3DVALUE timeVal = SanitizeFloat(static_cast<D3DVALUE>(t));
                            if (keyType == 0 && vals.size() >= 4) {
                                // Rotation quaternion (w, x, y, z)
                                D3DRMQUATERNION q;
                                q.s = vals[0];
                                q.v = { vals[1], vals[2], vals[3] };
                                anim->AddRotateKey(timeVal, &q);
                            } else if (keyType == 1 && vals.size() >= 3) {
                                anim->AddScaleKey(timeVal, vals[0], vals[1], vals[2]);
                            } else if (keyType == 2 && vals.size() >= 3) {
                                anim->AddPositionKey(timeVal, vals[0], vals[1], vals[2]);
                            } else if ((keyType == 3 || keyType == 4) && vals.size() >= 16) {
                                Mat4 m;
                                for (int r = 0; r < 4; ++r)
                                    for (int c = 0; c < 4; ++c)
                                        m.m[r][c] = vals[r * 4 + c];
                                anim->AddMatrixKey(timeVal, m);
                            }
                        }
                    }
                    ts.SkipBalancedBlock();
                } else if (subType == "animationoptions") {
                    SkipOptionalGuid();
                    int64_t openClosed = 0, posQuality = 0;
                    ts.ReadInt(openClosed);
                    ts.ReadInt(posQuality);
                    D3DRMANIMATIONOPTIONS opts = D3DRMANIMATION_SCALEANDROTATION | D3DRMANIMATION_POSITION;
                    opts |= (openClosed == 0) ? D3DRMANIMATION_CLOSED : D3DRMANIMATION_OPEN;
                    opts |= (posQuality == 0) ? D3DRMANIMATION_SPLINEPOSITION : D3DRMANIMATION_LINEARPOSITION;
                    anim->SetOptions(opts);
                    ts.SkipBalancedBlock();
                } else {
                    ts.SkipBalancedBlock();
                }
            } else if (ts.Match(TokKind::OpenBrace)) {
                // Target frame reference: { frameName }
                std::string refName;
                if (ts.Peek().kind == TokKind::Name) refName = ts.Next().text;
                ts.SkipBalancedBlock();
                if (!refName.empty()) {
                    FrameImpl* target = nullptr;
                    auto it = namedFrames.find(refName);
                    if (it == namedFrames.end()) it = namedFrames.find(ToLower(refName));
                    if (it != namedFrames.end()) target = it->second;
                    if (!target && lookupRoot) {
                        // Search subtree under lookupRoot (bounded)
                        std::vector<FrameImpl*> stack{ lookupRoot };
                        size_t visited = 0;
                        while (!stack.empty() && visited < kMaxFrameSearchNodes) {
                            FrameImpl* cur = stack.back();
                            stack.pop_back();
                            ++visited;
                            if (cur->Name() == refName || ToLower(cur->Name()) == ToLower(refName)) {
                                target = cur;
                                break;
                            }
                            for (auto* ch : cur->children_) stack.push_back(ch);
                        }
                    }
                    if (!target && owner) {
                        target = owner->FindFrameByName(refName.c_str());
                    }
                    if (target) {
                        anim->SetFrame(target->AsFrame3());
                    }
                }
            } else {
                ts.Next();
            }
        }
        ts.Match(TokKind::CloseBrace);
        return anim;
    }

    AnimationSetImpl* ParseAnimationSetBlock(const std::string& objName, FrameImpl* lookupRoot) {
        SkipOptionalGuid();
        if (totalAnimSets_ >= kMaxAnimSets) {
            ts.SkipBalancedBlock();
            return nullptr;
        }
        ++totalAnimSets_;
        auto* aset = new AnimationSetImpl(owner);
        if (!objName.empty()) aset->ObjSetName(objName.c_str());

        size_t nAnims = 0;
        while (!ts.Eof() && ts.Peek().kind != TokKind::CloseBrace) {
            if (ts.Peek().kind == TokKind::Name) {
                std::string subType = ToLower(ts.Next().text);
                std::string subName;
                if (ts.Peek().kind == TokKind::Name) subName = ts.Next().text;
                if (!ts.Match(TokKind::OpenBrace)) continue;

                if (subType == "animation" && nAnims < kMaxAnimsPerSet) {
                    ++nAnims;
                    AnimationImpl* anim = ParseAnimationBlock(subName, lookupRoot);
                    if (anim) {
                        aset->AddAnimation(anim->AsAnim2());
                        anim->BaseRelease();
                    }
                } else {
                    ts.SkipBalancedBlock();
                }
            } else if (ts.Match(TokKind::OpenBrace)) {
                ts.SkipBalancedBlock();
            } else {
                ts.Next();
            }
        }
        ts.Match(TokKind::CloseBrace);
        return aset;
    }

    bool ParseTopLevel(FrameImpl* lookupRoot) {
        while (!ts.Eof()) {
            if (ts.Peek().kind != TokKind::Name) {
                ts.Next();
                continue;
            }
            std::string typeName = ToLower(ts.Next().text);
            std::string objName;
            if (ts.Peek().kind == TokKind::Name) {
                objName = ts.Next().text;
            }
            if (!ts.Match(TokKind::OpenBrace)) {
                continue;
            }
            if (typeName == "template" || typeName == "header") {
                ts.SkipBalancedBlock();
            } else if (typeName == "material") {
                ParsedMaterial pm;
                ParseMaterialBlock(objName, pm);
            } else if (typeName == "frame") {
                FrameImpl* f = ParseFrameBlock(objName, nullptr, 0);
                if (f) topFrames.push_back(f);
            } else if (typeName == "mesh") {
                MeshBuilderImpl* mb = ParseMeshBlock(objName);
                if (mb) topMeshes.push_back(mb);
            } else if (typeName == "animationset") {
                AnimationSetImpl* aset = ParseAnimationSetBlock(objName, lookupRoot);
                if (aset) topAnimSets.push_back(aset);
            } else if (typeName == "progressivemesh") {
                MeshBuilderImpl* mb = ParseMeshBlock(objName);
                if (mb) topMeshes.push_back(mb);
            } else {
                // Unknown custom template (e.g. ViewpointCopyright) — skip cleanly
                ts.SkipBalancedBlock();
            }
        }
        return true;
    }
};

void MergeMeshBuilderTransformed(MeshBuilderImpl* dst, const MeshBuilderImpl* src, const Mat4& xform, int depth = 0) {
    if (!dst || !src || depth >= kMaxRecursionDepth) return;
    if (dst->vertices_.size() >= kMaxTotalVertices || src->vertices_.size() > kMaxTotalVertices - dst->vertices_.size()) {
        return;
    }
    DWORD vBase = static_cast<DWORD>(dst->vertices_.size());
    DWORD nBase = static_cast<DWORD>(dst->normals_.size());

    for (const auto& v : src->vertices_) {
        dst->vertices_.push_back(xform.TransformPoint(v));
    }
    for (const auto& uv : src->uvs_) {
        dst->uvs_.push_back(uv);
    }
    while (dst->uvs_.size() < dst->vertices_.size()) dst->uvs_.push_back({ 0.0f, 0.0f });
    for (auto c : src->vertexColors_) {
        dst->vertexColors_.push_back(c);
    }
    while (dst->vertexColors_.size() < dst->vertices_.size()) dst->vertexColors_.push_back(0xFFFFFFFFu);

    for (const auto& n : src->normals_) {
        D3DVECTOR tn = xform.TransformDir(n);
        D3DRMVectorNormalize(&tn);
        dst->normals_.push_back(tn);
    }

    for (const auto* sf : src->faces_) {
        if (dst->faces_.size() >= kMaxTotalFaces) break;
        auto* nf = new FaceImpl(dst->Owner(), dst);
        nf->vIndices_.reserve(sf->vIndices_.size());
        nf->nIndices_.reserve(sf->nIndices_.size());
        bool valid = true;
        for (size_t i = 0; i < sf->vIndices_.size(); ++i) {
            if (sf->vIndices_[i] >= src->vertices_.size()) {
                valid = false;
                break;
            }
            nf->vIndices_.push_back(vBase + sf->vIndices_[i]);
            DWORD ni = i < sf->nIndices_.size() ? sf->nIndices_[i] : UINT32_MAX;
            if (ni != UINT32_MAX && ni < src->normals_.size()) {
                nf->nIndices_.push_back(nBase + ni);
            } else {
                nf->nIndices_.push_back(UINT32_MAX);
            }
        }
        if (!valid) {
            nf->builder_ = nullptr;
            nf->BaseRelease();
            continue;
        }
        nf->color_ = sf->color_;
        nf->colorSet_ = sf->colorSet_;
        nf->wrapU_ = sf->wrapU_;
        nf->wrapV_ = sf->wrapV_;
        if (sf->texture_) { nf->texture_ = sf->texture_; nf->texture_->BaseAddRef(); }
        if (sf->material_) { nf->material_ = sf->material_; nf->material_->BaseAddRef(); }
        dst->faces_.push_back(nf);
    }
    for (const auto* sm : src->subMeshes_) {
        MergeMeshBuilderTransformed(dst, sm, xform, depth + 1);
    }
}

void MergeFrameMeshesIntoBuilder(MeshBuilderImpl* dst, FrameImpl* frame, const Mat4& parentMat, int depth = 0) {
    if (!frame || depth >= kMaxRecursionDepth) return;
    Mat4 world = Mat4::Mul(frame->local_, parentMat);
    for (auto* vis : frame->visuals_) {
        if (auto* mb = UnwrapAs<MeshBuilderImpl>(vis, ObjKind::MeshBuilder)) {
            MergeMeshBuilderTransformed(dst, mb, world, depth + 1);
        }
    }
    for (auto* ch : frame->children_) {
        MergeFrameMeshesIntoBuilder(dst, ch, world, depth + 1);
    }
}

bool MatchesNameFilter(const std::string& objName, LPVOID objId, D3DRMLOADOPTIONS flags) {
    if ((flags & D3DRMLOAD_BYNAME) && objId) {
        const char* want = static_cast<const char*>(objId);
        return ToLower(objName) == ToLower(want);
    }
    return true;
}

} // namespace

HRESULT LoadXFile(
    Direct3DRMImpl* owner,
    LPVOID src,
    LPVOID objId,
    LPIID* iids,
    DWORD iidCount,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADCALLBACK loadCb,
    LPVOID loadArg,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg,
    FrameImpl* parentFrame)
{
    std::vector<uint8_t> bytes;
    std::string baseDir;
    if (!LoadSourceBytes(owner, src, flags, bytes, baseDir)) {
        return D3DRMERR_FILENOTFOUND;
    }

    XParserContext ctx;
    ctx.owner = owner;
    ctx.texCb = texCb;
    ctx.texArg = texArg;
    ctx.baseDir = baseDir;

    if (!TokenizeXData(bytes, ctx.ts)) {
        return D3DRMERR_BADFILE;
    }
    SceneLock lock; // reading the file didn't need it
    ctx.ParseTopLevel(parentFrame);

    // Attach top-level frames to parentFrame if given
    if (parentFrame) {
        for (auto* f : ctx.topFrames) {
            parentFrame->AddChild(f->AsFrame1());
        }
    }

    // Dispatch callback for requested IIDs (MUST AddRef object — QI already AddRefs!)
    if (loadCb && iids && iidCount > 0) {
        bool stopAfterFirst = (flags & D3DRMLOAD_FIRST) != 0;
        bool dispatchedAny = false;

        auto tryDispatch = [&](ObjectBase* obj) -> bool {
            if (!obj) return false;
            if (!MatchesNameFilter(obj->Name(), objId, flags)) return false;
            for (DWORD i = 0; i < iidCount; ++i) {
                if (!iids[i]) continue;
                void* iface = nullptr;
                if (SUCCEEDED(obj->BaseQueryInterface(*iids[i], &iface)) && iface) {
                    // Caller owns this ref (BaseQueryInterface incremented refcount)
                    loadCb(static_cast<LPDIRECT3DRMOBJECT>(iface), *iids[i], loadArg);
                    dispatchedAny = true;
                    return true;
                }
            }
            return false;
        };

        for (auto* f : ctx.topFrames) {
            if (tryDispatch(f) && stopAfterFirst) return D3DRM_OK;
        }
        for (auto* m : ctx.topMeshes) {
            if (tryDispatch(m) && stopAfterFirst) return D3DRM_OK;
        }
        for (auto* a : ctx.topAnimSets) {
            if (tryDispatch(a) && stopAfterFirst) return D3DRM_OK;
        }

        // If caller asked ONLY for MeshBuilder (not Frame), and file only had Frames containing Meshes,
        // dispatch meshes found inside the frame hierarchy!
        if (!dispatchedAny && !ctx.topFrames.empty()) {
            bool wantsMB = false;
            for (DWORD i = 0; i < iidCount; ++i) {
                if (iids[i] && (*iids[i] == D3DRM_IID_IDirect3DRMMeshBuilder ||
                                *iids[i] == D3DRM_IID_IDirect3DRMMeshBuilder2 ||
                                *iids[i] == D3DRM_IID_IDirect3DRMMeshBuilder3)) {
                    wantsMB = true;
                    break;
                }
            }
            if (wantsMB) {
                auto* merged = new MeshBuilderImpl(owner);
                for (auto* f : ctx.topFrames) {
                    MergeFrameMeshesIntoBuilder(merged, f, Mat4::Identity());
                }
                if (merged->GetVertexCount() > 0) {
                    tryDispatch(merged);
                }
                merged->BaseRelease();
            }
        }
    }

    return D3DRM_OK;
}

HRESULT LoadXIntoFrame(
    Direct3DRMImpl* owner,
    FrameImpl* targetFrame,
    LPVOID src,
    LPVOID name,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg)
{
    if (!targetFrame) return D3DRMERR_BADOBJECT;
    std::vector<uint8_t> bytes;
    std::string baseDir;
    if (!LoadSourceBytes(owner, src, flags, bytes, baseDir)) {
        return D3DRMERR_FILENOTFOUND;
    }

    XParserContext ctx;
    ctx.owner = owner;
    ctx.texCb = texCb;
    ctx.texArg = texArg;
    ctx.baseDir = baseDir;

    if (!TokenizeXData(bytes, ctx.ts)) {
        return D3DRMERR_BADFILE;
    }
    SceneLock lock; // reading the file didn't need it
    ctx.ParseTopLevel(targetFrame);

    bool stopFirst = (flags & D3DRMLOAD_FIRST) != 0;
    for (auto* f : ctx.topFrames) {
        if (!MatchesNameFilter(f->Name(), name, flags)) continue;
        targetFrame->AddChild(f->AsFrame1());
        if (stopFirst) return D3DRM_OK;
    }
    for (auto* m : ctx.topMeshes) {
        if (!MatchesNameFilter(m->Name(), name, flags)) continue;
        targetFrame->AddVisual(m->AsMB1());
        if (stopFirst) return D3DRM_OK;
    }
    return D3DRM_OK;
}

HRESULT LoadXIntoMeshBuilder(
    Direct3DRMImpl* owner,
    MeshBuilderImpl* targetMB,
    LPVOID src,
    LPVOID name,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg)
{
    if (!targetMB) return D3DRMERR_BADOBJECT;
    std::vector<uint8_t> bytes;
    std::string baseDir;
    if (!LoadSourceBytes(owner, src, flags, bytes, baseDir)) {
        return D3DRMERR_FILENOTFOUND;
    }

    XParserContext ctx;
    ctx.owner = owner;
    ctx.texCb = texCb;
    ctx.texArg = texArg;
    ctx.baseDir = baseDir;

    if (!TokenizeXData(bytes, ctx.ts)) {
        return D3DRMERR_BADFILE;
    }
    SceneLock lock; // reading the file didn't need it
    ctx.ParseTopLevel(nullptr);

    bool stopFirst = (flags & D3DRMLOAD_FIRST) != 0;
    bool loadedAny = false;

    for (auto* m : ctx.topMeshes) {
        if (!MatchesNameFilter(m->Name(), name, flags)) continue;
        MergeMeshBuilderTransformed(targetMB, m, Mat4::Identity());
        loadedAny = true;
        if (stopFirst) return D3DRM_OK;
    }
    for (auto* f : ctx.topFrames) {
        if (!MatchesNameFilter(f->Name(), name, flags)) continue;
        MergeFrameMeshesIntoBuilder(targetMB, f, Mat4::Identity());
        loadedAny = true;
        if (stopFirst) return D3DRM_OK;
    }

    // Even empty/template-only .x files (like default.x, empty.x) are valid syntax -> D3DRM_OK
    (void)loadedAny;
    return D3DRM_OK;
}

HRESULT LoadXIntoAnimationSet(
    Direct3DRMImpl* owner,
    AnimationSetImpl* targetSet,
    LPVOID src,
    LPVOID name,
    D3DRMLOADOPTIONS flags,
    D3DRMLOADTEXTURECALLBACK texCb,
    LPVOID texArg,
    FrameImpl* parentFrame)
{
    if (!targetSet) return D3DRMERR_BADOBJECT;
    std::vector<uint8_t> bytes;
    std::string baseDir;
    if (!LoadSourceBytes(owner, src, flags, bytes, baseDir)) {
        return D3DRMERR_FILENOTFOUND;
    }

    XParserContext ctx;
    ctx.owner = owner;
    ctx.texCb = texCb;
    ctx.texArg = texArg;
    ctx.baseDir = baseDir;

    if (!TokenizeXData(bytes, ctx.ts)) {
        return D3DRMERR_BADFILE;
    }
    SceneLock lock; // reading the file didn't need it
    ctx.ParseTopLevel(parentFrame);

    for (auto* aset : ctx.topAnimSets) {
        if (!MatchesNameFilter(aset->Name(), name, flags)) continue;
        for (auto* anim : aset->animations_) {
            targetSet->AddAnimation(anim->AsAnim2());
        }
        return D3DRM_OK;
    }
    return D3DRMERR_NOTFOUND;
}

} // namespace d3drm
