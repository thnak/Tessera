# SPDX-License-Identifier: MIT

# Deterministic build flags (reproducible binaries, ADR-009/ADR-012). Kept in a separate module so
# it applies to every target while the shared root CMakeLists.txt include line stays unchanged.
include("${CMAKE_CURRENT_LIST_DIR}/reproducible.cmake")

option(TESSERA_USE_COMPILER_CACHE "Use ccache/sccache when available" ON)
# Share one ccache across checkouts of this repository. ccache folds the absolute source path into a
# compile's hash, so two git worktrees (or two clones) never hit each other even for a byte-identical
# translation unit. `base_dir` makes ccache rewrite absolute paths under this checkout to relative
# before hashing, so a lane's object is a hit for the object the main checkout already built.
#
# OFF by default, for two reasons. It forces `__FILE__` to be a relative path, so a test that locates
# a fixture through `__FILE__` must find it another way (see tests/unit/spec_units_tests.cpp, which
# walks up from its working directory). And CI compile caches are per-job and restored per commit,
# so CI gains nothing from it. Turn it on locally when you drive several worktrees at once.
option(TESSERA_SHARE_COMPILER_CACHE_ACROSS_CHECKOUTS
       "Point ccache at this checkout's base_dir so git worktrees share cache entries" OFF)

if (TESSERA_USE_COMPILER_CACHE)
    find_program(TESSERA_COMPILER_CACHE NAMES sccache ccache)
endif()

# An explicit launcher from the user wins, unless it is one of the two tools this module would have
# chosen itself: then reconfiguring with the share option flipped on or off must take effect.
set(_tessera_owns_launcher FALSE)
if (NOT CMAKE_CXX_COMPILER_LAUNCHER)
    set(_tessera_owns_launcher TRUE)
elseif (CMAKE_CXX_COMPILER_LAUNCHER MATCHES "sccache$|ccache$")
    set(_tessera_owns_launcher TRUE)
endif()

if (TESSERA_COMPILER_CACHE AND _tessera_owns_launcher)
    set(_tessera_launcher_env "")
    if (TESSERA_SHARE_COMPILER_CACHE_ACROSS_CHECKOUTS AND TESSERA_COMPILER_CACHE MATCHES "ccache$")
        # Both `<root>/src/...` and `<root>/build/...` (the two -fdebug-prefix-map roots) collapse
        # to a path with no checkout name. The env var reaches every ccache invocation, including
        # the C launcher; a launcher list would have to carry an env assignment, whose quoting Ninja
        # renders differently per platform.
        list(APPEND _tessera_launcher_env "CCACHE_BASEDIR=${PROJECT_SOURCE_DIR}")
    endif()
    if (TESSERA_PRECOMPILE_STD_HEADERS AND TESSERA_COMPILER_CACHE MATCHES "ccache$")
        # ccache refuses to cache a compile that uses a PCH unless it may ignore the PCH defines and
        # the __TIME__ macros a PCH build embeds; without this every such compile is a miss
        # (docs/design/build-time-analysis.md, B2). A sloppiness the user already exported is kept.
        set(_tessera_sloppy "pch_defines,time_macros")
        if (DEFINED ENV{CCACHE_SLOPPINESS} AND NOT "$ENV{CCACHE_SLOPPINESS}" STREQUAL "")
            string(APPEND _tessera_sloppy ",$ENV{CCACHE_SLOPPINESS}")
        endif()
        list(APPEND _tessera_launcher_env "CCACHE_SLOPPINESS=${_tessera_sloppy}")
    endif()
    set(_tessera_c_launcher "${TESSERA_COMPILER_CACHE}")
    set(_tessera_cxx_launcher "${TESSERA_COMPILER_CACHE}")
    if (_tessera_launcher_env)
        set(_tessera_c_launcher "${CMAKE_COMMAND}" -E env ${_tessera_launcher_env} "${TESSERA_COMPILER_CACHE}")
        set(_tessera_cxx_launcher "${CMAKE_COMMAND}" -E env ${_tessera_launcher_env} "${TESSERA_COMPILER_CACHE}")
    endif()
    set(CMAKE_CXX_COMPILER_LAUNCHER
        "${_tessera_cxx_launcher}"
        CACHE STRING "C++ compiler launcher" FORCE)
    if (NOT CMAKE_C_COMPILER_LAUNCHER OR CMAKE_C_COMPILER_LAUNCHER MATCHES "sccache$|ccache$")
        # C sources (vendored libraries and friends) are compiled too; cache them the same way.
        set(CMAKE_C_COMPILER_LAUNCHER
            "${_tessera_c_launcher}"
            CACHE STRING "C compiler launcher" FORCE)
    endif()
    if (TESSERA_SHARE_COMPILER_CACHE_ACROSS_CHECKOUTS AND
        TESSERA_COMPILER_CACHE MATCHES "ccache$")
        message(STATUS "Tessera: sharing ccache across checkouts (base_dir=${PROJECT_SOURCE_DIR})")
    endif()
    message(STATUS "Tessera: using compiler cache: ${TESSERA_COMPILER_CACHE}")
elseif (TESSERA_USE_COMPILER_CACHE AND NOT TESSERA_COMPILER_CACHE)
    message(STATUS "Tessera: ccache/sccache not found; building without a compiler cache")
endif()
