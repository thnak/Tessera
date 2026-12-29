#SPDX - License - Identifier : MIT

# cgltf (v1.15, commit 360db1a95480fe102ae9c69b27c5d101167ff5ba, SHA-256
# e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec) parses glTF 2.0 for the 3D viewer
# (ADR-099, docs/design/viewer3d.md section 2). Vendored single header, one implementation TU like
# stb_image: no transitive dependency. Tessera code never includes this header in a public header;
# only the viewer loader's .cpp files do. Option-gated so a build without the viewer (for example the
# Wasm designer preview until its size budget is re-measured in slice 7) links none of it.
option(TESSERA_ENABLE_VIEWER3D "Build the glTF 3D viewer loader with the vendored cgltf parser" ON)

add_library(tessera_stb STATIC
    stb_impl/stb_image_impl.cpp
    stb_impl/stb_image_write_impl.cpp)

target_include_directories(tessera_stb PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/stb>)

if (MSVC)
    target_compile_definitions(tessera_stb PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(tessera_stb PRIVATE -w)
endif()

if (TESSERA_ENABLE_VIEWER3D)
    add_library(tessera_cgltf STATIC cgltf_impl/cgltf_impl.cpp)

    target_include_directories(tessera_cgltf PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/cgltf>)

    if (MSVC)
        tessera_vendored_quiet(tessera_cgltf)
    else()
        target_compile_options(tessera_cgltf PRIVATE -w)
        # UBSan alignment inside cgltf's type-punned component loaders is third-party, not
        # Tessera: the justified ignorelist entry lives in cmake/ubsan_ignorelist.txt
        # (issue #1891). Only this vendored target sees the list.
        if (TESSERA_SANITIZER_HAS_UNDEFINED GREATER -1)
            target_compile_options(tessera_cgltf PRIVATE
                -fsanitize-ignorelist=${PROJECT_SOURCE_DIR}/cmake/ubsan_ignorelist.txt)
        endif()
    endif()
endif()

# Monocypher gives the updater Ed25519 (docs/specs/updates-and-distribution-v1.md section 5):
# two small C files, no build system of its own is used. Used under BSD-2-Clause.
include(FetchContent)
FetchContent_Declare(
    monocypher
    URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz
    URL_HASH SHA256=bc1ca30b1b2654e4e7daf2492c0d204200e55137f23fda6b7142fd7d523bd6b4
    SOURCE_SUBDIR tessera_not_a_subdirectory
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(monocypher)
add_library(tessera_monocypher STATIC
    ${monocypher_SOURCE_DIR}/src/monocypher.c
    ${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c)
target_include_directories(tessera_monocypher SYSTEM PUBLIC
    $<BUILD_INTERFACE:${monocypher_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${monocypher_SOURCE_DIR}/src/optional>)
set_target_properties(tessera_monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON)
if (MSVC)
    tessera_vendored_quiet(tessera_monocypher)
else()
    target_compile_options(tessera_monocypher PRIVATE -w)
endif()

# Project Nayuki's QR Code generator (MIT), one C++ file, encodes the library's QRCode symbols.
include(FetchContent)
FetchContent_Declare(
    qrcodegen
    URL https://github.com/nayuki/QR-Code-generator/archive/refs/tags/v1.8.0.tar.gz
    URL_HASH SHA256=2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60
    SOURCE_SUBDIR tessera_not_a_subdirectory
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(qrcodegen)
add_library(tessera_qrcodegen STATIC ${qrcodegen_SOURCE_DIR}/cpp/qrcodegen.cpp)
target_include_directories(tessera_qrcodegen SYSTEM PUBLIC
    $<BUILD_INTERFACE:${qrcodegen_SOURCE_DIR}/cpp>)
set_target_properties(tessera_qrcodegen PROPERTIES POSITION_INDEPENDENT_CODE ON)
if (MSVC)
    tessera_vendored_quiet(tessera_qrcodegen)
else()
    target_compile_options(tessera_qrcodegen PRIVATE -w)
endif()

# FreeType backs font loading and glyph metrics in the text stack (ADR-006). The source tree is
# large, so it is pinned by archive hash and fetched at configure time instead of vendored; the
# image codecs are not needed inside a UI framework and stay disabled.
include(FetchContent)

set(FT_DISABLE_ZLIB TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI TRUE CACHE BOOL "" FORCE)

FetchContent_Declare(
    freetype
    URL https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.tar.gz
    URL_HASH SHA256=bc5c898e4756d373e0d991bab053036c5eb2aa7c0d5c67e8662ddc6da40c4103
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

FetchContent_MakeAvailable(freetype)

# Third-party sources are not held to this project's warning policy.
if (TARGET freetype)
    if (MSVC)
        tessera_vendored_quiet(freetype)
    else()
        target_compile_options(freetype PRIVATE -w)
    endif()

    # Stable module-facing name; Tessera code never includes FreeType headers.
    add_library(tessera_freetype INTERFACE)
    target_link_libraries(tessera_freetype INTERFACE freetype)
endif()

# libjpeg-turbo gives JPEG a scaled decode (1/2, 1/4, 1/8 in the IDCT), so a thumbnail of a large
# photo never allocates the full raster (issue #14). Upstream refuses add_subdirectory(), so the
# archive is fetched without adding it and the plain-C library is built here: no SIMD (no assembler
# on any CI platform, identical output everywhere), no TurboJPEG API, no tools. 12- and 16-bit
# object sets are required by the library's precision-generic entry points, as upstream does.
FetchContent_Declare(
    libjpeg_turbo
    URL https://github.com/libjpeg-turbo/libjpeg-turbo/archive/refs/tags/3.0.4.tar.gz
    URL_HASH SHA256=0270f9496ad6d69e743f1e7b9e3e9398f5b4d606b6a47744df4b73df50f62e38
    SOURCE_SUBDIR tessera_not_a_subdirectory
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(libjpeg_turbo)

set(LJT ${libjpeg_turbo_SOURCE_DIR})
set(LJT_GEN ${CMAKE_CURRENT_BINARY_DIR}/libjpeg_turbo_config)
set(JPEG_LIB_VERSION 62)
set(VERSION 3.0.4)
set(LIBJPEG_TURBO_VERSION_NUMBER 3000004)
set(BUILD "tessera")
set(HIDDEN "")
set(SIZE_T ${CMAKE_SIZEOF_VOID_P})
if (MSVC)
    set(INLINE "__forceinline")
    set(THREAD_LOCAL "__declspec(thread)")
else()
    set(INLINE "inline __attribute__((always_inline))")
    set(THREAD_LOCAL "__thread")
endif()
set(D_ARITH_CODING_SUPPORTED 1)
configure_file(${LJT}/jconfig.h.in ${LJT_GEN}/jconfig.h)
configure_file(${LJT}/jconfigint.h.in ${LJT_GEN}/jconfigint.h)
configure_file(${LJT}/jversion.h.in ${LJT_GEN}/jversion.h)

set(LJT16_SOURCES jcapistd.c jccolor.c jcdiffct.c jclossls.c jcmainct.c jcprepct.c jcsample.c
    jdapistd.c jdcolor.c jddiffct.c jdlossls.c jdmainct.c jdpostct.c jdsample.c jutils.c)
set(LJT12_SOURCES ${LJT16_SOURCES} jccoefct.c jcdctmgr.c jdcoefct.c jddctmgr.c jdmerge.c
    jfdctfst.c jfdctint.c jidctflt.c jidctfst.c jidctint.c jidctred.c jquant1.c jquant2.c)
set(LJT_SOURCES ${LJT12_SOURCES} jcapimin.c jchuff.c jcicc.c jcinit.c jclhuff.c jcmarker.c
    jcmaster.c jcomapi.c jcparam.c jcphuff.c jctrans.c jdapimin.c jdatadst.c jdatasrc.c
    jdhuff.c jdicc.c jdinput.c jdlhuff.c jdmarker.c jdmaster.c jdphuff.c jdtrans.c jerror.c
    jfdctflt.c jmemmgr.c jmemnobs.c jpeg_nbits.c jaricom.c jdarith.c)

function(tessera_ljt_sources out)
    set(list "")
    foreach (name ${ARGN})
        list(APPEND list ${LJT}/${name})
    endforeach()
    set(${out} ${list} PARENT_SCOPE)
endfunction()

tessera_ljt_sources(LJT16_PATHS ${LJT16_SOURCES})
tessera_ljt_sources(LJT12_PATHS ${LJT12_SOURCES})
tessera_ljt_sources(LJT_PATHS ${LJT_SOURCES})

add_library(tessera_jpeg12 OBJECT ${LJT12_PATHS})
target_compile_definitions(tessera_jpeg12 PRIVATE BITS_IN_JSAMPLE=12)
add_library(tessera_jpeg16 OBJECT ${LJT16_PATHS})
target_compile_definitions(tessera_jpeg16 PRIVATE BITS_IN_JSAMPLE=16)
add_library(tessera_jpeg STATIC ${LJT_PATHS} $<TARGET_OBJECTS:tessera_jpeg12>
    $<TARGET_OBJECTS:tessera_jpeg16>)
foreach (jpeg_target tessera_jpeg12 tessera_jpeg16 tessera_jpeg)
    # Generated config first so it wins over any installed libjpeg header.
    target_include_directories(${jpeg_target} PRIVATE ${LJT_GEN} ${LJT})
    set_target_properties(${jpeg_target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if (MSVC)
        tessera_vendored_quiet(${jpeg_target})
        target_compile_definitions(${jpeg_target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${jpeg_target} PRIVATE -w)
    endif()
endforeach()
target_include_directories(tessera_jpeg SYSTEM PUBLIC
    $<BUILD_INTERFACE:${LJT_GEN}>
    $<BUILD_INTERFACE:${LJT}>)

# libwebp decodes WebP, including its own scaled decode, so a thumbnail never holds the full raster
# (issue #14). Upstream supports add_subdirectory(); the mux and every tool are off. SIMD stays on
# (turning it off makes upstream pass -mno-sse2, which breaks x86-64 builds): the decoder's SIMD
# paths are written to be bit-exact with its C code, which the cross-platform tests rely on.
set(WEBP_BUILD_ANIM_UTILS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_CWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_DWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_GIF2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_IMG2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_VWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPINFO OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_LIBWEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_ENABLE_SWAP_16BIT_CSP OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    libwebp
    URL https://github.com/webmproject/libwebp/archive/refs/tags/v1.4.0.tar.gz
    URL_HASH SHA256=12af50c45530f0a292d39a88d952637e43fb2d4ab1883c44ae729840f7273381
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(libwebp)

# Third-party sources are not held to this project's warning policy. libwebp splits itself into
# several internal targets (webpdecode, webpdsp, webputils, ...), so every target its directory
# defines is covered instead of a hand-kept list.
get_property(webp_targets DIRECTORY ${libwebp_SOURCE_DIR} PROPERTY BUILDSYSTEM_TARGETS)
foreach (webp_target IN LISTS webp_targets)
    get_target_property(webp_type ${webp_target} TYPE)
    if (webp_type STREQUAL "INTERFACE_LIBRARY")
        continue()
    endif()
    if (MSVC)
        tessera_vendored_quiet(${webp_target})
    else()
        target_compile_options(${webp_target} PRIVATE -w)
    endif()
endforeach()

add_library(tessera_webp INTERFACE)
target_link_libraries(tessera_webp INTERFACE webpdemux webp)
target_include_directories(tessera_webp SYSTEM INTERFACE
    $<BUILD_INTERFACE:${libwebp_SOURCE_DIR}/src>)

# HarfBuzz turns text runs into glyph ids/positions. It parses the same pinned font bytes as
# FreeType, so the FreeType integration and the platform shapers stay out of the build.
set(HB_BUILD_UTILS OFF CACHE BOOL "" FORCE)
set(HB_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(HB_BUILD_SUBSET OFF CACHE BOOL "" FORCE)
set(HB_HAVE_FREETYPE OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GLIB OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GOBJECT OFF CACHE BOOL "" FORCE)
set(HB_HAVE_ICU OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GRAPHITE2 OFF CACHE BOOL "" FORCE)
set(HB_HAVE_CORETEXT OFF CACHE BOOL "" FORCE)
set(HB_HAVE_DIRECTWRITE OFF CACHE BOOL "" FORCE)
set(HB_HAVE_UNISCRIBE OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GDI OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    harfbuzz
    URL https://github.com/harfbuzz/harfbuzz/archive/refs/tags/10.2.0.tar.gz
    URL_HASH SHA256=11749926914fd488e08e744538f19329332487a6243eec39ef3c63efa154a578
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

FetchContent_MakeAvailable(harfbuzz)

if (TARGET harfbuzz)
    if (MSVC)
        tessera_vendored_quiet(harfbuzz)
    else()
        target_compile_options(harfbuzz PRIVATE -w)
    endif()
    # harfbuzz.cc adds -fno-exceptions/-fno-rtti/-std=c++11 at source level, which the shared std
    # PCH grouping cannot see; Clang rejects a PCH built with exceptions under -fno-exceptions
    # ("exception handling was enabled in precompiled file ... but is currently disabled"). One
    # giant third-party TU gains little from a PCH anyway.
    set_property(TARGET harfbuzz PROPERTY TESSERA_NO_STD_PCH TRUE)

    add_library(tessera_harfbuzz INTERFACE)
    target_link_libraries(tessera_harfbuzz INTERFACE harfbuzz)
endif()

# SheenBidi resolves Unicode bidirectional embedding levels and per-line visual runs (Apache-2.0,
# pure C, upstream CMake, no meson). Pinned by archive hash; unity build keeps it a single object
# and disables its own non-unity test suite, so it is a small static dependency.
set(SB_CONFIG_UNITY ON CACHE BOOL "" FORCE)
set(SB_CONFIG_EXPERIMENTAL_TEXT_API OFF CACHE BOOL "" FORCE)
set(BUILD_GENERATOR OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    sheenbidi
    URL https://github.com/Tehreer/SheenBidi/archive/refs/tags/v3.0.0.tar.gz
    URL_HASH SHA256=86c56014034739ba39a24c23eb00323b0bf6f737354f665786015fca842af786
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(sheenbidi)

if (TARGET SheenBidi)
    if (MSVC)
        tessera_vendored_quiet(SheenBidi)
    else()
        target_compile_options(SheenBidi PRIVATE -w)
    endif()

    add_library(tessera_sheenbidi INTERFACE)
    target_link_libraries(tessera_sheenbidi INTERFACE SheenBidi)
endif()

# ThorVG rasterizes vector paths behind the PathRasterizer seam (ADR-004, decision D1). It is
# opt-in because it is the largest optional dependency; the default build is unchanged when the
# option is OFF. Upstream is meson-only, so cmake/ThorVG.cmake builds the pinned sources.
if (TESSERA_ENABLE_THORVG)
    include(${PROJECT_SOURCE_DIR}/cmake/ThorVG.cmake)
    tessera_add_thorvg()
endif()

# ICU (static build with reduced data, docs/design/icu-data.md). The whole dependency - static
# common/i18n libraries, the trimmed and linked data blob, and the locale manifest - is built by
# third_party/icu/CMakeLists.txt and is opt-in: OFF keeps the default build, the presets, and CI
# unchanged. Move the option block below to the root options block when ICU becomes mandatory.
option(TESSERA_ICU_REDUCED_DATA
    "Build static ICU with the reduced data blob and the documented locale list" OFF)
set(TESSERA_ICU_TOOLS_DIR "" CACHE PATH
    "Pinned ICU bin directory containing icupkg and genccode")
set(TESSERA_ICU_FULL_DATA "" CACHE FILEPATH
    "Full upstream ICU data package to trim, icudt<version><type>.dat")
set(TESSERA_ICU_SOURCE_DIR "" CACHE PATH
    "Pre-fetched ICU source tree (empty fetches the pinned release archive)")

if (TESSERA_ICU_REDUCED_DATA)
    add_subdirectory(icu)
endif()
