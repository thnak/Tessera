# SPDX-License-Identifier: MIT
#
# tessera_prebake_glyphs(<target> FONTS <file>... SIZES <css px>... TEXT_FILE <utf8 file>
#                        [NAMESPACE <ns>] [SCALES <factor>...] [GRAYSCALE_ONLY])
#
# Rasterizes the first screen's glyphs at build time (ADR-145 decision 1) and links them into
# <target> as `<ns>::glyph_page()` in `<target>_glyph_page.hpp`; pass it as
# `WindowOptions::glyph_page`. TEXT_FILE holds the text that screen draws, FONTS the app's font
# stack in load order. SCALES defaults to 1.0, 1.25, 1.5 and 2.0 are the other steps. A page
# carries grayscale and LCD coverage unless GRAYSCALE_ONLY. A cross-compile links an empty page,
# so glyphs rasterize at run time as without this call.

include_guard(GLOBAL)

function(tessera_prebake_glyphs target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "GRAYSCALE_ONLY" "TEXT_FILE;NAMESPACE" "FONTS;SIZES;SCALES")
    if (NOT TARGET ${target})
        message(FATAL_ERROR "tessera_prebake_glyphs: target '${target}' does not exist")
    endif()
    if (NOT ARG_FONTS OR NOT ARG_SIZES OR NOT ARG_TEXT_FILE OR ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "tessera_prebake_glyphs(${target}): FONTS, SIZES and TEXT_FILE are required")
    endif()
    if (NOT ARG_NAMESPACE)
        set(ARG_NAMESPACE "tessera::glyphs::${target}")
    endif()
    if (NOT ARG_SCALES)
        set(ARG_SCALES 1.0)
    endif()
    set(_dir "${CMAKE_CURRENT_BINARY_DIR}/tessera_glyphs_${target}")
    set(_header "${_dir}/${target}_glyph_page.hpp")
    set(_source "${_dir}/${target}_glyph_page.cpp")
    target_include_directories(${target} PRIVATE "${_dir}")
    target_sources(${target} PRIVATE "${_source}")

    if (CMAKE_CROSSCOMPILING)
        file(CONFIGURE OUTPUT "${_header}" CONTENT "#pragma once\n#include <cstdint>\n#include <span>\nnamespace ${ARG_NAMESPACE} {\n[[nodiscard]] std::span<const std::uint8_t> glyph_page() noexcept;\n}\n")
        file(CONFIGURE OUTPUT "${_source}" CONTENT "#include \"${target}_glyph_page.hpp\"\nnamespace ${ARG_NAMESPACE} {\nstd::span<const std::uint8_t> glyph_page() noexcept {\n    return {};\n}\n}\n")
        return()
    endif()
    if (TARGET tessera_glyph_bake)
        set(_tool tessera_glyph_bake)
    elseif (TARGET Tessera::glyph_bake)
        set(_tool Tessera::glyph_bake)
    else()
        message(FATAL_ERROR "tessera_prebake_glyphs(${target}): tessera_glyph_bake is not available")
    endif()

    set(_arguments --out "${_source}" --header "${_header}" --namespace "${ARG_NAMESPACE}")
    set(_inputs "")
    get_filename_component(_text "${ARG_TEXT_FILE}" ABSOLUTE)
    list(APPEND _arguments --text-file "${_text}")
    list(APPEND _inputs "${_text}")
    foreach(_font IN LISTS ARG_FONTS)
        get_filename_component(_path "${_font}" ABSOLUTE)
        list(APPEND _arguments --font "${_path}")
        list(APPEND _inputs "${_path}")
    endforeach()
    foreach(_size IN LISTS ARG_SIZES)
        list(APPEND _arguments --size "${_size}")
    endforeach()
    foreach(_scale IN LISTS ARG_SCALES)
        list(APPEND _arguments --scale "${_scale}")
    endforeach()
    if (ARG_GRAYSCALE_ONLY)
        list(APPEND _arguments --grayscale-only)
    endif()

    file(MAKE_DIRECTORY "${_dir}")
    add_custom_command(
        OUTPUT "${_header}" "${_source}"
        COMMAND ${_tool} ${_arguments}
        DEPENDS ${_tool} ${_inputs}
        COMMENT "Rasterizing ${target} glyph page"
        VERBATIM)
endfunction()
