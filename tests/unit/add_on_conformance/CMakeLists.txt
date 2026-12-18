# SPDX-License-Identifier: MIT
#
# Add-on conformance fixture (ADR-082 slice 7, docs/specs/extension-api-v1.md). One add-on carrying
# an element, a service and a stylesheet is generated, built and exercised through the real front
# end and the real scene/accessibility/automation paths. Host-only: the codegen CLI runs at build
# time and a cross-compiling build cannot run it.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

include("${PROJECT_SOURCE_DIR}/cmake/TesseraAddOns.cmake")

set(_addon_fixture_dir ${PROJECT_SOURCE_DIR}/tests/fixtures/add_ons/conformance)
set(_addon_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB_RECURSE _addon_fixture_files CONFIGURE_DEPENDS "${_addon_fixture_dir}/*")

# The generated project: App.g.hpp/App.hpp/App.cpp, the merged registries' typings, the add-on
# stylesheet table and the application's own embedded stylesheet table.
set(_addon_codegen_outputs
    ${_addon_gen}/App.g.hpp
    ${_addon_gen}/App.hpp
    ${_addon_gen}/App.cpp
    ${_addon_gen}/automation.manifest.json
    ${_addon_gen}/services.d.ts
    ${_addon_gen}/elements.d.ts
    ${_addon_gen}/elements.g.hpp
    ${_addon_gen}/elements.g.cpp
    ${_addon_gen}/conformance_add_on_stylesheets.hpp
    ${_addon_gen}/conformance_stylesheets.hpp
    ${_addon_gen}/conformance_style_tables.hpp)
add_custom_command(
    OUTPUT ${_addon_codegen_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_addon_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --embed-blobs
            --out ${_addon_gen} --namespace conformance --salt conformance
            --root ${_addon_fixture_dir} ${_addon_fixture_dir}/ui/App.tsx
    DEPENDS tessera_codegen_cli ${_addon_fixture_files}
    COMMENT "Generating the add-on conformance fixture"
    VERBATIM)

add_executable(add_on_conformance_tests
    add_on_conformance_tests.cpp
    ${_addon_gen}/App.cpp)
target_include_directories(add_on_conformance_tests PRIVATE ${_addon_gen})
target_compile_definitions(add_on_conformance_tests PRIVATE
    TESSERA_ADDON_GEN_DIR="${_addon_gen}"
    TESSERA_ADDON_FIXTURE_DIR="${_addon_fixture_dir}")
target_link_libraries(add_on_conformance_tests PRIVATE
    tessera_testing
    tessera_element_scene
    tessera_scene
    tessera_text_edit
    tessera_animation
    tessera_appfw_core)
target_compile_features(add_on_conformance_tests PRIVATE cxx_std_23)
# The add-on's native sources and include paths (cmake/TesseraAddOns.cmake, ADR-082 slice 4).
tessera_apply_add_ons(add_on_conformance_tests PROJECT_ROOT "${_addon_fixture_dir}")
add_test(NAME add_on_conformance COMMAND add_on_conformance_tests)
