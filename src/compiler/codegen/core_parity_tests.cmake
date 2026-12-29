# SPDX-License-Identifier: MIT

# ADR-149 (issue #1893): the runtime tests of the generated base, compiled a second time against the
# output of `--data-driven-template` (the non-template core). Same test source, same developer
# classes, different generated files: a difference in behaviour fails the `_core` twin of the test.
# Host-only, like every step that runs a generator at build time.

add_executable(codegen_core_emit ${PROJECT_SOURCE_DIR}/tests/unit/codegen_core_emit.cpp)
target_include_directories(codegen_core_emit PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
target_link_libraries(codegen_core_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir
    tessera_ir_ids)

set(_tessera_core_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_core)
set(_tessera_core_ui ${PROJECT_SOURCE_DIR}/packages/tessera-ui)
set(_tessera_core_sample Sample)
set(_tessera_core_context_handler NavLink NavHost RecordLink RecordHost NavLayout SlotHost
    Mark Box BoxPage MappedPage MappedDirect MappedLinks)
set(_tessera_core_list_callback Picker Host)
set(_tessera_core_behavior_payload Chords)
set(_tessera_core_range_controlled Range Slider Host)
set(_tessera_core_toggle_uncontrolled Switch Checkbox Icon IconGlyph Host)
set(_tessera_core_modules
    sample context_handler list_callback behavior_payload range_controlled toggle_uncontrolled)
set(_tessera_core_outputs)
foreach (_module IN LISTS _tessera_core_modules)
    set(_tessera_core_${_module}_files)
    foreach (_component IN LISTS _tessera_core_${_module})
        list(APPEND _tessera_core_${_module}_files
            ${_tessera_core_dir}/${_module}/${_component}.g.hpp
            ${_tessera_core_dir}/${_module}/${_component}.g.cpp)
    endforeach ()
    list(APPEND _tessera_core_outputs ${_tessera_core_${_module}_files})
endforeach ()
add_custom_command(
    OUTPUT ${_tessera_core_outputs}
    BYPRODUCTS ${_tessera_core_dir}/context_handler/context_handler_types.hpp
    COMMAND codegen_core_emit ${_tessera_core_dir} ${_tessera_core_ui}
    DEPENDS codegen_core_emit
            ${_tessera_core_ui}/Range.tsx ${_tessera_core_ui}/primitives/Slider.tsx
            ${_tessera_core_ui}/Switch.tsx ${_tessera_core_ui}/Checkbox.tsx
            ${_tessera_core_ui}/Icon.tsx ${_tessera_core_ui}/icons/IconGlyph.tsx
    COMMENT "Generating the ADR-149 core parity modules"
    VERBATIM)
add_custom_target(codegen_core_generated DEPENDS ${_tessera_core_outputs})

# _tessera_core_parity_test(<module> <ctest name> SOURCES <files...> [LIBS <targets...>]
#                           [DEV_DIR <directory of the developer classes>])
function(_tessera_core_parity_test MODULE NAME)
    cmake_parse_arguments(PARSE_ARGV 2 ARG "" "DEV_DIR" "SOURCES;LIBS")
    tessera_add_test_executable(${NAME}_tests
        TEST ${NAME}
        SOURCES ${ARG_SOURCES} ${_tessera_core_${MODULE}_files}
        LIBS ${ARG_LIBS}
        INCLUDES ${_tessera_core_dir}/${MODULE} ${ARG_DEV_DIR}
        FEATURES cxx_std_23)
    add_dependencies(${NAME}_tests codegen_core_generated)
endfunction ()

set(_tessera_core_tests ${PROJECT_SOURCE_DIR}/tests/unit)
set(_tessera_core_dev ${_tessera_core_tests}/codegen_base)
foreach (_test IN ITEMS codegen_base codegen_schedule)
    _tessera_core_parity_test(sample ${_test}_core
        SOURCES ${_tessera_core_tests}/${_test}_runtime_tests.cpp ${_tessera_core_dev}/Sample.cpp
        LIBS tessera_scene tessera_text_edit tessera_animation tessera_runtime
        DEV_DIR ${_tessera_core_dev})
endforeach ()
_tessera_core_parity_test(context_handler codegen_context_handler_core
    SOURCES ${_tessera_core_tests}/codegen_context_handler_runtime_tests.cpp
    LIBS tessera_scene tessera_virtual
    DEV_DIR ${_tessera_core_dev}/context_handler)
_tessera_core_parity_test(list_callback codegen_list_callback_core
    SOURCES ${_tessera_core_tests}/codegen_list_callback_tests.cpp
    LIBS tessera_scene tessera_virtual
    DEV_DIR ${_tessera_core_dev}/list_callback)
_tessera_core_parity_test(behavior_payload codegen_behavior_payload_core
    SOURCES ${_tessera_core_tests}/codegen_behavior_payload_tests.cpp
    LIBS tessera_scene tessera_behavior
    DEV_DIR ${_tessera_core_dev}/behavior_payload)
_tessera_core_parity_test(range_controlled library_range_controlled_core
    SOURCES ${_tessera_core_tests}/library_range_controlled_tests.cpp
    LIBS tessera_scene tessera_layout
    DEV_DIR ${_tessera_core_dev}/range_controlled)
_tessera_core_parity_test(toggle_uncontrolled library_toggle_uncontrolled_core
    SOURCES ${_tessera_core_tests}/library_toggle_uncontrolled_tests.cpp
    LIBS tessera_scene tessera_layout
    DEV_DIR ${_tessera_core_dev}/toggle_uncontrolled)

# `Video` and `AudioPlayer` (#1301): the emitter is the one of codegen_media_tsx_runtime.
set(_tessera_core_media_files)
foreach (_component IN ITEMS MediaProbe MediaClip)
    list(APPEND _tessera_core_media_files
        ${_tessera_core_dir}/media/${_component}.g.hpp ${_tessera_core_dir}/media/${_component}.g.cpp)
endforeach ()
add_custom_command(
    OUTPUT ${_tessera_core_media_files} ${_tessera_core_dir}/media/demo_vector_assets.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_core_dir}/media
    COMMAND codegen_media_tsx_emit ${_tessera_core_dir}/media --data-driven-template
    DEPENDS codegen_media_tsx_emit
    VERBATIM)
tessera_add_test_executable(codegen_media_tsx_core_tests
    TEST codegen_media_tsx_core
    SOURCES ${_tessera_core_tests}/codegen_media_tsx_runtime_tests.cpp ${_tessera_core_media_files}
    LIBS tessera_media_view tessera_hal_audio tessera_rhi_null tessera_appfw_core
    INCLUDES ${_tessera_core_dir}/media ${_tessera_core_tests} ${_tessera_core_dev}/fixtures
    FEATURES cxx_std_23)

# Render-time state reads and updaters (ADR-153): the emitter is the one of
# codegen_state_updates_tsx_runtime.
set(_tessera_core_state_files)
foreach (_component IN ITEMS Updates Reducing Effects Latest Constants Guard Chip Chips)
    list(APPEND _tessera_core_state_files
        ${_tessera_core_dir}/state_updates/${_component}.g.hpp
        ${_tessera_core_dir}/state_updates/${_component}.g.cpp)
endforeach ()
add_custom_command(
    OUTPUT ${_tessera_core_state_files}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_core_dir}/state_updates
    COMMAND codegen_state_updates_tsx_emit ${_tessera_core_dir}/state_updates --data-driven-template
    DEPENDS codegen_state_updates_tsx_emit
    VERBATIM)
tessera_add_test_executable(codegen_state_updates_tsx_core_tests
    TEST codegen_state_updates_tsx_core
    SOURCES ${_tessera_core_tests}/codegen_state_updates_tsx_runtime_tests.cpp
            ${_tessera_core_state_files}
    LIBS tessera_scene tessera_appfw_core tessera_ir_eval tessera_lowering tessera_jsx_frontend
         tessera_react_rules tessera_virtual
    INCLUDES ${_tessera_core_dir}/state_updates ${_tessera_core_tests}
             ${_tessera_core_dev}/state_updates_tsx
    FEATURES cxx_std_23)

# The ADR-040 contract holds for the core too: a developer class without a `bind::` member, or with
# another signature, fails to compile with the message that names it.
foreach (_variant IN ITEMS missing_member wrong_signature private_field)
    set(_instantiate ${_tessera_core_dev}/core/instantiate.cpp)
    if (_variant STREQUAL "private_field")
        set(_instantiate ${_tessera_core_dev}/${_variant}/instantiate.cpp)
    endif ()
    add_library(codegen_core_${_variant} OBJECT EXCLUDE_FROM_ALL ${_instantiate})
    target_include_directories(codegen_core_${_variant} PRIVATE
        ${_tessera_core_dir}/sample ${_tessera_core_dev}/${_variant})
    target_link_libraries(codegen_core_${_variant} PRIVATE tessera_scene)
    target_compile_features(codegen_core_${_variant} PRIVATE cxx_std_23)
    add_dependencies(codegen_core_${_variant} codegen_core_generated)
    add_test(NAME codegen_core_${_variant}_fails
        COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG>
                --target codegen_core_${_variant})
endforeach ()
set_tests_properties(codegen_core_missing_member_fails PROPERTIES
    PASS_REGULAR_EXPRESSION "TESSERA_CG_MISSING_BINDING: component .Sample. needs .void sync"
    RESOURCE_LOCK tessera_codegen_negative_build)
set_tests_properties(codegen_core_wrong_signature_fails PROPERTIES
    PASS_REGULAR_EXPRESSION "TESSERA_CG_MISSING_BINDING: component .Sample. needs .void on_click"
    RESOURCE_LOCK tessera_codegen_negative_build)
set_tests_properties(codegen_core_private_field_fails PROPERTIES
    PASS_REGULAR_EXPRESSION "state_count_.*private|private.*state_count_"
    RESOURCE_LOCK tessera_codegen_negative_build)
