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
include_guard(GLOBAL)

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
