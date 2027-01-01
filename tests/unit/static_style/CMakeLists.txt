# SPDX-License-Identifier: MIT
#
# Build-time names and style tables from TSX (ADR-120): the real CLI generates a component whose
# class lists are constants, and the test runs it under `TestApp` against a stylesheet, so the
# generated C++ is proven to compile, install its tables and style the nodes. Own directory so the
# root list stays the single index (see tests/unit/testing/CMakeLists.txt).

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_static_style_src ${PROJECT_SOURCE_DIR}/tests/fixtures/static_style)
set(_static_style_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
    OUTPUT ${_static_style_gen}/Panel.g.hpp
           ${_static_style_gen}/Panel.hpp
           ${_static_style_gen}/Panel.cpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_static_style_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_static_style_gen} --namespace spanel --salt spanel
            ${_static_style_src}/Panel.tsx
    DEPENDS tessera_codegen_cli ${_static_style_src}/Panel.tsx
    COMMENT "Generating the static style fixture"
    VERBATIM)

add_library(tessera_static_style_panel STATIC
    ${_static_style_gen}/Panel.cpp
    ${_static_style_gen}/Panel.g.hpp)
target_include_directories(tessera_static_style_panel PUBLIC ${_static_style_gen})
target_link_libraries(tessera_static_style_panel PUBLIC
    tessera_scene
    tessera_text_edit
    tessera_animation)
target_compile_features(tessera_static_style_panel PUBLIC cxx_std_23)

add_executable(static_style_panel_tests
    panel_tests.cpp)
target_link_libraries(static_style_panel_tests PRIVATE
    tessera_testing
    tessera_static_style_panel)
add_test(NAME static_style_panel COMMAND static_style_panel_tests)

# The constexpr stylesheet tables (ADR-120): a build-time tool flattens the corpus CSS the way the CLI
# does, and the test compiles the emitted header and compares it with a run-time prepare.
add_executable(static_stylesheet_corpus_emit
    static_stylesheet_corpus_emit.cpp)
target_link_libraries(static_stylesheet_corpus_emit PRIVATE tessera_style_stylesheet)
target_include_directories(static_stylesheet_corpus_emit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set(_static_style_tables_dir ${CMAKE_CURRENT_BINARY_DIR}/tables)
add_custom_command(
    OUTPUT ${_static_style_tables_dir}/corpus_tables.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_static_style_tables_dir}
    COMMAND static_stylesheet_corpus_emit ${_static_style_tables_dir}
    DEPENDS static_stylesheet_corpus_emit
    VERBATIM)
add_executable(static_stylesheet_tests
    static_stylesheet_tests.cpp
    ${_static_style_tables_dir}/corpus_tables.hpp)
target_include_directories(static_stylesheet_tests PRIVATE
    ${_static_style_tables_dir}
    ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(static_stylesheet_tests PRIVATE tessera_testing tessera_style_stylesheet)
target_compile_features(static_stylesheet_tests PRIVATE cxx_std_23)
add_test(NAME static_stylesheet COMMAND static_stylesheet_tests)

# An AppHost started from the tables and a theme asset tokenizes no CSS (issue #1942).
add_executable(startup_no_parse_tests
    startup_no_parse_tests.cpp
    ${_static_style_tables_dir}/corpus_tables.hpp)
target_include_directories(startup_no_parse_tests PRIVATE ${_static_style_tables_dir})
target_link_libraries(startup_no_parse_tests PRIVATE tessera_app tessera_testing)
target_compile_features(startup_no_parse_tests PRIVATE cxx_std_23)
add_dependencies(startup_no_parse_tests static_stylesheet_tests)
add_test(NAME startup_no_parse COMMAND startup_no_parse_tests)
