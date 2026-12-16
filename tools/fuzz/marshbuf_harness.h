// marshbuf_harness.h : Shared hostile-input harness exercising V-Worlds'
// marshbuf wire codec, FastComm CMyMessageFramer / CMessageFramer, VWComm
// HTTP+COMBLK server/client framing, and VWODB .vwc checkpoint/log parsing.
//
// Uses vwcommon/vw_wire_guard.h primitives directly so the exact validation
// logic deployed in Windows DLLs is fuzzed under Clang libFuzzer + ASan + UBSan.

#pragma once

#include "vw_wire_guard.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace vwfuzz {

// ============================================================================
// 1. MarshBuf wire decoder + simulated VWMessage / DISPPARAMS / Collection
// ============================================================================
struct MarshBufFuzzResult {
    bool     ok = false;
    uint32_t fieldsDecoded = 0;
    uint32_t stringsDecoded = 0;
    uint32_t blobsDecoded = 0;
};

// Decodes a stream of typed marshbuf values using tag bytes from the input
// itself (so libFuzzer can explore arbitrary field sequences, string lengths,
// BLOB lengths, varints, ZigZag ints, floats, doubles, and collection counts).
inline MarshBufFuzzResult FuzzMarshBufStream(const uint8_t* data, size_t size) {
    MarshBufFuzzResult res{};
    vwguard::MarshBufCursor cur(data, size);

    constexpr uint32_t kMaxSteps = 4096u;
    for (uint32_t step = 0u; step < kMaxSteps && cur.Remaining() > 0u; ++step) {
        uint8_t op = 0u;
        if (!cur.ReadByte(&op)) break;

        switch (op % 12u) {
            case 0u: { // VarUInt32 + canonical roundtrip check
                uint32_t v = 0u;
                if (!cur.ReadVarUInt32(&v)) return res;
                uint8_t enc[vwguard::kMarshBufMaxVarUIntBytes];
                size_t encLen = vwguard::EncodeVarUInt32(v, enc, sizeof(enc));
                if (encLen == 0u || encLen > vwguard::kMarshBufMaxVarUIntBytes) std::abort();
                vwguard::MarshBufCursor rt(enc, encLen);
                uint32_t v2 = 0u;
                if (!rt.ReadVarUInt32(&v2) || v2 != v || rt.Remaining() != 0u) std::abort();
                res.fieldsDecoded++;
                break;
            }
            case 1u: { // VarInt32 (ZigZag)
                int32_t v = 0;
                if (!cur.ReadVarInt32(&v)) return res;
                // Roundtrip check for all values except INT32_MIN (legacy 0x10000000 sentinel)
                if (v != (-2147483647 - 1)) {
                    uint32_t zz = vwguard::EncodeZigZagInt32(v);
                    if (vwguard::DecodeZigZagInt32(zz) != v) std::abort();
                }
                res.fieldsDecoded++;
                break;
            }
            case 2u: { // String (atom or UTF-16 code units)
                int32_t atom = 0;
                uint32_t charLen = 0u;
                if (!cur.ReadStringHeader(&atom, &charLen)) return res;
                if (atom == 0 && charLen > 0u) {
                    // Cap per-fuzz-step allocation work at remaining bytes (already enforced by ReadStringHeader)
                    std::vector<uint16_t> utf16;
                    utf16.reserve(std::min<uint32_t>(charLen, 4096u));
                    for (uint32_t i = 0u; i < charLen; ++i) {
                        uint16_t ch = 0u;
                        if (!cur.ReadUShort(&ch)) return res;
                        if (utf16.size() < 4096u) utf16.push_back(ch);
                    }
                }
                res.stringsDecoded++;
                res.fieldsDecoded++;
                break;
            }
            case 3u: { // BLOB
                uint32_t blen = 0u;
                if (!cur.ReadBlobLength(&blen)) return res;
                if (blen > 0u) {
                    std::vector<uint8_t> tmp(blen);
                    if (!cur.ReadBytes(tmp.data(), static_cast<int64_t>(blen))) return res;
                }
                res.blobsDecoded++;
                res.fieldsDecoded++;
                break;
            }
            case 4u: { // Float
                float f = 0.0f;
                if (!cur.ReadFloat(&f)) return res;
                (void)vwguard::SanitizeFloat(f);
                res.fieldsDecoded++;
                break;
            }
            case 5u: { // Double
                double d = 0.0;
                if (!cur.ReadDouble(&d)) return res;
                (void)vwguard::SanitizeDouble(d);
                res.fieldsDecoded++;
                break;
            }
            case 6u: { // Short & UShort & UChar
                int16_t s = 0;
                uint16_t us = 0u;
                uint8_t uc = 0u;
                if (!cur.ReadShort(&s) || !cur.ReadUShort(&us) || !cur.ReadUChar(&uc)) return res;
                res.fieldsDecoded += 3u;
                break;
            }
            case 7u: { // Simulated UnMarshallThing type dispatch (0..3 valid)
                uint8_t ucType = 0u;
                if (!cur.ReadByte(&ucType)) return res;
                if (ucType > 3u) return res; // VWOBJECT_E_INVALIDOBJECT
                res.fieldsDecoded++;
                break;
            }
            case 8u: { // Simulated UnMarshallDISPPARAMS count check
                uint32_t paramCnt = 0u;
                if (!cur.ReadVarUInt32(&paramCnt)) return res;
                if (paramCnt > vwguard::kMaxDispParamsArgs) return res;
                // Read paramCnt variant type tags bounded by Remaining()
                for (uint32_t i = 0u; i < paramCnt; ++i) {
                    uint8_t vt = 0u;
                    if (!cur.ReadUChar(&vt)) return res;
                }
                res.fieldsDecoded++;
                break;
            }
            case 9u: { // Simulated PropertyMap / PropertyList count check
                int32_t propCnt = 0;
                if (!cur.ReadVarInt32(&propCnt)) return res;
                if (propCnt < 0 || propCnt > vwguard::kMaxCollectionItems) return res;
                for (int32_t i = 0; i < propCnt; ++i) {
                    int32_t atom = 0;
                    uint32_t clen = 0u;
                    if (!cur.ReadStringHeader(&atom, &clen)) return res;
                    for (uint32_t j = 0u; j < clen; ++j) {
                        uint16_t ch = 0u;
                        if (!cur.ReadUShort(&ch)) return res;
                    }
                }
                res.fieldsDecoded++;
                break;
            }
            case 10u: { // ReadBytes with signed length (tests negative/overflow rejection)
                int32_t rawLen = 0;
                if (!cur.ReadVarInt32(&rawLen)) return res;
                uint8_t scratch[64];
                if (rawLen <= 64) {
                    if (!cur.ReadBytes(scratch, static_cast<int64_t>(rawLen))) return res;
                } else {
                    std::vector<uint8_t> buf(std::min<size_t>(static_cast<size_t>(rawLen), cur.Remaining() + 1u));
                    if (!cur.ReadBytes(buf.data(), static_cast<int64_t>(rawLen))) return res;
                }
                res.fieldsDecoded++;
                break;
            }
            case 11u: { // CLSID (16 bytes via UInt + UShort + UShort + 8 bytes)
                uint32_t d1 = 0u;
                uint16_t d2 = 0u, d3 = 0u;
                uint8_t d4[8];
                if (!cur.ReadVarUInt32(&d1) || !cur.ReadUShort(&d2) ||
                    !cur.ReadUShort(&d3) || !cur.ReadBytes(d4, 8)) return res;
                res.fieldsDecoded++;
                break;
            }
        }
    }

    res.ok = true;
    return res;
}

// ============================================================================
// 2. FastComm CMyMessageFramer (mirrors fastcomm/fastcono.cpp)
// ============================================================================
struct FastCommFramerResult {
    bool     framingError = false;
    bool     enteredBinaryMode = false;
    uint32_t messagesDelivered = 0;
    uint32_t keepAlivesSwallowed = 0;
};

class PortableMyMessageFramer {
public:
    void Feed(const uint8_t* pBuffer, size_t cb) {
        if (framingError_ || (cb > 0u && !pBuffer)) return;

        // Also exercise FindSubstrEnd on every incoming chunk (regression for IsInStr OOB read)
        (void)vwguard::FindSubstrEnd("\r\n\r\n", 4,
                                     reinterpret_cast<const char*>(pBuffer),
                                     static_cast<int>(std::min<size_t>(cb, 65536u)));

        while (cb > 0u) {
            if (asciiMode_) {
                while (cb > 0u && asciiMode_) {
                    vwguard::AsciiHeaderStatus st = vwguard::StepAsciiHeaderByte(
                        *pBuffer++, &asciiMatchState_, &asciiBytesSeen_);
                    --cb;
                    if (st == vwguard::AsciiHeaderStatus::Complete) {
                        asciiMode_ = false;
                        enteredBinary_ = true;
                    } else if (st == vwguard::AsciiHeaderStatus::Error) {
                        framingError_ = true;
                        return;
                    }
                }
                if (asciiMode_ || cb == 0u) break;
            }

            if (hdrBytes_ < vwguard::kComBlkHeaderSize) {
                while (hdrBytes_ < vwguard::kComBlkHeaderSize && cb > 0u) {
                    hdrRaw_[hdrBytes_++] = *pBuffer++;
                    --cb;
                }
                if (hdrBytes_ == vwguard::kComBlkHeaderSize) {
                    vwguard::ComBlkHeader hdr{};
                    if (!vwguard::ParseComBlkHeader(hdrRaw_, &hdr) ||
                        hdr.cchMessage > vwguard::kComBlkMaxPayload) {
                        framingError_ = true;
                        hdrBytes_ = 0u;
                        return;
                    }
                    if (hdr.cchMessage == 0u) {
                        if (hdr.chType == 3u) { // typeKeepAlive
                            keepAlives_++;
                        } else {
                            messagesDelivered_++;
                        }
                        hdrBytes_ = 0u;
                        continue;
                    }
                    payload_.clear();
                    payload_.resize(hdr.cchMessage);
                    payloadOff_ = 0u;
                    payloadLeft_ = hdr.cchMessage;
                }
            } else {
                const size_t take = std::min<size_t>(cb, payloadLeft_);
                std::memcpy(payload_.data() + payloadOff_, pBuffer, take);
                payloadOff_ += take;
                payloadLeft_ -= take;
                pBuffer += take;
                cb -= take;

                if (payloadLeft_ == 0u) {
                    messagesDelivered_++;
                    // Exercise marshbuf decode on the reassembled message payload
                    (void)FuzzMarshBufStream(payload_.data(), payload_.size());
                    payload_.clear();
                    hdrBytes_ = 0u;
                }
            }
        }
    }

    FastCommFramerResult Result() const {
        return { framingError_, enteredBinary_, messagesDelivered_, keepAlives_ };
    }

private:
    bool     asciiMode_ = true;
    bool     enteredBinary_ = false;
    bool     framingError_ = false;
    uint32_t asciiMatchState_ = 0u;
    uint32_t asciiBytesSeen_ = 0u;
    uint8_t  hdrRaw_[4] = {};
    uint32_t hdrBytes_ = 0u;
    std::vector<uint8_t> payload_;
    size_t   payloadOff_ = 0u;
    size_t   payloadLeft_ = 0u;
    uint32_t messagesDelivered_ = 0u;
    uint32_t keepAlives_ = 0u;
};

// ============================================================================
// 3. FastComm CMessageFramer DWORD-prefixed framing (mirrors fastcomm/commlayr.cpp)
// ============================================================================
struct DwordFramerResult {
    bool     framingError = false;
    uint32_t messagesDelivered = 0;
    uint32_t zeroFramesSwallowed = 0;
};

class PortableDwordMessageFramer {
public:
    void Feed(const uint8_t* pBuffer, size_t cb) {
        if (framingError_ || (cb > 0u && !pBuffer)) return;

        while (cb > 0u) {
            if (lenBytes_ < 4u) {
                while (lenBytes_ < 4u && cb > 0u) {
                    lenRaw_[lenBytes_++] = *pBuffer++;
                    --cb;
                }
                if (lenBytes_ == 4u) {
                    uint32_t frameLen =
                        static_cast<uint32_t>(lenRaw_[0]) |
                        (static_cast<uint32_t>(lenRaw_[1]) << 8) |
                        (static_cast<uint32_t>(lenRaw_[2]) << 16) |
                        (static_cast<uint32_t>(lenRaw_[3]) << 24);
                    if (!vwguard::ValidateDwordFramedSize(frameLen)) {
                        framingError_ = true;
                        lenBytes_ = 0u;
                        return;
                    }
                    if (frameLen == 0u) {
                        zeroFrames_++;
                        lenBytes_ = 0u;
                        continue;
                    }
                    payload_.resize(frameLen);
                    payloadOff_ = 0u;
                    payloadLeft_ = frameLen;
                }
            } else {
                const size_t take = std::min<size_t>(cb, payloadLeft_);
                std::memcpy(payload_.data() + payloadOff_, pBuffer, take);
                payloadOff_ += take;
                payloadLeft_ -= take;
                pBuffer += take;
                cb -= take;

                if (payloadLeft_ == 0u) {
                    messagesDelivered_++;
                    payload_.clear();
                    lenBytes_ = 0u;
                }
            }
        }
    }

    DwordFramerResult Result() const {
        return { framingError_, messagesDelivered_, zeroFrames_ };
    }

private:
    bool     framingError_ = false;
    uint8_t  lenRaw_[4] = {};
    uint32_t lenBytes_ = 0u;
    std::vector<uint8_t> payload_;
    size_t   payloadOff_ = 0u;
    size_t   payloadLeft_ = 0u;
    uint32_t messagesDelivered_ = 0u;
    uint32_t zeroFrames_ = 0u;
};

// ============================================================================
// 4. VWComm Server & Client framing (mirrors vwcomm/commfunc.cpp)
// ============================================================================
struct VWCommFuzzResult {
    bool     ok = true;
    bool     headerParsed = false;
    uint32_t packetsDelivered = 0;
};

inline bool ParseServerAsciiHeaderSafe(char* headerBuf) {
    // Mirrors CVWCommObject::CommHandleHeader on NUL-terminated buffer
    char* p = headerBuf;
    // Method token
    while (*p == ' ') ++p;
    char* method = p;
    while (*p != '\0' && *p != ' ') ++p;
    if (p == method || *p != ' ') return false;
    *p++ = '\0';
    auto eqNoCase = [](const char* a, const char* b) {
        while (*a && *b) {
            if (std::toupper(static_cast<unsigned char>(*a)) !=
                std::toupper(static_cast<unsigned char>(*b))) return false;
            ++a; ++b;
        }
        return *a == '\0' && *b == '\0';
    };
    if (!eqNoCase(method, "GET") && !eqNoCase(method, "POST")) return false;

    while (*p == ' ') ++p;
    char* uri = p;
    while (*p != '\0' && *p != ' ' && *p != '\r' && *p != '\n') ++p;
    if (p == uri) return false;
    *p = '\0';

    for (char* q = uri; *q; ++q) {
        *q = static_cast<char>(std::toupper(static_cast<unsigned char>(*q)));
    }
    char* path = uri;
    if (std::strncmp(path, "HTTP://", 7) == 0) {
        path += 7;
        path = std::strchr(path, '/');
        if (!path) return false;
    } else if (*path != '/') {
        return false;
    }
    ++path;
    if (*path == '\0') return false;
    if (std::strncmp(path, "NATIVE", 6) == 0) return true;
    if (std::strncmp(path, "PRIMARY", 7) == 0) return true;
    if (std::strncmp(path, "CONTROL/", 8) == 0) {
        path += 8;
        if (*path == '\0') return false;
        (void)std::strtol(path, nullptr, 10);
        return true;
    }
    return false;
}

inline bool ParseClientHttpReplySafe(char* replyBuf) {
    // Mirrors CVWCommObject::CommHandleReply on NUL-terminated buffer
    char* p = replyBuf;
    auto nextLine = [&]() -> char* {
        if (*p == '\0') return nullptr;
        while (*p == ' ') ++p;
        char* start = p;
        for (;;) {
            if (*p == '\r') {
                *p++ = '\0';
                if (*p == '\n') ++p;
                return start;
            }
            if (*p == '\0') return start;
            ++p;
        }
    };

    char* statusLine = nextLine();
    if (!statusLine || !vwguard::ValidateHttp200StatusLine(statusLine)) return false;

    while (char* line = nextLine()) {
        if (std::strncmp(line, "ETag: \"", 7) == 0) {
            (void)std::atoi(line + 7);
        }
    }
    return true;
}

inline VWCommFuzzResult FuzzVWCommStream(const uint8_t* data, size_t size, bool clientSide) {
    VWCommFuzzResult res{};
    constexpr size_t kInitCap = vwguard::kMaxAsciiHeaderBytes;
    std::vector<uint8_t> readBuf(kInitCap + 1u, 0u);
    size_t cbReadMax = kInitCap;
    size_t cbRead = 0u;
    bool asciiMode = true;

    // Feed in variable chunk sizes to exercise sliding buffer & partial reads
    size_t inPos = 0u;
    uint32_t chunkIdx = 0u;
    while (inPos < size) {
        size_t chunk = (chunkIdx % 3u == 0u) ? 7u : ((chunkIdx % 3u == 1u) ? 64u : 513u);
        chunk = std::min<size_t>(chunk, size - inPos);
        if (cbRead < cbReadMax) {
            const size_t canCopy = std::min<size_t>(chunk, cbReadMax - cbRead);
            std::memcpy(readBuf.data() + cbRead, data + inPos, canCopy);
            cbRead += canCopy;
            inPos += canCopy;
        } else {
            // Buffer full without progress
            res.ok = false;
            return res;
        }
        ++chunkIdx;

        // Inner packet processing loop mirroring CommHandleInput_Server / Client
        for (;;) {
            size_t cbPacket = 0u;
            if (!asciiMode) {
                if (cbRead < vwguard::kComBlkHeaderSize) break;
                vwguard::ComBlkHeader hdr{};
                if (!vwguard::ParseComBlkHeader(readBuf.data(), &hdr)) {
                    res.ok = false;
                    return res;
                }
                cbPacket = static_cast<size_t>(hdr.cchMessage) + vwguard::kComBlkHeaderSize;
                if (cbPacket > vwguard::kComBlkMaxPacket) {
                    res.ok = false;
                    return res;
                }
                if (cbRead < cbPacket) {
                    if (cbReadMax < cbPacket) {
                        readBuf.resize(cbPacket + 1u, 0u);
                        cbReadMax = cbPacket;
                    }
                    break;
                }
                res.packetsDelivered++;
                if (hdr.cchMessage > 0u) {
                    (void)FuzzMarshBufStream(readBuf.data() + vwguard::kComBlkHeaderSize, hdr.cchMessage);
                }
            } else {
                bool hasNul = false;
                int iDelim = vwguard::FindHeaderTerminator(readBuf.data(), cbRead, &hasNul);
                if (hasNul) {
                    res.ok = false;
                    return res;
                }
                if (iDelim < 0) {
                    if (cbRead >= cbReadMax || cbRead >= vwguard::kMaxAsciiHeaderBytes) {
                        res.ok = false;
                        return res;
                    }
                    break;
                }
                readBuf[static_cast<size_t>(iDelim)] = 0u;
                cbPacket = static_cast<size_t>(iDelim) + 4u;

                bool hdrOk = clientSide
                    ? ParseClientHttpReplySafe(reinterpret_cast<char*>(readBuf.data()))
                    : ParseServerAsciiHeaderSafe(reinterpret_cast<char*>(readBuf.data()));
                if (!hdrOk) {
                    res.ok = false;
                    return res;
                }
                res.headerParsed = true;
                asciiMode = false;
            }

            if (cbPacket > cbRead) {
                res.ok = false;
                return res;
            }
            std::memmove(readBuf.data(), readBuf.data() + cbPacket, cbRead - cbPacket);
            cbRead -= cbPacket;
        }
    }
    return res;
}

// ============================================================================
// 5. VWODB .vwc checkpoint/log parser (mirrors vwodb/vwodbobj.cpp OpenWorld)
// ============================================================================
struct OdbFuzzResult {
    bool     ok = false;
    uint32_t worldRecords = 0;
    uint32_t objectRecords = 0;
    uint32_t logRecords = 0;
};

inline OdbFuzzResult FuzzOdbStream(const uint8_t* data, size_t size) {
    OdbFuzzResult res{};
    // Matches vwcommon/global.h: ((0x082468u << 16) + (1u << 8) + 1u) == 0x24680101u
    constexpr uint32_t kDatabaseVersion = 0x24680101u;
    constexpr uint8_t  kChWorld  = 'W';
    constexpr uint8_t  kChObject = 'O';
    constexpr uint8_t  kChLog    = 'L';

    if (!data || size < 4u) return res;
    uint32_t stamp = 0u;
    std::memcpy(&stamp, data, 4u);
    if (stamp != kDatabaseVersion) return res;

    size_t pos = 4u;
    uint32_t cRecords = 0u;
    while (pos < size) {
        const uint8_t chOp = data[pos++];
        if (++cRecords > vwguard::kOdbMaxRecords) return res;

        if (chOp == kChObject || chOp == kChWorld) {
            if (size - pos < 4u) return res;
            int32_t cbObject = 0;
            std::memcpy(&cbObject, data + pos, 4u);
            pos += 4u;
            const uint64_t rem = static_cast<uint64_t>(size - pos);
            if (cbObject <= 0 || !vwguard::ValidateOdbRecordSize(cbObject, vwguard::kOdbMaxObjectRecordBytes, rem)) {
                return res;
            }
            const size_t ucb = static_cast<size_t>(cbObject);
            (void)FuzzMarshBufStream(data + pos, ucb);
            pos += ucb;
            if (chOp == kChWorld) res.worldRecords++;
            else res.objectRecords++;
        } else if (chOp == kChLog) {
            if (pos == size) break; // matches original cb == 0 clean stop
            if (size - pos < 4u) return res;
            int32_t objId = 0;
            std::memcpy(&objId, data + pos, 4u);
            pos += 4u;
            (void)objId;

            if (size - pos < 4u) return res;
            int32_t cbRecord = 0;
            std::memcpy(&cbRecord, data + pos, 4u);
            pos += 4u;
            const uint64_t rem = static_cast<uint64_t>(size - pos);
            if (cbRecord <= 0 || !vwguard::ValidateOdbRecordSize(cbRecord, vwguard::kOdbMaxLogRecordBytes, rem)) {
                return res;
            }
            const size_t ucb = static_cast<size_t>(cbRecord);
            (void)FuzzMarshBufStream(data + pos, ucb);
            pos += ucb;
            res.logRecords++;
        } else {
            return res;
        }
    }

    res.ok = true;
    return res;
}

// ============================================================================
// Unified libFuzzer entrypoint dispatching across all wire/framing surfaces
// ============================================================================
inline void FuzzAllWireSurfaces(const uint8_t* data, size_t size) {
    if (!data || size == 0u) {
        (void)FuzzMarshBufStream(nullptr, 0u);
        PortableMyMessageFramer mf;
        mf.Feed(nullptr, 0u);
        PortableDwordMessageFramer df;
        df.Feed(nullptr, 0u);
        (void)FuzzVWCommStream(nullptr, 0u, false);
        (void)FuzzVWCommStream(nullptr, 0u, true);
        (void)FuzzOdbStream(nullptr, 0u);
        return;
    }

    const uint8_t mode = data[0] % 6u;
    const uint8_t* payload = data + 1;
    const size_t payloadSize = size - 1u;

    switch (mode) {
        case 0u:
            (void)FuzzMarshBufStream(payload, payloadSize);
            break;
        case 1u: {
            // FastComm CMyMessageFramer split across variable TCP chunks
            PortableMyMessageFramer framer;
            size_t pos = 0u;
            size_t step = 1u;
            while (pos < payloadSize) {
                const size_t n = std::min<size_t>(step, payloadSize - pos);
                framer.Feed(payload + pos, n);
                pos += n;
                step = (step * 3u) % 97u + 1u;
            }
            break;
        }
        case 2u: {
            // FastComm CMessageFramer DWORD-framed split across variable chunks
            PortableDwordMessageFramer framer;
            size_t pos = 0u;
            size_t step = 1u;
            while (pos < payloadSize) {
                const size_t n = std::min<size_t>(step, payloadSize - pos);
                framer.Feed(payload + pos, n);
                pos += n;
                step = (step * 5u) % 61u + 1u;
            }
            break;
        }
        case 3u:
            (void)FuzzVWCommStream(payload, payloadSize, false);
            break;
        case 4u:
            (void)FuzzVWCommStream(payload, payloadSize, true);
            break;
        case 5u:
            (void)FuzzOdbStream(payload, payloadSize);
            break;
    }
}

} // namespace vwfuzz
