# SPDX-License-Identifier: MIT

# The scene bridge of the custom-element core (issue #1432 slices 2-5): ElementSceneHost gives one
# ElementHost a scene-node home (register/update/resize/detach driven from node facts), routes
# normalized scene input into it (forwarding bindings, capture/focus wiring, typed custom-event
# delivery), answers the semantics/test-command queries (slice 4: `semantics_for`,
# `test_command`, the a11y builder's source), and renders hosted nodes offscreen (slice 5:
# `render_tick` + `paint_node_content` pure composite), mirroring tessera_canvas's CanvasHost.
# Its own target so tessera_element stays scene-free: this one links the scene (Node, dirty,
# input routing), the element core, the accessibility builder's public header (the
# `NodeSemantics` carrier + source alias only), the RHI public API (device/targets/textures)
# and the paint sink/shape headers for the composite, nothing else. The dependency direction
# stays one-way: no backend headers, no renderer internals; the bridge renders through the
# borrowed `rhi::Device` only.
add_library(tessera_element_scene STATIC
    element_scene_host.cpp
    element_scene_input.cpp
    element_scene_render.cpp
    element_scene_semantics.cpp)

target_include_directories(tessera_element_scene PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_element_scene PUBLIC cxx_std_23)

target_link_libraries(tessera_element_scene PUBLIC tessera_element tessera_scene tessera_accessibility tessera_rhi)

if (TESSERA_BUILD_TESTS)
    enable_testing()
    # Scene bridge (issue #1432 slice 2): attach/update/resize/keyed re-attach/detach-exactly-
    # once/park/disabled/lookup over real nodes. Recording element double, ManualClock via
    # FakeContext, no GPU, no window.
    add_executable(custom_element_scene_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_scene_tests.cpp)
    target_include_directories(custom_element_scene_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_scene_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_scene COMMAND custom_element_scene_tests)

    # Independence/snapshot half (split at the source-size limit): concurrent nodes, the
    # per-node snapshot surface, and initial-props delivery on register.
    add_executable(custom_element_scene_error_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_scene_error_tests.cpp)
    target_include_directories(custom_element_scene_error_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_scene_error_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_scene_error COMMAND custom_element_scene_error_tests)

    # Input routing (issue #1432 slice 3): scene events forwarded node-local with part
    # refinement, EventResult mapping, manifest/focus gating, park/disabled suppression,
    # binding-cap detach completeness. Real InputRouter for capture/stop integration.
    add_executable(custom_element_input_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_input_tests.cpp)
    target_include_directories(custom_element_input_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_input_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_input COMMAND custom_element_input_tests)

    # Raw pinch/rotate through the manifest input categories (issue #1861): real InputPump.
    add_executable(custom_element_gesture_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_gesture_tests.cpp)
    target_include_directories(custom_element_gesture_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_gesture_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime tessera_input_pump)
    add_test(NAME custom_element_gesture COMMAND custom_element_gesture_tests)

    # Typed custom events out (slice 3): manifest-schema validation (unknown name, wrong
    # count/kind, array traversal), drop counting, sink ordering vs capture/stop.
    add_executable(custom_element_events_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_events_tests.cpp)
    target_include_directories(custom_element_events_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_events_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_events COMMAND custom_element_events_tests)

    # Recorder capture/focus wiring (slice 3): borrowed-router application, no-router queued
    # fallback + flush, bounded capture-map overflow, parked/disabled silence.
    add_executable(custom_element_capture_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_capture_tests.cpp)
    target_include_directories(custom_element_capture_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_capture_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_capture COMMAND custom_element_capture_tests)

    # Semantics + test-command queries (issue #1432 slice 4): host seeding/refine/throw/park/
    # disabled semantics, bridge `semantics_for` found/miss/disabled, `test_command` routing,
    # and the `element.*` trace spans + perf counters.
    add_executable(custom_element_semantics_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_semantics_tests.cpp)
    target_include_directories(custom_element_semantics_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_semantics_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime tessera_diagnostics)
    add_test(NAME custom_element_semantics COMMAND custom_element_semantics_tests)

    # Offscreen rendering (issue #1432 slice 5): onDemand once/reuse, continuous perpetuate +
    # hidden/park stop, request_render, resize recreate, oversize clamp, zero-size skip,
    # error/throw → disabled + magenta/black fallback, in-render contract, manifest render
    # validation. Null device (structural), never pixels.
    add_executable(custom_element_render_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_render_tests.cpp)
    target_include_directories(custom_element_render_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_render_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime tessera_rhi_null tessera_diagnostics)
    add_test(NAME custom_element_render COMMAND custom_element_render_tests)
endif()
