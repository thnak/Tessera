# SPDX-License-Identifier: MIT
#
# The ADR-165 slice 0 proof: per-item component instances with a text field, compiled by the real
# front end and driven under tessera_testing's TestApp. Host-only: the generated sources come from
# the target-built `tessera_codegen_cli`, which a cross build cannot run.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_rows_src ${CMAKE_CURRENT_SOURCE_DIR})
set(_rows_stage ${CMAKE_CURRENT_BINARY_DIR}/project)
set(_rows_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB _rows_inputs CONFIGURE_DEPENDS ${_rows_src}/ui/*.tsx ${_rows_src}/tessera.json)
# The `tessera.json` `packages` entry is project-relative, so the bundled library is staged beside
# a copy of the project, as a new app's CMakeLists does.
set(_rows_components BlurForm Field FieldLabel FieldStatus Form FormRow ItemRow RowsPage)
set(_rows_outputs "")
set(_rows_sources "")
foreach (_name ${_rows_components})
    list(APPEND _rows_outputs ${_rows_gen}/${_name}.g.hpp ${_rows_gen}/${_name}.hpp
         ${_rows_gen}/${_name}.cpp)
    list(APPEND _rows_sources ${_rows_gen}/${_name}.cpp)
endforeach ()

add_custom_command(
    OUTPUT ${_rows_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_rows_gen}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${_rows_src}/ui ${_rows_stage}/ui
    COMMAND ${CMAKE_COMMAND} -E copy ${_rows_src}/tessera.json ${_rows_stage}/tessera.json
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/packages/tessera-ui
            ${_rows_stage}/packages/tessera-ui
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --out ${_rows_gen} --namespace rowinstances
            --root ${_rows_stage} ${_rows_stage}/ui/RowsPage.tsx
    DEPENDS tessera_codegen_cli ${_rows_inputs}
    COMMENT "Generating the row-instances proof project"
    VERBATIM)

add_library(tessera_row_instances_app STATIC ${_rows_sources})
target_include_directories(tessera_row_instances_app PUBLIC ${_rows_gen})
target_link_libraries(tessera_row_instances_app PUBLIC
    tessera_scene tessera_text_edit tessera_animation tessera_forms)
target_compile_features(tessera_row_instances_app PUBLIC cxx_std_23)

add_executable(row_instances_tests row_instances_tests.cpp)
target_link_libraries(row_instances_tests PRIVATE tessera_testing tessera_row_instances_app)
add_test(NAME row_instances COMMAND row_instances_tests)

# Its own executable: it replaces the global allocation functions to count live bytes.
add_executable(row_memory_tests row_memory_tests.cpp)
target_link_libraries(row_memory_tests PRIVATE tessera_testing tessera_row_instances_app)
add_test(NAME row_memory COMMAND row_memory_tests)
