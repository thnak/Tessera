# SPDX-License-Identifier: MIT

# Handler actions and the hook surfaces they reach: services, stores, timers, resources,
# mutations, async effects, behaviors, storage, environment, focus and the per-item instance
# lifecycle calls.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_hooks STATIC
    context_handlers.cpp
    emit_async_effects.cpp
    emit_async_fetch.cpp
    emit_async_join.cpp
    emit_async_slots.cpp
    emit_async_params.cpp
    emit_async_stale.cpp
    emit_behavior_callbacks.cpp
    emit_behavior_options.cpp
    emit_behavior_outputs.cpp
    emit_behavior_providers.cpp
    emit_behaviors.cpp
    emit_call_prop.cpp
    emit_control.cpp
    emit_environment.cpp
    emit_environment_attach.cpp
    emit_expr_actions.cpp
    emit_field_array_action.cpp
    emit_focus.cpp
    emit_handler_body.cpp
    emit_item_instances.cpp
    emit_mutations.cpp
    emit_observables.cpp
    emit_payload_fields.cpp
    emit_payload_locals.cpp
    emit_record_set.cpp
    emit_render_reads.cpp
    emit_resources.cpp
    emit_schedule.cpp
    emit_services.cpp
    emit_state_set.cpp
    emit_storage.cpp
    emit_store.cpp
    emit_timers.cpp
    emit_transition.cpp)

target_include_directories(tessera_codegen_hooks
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_hooks PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_hooks PUBLIC
    tessera_codegen_elements)
