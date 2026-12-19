# SPDX-License-Identifier: MIT

# Scene event adapters and payload records, handler captures, controlled inputs and size
# observation.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_events STATIC
    emit_controlled.cpp
    emit_event_adapters.cpp
    emit_event_flow.cpp
    emit_event_payloads.cpp
    emit_events.cpp
    emit_handler_captures.cpp
    emit_layout_observe.cpp)

target_include_directories(tessera_codegen_events
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_events PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_events PUBLIC
    tessera_codegen_plan)
