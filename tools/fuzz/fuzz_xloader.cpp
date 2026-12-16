// fuzz_xloader.cpp : Clang libFuzzer target for d3drm_sdl3/src/xloader.cpp.
// Build: cmake -S tools/fuzz -B build-fuzz -DCMAKE_CXX_COMPILER=clang++ -DFUZZ_LIBFUZZER=ON
// Run:   ./build-fuzz/fuzz_xloader <corpus_dir> -max_len=65536 -runs=150000

#include "xloader_harness.h"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // Exercise LoadXFile always, and exercise LoadXIntoFrame/MeshBuilder/AnimSet
    // on smaller inputs to maintain high libFuzzer exec/s while covering all 4 paths.
    (void)vwfuzz::FuzzXLoaderInput(data, size, nullptr, size <= 8192u);
    return 0;
}
