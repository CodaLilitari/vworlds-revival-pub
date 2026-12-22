cmake_minimum_required(VERSION 3.20)
project(vworlds_fuzz LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(FUZZ_LIBFUZZER "Build Clang libFuzzer targets (fuzz_xloader, fuzz_marshbuf, fuzz_wdb)" OFF)
option(FUZZ_SANITIZERS "Enable ASan + UBSan on standalone vworlds_fuzz_regression" OFF)

get_filename_component(VWORLDS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(D3DRM_DIR "${VWORLDS_ROOT}/d3drm_sdl3")
set(VWCOMMON_DIR "${VWORLDS_ROOT}/vwcommon")

# -----------------------------------------------------------------------------
# Headless d3drm_sdl3 static library (zero SDL3 dependency; software backend)
# -----------------------------------------------------------------------------
set(D3DRM_HEADLESS_SOURCES
    "${D3DRM_DIR}/src/d3drm_math.cpp"
    "${D3DRM_DIR}/src/d3drm_com.cpp"
    "${D3DRM_DIR}/src/d3drm_mesh.cpp"
    "${D3DRM_DIR}/src/d3drm_core.cpp"
    "${D3DRM_DIR}/src/d3drm_device.cpp"
    "${D3DRM_DIR}/src/xloader.cpp"
    "${D3DRM_DIR}/src/renderer_sw.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/renderer_sdl3_stub.cpp"
)

add_library(d3drm_xloader_headless STATIC ${D3DRM_HEADLESS_SOURCES})
target_include_directories(d3drm_xloader_headless
    PUBLIC
        "${D3DRM_DIR}/include"
        "${D3DRM_DIR}/src"
        "${VWCOMMON_DIR}"
)
target_compile_definitions(d3drm_xloader_headless PUBLIC D3DRM_SDL3_NO_SDL)

if(WIN32)
    target_compile_definitions(d3drm_xloader_headless PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(d3drm_xloader_headless PUBLIC gdi32 user32 ole32)
endif()

if(MSVC)
    target_compile_options(d3drm_xloader_headless PRIVATE /W3 /EHsc)
else()
    target_compile_options(d3drm_xloader_headless PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Instrument headless library for libFuzzer edge coverage when FUZZ_LIBFUZZER=ON
if(FUZZ_LIBFUZZER)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "FUZZ_LIBFUZZER=ON requires Clang (e.g. -DCMAKE_CXX_COMPILER=/usr/bin/clang++)")
    endif()
    target_compile_options(d3drm_xloader_headless PRIVATE
        -fsanitize=fuzzer-no-link,address,undefined
        -fno-omit-frame-pointer
        -g
        -O2
    )
elseif(FUZZ_SANITIZERS)
    if(NOT MSVC)
        target_compile_options(d3drm_xloader_headless PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -g
            -O2
        )
    endif()
endif()

# -----------------------------------------------------------------------------
# Standalone deterministic adversarial regression runner (Linux & Windows)
# -----------------------------------------------------------------------------
add_executable(vworlds_fuzz_regression
    "${CMAKE_CURRENT_SOURCE_DIR}/vworlds_fuzz_regression.cpp"
)
target_include_directories(vworlds_fuzz_regression PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${VWCOMMON_DIR}"
    "${D3DRM_DIR}/include"
    "${D3DRM_DIR}/src"
)
target_link_libraries(vworlds_fuzz_regression PRIVATE d3drm_xloader_headless)

if(WIN32)
    target_compile_definitions(vworlds_fuzz_regression PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
    )
endif()

if(MSVC)
    target_compile_options(vworlds_fuzz_regression PRIVATE /W3 /EHsc)
else()
    target_compile_options(vworlds_fuzz_regression PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

if(FUZZ_SANITIZERS AND NOT MSVC)
    target_compile_options(vworlds_fuzz_regression PRIVATE
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
        -g
        -O2
    )
    target_link_options(vworlds_fuzz_regression PRIVATE
        -fsanitize=address,undefined
    )
elseif(FUZZ_LIBFUZZER)
    # Match sanitizer ABI of d3drm_xloader_headless when both are built together
    target_compile_options(vworlds_fuzz_regression PRIVATE
        -fsanitize=fuzzer-no-link,address,undefined
        -fno-omit-frame-pointer
        -g
        -O2
    )
    target_link_options(vworlds_fuzz_regression PRIVATE
        -fsanitize=address,undefined
    )
endif()

# -----------------------------------------------------------------------------
# The lists that the server's connections wait in (Windows only)
# -----------------------------------------------------------------------------
if(WIN32)
    add_executable(vworlds_lockfree_test "${CMAKE_CURRENT_SOURCE_DIR}/test_lockfree.cpp")
endif()

# -----------------------------------------------------------------------------
# Clang libFuzzer + ASan + UBSan targets
# -----------------------------------------------------------------------------
if(FUZZ_LIBFUZZER)
    function(add_vw_fuzzer target_name source_file)
        add_executable(${target_name} "${CMAKE_CURRENT_SOURCE_DIR}/${source_file}")
        target_include_directories(${target_name} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${VWCOMMON_DIR}"
            "${D3DRM_DIR}/include"
            "${D3DRM_DIR}/src"
        )
        target_link_libraries(${target_name} PRIVATE d3drm_xloader_headless)
        target_compile_options(${target_name} PRIVATE
            -Wall -Wextra -Wno-unused-parameter
            -fsanitize=fuzzer,address,undefined
            -fno-omit-frame-pointer
            -g
            -O2
        )
        target_link_options(${target_name} PRIVATE
            -fsanitize=fuzzer,address,undefined
        )
    endfunction()

    add_vw_fuzzer(fuzz_xloader  fuzz_xloader.cpp)
    add_vw_fuzzer(fuzz_marshbuf fuzz_marshbuf.cpp)
    add_vw_fuzzer(fuzz_wdb      fuzz_wdb.cpp)
endif()
