// vw_wire_guard.h : Portable bounds-checking, framing, and wire-validation
// primitives shared by V-Worlds networking/marshalling/persistence/asset
// loaders and the tools/fuzz/ libFuzzer + regression harnesses.
//
// Zero wire-protocol changes for valid traffic: every check strictly enforces
// protocol-inherent limits, remaining-byte bounds, integer-overflow guards,
// and sane DoS allocation caps.
//
// Deliberately avoids Windows/MFC headers and min/max identifier names so it
// compiles cleanly under MSVC Win32/x64 (/W3, with or without NOMINMAX) and
// Clang/GCC on Linux with ASan + UBSan.

#ifndef VW_WIRE_GUARD_H_
#define VW_WIRE_GUARD_H_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vwguard {

// ============================================================================
// Allocation & framing caps (zero impact on legitimate V-Worlds traffic)
// ============================================================================

// MarshallBuffer / UnMarshallBuffer limits
static constexpr uint32_t kMarshBufMaxBytes       = 16u * 1024u * 1024u; // 16 MiB
static constexpr uint32_t kMarshBufMaxStringChars = 1u * 1024u * 1024u;  // 1M UTF-16 chars (2 MiB)
static constexpr uint32_t kMarshBufMaxBlobBytes   = 16u * 1024u * 1024u; // 16 MiB
static constexpr uint32_t kMarshBufMaxVarUIntBytes = 5u;                 // Max bytes for 32-bit varint
static constexpr uint32_t kMaxDispParamsArgs      = 1024u;
static constexpr int32_t  kMaxCollectionItems     = 65536;

// COMBLK / FastComm / VWComm limits
static constexpr uint32_t kComBlkHeaderSize       = 4u;                  // WORD + BYTE + BYTE
static constexpr uint32_t kComBlkMaxPayload       = 65535u;              // WORD cchMessage ceiling
static constexpr uint32_t kComBlkMaxPacket        = kComBlkHeaderSize + kComBlkMaxPayload;
static constexpr uint32_t kComBlkMaxMsgType       = 3u;                  // typeAsync(0)..typeKeepAlive(3)
static constexpr uint32_t kMaxAsciiHeaderBytes    = 8192u;               // Matches MAXBUFFERASCII / cbReadMaxDefault
static constexpr uint32_t kFastCommMaxFramedBytes = 1024u * 1024u;       // 1 MiB for DWORD-framed CMessageFramer
static constexpr int32_t  kMaxBroadcastConns      = 65536;

// VWODB checkpoint/log file limits
static constexpr uint32_t kOdbMaxObjectRecordBytes = 16u * 1024u * 1024u; // 16 MiB
static constexpr uint32_t kOdbMaxLogRecordBytes    = 1u * 1024u * 1024u;  // 1 MiB (writer caps at 32 KiB)
static constexpr uint32_t kOdbMaxRecords           = 1000000u;

// WDB (.wdb) world binary format limits
static constexpr uint32_t kWdbStamp                = 0x56424457u;         // 'WDBV' little-endian
static constexpr uint32_t kWdbVersion              = 0x00000004u;
static constexpr int      kWdbMaxFrameDepth        = 64;
static constexpr int      kWdbMaxTotalFrames       = 16384;
static constexpr int      kWdbMaxVisualsPerFrame   = 4096;
static constexpr int      kWdbMaxTotalVisuals      = 32768;
static constexpr int      kWdbMaxLightsPerFrame    = 1024;
static constexpr int      kWdbMaxTotalLights       = 8192;
static constexpr uint16_t kWdbMaxLightType         = 4u;                  // D3DRMLIGHT_AMBIENT(0)..PARALLELPOINT(4)

// ============================================================================
// Overflow-safe arithmetic & float sanitization helpers
// ============================================================================

inline bool CheckedAddU32(uint32_t a, uint32_t b, uint32_t* out) {
    if (!out) return false;
    if (a > 0xFFFFFFFFu - b) return false;
    *out = a + b;
    return true;
}

inline bool CheckedAddSize(size_t a, size_t b, size_t* out) {
    if (!out) return false;
    const size_t limit = static_cast<size_t>(-1);
    if (a > limit - b) return false;
    *out = a + b;
    return true;
}

inline bool CheckedMulSize(size_t a, size_t b, size_t* out) {
    if (!out) return false;
    if (a == 0 || b == 0) {
        *out = 0;
        return true;
    }
    const size_t limit = static_cast<size_t>(-1);
    if (a > limit / b) return false;
    *out = a * b;
    return true;
}

inline float SanitizeFloat(float v, float fallback = 0.0f) {
    return std::isfinite(v) ? v : fallback;
}

inline double SanitizeDouble(double v, double fallback = 0.0) {
    return std::isfinite(v) ? v : fallback;
}

// ============================================================================
// Varint & ZigZag codec matching vwobject/marshbuf.cpp wire encoding exactly
// ============================================================================

// Encodes uint32_t into 1..5 bytes matching CMarshallBufferObject::put_UInt.
// Returns byte count written (1..5), or 0 if dst is null or dstCap < 5.
inline size_t EncodeVarUInt32(uint32_t uival, uint8_t* dst, size_t dstCap) {
    if (!dst || dstCap < kMarshBufMaxVarUIntBytes) return 0;
    size_t n = 0;
    if (uival >= 128u * 128u * 128u * 128u) {
        dst[n++] = static_cast<uint8_t>((uival >> 28) & 0x0Fu);
    }
    if (uival >= 128u * 128u * 128u) {
        dst[n++] = static_cast<uint8_t>((uival >> 21) & 0x7Fu);
    }
    if (uival >= 128u * 128u) {
        dst[n++] = static_cast<uint8_t>((uival >> 14) & 0x7Fu);
    }
    if (uival >= 128u) {
        dst[n++] = static_cast<uint8_t>((uival >> 7) & 0x7Fu);
    }
    dst[n++] = static_cast<uint8_t>((uival & 0x7Fu) | 0x80u);
    return n;
}

// Encodes int32_t into ZigZag uint32_t without signed negation UB on INT_MIN.
inline uint32_t EncodeZigZagInt32(int32_t ival) {
    if (ival < 0) {
        const uint32_t mag = static_cast<uint32_t>(0u - static_cast<uint32_t>(ival));
        return (mag << 1) | 1u;
    }
    return static_cast<uint32_t>(ival) << 1;
}

// Decodes ZigZag uint32_t matching CUnMarshallBufferObject::get_Int exactly
// (including the legacy uival == 1 -> 0x10000000 sentinel).
inline int32_t DecodeZigZagInt32(uint32_t uival) {
    if (uival & 1u) {
        int32_t v = -static_cast<int32_t>(uival >> 1);
        if (v == 0) {
            v = 0x10000000;
        }
        return v;
    }
    return static_cast<int32_t>(uival >> 1);
}

// Safe bounds-checked reader for marshbuf wire streams.
class MarshBufCursor {
public:
    MarshBufCursor(const uint8_t* data, size_t size)
        : data_(data), size_(data ? size : 0u), pos_(0u) {}

    size_t Size() const { return size_; }
    size_t Pos() const { return pos_; }
    size_t Remaining() const { return (pos_ <= size_) ? (size_ - pos_) : 0u; }

    void SeekToBegin() { pos_ = 0u; }

    bool ReadByte(uint8_t* out) {
        if (!out || Remaining() < 1u) return false;
        *out = data_[pos_++];
        return true;
    }

    bool ReadBytes(uint8_t* dst, int64_t len) {
        if (len < 0) return false;
        if (len == 0) return true;
        if (!dst) return false;
        const uint64_t ulen = static_cast<uint64_t>(len);
        if (ulen > kMarshBufMaxBytes || ulen > Remaining()) return false;
        std::memcpy(dst, data_ + pos_, static_cast<size_t>(ulen));
        pos_ += static_cast<size_t>(ulen);
        return true;
    }

    bool ReadVarUInt32(uint32_t* out) {
        if (!out) return false;
        uint32_t acc = 0u;
        for (uint32_t i = 0u; i < kMarshBufMaxVarUIntBytes; ++i) {
            uint8_t c = 0u;
            if (!ReadByte(&c)) return false;
            // Before shifting left by 7, verify no high bits will be lost.
            if (acc > (0xFFFFFFFFu >> 7)) return false;
            acc = (acc << 7) | static_cast<uint32_t>(c & 0x7Fu);
            if (c >= 128u) {
                *out = acc;
                return true;
            }
        }
        // More than 5 continuation bytes without terminator: malformed varint.
        return false;
    }

    bool ReadVarInt32(int32_t* out) {
        if (!out) return false;
        uint32_t u = 0u;
        if (!ReadVarUInt32(&u)) return false;
        *out = DecodeZigZagInt32(u);
        return true;
    }

    bool ReadUChar(uint8_t* out) {
        if (!out) return false;
        uint32_t u = 0u;
        if (!ReadVarUInt32(&u)) return false;
        *out = static_cast<uint8_t>(u);
        return true;
    }

    bool ReadUShort(uint16_t* out) {
        if (!out) return false;
        uint32_t u = 0u;
        if (!ReadVarUInt32(&u)) return false;
        *out = static_cast<uint16_t>(u);
        return true;
    }

    bool ReadShort(int16_t* out) {
        if (!out) return false;
        int32_t v = 0;
        if (!ReadVarInt32(&v)) return false;
        *out = static_cast<int16_t>(v);
        return true;
    }

    bool ReadFloat(float* out) {
        if (!out) return false;
        uint8_t raw[4];
        if (!ReadBytes(raw, 4)) return false;
        std::memcpy(out, raw, 4);
        return true;
    }

    bool ReadDouble(double* out) {
        if (!out) return false;
        uint8_t raw[8];
        if (!ReadBytes(raw, 8)) return false;
        std::memcpy(out, raw, 8);
        return true;
    }

    // Validates a string header and either reports an atom index (outAtom > 0,
    // outCharLen = 0) or a literal char count (outAtom = 0, outCharLen >= 0)
    // guaranteed to fit within kMarshBufMaxStringChars and Remaining().
    bool ReadStringHeader(int32_t* outAtom, uint32_t* outCharLen) {
        if (!outAtom || !outCharLen) return false;
        *outAtom = 0;
        *outCharLen = 0u;
        int32_t len = 0;
        if (!ReadVarInt32(&len)) return false;
        if (len == 0) {
            return true;
        }
        if (len < 0) {
            // Avoid UB negating INT32_MIN.
            if (len == (-2147483647 - 1)) return false;
            *outAtom = -len;
            return true;
        }
        const uint32_t ulen = static_cast<uint32_t>(len);
        // Each encoded UTF-16 code unit consumes at least 1 byte on the wire.
        if (ulen > kMarshBufMaxStringChars || static_cast<size_t>(ulen) > Remaining()) {
            return false;
        }
        *outCharLen = ulen;
        return true;
    }

    // Validates a BLOB length prefix against cap and Remaining() before allocation.
    bool ReadBlobLength(uint32_t* outLen) {
        if (!outLen) return false;
        *outLen = 0u;
        uint32_t len = 0u;
        if (!ReadVarUInt32(&len)) return false;
        if (len > kMarshBufMaxBlobBytes || static_cast<size_t>(len) > Remaining()) {
            return false;
        }
        *outLen = len;
        return true;
    }

private:
    const uint8_t* data_;
    size_t         size_;
    size_t         pos_;
};

// ============================================================================
// Bounds-checked ASCII header delimiter search & COMBLK / HTTP validators
// ============================================================================

// Safe equivalent of fastcomm's IsInStr without past-the-end reads.
// Returns index immediately AFTER the first occurrence of sub[0..subLen),
// or -1 if not found.
inline int FindSubstrEnd(const char* sub, int subLen, const char* buf, int bufLen) {
    if (!sub || !buf || subLen <= 0 || bufLen < subLen) return -1;
    const int limit = bufLen - subLen;
    for (int i = 0; i <= limit; ++i) {
        if (std::memcmp(buf + i, sub, static_cast<size_t>(subLen)) == 0) {
            return i + subLen;
        }
    }
    return -1;
}

// Finds "\r\n\r\n" within buf[0..bufLen) without relying on NUL termination.
// Returns byte offset of the first '\r' in "\r\n\r\n", or -1 if not found.
// Also rejects embedded NUL bytes prior to "\r\n\r\n" by setting *hasEmbeddedNul.
inline int FindHeaderTerminator(const uint8_t* buf, size_t bufLen, bool* hasEmbeddedNul = nullptr) {
    if (hasEmbeddedNul) *hasEmbeddedNul = false;
    if (!buf || bufLen < 4u) return -1;
    for (size_t i = 0u; i + 4u <= bufLen; ++i) {
        if (buf[i] == 0u) {
            if (hasEmbeddedNul) *hasEmbeddedNul = true;
            return -1;
        }
        if (buf[i] == '\r' && buf[i + 1u] == '\n' &&
            buf[i + 2u] == '\r' && buf[i + 3u] == '\n') {
            return static_cast<int>(i);
        }
    }
    // Check tail bytes for embedded NUL too.
    for (size_t i = (bufLen >= 3u ? bufLen - 3u : 0u); i < bufLen; ++i) {
        if (buf[i] == 0u) {
            if (hasEmbeddedNul) *hasEmbeddedNul = true;
            break;
        }
    }
    return -1;
}

// Result of stepping the streaming "\r\n\r\n" ASCII header matcher.
enum class AsciiHeaderStatus : uint8_t {
    NeedMore = 0,
    Complete = 1,
    Error    = 2
};

// Streaming DFA matcher for "\r\n\r\n" across arbitrary TCP chunk boundaries.
// Rejects embedded NULs and headers exceeding kMaxAsciiHeaderBytes.
inline AsciiHeaderStatus StepAsciiHeaderByte(uint8_t byte, uint32_t* state, uint32_t* bytesSeen) {
    if (!state || !bytesSeen) return AsciiHeaderStatus::Error;
    if (byte == 0u) return AsciiHeaderStatus::Error;
    if (*bytesSeen >= kMaxAsciiHeaderBytes) return AsciiHeaderStatus::Error;
    ++(*bytesSeen);
    switch (*state) {
        case 0u: *state = (byte == '\r') ? 1u : 0u; break;
        case 1u: *state = (byte == '\n') ? 2u : ((byte == '\r') ? 1u : 0u); break;
        case 2u: *state = (byte == '\r') ? 3u : 0u; break;
        case 3u:
            if (byte == '\n') {
                *state = 4u;
                return AsciiHeaderStatus::Complete;
            }
            *state = (byte == '\r') ? 1u : 0u;
            break;
        default:
            return AsciiHeaderStatus::Complete;
    }
    return AsciiHeaderStatus::NeedMore;
}

// Decoded wire COMBLK header (4 bytes little-endian: uint16 cchMessage, uint8 chSerial, uint8 chType).
struct ComBlkHeader {
    uint16_t cchMessage;
    uint8_t  chSerial;
    uint8_t  chType;
};

inline bool ParseComBlkHeader(const uint8_t raw[4], ComBlkHeader* out) {
    if (!raw || !out) return false;
    out->cchMessage = static_cast<uint16_t>(
        static_cast<uint16_t>(raw[0]) | (static_cast<uint16_t>(raw[1]) << 8));
    out->chSerial = raw[2];
    out->chType   = raw[3];
    return out->chType <= kComBlkMaxMsgType;
}

// Validates a client-side HTTP status line ("HTTP/1.x 200...") safely without OOB pointer math.
inline bool ValidateHttp200StatusLine(const char* line) {
    if (!line) return false;
    const size_t len = std::strlen(line);
    // Minimum valid line: "HTTP/1.0 200" (12 chars)
    if (len < 12u) return false;
    if (std::memcmp(line, "HTTP/1.", 7u) != 0) return false;
    if (line[7] < '0' || line[7] > '9') return false;
    if (line[8] != ' ') return false;
    if (std::memcmp(line + 9, "200", 3u) != 0) return false;
    return true;
}

// Validates a DWORD-prefixed framed message size (fastcomm/commlayr.cpp CMessageFramer).
inline bool ValidateDwordFramedSize(uint32_t framedSize) {
    return framedSize <= kFastCommMaxFramedBytes;
}

// ============================================================================
// VWODB record length validation (vwodb/vwodbobj.cpp)
// ============================================================================

inline bool ValidateOdbRecordSize(int32_t cbRecord, uint32_t maxRecordBytes, uint64_t remainingFileBytes) {
    if (cbRecord < 0) return false;
    const uint32_t ucb = static_cast<uint32_t>(cbRecord);
    if (ucb > maxRecordBytes) return false;
    if (static_cast<uint64_t>(ucb) > remainingFileBytes) return false;
    return true;
}

// ============================================================================
// WDB face-data expansion & validation (vwgcache/readwdb.cpp)
// ============================================================================

// Validates and expands WDB packed WORD face data (cFaceDataBytes bytes) into
// D3DRM ULONG face data (outLongs must have capacity >= (cFaceDataBytes / 2) + 1
// ULONGs, or when cFaceDataBytes == 0 and cFace == 0, capacity >= 1).
//
// Enforces:
//   - cFaceDataBytes is even; if cFace > 0, cFaceDataBytes >= 2
//   - Every face vertex count fits within the remaining WORDs
//   - Stream is properly terminated by a 0 WORD within cFaceDataBytes / 2 WORDs
//   - Total expanded face count == cFace
//   - Every vertex index < cVertex
//   - Every normal index (when cNormal > 0) < cNormal
inline bool ExpandAndValidateWdbFaceData(
    const uint16_t* pwFaceData,
    uint32_t        cFaceDataBytes,
    uint32_t        cVertex,
    uint32_t        cNormal,
    uint32_t        cFace,
    uint32_t*       outLongs,
    size_t          outLongsCap,
    size_t*         outLongsWritten = nullptr)
{
    if (outLongsWritten) *outLongsWritten = 0u;

    if (cFaceDataBytes == 0u) {
        if (cFace != 0u) return false;
        if (outLongs && outLongsCap >= 1u) {
            outLongs[0] = 0u;
            if (outLongsWritten) *outLongsWritten = 1u;
        }
        return true;
    }

    // Must be an even number of bytes (array of WORDs).
    if ((cFaceDataBytes & 1u) != 0u) return false;
    if (!pwFaceData || !outLongs) return false;

    const size_t totalWords = static_cast<size_t>(cFaceDataBytes / 2u);
    if (outLongsCap < totalWords) return false;

    size_t inPos = 0u;
    size_t outPos = 0u;
    uint32_t parsedFaces = 0u;
    bool foundTerminator = false;

    while (inPos < totalWords) {
        const uint16_t cFaceVertex = pwFaceData[inPos++];
        outLongs[outPos++] = static_cast<uint32_t>(cFaceVertex);
        if (cFaceVertex == 0u) {
            foundTerminator = true;
            break;
        }
        // Each face vertex needs 1 WORD (vertex idx) or 2 WORDs (vertex + normal idx).
        const size_t wordsPerVert = (cNormal > 0u) ? 2u : 1u;
        const size_t needed = static_cast<size_t>(cFaceVertex) * wordsPerVert;
        if (needed > totalWords - inPos) {
            return false;
        }
        for (uint16_t iv = 0u; iv < cFaceVertex; ++iv) {
            const uint16_t vi = pwFaceData[inPos++];
            if (static_cast<uint32_t>(vi) >= cVertex) {
                return false;
            }
            outLongs[outPos++] = static_cast<uint32_t>(vi);
            if (cNormal > 0u) {
                const uint16_t ni = pwFaceData[inPos++];
                if (static_cast<uint32_t>(ni) >= cNormal) {
                    return false;
                }
                outLongs[outPos++] = static_cast<uint32_t>(ni);
            }
        }
        ++parsedFaces;
        if (parsedFaces > cFace) {
            return false;
        }
    }

    if (!foundTerminator) return false;
    if (parsedFaces != cFace) return false;

    if (outLongsWritten) *outLongsWritten = outPos;
    return true;
}

} // namespace vwguard

#endif // VW_WIRE_GUARD_H_
