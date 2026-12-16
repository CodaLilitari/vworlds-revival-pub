cmake_minimum_required(VERSION 3.20)
project(d3drm_sdl3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(D3DRM_SDL3_BUILD_TESTS "Build d3drm_sdl3 unit and corpus test suite" ON)
option(D3DRM_SDL3_FETCH_SDL3 "Fetch SDL3 via FetchContent if not installed" ON)
set(D3DRM_SDL3_GIT_TAG "release-3.4.22" CACHE STRING "Pinned upstream SDL3 release tag for FetchContent")

# -----------------------------------------------------------------------------
# Locate or fetch SDL3 (zlib license)
# -----------------------------------------------------------------------------
set(D3DRM_SDL3_LINK_TARGET "")

find_package(SDL3 QUIET CONFIG)
if(WIN32 AND TARGET SDL3::SDL3-static)
    set(D3DRM_SDL3_LINK_TARGET SDL3::SDL3-static)
elseif(TARGET SDL3::SDL3)
    set(D3DRM_SDL3_LINK_TARGET SDL3::SDL3)
elseif(TARGET SDL3::SDL3-static)
    set(D3DRM_SDL3_LINK_TARGET SDL3::SDL3-static)
endif()

if(NOT D3DRM_SDL3_LINK_TARGET AND NOT WIN32)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(SDL3_PC QUIET IMPORTED_TARGET sdl3)
        if(TARGET PkgConfig::SDL3_PC)
            set(D3DRM_SDL3_LINK_TARGET PkgConfig::SDL3_PC)
        endif()
    endif()
endif()

if(NOT D3DRM_SDL3_LINK_TARGET)
    if(NOT D3DRM_SDL3_FETCH_SDL3)
        message(FATAL_ERROR "SDL3 not found and D3DRM_SDL3_FETCH_SDL3=OFF")
    endif()
    include(FetchContent)
    # Minimal SDL3 subsystems for fast static build (video + gpu + surfaces)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
    set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
    set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    set(SDL_POWER OFF CACHE BOOL "" FORCE)
    set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
    set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
    set(SDL_DIALOG OFF CACHE BOOL "" FORCE)
    set(SDL_TRAY OFF CACHE BOOL "" FORCE)
    set(SDL_GPU ON CACHE BOOL "" FORCE)
    set(SDL_RENDER OFF CACHE BOOL "" FORCE)
    set(SDL_VIDEO ON CACHE BOOL "" FORCE)

    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        ${D3DRM_SDL3_GIT_TAG}
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(SDL3)
    set(D3DRM_SDL3_LINK_TARGET SDL3::SDL3-static)
endif()

message(STATUS "d3drm_sdl3: using SDL3 target ${D3DRM_SDL3_LINK_TARGET}")

# -----------------------------------------------------------------------------
# Core static library (shared between d3drm.dll and d3drm_sdl3_tests)
# -----------------------------------------------------------------------------
set(D3DRM_CORE_SOURCES
    src/d3drm_math.cpp
    src/d3drm_com.cpp
    src/d3drm_mesh.cpp
    src/d3drm_core.cpp
    src/d3drm_device.cpp
    src/xloader.cpp
    src/renderer_sw.cpp
    src/renderer_sdl3.cpp
    src/dllmain.cpp
)

add_library(d3drm_sdl3_core STATIC ${D3DRM_CORE_SOURCES})
target_include_directories(d3drm_sdl3_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(d3drm_sdl3_core PUBLIC ${D3DRM_SDL3_LINK_TARGET})

if(WIN32)
    target_compile_definitions(d3drm_sdl3_core PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(d3drm_sdl3_core PUBLIC gdi32 user32 ole32)
endif()

if(MSVC)
    target_compile_options(d3drm_sdl3_core PRIVATE /W3 /EHsc)
else()
    target_compile_options(d3drm_sdl3_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# -----------------------------------------------------------------------------
# Drop-in ABI-exact d3drm.dll / libd3drm.so
# -----------------------------------------------------------------------------
set(D3DRM_DLL_SOURCES src/dllmain.cpp)
if(WIN32)
    list(APPEND D3DRM_DLL_SOURCES d3drm.def)
endif()

add_library(d3drm SHARED
    src/d3drm_math.cpp
    src/d3drm_com.cpp
    src/d3drm_mesh.cpp
    src/d3drm_core.cpp
    src/d3drm_device.cpp
    src/xloader.cpp
    src/renderer_sw.cpp
    src/renderer_sdl3.cpp
    ${D3DRM_DLL_SOURCES}
)
target_include_directories(d3drm
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(d3drm PRIVATE ${D3DRM_SDL3_LINK_TARGET})
set_target_properties(d3drm PROPERTIES
    OUTPUT_NAME "d3drm"
    PREFIX ""
)
if(NOT WIN32)
    set_target_properties(d3drm PROPERTIES PREFIX "lib")
endif()

if(WIN32)
    target_compile_definitions(d3drm PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(d3drm PRIVATE gdi32 user32 ole32)
endif()

if(MSVC)
    target_compile_options(d3drm PRIVATE /W3 /EHsc)
else()
    target_compile_options(d3drm PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# -----------------------------------------------------------------------------
# Native & Windows Test Suite
# -----------------------------------------------------------------------------
if(D3DRM_SDL3_BUILD_TESTS)
    add_executable(d3drm_sdl3_tests tests/d3drm_sdl3_tests.cpp)
    target_include_directories(d3drm_sdl3_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(d3drm_sdl3_tests PRIVATE d3drm_sdl3_core)
    if(WIN32)
        target_compile_definitions(d3drm_sdl3_tests PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
            _CRT_SECURE_NO_WARNINGS
        )
    endif()
    if(MSVC)
        target_compile_options(d3drm_sdl3_tests PRIVATE /W3 /EHsc)
    else()
        target_compile_options(d3drm_sdl3_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()

    if(WIN32)
        set(_d3drm_probe_src "${CMAKE_CURRENT_SOURCE_DIR}/../d3drm_probe/main.cpp")
        if(EXISTS "${_d3drm_probe_src}")
            add_executable(d3drm_sdl3_probe "${_d3drm_probe_src}")
            target_compile_definitions(d3drm_sdl3_probe PRIVATE WIN32 _WINDOWS)
            target_link_libraries(d3drm_sdl3_probe PRIVATE ole32 uuid)
            add_dependencies(d3drm_sdl3_probe d3drm)
            add_custom_command(TARGET d3drm_sdl3_probe POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:d3drm>"
                    "$<TARGET_FILE_DIR:d3drm_sdl3_probe>/d3drm.dll"
            )
        endif()

        set(_ms_d3drm_inc "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/d3drm_legacy/x86/include_d3drm_only")
        if(EXISTS "${_ms_d3drm_inc}/d3drmwin.h")
            add_executable(d3drm_ms_header_abi_test tests/d3drm_ms_header_abi_test.cpp)
            target_include_directories(d3drm_ms_header_abi_test PRIVATE "${_ms_d3drm_inc}")
            target_link_libraries(d3drm_ms_header_abi_test PRIVATE d3drm ole32 uuid)
            add_custom_command(TARGET d3drm_ms_header_abi_test POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:d3drm>"
                    "$<TARGET_FILE_DIR:d3drm_ms_header_abi_test>/d3drm.dll"
            )
        endif()
    endif()
endif()
