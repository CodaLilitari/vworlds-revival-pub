// fuzz_wdb.cpp : Clang libFuzzer target for the V-Worlds V4 .wdb binary loader
// (vwgcache/readwdb.cpp + vwcommon/vw_wire_guard.h + d3drm_sdl3 MeshBuilder/Frame).
//
// Build: cmake -S tools/fuzz -B build-fuzz -DCMAKE_CXX_COMPILER=clang++ -DFUZZ_LIBFUZZER=ON
// Run:   ./build-fuzz/fuzz_wdb <corpus_dir> -max_len=65536 -runs=150000

#include "wdb_harness.h"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    (void)vwfuzz::FuzzWdbInput(data, size, nullptr);
    return 0;
}
