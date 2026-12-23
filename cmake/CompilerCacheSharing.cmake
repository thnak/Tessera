# SPDX-License-Identifier: MIT

# Whether this configure wants one compiler cache shared by several checkouts (issue #1583). Included
# before the precompiled-header modules, because their default depends on the answer.
#
# A precompiled header records its checkout's absolute paths, so its bytes differ per checkout, and
# ccache hashes them into every compile that uses it: with a PCH a second checkout hits about 3% of
# the objects the first one built, without it about 100% (docs/guides/code-style.md,
# build-cache item 5). So when sharing is wanted, the TESSERA_PRECOMPILE_* options default to OFF. A -D on the command
# line or a value already in the build directory's cache wins, as with any option().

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

# Sharing is wanted when the option above asks for it, or when ccache is already configured (config
# file or CCACHE_BASEDIR) with a base_dir that covers this checkout.
set(TESSERA_PCH_OFF_FOR_SHARED_CACHE FALSE)
set(_tessera_cache "${TESSERA_COMPILER_CACHE}")
if (CMAKE_CXX_COMPILER_LAUNCHER)
    list(GET CMAKE_CXX_COMPILER_LAUNCHER -1 _tessera_cache)
endif()
cmake_path(GET _tessera_cache STEM _tessera_cache_name)
# Visual Studio generators ignore compiler launchers, so nothing is shared there.
if (TESSERA_USE_COMPILER_CACHE AND _tessera_cache_name STREQUAL "ccache" AND
    NOT CMAKE_GENERATOR MATCHES "Visual Studio")
    if (TESSERA_SHARE_COMPILER_CACHE_ACROSS_CHECKOUTS)
        set(TESSERA_PCH_OFF_FOR_SHARED_CACHE TRUE)
    else()
        execute_process(COMMAND "${_tessera_cache}" --get-config base_dir
                        OUTPUT_VARIABLE _tessera_base_dir OUTPUT_STRIP_TRAILING_WHITESPACE
                        ERROR_QUIET RESULT_VARIABLE _tessera_base_result)
        if (_tessera_base_result EQUAL 0 AND NOT _tessera_base_dir STREQUAL "")
            cmake_path(IS_PREFIX _tessera_base_dir "${PROJECT_SOURCE_DIR}" NORMALIZE _tessera_covers)
            if (_tessera_covers)
                set(TESSERA_PCH_OFF_FOR_SHARED_CACHE TRUE)
            endif()
        endif()
    endif()
endif()
if (TESSERA_PCH_OFF_FOR_SHARED_CACHE)
    message(STATUS
        "Tessera: ccache is shared across checkouts, so precompiled headers default to OFF; "
        "-DTESSERA_PRECOMPILE_STD_HEADERS=ON and -DTESSERA_PRECOMPILE_COMPONENT_HEADERS=ON keep them")
endif()
unset(_tessera_cache)
unset(_tessera_cache_name)
