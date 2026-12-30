# SPDX-License-Identifier: MIT

# Compiler IR (docs/specs/ir-v1.md). Plain data plus a JSON writer. It links nothing from the
# project: codegen and tools consume the IR without seeing the parser.
add_library(tessera_ir STATIC
    src/authored_class.cpp
    src/frame_compile.cpp
    src/frame_expr.cpp
    src/ir.cpp
    src/ir_json.cpp
    src/ir_json_actions.cpp
    src/ir_json_node.cpp
    src/json_value.cpp
    # Per-kind facts (god-type audit section 4.3). Header-only for the table; this TU carries the
    # compile-time checks that keep it aligned with the enum.
    src/node_kind_traits.cpp
    src/numeric_expr_type.cpp
    src/numeric_types.cpp
    # The optimize stage (ADR-097). It lives in the IR layer because lowering, which runs the
    # windowing pass, may link nothing else of the project (lowering_layering).
    src/optimize_analysis.cpp
    src/optimize_dead_hooks.cpp
    src/optimize_dead_hooks_clone.cpp
    src/optimize_dead_hooks_handlers.cpp
    src/optimize_dead_hooks_scan.cpp
    src/optimize_pipeline.cpp
    src/optimize_remark.cpp
    src/optimize_standard_pipeline.cpp
    src/optimize_windowing.cpp
    src/optimize_windowing_selectors.cpp
    src/root_choice.cpp
    src/secret_state.cpp
    src/suspense_reads.cpp
    src/types.cpp
    src/validate.cpp
    src/validate_depth.cpp
    src/validate_component.cpp
    src/validate_persist.cpp
    src/validate_actions.cpp
    src/validate_task.cpp
    src/validate_call_context.cpp
    src/validate_animation.cpp
    src/validate_join.cpp
    src/validate_fetch.cpp
    src/validate_jump.cpp
    src/validate_expr.cpp
    src/validate_function_expr.cpp
    src/validate_list_expr.cpp
    src/validate_image_sources.cpp
    src/validate_media_sources.cpp
    src/validate_node.cpp
    src/validate_function_node.cpp
    src/validate_fragment.cpp
    src/validate_overlay.cpp
    src/validate_slot.cpp
    src/validate_stage.cpp
    src/validate_flow_figure.cpp
    src/validate_captures.cpp
    src/validate_record.cpp
    src/validate_record_value.cpp
    src/validate_record_positions.cpp
    src/validate_record_path.cpp
    src/validate_resource.cpp
    src/validate_mutation.cpp
    src/validate_timers.cpp
    src/validate_async_effects.cpp
    src/validate_store.cpp)

target_include_directories(tessera_ir
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        # The shared spelling rules (`tessera/compiler/spelling.hpp`) are header-only: the manifest
        # reader, the IR validator and codegen all see one implementation, so a project-derived
        # string cannot be judged by one layer and emitted verbatim by another. A header directory
        # is not a link dependency, so the no-dependency rule below still holds. PUBLIC because a
        # consumer that includes tessera_ir's headers (`codegen_internal.hpp`) also includes this
        # one and must see the same directory.
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_compile_features(tessera_ir PUBLIC cxx_std_23)

# Layering rule of docs/design/jsx-ir-lowering.md section 6: no project library below the IR.
get_target_property(_tessera_ir_links tessera_ir LINK_LIBRARIES)
if (_tessera_ir_links)
    message(FATAL_ERROR "tessera_ir must not link any library, found: ${_tessera_ir_links}")
endif ()
