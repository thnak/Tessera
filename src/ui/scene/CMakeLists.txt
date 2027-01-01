# SPDX-License-Identifier: MIT

add_library(tessera_scene STATIC
    node.cpp
    node_depth.cpp
    wide_table.cpp
    child_list.cpp
    node_parts.cpp
    node_wide.cpp
    node_paint_bounds.cpp
    structure_journal.cpp
    node_geometry.cpp
    node_interaction.cpp
    element_kind.cpp
    node_metadata.cpp
    node_metadata_inline.cpp
    node_names.cpp
    node_metadata_aria.cpp
    node_metadata_component.cpp
    node_metadata_names.cpp
    component_template.cpp
    constant_props.cpp
    aria_key.cpp
    node_scroll.cpp
    sticky.cpp
    node_clip.cpp
    overlay_binding.cpp
    overlay_dismiss.cpp
    overlay_host.cpp
    overlay_place.cpp
    overlay_placement.cpp
    overlay_spotlight.cpp
    event.cpp
    click_synthesis.cpp
    drag_dispatch.cpp
    drag_session.cpp
    drag_session_motion.cpp
    dirty_pass.cpp
    focus.cpp
    focus_scope.cpp
    hover_dispatch.cpp
    input_dispatch.cpp
    input_dispatch_click.cpp
    input_dispatch_history.cpp
    input_dispatch_scrollbar.cpp
    menubar_activation.cpp
    input_router_state.cpp
    # The router's half of static-text selection (issue #1326 slice 2): plain-data decisions
    # only. The bridge implementation is `static_selection.cpp` in `tessera_app`, the one library
    # that may link paint + text-edit + hal clipboard together. The scope collector (slice 3a) is
    # `static_selection_scope.cpp` there for the same reason; only its header is named here so the
    # bridge TU finds it without a new include path.
    static_selection_router.cpp
    static_selection_scope.hpp
    scroll.cpp
    scroll_anchor.cpp
    scroll_animation.cpp
    scroll_registry.cpp
    scroll_snap.cpp
    sticky.cpp
    scroll_zoom.cpp
    scrollbar.cpp
    text_input_dispatch.cpp
    state_batch.cpp
    update_scheduler.cpp
    volume_dispatch.cpp
    wheel_dispatch.cpp
    key_scroll.cpp
    scroll_motion.cpp
    windowing_probe.cpp
    path_data_apply.cpp)

target_include_directories(tessera_scene PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_scene PUBLIC tessera_value tessera_rhi tessera_input tessera_qr)

target_compile_features(tessera_scene PUBLIC cxx_std_23)

# Scroll style properties wired to the scroll controller (issue #248). Registered here, not in the
# shared tests/unit registry, so a lane adding tests never edits a file another lane is working in.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(scroll_properties_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_properties_tests.cpp)
    target_link_libraries(scroll_properties_tests PRIVATE tessera_scene_style tessera_layout tessera_style_stylesheet)
    add_test(NAME scroll_properties COMMAND scroll_properties_tests)

    # CSS Scroll Anchoring 1 (`overflow-anchor`, issue #1861): registry grammar, @supports, the
    # computed-style -> scene path and the layout-time anchor adjustment.
    add_executable(scroll_anchor_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_anchor_tests.cpp)
    target_link_libraries(scroll_anchor_tests PRIVATE tessera_scene_style tessera_layout tessera_style_stylesheet)
    add_test(NAME scroll_anchor COMMAND scroll_anchor_tests)

    add_executable(scroll_wheel_smooth_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_wheel_smooth_tests.cpp)
    target_link_libraries(scroll_wheel_smooth_tests PRIVATE tessera_scene)
    add_test(NAME scroll_wheel_smooth COMMAND scroll_wheel_smooth_tests)

    add_executable(scrollbar_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scrollbar_tests.cpp)
    target_link_libraries(scrollbar_tests PRIVATE tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)
    add_test(NAME scrollbar COMMAND scrollbar_tests)

    add_executable(scrollbar_pointer_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scrollbar_pointer_tests.cpp)
    target_link_libraries(scrollbar_pointer_tests PRIVATE tessera_scene)
    add_test(NAME scrollbar_pointer COMMAND scrollbar_pointer_tests)

    add_executable(scroll_motion_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_motion_tests.cpp)
    target_link_libraries(scroll_motion_tests PRIVATE tessera_scene)
    add_test(NAME scroll_motion COMMAND scroll_motion_tests)

    # Platform scroll physics profiles and reduced-motion tuning (issue #1861 slice 3).
    add_executable(scroll_physics_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_physics_tests.cpp)
    target_link_libraries(scroll_physics_tests PRIVATE tessera_scene)
    add_test(NAME scroll_physics COMMAND scroll_physics_tests)

    add_executable(scroll_fling_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_fling_tests.cpp)
    target_link_libraries(scroll_fling_tests PRIVATE tessera_input_pump tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)
    add_test(NAME scroll_fling COMMAND scroll_fling_tests)

    add_executable(scroll_snap_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_snap_tests.cpp)
    target_link_libraries(scroll_snap_tests PRIVATE tessera_input_pump tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)
    add_test(NAME scroll_snap COMMAND scroll_snap_tests)

    add_executable(scroll_snap_input_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_snap_input_tests.cpp)
    target_link_libraries(scroll_snap_input_tests PRIVATE tessera_scene_style tessera_style_stylesheet tessera_scene)
    add_test(NAME scroll_snap_input COMMAND scroll_snap_input_tests)

    add_executable(key_scroll_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/key_scroll_tests.cpp)
    target_link_libraries(key_scroll_tests PRIVATE tessera_scene)
    add_test(NAME key_scroll COMMAND key_scroll_tests)

    add_executable(scrollbar_look_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scrollbar_look_tests.cpp)
    target_link_libraries(scrollbar_look_tests PRIVATE tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)
    add_test(NAME scrollbar_look COMMAND scrollbar_look_tests)
endif()
