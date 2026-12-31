# SPDX-License-Identifier: MIT
#
# ADR-165 field arrays: the ADR example (samples/field-array) and a record list compiled by the real front end and driven under
# tessera_testing's TestApp. Host-only: the generated sources come from the target-built
# `tessera_codegen_cli`, which a cross build cannot run.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_array_src ${CMAKE_CURRENT_SOURCE_DIR})
set(_array_sample ${PROJECT_SOURCE_DIR}/samples/field-array) # the ADR example
set(_array_stage ${CMAKE_CURRENT_BINARY_DIR}/project)
set(_array_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB _array_inputs CONFIGURE_DEPENDS ${_array_src}/ui/*.tsx ${_array_sample}/ui/*.tsx
     ${_array_src}/tessera.json)
# The `tessera.json` `packages` entry is project-relative, so the bundled library is staged beside
# a copy of the project, as a new app's CMakeLists does.
set(_array_components AccountsPage AccountsPageAccountsRow Field FieldArray FieldArrayRow
    FieldLabel FieldStatus Form FriendsPage FriendsPageFriendsRow)
set(_array_outputs "")
set(_array_sources "")
foreach (_name ${_array_components})
    list(APPEND _array_outputs ${_array_gen}/${_name}.g.hpp ${_array_gen}/${_name}.hpp
         ${_array_gen}/${_name}.cpp)
    list(APPEND _array_sources ${_array_gen}/${_name}.cpp)
endforeach ()

add_custom_command(
    OUTPUT ${_array_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_array_gen}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${_array_sample}/ui ${_array_stage}/ui
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${_array_src}/ui ${_array_stage}/ui
    COMMAND ${CMAKE_COMMAND} -E copy ${_array_src}/tessera.json ${_array_stage}/tessera.json
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/packages/tessera-ui
            ${_array_stage}/packages/tessera-ui
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --out ${_array_gen} --namespace fieldarray
            --root ${_array_stage} ${_array_stage}/ui/FriendsPage.tsx
            ${_array_stage}/ui/AccountsPage.tsx
    DEPENDS tessera_codegen_cli ${_array_inputs}
    COMMENT "Generating the field-array test project"
    VERBATIM)

add_library(tessera_field_array_app STATIC ${_array_sources})
target_include_directories(tessera_field_array_app PUBLIC ${_array_gen})
target_link_libraries(tessera_field_array_app PUBLIC
    tessera_scene tessera_text_edit tessera_animation tessera_forms)
target_compile_features(tessera_field_array_app PUBLIC cxx_std_23)

add_executable(field_array_app_tests field_array_app_tests.cpp)
target_link_libraries(field_array_app_tests PRIVATE tessera_testing tessera_field_array_app)
add_test(NAME field_array_app COMMAND field_array_app_tests)
