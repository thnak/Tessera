# SPDX-License-Identifier: MIT

# Optional precompiled header of the common standard library set (build-time analysis, Phase B2,
# docs/design/build-time-analysis.md). OFF by default: it changes nothing until a target opts in with
# tessera_precompile_std_headers(), and the default build stays exactly what it was.
option(TESSERA_PRECOMPILE_STD_HEADERS
       "Precompile the common standard headers (cmake/tessera_std_pch.hpp) for the targets that opt in" OFF)

set(_tessera_std_pch_header "${CMAKE_CURRENT_LIST_DIR}/tessera_std_pch.hpp")

# ccache only caches a PCH-using compile when told to ignore the PCH defines and the __TIME__ macros
# that a PCH build embeds; without it every such compile is a miss.
if (TESSERA_PRECOMPILE_STD_HEADERS AND TESSERA_COMPILER_CACHE MATCHES "ccache$")
    message(STATUS
        "Tessera: precompiled std headers with ccache: set CCACHE_SLOPPINESS=pch_defines,time_macros "
        "(or sloppiness in ccache.conf), otherwise PCH compiles do not hit the cache")
endif()

# tessera_precompile_std_headers(<target> [REUSE_FROM <owner>])
#
# No-op unless TESSERA_PRECOMPILE_STD_HEADERS is ON. Without REUSE_FROM the target builds the PCH
# itself (about 1 s of CPU, which pays back from the second translation unit on: measured saving is
# about 0.5 s per translation unit). With REUSE_FROM <owner> it reuses the owner's PCH, but only when
# the two targets agree on the compile options and definitions set on the targets themselves (a PCH
# reused under different flags is an error on Clang and GCC and a silent miss on MSVC); otherwise it
# adds no PCH at all and says so at --log-level=VERBOSE, because a one-off PCH would cost more than a
# target with a few translation units saves. The header is wrapped in a C++-only generator
# expression, so a target that also has C sources keeps compiling them without it. CMake turns this
# into -include with a .gch (GCC), -include-pch (Clang) or /Yu /Fp (MSVC).
function(tessera_precompile_std_headers target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "REUSE_FROM" "")
    if (NOT TESSERA_PRECOMPILE_STD_HEADERS)
        return()
    endif()
    if (ARG_REUSE_FROM)
        get_target_property(_opts ${target} COMPILE_OPTIONS)
        get_target_property(_defs ${target} COMPILE_DEFINITIONS)
        get_target_property(_owner_opts ${ARG_REUSE_FROM} COMPILE_OPTIONS)
        get_target_property(_owner_defs ${ARG_REUSE_FROM} COMPILE_DEFINITIONS)
        # An unset property reads back as "<variable>-NOTFOUND", which differs per variable name.
        foreach (_prop _opts _defs _owner_opts _owner_defs)
            if (NOT ${_prop})
                set(${_prop} "")
            endif()
        endforeach()
        if ("${_opts}" STREQUAL "${_owner_opts}" AND "${_defs}" STREQUAL "${_owner_defs}")
            target_precompile_headers(${target} REUSE_FROM ${ARG_REUSE_FROM})
            return()
        endif()
        message(VERBOSE
            "Tessera: ${target} does not share compile flags with ${ARG_REUSE_FROM}; no PCH for it")
        return()
    endif()
    target_precompile_headers(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${_tessera_std_pch_header}>")
endfunction()
