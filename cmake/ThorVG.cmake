# SPDX-License-Identifier: MIT
#
# ThorVG vector rasterizer bring-up (decision D1, ADR-004).
#
# Upstream ThorVG v1.1.3 is meson-only: the pinned release archive contains no CMakeLists.txt
# anywhere, so FetchContent_MakeAvailable() only downloads and extracts it. This wrapper compiles
# the pinned source set directly with the smallest feature set the PathRasterizer seam needs (CPU
# engine, SVG/raw loaders, file I/O, partial render). An ExternalProject + meson build would add a
# build-time tool dependency without changing the produced artifact, so it is deliberately not
# used. The archive hash below is the reproducibility pin; re-pin both the URL and the hash
# together when the dependency is upgraded.

include(FetchContent)

# Writes `output` as `input` with `from` replaced by `to`; a pinned source without `from` is an error.
function(_tessera_thorvg_patch input output from to)
    file(READ "${input}" _text)
    string(REPLACE "\r\n" "\n" _text "${_text}")
    string(FIND "${_text}" "${from}" _at)
    if (_at EQUAL -1)
        message(FATAL_ERROR "ThorVG: ${input} no longer contains '${from}'; re-check cmake/ThorVG.cmake")
    endif()
    string(REPLACE "${from}" "${to}" _text "${_text}")
    file(CONFIGURE OUTPUT "${output}" CONTENT "@_text@" @ONLY)
endfunction()

function(tessera_add_thorvg)
    set(TESSERA_THORVG_VERSION "1.1.3")
    set(TESSERA_THORVG_URL
        "https://github.com/thorvg/thorvg/archive/refs/tags/v1.1.3.tar.gz")
    set(TESSERA_THORVG_SHA256
        "ba9957aeeadb4151d4486f11c638ae118c00210fa4906daa7b30143aa341e690")

    FetchContent_Declare(thorvg
        URL ${TESSERA_THORVG_URL}
        URL_HASH SHA256=${TESSERA_THORVG_SHA256}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

    # No CMakeLists.txt upstream: this populates the source tree and takes no other action.
    FetchContent_MakeAvailable(thorvg)

    if (NOT thorvg_SOURCE_DIR)
        message(FATAL_ERROR
            "ThorVG v${TESSERA_THORVG_VERSION} was not populated; check the pinned archive")
    endif()

    # Meson generates this header from its options. Keep exactly the features the seam uses; every
    # other THORVG_* feature stays undefined (and therefore off). ThorVG 1.1.3 exposes CPU, GL and
    # WebGPU engines only - there is no Vulkan engine, so V1 rasterizes on the CPU and uploads the
    # buffer through the Tessera RHI.
    set(_tvg_generated "${CMAKE_CURRENT_BINARY_DIR}/thorvg-generated")
    file(MAKE_DIRECTORY "${_tvg_generated}")
    file(WRITE "${_tvg_generated}/config.h"
"#define THORVG_VERSION_STRING \"1.1.3\"
#define THORVG_CPU_ENGINE_SUPPORT 1
#define THORVG_SVG_LOADER_SUPPORT 1
#define THORVG_PARTIAL_RENDER_SUPPORT 1
#define THORVG_FILE_IO_SUPPORT 1
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#endif
")

    # Pinned tree, so a plain glob is deterministic. src/renderer/gpu_engine holds the GL and
    # WebGPU backends, which this build does not enable.
    file(GLOB_RECURSE _tvg_common "${thorvg_SOURCE_DIR}/src/common/*.cpp")
    file(GLOB_RECURSE _tvg_renderer "${thorvg_SOURCE_DIR}/src/renderer/*.cpp")
    list(FILTER _tvg_renderer EXCLUDE REGEX "/gpu_engine/")
    file(GLOB_RECURSE _tvg_svg "${thorvg_SOURCE_DIR}/src/loaders/svg/*.cpp")
    file(GLOB_RECURSE _tvg_raw "${thorvg_SOURCE_DIR}/src/loaders/raw/*.cpp")

    # ThorVG replaces the global operator new/delete with tvg::malloc/tvg::free
    # (src/renderer/tvgInitializer.cpp). That is hostile to the sanitizer lanes in two independent
    # ways, and neither is a Tessera defect:
    #   - TSan defines the same four symbols in its runtime, so every target that pulls this archive
    #     in fails to link with "multiple definition of operator new".
    #   - ASan pairs the malloc'd block with the *sized* operator delete, which ThorVG does not
    #     override, and aborts with "alloc-dealloc-mismatch (malloc vs operator delete)".
    # Neither can be suppressed without hiding real findings, so a sanitizer build compiles a copy of
    # that one file with the override removed. The declarations in tvgCommon.h stay: with no
    # definition the standard allocator is used, which is what every other dependency does.
    # Apple needs the same: a program with its own counting operator new (chart_scale_probe) cannot
    # link this override there, because ld64 has no --allow-multiple-definition.
    if (TESSERA_SANITIZER_LIST OR APPLE)
        set(_tvg_initializer "${thorvg_SOURCE_DIR}/src/renderer/tvgInitializer.cpp")
        file(READ "${_tvg_initializer}" _tvg_initializer_text)
        string(REGEX REPLACE
            "void\\* operator new\\(std::size_t size\\)[^}]*\\}[ \t\r\n]*void operator delete\\(void\\* ptr\\) noexcept[^}]*\\}[ \t\r\n]*void\\* operator new\\[\\]\\(std::size_t size\\)[^}]*\\}[ \t\r\n]*void operator delete\\[\\]\\(void\\* ptr\\) noexcept[^}]*\\}"
            "// Global operator new/delete override removed for the sanitizer lanes; see\n// cmake/ThorVG.cmake."
            _tvg_initializer_patched "${_tvg_initializer_text}")
        if (_tvg_initializer_patched STREQUAL _tvg_initializer_text)
            message(FATAL_ERROR
                "ThorVG v${TESSERA_THORVG_VERSION}: the global operator new/delete override in "
                "src/renderer/tvgInitializer.cpp was not found, so the sanitizer lanes cannot "
                "remove it. Re-check the patch in cmake/ThorVG.cmake against the pinned source.")
        endif()
        set(_tvg_patched_dir "${CMAKE_CURRENT_BINARY_DIR}/thorvg-sanitizer")
        file(MAKE_DIRECTORY "${_tvg_patched_dir}")
        file(WRITE "${_tvg_patched_dir}/tvgInitializer.cpp" "${_tvg_initializer_patched}")
        list(REMOVE_ITEM _tvg_renderer "${_tvg_initializer}")
        list(APPEND _tvg_renderer "${_tvg_patched_dir}/tvgInitializer.cpp")
        message(STATUS
            "ThorVG: global operator new/delete override removed for the sanitizer build")
    endif()

    # The Lottie loader (ADR-154, issue #1323) is a separate archive, so an application that shows no
    # Lottie links none of it. ThorVG's loader registry names every loader it was compiled with, which
    # would pull the Lottie one into every ThorVG application; the one case is replaced by a factory
    # pointer that only tessera_thorvg_lottie sets. A second patch removes the loader's one route to
    # the filesystem: an image asset that names an external path is left empty.
    set(_tvg_lottie_dir "${CMAKE_CURRENT_BINARY_DIR}/thorvg-lottie")
    file(MAKE_DIRECTORY "${_tvg_lottie_dir}")

    set(_tvg_loader_mgr "${thorvg_SOURCE_DIR}/src/renderer/tvgLoaderMgr.cpp")
    _tessera_thorvg_patch("${_tvg_loader_mgr}" "${_tvg_lottie_dir}/tvgLoaderMgr.cpp"
        "#ifdef THORVG_LOTTIE_LOADER_SUPPORT\n        case FileType::Lot: return new LottieLoader;\n#endif"
        "        case FileType::Lot: return tessera_tvg_lottie_factory ? tessera_tvg_lottie_factory() : nullptr;")
    _tessera_thorvg_patch("${_tvg_lottie_dir}/tvgLoaderMgr.cpp" "${_tvg_lottie_dir}/tvgLoaderMgr.cpp"
        "static tvg::Loader* _find(FileType type)"
        "tvg::Loader* (*tessera_tvg_lottie_factory)() = nullptr;\n\nstatic tvg::Loader* _find(FileType type)")
    list(REMOVE_ITEM _tvg_renderer "${_tvg_loader_mgr}")
    list(APPEND _tvg_renderer "${_tvg_lottie_dir}/tvgLoaderMgr.cpp")

    add_library(tessera_thorvg STATIC
        ${_tvg_common}
        ${_tvg_renderer}
        ${_tvg_svg}
        ${_tvg_raw})

    target_include_directories(tessera_thorvg PUBLIC
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/inc>
        $<BUILD_INTERFACE:${_tvg_generated}>
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/src/common>
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/src/renderer>
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/src/renderer/cpu_engine>
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/src/loaders/raw>
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/src/loaders/svg>)

    # TVG_STATIC selects the non-DLL import/export path in <thorvg.h>; static linking is a project
    # requirement (ADR-012).
    target_compile_definitions(tessera_thorvg PUBLIC TVG_STATIC)
    if (WIN32)
        target_compile_definitions(tessera_thorvg PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
    endif()

    # ThorVG is C++14-era code; build it as C++17 like upstream's meson default rather than with
    # the project's C++23 baseline.
    set_target_properties(tessera_thorvg PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)

    # Third-party sources are not held to this project's warning policy; Tessera code keeps
    # -Werror.
    if (MSVC)
        tessera_vendored_quiet(tessera_thorvg)
    else()
        target_compile_options(tessera_thorvg PRIVATE -w)
    endif()

    file(GLOB _tvg_lottie "${thorvg_SOURCE_DIR}/src/loaders/lottie/*.cpp")
    set(_tvg_lottie_model "${thorvg_SOURCE_DIR}/src/loaders/lottie/tvgLottieModel.cpp")
    list(REMOVE_ITEM _tvg_lottie "${_tvg_lottie_model}")
    _tessera_thorvg_patch("${_tvg_lottie_model}" "${_tvg_lottie_dir}/tvgLottieModel.cpp"
        "picture->load(asset.path);" "Result::NonSupport; // no filesystem access (ADR-154)")
    file(CONFIGURE OUTPUT "${_tvg_lottie_dir}/tessera_tvg_lottie_register.cpp" CONTENT [=[
#include "tvgLottieLoader.h"

extern tvg::Loader* (*tessera_tvg_lottie_factory)();

void tessera_tvg_register_lottie() {
    tessera_tvg_lottie_factory = []() -> tvg::Loader* { return new LottieLoader; };
}
]=] @ONLY)
    add_library(tessera_thorvg_lottie STATIC
        ${_tvg_lottie}
        "${_tvg_lottie_dir}/tvgLottieModel.cpp"
        "${_tvg_lottie_dir}/tessera_tvg_lottie_register.cpp")
    # Lottie Expressions (JerryScript) stay off: no script engine in a shipped app (ADR-024).
    target_include_directories(tessera_thorvg_lottie PUBLIC
        $<BUILD_INTERFACE:${thorvg_SOURCE_DIR}/src/loaders/lottie>)
    target_link_libraries(tessera_thorvg_lottie PUBLIC tessera_thorvg)
    set_target_properties(tessera_thorvg_lottie PROPERTIES
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if (WIN32)
        target_compile_definitions(tessera_thorvg_lottie PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
    endif()
    if (MSVC)
        tessera_vendored_quiet(tessera_thorvg_lottie)
    else()
        target_compile_options(tessera_thorvg_lottie PRIVATE -w)
    endif()

    get_target_property(_tvg_source_count tessera_thorvg SOURCES)
    list(LENGTH _tvg_source_count _tvg_source_count)
    message(STATUS
        "ThorVG v${TESSERA_THORVG_VERSION} (meson-only upstream, CMake wrapper): "
        "${_tvg_source_count} sources, CPU engine")
endfunction()
