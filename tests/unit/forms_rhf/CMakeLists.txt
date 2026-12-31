# SPDX-License-Identifier: MIT
#
# The react-hook-form + zod sample project of ADR-107 (docs/specs/forms-and-validation-v1.md section
# 10.4), compiled by the real front end and driven under tessera_testing's TestApp. Host-only: the
# generated sources come from the target-built `tessera_codegen_cli`, which a cross build cannot run.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

# The project is staged next to its outputs: its `packages` entry is project-relative, so the
# bundled `tessera-ui` library is copied beside it, exactly as a new app's CMakeLists does.
set(_rhf_src ${PROJECT_SOURCE_DIR}/samples/forms-rhf)
set(_rhf_stage ${CMAKE_CURRENT_BINARY_DIR}/project)
set(_rhf_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB_RECURSE _rhf_inputs CONFIGURE_DEPENDS ${_rhf_src}/ui/*.tsx ${_rhf_src}/tessera.json)
set(_rhf_outputs "")
set(_rhf_library Field Form FieldLabel FieldStatus Checkbox Icon IconGlyph HtmlSelect Select
    SelectOption)
foreach (_name ${_rhf_library})
    list(APPEND _rhf_outputs ${_rhf_gen}/${_name}.g.hpp ${_rhf_gen}/${_name}.hpp ${_rhf_gen}/${_name}.cpp)
endforeach ()
list(APPEND _rhf_outputs ${_rhf_gen}/SignupPage.g.hpp ${_rhf_gen}/SignupPage.hpp
     ${_rhf_gen}/SignupPage.cpp ${_rhf_gen}/formsrhf_vector_assets.hpp)
list(TRANSFORM _rhf_library PREPEND ${_rhf_gen}/ OUTPUT_VARIABLE _rhf_sources)
list(TRANSFORM _rhf_sources APPEND .cpp)

add_custom_command(
    OUTPUT ${_rhf_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_rhf_gen}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${_rhf_src} ${_rhf_stage}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/packages/tessera-ui
            ${_rhf_stage}/packages/tessera-ui
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --out ${_rhf_gen} --namespace formsrhf
            --root ${_rhf_stage} ${_rhf_stage}/ui/SignupPage.tsx
    DEPENDS tessera_codegen_cli ${_rhf_inputs}
    COMMENT "Generating the react-hook-form sample from samples/forms-rhf"
    VERBATIM)

add_library(tessera_forms_rhf_sample STATIC
    ${_rhf_sources}
    ${_rhf_gen}/SignupPage.cpp
    ${_rhf_gen}/SignupPage.g.hpp)
target_include_directories(tessera_forms_rhf_sample PUBLIC ${_rhf_gen})
target_link_libraries(tessera_forms_rhf_sample PUBLIC
    tessera_scene tessera_text_edit tessera_animation tessera_forms)
target_compile_features(tessera_forms_rhf_sample PUBLIC cxx_std_23)

add_executable(forms_rhf_tests forms_rhf_tests.cpp)
target_link_libraries(forms_rhf_tests PRIVATE tessera_testing tessera_forms_rhf_sample)
add_test(NAME forms_rhf COMMAND forms_rhf_tests)
