# SPDX-License-Identifier: MIT
#
# Linker selection for Linux builds with GCC or Clang.
#
# TESSERA_LINKER:
#   auto     (default) mold if the toolchain can link with it, else lld, else the system linker
#   default  the compiler's own choice (GNU ld on most Linux hosts)
#   mold | lld   that linker; configure fails if it is not usable
#
# Why: link steps are a large share of an incremental build (about 1,700 executables in a full
# tree), and mold and lld are several times faster than GNU ld. Both resolve archives without the
# command-line order GNU ld needs, so a static-library cycle that only fails on GNU ld cannot reach
# CI unnoticed (docs/design/build-time-analysis.md, "Faster linker").
#
# Scope: Linux only. MSVC keeps link.exe, Apple targets keep the system linker, Android's NDK
# already links with lld, and Emscripten uses wasm-ld.
#
# Included before cmake/Sanitizers.cmake, so a lane that names its own linker there (the CFI lane
# needs lld for LTO) comes later on the link line and wins.

include_guard(GLOBAL)
include(CheckLinkerFlag)

set(TESSERA_LINKER "auto" CACHE STRING "Linker for Linux GCC/Clang builds: auto, default, mold or lld")
set_property(CACHE TESSERA_LINKER PROPERTY STRINGS auto default mold lld)

set(TESSERA_LINKER_IN_USE "default")

if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT EMSCRIPTEN
    AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(_tessera_linker_choices auto default mold lld)
    if (NOT TESSERA_LINKER IN_LIST _tessera_linker_choices)
        message(FATAL_ERROR "TESSERA_LINKER must be one of: auto, default, mold, lld (got '${TESSERA_LINKER}')")
    endif ()

    if (NOT TESSERA_LINKER STREQUAL "default")
        if (TESSERA_LINKER STREQUAL "auto")
            set(_tessera_linker_candidates mold lld)
        else ()
            set(_tessera_linker_candidates ${TESSERA_LINKER})
        endif ()
        foreach (_tessera_candidate IN LISTS _tessera_linker_candidates)
            check_linker_flag(CXX "-fuse-ld=${_tessera_candidate}" TESSERA_LINKER_HAS_${_tessera_candidate})
            if (TESSERA_LINKER_HAS_${_tessera_candidate})
                add_link_options("-fuse-ld=${_tessera_candidate}")
                set(TESSERA_LINKER_IN_USE "${_tessera_candidate}")
                break ()
            endif ()
        endforeach ()
        if (TESSERA_LINKER_IN_USE STREQUAL "default" AND NOT TESSERA_LINKER STREQUAL "auto")
            message(FATAL_ERROR "TESSERA_LINKER=${TESSERA_LINKER}: the toolchain cannot link with it "
                "(install it, or pass -DTESSERA_LINKER=default)")
        endif ()
    endif ()
endif ()

message(STATUS "Tessera: linker ${TESSERA_LINKER_IN_USE}")
