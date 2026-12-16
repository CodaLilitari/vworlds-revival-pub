// fuzz_marshbuf.cpp : Clang libFuzzer target for marshbuf wire codec,
// FastComm CMyMessageFramer / CMessageFramer, VWComm HTTP+COMBLK framing,
// and VWODB .vwc checkpoint/log record framing.
//
// Build: cmake -S tools/fuzz -B build-fuzz -DCMAKE_CXX_COMPILER=clang++ -DFUZZ_LIBFUZZER=ON
// Run:   ./build-fuzz/fuzz_marshbuf <corpus_dir> -max_len=16384 -runs=150000

#include "marshbuf_harness.h"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    vwfuzz::FuzzAllWireSurfaces(data, size);
    return 0;
}
