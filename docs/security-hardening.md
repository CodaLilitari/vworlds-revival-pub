# V-Worlds Security Hardening & Fuzz Testing

This document records the hostile-input security audit, bounds/overflow hardening, allocation caps, and libFuzzer / CI regression testing added across V-Worlds' marshalling, networking, persistence, and 3D asset-loading subsystems.

## Design Invariant

**Zero wire-protocol or file-format changes for valid traffic.** Every check enforces protocol-inherent bounds, remaining-byte EOF checks, integer-overflow guards, recursion caps, NaN/Inf sanitization, and DoS allocation ceilings while returning existing error codes (`E_INVALIDARG`, `E_POINTER`, `E_OUTOFMEMORY`, `VWOBJECT_E_FILEREADERROR`, `VWOBJECT_E_INVALIDOBJECT`, `VWODB_E_INVALIDDBRECORD`, `FALSE`, `D3DRMERR_*`) on malformed inputs.

Core bounds-checking, varint/ZigZag, framing, HTTP status-line, ODB record-size, and WDB face-expansion validators live in a single zero-dependency C++17 header, [`vwcommon/vw_wire_guard.h`](../vwcommon/vw_wire_guard.h), shared directly between the Windows DLLs and the portable fuzz/regression targets under [`tools/fuzz/`](../tools/fuzz/).

---

## Audited Modules & Vulnerabilities Fixed

### 1. Marshalling & Object Deserialization (`vwobject/`, `vwcommon/`)

| File | Function(s) | Vulnerability / Defect | Fix |
| --- | --- | --- | --- |
| `vwobject/marshbuf.h` | `get_Length`, `Detach`, `Attach` | Missing `NULL` pointer checks in release builds (`ASSERT`-only); `Attach` accepted arbitrary `DWORD` lengths without cap or null-buffer validation. | Return `E_POINTER` on null out-params; enforce `kMarshBufMaxBytes` (16 MiB) and non-null buffer when `lval > 0`; add `RemainingBytes()` helper. |
| `vwobject/marshbuf.cpp` | `CopyTo`, `CopyFrom` | `CopyTo` did not truncate prior buffer contents before rewriting (`SetLength(0)` missing) and accepted uncapped lengths; `CopyFrom` commented out `nActual != lval` check (risking uninitialized memory disclosure onto the wire) and lacked `NULL` checks. | Truncate via `SetLength(0)`, cap at 16 MiB, check `lval <= GetLength()` and `nActual == lval`, return `E_POINTER` / `VWOBJECT_E_FILEREADERROR`. |
| `vwobject/marshbuf.cpp` | `get_Byte`, `get_Bytes`, `get_Float`, `get_Double`, `put_Byte`, `put_Bytes` | Negative `long lval` cast to `UINT` caused wraparound reads/writes; missing `RemainingBytes()` pre-checks; cumulative write growth could exceed buffer ceiling; null pointer derefs in release builds. | Reject `lval < 0`, null pointers, reads exceeding `RemainingBytes()`, and writes exceeding `kMarshBufMaxBytes` (cumulative overflow-safe check). |
| `vwobject/marshbuf.cpp` | `get_UInt`, `put_Int`, `get_Int` | `get_UInt` looped unboundedly (`do { ... } while (c < 128)`) with uninitialized `c` and silent shift overflow on >5 continuation bytes; `put_Int` negated `INT_MIN` (signed integer overflow UB). | Bound varint decode to `kMarshBufMaxVarUIntBytes` (5 bytes), initialize `c = 0`, reject shift overflow (`acc > (0xFFFFFFFFu >> 7)`), use UB-free unsigned ZigZag via `vwguard::EncodeZigZagInt32` / `DecodeZigZagInt32`. |
| `vwobject/marshbuf.cpp` | `get_String`, `put_String` | Hostile positive length triggered multi-GB `SysAllocStringLen` OOM DoS without checking `RemainingBytes()`; partial read failure leaked `BSTR` via `*pbstr`; `len == INT_MIN` caused negation UB on atom lookup; unknown atom triggered Debug `ASSERT(FALSE)`. | Guard `len == INT_MIN`, cap at `kMarshBufMaxStringChars` (1M UTF-16 chars) and `RemainingBytes()`, allocate into local `bstr` and `SysFreeString` on partial read failure, remove debug `ASSERT(FALSE)` on untrusted atom IDs. |
| `vwobject/marshbuf.cpp` | `get_BLOB`, `put_BLOB` | Hostile `len` triggered up to 4 GB `SysAllocStringByteLen` OOM DoS without checking `RemainingBytes()`; partial read failure left `*pblob` allocated/leaked; `put_BLOB` wrote length prefix before validating cap. | Initialize `*pblob = NULL`, enforce `kMarshBufMaxBlobBytes` (16 MiB) and `RemainingBytes()`, free `blob` on failure; validate cap before writing length in `put_BLOB`. |
| `vwobject/marshbuf.cpp` | `ReadFromDisk`, `WriteToDisk` | `ReadFromDisk` trusted 4-byte file header `lSize` directly in `new BYTE[lSize]` (4 GB OOM / throwing `std::bad_alloc` without catch); `WriteToDisk` ignored `CopyFrom` failure and allocated `new BYTE[0]` on empty buffer. | Validate `lSize <= kMarshBufMaxBytes` and `lSize <= fileLen - sizeof(lSize)`, use `new (std::nothrow)`, handle `lSize == 0` cleanly, check `CopyFrom` `HRESULT`. |
| `vwobject/worldmar.cpp` | `UnMarshallThing`, `UnMarshallDISPPARAMS` | Unknown `ucType > 3` hit `ASSERT(0)` and returned `S_OK` with `*ppthing == NULL` (null deref in callers); `UnMarshallDISPPARAMS` passed uncapped `paramcnt` to `new VARIANT[paramcnt]`. | Return `VWOBJECT_E_INVALIDOBJECT` on unknown `ucType`; cap `paramcnt <= kMaxDispParamsArgs` (1,024). |
| `vwobject/pmapobj.cpp`, `vwobject/plistobj.cpp`, `vwcommon/propbase.h`, `vwcommon/vwimpl.cpp` | `UnMarshall`, `InitializeDISPPARAMS` | Uncapped/negative `propcnt` caused infinite loops or OOM DoS on `new VARIANT[propcnt]` / property insertion loops. | Reject `propcnt < 0 || propcnt > kMaxCollectionItems` (65,536). |

### 2. FastComm Networking Layer (`fastcomm/`)

| File | Function(s) | Vulnerability / Defect | Fix |
| --- | --- | --- | --- |
| `fastcomm/fastcono.cpp` | `IsInStr` | Scanned `i = 0 .. iStringLen - 1` comparing `iSubLen` (4) bytes, causing a **3-byte heap buffer over-read** at the end of every non-matching TCP receive buffer. | Replaced with `vwguard::FindSubstrEnd` (`i <= bufLen - subLen`, `memcmp`). |
| `fastcomm/fastcono.cpp`, `fastcomm/fastobj.h` | `CMyMessageFramer` | Allocator mismatches: `~CMyMessageFramer` called `free(p)` and `FramedMessage` called scalar `delete pBuffer` on `new BYTE[]`; ASCII `\r\n\r\n` detection failed across split TCP chunks and had no byte limit; `COMBLK::chType` unvalidated; 0-length `COMBLK` (`typeKeepAlive`) stalled the state machine; throwing `new BYTE[]` without null check. | Fixed to `delete []`; implemented streaming `vwguard::StepAsciiHeaderByte` DFA (8 KiB cap, rejects embedded NULs); validated `COMBLK` header via `ParseComBlkHeader`; handled 0-length frames immediately; used `new (std::nothrow)` and latched `m_bFramingError` + `DisconnectAbortive()` in `OnDataAvailable`. |
| `fastcomm/fastobj.cpp` | `CFastCommObject::SendExt` | Unchecked `cb + sizeof(COMBLK)` integer overflow and silent 16-bit truncation when `cb > 65535`; leaked `pComBlk` on `CopyFrom` failure; mismatched `delete [] (COMBLK*)` cast; unchecked null `rgpConnection[i]` / `m_pConnector`. | Reject `cb > kComBlkMaxPayload` (65,535), use `new (std::nothrow) BYTE[cbExt]`, free `pRaw` on `CopyFrom` failure, guard null connections. |
| `fastcomm/commlayr.cpp`, `fastcomm/commlayr.h` | `CMessageFramer::FrameData`, `_ProcessReceivedMessage`, `InitializeSendAsync`, `_FillSocketAddress` | **4 GB remote OOM DoS**: `FrameData` read an untrusted 32-bit `ULONG` length prefix (only checked with debug `ASSERT(< 500000)`) and passed it straight to `m_SystemAllocator.allocate()`; 0-length frame stalled; `InitializeSendAsync` trusted `ulSize <= BUFFER_SIZE` (`ASSERT`-only); `_FillSocketAddress` zeroed `sizeof(PSOCKADDR_IN)` (4/8 bytes) instead of `sizeof(SOCKADDR_IN)` (16 bytes). | Enforce `vwguard::ValidateDwordFramedSize` (1 MiB cap), swallow 0-length frames cleanly, null-check allocation, latch `m_bFramingError` and call `DisconnectAbortive()` + `_FireOnDisconnect()`; clamp `ulSize <= BUFFER_SIZE`; fix `memset` to `sizeof(SOCKADDR_IN)`. |

### 3. VWComm HTTP/Binary Framing Layer (`vwcomm/`)

| File | Function(s) | Vulnerability / Defect | Fix |
| --- | --- | --- | --- |
| `vwcomm/commcono.cpp`, `vwcomm/commfunc.cpp` | `Initialize`, `CommHandleInput_Server`, `CommHandleInput_Client` | **Off-by-one heap buffer overflow** in both server and client receive paths: `m_pbRead[m_cbRead] = '\0'` wrote 1 byte past the 8,192-byte heap allocation whenever `m_cbRead == m_cbReadMax`; unterminated headers stalled forever; embedded NULs truncated `strstr`; overlapping `memcpy` used to slide remaining bytes in `m_pbRead`. | Allocate `cbReadMax + 1` sentinel byte on init and expansion; use `vwguard::FindHeaderTerminator` rejecting embedded NULs and unterminated headers `>= kMaxAsciiHeaderBytes`; validate `COMBLK` packet size `<= kComBlkMaxPacket`; check `cbPacket <= m_cbRead` and slide via `memmove`. |
| `vwcomm/commfunc.cpp` | `CommHandleReply` | **Out-of-bounds heap read**: after checking `HTTP/1.`, unconditionally executed `pszLine += 9` and called `strstr(pszLine, "200")` — reading past the NUL terminator on short replies like `"HTTP/1.\r\n\r\n"`. | Replaced with bounds-checked `vwguard::ValidateHttp200StatusLine`. |
| `vwcomm/commfunc.cpp` | `CommAllocWriteBuffer`, `CommWriteExt`, `CommFindConnection`, `CommWriteToSocket` | `CommAllocWriteBuffer` lacked `cb <= 65535` check (overflow/truncation) and leaked `pwb` on `CopyFrom` failure; `CommWriteExt` uncapped `cConnection`; `CommHandleInput_Server` dereferenced `m_pconnPartner` without null check in release builds; `CommFindConnection` iterated `m_listConnection` without locking; `CommWriteToSocket` had `return E_FAIL;` trapped inside `#ifdef PL_CHANNEL_DEBUG` and looped infinitely on `send() == 0`. | Enforced `kComBlkMaxPayload`, freed `pwb` on error, capped `cConnection <= kMaxBroadcastConns`, added null checks on `m_pconnPartner`, wrapped `CommFindConnection` in `CommLockConnList`/`CommUnlockConnList`, moved `return E_FAIL` outside `#ifdef`, broke on `cbSent <= 0`. |

### 4. Object Database Persistence (`vwodb/`)

| File | Function(s) | Vulnerability / Defect | Fix |
| --- | --- | --- | --- |
| `vwodb/vwodbobj.cpp` | `CVWOdb::OpenWorld`, `CVWOdb::Commit` | Untrusted `cbObject` / `cbRecord` read from `.vwc` files passed directly to `new BYTE[cbObject]` (negative/2 GB OOM or throwing `bad_alloc`); uncaught `CFileException`; unbounded record loop; leaked `m_fileDb` handle and buffers on error; unchecked `pthing->Release()` if `UnMarshallThing` returned null; `Commit()` underflowed `GetLength() - 4` on short filenames. | Wrapped replay in `TRY/CATCH(CFileException)`, capped record count at `kOdbMaxRecords` (1,000,000), validated `cbObject > 0` (`<= 16 MiB` and `<= remaining file bytes`) and `cbRecord > 0` (`<= 1 MiB` and `<= remaining file bytes`) via `vwguard::ValidateOdbRecordSize`, used `new (std::nothrow)`, checked `Attach` and `pthing != NULL`, unified cleanup closing `m_fileDb` and resetting `m_bOpen = VARIANT_FALSE`; guarded `m_strDb.GetLength() >= 4`. |

### 5. WDB Binary World Geometry Loader (`vwgcache/`)

| File | Function(s) | Vulnerability / Defect | Fix |
| --- | --- | --- | --- |
| `vwgcache/readwdb.h`, `vwgcache/readwdb.cpp` | `ReadWDBFile`, `ReadFrame`, `ReadMesh`, `CMatList::Read` | **Multiple critical memory-safety bugs**: (1) `ReadMesh` expanded packed `WORD` face data via unbounded `for(;;)` without checking byte length, odd lengths, zero-length streams, terminator presence, or vertex/normal bounds (**heap buffer overflow**); (2) `ar.Read(...)` return values were never checked (leaving heap/stack buffers uninitialized on EOF); (3) `ReadFrame` used `static int iDepth` with **no recursion cap** (stack overflow) and stayed permanently corrupted after an exception; (4) `malloc` and COM `Create*`/`AddFaces`/`GetElement` return values were unchecked and leaked on errors; (5) `wLightType` unvalidated; (6) non-finite `NaN`/`Inf` floats propagated into D3DRM transforms/meshes/lights; (7) `ReadFrame`/`ReadMesh` returned `void` so `ReadWDB` reported `TRUE` on corrupt meshes. | Changed `ReadFrame`/`ReadMesh` to return `BOOL` with parameter `iDepth` (capped at `kWdbMaxFrameDepth = 64`) and cumulative `WDBReadLimits`; added `ReadExact` checked reads everywhere; replaced face-data expander with `vwguard::ExpandAndValidateWdbFaceData`; validated `wLightType <= 4`, `FaceInfo::m_iMaterial`, and every `malloc`/COM result; sanitized all floats via `vwguard::SanitizeFloat`; wrapped in `TRY/CATCH_ALL` with unified leak-free cleanup. |

### 6. Direct3D Retained Mode `.x` Loader & Math (`d3drm_sdl3/`)

| File | Function(s) | Vulnerability / Defect | Fix |
| --- | --- | --- | --- |
| `d3drm_sdl3/src/xloader.cpp` | `TokenizeText`, `TokenizeBinary`, `ParseMesh`, `ParseFrameBlock`, `ParseAnimationKey`, `MergeFrameMeshesIntoBuilder`, `FindFrameByName` | **Integer overflows & DoS**: (1) Binary token lengths (`0x0001` NAME, `0x0002` STRING, `0x0006` INTEGER_LIST, `0x0007` FLOAT_LIST) computed `pos + count * elemSz` without overflow guards; (2) Unbounded recursion in `ParseFrameBlock`, `MergeFrameMeshesIntoBuilder`, and `MergeMeshBuilderTransformed` (stack overflow on deeply nested `Frame { ... }`); (3) Uncapped vertex/face/normal/UV/color/material/key counts caused OOM DoS before checking remaining tokens; (4) `uvs_`/`vertexColors_` resized up front from untrusted counts; (5) Out-of-bounds face vertex/normal indices accepted; (6) `double` -> `float` / `int64_t` casts triggered UBSan `float-cast-overflow` on `1e308`/NaN/Inf; (7) Unbounded frame-graph DFS lookup. | Added 64 MiB file cap, 2M token cap, 64 KiB string cap, 64-level recursion cap, overflow-safe binary bounds (`len > size - pos`, `count > (size - pos) / elemSz`), count caps + `ts.Remaining()` guards before `reserve`/`resize`, deferred UV/color sizing, OOB index validation, safe `DoubleToSafeFloat`/`DoubleToSafeInt64` + NaN/Inf sanitization, and bounded DFS (`kMaxFrameSearchNodes`). Verified all 688 real `content/` `.x` files still load identically. |
| `d3drm_sdl3/src/d3drm_math.cpp`, `d3drm_sdl3/src/d3drm_mesh.cpp` | `floatToByte`, `D3DRMVectorNormalize`, `D3DRMQuaternion*`, `LoadPPM`, `TextureImpl::Sample`, `SetVertices`/`GetVertices`/`DeleteVertices`/`SetNormals`/`DeleteNormals` | `clamp01(NaN)` passed `NaN` through `static_cast<uint8_t>(NaN * 255.0f)` (UBSan `float-cast-overflow`); NaN/Inf propagated in quaternion/normal math and UV texture sampling; `first + count` overflowed in vertex/normal array accessors; `LoadPPM` lacked dimension cap. | Sanitized non-finite inputs in `clamp01`, vector/quaternion math, and `TextureImpl::Sample`; added overflow-safe `first > size || count > size - first` guards; capped `LoadPPM` to `16384x16384`; added `#ifndef D3DRM_SDL3_NO_SDL` so headless fuzzers compile with zero SDL3 dependency. |

---

## Summary of Enforced Safety Caps

| Constant (`vwcommon/vw_wire_guard.h` / `xloader.cpp`) | Limit | Rationale |
| --- | --- | --- |
| `kMarshBufMaxBytes` / `kMarshBufMaxBlobBytes` | 16 MiB | Prevents 4 GB OOM DoS while comfortably exceeding largest world object payloads |
| `kMarshBufMaxStringChars` | 1,048,576 UTF-16 chars | Caps BSTR allocation (2 MiB) and requires `len <= RemainingBytes()` |
| `kMarshBufMaxVarUIntBytes` | 5 bytes | Exact mathematical ceiling for 32-bit 7-bit-per-byte varints |
| `kMaxDispParamsArgs` | 1,024 | Caps scripted/RPC argument arrays |
| `kMaxCollectionItems` | 65,536 | Caps `PropertyMap` / `PropertyList` / `InitializeDISPPARAMS` |
| `kComBlkMaxPayload` / `kComBlkMaxPacket` | 65,535 / 65,539 bytes | Exact `WORD COMBLK::cchMessage` protocol limit |
| `kComBlkMaxMsgType` | 3 (`typeAsync`..`typeKeepAlive`) | Exact `COMBLK` enum range |
| `kMaxAsciiHeaderBytes` | 8,192 bytes | Matches `MAXBUFFERASCII` / `cbReadMaxDefault` |
| `kFastCommMaxFramedBytes` | 1 MiB | Replaces debug-only `ASSERT(< 500000)` in `CMessageFramer` |
| `kOdbMaxObjectRecordBytes` / `kOdbMaxLogRecordBytes` / `kOdbMaxRecords` | 16 MiB / 1 MiB / 1,000,000 | Bounds `.vwc` checkpoint/log allocations and replay loop |
| `kWdbMaxFrameDepth` / `kWdbMaxTotalFrames` | 64 / 16,384 | Blocks recursive stack overflow and frame bombs |
| `kWdbMaxVisualsPerFrame` / `kWdbMaxTotalVisuals` | 4,096 / 32,768 | Bounds mesh count per `.wdb` |
| `kWdbMaxLightsPerFrame` / `kWdbMaxTotalLights` / `kWdbMaxLightType` | 1,024 / 8,192 / 4 | Bounds light arrays and enum range |
| `.x` File / Tokens / String / Nesting Depth | 64 MiB / 2,000,000 / 64 KiB / 64 | Largest real `content/` `.x` is 4.83 MiB with nesting depth 7 |

---

## Fuzz Testing & Adversarial Regression Results

### Clang libFuzzer + ASan + LeakSanitizer + UBSan Campaigns

Executed locally with Clang 21 (`-fsanitize=fuzzer,address,undefined`, `ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`, `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`, `-rss_limit_mb=2048`):

| Target | Seeds | Executions | Throughput | Coverage / Features | ASan / LSan / UBSan Findings |
| --- | --- | ---: | ---: | --- | ---: |
| `fuzz_xloader` (pass 1: real `content/` corpus) | 678 real `.x` files (`<= 32 KiB`) | 150,000 | 1,327 exec/s | `cov: 3,374`, `ft: 18,632`, `corp: 1,562` | **0** |
| `fuzz_xloader` (pass 2: `bin 0064` + full anims/colors/materials) | 2 crafted full-feature `.x` files | 50,000 | 3,333 exec/s | `cov: 3,364+`, `ft: 10,798+` | **0** |
| `fuzz_marshbuf` (marshbuf + FastComm + VWComm + VWODB) | 7 multi-mode wire seeds | 250,000 | 250,000 exec/s | `cov: 404`, `ft: 1,527`, `corp: 507` | **0** |
| `fuzz_wdb` (WDB V4 + `d3drm_sdl3` geometry/light build) | 2 valid V4 `.wdb` seeds | 250,000 | 22,727 exec/s | `cov: 1,498`, `ft: 4,846`, `corp: 382` | **0** |
| **Total** | — | **700,000** | — | — | **0** |

### Automated CI Regression Coverage (`.github/workflows/ci.yml`)

- **`fuzz-regression` (`ubuntu-latest`, Clang ASan + LSan + UBSan)**: Builds and runs `vworlds_fuzz_regression content` (142 deterministic adversarial assertions + 5,000+ byte/truncation mutations + 24 sampled real `content/` `.x` files) in `< 1s`.
- **`d3drm-sdl3` (`windows-2022`, Win32 & x64 Release)**: Builds and runs `vworlds_fuzz_regression.exe content` natively under MSVC alongside the full 688-file `d3drm_sdl3_tests.exe content` corpus check.
- **`build` (x64 Release) & `vworlds-sdl3-win32` (Win32 Release)**: Runs `python tools/fuzz/test_wdbtest_hostile.py <wdbtest.exe>`, exercising the real compiled Windows `vwgcache/readwdb.cpp` against 23 valid and hostile `.wdb` files.

---

## How to Run Locally

### 1. Fast Standalone Adversarial Regression Suite (Linux & Windows)

**Linux (with ASan + LSan + UBSan):**
```bash
cmake -S tools/fuzz -B build-fuzz-reg -DCMAKE_CXX_COMPILER=clang++ -DFUZZ_SANITIZERS=ON
cmake --build build-fuzz-reg --parallel
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
./build-fuzz-reg/vworlds_fuzz_regression content
```

**Windows (MSVC):**
```powershell
cmake -S tools/fuzz -B build-fuzz-reg -G "Visual Studio 17 2022" -A x64
cmake --build build-fuzz-reg --config Release -- /m
.\build-fuzz-reg\Release\vworlds_fuzz_regression.exe content
```

**Windows `wdbtest.exe` Hostile `.wdb` Corpus Check:**
```powershell
python tools/fuzz/test_wdbtest_hostile.py .\build\Release\wdbtest.exe
```

### 2. Clang libFuzzer + ASan + UBSan Campaigns (Linux)

Requires Clang and `libclang-rt-<ver>-dev` (for `libclang_rt.fuzzer.a`):

```bash
cmake -S tools/fuzz -B build-fuzz-lf -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DFUZZ_LIBFUZZER=ON
cmake --build build-fuzz-lf

mkdir -p /tmp/vw_corpus_x /tmp/vw_corpus_mb /tmp/vw_corpus_wdb /tmp/vw_artifacts
find content -iname '*.x' -size -32k -exec cp {} /tmp/vw_corpus_x/ \;
python3 d3drm_sdl3/tests/make_smoke_wdb.py /tmp/vw_corpus_wdb/smoke.wdb

export ASAN_OPTIONS=detect_leaks=1:abort_on_error=1
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1

./build-fuzz-lf/fuzz_xloader  /tmp/vw_corpus_x   -artifact_prefix=/tmp/vw_artifacts/x_   -max_len=32768 -rss_limit_mb=2048 -runs=150000
./build-fuzz-lf/fuzz_marshbuf /tmp/vw_corpus_mb  -artifact_prefix=/tmp/vw_artifacts/mb_  -max_len=16384 -rss_limit_mb=2048 -runs=250000
./build-fuzz-lf/fuzz_wdb      /tmp/vw_corpus_wdb -artifact_prefix=/tmp/vw_artifacts/wdb_ -max_len=65536 -rss_limit_mb=2048 -runs=250000
```
