# SPDX-License-Identifier: MIT

# Generated form-state binding: field adapters, validation rules, submit and reset buttons.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_forms STATIC
    emit_form_bound.cpp
    emit_field_array.cpp
    emit_form_buttons.cpp
    emit_form_focus.cpp
    emit_form_refresh.cpp
    emit_form_rules.cpp
    emit_form_state.cpp
    emit_form_submit.cpp
    emit_form_text.cpp
    emit_forms.cpp
    form_binding.cpp
    form_binding_arrays.cpp
    form_binding_rules.cpp)

target_include_directories(tessera_codegen_forms
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_forms PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_forms PUBLIC
    tessera_codegen_events
    tessera_codegen_hooks)
