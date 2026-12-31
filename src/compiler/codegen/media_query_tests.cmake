# SPDX-License-Identifier: MIT

# `useMediaQuery`/`useBreakpoint`/`useReducedMotion` live in a built app with no wiring: the TSX
# fixture compiled through the real front end (with codegen_late_mount's generic emit tool) and run
# under TestApp and over a bare AppHost.
set(_tessera_media_query_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_media_query)
set(_tessera_media_query_tsx ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/media_query/App.tsx)
set(_tessera_media_query_headers
    ${_tessera_media_query_dir}/Child.g.hpp ${_tessera_media_query_dir}/Media.g.hpp)
add_custom_command(
    OUTPUT ${_tessera_media_query_headers}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_media_query_dir}
    COMMAND codegen_late_mount_emit ${_tessera_media_query_tsx} ${_tessera_media_query_dir}
    DEPENDS codegen_late_mount_emit ${_tessera_media_query_tsx}
    VERBATIM)
tessera_add_test_executable(codegen_media_query_runtime_tests
    TEST codegen_media_query_runtime
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_media_query_runtime_tests.cpp
            ${_tessera_media_query_headers}
    LIBS tessera_testing
    INCLUDES ${_tessera_media_query_dir} ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/media_query
    FEATURES cxx_std_23)
