# SPDX-License-Identifier: MIT

# Precompiled header of the common standard library set (build-time analysis, Phase B2,
# docs/design/build-time-analysis.md). One PCH is built per distinct set of compile flags and shared by
# every target of that set; the root CMakeLists.txt calls tessera_apply_std_precompiled_headers() after
# the last add_subdirectory(), so adding a target needs no line here. With the option OFF nothing in
# this file changes the build.
option(TESSERA_PRECOMPILE_STD_HEADERS
       "Precompile the common standard headers (cmake/tessera_std_pch.hpp) once per flag set and share it across the targets" OFF)

set(_tessera_std_pch_header "${CMAKE_CURRENT_LIST_DIR}/tessera_std_pch.hpp")
set(_tessera_std_pch_stub "${CMAKE_CURRENT_LIST_DIR}/tessera_std_pch.cpp")

# tessera_precompile_std_headers(<target> [REUSE_FROM <owner>])
#
# Manual opt-in for a target the automatic pass cannot see (an out-of-tree project that includes
# Tessera). No-op unless TESSERA_PRECOMPILE_STD_HEADERS is ON. Without REUSE_FROM the target builds
# the PCH itself (about 1 s of CPU, paid back from the second translation unit). With REUSE_FROM it
# reuses the owner's PCH, but only when both agree on the compile options and definitions set on the
# targets themselves (a PCH reused under different flags is an error on Clang and GCC and a silent
# miss on MSVC). The header is wrapped in a C++-only generator expression so C sources keep compiling
# without it.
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

# Every target below `dir`, depth first.
function(_tessera_pch_collect_targets dir out_var)
    get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach (_sub IN LISTS _subdirs)
        _tessera_pch_collect_targets("${_sub}" _sub_targets)
        list(APPEND _targets ${_sub_targets})
    endforeach()
    set(${out_var} "${_targets}" PARENT_SCOPE)
endfunction()

# GCC and Clang accept a PCH under extra -D definitions as long as the PCH does not use them, and a
# standard-library-only PCH uses none of the project macros (paths, feature toggles). Only the macros
# the standard library itself reads can change it: leading underscore (_GLIBCXX_*, _LIBCPP_*,
# _FORTIFY_SOURCE, _WIN32_WINNT), NDEBUG, and the Windows header toggles. MSVC rejects a PCH under
# differing /D options, so there every definition counts.
function(_tessera_pch_relevant_defs out_var)
    if (MSVC)
        set(${out_var} "${ARGN}" PARENT_SCOPE)
        return()
    endif()
    set(_keep "")
    foreach (_d IN LISTS ARGN)
        if (_d MATCHES "^(_|NDEBUG|NOMINMAX|UNICODE|WIN32|STRICT|\\$<)")
            list(APPEND _keep "${_d}")
        endif()
    endforeach()
    set(${out_var} "${_keep}" PARENT_SCOPE)
endfunction()

# The compile-flag identity of a target: everything that must match for one PCH to be valid in
# another target, including what it inherits through target_link_libraries().
function(_tessera_pch_flag_key target out_var out_opts out_defs)
    set(_opts "")
    set(_defs "")
    set(_key "")
    foreach (_p COMPILE_FLAGS CXX_STANDARD CXX_EXTENSIONS
                POSITION_INDEPENDENT_CODE INTERPROCEDURAL_OPTIMIZATION CXX_VISIBILITY_PRESET
                VISIBILITY_INLINES_HIDDEN MSVC_RUNTIME_LIBRARY MSVC_DEBUG_INFORMATION_FORMAT)
        get_target_property(_v ${target} ${_p})
        if (_v)
            string(APPEND _key "|${_p}=${_v}")
        endif()
    endforeach()
    get_target_property(_type ${target} TYPE)
    if (_type STREQUAL "SHARED_LIBRARY" OR _type STREQUAL "MODULE_LIBRARY")
        string(APPEND _key "|pic-by-type")
    endif()
    get_target_property(_o ${target} COMPILE_OPTIONS)
    get_target_property(_d ${target} COMPILE_DEFINITIONS)
    if (_o)
        list(APPEND _opts ${_o})
    endif()
    if (_d)
        list(APPEND _defs ${_d})
    endif()
    # Usage requirements that arrive through the link line.
    get_target_property(_seed ${target} LINK_LIBRARIES)
    set(_todo ${_seed})
    set(_seen "")
    while (_todo)
        list(POP_FRONT _todo _dep)
        if (NOT _dep OR NOT TARGET "${_dep}" OR _dep IN_LIST _seen)
            continue()
        endif()
        list(APPEND _seen "${_dep}")
        # Language-standard features are not part of the identity: CXX_STANDARD is set for the whole tree.
        foreach (_p INTERFACE_COMPILE_OPTIONS INTERFACE_COMPILE_DEFINITIONS)
            get_target_property(_v ${_dep} ${_p})
            if (_v)
                if (_p STREQUAL "INTERFACE_COMPILE_DEFINITIONS")
                    list(APPEND _defs ${_v})
                else()
                    list(APPEND _opts ${_v})
                endif()
            endif()
        endforeach()
        get_target_property(_next ${_dep} INTERFACE_LINK_LIBRARIES)
        if (_next)
            list(APPEND _todo ${_next})
        endif()
    endwhile()
    _tessera_pch_relevant_defs(_defs ${_defs})
    list(REMOVE_DUPLICATES _opts)
    list(REMOVE_DUPLICATES _defs)
    string(APPEND _key "|opts=${_opts}|defs=${_defs}")
    string(MD5 _hash "${_key}")
    set(${out_var} "${_hash}" PARENT_SCOPE)
    set(${out_opts} "${_opts}" PARENT_SCOPE)
    set(${out_defs} "${_defs}" PARENT_SCOPE)
endfunction()

# tessera_apply_std_precompiled_headers()
#
# Call once, at the end of the root CMakeLists.txt. Groups every first-party C++ target by compile-flag
# identity, builds one PCH per group in a small OBJECT library holding an empty source, and makes the
# group's targets reuse it (REUSE_FROM). Skipped: third_party, targets that set their own
# precompiled headers or UNITY_BUILD, targets with the TESSERA_NO_STD_PCH property, targets with no C++
# source. A group of one target is still built: the PCH is cheap and an object library is not
# linked.
function(tessera_apply_std_precompiled_headers)
    if (NOT TESSERA_PRECOMPILE_STD_HEADERS)
        return()
    endif()
    # sccache and ccache cannot cache an MSVC compile that uses a PCH (/Yu /Fp, measured: every such
    # compile is "non-cacheable", 216 of 261 requests), which would trade the cache hit for the
    # compile saving. Visual Studio generators ignore launchers, so they keep the PCH.
    if (MSVC AND CMAKE_CXX_COMPILER_LAUNCHER AND NOT CMAKE_GENERATOR MATCHES "Visual Studio")
        message(STATUS
            "Tessera: precompiled std headers skipped: a compiler cache (${CMAKE_CXX_COMPILER_LAUNCHER}) "
            "cannot cache MSVC PCH compiles; configure with -DTESSERA_USE_COMPILER_CACHE=OFF to keep the PCH")
        return()
    endif()
    _tessera_pch_collect_targets("${CMAKE_CURRENT_SOURCE_DIR}" _all)
    set(_applied "")
    set(_count 0)
    foreach (_t IN LISTS _all)
        get_target_property(_type ${_t} TYPE)
        if (NOT _type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY|EXECUTABLE)$")
            continue()
        endif()
        get_target_property(_dir ${_t} SOURCE_DIR)
        cmake_path(IS_PREFIX PROJECT_SOURCE_DIR "${_dir}" NORMALIZE _inside)
        string(FIND "${_dir}" "${PROJECT_SOURCE_DIR}/third_party" _third)
        if (NOT _inside OR _third EQUAL 0)
            continue()
        endif()
        get_target_property(_own ${_t} PRECOMPILE_HEADERS)
        get_target_property(_reuse ${_t} PRECOMPILE_HEADERS_REUSE_FROM)
        get_target_property(_unity ${_t} UNITY_BUILD)
        get_target_property(_skip ${_t} TESSERA_NO_STD_PCH)
        if (_own OR _reuse OR _unity OR _skip)
            continue()
        endif()
        get_target_property(_sources ${_t} SOURCES)
        set(_has_cxx FALSE)
        set(_other_lang FALSE)
        foreach (_s IN LISTS _sources)
            if (_s MATCHES "\\.(cpp|cc|cxx|C)$")
                set(_has_cxx TRUE)
            elseif (_s MATCHES "\\.(c|m|mm|s|S|asm|cu)$")
                # A target with another language would want that language's PCH from the owner too.
                set(_other_lang TRUE)
            endif()
        endforeach()
        if (NOT _has_cxx OR _other_lang)
            continue()
        endif()
        _tessera_pch_flag_key(${_t} _key _opts _defs)
        if (NOT DEFINED _owner_${_key})
            math(EXPR _count "${_count} + 1")
            string(SUBSTRING "${_key}" 0 8 _short)
            set(_owner "tessera_std_pch_${_short}")
            add_library(${_owner} OBJECT "${_tessera_std_pch_stub}")
            foreach (_p CXX_STANDARD CXX_EXTENSIONS POSITION_INDEPENDENT_CODE INTERPROCEDURAL_OPTIMIZATION
                        CXX_VISIBILITY_PRESET VISIBILITY_INLINES_HIDDEN MSVC_RUNTIME_LIBRARY
                        MSVC_DEBUG_INFORMATION_FORMAT COMPILE_FLAGS)
                get_target_property(_v ${_t} ${_p})
                if (_v)
                    set_property(TARGET ${_owner} PROPERTY ${_p} "${_v}")
                endif()
            endforeach()
            get_target_property(_type_t ${_t} TYPE)
            if (_type_t STREQUAL "SHARED_LIBRARY" OR _type_t STREQUAL "MODULE_LIBRARY")
                set_property(TARGET ${_owner} PROPERTY POSITION_INDEPENDENT_CODE ON)
            endif()
            if (_opts)
                set_property(TARGET ${_owner} PROPERTY COMPILE_OPTIONS "${_opts}")
            endif()
            if (_defs)
                set_property(TARGET ${_owner} PROPERTY COMPILE_DEFINITIONS "${_defs}")
            endif()
            target_precompile_headers(${_owner} PRIVATE
                "$<$<COMPILE_LANGUAGE:CXX>:${_tessera_std_pch_header}>")
            set(_owner_${_key} "${_owner}")
        endif()
        target_precompile_headers(${_t} REUSE_FROM ${_owner_${_key}})
        list(APPEND _applied ${_t})
    endforeach()
    list(LENGTH _applied _n)
    message(STATUS "Tessera: precompiled std headers on ${_n} targets in ${_count} flag groups")
endfunction()

# A PCH of the headers every generated component header includes (issue #1893,
# cmake/tessera_component_pch.hpp). Measured on the gallery with Clang 21, -O3: a typical generated
# translation unit falls from 5.9 s to 3.9 s and the largest (WaveCPage) from 28.3 s to 26.5 s, for
# a 2.9 s one-time PCH build per flag set.
#
# Unlike the standard-header PCH this one is per target and never shared: the precompiled header
# pulls project headers, which read project macros, so a target with different definitions cannot
# reuse another's. The function first opts the target out of the shared std PCH
# (TESSERA_NO_STD_PCH), because a target can only reuse one precompiled header.
option(TESSERA_PRECOMPILE_COMPONENT_HEADERS
       "Precompile the generated-component header set per target (issue #1893)" ON)

set(_tessera_component_pch_header "${CMAKE_CURRENT_LIST_DIR}/tessera_component_pch.hpp")

function(tessera_precompile_component_headers target)
    if (NOT TESSERA_PRECOMPILE_COMPONENT_HEADERS)
        return()
    endif()
    # sccache and ccache cannot cache an MSVC compile that uses a PCH (/Yu /Fp); mirror the std PCH
    # rule and keep the cache instead. Visual Studio generators ignore launchers.
    if (MSVC AND CMAKE_CXX_COMPILER_LAUNCHER AND NOT CMAKE_GENERATOR MATCHES "Visual Studio")
        message(VERBOSE "Tessera: ${target} keeps the compiler cache instead of a component PCH")
        return()
    endif()
    get_target_property(_own ${target} PRECOMPILE_HEADERS)
    get_target_property(_reuse ${target} PRECOMPILE_HEADERS_REUSE_FROM)
    if (_own OR _reuse)
        return()
    endif()
    set_property(TARGET ${target} PROPERTY TESSERA_NO_STD_PCH TRUE)
    target_precompile_headers(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:${_tessera_component_pch_header}>")
endfunction()
