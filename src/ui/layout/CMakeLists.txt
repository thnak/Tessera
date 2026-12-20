# SPDX-License-Identifier: MIT

add_library(tessera_layout STATIC
    anonymous_table.cpp
    apply_layout.cpp
    container_query_tracker.cpp
    context/block_context.cpp
    context/context_engine.cpp
    context/context_engine_sync.cpp
    context/context_types.cpp
    context/dispatcher.cpp
    context/dispatcher_absolute.cpp
    context/flex_context.cpp
    context/flex_layout.cpp
    context/flex_lines.cpp
    context/flex_position.cpp
    context/grid_auto_repeat.cpp
    context/grid_context.cpp
    context/grid_items.cpp
    context/grid_placement.cpp
    context/grid_tracks.cpp
    context/layout_node_pool.cpp
    context/layout_tree.cpp
    context/leaf_context.cpp
    context/node_layout_cache.cpp
    context/style_fill.cpp
    context/style_resolve.cpp
    context/style_resolve_edges.cpp
    context/style_resolve_table.cpp
    context/table_columns.cpp
    context/table_context.cpp
    context/table_layout.cpp
    context/table_model.cpp
    context/table_position.cpp
    damage_pass.cpp
    damage_tracker.cpp
    grid_auto_repeat.cpp
    grid_layout.cpp
    grid_lines.cpp
    grid_placement.cpp
    grid_tracks.cpp
    grid_measure.cpp
    layout_engine.cpp
    layout_observer.cpp
    layout_observer_settle.cpp
    layout_read_model.cpp
    layout_settle.cpp
    layout_block_fill.cpp
    layout_cold.cpp
    layout_font_size.cpp
    layout_measure.cpp
    layout_retained.cpp
    layout_retained_pool.cpp
    layout_retained_reconcile.cpp
    layout_retained_measure.cpp
    layout_retained_collect.cpp
    layout_retained_compact.cpp
    layout_retained_style.cpp
    layout_length.cpp
    layout_style.cpp
    layout_tokens.cpp
    layout_yoga_counters.cpp
    layout_scheduler.cpp
    layout_signature.cpp
    pixel_snap.cpp
    table_columns.cpp
    table_layout.cpp
    table_model.cpp
    table_span.cpp)

target_include_directories(tessera_layout PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

# The ADR-143 layer includes its own headers as "context/...".
target_include_directories(tessera_layout PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(tessera_layout PUBLIC
    tessera_damage
    tessera_diagnostics
    tessera_scene
    tessera_style_computed
    tessera_style_query
    tessera_text
    tessera_yoga)

target_compile_features(tessera_layout PUBLIC cxx_std_23)

# CSS Grid subset (issue #249): the deterministic corpus with expected boxes, the layout-signature
# coverage for the grid longhands and the 1,000-item timing. Registered here, not in the shared
# tests/unit registry, so a lane adding tests never edits a file another lane is working in.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(grid_layout_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_layout_tests.cpp)
    target_link_libraries(grid_layout_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME grid_layout COMMAND grid_layout_tests)

    # The component-host default (issue #1237, ADR-136): `display: contents` lets a callee root's
    # flex sizing reach the caller's parent, proven against hand-derived boxes.
    add_executable(component_host_layout_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/component_host_layout_tests.cpp)
    target_link_libraries(component_host_layout_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME component_host_layout COMMAND component_host_layout_tests)

    add_executable(grid_auto_repeat_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_auto_repeat_tests.cpp)
    target_link_libraries(grid_auto_repeat_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME grid_auto_repeat COMMAND grid_auto_repeat_tests)

    # The grid remainder (issue #1305): auto tracks, named lines, areas, fit-content() and dense.
    add_executable(grid_extras_layout_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_extras_layout_tests.cpp)
    target_link_libraries(grid_extras_layout_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME grid_extras_layout COMMAND grid_extras_layout_tests)

    # Hostile-CSS limits (issues #1479, #1480): an over-track span must terminate, and a span large
    # enough to overflow the occupancy grid must be clamped. It runs the engine directly, so it
    # needs the module's internal header like the retained-tree tests below.
    add_executable(grid_limits_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_limits_tests.cpp)
    target_include_directories(grid_limits_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(grid_limits_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME grid_limits COMMAND grid_limits_tests)

    # HTML table layout (issue #543): the hand-computed corpus and the signature coverage of spans.
    add_executable(table_layout_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/table_layout_tests.cpp)
    target_link_libraries(table_layout_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME table_layout COMMAND table_layout_tests)

    # Table gaps of issue #1049 (baseline alignment, collapsed-border resolution, wrapper, caption).
    add_executable(table_gap_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/table_gap_tests.cpp)
    target_link_libraries(table_gap_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME table_gap COMMAND table_gap_tests)

    # Table heights (#1093): point and percentage heights exclude the captions, and box-sizing
    # reads percentage padding in the height.
    add_executable(table_height_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/table_height_tests.cpp)
    target_link_libraries(table_height_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME table_height COMMAND table_height_tests)

    add_executable(table_row_border_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/table_row_border_tests.cpp)
    target_link_libraries(table_row_border_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME table_row_border COMMAND table_row_border_tests)

    add_executable(grid_signature_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_signature_tests.cpp)
    target_link_libraries(grid_signature_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME grid_signature COMMAND grid_signature_tests)

    add_executable(layout_intrinsic_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/layout_intrinsic_tests.cpp)
    target_link_libraries(layout_intrinsic_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME layout_intrinsic COMMAND layout_intrinsic_tests)

    # The retained tree's acceptance gate (issue #735, slice D): a randomized edit sequence whose
    # every frame must equal the from-scratch path box for box. It includes the module's internal
    # headers, so it is registered here rather than in the shared tests/unit registry.
    add_executable(layout_retained_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/layout_retained_tests.cpp)
    target_include_directories(layout_retained_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(layout_retained_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME layout_retained COMMAND layout_retained_tests)

    # The bulk child-list rebuild of the retained tree (layout_retained_reconcile.cpp), against the
    # from-scratch layout.
    add_executable(layout_retained_bulk_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/layout_retained_bulk_tests.cpp)
    target_include_directories(layout_retained_bulk_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(layout_retained_bulk_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME layout_retained_bulk COMMAND layout_retained_bulk_tests)

    # What a keyed-list reorder costs Yoga: the visit and dirty counters of the retained tree.
    add_executable(layout_retained_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/layout_retained_cache_tests.cpp)
    target_include_directories(layout_retained_cache_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(layout_retained_cache_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME layout_retained_cache COMMAND layout_retained_cache_tests)

    # The Yoga node arena after rows were parked: leaves are re-created in the lowest chunks so the
    # higher ones empty out (layout_retained_compact.cpp), with the boxes unchanged.
    add_executable(layout_retained_compact_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/layout_retained_compact_tests.cpp)
    target_include_directories(layout_retained_compact_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(layout_retained_compact_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME layout_retained_compact COMMAND layout_retained_compact_tests)

    # The retained node's cache-line groups: layout facts, round trip through each group, slot reuse
    # resetting every group, and a randomized differential against the from-scratch oracle.
    add_executable(retained_groups_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/retained_groups_tests.cpp)
    target_include_directories(retained_groups_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(retained_groups_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME retained_groups COMMAND retained_groups_tests)

    # Siblings sharing a computed style copy one application's result; the retained boxes must still
    # equal the from-scratch ones across viewport changes (docs/design/performance-findings.md 3.4e).
    add_executable(layout_style_template_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/layout_style_template_tests.cpp)
    target_include_directories(layout_style_template_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/layout)
    target_link_libraries(layout_style_template_tests PRIVATE tessera_style_assign tessera_layout)
    add_test(NAME layout_style_template COMMAND layout_style_template_tests)

    # The ADR-143 layout layer (slice 2): the cache key and per-node cache, the dispatcher with its
    # test-double contexts, the store, and the pool with its compaction. The layer is not wired into
    # LayoutEngine yet (slice 7), so these are its only users.
    foreach (suite IN ITEMS cache dispatch tree pool)
        tessera_add_test_executable(layout_context_${suite}_tests TEST layout_context_${suite}
            SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/layout_context_${suite}_tests.cpp
            LIBS tessera_layout
            INCLUDES ${PROJECT_SOURCE_DIR}/src/ui/layout ${PROJECT_SOURCE_DIR}/tests/unit)
    endforeach ()

    # Slice 4: the block context through the engine, with real styles (the corpus also pins the
    # boxes against the Yoga snapshot; this asserts the rules directly).
    tessera_add_test_executable(layout_context_block_tests TEST layout_context_block
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/layout_context_block_tests.cpp
        LIBS tessera_style_assign tessera_layout
        INCLUDES ${PROJECT_SOURCE_DIR}/src/ui/layout ${PROJECT_SOURCE_DIR}/tests/unit)
    tessera_add_test_executable(layout_context_grid_tests TEST layout_context_grid
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/layout_context_grid_tests.cpp
        LIBS tessera_style_assign tessera_layout
        INCLUDES ${PROJECT_SOURCE_DIR}/src/ui/layout ${PROJECT_SOURCE_DIR}/tests/unit)
    # Slice 6: the table context through the engine, compared by node id with the corpus geometry.
    tessera_add_test_executable(layout_context_table_tests TEST layout_context_table
        SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/layout_context_table_tests.cpp
        LIBS tessera_style_assign tessera_layout
        INCLUDES ${PROJECT_SOURCE_DIR}/src/ui/layout ${PROJECT_SOURCE_DIR}/tests/unit)
endif()
