// vworlds_fuzz_regression.cpp : Standalone deterministic adversarial test suite
// covering V-Worlds' marshbuf codec, FastComm / VWComm framing, VWODB .vwc
// checkpoint/log reader, WDB V4 binary loader, and d3drm_sdl3 .x text+binary
// parser.
//
// Runs cleanly WITHOUT libFuzzer on both Linux (with or without ASan+UBSan)
// and Windows MSVC in <5 seconds.
//
// Usage:
//   vworlds_fuzz_regression [path/to/content]

#include "marshbuf_harness.h"
#include "wdb_harness.h"
#include "xloader_harness.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (cond) {                                                           \
            ++g_passed;                                                       \
        } else {                                                              \
            ++g_failed;                                                       \
            std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, msg); \
        }                                                                     \
    } while (0)

// Deterministic xorshift64* PRNG for reproducible mutation smoke tests
struct Rng {
    uint64_t s = 0x9E3779B97F4A7C15ULL;
    uint64_t Next() {
        uint64_t x = s;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        s = x;
        return x * 2685821657736338717ULL;
    }
    uint32_t Range(uint32_t n) { return static_cast<uint32_t>(Next() % n); }
};

void AppendU8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void AppendU16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}
void AppendU32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}
void AppendI32(std::vector<uint8_t>& b, int32_t v) {
    uint32_t u = 0u;
    std::memcpy(&u, &v, 4u);
    AppendU32(b, u);
}
void AppendF32(std::vector<uint8_t>& b, float f) {
    uint32_t u = 0u;
    std::memcpy(&u, &f, 4u);
    AppendU32(b, u);
}
void AppendF64(std::vector<uint8_t>& b, double d) {
    uint8_t raw[8];
    std::memcpy(raw, &d, 8u);
    b.insert(b.end(), raw, raw + 8);
}
void AppendBytes(std::vector<uint8_t>& b, const void* p, size_t n) {
    const auto* u = static_cast<const uint8_t*>(p);
    b.insert(b.end(), u, u + n);
}
void AppendStr(std::vector<uint8_t>& b, const char* s) {
    AppendBytes(b, s, std::strlen(s));
}
void AppendVarU32(std::vector<uint8_t>& b, uint32_t v) {
    uint8_t tmp[5];
    size_t n = vwguard::EncodeVarUInt32(v, tmp, sizeof(tmp));
    b.insert(b.end(), tmp, tmp + n);
}

// ============================================================================
// Valid smoke .wdb builder (byte-identical to d3drm_sdl3/tests/make_smoke_wdb.py)
// ============================================================================
std::vector<uint8_t> BuildSmokeWdb() {
    std::vector<uint8_t> b;
    AppendU32(b, vwguard::kWdbStamp);
    AppendU32(b, vwguard::kWdbVersion);
    AppendU32(b, 0xFF000000u); // bg color
    AppendU16(b, 0u);          // 0 collision boxes
    AppendF64(b, 1.0);         // yMax
    AppendF64(b, 0.0);         // yMin

    // Frame name "root"
    AppendU8(b, 4u);
    AppendStr(b, "root");

    // 4x4 identity
    const float ident[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };
    for (float v : ident) AppendF32(b, v);

    // Velocity, axis, theta
    AppendF32(b, 0.0f); AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    AppendF32(b, 0.0f); AppendF32(b, 1.0f); AppendF32(b, 0.0f);
    AppendF32(b, 0.0f);

    // 1 visual (mesh)
    AppendU16(b, 1u);
    // 3 vertices
    AppendU16(b, 3u);
    AppendF32(b, -1.0f); AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    AppendF32(b,  0.0f); AppendF32(b, 1.0f); AppendF32(b, 0.0f);
    AppendF32(b,  1.0f); AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    // 1 normal
    AppendU16(b, 1u);
    AppendF32(b, 0.0f); AppendF32(b, 0.0f); AppendF32(b, -1.0f);
    // 1 face, 16 bytes faceData: [3, 0, 0, 1, 0, 2, 0, 0]
    AppendU16(b, 1u);
    AppendU16(b, 16u);
    const uint16_t fd[8] = { 3u, 0u, 0u, 1u, 0u, 2u, 0u, 0u };
    for (uint16_t w : fd) AppendU16(b, w);
    // colorSource = 0, quality = 3
    AppendU8(b, 0u);
    AppendU8(b, 3u);
    // 3 UVs + 3 vertex colors
    AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    AppendF32(b, 0.5f); AppendF32(b, 1.0f);
    AppendF32(b, 1.0f); AppendF32(b, 0.0f);
    AppendU32(b, 0xFFFFFFFFu); AppendU32(b, 0xFFFFFFFFu); AppendU32(b, 0xFFFFFFFFu);
    // 1 material
    AppendU8(b, 1u);
    AppendU32(b, 0xFF33CC66u);
    AppendU8(b, 8u);
    AppendStr(b, "test.bmp");
    AppendU8(b, 1u);
    AppendF32(b, 0.1f);
    AppendF32(b, 16.0f);
    // FaceInfo (1 face: matIdx=0, props=0)
    AppendU8(b, 0u);
    AppendU8(b, 0u);

    // 1 light (28 bytes)
    AppendU16(b, 1u);
    AppendU16(b, 1u); // point/dir light
    AppendU16(b, 0u); // pad
    AppendU32(b, 0xFFFFFFFFu);
    AppendF32(b, 1.0f); AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    AppendF32(b, 0.5f); AppendF32(b, 0.5f);

    // 0 children
    AppendU16(b, 0u);
    return b;
}

// Minimal valid binary .x mesh (xof 0302bin 0032)
std::vector<uint8_t> BuildSmokeBinaryX() {
    std::vector<uint8_t> b;
    AppendStr(b, "xof 0302bin 0032");
    // NAME "Mesh" (token 0x0001)
    AppendU16(b, 0x0001u); AppendU32(b, 4u); AppendStr(b, "Mesh");
    // OBRACE (token 0x000A)
    AppendU16(b, 0x000Au);
    // INTEGER_LIST: 1 int = 3 vertices (token 0x0006)
    AppendU16(b, 0x0006u); AppendU32(b, 1u); AppendU32(b, 3u);
    // FLOAT_LIST: 9 floats (token 0x0007)
    AppendU16(b, 0x0007u); AppendU32(b, 9u);
    AppendF32(b, 0.0f); AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    AppendF32(b, 1.0f); AppendF32(b, 0.0f); AppendF32(b, 0.0f);
    AppendF32(b, 0.0f); AppendF32(b, 1.0f); AppendF32(b, 0.0f);
    // INTEGER_LIST: 1 face, 3 verts: 0, 1, 2
    AppendU16(b, 0x0006u); AppendU32(b, 5u);
    AppendU32(b, 1u); AppendU32(b, 3u); AppendU32(b, 0u); AppendU32(b, 1u); AppendU32(b, 2u);
    // CBRACE (token 0x000B)
    AppendU16(b, 0x000Bu);
    return b;
}

// ============================================================================
// Suite 1: MarshBuf + FastComm + VWComm + VWODB Adversarial Checks
// ============================================================================
void TestMarshBufAndNetworking() {
    std::printf("[Suite 1] MarshBuf / FastComm / VWComm / VWODB...\n");

    // 1.1 VarUInt32 exact roundtrip across boundaries
    const uint32_t varVals[] = {
        0u, 1u, 127u, 128u, 16383u, 16384u, 2097151u, 2097152u,
        268435455u, 268435456u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu
    };
    for (uint32_t v : varVals) {
        uint8_t enc[5];
        size_t n = vwguard::EncodeVarUInt32(v, enc, sizeof(enc));
        CHECK(n >= 1u && n <= 5u, "EncodeVarUInt32 valid length");
        vwguard::MarshBufCursor cur(enc, n);
        uint32_t out = 0u;
        CHECK(cur.ReadVarUInt32(&out) && out == v && cur.Remaining() == 0u,
              "ReadVarUInt32 roundtrip exact match");
        // Truncated prefix must fail cleanly
        for (size_t t = 0u; t < n; ++t) {
            vwguard::MarshBufCursor trunc(enc, t);
            uint32_t dummy = 0u;
            CHECK(!trunc.ReadVarUInt32(&dummy), "Truncated varint rejected");
        }
    }

    // 1.2 Malformed varints: >5 bytes without terminator & 5th-byte shift overflow
    {
        const uint8_t unterminated[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80 };
        vwguard::MarshBufCursor cur(unterminated, sizeof(unterminated));
        uint32_t out = 0u;
        CHECK(!cur.ReadVarUInt32(&out), "6+ byte varint rejected");

        // 5 bytes where first byte has top bits > 0x0F -> shift overflow on 5th byte
        const uint8_t overflowVar[5] = { 0x10u, 0x00u, 0x00u, 0x00u, 0x80u };
        vwguard::MarshBufCursor cur2(overflowVar, sizeof(overflowVar));
        CHECK(!cur2.ReadVarUInt32(&out), "5th-byte overflow varint rejected");
    }

    // 1.3 ZigZag roundtrip + INT32_MIN UB-free handling
    {
        const int32_t zvals[] = { 0, 1, -1, 63, -64, 127, -128, 32767, -32768, 2147483647, -2147483647 };
        for (int32_t v : zvals) {
            uint32_t enc = vwguard::EncodeZigZagInt32(v);
            CHECK(vwguard::DecodeZigZagInt32(enc) == v, "ZigZag roundtrip exact match");
        }
        // INT32_MIN must not trigger UBSan negation overflow
        uint32_t zzMin = vwguard::EncodeZigZagInt32(std::numeric_limits<int32_t>::min());
        CHECK(zzMin == 1u, "INT32_MIN ZigZag matches legacy wire encoding");
        CHECK(vwguard::DecodeZigZagInt32(1u) == 0x10000000, "Legacy ZigZag uival==1 sentinel preserved");
    }

    // 1.4 Hostile string & BLOB length prefixes (0xFFFFFFFF, negative ReadBytes, truncated)
    {
        std::vector<uint8_t> hugeBlob;
        AppendVarU32(hugeBlob, 0xFFFFFFFFu);
        vwguard::MarshBufCursor cur(hugeBlob.data(), hugeBlob.size());
        uint32_t blen = 0u;
        CHECK(!cur.ReadBlobLength(&blen), "0xFFFFFFFF BLOB length rejected");

        std::vector<uint8_t> hugeStr;
        AppendVarU32(hugeStr, vwguard::EncodeZigZagInt32(20000000));
        vwguard::MarshBufCursor curS(hugeStr.data(), hugeStr.size());
        int32_t atom = 0;
        uint32_t clen = 0u;
        CHECK(!curS.ReadStringHeader(&atom, &clen), "20M string char length rejected");

        // String length exceeding remaining bytes (even below cap)
        std::vector<uint8_t> truncStr;
        AppendVarU32(truncStr, vwguard::EncodeZigZagInt32(100));
        truncStr.push_back(0x80u);
        vwguard::MarshBufCursor curT(truncStr.data(), truncStr.size());
        CHECK(!curT.ReadStringHeader(&atom, &clen), "String exceeding remaining bytes rejected");

        // Negative ReadBytes rejected
        uint8_t dst[8] = {};
        vwguard::MarshBufCursor curB(dst, sizeof(dst));
        CHECK(!curB.ReadBytes(dst, -1), "ReadBytes(-1) rejected");
        CHECK(!curB.ReadBytes(dst, std::numeric_limits<int64_t>::min()), "ReadBytes(INT64_MIN) rejected");
        CHECK(!curB.ReadBytes(dst, 9), "ReadBytes(>remaining) rejected");
    }

    // 1.5 FindSubstrEnd (regression for fastcomm IsInStr 3-byte heap OOB read)
    {
        const char shortBuf[3] = { '\r', '\n', '\r' };
        CHECK(vwguard::FindSubstrEnd("\r\n\r\n", 4, shortBuf, 3) == -1, "FindSubstrEnd short buffer safe");
        const char exactBuf[4] = { '\r', '\n', '\r', '\n' };
        CHECK(vwguard::FindSubstrEnd("\r\n\r\n", 4, exactBuf, 4) == 4, "FindSubstrEnd exact match");
        const char tailBuf[5] = { 'A', '\r', '\n', '\r', 'X' };
        CHECK(vwguard::FindSubstrEnd("\r\n\r\n", 4, tailBuf, 5) == -1, "FindSubstrEnd tail partial no OOB");
    }

    // 1.6 FastComm CMyMessageFramer: split "\r\n\r\n" across 1-byte chunks + keepalive + invalid type + oversized ASCII
    {
        std::vector<uint8_t> stream;
        AppendStr(stream, "GET /NATIVE HTTP/1.0\r\n\r\n");
        // 0-byte keepAlive (type 3)
        AppendU16(stream, 0u); AppendU8(stream, 1u); AppendU8(stream, 3u);
        // 3-byte async payload (type 0)
        AppendU16(stream, 3u); AppendU8(stream, 2u); AppendU8(stream, 0u);
        AppendU8(stream, 0x80u); AppendU8(stream, 0x81u); AppendU8(stream, 0x82u);

        vwfuzz::PortableMyMessageFramer framer;
        for (uint8_t byte : stream) framer.Feed(&byte, 1u);
        auto r = framer.Result();
        CHECK(!r.framingError && r.enteredBinaryMode && r.keepAlivesSwallowed == 1u && r.messagesDelivered == 1u,
              "CMyMessageFramer 1-byte split stream valid");

        // Invalid COMBLK type (type 4) latches framing error
        std::vector<uint8_t> badType;
        AppendStr(badType, "GET /NATIVE HTTP/1.0\r\n\r\n");
        AppendU16(badType, 4u); AppendU8(badType, 0u); AppendU8(badType, 4u);
        vwfuzz::PortableMyMessageFramer fBad;
        fBad.Feed(badType.data(), badType.size());
        CHECK(fBad.Result().framingError, "Invalid COMBLK type rejected");

        // Unterminated >8 KiB ASCII header rejected
        std::vector<uint8_t> flood(vwguard::kMaxAsciiHeaderBytes + 64u, 'A');
        vwfuzz::PortableMyMessageFramer fFlood;
        fFlood.Feed(flood.data(), flood.size());
        CHECK(fFlood.Result().framingError, "Unterminated >8KiB ASCII header rejected");

        // Embedded NUL in ASCII header rejected
        const uint8_t nulHdr[] = { 'G', 'E', 'T', 0, '\r', '\n', '\r', '\n' };
        vwfuzz::PortableMyMessageFramer fNul;
        fNul.Feed(nulHdr, sizeof(nulHdr));
        CHECK(fNul.Result().framingError, "Embedded NUL in ASCII header rejected");
    }

    // 1.7 FastComm CMessageFramer DWORD-prefixed framing (4 GB OOM DoS blocked)
    {
        std::vector<uint8_t> dos;
        AppendU32(dos, 0xFFFFFFFFu);
        vwfuzz::PortableDwordMessageFramer df;
        df.Feed(dos.data(), dos.size());
        CHECK(df.Result().framingError, "CMessageFramer 0xFFFFFFFF 4GB OOM DoS rejected");

        std::vector<uint8_t> overCap;
        AppendU32(overCap, vwguard::kFastCommMaxFramedBytes + 1u);
        vwfuzz::PortableDwordMessageFramer df2;
        df2.Feed(overCap.data(), overCap.size());
        CHECK(df2.Result().framingError, "CMessageFramer >1MiB frame rejected");

        std::vector<uint8_t> validFrames;
        AppendU32(validFrames, 0u); // zero-length swallowed
        AppendU32(validFrames, 4u);
        AppendU32(validFrames, 0x12345678u);
        vwfuzz::PortableDwordMessageFramer df3;
        for (uint8_t byte : validFrames) df3.Feed(&byte, 1u);
        auto r3 = df3.Result();
        CHECK(!r3.framingError && r3.zeroFramesSwallowed == 1u && r3.messagesDelivered == 1u,
              "CMessageFramer zero-length + valid frame handled cleanly");
    }

    // 1.8 VWComm HTTP status line & server/client framing (short reply OOB read + exact 8 KiB boundary)
    {
        CHECK(!vwguard::ValidateHttp200StatusLine(""), "Empty status line rejected");
        CHECK(!vwguard::ValidateHttp200StatusLine("HTTP/1."), "Short 'HTTP/1.' rejected without OOB read");
        CHECK(!vwguard::ValidateHttp200StatusLine("HTTP/1.0 "), "Short 'HTTP/1.0 ' rejected");
        CHECK(!vwguard::ValidateHttp200StatusLine("HTTP/1.0 404"), "HTTP 404 rejected");
        CHECK(vwguard::ValidateHttp200StatusLine("HTTP/1.0 200 OK"), "HTTP/1.0 200 OK accepted");
        CHECK(vwguard::ValidateHttp200StatusLine("HTTP/1.1 200"), "HTTP/1.1 200 accepted");

        // Exact 8192-byte header without \r\n\r\n (previously off-by-one heap write!)
        std::vector<uint8_t> exact8k(vwguard::kMaxAsciiHeaderBytes, 'X');
        auto rSrv = vwfuzz::FuzzVWCommStream(exact8k.data(), exact8k.size(), false);
        CHECK(!rSrv.ok, "VWComm server rejects exact 8192-byte unterminated header without overflow");
        auto rCli = vwfuzz::FuzzVWCommStream(exact8k.data(), exact8k.size(), true);
        CHECK(!rCli.ok, "VWComm client rejects exact 8192-byte unterminated reply without overflow");

        // Valid server handshake + COMBLK packet + valid client reply + COMBLK packet
        std::vector<uint8_t> srvGood;
        AppendStr(srvGood, "GET /PRIMARY HTTP/1.0\r\n\r\n");
        AppendU16(srvGood, 2u); AppendU8(srvGood, 1u); AppendU8(srvGood, 0u);
        AppendU8(srvGood, 0x80u); AppendU8(srvGood, 0x81u);
        auto rSrvOk = vwfuzz::FuzzVWCommStream(srvGood.data(), srvGood.size(), false);
        CHECK(rSrvOk.ok && rSrvOk.headerParsed && rSrvOk.packetsDelivered == 1u,
              "VWComm server valid handshake + COMBLK");

        std::vector<uint8_t> cliGood;
        AppendStr(cliGood, "HTTP/1.0 200 OK\r\nETag: \"42\"\r\n\r\n");
        AppendU16(cliGood, 2u); AppendU8(cliGood, 1u); AppendU8(cliGood, 0u);
        AppendU8(cliGood, 0x80u); AppendU8(cliGood, 0x81u);
        auto rCliOk = vwfuzz::FuzzVWCommStream(cliGood.data(), cliGood.size(), true);
        CHECK(rCliOk.ok && rCliOk.headerParsed && rCliOk.packetsDelivered == 1u,
              "VWComm client valid reply + COMBLK");

        // Truncate valid server & client streams at every byte offset
        for (size_t t = 0u; t < srvGood.size(); ++t) {
            (void)vwfuzz::FuzzVWCommStream(srvGood.data(), t, false);
        }
        for (size_t t = 0u; t < cliGood.size(); ++t) {
            (void)vwfuzz::FuzzVWCommStream(cliGood.data(), t, true);
        }
    }

    // 1.9 VWODB .vwc checkpoint/log validation
    {
        // Valid .vwc with W + O + L records
        std::vector<uint8_t> odb;
        AppendU32(odb, 0x24680101u); // DATABASE_VERSION
        AppendU8(odb, 'W'); AppendI32(odb, 2); AppendU8(odb, 0x80u); AppendU8(odb, 0x81u);
        AppendU8(odb, 'O'); AppendI32(odb, 2); AppendU8(odb, 0x80u); AppendU8(odb, 0x82u);
        AppendU8(odb, 'L'); AppendI32(odb, 1); AppendI32(odb, 2); AppendU8(odb, 0x80u); AppendU8(odb, 0x83u);
        auto ro = vwfuzz::FuzzOdbStream(odb.data(), odb.size());
        CHECK(ro.ok && ro.worldRecords == 1u && ro.objectRecords == 1u && ro.logRecords == 1u,
              "VWODB valid stream parsed");

        // Truncate at every byte offset
        for (size_t t = 0u; t < odb.size(); ++t) {
            (void)vwfuzz::FuzzOdbStream(odb.data(), t);
        }

        // Negative & 2 GB record sizes rejected
        const int32_t badLens[] = { -1, std::numeric_limits<int32_t>::min(), 0, 0x7FFFFFFF };
        for (int32_t badLen : badLens) {
            std::vector<uint8_t> badObj;
            AppendU32(badObj, 0x24680101u);
            AppendU8(badObj, 'O');
            AppendI32(badObj, badLen);
            CHECK(!vwfuzz::FuzzOdbStream(badObj.data(), badObj.size()).ok, "VWODB hostile object size rejected");

            std::vector<uint8_t> badLog;
            AppendU32(badLog, 0x24680101u);
            AppendU8(badLog, 'L');
            AppendI32(badLog, 1);
            AppendI32(badLog, badLen);
            CHECK(!vwfuzz::FuzzOdbStream(badLog.data(), badLog.size()).ok, "VWODB hostile log size rejected");
        }
    }

    // 1.10 Deterministic mutation sweep across FuzzAllWireSurfaces (2,000 mutations)
    {
        Rng rng;
        std::vector<uint8_t> buf;
        for (int iter = 0; iter < 2000; ++iter) {
            size_t len = rng.Range(256u);
            buf.resize(len);
            for (size_t i = 0u; i < len; ++i) buf[i] = static_cast<uint8_t>(rng.Next());
            vwfuzz::FuzzAllWireSurfaces(buf.data(), buf.size());
        }
        CHECK(true, "2000 deterministic wire mutations survived cleanly");
    }
}

// ============================================================================
// Suite 2: WDB (.wdb) Binary Loader Adversarial Checks
// ============================================================================
void TestWdbAdversarial() {
    std::printf("[Suite 2] WDB V4 Binary Loader...\n");

    const std::vector<uint8_t> smoke = BuildSmokeWdb();
    vwfuzz::WdbParseStats stats{};
    CHECK(vwfuzz::FuzzWdbInput(smoke.data(), smoke.size(), &stats) &&
          stats.frames == 1u && stats.meshes == 1u && stats.vertices == 3u &&
          stats.faces == 1u && stats.lights == 1u,
          "Valid smoke .wdb parses with exact counts");

    // Empty input
    CHECK(!vwfuzz::FuzzWdbInput(nullptr, 0u), "Empty .wdb rejected");

    // Truncate valid smoke .wdb at EVERY single byte offset
    bool allTruncRejected = true;
    for (size_t t = 0u; t < smoke.size(); ++t) {
        if (vwfuzz::FuzzWdbInput(smoke.data(), t)) {
            allTruncRejected = false;
            break;
        }
    }
    CHECK(allTruncRejected, "Every byte-prefix truncation of smoke .wdb rejected cleanly");

    // Bad stamp & bad version
    {
        auto bad = smoke;
        bad[0] ^= 0xFFu;
        CHECK(!vwfuzz::FuzzWdbInput(bad.data(), bad.size()), "Bad WDB stamp rejected");

        auto badVer = smoke;
        badVer[4] = 99u;
        CHECK(!vwfuzz::FuzzWdbInput(badVer.data(), badVer.size()), "Bad WDB version rejected");
    }

    // Direct ExpandAndValidateWdbFaceData edge cases
    {
        uint32_t out[32] = {};
        // Zero-length face data with cFace > 0
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(nullptr, 0u, 3u, 1u, 1u, out, 32u),
              "WDB cFace=1 with cFaceDataBytes=0 rejected");
        // Odd byte length
        const uint16_t dummy[4] = { 3u, 0u, 1u, 2u };
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(dummy, 7u, 3u, 0u, 1u, out, 32u),
              "WDB odd cFaceDataBytes rejected");
        // Unterminated face stream (no 0 WORD)
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(dummy, 8u, 3u, 0u, 1u, out, 32u),
              "WDB unterminated face stream rejected");
        // Oversized cFaceVertex exceeding remaining WORDs
        const uint16_t hugeVerts[4] = { 65535u, 0u, 1u, 0u };
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(hugeVerts, 8u, 3u, 0u, 1u, out, 32u),
              "WDB cFaceVertex=65535 overflow rejected");
        // OOB vertex index
        const uint16_t oobVert[5] = { 3u, 0u, 1u, 3u, 0u };
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(oobVert, 10u, 3u, 0u, 1u, out, 32u),
              "WDB OOB vertex index rejected");
        // OOB normal index
        const uint16_t oobNorm[8] = { 3u, 0u, 0u, 1u, 0u, 2u, 1u, 0u };
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(oobNorm, 16u, 3u, 1u, 1u, out, 32u),
              "WDB OOB normal index rejected");
        // Face count mismatch
        const uint16_t good1Face[5] = { 3u, 0u, 1u, 2u, 0u };
        CHECK(!vwguard::ExpandAndValidateWdbFaceData(good1Face, 10u, 3u, 0u, 2u, out, 32u),
              "WDB face count mismatch rejected");
        CHECK(vwguard::ExpandAndValidateWdbFaceData(good1Face, 10u, 3u, 0u, 1u, out, 32u),
              "WDB valid non-normal face data accepted");
    }

    // Deep child frame recursion (> kWdbMaxFrameDepth = 64) rejected cleanly
    {
        std::vector<uint8_t> deep;
        AppendU32(deep, vwguard::kWdbStamp);
        AppendU32(deep, vwguard::kWdbVersion);
        AppendU32(deep, 0xFF000000u);
        AppendU16(deep, 0u);
        AppendF64(deep, 1.0); AppendF64(deep, 0.0);
        for (int d = 0; d < 80; ++d) {
            AppendU8(deep, 0u); // empty name
            for (int m = 0; m < 16; ++m) AppendF32(deep, (m % 5 == 0) ? 1.0f : 0.0f);
            for (int v = 0; v < 7; ++v) AppendF32(deep, 0.0f);
            AppendU16(deep, 0u); // 0 visuals
            AppendU16(deep, 0u); // 0 lights
            AppendU16(deep, (d == 79) ? 0u : 1u); // 1 child
        }
        CHECK(!vwfuzz::FuzzWdbInput(deep.data(), deep.size()), "WDB recursion depth 80 rejected cleanly");
    }

    // Invalid light type rejected
    {
        auto badLight = smoke;
        // Light type is at smoke.size() - 2 - 28 = smoke.size() - 30
        size_t lightTypeOff = smoke.size() - 30u;
        badLight[lightTypeOff] = 99u;
        badLight[lightTypeOff + 1u] = 0u;
        CHECK(!vwfuzz::FuzzWdbInput(badLight.data(), badLight.size()), "WDB invalid light type rejected");
    }

    // NaN/Inf floats in smoke .wdb sanitized cleanly without UBSan or crash
    {
        auto nanWdb = smoke;
        float nanVal = std::numeric_limits<float>::quiet_NaN();
        // Overwrite first transform matrix float (offset: header 30 + name 5 = 35)
        std::memcpy(nanWdb.data() + 35u, &nanVal, 4u);
        CHECK(vwfuzz::FuzzWdbInput(nanWdb.data(), nanWdb.size()), "WDB NaN transform sanitized cleanly");
    }

    // 2,000 deterministic mutations of smoke .wdb
    {
        Rng rng;
        for (int iter = 0; iter < 2000; ++iter) {
            auto mut = smoke;
            uint32_t flips = 1u + rng.Range(8u);
            for (uint32_t f = 0u; f < flips; ++f) {
                size_t idx = rng.Range(static_cast<uint32_t>(mut.size()));
                mut[idx] ^= static_cast<uint8_t>(1u << rng.Range(8u));
            }
            if (rng.Range(4u) == 0u) {
                mut.resize(rng.Range(static_cast<uint32_t>(mut.size())));
            }
            (void)vwfuzz::FuzzWdbInput(mut.data(), mut.size());
        }
        CHECK(true, "2000 deterministic .wdb mutations survived cleanly");
    }
}

// ============================================================================
// Suite 3: d3drm_sdl3 .x Text + Binary Loader Adversarial Checks
// ============================================================================
void TestXLoaderAdversarial(const char* contentDir) {
    std::printf("[Suite 3] d3drm_sdl3 .x Text + Binary Parser...\n");

    // 3.1 Empty & short inputs
    {
        (void)vwfuzz::FuzzXLoaderInput(nullptr, 0u);
        const char* hdr = "xof 0302txt 0032";
        for (size_t t = 0u; t <= 16u; ++t) {
            (void)vwfuzz::FuzzXLoaderInput(reinterpret_cast<const uint8_t*>(hdr), t);
        }
        CHECK(true, "Empty and short .x headers handled safely");
    }

    // 3.2 Deep nesting (200 nested Frame blocks -> capped at 64)
    {
        std::string deep = "xof 0302txt 0032\n";
        for (int i = 0; i < 200; ++i) deep += "Frame f" + std::to_string(i) + " {\n";
        deep += "Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,2;; }\n";
        for (int i = 0; i < 200; ++i) deep += "}\n";
        (void)vwfuzz::FuzzXLoaderInput(reinterpret_cast<const uint8_t*>(deep.data()), deep.size());
        CHECK(true, "200-level nested Frame .x handled without stack overflow");
    }

    // 3.3 Hostile text .x payloads (huge counts, negative counts, OOB indices, NaN/Inf/1e308, huge strings)
    const char* hostileTexts[] = {
        "xof 0302txt 0032 Mesh { 2147483647; 0;0;0;; 1; 3;0,1,2;; }",
        "xof 0302txt 0032 Mesh { -1; 0;0;0;; 1; 3;0,1,2;; }",
        "xof 0302txt 0032 Mesh { 4294967295; 0;0;0;; }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 2147483647; 3;0,1,2;; }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,999;; }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,-5;; }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,2;; MeshNormals { 2147483647; 0;0;1;; 1; 3;0,0,99;; } }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,2;; MeshTextureCoords { 2147483647; 0;0;; } }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,2;; MeshVertexColors { 2147483647; 0;1;1;1;1;; } }",
        "xof 0302txt 0032 Mesh { 3; 0;0;0;, 1;0;0;, 0;1;0;; 1; 3;0,1,2;; MeshMaterialList { 999999; 999999; 999999;; } }",
        "xof 0302txt 0032 Mesh { 3; 1e308;-1e308;1e50;, -1e50;0;0;, 0;1;0;; 1; 3;0,1,2;; }",
        "xof 0302txt 0032 AnimationSet { Animation { { missing } AnimationKey { 0; 2147483647; 0; 4; 1e308,0,0,0;; } } }",
        "xof 0302txt 0032 AnimationSet { Animation { AnimationKey { 4; 2; 1e308; 16; 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1;; -1e308; 16; 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1;; } } }",
        "xof 0302txt 0032 Frame a { FrameTransformMatrix { 1e308,0,0,0, 0,1e308,0,0, 0,0,1e308,0, 0,0,0,1;; } }",
        "xof 0302txt 0032 Material { 1e308;1e308;1e308;1e308;; 1e308; 1e308;1e308;1e308;; 1e308;1e308;1e308;; TextureFilename { \"unterminated",
        "xof 0302bzip0032 corruptedcompresseddata"
    };
    for (const char* txt : hostileTexts) {
        (void)vwfuzz::FuzzXLoaderInput(reinterpret_cast<const uint8_t*>(txt), std::strlen(txt));
    }
    CHECK(true, "All crafted hostile text .x payloads survived cleanly");

    // 3.4 Binary .x valid smoke + every-byte truncation + integer overflow tokens
    {
        auto binX = BuildSmokeBinaryX();
        vwfuzz::XLoaderFuzzStats st{};
        HRESULT hr = vwfuzz::FuzzXLoaderInput(binX.data(), binX.size(), &st);
        CHECK(SUCCEEDED(hr) && st.totalVertices == 3u && st.totalFaces == 1u,
              "Valid binary .x smoke mesh loads cleanly");

        for (size_t t = 0u; t < binX.size(); ++t) {
            (void)vwfuzz::FuzzXLoaderInput(binX.data(), t);
        }

        // Binary token integer-overflow tests: NAME len=0xFFFFFFFF, INT_LIST count=0xFFFFFFFF, FLOAT_LIST count=0xFFFFFFFF (32 & 64-bit)
        const uint16_t overflowTokens[] = { 0x0001u, 0x0002u, 0x0006u, 0x0007u };
        const char* binHdrs[] = { "xof 0302bin 0032", "xof 0302bin 0064" };
        for (const char* hdr : binHdrs) {
            for (uint16_t tok : overflowTokens) {
                std::vector<uint8_t> evil;
                AppendStr(evil, hdr);
                AppendU16(evil, tok);
                AppendU32(evil, 0xFFFFFFFFu);
                AppendU32(evil, 0xDEADBEEFu);
                (void)vwfuzz::FuzzXLoaderInput(evil.data(), evil.size());

                // Also test 0x40000001 (wraps *4 to 4 in 32-bit math!)
                std::vector<uint8_t> wrap32;
                AppendStr(wrap32, hdr);
                AppendU16(wrap32, tok);
                AppendU32(wrap32, 0x40000001u);
                AppendU32(wrap32, 0x12345678u);
                (void)vwfuzz::FuzzXLoaderInput(wrap32.data(), wrap32.size());
            }
        }
        CHECK(true, "Binary .x token overflow & truncation attacks survived cleanly");

        // 1,000 deterministic mutations of binary .x
        Rng rng;
        for (int iter = 0; iter < 1000; ++iter) {
            auto mut = binX;
            uint32_t flips = 1u + rng.Range(6u);
            for (uint32_t f = 0u; f < flips; ++f) {
                size_t idx = rng.Range(static_cast<uint32_t>(mut.size()));
                mut[idx] ^= static_cast<uint8_t>(1u << rng.Range(8u));
            }
            if (rng.Range(3u) == 0u) mut.resize(rng.Range(static_cast<uint32_t>(mut.size())));
            (void)vwfuzz::FuzzXLoaderInput(mut.data(), mut.size(), nullptr, false);
        }
        CHECK(true, "1000 deterministic binary .x mutations survived cleanly");
    }

    // 3.5 Optional real content/ corpus check + truncation/mutation pass
    if (contentDir && contentDir[0] != '\0' && std::filesystem::exists(contentDir)) {
        std::vector<std::filesystem::path> xFiles;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(contentDir)) {
            if (!entry.is_regular_file()) continue;
            auto ext = entry.path().extension().string();
            if (ext == ".x" || ext == ".X") {
                xFiles.push_back(entry.path());
            }
        }
        std::sort(xFiles.begin(), xFiles.end());

        // Select up to 24 small/medium real .x files (<= 32 KiB) spanning both text and binary
        std::vector<std::vector<uint8_t>> samples;
        for (const auto& p : xFiles) {
            if (samples.size() >= 24u) break;
            std::error_code ec;
            auto fsz = std::filesystem::file_size(p, ec);
            if (ec || fsz < 16u || fsz > 32768u) continue;
            std::ifstream ifs(p, std::ios::binary);
            if (!ifs) continue;
            std::vector<uint8_t> bytes(static_cast<size_t>(fsz));
            if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fsz))) continue;
            samples.push_back(std::move(bytes));
        }

        uint32_t loadedOk = 0u;
        Rng rng;
        for (const auto& sample : samples) {
            HRESULT hr = vwfuzz::FuzzXLoaderInput(sample.data(), sample.size(), nullptr, false);
            if (SUCCEEDED(hr)) loadedOk++;

            // 8 truncation offsets + 12 mutated variants per real asset
            for (int k = 1; k <= 8; ++k) {
                size_t cut = (sample.size() * static_cast<size_t>(k)) / 9u;
                (void)vwfuzz::FuzzXLoaderInput(sample.data(), cut, nullptr, false);
            }
            for (int k = 0; k < 12; ++k) {
                auto mut = sample;
                for (int f = 0; f < 4; ++f) {
                    size_t idx = rng.Range(static_cast<uint32_t>(mut.size()));
                    mut[idx] ^= static_cast<uint8_t>(1u << rng.Range(8u));
                }
                (void)vwfuzz::FuzzXLoaderInput(mut.data(), mut.size(), nullptr, false);
            }
        }
        std::printf("  Real content/ .x corpus: %zu files found, %zu sampled (%u loaded cleanly + %zu mutated/truncated)\n",
                    xFiles.size(), samples.size(), loadedOk, samples.size() * 20u);
        CHECK(samples.empty() || loadedOk == samples.size(), "All sampled real content/ .x files load cleanly");
    }
}

} // namespace

int main(int argc, char** argv) {
    auto t0 = std::chrono::steady_clock::now();
    const char* contentDir = (argc >= 2) ? argv[1] : nullptr;

    TestMarshBufAndNetworking();
    TestWdbAdversarial();
    TestXLoaderAdversarial(contentDir);

    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("\nvworlds_fuzz_regression: %d passed, %d failed (%.1f ms)\n", g_passed, g_failed, ms);
    return (g_failed == 0) ? 0 : 1;
}
