# SPDX-License-Identifier: MIT

# A PCH of the headers every generated component header includes (issue #1893,
# cmake/tessera_component_pch.hpp). Measured on the gallery with Clang 21, -O3: a typical generated
# translation unit falls from 5.9 s to 3.9 s and the largest (WaveCPage) from 28.3 s to 26.5 s, for
# a 2.9 s one-time PCH build per flag set.
#
# Self-contained so the SDK can install it next to TesseraApp.cmake (the standard-header PCH module
# stays a repository-only build option). Per target and never shared: the precompiled header pulls
# project headers, which read project macros, so a target with different definitions cannot reuse
# another's. The function opts the target out of the shared std PCH (TESSERA_NO_STD_PCH), because a
# target can only reuse one precompiled header.
#
# The header path is a global property, not a directory variable: under FetchContent this module is
# included inside the Tessera subproject, while tessera_add_app() is called from the consuming
# project, and CMake functions see the caller's directory scope, where a module-level variable is
# gone.
set_property(GLOBAL PROPERTY TESSERA_COMPONENT_PCH_HEADER
    "${CMAKE_CURRENT_LIST_DIR}/tessera_component_pch.hpp")

# Set by CompilerCacheSharing.cmake in this repository; unset (so ON) in an SDK consumer.
if (TESSERA_PCH_OFF_FOR_SHARED_CACHE)
    set(_tessera_component_pch_default OFF)
else()
    set(_tessera_component_pch_default ON)
endif()
option(TESSERA_PRECOMPILE_COMPONENT_HEADERS
       "Precompile the generated-component header set per target (issue #1893)"
       ${_tessera_component_pch_default})
unset(_tessera_component_pch_default)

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
    get_property(_header GLOBAL PROPERTY TESSERA_COMPONENT_PCH_HEADER)
    set_property(TARGET ${target} PROPERTY TESSERA_NO_STD_PCH TRUE)
    target_precompile_headers(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:${_header}>")
endfunction()
