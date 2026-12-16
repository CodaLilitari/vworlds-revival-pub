cmake_minimum_required(VERSION 3.20)
project(vwscript_js VERSION 1.0.0 LANGUAGES C CXX)

include(FetchContent)

option(VWSCRIPT_JS_BUILD_TESTS "Build vwscript_js unit and 35-file corpus tests" ON)

# Fetch quickjs-ng (MIT License) pinned to a release tag.
set(QJS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_WERROR OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_LIBC OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    quickjs_ng
    GIT_REPOSITORY https://github.com/quickjs-ng/quickjs.git
    GIT_TAG v0.18.0
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(quickjs_ng)

# Silence third-party QuickJS warnings on MSVC so VWorlds warning logs stay clean.
if(MSVC)
    if(TARGET qjs)
        target_compile_options(qjs PRIVATE /W0)
        target_compile_definitions(qjs PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    if(TARGET qjs-libc)
        target_compile_options(qjs-libc PRIVATE /W0)
        target_compile_definitions(qjs-libc PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
endif()

add_library(vwscript_js STATIC
    src/vbs_to_js.cpp
    src/qjs_runtime.cpp
)

target_compile_features(vwscript_js PUBLIC cxx_std_17)

target_include_directories(vwscript_js
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(vwscript_js
    PUBLIC
        qjs
)

if(WIN32)
    target_link_libraries(vwscript_js PUBLIC ole32 oleaut32 uuid)
endif()

if(MSVC)
    target_compile_options(vwscript_js PRIVATE /W3 /EHsc)
    target_compile_definitions(vwscript_js PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(vwscript_js PRIVATE -Wall -Wextra)
endif()

if(VWSCRIPT_JS_BUILD_TESTS)
    add_executable(vwscript_js_tests
        tests/vwscript_js_tests.cpp
    )
    target_link_libraries(vwscript_js_tests PRIVATE vwscript_js)
    if(MSVC)
        target_compile_options(vwscript_js_tests PRIVATE /W3 /EHsc)
        target_compile_definitions(vwscript_js_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(vwscript_js_tests PRIVATE -Wall -Wextra)
    endif()
endif()
