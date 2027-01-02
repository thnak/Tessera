# SPDX-License-Identifier: MIT

# Every test may include `tessera/testing/err_stream.hpp` (the light replacement for <iostream>,
# docs/design/testing.md section 12.2) even when it links no library that exports `include/`.
include_directories(${PROJECT_SOURCE_DIR}/include)

# The IR sample programs the IR tests share (construction, JSON, validation, records), compiled once
# instead of once per test (scripts/check_duplicate_sources.py).
add_library(tessera_test_ir_samples STATIC
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp
    ir_samples_resource.cpp
    ir_samples_record.cpp)
target_link_libraries(tessera_test_ir_samples PUBLIC tessera_ir)

tessera_add_test_executable(jsx_lexer_tests TEST jsx_lexer
    SOURCES jsx_lexer_tests.cpp
    LIBS tessera_jsx_frontend)

tessera_add_test_executable(jsx_expression_tests TEST jsx_expression
    SOURCES jsx_expression_tests.cpp
    LIBS tessera_jsx_frontend)

tessera_add_test_executable(jsx_parser_tests TEST jsx_parser
    SOURCES jsx_parser_tests.cpp
    LIBS tessera_jsx_frontend)

tessera_add_test_executable(jsx_type_tests TEST jsx_type
    SOURCES jsx_type_tests.cpp
    LIBS tessera_jsx_frontend)

# Symbol and span index (issue #570, ADR-060).
tessera_add_test_executable(analysis_index_tests TEST analysis_index
    SOURCES analysis_index_tests.cpp
    LIBS tessera_analysis
    DEFS
        TESSERA_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/samples"
        TESSERA_CORPUS_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/corpus")

# Project-wide diagnostics and the worker C ABI (issue #568, ADR-060).
tessera_add_test_executable(analysis_diagnostics_tests TEST analysis_diagnostics
    SOURCES analysis_diagnostics_tests.cpp
    LIBS tessera_analysis_entry)

# Definition, references and hover (issues #571 and #572, ADR-060).
tessera_add_test_executable(analysis_language_tests TEST analysis_language
    SOURCES analysis_language_tests.cpp
    LIBS tessera_analysis_entry)

# Completions (#573) and rename (#574), ADR-060.
tessera_add_test_executable(analysis_completion_tests TEST analysis_completion
    SOURCES analysis_completion_tests.cpp
    LIBS tessera_analysis_entry)

tessera_add_test_executable(analysis_rename_tests TEST analysis_rename
    SOURCES analysis_rename_tests.cpp
    LIBS tessera_analysis_entry)

tessera_add_test_executable(jsx_module_tests TEST jsx_module
    SOURCES jsx_module_tests.cpp
    LIBS tessera_jsx_frontend)

tessera_add_test_executable(jsx_type_forms_tests TEST jsx_type_forms
    SOURCES jsx_type_forms_tests.cpp
    LIBS tessera_jsx_frontend)

# ADR-059 group F (issue #545): the `svg` to `Path` and `picture` to `img` rewrite.
add_executable(jsx_svg_tests
    jsx_svg_tests.cpp)

# Also lowering: the `<picture>` shape is pinned end-to-end (rewrite -> lowering), so a change to
# what a picture lowers to is caught here, not only at the rewrite.
target_link_libraries(jsx_svg_tests PRIVATE tessera_jsx_frontend tessera_lowering)

add_test(NAME jsx_svg COMMAND jsx_svg_tests)

# Issue #1159: `<defs>`/`<use>` expansion (bounds, paint/transform inheritance) and the
# `<picture>`/`<source>` attribute surface; split from jsx_svg_tests at its file-size limit.
add_executable(jsx_svg_use_tests
    jsx_svg_use_tests.cpp)
target_link_libraries(jsx_svg_use_tests PRIVATE tessera_jsx_frontend tessera_lowering)
add_test(NAME jsx_svg_use COMMAND jsx_svg_use_tests)
add_executable(jsx_svg_attr_tests
    jsx_svg_attr_tests.cpp)
target_link_libraries(jsx_svg_attr_tests PRIVATE tessera_jsx_frontend tessera_lowering)
add_test(NAME jsx_svg_attr COMMAND jsx_svg_attr_tests)
add_executable(jsx_svg_dynamic_tests
    jsx_svg_dynamic_tests.cpp)
target_link_libraries(jsx_svg_dynamic_tests PRIVATE tessera_jsx_frontend tessera_lowering)
add_test(NAME jsx_svg_dynamic COMMAND jsx_svg_dynamic_tests)
add_executable(jsx_svg_gradient_tests
    jsx_svg_gradient_tests.cpp)
target_link_libraries(jsx_svg_gradient_tests PRIVATE tessera_jsx_frontend tessera_lowering)
add_test(NAME jsx_svg_gradient COMMAND jsx_svg_gradient_tests)
add_executable(jsx_svg_text_tests
    jsx_svg_text_tests.cpp)
target_link_libraries(jsx_svg_text_tests PRIVATE tessera_jsx_frontend tessera_lowering)
add_test(NAME jsx_svg_text COMMAND jsx_svg_text_tests)

tessera_add_test_executable(jsx_type_forms_lowering_tests TEST jsx_type_forms_lowering
    SOURCES jsx_type_forms_lowering_tests.cpp
    LIBS tessera_lowering)

# ADR-066 item 1: the React spellings a port uses (arrow components, `import React`, `useId`, the
# safe `useMemo`/`useCallback` forms, `??`/`?.`). Split from jsx_module_tests when that file reached
# the 500-line hard limit.
tessera_add_test_executable(jsx_react_core_tests TEST jsx_react_core
    SOURCES jsx_react_core_tests.cpp
    LIBS tessera_jsx_frontend)

# ADR-111 items 1-5: block-body `useMemo` folding, the `number` fix-it hints and the codes and hints
# of the forms that stay rejected (array spread, `Set`, handler loops).
tessera_add_test_executable(jsx_language_gap_tests TEST jsx_language_gap
    SOURCES jsx_language_gap_tests.cpp
    LIBS tessera_jsx_frontend)

find_package(Threads REQUIRED)

tessera_add_test_executable(jsx_concurrent_tests TEST jsx_concurrent
    SOURCES jsx_concurrent_tests.cpp
    LIBS tessera_jsx_frontend Threads::Threads)

tessera_add_test_executable(jsx_bind_tests TEST jsx_bind
    SOURCES jsx_bind_tests.cpp
    LIBS tessera_jsx_frontend)

tessera_add_test_executable(jsx_rules_tests TEST jsx_rules
    SOURCES jsx_rules_tests.cpp
    LIBS tessera_react_rules)

tessera_add_test_executable(jsx_adversarial_tests TEST jsx_adversarial
    SOURCES jsx_adversarial_tests.cpp
    LIBS tessera_jsx_frontend)

# The corpus measurement golden (spike #660, ADR-066): the front end and the pipeline over the
# in-repo React fixtures, compared byte for byte with tests/golden/corpus/react-front-end.txt. The
# corpus is written in this repository, so the measurement needs no network and no downloaded code.
tessera_add_test_executable(corpus_measure_tests TEST corpus_measure
    SOURCES corpus_measure_tests.cpp
    LIBS tessera_corpus_measure_core
    DEFS
        TESSERA_CORPUS_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/corpus/react"
        TESSERA_CORPUS_GOLDEN="${PROJECT_SOURCE_DIR}/tests/golden/corpus/react-front-end.txt")

tessera_add_test_executable(ir_authored_class_tests TEST ir_authored_class
    SOURCES ir_authored_class_tests.cpp
    LIBS tessera_ir)

tessera_add_test_executable(ir_json_value_tests TEST ir_json_value
    SOURCES ir_json_value_tests.cpp
    LIBS tessera_ir)

tessera_add_test_executable(ir_json_tests TEST ir_json
    SOURCES ir_json_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir
    DEFS
        TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")

tessera_add_test_executable(ir_validate_tests TEST ir_validate
    SOURCES ir_validate_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(ir_validate_shape_tests TEST ir_validate_shape
    SOURCES ir_validate_shape_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(ir_validate_expr_tests TEST ir_validate_expr
    SOURCES ir_validate_expr_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(ir_validate_resource_tests TEST ir_validate_resource
    SOURCES ir_validate_resource_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

# ADR-111: the forEach action, the listConcat expression and unique, validated and evaluated.
tessera_add_test_executable(ir_handler_lang_tests TEST ir_handler_lang
    SOURCES ir_handler_lang_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir tessera_ir_eval)

# ADR-104 (issue #1526): the timer actions of an effect and the rule that an effect owns them.
tessera_add_test_executable(ir_validate_timer_tests TEST ir_validate_timer
    SOURCES ir_validate_timer_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

# ADR-104 decision 2 (issue #1524): the `await` action of an async effect and where it may appear.
tessera_add_test_executable(ir_validate_async_tests TEST ir_validate_async
    SOURCES ir_validate_async_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)
# Issue #1524: task-local `CreateTask` and `Await` of `method` `task` validation.
tessera_add_test_executable(ir_validate_async_task_tests TEST ir_validate_async_task
    SOURCES ir_validate_async_task_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

# ADR-124 slice 6: `join` actions (`Promise.all/race/allSettled`).
tessera_add_test_executable(ir_validate_join_tests TEST ir_validate_join
    SOURCES ir_validate_join_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

add_executable(ir_construct_tests
    ir_construct_tests.cpp)
target_link_libraries(ir_construct_tests PRIVATE tessera_test_ir_samples)
target_link_libraries(ir_construct_tests PRIVATE
    tessera_ir
    Threads::Threads)

add_test(NAME ir_construct COMMAND ir_construct_tests)

# Per-kind traits table (god-type audit section 4.3). The table's alignment is a compile-time
# property (src/compiler/ir/src/node_kind_traits.cpp); this test proves it agrees with the rest of
# the IR -- `node_kind_name` for every kind, and the field groups the validator reports from.
add_executable(node_kind_traits_tests
    node_kind_traits_tests.cpp)
target_link_libraries(node_kind_traits_tests PRIVATE
    tessera_ir)

add_test(NAME node_kind_traits COMMAND node_kind_traits_tests)

# Issue #158 / ADR-051: IR record types and record values (docs/specs/ir-v1.md sections 2.2, 4.3 and
# 9). Two translation units: the writer (`record` expression, optional `types` array, and the
# byte-identity of a module with no record) and the validator (type table, cycles, field rules, the
# three allowed positions, dotted refs, the unused warning).
tessera_add_test_executable(ir_record_writer_tests TEST ir_record_writer
    SOURCES ir_record_writer_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(ir_numeric_types_tests TEST ir_numeric_types
    SOURCES ir_numeric_types_tests.cpp
    LIBS tessera_ir)

# #1887 slice 5: the shared numeric expression type inference (C++ usual arithmetic conversions).
tessera_add_test_executable(ir_numeric_expr_type_tests TEST ir_numeric_expr_type
    SOURCES ir_numeric_expr_type_tests.cpp
    LIBS tessera_ir)

tessera_add_test_executable(ir_record_table_tests TEST ir_record_table
    SOURCES ir_record_table_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(ir_record_value_tests TEST ir_record_value
    SOURCES ir_record_value_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(ir_layering_tests TEST ir_layering
    SOURCES ir_layering_tests.cpp
    DEFS
        TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

tessera_add_test_executable(rules_hooks_tests TEST rules_hooks
    SOURCES rules_hooks_tests.cpp
    LIBS tessera_react_rules)

tessera_add_test_executable(rules_dom_substitutes_tests TEST rules_dom_substitutes
    SOURCES rules_dom_substitutes_tests.cpp
    LIBS tessera_lowering)

# ADR-120 decision 5: literal querySelector / getElementById / closest resolved against the component.
tessera_add_test_executable(rules_dom_queries_tests TEST rules_dom_queries
    SOURCES rules_dom_queries_tests.cpp
    LIBS tessera_lowering)

# ADR-104 decision 2 (issue #1524): `useAsyncEffect` through parse, rules and lowering.
tessera_add_test_executable(lowering_async_effect_tests TEST lowering_async_effect
    SOURCES lowering_async_effect_tests.cpp
    LIBS tessera_lowering)

# ADR-124 (issue #1571 slices 1 to 3): async handlers and promise chains through parse, rules and lowering.
tessera_add_test_executable(lowering_async_handler_tests TEST lowering_async_handler
    SOURCES lowering_async_handler_tests.cpp
    LIBS tessera_lowering)

# ADR-124 slice 6 (issue #1571): `Promise.all/race/allSettled` through parse, rules and lowering.
tessera_add_test_executable(lowering_async_join_tests TEST lowering_async_join
    SOURCES lowering_async_join_tests.cpp
    LIBS tessera_lowering tessera_ir)

tessera_add_test_executable(rules_timing_api_tests TEST rules_timing_api
    SOURCES rules_timing_api_tests.cpp
    LIBS tessera_react_rules)

# ADR-066 item 4: the `useReducer` form, which is defined by a module-scope helper and the type
# aliases beside it rather than by the component body alone.
tessera_add_test_executable(rules_reducer_tests TEST rules_reducer
    SOURCES rules_reducer_tests.cpp
    LIBS tessera_react_rules)

tessera_add_test_executable(rules_arrows_tests TEST rules_arrows
    SOURCES rules_arrows_tests.cpp
    LIBS tessera_react_rules)

tessera_add_test_executable(rules_effect_deps_tests TEST rules_effect_deps
    SOURCES rules_effect_deps_tests.cpp
    LIBS tessera_react_rules)

# ADR-104 (issue #1526): timers in an inline effect body.
tessera_add_test_executable(rules_timer_tests TEST rules_timer
    SOURCES rules_timer_tests.cpp
    LIBS tessera_react_rules)

# Issue #829: `useMemo`/`useCallback` dependency lists are compared with the inferred set and warn
# on a mismatch (never an error), unlike the exact `useEffect` rule above.
tessera_add_test_executable(rules_memo_deps_tests TEST rules_memo_deps
    SOURCES rules_memo_deps_tests.cpp
    LIBS tessera_react_rules)

tessera_add_test_executable(rules_concurrent_tests TEST rules_concurrent
    SOURCES rules_concurrent_tests.cpp
    LIBS tessera_react_rules Threads::Threads)

tessera_add_test_executable(rules_layering_tests TEST rules_layering
    SOURCES rules_layering_tests.cpp
    DEFS
        TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

tessera_add_test_executable(scene_graph_tests TEST scene_graph
    SOURCES scene_graph_tests.cpp
    LIBS tessera_scene)

# Issue #1487: tearing down a scene hundreds of thousands deep must not recurse once per level.
tessera_add_test_executable(scene_deep_teardown_tests TEST scene_deep_teardown
    SOURCES scene_deep_teardown_tests.cpp
    LIBS tessera_scene)

# Issue #1487 follow-on: add_child/insert_child refuse insertions past kMaxSceneDepth, so the
# recursive whole-scene walks are bounded by construction. Builds its chain through the public
# API at cap+50 rather than by hand.
tessera_add_test_executable(scene_depth_cap_tests TEST scene_depth_cap
    SOURCES scene_depth_cap_tests.cpp
    LIBS tessera_scene)

# hit_test_deep maps the point one level at a time and prunes by the cached subtree paint box. A
# differential test against the unpruned algorithm over random trees, plus the cases pruning could
# get wrong (children outside the parent, shadows, unbounded text, transforms, a stale cache).
tessera_add_test_executable(scene_hit_test_prune_tests TEST scene_hit_test_prune
    SOURCES scene_hit_test_prune_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(scene_world_transform_tests TEST scene_world_transform
    SOURCES scene_world_transform_tests.cpp
    LIBS tessera_scene)

# Node::clear_subtree_dirty (DirtyPass::clear) must leave every node as the per-node clear_dirty walk
# it replaced did, on the cleared subtree and on its ancestors.
tessera_add_test_executable(scene_dirty_clear_tests TEST scene_dirty_clear
    SOURCES scene_dirty_clear_tests.cpp
    LIBS tessera_scene)

# The small value types Node is composed of: each owns its values and reports "changed".
tessera_add_test_executable(node_parts_tests TEST node_parts
    SOURCES node_parts_tests.cpp
    LIBS tessera_scene)

# The sample framework-linking executable of the release gates (ADR-012, issue #219): it replaces
# the deleted `merger_tests` as the target `check_static_runtime.py`, `check_reproducible.py` and
# `release_rehearsal.py` build and inspect. Registered as a test too, so a broken probe fails the
# normal suite instead of only the release lanes.
tessera_add_test_executable(static_runtime_probe TEST static_runtime_probe_links
    SOURCES static_runtime_probe.cpp
    LIBS tessera_runtime tessera_scene tessera_css_tokenizer)

tessera_add_test_executable(input_dispatch_tests TEST input_dispatch
    SOURCES input_dispatch_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(input_router_tests TEST input_router
    SOURCES input_router_tests.cpp input_router_capture_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(click_synthesis_tests TEST click_synthesis
    SOURCES click_synthesis_tests.cpp
    LIBS tessera_scene)

# ADR-100: a binding's read-only event may still be asked to stop propagating.
tessera_add_test_executable(event_stop_propagation_tests TEST event_stop_propagation
    SOURCES event_stop_propagation_tests.cpp
    LIBS tessera_scene)

# Focus/Blur bindings bubble to a wrapper (the Tooltip trigger), and so do key bindings.
tessera_add_test_executable(event_focus_bubble_tests TEST event_focus_bubble
    SOURCES event_focus_bubble_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(double_click_tests TEST double_click
    SOURCES double_click_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(wheel_long_press_tests TEST wheel_long_press
    SOURCES wheel_long_press_tests.cpp
    LIBS tessera_input_pump)

tessera_add_test_executable(focus_tests TEST focus
    SOURCES focus_tests.cpp
    LIBS tessera_scene)

# Focus scope (trap and restore) and roving focus (issue #236), headless through the InputRouter.
tessera_add_test_executable(focus_scope_tests TEST focus_scope
    SOURCES focus_scope_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(menubar_activation_tests TEST menubar_activation
    SOURCES menubar_activation_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(focus_tab_order_tests TEST focus_tab_order
    SOURCES focus_tab_order_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(focus_policy_tests TEST focus_policy
    SOURCES focus_policy_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(focus_style_tests TEST focus_style
    SOURCES focus_style_tests.cpp
    LIBS tessera_style_stylesheet)

# The ring is for keyboard focus only (interaction-defaults-v1 section 8), and the library frames
# that draw it for their input follow.
tessera_add_test_executable(focus_ring_modality_tests TEST focus_ring_modality
    SOURCES focus_ring_modality_tests.cpp
    LIBS tessera_style_stylesheet)
target_compile_definitions(focus_ring_modality_tests PRIVATE
    TESSERA_INPUT_GROUP_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/input-group.css"
    TESSERA_NUMBER_INPUT_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/number-input.css")

# :focus-within (issue #1306): selector, matcher, @supports and the FocusManager ancestor chain.
tessera_add_test_executable(focus_within_tests TEST focus_within
    SOURCES focus_within_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(scene_style_metadata_tests TEST scene_style_metadata
    SOURCES scene_style_metadata_tests.cpp
    LIBS tessera_style_stylesheet)

# The app runtime's frame-hook list and mount helper (issue #1238); header-only, no window.
tessera_add_test_executable(app_frame_hooks_tests TEST app_frame_hooks
    SOURCES app_frame_hooks_tests.cpp
    LIBS tessera_app tessera_testing)

tessera_add_test_executable(app_host_tests TEST app_host
    SOURCES app_host_tests.cpp
    LIBS tessera_app tessera_runtime)

# The Phase 1 production-diagnostics record: one FrameDiagnosticsSample per end_frame, stage
# durations under a ManualClock, the allocation-hook differencing, and the layout text cache's
# counters in the perf registry (docs/design/perf-diagnostics-wiring.md).
tessera_add_test_executable(app_host_diagnostics_tests TEST app_host_diagnostics
    SOURCES app_host_diagnostics_tests.cpp
    LIBS tessera_app tessera_runtime)

# A host built over an ALREADY SETTLED tree must still paint its first frame (the Android fold
# defect, docs/guides/android-lane.md section 3.19). Destroying and recreating the surface rebuilds
# the host around the shell's live scene, whose nodes are clean, so a damage-only first frame planned
# nothing and the window stayed black. Headless: ManualClock, a counting paint sink.
tessera_add_test_executable(app_host_repaint_tests TEST app_host_repaint
    SOURCES app_host_repaint_tests.cpp
    LIBS tessera_app tessera_runtime)

# A state-driven custom property through the production host frame (ADR-113 follow-up, issue #1534):
# a colour property repaints with no layout pass, a width property runs exactly one, an unchanged
# value idles. Headless.
tessera_add_test_executable(app_host_custom_property_tests TEST app_host_custom_property
    SOURCES app_host_custom_property_tests.cpp
    LIBS tessera_app tessera_runtime)

# Notched-wheel smoothing and the overlay scrollbar through the host's frame (issue #1274): the move
# and the thumb's hold and fade keep the loop awake, then it returns to zero frames. Headless.
tessera_add_test_executable(app_host_scroll_tests TEST app_host_scroll
    SOURCES app_host_scroll_tests.cpp
    LIBS tessera_app tessera_runtime)

# `position: sticky`: flow position, the shift per inset, the containing block limit, hit testing
# and damage after a scroll, through the host's frame.
tessera_add_test_executable(app_host_sticky_tests TEST app_host_sticky
    SOURCES app_host_sticky_tests.cpp
    LIBS tessera_app tessera_runtime)

# What is painted while a transform moves, and that the redraw plan covers it (Voyage V-54).
tessera_add_test_executable(app_host_motion_paint_tests TEST app_host_motion_paint
    SOURCES app_host_motion_paint_tests.cpp
    LIBS tessera_app tessera_runtime tessera_testing)

# Born-parked rows (ADR-087): the first layout of a `content-visibility: auto` list builds the row
# shells only, a wake above the viewport does not move what is in view, scrollIntoView wakes a row.
tessera_add_test_executable(born_parked_tests TEST born_parked
    SOURCES born_parked_tests.cpp
    LIBS tessera_app tessera_runtime)

# The scrollbar hold as a timer wake source (#1404): the loop parks during the hold.
tessera_add_test_executable(app_host_scroll_timer_tests TEST app_host_scroll_timer
    SOURCES app_host_scroll_timer_tests.cpp
    LIBS tessera_app tessera_runtime)

# The incremental style and layout paths against a from-scratch pass, over seeded random insert,
# remove, move, class and inline-style changes (AppHost::verify_incremental). Headless.
tessera_add_test_executable(structure_fuzz_tests TEST structure_fuzz
    SOURCES structure_fuzz_tests.cpp
    LIBS tessera_app tessera_runtime)

# The ADR-041 settle loop wired into a real AppHost (issue #693): a `@container` rule that crosses a
# condition re-styles in the same tick as the resize, a resize inside one condition costs no engine
# round, a stylesheet without `@container` pays nothing, and the round budget terminates a
# self-sizing rule instead of hanging the frame. Headless: ManualClock, null paint sink.
tessera_add_test_executable(layout_settle_host_tests TEST layout_settle_host
    SOURCES layout_settle_host_tests.cpp
    LIBS tessera_app tessera_runtime)

# The layout-unchanged gate's acceptance (issue #735, slice A): a frame whose layout pass the gate
# skipped must be byte-identical to a cold layout of the same inputs, over a randomized edit
# sequence that covers every layout input source (longhands, text, shape, viewport).
tessera_add_test_executable(layout_gate_tests TEST layout_gate
    SOURCES layout_gate_tests.cpp layout_gate_scene.cpp
    LIBS tessera_app tessera_runtime)

# A window resize restyles the root node alone and keeps the tree, the layout input and the pipeline:
# same boxes and paint as a cold host at that size, with no whole-tree rebuild.
add_executable(resize_incremental_tests resize_incremental_tests.cpp)
target_link_libraries(resize_incremental_tests PRIVATE tessera_app tessera_runtime)
add_test(NAME resize_incremental COMMAND resize_incremental_tests)

# list-style-position: inside through the host: layout reserves the marker's box, paint draws into it.
add_executable(list_inside_host_tests list_inside_host_tests.cpp)
target_link_libraries(list_inside_host_tests PRIVATE tessera_app tessera_runtime)
add_test(NAME list_inside_host COMMAND list_inside_host_tests)

# The retained layout input's reuse (src/app/layout_input_reuse.hpp): a text change the layout pass
# never saw must not survive into the next pass.
add_executable(layout_input_reuse_tests
    layout_input_reuse_tests.cpp
    layout_gate_scene.cpp)

target_include_directories(layout_input_reuse_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(layout_input_reuse_tests PRIVATE tessera_app tessera_runtime)
target_compile_features(layout_input_reuse_tests PRIVATE cxx_std_23)

add_test(NAME layout_input_reuse COMMAND layout_input_reuse_tests)

# A keyed list reorder through the host (the "sort 3000 rows" probe): the retained layout input of a
# row that only moved is kept, and the boxes equal a layout from scratch.
add_executable(layout_retained_reorder_tests
    layout_retained_reorder_tests.cpp
    layout_gate_scene.cpp)

target_link_libraries(layout_retained_reorder_tests PRIVATE tessera_app tessera_runtime)
target_compile_features(layout_retained_reorder_tests PRIVATE cxx_std_23)

add_test(NAME layout_retained_reorder COMMAND layout_retained_reorder_tests)

# The scoped scene sync (issue #735, slice B): a walk that visits only the restyled subtrees must
# leave the scene in exactly the state the full walk does, including the `glass_subtree` refold on
# every ancestor.
tessera_add_test_executable(scoped_sync_tests TEST scoped_sync
    SOURCES scoped_sync_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_stylesheet)

# Paint borrows the metrics source's line boxes rather than copying them per repaint.
tessera_add_test_executable(paint_text_borrow_tests TEST paint_text_borrow
    SOURCES paint_text_borrow_tests.cpp
    LIBS tessera_paint tessera_style_assign)

# A memo hit restyles a node without touching the heap.
tessera_add_test_executable(style_match_allocation_tests TEST style_match_allocation
    SOURCES style_match_allocation_tests.cpp
    LIBS tessera_style_stylesheet)
tessera_allow_allocator_override(style_match_allocation_tests)

# SyncMemo's walk bracket: sweep drops exactly the untouched entries, and a walk that touched all of
# them skips the scan without keeping a stale one.
tessera_add_test_executable(sync_memo_tests TEST sync_memo
    SOURCES sync_memo_tests.cpp
    LIBS tessera_paint tessera_style_stylesheet)

# The keyed-list reconcile index of generated code: same slot a linear scan would pick, in O(1).
tessera_add_test_executable(list_reconcile_tests TEST list_reconcile
    SOURCES list_reconcile_tests.cpp
    LIBS tessera_paint)

# The host half of issue #187's acceptance: "the host updates reducedMotion and the media queries".
# It drives the real AppHost with a media-independent prepared sheet (ADR-048's resolve step) and
# asserts both `reducedMotion` reaching the animation/spring runtimes and the
# `prefers-color-scheme`/`prefers-reduced-motion` evaluation moving with `set_appearance`, plus the
# fake window's normalized ThemeChanged/SystemSettingsChanged seam. Deterministic: ManualClock,
# ManualExecutor-free, no bus, no desktop.
add_executable(app_host_appearance_tests
    app_host_appearance_tests.cpp)

target_link_libraries(app_host_appearance_tests PRIVATE
    tessera_app
    tessera_runtime
    tessera_harness_testing)

add_test(NAME app_host_appearance COMMAND app_host_appearance_tests)

# The framework window shell (ADR-044, docs/specs/window-chrome-v1.md): the platform-neutral model
# (tokens, manifest record, config reader, decision, geometry) and the WindowChrome title bar mounted
# in a real AppHost (layout, glyph state, accessibility nodes). Deterministic, display-free.
tessera_add_test_executable(window_chrome_tests TEST window_chrome
    SOURCES window_chrome_tests.cpp
    LIBS tessera_app tessera_runtime)

add_executable(app_host_chrome_tests
    app_host_chrome_tests.cpp)

target_link_libraries(app_host_chrome_tests PRIVATE
    tessera_app
    tessera_runtime
    tessera_accessibility
    tessera_harness_testing)

add_test(NAME app_host_chrome COMMAND app_host_chrome_tests)

# ADR-074: @media (device-posture) and the viewport-segment features answer from the fold in the
# window metrics. Drives the real AppHost: the cascade re-resolves when a fold answer moves, never
# for a changing hinge angle or rectangle, and a resize keeps the fold answers.
add_executable(app_host_fold_media_tests
    app_host_fold_media_tests.cpp)

target_link_libraries(app_host_fold_media_tests PRIVATE
    tessera_app
    tessera_runtime
    tessera_harness_testing)

add_test(NAME app_host_fold_media COMMAND app_host_fold_media_tests)

# ADR-074 `env()` in the host: the variables follow the window metrics, and the cascade re-resolves
# only for a variable a sheet reads.
add_executable(app_host_environment_tests
    app_host_environment_tests.cpp)

target_link_libraries(app_host_environment_tests PRIVATE
    tessera_app
    tessera_runtime
    tessera_harness_testing)

add_test(NAME app_host_environment COMMAND app_host_environment_tests)

# AppHost registration forwarding (ADR-135): a borrower registers a TickHost and node paint hooks
# on the public host; the registrations tick/paint through begin_frame/paint_scene and survive a
# resize because the pipeline is retargeted in place rather than rebuilt.
add_executable(app_host_registration_tests
    app_host_registration_tests.cpp)

target_link_libraries(app_host_registration_tests PRIVATE
    tessera_app
    tessera_runtime
    tessera_harness_testing
    tessera_motion_figure_host)

add_test(NAME app_host_registration COMMAND app_host_registration_tests)

# Embedded stylesheet registration (issue #81, ADR-048): blobs load in table (import-graph) order,
# a later sheet wins an equal cascade key, and a corrupt blob is reported and skipped. Painting goes
# through a deterministic CPU sink; no GPU, font or wall clock.
tessera_add_test_executable(app_host_stylesheet_tests TEST app_host_stylesheet
    SOURCES app_host_stylesheet_tests.cpp
    LIBS tessera_app tessera_runtime)

# The capture rig's sheet selection (issue #1251): a PreparedStyleSheet resolves @media against the
# capture rectangle and re-resolves on a breakpoint crossing, where a CompiledStyleSheet keeps its
# frozen default-context answer. Deterministic AppHost only; the painted pixels are the GPU test's
# (app_window_prepared_sheet).
tessera_add_test_executable(app_capture_prepared_sheet_tests TEST app_capture_prepared_sheet
    SOURCES app_capture_prepared_sheet_tests.cpp
    LIBS tessera_app tessera_runtime)

# The capture rig's animation advance (issue #1744): `advance_seconds` steps begin_frame in 60 Hz
# frames, and a CSS @keyframes animation must sample at that accumulated time. Driven through a
# real AppHost with no GPU: the runtime elapsed and the pipeline's interpolation view are the
# deterministic witnesses, where pixels would need lavapipe.
tessera_add_test_executable(app_capture_animation_tests TEST app_capture_animation
    SOURCES app_capture_animation_tests.cpp
    LIBS tessera_app tessera_runtime)

# Position (FLIP) `layout-animation` through the production host frame (ADR-139, issue #1809
# slice 1): removal and keyed-reorder slides, retarget on interruption, the final layout at the
# commit, reduced motion and resize landing at once. ManualClock, no GPU.
tessera_add_test_executable(layout_animation_position_tests TEST layout_animation_position
    SOURCES layout_animation_position_tests.cpp
    LIBS tessera_app tessera_runtime)

# `layout-animation: size` (element-transitions-v1.md section 3.7, issue #1809 slice 2): grow,
# collapse with sibling reflow, retarget, the laid-out node budget and its diagnostic, the CSS
# layout-property opt-in, and the instant paths. ManualClock, no GPU.
tessera_add_test_executable(layout_animation_size_tests TEST layout_animation_size
    SOURCES layout_animation_size_tests.cpp
    LIBS tessera_app tessera_runtime tessera_diagnostics)

# The #1809 remainder signals (element-transitions-v1.md sections 3.6, 3.7 and 6): a view-transition
# update lands at once, the snap seam for a hidden window, and the low-power signal (position kept,
# size dropped). ManualClock, no GPU.
tessera_add_test_executable(layout_animation_signal_tests TEST layout_animation_signal
    SOURCES layout_animation_signal_tests.cpp
    LIBS tessera_app tessera_runtime)

# Embedded theme asset registration (issue #81, ADR-048): the host loads the generated blob, injects
# only the active theme's tokens, switches themes and rejects a corrupt blob without losing the
# current theme. Painting goes through a deterministic CPU sink; no GPU, font or wall clock.
tessera_add_test_executable(app_host_theme_tests TEST app_host_theme
    SOURCES app_host_theme_tests.cpp
    LIBS tessera_app tessera_runtime)

# A theme switch runs declared color transitions (stylesheet-v1.md section 9.2).
tessera_add_test_executable(app_host_theme_transition_tests TEST app_host_theme_transition
    SOURCES app_host_theme_transition_tests.cpp
    LIBS tessera_app tessera_runtime)

# The window driver's runtime-config mapping (docs/specs/runtime-config-v1.md section 6.2): the two
# wired keys map onto the frame pipeline's interpolation switch and the occluded/minimized pause
# policy, the mapped defaults match RuntimeConfig{} field by field, and the mapped pipeline config is
# driven through the paint seam. Pure CPU: no GPU, window or font.
add_executable(window_config_tests
    window_config_tests.cpp)

target_include_directories(window_config_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(window_config_tests PRIVATE tessera_app tessera_frame tessera_runtime)

add_test(NAME window_config COMMAND window_config_tests)

add_executable(window_overlay_tests
    window_overlay_tests.cpp)

target_include_directories(window_overlay_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(window_overlay_tests PRIVATE tessera_app tessera_diagnostics tessera_gpu)

add_test(NAME window_overlay COMMAND window_overlay_tests)

# The window's display-aware AA policy mapping (docs/design/display-aware-rendering.md sections 2, 5
# and 6): window metrics plus the renderer inputs resolve to an AaPolicy, the explicit switch and a
# golden/AA-off renderer pin `golden_aa_policy()`, and the power preset and MSAA rules reach the
# resolver. Pure CPU: no GPU, window or display.
add_executable(window_aa_policy_tests
    window_aa_policy_tests.cpp)

target_include_directories(window_aa_policy_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(window_aa_policy_tests PRIVATE tessera_app)

add_test(NAME window_aa_policy COMMAND window_aa_policy_tests)

# Adaptive quality (docs/design/performance.md section 6; runtime-config-v1.md 5.7 and 6.2): the
# deterministic controller's thresholds, clamps, disabled paths, hysteresis and determinism, plus the
# host wiring that feeds it one observed frame at a time and records a change - not a raw frame time
# - in frame diagnostics. Pure CPU: no GPU, window or wall clock.
add_executable(adaptive_quality_tests
    adaptive_quality_tests.cpp)

target_include_directories(adaptive_quality_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/runtime)

target_link_libraries(adaptive_quality_tests PRIVATE
    tessera_app
    tessera_runtime)

add_test(NAME adaptive_quality COMMAND adaptive_quality_tests)

# The adaptive-quality stage of AppHost (god-type audit slice 10): the frame-time selection, its
# diagnostics recording, and the two application rules a decision implies -- a reduced-effects flip
# requests exactly one full repaint, a paused-animations flip marks the loop dirty exactly once.
# Driven with a fake context, so no host, window or GPU.
add_executable(app_quality_stage_tests
    app_quality_stage_tests.cpp)

target_include_directories(app_quality_stage_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app
    ${PROJECT_SOURCE_DIR}/src/runtime)

target_link_libraries(app_quality_stage_tests PRIVATE
    tessera_app
    tessera_runtime)

add_test(NAME app_quality_stage COMMAND app_quality_stage_tests)

# GPU frame-time signal (docs/design/performance.md section 6.1): the timestamp interval arithmetic
# (period, 64-bit wraparound, zero/absurd delta and unusable period), the capability gate with a fake
# probe (usable -> GPU, any missing fact -> CPU), and the host wiring that feeds the controller the
# GPU interval when present and the CPU time otherwise while recording which source ran. Pure CPU:
# no GPU, window or wall clock. The real Vulkan query pair needs a device and is unverified here.
add_executable(gpu_frame_time_tests
    gpu_frame_time_tests.cpp)

target_include_directories(gpu_frame_time_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/runtime)

target_link_libraries(gpu_frame_time_tests PRIVATE
    tessera_app
    tessera_runtime)

add_test(NAME gpu_frame_time COMMAND gpu_frame_time_tests)

# The two WindowHost::Impl state clusters extracted by the god-type audit slice 9: the GPU frame-time
# probe (capability gate, source selection, counted fallbacks, reset across a device loss) and the
# adaptive render-scale targets (one per slot, reuse while the extent lasts, release per generation).
# Pure CPU with the null backend: no window, no wall clock.
add_executable(window_state_clusters_tests
    window_state_clusters_tests.cpp)

target_include_directories(window_state_clusters_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(window_state_clusters_tests PRIVATE
    tessera_app
    tessera_rhi_null
    tessera_runtime)

add_test(NAME window_state_clusters COMMAND window_state_clusters_tests)

# The window driver stops after a bounded run of frame failures instead of spinning or hanging.
tessera_add_test_executable(app_frame_guard_tests TEST app_frame_guard
    SOURCES app_frame_guard_tests.cpp
    LIBS tessera_app)

# ADR-083 damage-only composite bookkeeping (src/app/composite_damage.hpp): what each swapchain
# image misses since it was last written.
add_executable(app_composite_damage_tests
    app_composite_damage_tests.cpp)

target_link_libraries(app_composite_damage_tests PRIVATE tessera_app)
target_include_directories(app_composite_damage_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

add_test(NAME app_composite_damage COMMAND app_composite_damage_tests)

# The benchmark report: present-interval percentiles and the one-line JSON in the schema of the Qt
# reference apps (docs/design/benchmark-vs-qt.md).
tessera_add_test_executable(app_bench_report_tests TEST app_bench_report
    SOURCES app_bench_report_tests.cpp
    LIBS tessera_app)

# The window driver idles on the pacer deadline (never a fixed sleep), never sleeps past it, and
# presents only frames whose damage plan has regions.
tessera_add_test_executable(app_idle_tests TEST app_idle
    SOURCES app_idle_tests.cpp
    LIBS tessera_app tessera_runtime)

# The activity guard beside IdlePolicy (appfw-vs-gpui section 9 item 4): refcounted
# "do not suspend while this runs" holds, the pure park join, snapshot/diagnostics output, and
# a bounded contention smoke. Deterministic counts only - no wall clock.
tessera_add_test_executable(app_activity_tests TEST app_activity
    SOURCES app_activity_tests.cpp
    LIBS tessera_app tessera_runtime tessera_diagnostics)

# Bounded device-loss recovery policy: a transient loss recovers once, a persistent loss stops after
# the explicit attempt budget instead of retrying forever.
tessera_add_test_executable(app_recovery_policy_tests TEST app_recovery_policy
    SOURCES app_recovery_policy_tests.cpp
    LIBS tessera_app)

# Input through the window pump: hover/active, click synthesis and typed text on the generated Demo.
# The generated demo target only exists on host builds.
if (TARGET tessera_compiler_demo)
    add_executable(app_input_tests
        app_input_tests.cpp)
    target_link_libraries(app_input_tests PRIVATE
        tessera_app
        tessera_compiler_demo
        tessera_input_pump
        tessera_paint)
    add_test(NAME app_input COMMAND app_input_tests)
endif()

tessera_add_test_executable(scene_dirty_tests TEST scene_dirty
    SOURCES scene_dirty_tests.cpp
    LIBS tessera_scene)

# ADR-094 (Proposed) prototype: the fluent builder produces the hand-written tree.
tessera_add_test_executable(node_builder_tests TEST node_builder
    SOURCES node_builder_tests.cpp
    LIBS tessera_scene)

# ADR-149 Phase 0: a static component tree as a constexpr row table.
tessera_add_test_executable(component_template_tests TEST component_template
    SOURCES component_template_tests.cpp
    LIBS tessera_scene)

add_executable(input_router_hover_target_tests
    input_router_hover_target_tests.cpp)

target_link_libraries(input_router_hover_target_tests PRIVATE tessera_scene)

target_compile_features(input_router_hover_target_tests PRIVATE cxx_std_23)

add_test(NAME input_router_hover_target COMMAND input_router_hover_target_tests)

add_executable(scroll_registry_tests
    scroll_registry_tests.cpp)

target_link_libraries(scroll_registry_tests PRIVATE tessera_scene)

target_compile_features(scroll_registry_tests PRIVATE cxx_std_23)

add_test(NAME scroll_registry COMMAND scroll_registry_tests)

tessera_add_test_executable(state_batch_tests TEST state_batch
    SOURCES state_batch_tests.cpp
    LIBS tessera_scene)
tessera_allow_allocator_override(state_batch_tests)

tessera_add_test_executable(update_scheduler_tests TEST update_scheduler
    SOURCES update_scheduler_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(update_scheduler_after_flush_tests TEST update_scheduler_after_flush
    SOURCES update_scheduler_after_flush_tests.cpp
    LIBS tessera_scene)

add_executable(node_size_tests
    node_size_tests.cpp)

target_link_libraries(node_size_tests PRIVATE tessera_scene)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(node_size_tests)

add_test(NAME node_size COMMAND node_size_tests)

# The shared text helpers (issue #733): header-only, so this target exists to compile and exercise
# them on every lane. It links no library: the helper supplies the public include path.
tessera_add_test_executable(text_util_tests TEST text_util
    SOURCES text_util_tests.cpp
    LIBS)

# The shared generator write helper: header-only, writes a file only when its bytes change.
tessera_add_test_executable(write_if_changed_tests TEST write_if_changed
    SOURCES write_if_changed_tests.cpp
    LIBS)

# The paint cache's per-op size budget (issue #731): the assertions are compile-time, so this target
# exists to compile them on every lane.
tessera_add_test_executable(paint_op_size_tests TEST paint_op_size
    SOURCES paint_op_size_tests.cpp
    LIBS tessera_paint)

# The resolved background-image value's size budget (issue #731): the assertions are compile-time, so
# this target exists to compile them on every lane.
tessera_add_test_executable(background_layer_size_tests TEST background_layer_size
    SOURCES background_layer_size_tests.cpp
    LIBS)

# The internal-padding budget of issue #731: the assertions are compile-time, so this target exists
# to compile them on every lane.
tessera_add_test_executable(padding_size_tests TEST padding_size
    SOURCES padding_size_tests.cpp
    LIBS tessera_runtime tessera_scene)

# BoxedOptional: the pointer-sized optional PaintData keeps its gradient and decoration in.
tessera_add_test_executable(boxed_optional_tests TEST boxed_optional
    SOURCES boxed_optional_tests.cpp
    LIBS tessera_scene)

# Cache-line layout invariants (security review findings C1, C2, C3, C7): the assertions are
# compile-time, so this target exists to compile them on every lane.
add_executable(cache_line_tests
    cache_line_tests.cpp)

target_link_libraries(cache_line_tests PRIVATE tessera_input tessera_runtime tessera_diagnostics
    tessera_gpu)

add_test(NAME cache_line COMMAND cache_line_tests)

add_executable(style_coverage_tests
    style_coverage_tests.cpp)
target_link_libraries(style_coverage_tests PRIVATE tessera_codegen_driver tessera_lowering)

target_include_directories(style_coverage_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(style_coverage_tests PRIVATE tessera_ir tessera_style_stylesheet)

add_test(NAME style_coverage COMMAND style_coverage_tests)

tessera_add_test_executable(element_kind_tests TEST element_kind
    SOURCES element_kind_tests.cpp
    LIBS tessera_scene Threads::Threads)

tessera_add_test_executable(node_metadata_tests TEST node_metadata
    SOURCES node_metadata_tests.cpp
    LIBS tessera_scene tessera_style_stylesheet)

# ADR-086 slice 86d: AriaKey/AriaRole vocabulary, the role enum's order against a11y::Role, and
# the parsed boolean/enumerated aria state a node derives at set time.
tessera_add_test_executable(aria_state_tests TEST aria_state
    SOURCES aria_state_tests.cpp
    LIBS tessera_accessibility)

# The `NodeScroll`/`NodeMetadata` split (god-type audit section 3.1, steps 2-3): their own contracts
# - the dirty domain each mutation reports, the scroll clamp, and the node forwarders.
tessera_add_test_executable(node_views_tests TEST node_views
    SOURCES node_views_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(scene_event_binding_tests TEST scene_event_binding
    SOURCES scene_event_binding_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(scene_scroll_event_tests TEST scene_scroll_event
    SOURCES scene_scroll_event_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(context_menu_dispatch_tests TEST context_menu_dispatch
    SOURCES context_menu_dispatch_tests.cpp
    LIBS tessera_input_pump)

# Issue #1327: the AppHost/DefaultContextMenu integration -- a surviving context-menu request
# opens the default menu, Copy/Paste round-trip through the window clipboard, user-select:none
# and secure fields trim it, and a keyboard request anchors at the node centre.
add_executable(host_context_menu_tests
    host_context_menu_tests.cpp)

target_link_libraries(host_context_menu_tests PRIVATE tessera_app tessera_runtime tessera_text_edit
    tessera_hal_clipboard)

add_test(NAME host_context_menu COMMAND host_context_menu_tests)

tessera_add_test_executable(ref_scroll_tests TEST ref_scroll
    SOURCES ref_scroll_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(dirty_pass_tests TEST dirty_pass
    SOURCES dirty_pass_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(fixed_step_tests TEST fixed_step
    SOURCES fixed_step_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(clock_tests TEST clock
    SOURCES clock_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(hal_timer_tests TEST hal_timer
    SOURCES hal_timer_tests.cpp
    LIBS tessera_runtime tessera_hal_timer)

# ADR-147 decision 2 (issue #1859): the io_uring arm of cancellable file I/O. The suite passes on a
# host without io_uring: the io_uring-specific cases skip at runtime, and the counted-fallback case
# always runs. The internal headers are included so the real platform functions and the probe seam
# are exercised directly rather than through a fake.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    tessera_add_test_executable(hal_filesystem_io_uring_tests TEST hal_filesystem_io_uring
        SOURCES hal_filesystem_io_uring_tests.cpp
        LIBS tessera_hal_filesystem tessera_runtime
        INCLUDES
            ${PROJECT_SOURCE_DIR}/src/hal/filesystem
            ${PROJECT_SOURCE_DIR}/src/platform/linux
        DEFS
            TESSERA_HAS_IO_URING=1
            TESSERA_IO_URING_SCRATCH_DIR="${PROJECT_BINARY_DIR}/io-uring-scratch")
endif()

add_executable(window_metrics_tests
    window_metrics_tests.cpp)

target_include_directories(window_metrics_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/include)

add_test(NAME window_metrics COMMAND window_metrics_tests)

# Full-screen state machine and caption hit regions (#232), the platform-neutral half. Pure CPU and
# display-free: the Win32/X11 backends are covered by window_win32/window_x11 and lavapipe smoke.
tessera_add_test_executable(window_fullscreen_tests TEST window_fullscreen
    SOURCES window_fullscreen_tests.cpp
    LIBS tessera_hal_window)

# The normalized OS event model (docs/specs/os-events-v1.md sections 2-3, ADR-023 rules 5 and 7):
# display-capability value rules and fallbacks, event-reason merging, the taxonomy's category/order/
# coalescing/wake rules, the sequential staleness rule, and the total window-path mapping.
# Pure CPU and display-free, so it runs identically on the Windows and Linux gating lanes.
tessera_add_test_executable(os_event_tests TEST os_event
    SOURCES os_event_tests.cpp os_event_pressure_tests.cpp
    LIBS tessera_hal_window)

# The X11/Wayland subpixel sources -> PixelGeometry (issue #504). Pure CPU and display-free.
tessera_add_test_executable(subpixel_geometry_tests TEST subpixel_geometry
    SOURCES subpixel_geometry_tests.cpp
    LIBS tessera_hal_window)

# The CSS cursor grammar and its diagnostics (issue #191, window-chrome-v1.md section 8.5). Pure CPU
# and display-free: the real native cursor is covered by window_win32/window_x11 and the fake round
# trip by window_cursor_fake.
tessera_add_test_executable(window_cursor_tests TEST window_cursor
    SOURCES window_cursor_tests.cpp
    LIBS tessera_style_stylesheet)

# The OS appearance model and the freedesktop settings-portal rules (issue #187, os-events-v1.md
# sections 2 and 5): the normalized color-scheme/reduced-motion snapshot and its documented
# fallbacks with assumption bits, the portal value mapping (including the enable-animations
# inversion), the `Read` reply and `SettingChanged` decoders built with the real message writer, and
# the GTK settings.ini fallback. Pure CPU with no bus, socket, clock or desktop, so it runs
# identically on the Windows and Linux gating lanes; the live portal path is covered by
# `appearance_portal` over a deterministic loopback bus.
tessera_add_test_executable(hal_appearance_tests TEST hal_appearance
    SOURCES hal_appearance_tests.cpp
    LIBS tessera_hal_window tessera_dbus)

if (WIN32)
    add_executable(window_win32_tests
        window_win32_tests.cpp)

    target_link_libraries(window_win32_tests PRIVATE tessera_hal_window tessera_hal_platform)

    add_test(NAME window_win32 COMMAND window_win32_tests)

    # The custom title bar's non-client hit-test table (window-chrome-v1.md section 8.1), over the
    # display-free resolver in the HAL's private Win32 header.
    add_executable(window_caption_win_tests
        window_caption_win_tests.cpp)

    target_link_libraries(window_caption_win_tests PRIVATE tessera_hal_window)
    target_include_directories(window_caption_win_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows)

    add_test(NAME window_caption_win COMMAND window_caption_win_tests)

    add_executable(window_win32_input_tests
        window_win32_input_tests.cpp
        window_win32_translation_tests.cpp)

    target_link_libraries(window_win32_input_tests PRIVATE tessera_hal_window tessera_hal_platform
        tessera_input)

    # The pure pointer/touch translation decisions are tested without an HWND or a device.
    target_include_directories(window_win32_input_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows)

    add_test(NAME window_win32_input COMMAND window_win32_input_tests)

    add_executable(win32_ime_tests
        win32_ime_tests.cpp)

    target_link_libraries(win32_ime_tests PRIVATE tessera_hal_window)

    # Pure IME translation decisions are tested without an HWND or an IME.
    target_include_directories(win32_ime_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows)

    add_test(NAME win32_ime COMMAND win32_ime_tests)

    # Dynamic Refresh Rate: the signal rate replaces the virtualized one, HWND-free.
    add_executable(win32_refresh_tests
        win32_refresh_tests.cpp)
    target_link_libraries(win32_refresh_tests PRIVATE tessera_hal_window)
    target_include_directories(win32_refresh_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows)
    add_test(NAME win32_refresh COMMAND win32_refresh_tests)

    # The TSF text store's document/selection/composition model (issue #1894), HWND-free.
    add_executable(win32_text_store_model_tests
        win32_text_store_model_tests.cpp)
    target_link_libraries(win32_text_store_model_tests PRIVATE tessera_hal_window)
    target_include_directories(win32_text_store_model_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows)
    add_test(NAME win32_text_store_model COMMAND win32_text_store_model_tests)

    add_executable(win32_text_store_tests
        win32_text_store_tests.cpp)
    target_link_libraries(win32_text_store_tests PRIVATE tessera_hal_window ole32 uuid)
    target_include_directories(win32_text_store_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows)
    add_test(NAME win32_text_store COMMAND win32_text_store_tests)

    add_executable(window_wait_tests
        window_wait_tests.cpp)

    target_link_libraries(window_wait_tests PRIVATE tessera_hal_window tessera_hal_platform)

    add_test(NAME window_wait COMMAND window_wait_tests)
endif()

if (TESSERA_X11_FOUND)
    add_executable(window_x11_tests
        window_x11_tests.cpp)

    target_link_libraries(window_x11_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform
        X11::X11)

    add_test(NAME window_x11 COMMAND window_x11_tests)

    # The raw per-window OS event filter (issue #1849): a consumed ClientMessage never becomes a
    # Close, an unconsumed one still does. Needs an X server (Xvfb in CI); skips without DISPLAY.
    add_executable(window_x11_raw_filter_tests
        window_x11_raw_filter_tests.cpp)

    target_link_libraries(window_x11_raw_filter_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform
        X11::X11)

    add_test(NAME window_x11_raw_filter COMMAND window_x11_raw_filter_tests)

    # Files dragged onto the window (XDND), with a second connection as the drag source. Needs an X
    # server; skips without DISPLAY.
    add_executable(window_x11_file_drop_tests
        window_x11_file_drop_tests.cpp)

    target_link_libraries(window_x11_file_drop_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform
        X11::X11)

    add_test(NAME window_x11_file_drop COMMAND window_x11_file_drop_tests)

    # A property that names a window which is gone must not end the process; skips without DISPLAY.
    add_executable(window_x11_stale_peer_tests
        window_x11_stale_peer_tests.cpp)

    target_link_libraries(window_x11_stale_peer_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform
        X11::X11)

    add_test(NAME window_x11_stale_peer COMMAND window_x11_stale_peer_tests)

    # Xft.rgba -> pixel_geometry end to end (issue #504); skips without an X server.
    add_executable(window_x11_subpixel_tests
        window_x11_subpixel_tests.cpp)

    target_link_libraries(window_x11_subpixel_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform
        X11::X11)

    add_test(NAME window_x11_subpixel COMMAND window_x11_subpixel_tests)

    add_executable(window_x11_input_tests
        window_x11_input_tests.cpp)

    target_link_libraries(window_x11_input_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform
        tessera_input
        X11::X11)

    add_test(NAME window_x11_input COMMAND window_x11_input_tests)

    # Real server-generated input through the XTEST extension (issue #10); needs libXtst.
    if (TARGET X11::Xtst)
        add_executable(window_x11_real_input_tests
            window_x11_real_input_tests.cpp)

        target_link_libraries(window_x11_real_input_tests PRIVATE
            tessera_hal_window
            tessera_hal_platform
            tessera_input
            X11::X11
            X11::Xtst)

        add_test(NAME window_x11_real_input COMMAND window_x11_real_input_tests)
        # XTEST drives the server's one pointer, focus and keymap: another test's window or input
        # on the same display would change what this one receives, and it theirs.
        set_tests_properties(window_x11_real_input PROPERTIES RUN_SERIAL TRUE)
    endif()
endif()

# Wayland window smoke (issue #155): open -> first configure -> redraw/close. Skips with a
# diagnostic on a box without a compositor (WAYLAND_DISPLAY unset or unreachable), so the same ctest
# entry is meaningful on a Wayland desktop, under a headless weston, and in CI where it skips.
if (TESSERA_WAYLAND_FOUND)
    add_executable(window_wayland_tests
        window_wayland_tests.cpp)

    target_link_libraries(window_wayland_tests PRIVATE
        tessera_hal_window
        tessera_hal_platform)

    add_test(NAME window_wayland COMMAND window_wayland_tests)

    # wl_output subpixel -> pixel_geometry against an in-process fake compositor (issue #504).
    # Needs libwayland-server, which is a separate dev package from the client library; without it
    # the test is not built and the mapper test still covers the enum.
    find_package(PkgConfig QUIET)
    if (PkgConfig_FOUND)
        pkg_check_modules(TESSERA_WAYLAND_SERVER QUIET wayland-server)
    endif()
    # The fake compositor also serves zwp_text_input_v3 (issue #1088), whose interface the window
    # library compiles from wayland-protocols; an older package without the XML skips these tests.
    if (TESSERA_WAYLAND_SERVER_FOUND AND EXISTS "${TESSERA_TEXT_INPUT_XML}")
        # window_wayland_displays covers the monitor list from the same fake compositor (issue #506).
        # window_wayland_input covers wl_seat pointer/keyboard normalization (issue #155 follow-up).
        # window_wayland_touch_cursor covers wl_touch and wp_cursor_shape_v1 (issue #1081).
        foreach (wl_test IN ITEMS window_wayland_subpixel window_wayland_displays
                 window_wayland_input window_wayland_touch_cursor window_wayland_text_input
                 window_wayland_file_drop)
            add_executable(${wl_test}_tests ${wl_test}_tests.cpp)

            target_include_directories(${wl_test}_tests PRIVATE
                ${TESSERA_WAYLAND_SERVER_INCLUDE_DIRS})
            target_link_directories(${wl_test}_tests PRIVATE
                ${TESSERA_WAYLAND_SERVER_LIBRARY_DIRS})
            target_link_libraries(${wl_test}_tests PRIVATE
                tessera_hal_window
                tessera_hal_platform
                ${TESSERA_WAYLAND_SERVER_LIBRARIES})

            add_test(NAME ${wl_test} COMMAND ${wl_test}_tests)
            if (TESSERA_WAYLAND_CURSOR_SHAPE_FOUND)
                target_compile_definitions(${wl_test}_tests PRIVATE
                    TESSERA_HAS_WAYLAND_CURSOR_SHAPE=1)
            endif()
        endforeach()
        # The text/layout/repeat cases compile their keymaps with libxkbcommon (issue #1075) and
        # are compiled out when it is absent (the fallback cases still run).
        if (TESSERA_XKB_FOUND)
            target_compile_definitions(window_wayland_input_tests PRIVATE TESSERA_TEST_XKB=1)
            target_include_directories(window_wayland_input_tests PRIVATE
                ${TESSERA_XKBCOMMON_INCLUDE_DIRS})
            target_link_directories(window_wayland_input_tests PRIVATE
                ${TESSERA_XKBCOMMON_LIBRARY_DIRS})
            target_link_libraries(window_wayland_input_tests PRIVATE ${TESSERA_XKBCOMMON_LIBRARIES})
        endif()
    else()
        message(STATUS "libwayland-server not found: Wayland fake-compositor tests disabled")
    endif()
    set_tests_properties(window_wayland PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")
endif()

# The pure Wayland seat rules (evdev codes, xkb mask, axis units) include no Wayland header.
add_executable(wayland_input_translation_tests
    wayland_input_translation_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/linux/window_wayland_input_translation.cpp)

target_link_libraries(wayland_input_translation_tests PRIVATE tessera_input)

target_include_directories(wayland_input_translation_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/linux)

add_test(NAME wayland_input_translation COMMAND wayland_input_translation_tests)

# Client-side key repeat schedule (issue #1075): pure and clocked by argument, so it runs on every
# platform.
add_executable(wayland_key_repeat_tests
    wayland_key_repeat_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/linux/window_wayland_key_repeat.cpp)
target_include_directories(wayland_key_repeat_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/linux)
add_test(NAME wayland_key_repeat COMMAND wayland_key_repeat_tests)

# The xkbcommon wrapper (keymap, layout keys, text, Compose, modifiers) needs only libxkbcommon and
# xkeyboard-config, not a compositor.
if (TESSERA_XKB_FOUND)
    add_executable(wayland_xkb_tests
        wayland_xkb_tests.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/linux/window_wayland_xkb.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/linux/x11_input_translation.cpp)
    target_compile_definitions(wayland_xkb_tests PRIVATE TESSERA_HAS_XKB=1)
    target_include_directories(wayland_xkb_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux ${TESSERA_XKBCOMMON_INCLUDE_DIRS})
    target_link_directories(wayland_xkb_tests PRIVATE ${TESSERA_XKBCOMMON_LIBRARY_DIRS})
    target_link_libraries(wayland_xkb_tests PRIVATE tessera_input ${TESSERA_XKBCOMMON_LIBRARIES})
    add_test(NAME wayland_xkb COMMAND wayland_xkb_tests)
endif()

# The pure X11 keysym/button/modifier mapping has no Xlib dependency, so it runs on every platform.
add_executable(x11_input_translation_tests
    x11_input_translation_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/linux/x11_input_translation.cpp)

target_link_libraries(x11_input_translation_tests PRIVATE tessera_input)

target_include_directories(x11_input_translation_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/linux)

add_test(NAME x11_input_translation COMMAND x11_input_translation_tests)

# The pure XInput2 rules (scroll valuators, touch slots, pen normalization) and the XIM pre-edit
# composition state machine have no Xlib dependency either, so they run on every platform too.
add_executable(x11_input_translation_xi2_tests
    x11_input_translation_xi2_tests.cpp
    x11_input_translation_xi2_ime_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/linux/x11_input_translation.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/linux/x11_xi2_translation.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/linux/x11_ime_composition.cpp)

target_link_libraries(x11_input_translation_xi2_tests PRIVATE tessera_input)

target_include_directories(x11_input_translation_xi2_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/linux)

add_test(NAME x11_xi2_translation COMMAND x11_input_translation_xi2_tests)

# IME spot mapping and change tracking (issue #55): header-only and Xlib-free.
add_executable(x11_ime_spot_tests
    x11_ime_spot_tests.cpp)

target_link_libraries(x11_ime_spot_tests PRIVATE tessera_hal_metrics)

target_include_directories(x11_ime_spot_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/linux)

add_test(NAME x11_ime_spot COMMAND x11_ime_spot_tests)

# Issue #1859 / ADR-147 decision 5: the loop also publishes one executor's per-lane health and
# counters into the diagnostics registry once per tick, with no allocation on that path.
tessera_add_test_executable(runtime_loop_tests TEST runtime_loop
    SOURCES runtime_loop_tests.cpp
    LIBS tessera_runtime tessera_diagnostics)
tessera_allow_allocator_override(runtime_loop_tests)

tessera_add_test_executable(runtime_loop_async_tests TEST runtime_loop_async
    SOURCES runtime_loop_async_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(runtime_device_recovery_tests TEST runtime_device_recovery
    SOURCES runtime_device_recovery_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(clip_math_tests TEST clip_math
    SOURCES clip_math_tests.cpp
    LIBS tessera_rhi)

# Android presentation family (VK_KHR_android_surface): the enumerator is additive, distinct from
# every desktop family, and `DeviceDesc` still defaults to Auto. Links only the RHI seam, so it runs
# on every lane including a null-backend build with no Vulkan SDK.
tessera_add_test_executable(android_surface_platform_tests TEST android_surface_platform
    SOURCES android_surface_platform_tests.cpp
    LIBS tessera_rhi)

# Android window backend (issue #189): the density arithmetic and the family enumerator. Links only
# the HAL window seam, so it runs on every lane; the extent/scale setters need a real ANativeWindow
# and are covered by the emulator lane.
tessera_add_test_executable(android_window_tests TEST android_window
    SOURCES hal/android_window_tests.cpp
    LIBS tessera_hal_window)

# Android input mapping rules (issue #189): pure over stable ABI constants, so it runs on every lane
# without an NDK or a device. The source lives under src/platform/android but includes no NDK header.
add_executable(android_input_tests
    hal/android_input_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_input_translation.cpp)

target_include_directories(android_input_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_input_tests PRIVATE tessera_input)

add_test(NAME android_input COMMAND android_input_tests)

# Android point-to-caret translation (issue #189, android-lane.md section 3.13): pure over plain
# numbers, so it runs on every lane without an NDK or a device. The box arithmetic - physical pixels
# to the content box, the padding, the density scale - is where a caret lands one character off.
add_executable(android_caret_tests
    hal/android_caret_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_caret_translation.cpp)

target_include_directories(android_caret_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_caret_tests PRIVATE tessera_text)

add_test(NAME android_caret COMMAND android_caret_tests)

# Android long-press and drag-to-select (issue #189, android-lane.md section 3.14): pure over plain
# numbers, so it runs on every lane without an NDK or a device. The thresholds (500 ms, 8 dp) and the
# transitions are the whole behaviour, and a wrong one turns every scroll into a selection.
add_executable(android_selection_tests
    hal/android_selection_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_selection_gesture.cpp)

target_include_directories(android_selection_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

add_test(NAME android_selection COMMAND android_selection_tests)

# Android clipboard text conversion (issue #189, android-lane.md section 3.16): pure over plain
# bytes, so it runs on every lane without an NDK or a device. The rule that bites is that a code
# point above U+FFFF is a SURROGATE PAIR, two UTF-16 units; one unit per code point turns every
# emoji into a mojibake box and makes every offset after it wrong.
add_executable(android_clipboard_text_tests
    hal/android_clipboard_text_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_clipboard_text.cpp)

target_include_directories(android_clipboard_text_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

add_test(NAME android_clipboard_text COMMAND android_clipboard_text_tests)

# Android window-metrics decode (issue #189): pure over plain numbers, so it runs on every lane
# without an NDK or a device. The source lives under src/platform/android but includes no Android
# header.
add_executable(android_metrics_tests
    hal/android_metrics_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_metrics_translation.cpp)

target_include_directories(android_metrics_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_metrics_tests PRIVATE tessera_hal_metrics)

add_test(NAME android_metrics COMMAND android_metrics_tests)

# Android accessibility mapping (issue #189): the role-to-class-name table and the action bits.
# Pure over the engine's own snapshot type, so it runs on every lane with no Android SDK and no
# device; the enabled inversion and the text-field value/label split are the reason it exists.
add_executable(android_a11y_tests
    hal/android_a11y_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_a11y_mapping.cpp)

target_include_directories(android_a11y_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_a11y_tests PRIVATE tessera_accessibility)

add_test(NAME android_a11y COMMAND android_a11y_tests)

# Java-MotionEvent translation (issue #189): the shell is a Java activity, so touch arrives as a
# MotionEvent rather than an AInputEvent. The mapping is pure over plain numbers, so it runs on
# every lane with no NDK, no JNI and no device.
add_executable(android_motion_tests
    hal/android_motion_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_motion_translation.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_input_translation.cpp)

target_include_directories(android_motion_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_motion_tests PRIVATE tessera_input)

add_test(NAME android_motion COMMAND android_motion_tests)

# Android IME translation (issue #189): the InputConnection callbacks mapped onto ui::InputEvent.
# Pure over UTF-16 code units and offsets, so it runs on every lane with no Android SDK and no
# device; the surrogate-pair and caret-offset conversions are the reason it exists.
add_executable(android_ime_tests
    hal/android_ime_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_ime_translation.cpp)

target_include_directories(android_ime_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_ime_tests PRIVATE tessera_input)

add_test(NAME android_ime COMMAND android_ime_tests)
# Fold decoding (issue #189): a flat fold is a seam, not a barrier, and that rule is the one most
# likely to be got wrong, so it gets its own executable and its own failure line.
add_executable(android_fold_tests
    hal/android_fold_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/android/android_metrics_translation.cpp)

target_include_directories(android_fold_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform/android)

target_link_libraries(android_fold_tests PRIVATE tessera_hal_metrics)

add_test(NAME android_fold COMMAND android_fold_tests)

tessera_add_test_executable(diagnostics_crash_tests TEST diagnostics_crash
    SOURCES diagnostics_crash_tests.cpp
    LIBS tessera_diagnostics)

tessera_add_test_executable(diagnostics_tests TEST diagnostics
    SOURCES diagnostics_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(diagnostics_log_tests TEST diagnostics_log
    SOURCES diagnostics_log_tests.cpp
    LIBS tessera_diagnostics)

tessera_add_test_executable(diagnostics_metrics_tests TEST diagnostics_metrics
    SOURCES diagnostics_metrics_tests.cpp
    LIBS tessera_diagnostics)

# The offscreen pool's observable fallback: counter, gauges and one warning per run
# (offscreen-layers.md section 5e). Pure CPU.
tessera_add_test_executable(diagnostics_offscreen_tests TEST diagnostics_offscreen
    SOURCES diagnostics_offscreen_tests.cpp
    LIBS tessera_diagnostics)

add_executable(memory_steady_state_tests
    memory_steady_state_tests.cpp)

target_link_libraries(memory_steady_state_tests PRIVATE tessera_diagnostics tessera_scene)

add_test(NAME memory_steady_state
    COMMAND memory_steady_state_tests
        ${PROJECT_SOURCE_DIR}/tests/golden/memory/steady_state.txt)

# The baseline is resident bytes per node measured on an uninstrumented Release build. A sanitizer
# build adds its own shadow memory and redzones to every allocation, so the number is a different
# claim, not a regression; the sanitizer presets exclude the label (CMakePresets.json).
set_tests_properties(memory_steady_state PROPERTIES LABELS uninstrumented_baseline)

tessera_add_test_executable(diagnostics_trace_tests TEST diagnostics_trace
    SOURCES diagnostics_trace_tests.cpp
    LIBS tessera_diagnostics tessera_runtime)

# Deterministic event stream through the production AppHost frame stages under ManualClock:
# style, layout, paint, frame zones with clock microseconds plus a GPU track complete event.
tessera_add_test_executable(tracer_frame_tests TEST tracer_frame
    SOURCES tracer_frame_tests.cpp
    LIBS tessera_app tessera_runtime tessera_diagnostics)

# Byte-level guarantee that the production profile ships no tracing code: the test reads the
# tessera_diagnostics archive and fails if the recorder's own markers are in it while
# TESSERA_ENABLE_TRACING=OFF (and proves it can see them when the option is ON). This is what turns
# "the linker happened to drop trace.obj" into a contract (ADR-022 decision 11).
add_executable(tracing_strip_tests
    tracing_strip_tests.cpp)

target_link_libraries(tracing_strip_tests PRIVATE tessera_diagnostics)

add_test(NAME tracing_strip COMMAND tracing_strip_tests $<TARGET_FILE:tessera_diagnostics>)

tessera_add_test_executable(diagnostics_overlay_tests TEST diagnostics_overlay
    SOURCES diagnostics_overlay_tests.cpp
    LIBS tessera_diagnostics)

tessera_add_test_executable(async_tests TEST async
    SOURCES async_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(completion_queue_tests TEST completion_queue
    SOURCES completion_queue_tests.cpp
    LIBS tessera_runtime)

add_executable(data_store_tests
    data_store_tests.cpp)

target_link_libraries(data_store_tests PRIVATE tessera_runtime)
tessera_allow_allocator_override(data_store_tests)

add_test(NAME data_store COMMAND data_store_tests)

tessera_add_test_executable(worker_executor_tests TEST worker_executor
    SOURCES worker_executor_tests.cpp
    LIBS tessera_runtime)

# Issue #1859: I/O lanes and bounded worker shutdown.
tessera_add_test_executable(worker_io_executor_tests TEST worker_io_executor
    SOURCES worker_io_executor_tests.cpp
    LIBS tessera_runtime)

# Issue #1859 / ADR-147 decision 5: continuous-writer back-pressure. ManualIoExecutor and
# ManualClock make the Normal/Elevated/Saturated decisions and their counters deterministic.
# The ctest name keeps it in the `io_health` family the issue's lane runs.
tessera_add_test_executable(io_backpressure_tests TEST io_health_backpressure
    SOURCES io_backpressure_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(task_tests TEST task
    SOURCES task_tests.cpp
    LIBS tessera_runtime)

# Issues #843, #845 and #842: an undroppable resume, cancellation reasons/linked sources/deadlines,
# and the one-wake-per-edge hook. Split from `task_tests` so neither file passes the 500-line limit.
tessera_add_test_executable(task_cancellation_tests TEST task_cancellation
    SOURCES task_cancellation_tests.cpp
    LIBS tessera_runtime)

# Issue #844: the task combinators (when_all/when_any/when_any_value) and the time helpers
# (delay/timeout), including the eager-cancellation wakeup they lean on. Split from `task_tests`
# so neither file passes the 500-line limit.
tessera_add_test_executable(task_combinator_tests TEST task_combinators
    SOURCES task_combinator_tests.cpp
    LIBS tessera_runtime)
# The time-based combinator tests (issue #844): delay, timeout and the eager-cancellation
# wakeup, split from task_combinator_tests to keep both under the source-size limit.
tessera_add_test_executable(task_time_tests TEST task_time
    SOURCES task_time_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(frame_pacer_tests TEST frame_pacer
    SOURCES frame_pacer_tests.cpp
    LIBS tessera_runtime)

# The adaptive present cap (docs/design/performance.md section 6, step 3; runtime-config-v1.md 5.2
# and 5.7): the pure refresh-divisor rule - exact divisors, the documented floor, the maxFps
# ceiling, an unknown refresh (no divisor) and step 0 as identity - the controller's documented cap
# sequence and its disabled paths, and the proof that the decided cap reaches the pacer through its
# existing scripted-rate-change path. Pure CPU: no GPU, window or wall clock.
add_executable(present_cap_tests
    present_cap_tests.cpp)

target_include_directories(present_cap_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/runtime)

target_link_libraries(present_cap_tests PRIVATE tessera_runtime)

add_test(NAME present_cap COMMAND present_cap_tests)

# The display-refresh source behind that cap (docs/specs/runtime-config-v1.md 5.2 and 6.2): the
# pure validation/mapping table (0, negative, NaN, huge, 60, 144, 59.94), "unknown stays unknown",
# "an explicit option wins", the X11 RandR mode math, and the hand-off through
# window_adaptive_quality_policy to the step-3 divisor. The platform reads themselves (Win32
# DEVMODE, X11 RandR) are exercised by the window tests; no display is needed here.
add_executable(refresh_rate_tests
    refresh_rate_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/hal/window/refresh_rate.cpp)

target_include_directories(refresh_rate_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app
    ${PROJECT_SOURCE_DIR}/src/runtime)

target_link_libraries(refresh_rate_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME refresh_rate COMMAND refresh_rate_tests)

# The `runtime` object of tessera.json (docs/specs/runtime-config-v1.md): the model defaults, the
# field table's clamp-vs-error split, enum strings, typed errors and unknown-key warnings.
tessera_add_test_executable(runtime_config_tests TEST runtime_config
    SOURCES runtime_config_tests.cpp
    LIBS tessera_runtime)

tessera_add_test_executable(runtime_config_wide_tests TEST runtime_config_wide
    SOURCES runtime_config_wide_tests.cpp
    LIBS tessera_runtime)

# The one JSON failure vocabulary (god-type audit section 4.4): every code has a distinct non-empty
# description with no generic fallthrough, and the harness's public alias is that same type rather
# than a private copy. The schema reader is excluded on purpose -- it is a leaf library that may
# include no project header, enforced by schema_layering.
add_executable(json_error_vocabulary_tests
    json_error_vocabulary_tests.cpp)

target_link_libraries(json_error_vocabulary_tests PRIVATE
    tessera_harness)

add_test(NAME json_error_vocabulary COMMAND json_error_vocabulary_tests)

tessera_add_test_executable(input_tests TEST input
    SOURCES input_tests.cpp
    LIBS tessera_input)

tessera_add_test_executable(damage_tests TEST damage
    SOURCES damage_tests.cpp
    LIBS tessera_damage)

tessera_add_test_executable(damage_clear_tests TEST damage_clear
    SOURCES damage_clear_tests.cpp
    LIBS tessera_damage)

tessera_add_test_executable(redraw_plan_tests TEST redraw_plan
    SOURCES redraw_plan_tests.cpp
    LIBS tessera_damage)

tessera_add_test_executable(tokenizer_tests TEST tokenizer
    SOURCES tokenizer_tests.cpp
    LIBS tessera_css_tokenizer)

tessera_add_test_executable(parser_tests TEST parser
    SOURCES parser_tests.cpp
    LIBS tessera_style_syntax)

tessera_add_test_executable(selector_tests TEST selector
    SOURCES selector_tests.cpp
    LIBS tessera_style_selector)

add_executable(selector_match_tests
    selector_match_tests.cpp)

target_link_libraries(selector_match_tests PRIVATE tessera_style_selector)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(selector_match_tests)

add_test(NAME selector_match COMMAND selector_match_tests)

# `:has()` and `@scope` (issue #622): the selector half (parse, match, specificity, `@supports`) and
# the at-rule half (a rule applies only inside the region), plus their composition with `@layer`.
tessera_add_test_executable(theme_scoping_tests TEST theme_scoping
    SOURCES theme_scoping_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(cascade_tests TEST cascade
    SOURCES cascade_tests.cpp
    LIBS tessera_style_properties)

# The rewritten style hot paths keep their results: is_inherited_property truth table and the
# layout digest cursor walk (docs/design/performance-findings.md).
tessera_add_test_executable(style_hot_path_tests TEST style_hot_path
    SOURCES style_hot_path_tests.cpp
    LIBS tessera_style_properties)

# Equal computed styles share storage (docs/design/performance-findings.md 3.4c).
tessera_add_test_executable(style_interner_tests TEST style_interner
    SOURCES style_interner_tests.cpp
    LIBS tessera_style_properties)

# Nodes that match the same rules under the same parent share one resolve (3.4g).
tessera_add_test_executable(style_matched_memo_tests TEST style_matched_memo
    SOURCES style_matched_memo_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(style_var_tests TEST style_var
    SOURCES style_var_tests.cpp
    LIBS tessera_style_stylesheet)

# Shorthands with var() inside (issue #1880): background, border and outline defer their
# expansion to computed-value time and match the same value written as longhands.
tessera_add_test_executable(style_deferred_shorthand_tests TEST style_deferred_shorthand
    SOURCES style_deferred_shorthand_tests.cpp
    LIBS tessera_style_stylesheet)

# Legacy declarations accepted and ignored without a diagnostic (#1883).
tessera_add_test_executable(style_ignored_legacy_tests TEST style_ignored_legacy
    SOURCES style_ignored_legacy_tests.cpp
    LIBS tessera_style_stylesheet)

# The `font` shorthand (#1883): expansion, rejected forms, and var() via the deferred path.
tessera_add_test_executable(style_font_shorthand_tests TEST style_font_shorthand
    SOURCES style_font_shorthand_tests.cpp
    LIBS tessera_style_stylesheet)

# Typed `@property` computed values (stylesheet-v1 section 10, V1.1): syntax validation, canonical
# serialization, the registered initial-value fallback and `inherits: false`.
tessera_add_test_executable(style_property_typed_tests TEST style_property_typed
    SOURCES style_property_typed_tests.cpp
    LIBS tessera_style_stylesheet)

# Dynamic style values through inline custom properties (ADR-113, issue #1534).
tessera_add_test_executable(style_custom_dynamic_tests TEST style_custom_dynamic
    SOURCES style_custom_dynamic_tests.cpp
    LIBS tessera_style_stylesheet)

# The computed style's representation (issue #735, slices E and F): a delta over the registry's
# shared initial values, with a stable small id per registered longhand.
add_executable(perf_counters_tests
    perf_counters_tests.cpp)
target_include_directories(perf_counters_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_compile_features(perf_counters_tests PRIVATE cxx_std_23)
add_test(NAME perf_counters COMMAND perf_counters_tests)

tessera_add_test_executable(style_delta_tests TEST style_delta
    SOURCES style_delta_tests.cpp
    LIBS tessera_style_properties)

add_executable(typed_style_consumers_tests
    typed_style_consumers_tests.cpp)
target_link_libraries(typed_style_consumers_tests PRIVATE
    tessera_layout
    tessera_paint
    tessera_style_stylesheet
    tessera_text)
target_compile_features(typed_style_consumers_tests PRIVATE cxx_std_23)
add_test(NAME typed_style_consumers COMMAND typed_style_consumers_tests)

add_executable(typed_aggregate_tests
    typed_aggregate_tests.cpp)
target_link_libraries(typed_aggregate_tests PRIVATE
    tessera_paint
    tessera_scene
    tessera_style_stylesheet)
target_compile_features(typed_aggregate_tests PRIVATE cxx_std_23)
add_test(NAME typed_aggregates COMMAND typed_aggregate_tests)

tessera_add_test_executable(typed_paint_animation_tests TEST typed_paint_animation
    SOURCES typed_paint_animation_tests.cpp
    LIBS tessera_frame tessera_runtime)

add_executable(typed_inline_style_tests
    typed_inline_style_tests.cpp)
target_link_libraries(typed_inline_style_tests PRIVATE
    tessera_scene
    tessera_style_stylesheet)
target_compile_features(typed_inline_style_tests PRIVATE cxx_std_23)
add_test(NAME typed_inline_style COMMAND typed_inline_style_tests)

add_executable(typed_theme_token_tests
    typed_theme_token_tests.cpp)
target_link_libraries(typed_theme_token_tests PRIVATE tessera_style_theme)
target_compile_features(typed_theme_token_tests PRIVATE cxx_std_23)
add_test(NAME typed_theme_tokens COMMAND typed_theme_token_tests)

# The custom properties of a style are one block shared with every descendant that declares none.
tessera_add_test_executable(style_custom_block_tests TEST style_custom_block
    SOURCES style_custom_block_tests.cpp
    LIBS tessera_style_properties)

# `StyleValue`, the nullable view `ComputedStyle::find` returns.
tessera_add_test_executable(style_value_tests TEST style_value
    SOURCES style_value_tests.cpp
    LIBS tessera_style_properties)

# `InlineList` and `StableVector`, the containers behind the per-node allocation cuts of a capture.
tessera_add_test_executable(style_small_containers_tests TEST style_small_containers
    SOURCES style_small_containers_tests.cpp
    LIBS)

tessera_add_test_executable(compiled_stylesheet_tests TEST compiled_stylesheet
    SOURCES compiled_stylesheet_tests.cpp
    LIBS tessera_style_stylesheet)

add_executable(ua_stylesheet_tests
    ua_stylesheet_tests.cpp)
target_include_directories(ua_stylesheet_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(ua_stylesheet_tests PRIVATE tessera_style_stylesheet)
add_test(NAME ua_stylesheet COMMAND ua_stylesheet_tests)

# The committed typed table of the user-agent sheet matches its CSS text (issue #1942).
tessera_add_test_executable(ua_stylesheet_table_tests TEST ua_stylesheet_table
    SOURCES ua_stylesheet_table_tests.cpp
    LIBS tessera_style_stylesheet)
target_compile_definitions(ua_stylesheet_table_tests PRIVATE
    TESSERA_UA_TABLE_PATH="${PROJECT_SOURCE_DIR}/src/ui/style/stylesheet/ua_stylesheet_table.inc")

add_executable(scene_style_attributes_tests
    scene_style_attributes_tests.cpp)
target_include_directories(scene_style_attributes_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(scene_style_attributes_tests PRIVATE tessera_style_stylesheet tessera_scene)
add_test(NAME scene_style_attributes COMMAND scene_style_attributes_tests)

add_executable(scene_style_reconcile_tests
    scene_style_reconcile_tests.cpp)
target_include_directories(scene_style_reconcile_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(scene_style_reconcile_tests PRIVATE tessera_style_stylesheet tessera_scene)
add_test(NAME scene_style_reconcile COMMAND scene_style_reconcile_tests)

tessera_add_test_executable(placeholder_style_tests TEST placeholder_style
    SOURCES placeholder_style_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)

tessera_add_test_executable(selection_style_tests TEST selection_style
    SOURCES selection_style_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)

tessera_add_test_executable(stylesheet_blob_tests TEST stylesheet_blob
    SOURCES stylesheet_blob_tests.cpp
    LIBS tessera_style_stylesheet)

# Theme asset model (issue #81, ADR-048; stylesheet-v1.md section 9.1): the build-time parse with
# the spec's typed errors, the token-missing warning, and the deterministic blob round-trip.
tessera_add_test_executable(theme_asset_tests TEST theme_asset
    SOURCES theme_asset_tests.cpp
    LIBS tessera_style_theme)

# Theme versions and pins (issue #237, ADR-047 item 4): themeVersions parse, the SemVer pin rule,
# TESSERA_THEME_VERSION_PIN, and the version surviving the blob round trip.
tessera_add_test_executable(theme_version_tests TEST theme_version
    SOURCES theme_version_tests.cpp
    LIBS tessera_style_theme)

# The Instrument theme asset (issue #237, ADR-047 item 5): clean parse, identical token sets,
# version 1.0.0, and WCAG 2.2 AA contrast for every text and indicator pair of every theme.
tessera_add_test_executable(instrument_theme_tests TEST instrument_theme
    SOURCES instrument_theme_tests.cpp
    LIBS tessera_style_theme
    DEFS
        TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json"
        TESSERA_INSTRUMENT_MATERIAL_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument-material.theme.json")

# The bundled font pack (issue #280): manifest, pinned hashes, the themes' pack pin, and the
# recorded tabular-number gap.
tessera_add_test_executable(font_pack_tests TEST font_pack
    SOURCES font_pack_tests.cpp
    LIBS tessera_style_theme tessera_automation tessera_text
    DEFS
        TESSERA_FONT_PACK_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex"
        TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

# `app::add_font_packs`: two packs, every face, from their manifests alone.
tessera_add_test_executable(font_pack_load_tests TEST font_pack_load
    SOURCES font_pack_load_tests.cpp
    LIBS tessera_style_theme tessera_text
    DEFS TESSERA_FONT_PACK_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex")

tessera_add_test_executable(property_registry_tests TEST property_registry
    SOURCES property_registry_tests.cpp
    LIBS tessera_style_stylesheet)

# The `-webkit-mask*` alias family (#617's last item): the prefixed spelling must expand to exactly
# the unprefixed one's declarations, through the same shorthand parser, so the two cannot disagree.
tessera_add_test_executable(webkit_mask_alias_tests TEST webkit_mask_alias
    SOURCES webkit_mask_alias_tests.cpp
    LIBS tessera_style_properties)

# Every registered property has a real effect (issue #213): `order` reorders flex items in a layout
# result, `visibility` leaves paint/hit testing/a11y while keeping its box, `text-overflow` reaches
# painted output, `container-type`/`container-name` select the `@container` ancestor, and
# `font-style` reaches the text seam. Each test goes through the real path, never "the computed
# value exists".
add_executable(property_effects_tests
    property_effects_tests.cpp)

target_link_libraries(property_effects_tests PRIVATE
    tessera_accessibility
    tessera_layout
    tessera_paint
    tessera_style_stylesheet
    tessera_text)

add_test(NAME property_effects COMMAND property_effects_tests)

# The per-property status table in docs/specs/stylesheet-property-status-v1.md covers exactly the
# registry's longhands, and every `applied` row names a test (issue #213). The doc path is a compile
# definition so the cross-check reads the real file.
tessera_add_test_executable(property_status_tests TEST property_status
    SOURCES property_status_tests.cpp
    LIBS tessera_style_properties tessera_animation
    DEFS
        TESSERA_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs"
        TESSERA_TESTS_DIR="${PROJECT_SOURCE_DIR}/tests/unit")

tessera_add_test_executable(logical_properties_tests TEST logical_properties
    SOURCES logical_properties_tests.cpp
    LIBS tessera_paint tessera_style_stylesheet)

tessera_add_test_executable(media_query_tests TEST media_query
    SOURCES media_query_tests.cpp
    LIBS tessera_style_query)

tessera_add_test_executable(style_environment_tests TEST style_environment
    SOURCES style_environment_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(viewport_units_tests TEST viewport_units
    SOURCES viewport_units_tests.cpp
    LIBS tessera_style_query)

# Context-dependent `clamp()`/`min()`/`max()`/`calc()` in box lengths and `font-size`: the values, the
# re-resolution on a window and container resize, and which nodes restyle.
tessera_add_test_executable(length_math_tests TEST length_math
    SOURCES length_math_tests.cpp
    LIBS tessera_app tessera_runtime)

# Math functions that mix a percentage with other units in box lengths, and the paint side of a
# padding that needs layout (the `9cqw` title report).
tessera_add_test_executable(calc_percent_tests TEST calc_percent
    SOURCES calc_percent_tests.cpp
    LIBS tessera_app tessera_runtime)

# A host drives its scheduler's `NavController`: the initial route, the frame-boundary publish and
# the opt-out.
tessera_add_test_executable(route_driver_tests TEST route_driver
    SOURCES route_driver_tests.cpp
    LIBS tessera_app tessera_runtime tessera_appfw_navigation)

# Mouse side buttons, Alt+arrows and the browser keys through the pump, the router and the host.
tessera_add_test_executable(history_input_tests TEST history_input
    SOURCES history_input_tests.cpp
    LIBS tessera_app tessera_runtime tessera_accessibility tessera_input_pump
        tessera_appfw_navigation)

tessera_add_test_executable(spec_units_tests TEST spec_units
    SOURCES spec_units_tests.cpp
    LIBS tessera_style_query)

tessera_add_test_executable(keyframes_tests TEST keyframes
    SOURCES keyframes_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(supports_tests TEST supports
    SOURCES supports_tests.cpp
    LIBS tessera_style_properties)

# `@import` inlined at build time (ADR-141 section 1, issue #1804).
tessera_add_test_executable(css_import_tests TEST css_import
    SOURCES css_import_tests.cpp
    LIBS tessera_style_stylesheet)

# `:scope` and the prelude-less `@scope { }` (ADR-141 section 2, issue #1805).
tessera_add_test_executable(scope_pseudo_tests TEST scope_pseudo
    SOURCES scope_pseudo_tests.cpp
    LIBS tessera_style_stylesheet)

# Attached stylesheets (ADR-141 section 2, issue #1805).
tessera_add_test_executable(scene_style_attach_tests TEST scene_style_attach
    SOURCES scene_style_attach_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(app_host_empty_field_tests TEST app_host_empty_field
    SOURCES app_host_empty_field_tests.cpp
    LIBS tessera_app tessera_runtime)

tessera_add_test_executable(app_host_canvas_gradient_tests TEST app_host_canvas_gradient
    SOURCES app_host_canvas_gradient_tests.cpp
    LIBS tessera_app tessera_runtime)

tessera_add_test_executable(app_host_attached_sheet_tests TEST app_host_attached_sheet
    SOURCES app_host_attached_sheet_tests.cpp
    LIBS tessera_app tessera_runtime)

tessera_add_test_executable(color_tests TEST color
    SOURCES color_tests.cpp
    LIBS tessera_style_color)

add_executable(parse_counters_tests
    parse_counters_tests.cpp)

target_link_libraries(parse_counters_tests PRIVATE tessera_style_color)

target_compile_features(parse_counters_tests PRIVATE cxx_std_23)

add_test(NAME parse_counters COMMAND parse_counters_tests)

# Identifier string-operation counters (ADR-086 slice 86c): new intern and owned-string counts.
add_executable(string_op_counters_tests
    string_op_counters_tests.cpp)

target_link_libraries(string_op_counters_tests PRIVATE tessera_scene)

target_compile_features(string_op_counters_tests PRIVATE cxx_std_23)

add_test(NAME string_op_counters COMMAND string_op_counters_tests)

add_executable(structure_journal_tests
    structure_journal_tests.cpp)

target_link_libraries(structure_journal_tests PRIVATE tessera_scene Threads::Threads)

target_compile_features(structure_journal_tests PRIVATE cxx_std_23)

add_test(NAME structure_journal COMMAND structure_journal_tests)

add_executable(node_park_tests
    node_park_tests.cpp)

target_link_libraries(node_park_tests PRIVATE tessera_scene)

target_compile_features(node_park_tests PRIVATE cxx_std_23)

add_test(NAME node_park COMMAND node_park_tests)

add_executable(dormancy_tests
    dormancy_tests.cpp)

target_link_libraries(dormancy_tests PRIVATE tessera_frame tessera_style_stylesheet)

target_compile_features(dormancy_tests PRIVATE cxx_std_23)

add_test(NAME dormancy COMMAND dormancy_tests)

add_executable(heap_trim_tests
    heap_trim_tests.cpp)

target_link_libraries(heap_trim_tests PRIVATE tessera_runtime)

target_compile_features(heap_trim_tests PRIVATE cxx_std_23)

add_test(NAME heap_trim COMMAND heap_trim_tests)

add_executable(slot_index_tests
    slot_index_tests.cpp)

target_link_libraries(slot_index_tests PRIVATE tessera_scene)

target_compile_features(slot_index_tests PRIVATE cxx_std_23)

add_test(NAME slot_index COMMAND slot_index_tests)

add_executable(property_id_tests
    property_id_tests.cpp)

target_link_libraries(property_id_tests PRIVATE tessera_style_properties)

target_compile_features(property_id_tests PRIVATE cxx_std_23)

add_test(NAME property_id COMMAND property_id_tests)

add_executable(computed_value_tests
    computed_value_tests.cpp)

target_link_libraries(computed_value_tests PRIVATE tessera_style_values)

target_compile_features(computed_value_tests PRIVATE cxx_std_23)

add_test(NAME computed_value COMMAND computed_value_tests)

# `light-dark()` and `color-mix()` (issues #620, #621): the two colour functions that take other
# colours as arguments, plus the computed-value-time substitution that resolves them inside a larger
# value and the `color-scheme` property they read.
tessera_add_test_executable(color_functions_tests TEST color_functions
    SOURCES color_functions_tests.cpp
    LIBS tessera_style_properties)

tessera_add_test_executable(color_interpolation_tests TEST color_interpolation
    SOURCES color_interpolation_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_tests TEST animation
    SOURCES animation_tests.cpp
    LIBS tessera_animation)

# The motion timeline (ADR-135): pure-time track sampling, envelopes, stagger and playback state.
tessera_add_test_executable(animation_timeline_tests TEST animation_timeline
    SOURCES animation_timeline_tests.cpp
    LIBS tessera_animation)

# Golden frames of a timeline-driven figure: the CPU canvas pixels at fixed seek times are
# compared bit-exactly. Regenerate: `animation_timeline_golden_tests --update-goldens`.
add_executable(animation_timeline_golden_tests
    animation_timeline_golden_tests.cpp)

target_compile_definitions(animation_timeline_golden_tests PRIVATE
    TESSERA_MOTION_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/motion_timeline")

target_link_libraries(animation_timeline_golden_tests PRIVATE
    tessera_animation tessera_software tessera_golden tessera_stb)

add_test(NAME animation_timeline_golden COMMAND animation_timeline_golden_tests)

# MotionPath (ADR-135 slice 2): arc-length sampling over the path model plus the Timeline bridges.
tessera_add_test_executable(motion_path_tests TEST motion_path
    SOURCES motion_path_tests.cpp
    LIBS tessera_animation)

# Golden frames of a dot travelling a MotionPath: the track sample is the path progress.
# Regenerate: `motion_path_golden_tests --update-goldens`.
add_executable(motion_path_golden_tests
    motion_path_golden_tests.cpp)

target_compile_definitions(motion_path_golden_tests PRIVATE
    TESSERA_MOTION_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/motion_timeline")

target_link_libraries(motion_path_golden_tests PRIVATE
    tessera_animation tessera_software tessera_golden tessera_stb)

add_test(NAME motion_path_golden COMMAND motion_path_golden_tests)

tessera_add_test_executable(box_shadow_interpolation_tests TEST box_shadow_interpolation
    SOURCES box_shadow_interpolation_tests.cpp
    LIBS tessera_animation)

# `transform` interpolation (issue #1068): function-by-function blending, `none` as identity and the
# discrete fallback for shapes that need matrix decomposition.
tessera_add_test_executable(transform_interpolation_tests TEST transform_interpolation
    SOURCES transform_interpolation_tests.cpp
    LIBS tessera_animation)

# `text-shadow` interpolation (issue #616): the same layer walk without spread/inset, and the
# emitted value stays parseable by the paint pass.
tessera_add_test_executable(text_shadow_interpolation_tests TEST text_shadow_interpolation
    SOURCES text_shadow_interpolation_tests.cpp
    LIBS tessera_animation)

# `background-image` gradient interpolation (issue #613): linear and radial stop/geometry blending,
# the discrete shape and repeating mismatches, and the endpoints.
tessera_add_test_executable(gradient_interpolation_tests TEST gradient_interpolation
    SOURCES gradient_interpolation_tests.cpp
    LIBS tessera_animation)

# `clip-path` shape interpolation (ADR-068 slice 6, issue #674): same-kind shapes blend, anything else
# stays discrete, and the paint parser reads every result.
tessera_add_test_executable(clip_path_interpolation_tests TEST clip_path_interpolation
    SOURCES clip_path_interpolation_tests.cpp
    LIBS tessera_animation tessera_paint)

# SVG presentation properties from CSS (issue #1322): the animatable set, the typed `d` morph and
# its named rejection, the dash-list interpolator and the paint-time override application.
tessera_add_test_executable(svg_animation_tests TEST svg_animation
    SOURCES svg_animation_tests.cpp
    LIBS tessera_animation tessera_paint tessera_style_properties)

tessera_add_test_executable(animation_quality_pause_tests TEST animation_quality_pause
    SOURCES animation_quality_pause_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_runtime_tests TEST animation_runtime
    SOURCES animation_runtime_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(scroll_timeline_tests TEST scroll_timeline
    SOURCES scroll_timeline_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(scroll_timeline_wake_tests TEST scroll_timeline_wake
    SOURCES scroll_timeline_wake_tests.cpp
    LIBS tessera_animation)
tessera_allow_allocator_override(scroll_timeline_wake_tests)

tessera_add_test_executable(scroll_css_tests TEST scroll_css
    SOURCES scroll_css_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(view_timeline_tests TEST view_timeline
    SOURCES view_timeline_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_range_tests TEST animation_range
    SOURCES animation_range_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(view_css_tests TEST view_css
    SOURCES view_css_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(view_css_lifecycle_tests TEST view_css_lifecycle
    SOURCES view_css_lifecycle_tests.cpp
    LIBS tessera_frame tessera_runtime)
tessera_allow_allocator_override(view_css_lifecycle_tests)

tessera_add_test_executable(animation_pause_tests TEST animation_pause
    SOURCES animation_pause_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_stop_tests TEST animation_stop
    SOURCES animation_stop_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_fill_tests TEST animation_fill
    SOURCES animation_fill_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_stop_name_tests TEST animation_stop_name
    SOURCES animation_stop_name_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_restart_tests TEST animation_restart
    SOURCES animation_restart_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_pause_name_tests TEST animation_pause_name
    SOURCES animation_pause_name_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_state_tests TEST animation_state
    SOURCES animation_state_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_play_state_tests TEST animation_play_state
    SOURCES animation_play_state_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_ensure_tests TEST animation_ensure
    SOURCES animation_ensure_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_sync_tests TEST animation_sync
    SOURCES animation_sync_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_loop_tests TEST animation_loop
    SOURCES animation_loop_tests.cpp
    LIBS tessera_animation_loop)

# TimelinePlayer + the timeline loop bridge (ADR-135 slice 3a): wake, visibility hold and poster.
tessera_add_test_executable(timeline_player_tests TEST timeline_player
    SOURCES timeline_player_tests.cpp
    LIBS tessera_animation_loop)

# MotionFigureHost (ADR-135 slice 4): TimelinePlayer + MotionPath as in-pass node content.
add_executable(motion_figure_host_tests
    motion_figure_host_tests.cpp)

target_include_directories(motion_figure_host_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)

target_link_libraries(motion_figure_host_tests PRIVATE tessera_motion_figure_host tessera_paint)

add_test(NAME motion_figure_host COMMAND motion_figure_host_tests)

# FlowFigureHost (ADR-135 sample slice): compiled declarative figures as node content.
add_executable(flow_figure_host_tests
    flow_figure_host_tests.cpp)

target_include_directories(flow_figure_host_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)

target_link_libraries(flow_figure_host_tests PRIVATE
    tessera_chart tessera_flow_figure_host tessera_paint tessera_rhi_null)

add_test(NAME flow_figure_host COMMAND flow_figure_host_tests)

# Golden frames of a compiled FlowFigure (CPU sink, text glyphs excluded by design): the
# factory fixture at three seek times, compared bit-exactly. Regenerate with
# `flow_figure_golden_tests --update-goldens`.
add_executable(flow_figure_golden_tests
    flow_figure_golden_tests.cpp)

target_compile_definitions(flow_figure_golden_tests PRIVATE
    TESSERA_FLOW_FIGURE_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/flow_figure")

target_link_libraries(flow_figure_golden_tests PRIVATE
    tessera_flow_figure tessera_software tessera_golden tessera_stb)

add_test(NAME flow_figure_golden COMMAND flow_figure_golden_tests)

# FlowFigureBuilder compilation: spec validation, derived schedules/reveals, error values.
tessera_add_test_executable(flow_figure_routes_tests TEST flow_figure_routes
    SOURCES flow_figure_routes_tests.cpp
    LIBS tessera_flow_figure)

tessera_add_test_executable(flow_figure_build_tests TEST flow_figure_build
    SOURCES flow_figure_build_tests.cpp
    LIBS tessera_flow_figure)

# FlowFigure painting: recording-sink order, opacity folding, sampled frame states.
tessera_add_test_executable(flow_figure_paint_tests TEST flow_figure_paint
    SOURCES flow_figure_paint_tests.cpp
    LIBS tessera_flow_figure)

add_executable(flow_figure_paint_fit_pattern_tests
    flow_figure_paint_fit_pattern_tests.cpp)
target_include_directories(flow_figure_paint_fit_pattern_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
target_link_libraries(flow_figure_paint_fit_pattern_tests PRIVATE tessera_flow_figure)
add_test(NAME flow_figure_paint_fit_pattern COMMAND flow_figure_paint_fit_pattern_tests)

# PaintHookMux (ADR-135): registered hooks forward in add order, then the direct hook, both
# directly and through FramePipeline's paint_frame.
tessera_add_test_executable(paint_hook_mux_tests TEST paint_hook_mux
    SOURCES paint_hook_mux_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(animation_callback_tests TEST animation_callback
    SOURCES animation_callback_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_restart_id_tests TEST animation_restart_id
    SOURCES animation_restart_id_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_tick_reentrancy_tests TEST animation_tick_reentrancy
    SOURCES animation_tick_reentrancy_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_reduced_motion_tests TEST animation_reduced_motion
    SOURCES animation_reduced_motion_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animated_scalar_tests TEST animated_scalar
    SOURCES animated_scalar_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(easing_tests TEST easing
    SOURCES easing_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(easing_linear_tests TEST easing_linear
    SOURCES easing_linear_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(spring_tests TEST spring
    SOURCES spring_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(spring_runtime_tests TEST spring_runtime
    SOURCES spring_runtime_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_overlay_tests TEST animation_overlay
    SOURCES animation_overlay_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_tests TEST transition
    SOURCES transition_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_runtime_tests TEST transition_runtime
    SOURCES transition_runtime_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_interpolate_size_tests TEST transition_interpolate_size
    SOURCES transition_interpolate_size_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_lifecycle_tests TEST transition_lifecycle
    SOURCES transition_lifecycle_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_longhand_tests TEST transition_longhand
    SOURCES transition_longhand_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_behavior_tests TEST transition_behavior
    SOURCES transition_behavior_tests.cpp
    LIBS tessera_animation tessera_style_properties tessera_style_stylesheet)

tessera_add_test_executable(animation_composition_tests TEST animation_composition
    SOURCES animation_composition_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(transition_pipeline_tests TEST transition_pipeline
    SOURCES transition_pipeline_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_shorthand_tests TEST animation_shorthand
    SOURCES animation_shorthand_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_start_tests TEST animation_start
    SOURCES animation_start_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_longhand_tests TEST animation_longhand
    SOURCES animation_longhand_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_lookup_tests TEST animation_lookup
    SOURCES animation_lookup_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_pipeline_tests TEST animation_pipeline
    SOURCES animation_pipeline_tests.cpp
    LIBS tessera_animation)

# Typed animation of registered `@property` custom properties (stylesheet-v1 section 10).
tessera_add_test_executable(animation_custom_property_tests TEST animation_custom_property
    SOURCES animation_custom_property_tests.cpp
    LIBS tessera_animation_loop tessera_style_stylesheet)

tessera_add_test_executable(animation_style_tests TEST animation_style
    SOURCES animation_style_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(layout_tests TEST layout
    SOURCES layout_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(flex_auto_minimum_tests TEST flex_auto_minimum
    SOURCES flex_auto_minimum_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(flex_row_minimum_tests TEST flex_row_minimum
    SOURCES flex_row_minimum_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(built_css_tests TEST built_css
    SOURCES built_css_tests.cpp
    LIBS tessera_layout tessera_style_stylesheet)

tessera_add_test_executable(logical_layout_tests TEST logical_layout
    SOURCES logical_layout_tests.cpp
    LIBS tessera_layout tessera_style_stylesheet)

tessera_add_test_executable(layout_cache_tests TEST layout_cache
    SOURCES layout_cache_tests.cpp
    LIBS tessera_style_assign tessera_layout)

# Layout's text-fit fact (issue #490): a node's plain-text payload provably stays inside the content
# box paint uses (the border box minus the `padding-*` longhands, with paint's own wrap decision), so
# the paint-pass cull can stop refusing every text node. Fits / Overflows / Unknown, the padding-only
# content box, and `apply_layout` copying the fact onto the node. Pure CPU, stub text metrics.
add_executable(layout_text_fit_tests
    layout_text_fit_tests.cpp)

target_link_libraries(layout_text_fit_tests PRIVATE tessera_style_assign
    tessera_layout
    tessera_text)

add_test(NAME layout_text_fit COMMAND layout_text_fit_tests)

tessera_add_test_executable(text_measure_tests TEST text_measure
    SOURCES text_measure_tests.cpp
    LIBS tessera_style_assign tessera_text)

tessera_add_test_executable(text_measure_cache_tests TEST text_measure_cache
    SOURCES text_measure_cache_tests.cpp
    LIBS tessera_text)

# Long-run cache bound (issue #706, memory-model-v1 section 10): a scrolling list plus a per-frame
# restyle for 600 frames, asserting the measure cache stays within its capacity and does not keep
# climbing. A bound, not a benchmark, so it runs on every lane.
tessera_add_test_executable(cache_growth_tests TEST cache_growth
    SOURCES cache_growth_tests.cpp
    LIBS tessera_text)

tessera_add_test_executable(font_metrics_tests TEST font_metrics
    SOURCES font_metrics_tests.cpp
    LIBS tessera_text)

set(TESSERA_FONT_FIXTURE
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSans-Regular.ttf")
get_filename_component(TESSERA_FONT_FIXTURE "${TESSERA_FONT_FIXTURE}" REALPATH)

add_executable(font_face_tests
    font_face_tests.cpp)

target_link_libraries(font_face_tests PRIVATE tessera_text)

add_test(NAME font_face COMMAND font_face_tests "${TESSERA_FONT_FIXTURE}")

add_executable(freetype_metrics_tests
    freetype_metrics_tests.cpp)

target_link_libraries(freetype_metrics_tests PRIVATE tessera_text)

add_test(NAME freetype_metrics COMMAND freetype_metrics_tests "${TESSERA_FONT_FIXTURE}")

# Issue #314: a content-sized text box must agree with the glyph ink it contains. Installs the
# real-face measurer the app window and frame capture use, so layout and paint share one face.
add_executable(text_measure_paint_tests
    text_measure_paint_tests.cpp)

target_link_libraries(text_measure_paint_tests PRIVATE tessera_style_assign tessera_layout tessera_text)

add_test(NAME text_measure_paint COMMAND text_measure_paint_tests "${TESSERA_FONT_FIXTURE}")

add_executable(glyph_raster_tests
    glyph_raster_tests.cpp)

target_link_libraries(glyph_raster_tests PRIVATE tessera_text)

add_test(NAME glyph_raster COMMAND glyph_raster_tests "${TESSERA_FONT_FIXTURE}")

# Issue #686: a measurement program, not a test (no ctest entry); see docs/design/text-gpu-raster.md.
add_executable(glyph_raster_measure
    glyph_raster_measure.cpp)

target_link_libraries(glyph_raster_measure PRIVATE tessera_text tessera_runtime)

add_executable(glyph_atlas_tests
    glyph_atlas_tests.cpp)

target_link_libraries(glyph_atlas_tests PRIVATE tessera_text)

add_test(NAME glyph_atlas COMMAND glyph_atlas_tests "${TESSERA_FONT_FIXTURE}")

add_executable(harfbuzz_shaper_tests
    harfbuzz_shaper_tests.cpp)

target_link_libraries(harfbuzz_shaper_tests PRIVATE tessera_text)

add_test(NAME harfbuzz_shaper COMMAND harfbuzz_shaper_tests "${TESSERA_FONT_FIXTURE}")

add_executable(font_features_tests
    font_features_tests.cpp)

# Font-variant caps/position at the shaper (issue #998), split from font_features_tests at the
# source-size cap; same links and fixture argument.
add_executable(font_features_caps_tests
    font_features_caps_tests.cpp)

target_link_libraries(font_features_tests PRIVATE tessera_paint tessera_text tessera_style_stylesheet)

add_test(NAME font_features COMMAND font_features_tests "${TESSERA_FONT_FIXTURE}")

target_link_libraries(font_features_caps_tests PRIVATE tessera_style_assign tessera_paint tessera_text)
add_test(NAME font_features_caps COMMAND font_features_caps_tests "${TESSERA_FONT_FIXTURE}")

# `@font-feature-values` name resolution (issue #1031 part 1): rule parsing, the retained per-family
# table, the alternates name lookup, and the text-layer seam. No font file needed.
tessera_add_test_executable(font_feature_values_tests TEST font_feature_values
    SOURCES font_feature_values_tests.cpp
    LIBS tessera_text tessera_style_stylesheet)

add_executable(fallback_shaper_tests
    fallback_shaper_tests.cpp)

target_link_libraries(fallback_shaper_tests PRIVATE tessera_text)

add_test(NAME fallback_shaper COMMAND fallback_shaper_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSansHebrew-Regular.ttf")

add_executable(weighted_shaper_tests
    weighted_shaper_tests.cpp)

target_link_libraries(weighted_shaper_tests PRIVATE tessera_text tessera_paint)

add_test(NAME weighted_shaper COMMAND weighted_shaper_tests
    "${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf"
    "${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Bold.ttf"
    "${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-SemiBold.ttf")

# CSS `font-family` face selection (V-01): two families at one weight, fallback, caches.
add_executable(font_family_tests
    font_family_tests.cpp)

target_link_libraries(font_family_tests PRIVATE tessera_text tessera_paint tessera_style_assign)

add_test(NAME font_family COMMAND font_family_tests
    "${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf"
    "${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Bold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/Phudu-ExtraBold.ttf"
    "${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexMono-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSansHebrew-Regular.ttf")

add_executable(glyph_atlas_faces_tests
    glyph_atlas_faces_tests.cpp)

target_link_libraries(glyph_atlas_faces_tests PRIVATE tessera_text)

add_test(NAME glyph_atlas_faces COMMAND glyph_atlas_faces_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSansHebrew-Regular.ttf")

add_executable(glyph_color_tests
    glyph_color_tests.cpp)

target_link_libraries(glyph_color_tests PRIVATE tessera_text)

add_test(NAME glyph_color COMMAND glyph_color_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/ColorTest.ttf")

add_executable(emoji_font_tests
    emoji_font_tests.cpp)

target_link_libraries(emoji_font_tests PRIVATE tessera_text)

add_test(NAME emoji_font COMMAND emoji_font_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/Twemoji.Mozilla.ttf")

tessera_add_test_executable(text_layout_tests TEST text_layout
    SOURCES text_layout_tests.cpp
    LIBS tessera_text)

tessera_add_test_executable(text_size_runs_tests TEST text_size_runs
    SOURCES text_size_runs_tests.cpp
    LIBS tessera_text)

# Per-span OpenType feature runs (issue #1031): intern table, wrap splitting, cache key, alias table.
tessera_add_test_executable(text_feature_runs_tests TEST text_feature_runs
    SOURCES text_feature_runs_tests.cpp
    LIBS tessera_text tessera_style_properties)

# The app layout input carries a Text's inline-span runs end to end (issues #1004/#1031).
tessera_add_test_executable(text_span_layout_tests TEST text_span_layout
    SOURCES text_span_layout_tests.cpp
    LIBS tessera_app)

tessera_add_test_executable(text_paint_tests TEST text_paint
    SOURCES text_paint_tests.cpp
    LIBS tessera_text)

# CSS `word-spacing` (docs/design/text.md section 6.4): computed-value mapping, the separator
# counter, both measure paths, both cache keys, the paint advance sum, and determinism.
tessera_add_test_executable(word_spacing_tests TEST word_spacing
    SOURCES word_spacing_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_text)

# `text-overflow: ellipsis` (docs/design/text.md section 6.3): registry/cascade value, the fit rules
# at the text layer, layout invariance, and the end-to-end paint path.
tessera_add_test_executable(text_overflow_tests TEST text_overflow
    SOURCES text_overflow_tests.cpp
    LIBS tessera_paint tessera_text tessera_style_stylesheet)

# The line-breaking properties (docs/design/text-line-flow.md).
tessera_add_test_executable(text_flow_tests TEST text_flow
    SOURCES text_flow_tests.cpp
    LIBS tessera_paint tessera_text tessera_style_stylesheet)

# CSS `text-transform` (docs/design/text.md section 6.5): the computed-value mapping, the shared
# ASCII 1:1 transform, the layout/measure seam, hit testing, both cache keys, and the end-to-end
# painted output. `text_wrap.hpp` is internal to the text module.
add_executable(text_transform_tests
    text_transform_tests.cpp)

target_link_libraries(text_transform_tests PRIVATE tessera_style_assign tessera_paint tessera_text)

target_include_directories(text_transform_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/text)

add_test(NAME text_transform COMMAND text_transform_tests)

tessera_add_test_executable(text_bidi_tests TEST text_bidi
    SOURCES text_bidi_tests.cpp
    LIBS tessera_text)

tessera_add_test_executable(text_hit_test_tests TEST text_hit_test
    SOURCES text_hit_test_tests.cpp
    LIBS tessera_text_edit)

tessera_add_test_executable(paint_bidi_tests TEST paint_bidi
    SOURCES paint_bidi_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_text)

tessera_add_test_executable(paint_gradient_tests TEST paint_gradient
    SOURCES paint_gradient_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_text)

# Gradient colour-stop positions (#617, CSS Images 4 section 3.5): two positions, px lengths, conic
# angles, out-of-range fractions and what paint hands the renderer for a repeating ramp.
tessera_add_test_executable(gradient_stop_positions_tests TEST gradient_stop_positions
    SOURCES gradient_stop_positions_tests.cpp
    LIBS tessera_paint tessera_text tessera_style_properties)

tessera_add_test_executable(background_image_tests TEST background_image
    SOURCES background_image_tests.cpp
    LIBS tessera_paint tessera_text tessera_style_properties)

# Several background layers (issue #614): the `background-image` layer list, the `background`
# shorthand that produces it, the CSS bottom-to-top paint order, and the layer-wise interpolation.
tessera_add_test_executable(background_layers_tests TEST background_layers
    SOURCES background_layers_tests.cpp
    LIBS tessera_paint tessera_text tessera_style_properties)

tessera_add_test_executable(text_edit_tests TEST text_edit
    SOURCES text_edit_tests.cpp
    LIBS tessera_text)

add_executable(edit_position_cache_tests
    edit_position_cache_tests.cpp)

target_link_libraries(edit_position_cache_tests PRIVATE tessera_text)

target_include_directories(edit_position_cache_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/text)

add_test(NAME edit_position_cache COMMAND edit_position_cache_tests)

tessera_add_test_executable(text_edit_controller_tests TEST text_edit_controller
    SOURCES text_edit_controller_tests.cpp
    LIBS tessera_text_edit)
tessera_add_test_executable(text_input_runtime_tests TEST text_input_runtime
    SOURCES text_input_runtime_tests.cpp
    LIBS tessera_text_edit)

# Key events: capture/target/bubble through generated bindings, then the default actions.
tessera_add_test_executable(key_propagation_tests TEST key_propagation
    SOURCES key_propagation_tests.cpp
    LIBS tessera_text_edit)

# Issue #1246: submit-on-Enter on a single-line controlled field (the TextSubmit scene event).
tessera_add_test_executable(text_input_submit_tests TEST text_input_submit
    SOURCES text_input_submit_tests.cpp
    LIBS tessera_text_edit)

# Single-line horizontal scroll following the caret (text-editing-v1 section 7): split out of
# text_input_runtime_tests.cpp so each file stays within the source-size limit.
tessera_add_test_executable(text_input_scroll_tests TEST text_input_scroll
    SOURCES text_input_scroll_tests.cpp
    LIBS tessera_text_edit)
# A secure field paints bullets and tells the input method it holds a password (#1130).
tessera_add_test_executable(secure_field_tests TEST secure_field
    SOURCES secure_field_tests.cpp
    LIBS tessera_text_edit tessera_accessibility)
tessera_add_test_executable(caret_blink_tests TEST caret_blink
    SOURCES caret_blink_tests.cpp
    LIBS tessera_text_edit)
tessera_add_test_executable(text_edit_history_tests TEST text_edit_history
    SOURCES text_edit_history_tests.cpp
    LIBS tessera_text_edit)
tessera_add_test_executable(text_undo_tests TEST text_undo
    SOURCES text_undo_tests.cpp
    LIBS tessera_text_edit)

tessera_add_test_executable(text_edit_clipboard_tests TEST text_edit_clipboard
    SOURCES text_edit_clipboard_tests.cpp
    LIBS tessera_text_edit tessera_hal_clipboard)

tessera_add_test_executable(layout_apply_tests TEST layout_apply
    SOURCES layout_apply_tests.cpp
    LIBS tessera_layout)

# The incremental box path against the from-scratch one over a random edit sequence (3.4i).
tessera_add_test_executable(layout_incremental_tests TEST layout_incremental
    SOURCES layout_incremental_tests.cpp
    LIBS tessera_style_assign tessera_layout)

add_executable(layout_splice_tests
    layout_splice_tests.cpp)

target_link_libraries(layout_splice_tests PRIVATE tessera_style_assign tessera_layout)

target_compile_features(layout_splice_tests PRIVATE cxx_std_23)

add_test(NAME layout_splice COMMAND layout_splice_tests)

# A percentage width resolves against the containing block's content box (issue #791 part 2). The
# Android shell's card has `padding: 24px` and its children ask for `width: 100%`; resolving against
# the padding box makes every child end at the card's border edge, so the right padding is never
# subtracted and the children overflow. This goes through the real path - a compiled stylesheet plus
# inline declarations - because the pure LayoutInput path takes longhands that are already expanded.
tessera_add_test_executable(layout_percent_content_box_tests TEST layout_percent_content_box
    SOURCES layout_percent_content_box_tests.cpp
    LIBS tessera_app tessera_runtime)

add_executable(layout_observer_tests
    layout_observer_tests.cpp)

target_link_libraries(layout_observer_tests PRIVATE tessera_layout)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(layout_observer_tests)

add_test(NAME layout_observer COMMAND layout_observer_tests)

add_executable(layout_read_model_index_tests
    layout_read_model_index_tests.cpp)

target_link_libraries(layout_read_model_index_tests PRIVATE tessera_layout)

target_compile_features(layout_read_model_index_tests PRIVATE cxx_std_23)

add_test(NAME layout_read_model_index COMMAND layout_read_model_index_tests)

tessera_add_test_executable(layout_observer_settle_tests TEST layout_observer_settle
    SOURCES layout_observer_settle_tests.cpp
    LIBS tessera_layout)

tessera_add_test_executable(layout_read_model_tests TEST layout_read_model
    SOURCES layout_read_model_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(pixel_snap_tests TEST pixel_snap
    SOURCES pixel_snap_tests.cpp
    LIBS tessera_layout)

tessera_add_test_executable(damage_pass_tests TEST damage_pass
    SOURCES damage_pass_tests.cpp
    LIBS tessera_layout)

tessera_add_test_executable(damage_tracker_tests TEST damage_tracker
    SOURCES damage_tracker_tests.cpp
    LIBS tessera_layout)

tessera_add_test_executable(computed_keyword_tests TEST computed_keyword
    SOURCES computed_keyword_tests.cpp
    LIBS tessera_style_assign tessera_style_properties)

tessera_add_test_executable(damage_tracker_reuse_tests TEST damage_tracker_reuse
    SOURCES damage_tracker_reuse_tests.cpp
    LIBS tessera_layout)
tessera_allow_allocator_override(damage_tracker_reuse_tests)

tessera_add_test_executable(frame_pipeline_tests TEST frame_pipeline
    SOURCES frame_pipeline_tests.cpp
    LIBS tessera_frame tessera_runtime)
add_executable(frame_node_lookup_tests
    frame_node_lookup_tests.cpp)

target_include_directories(frame_node_lookup_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/frame)
target_link_libraries(frame_node_lookup_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_node_lookup COMMAND frame_node_lookup_tests)

tessera_add_test_executable(frame_pipeline_overflow_tests TEST frame_pipeline_overflow
    SOURCES frame_pipeline_overflow_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(frame_pipeline_interpolation_suppress_tests TEST frame_pipeline_interpolation_suppress
    SOURCES frame_pipeline_interpolation_suppress_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(frame_pipeline_style_sync_tests TEST frame_pipeline_style_sync
    SOURCES frame_pipeline_style_sync_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(frame_pipeline_interpolation_tests TEST frame_pipeline_interpolation
    SOURCES frame_pipeline_interpolation_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(frame_pipeline_shadow_damage_tests TEST frame_pipeline_shadow_damage
    SOURCES frame_pipeline_shadow_damage_tests.cpp
    LIBS tessera_frame tessera_runtime)

# Transition and animation declarations reach the frame pipeline (issue #271): a stylesheet
# `transition: opacity 200ms linear` starts an AnimationId from `FramePipeline::sync_style` and the
# sampled overlay moves the computed value, and the same call drives the `animation-*` bridge.
tessera_add_test_executable(transition_wiring_tests TEST transition_wiring
    SOURCES transition_wiring_tests.cpp
    LIBS tessera_scene_style tessera_frame tessera_runtime)

# The window host's still screen: owed size observations are served, unseen animations idle.
tessera_add_test_executable(app_host_idle_tests TEST app_host_idle
    SOURCES app_host_idle_tests.cpp
    LIBS tessera_app tessera_runtime)

# Removing or `display: none`-ing a subtree ends its CSS animations, so the loop idles.
tessera_add_test_executable(animation_detach_tests TEST animation_detach
    SOURCES animation_detach_tests.cpp
    LIBS tessera_scene_style tessera_frame tessera_runtime)

# `visibility` transitions hold a node rendered until they finish, through the frame pipeline.
tessera_add_test_executable(visibility_transition_tests TEST visibility_transition
    SOURCES visibility_transition_tests.cpp
    LIBS tessera_scene_style tessera_frame tessera_runtime)

# `@starting-style` entry transitions (issue #1313): prepare/cascade/blob/static and the pipeline
# path from a node entering the rendered tree to the running transition.
tessera_add_test_executable(starting_style_tests TEST starting_style
    SOURCES starting_style_tests.cpp
    LIBS tessera_scene_style tessera_frame tessera_runtime)

# The scoped interaction sync and transition bridge walk only the restyled roots, and fall back to
# the whole tree after a visible() flip or a shape change (issue #735).
tessera_add_test_executable(scoped_style_sync_tests TEST scoped_style_sync
    SOURCES scoped_style_sync_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(lowering_expression_tests TEST lowering_expression
    SOURCES lowering_expression_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_reject_tests TEST lowering_reject
    SOURCES lowering_reject_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_span_tests TEST lowering_span
    SOURCES lowering_span_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_determinism_tests TEST lowering_determinism
    SOURCES lowering_determinism_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_golden_tests TEST lowering_golden
    SOURCES lowering_golden_tests.cpp
    LIBS tessera_lowering
    DEFS
        TESSERA_LOWERING_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/lowering")

tessera_add_test_executable(lowering_props_tests TEST lowering_props
    SOURCES lowering_props_tests.cpp
    LIBS tessera_lowering)

# ADR-051 slice 3: an object literal in a declared record's position becomes an `ir::Record`
# (docs/specs/ir-v1-expr.md section 4.3). The implementation landed with PR #339 but had no test of
# its own -- the IR-level tests prove the format and `lowering_props` proves the prop table, so
# nothing proved that a TSX object literal actually reaches the IR as a record value.
add_executable(lowering_record_value_tests
    lowering_record_value_tests.cpp)

target_link_libraries(lowering_record_value_tests PRIVATE tessera_lowering tessera_ir
                                                             tessera_ir_ids)

add_test(NAME lowering_record_value COMMAND lowering_record_value_tests)
# Issue #804: an anonymous record type in a props value position (`{ rows: { id: string }[] }`)
# becomes a `types` entry under a synthesized name, and a `.filter(...)`/`.slice(...)` chain lowers
# as a list loop source.
tessera_add_test_executable(lowering_anonymous_record_tests TEST lowering_anonymous_record
    SOURCES lowering_anonymous_record_tests.cpp
    LIBS tessera_lowering)

# Issue #1392: TESSERA_IR_LARGE_RECORD, the cost warning of a record big by value.
tessera_add_test_executable(lowering_large_record_tests TEST lowering_large_record
    SOURCES lowering_large_record_tests.cpp
    LIBS tessera_lowering)

# Issue #1887 slice 5: the numeric warnings (sign mix, narrowing, unsigned wrap, float compares).
tessera_add_test_executable(lowering_numeric_warnings_tests TEST lowering_numeric_warnings
    SOURCES lowering_numeric_warnings_tests.cpp
    LIBS tessera_lowering)

# Issue #70 cross-file props aliases: the same alias imported from another file must lower to the
# same records (and the same generated C++) as the inline alias.
tessera_add_test_executable(lowering_props_alias_tests TEST lowering_props_alias
    SOURCES lowering_props_alias_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

tessera_add_test_executable(lowering_layering_tests TEST lowering_layering
    SOURCES lowering_layering_tests.cpp
    LIBS tessera_lowering
    DEFS
        TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

tessera_add_test_executable(lowering_hooks_tests TEST lowering_hooks
    SOURCES lowering_hooks_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_numeric_types_tests TEST lowering_numeric_types
    SOURCES lowering_numeric_types_tests.cpp
    LIBS tessera_lowering)

# ADR-104 (issue #1526): timers in an inline effect lower to `startTimer` / `clearTimer`.
tessera_add_test_executable(lowering_timer_tests TEST lowering_timer
    SOURCES lowering_timer_tests.cpp
    LIBS tessera_lowering)

# ADR-151: `startViewTransition` in a handler lowers to a `viewTransition` action.
tessera_add_test_executable(lowering_view_transition_tests TEST lowering_view_transition
    SOURCES lowering_view_transition_tests.cpp
    LIBS tessera_lowering)

# `environment` hook lowering (docs/specs/jsx-subset-v1.md section 7.1, issue #692): a TSX
# `useBreakpoint()`/`useTheme()` call becomes an IR `environment[]` entry with the provider, the type
# and whether it is writable.
tessera_add_test_executable(lowering_environment_tests TEST lowering_environment
    SOURCES lowering_environment_tests.cpp
    LIBS tessera_lowering)

# Spike #659 (ADR-065): the custom-hook expansion pass, off by default. The differential test needs
# the whole front end plus lowering, because it compares two components' IR.
tessera_add_test_executable(hook_expansion_differential_tests TEST hook_expansion_differential
    SOURCES hook_expansion_differential_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(hook_expansion_tests TEST hook_expansion
    SOURCES hook_expansion_tests.cpp
    LIBS tessera_lowering)

# ADR-128: pure project helpers, differential against the hand-written expression, and diagnostics.
tessera_add_test_executable(helper_expansion_tests TEST helper_expansion
    SOURCES helper_expansion_tests.cpp
    LIBS tessera_lowering)

# Issue #1559: the hook provider contract across the built-in manifest, the engine behavior
# registry and codegen's provider table.
tessera_add_test_executable(hook_provider_manifest_tests
    TEST hook_provider_manifest
    SOURCES hook_provider_manifest_tests.cpp
    LIBS tessera_codegen tessera_react_rules tessera_behavior
    DEFS TESSERA_HOOKS_MANIFEST="${PROJECT_SOURCE_DIR}/src/compiler/analyzer/hooks-manifest.json")

# Issue #1559: the single built-in hook inventory (core, manifest and shim hooks) and the
# front-end used-hook collection for the app variant manifest.
tessera_add_test_executable(hook_inventory_tests
    TEST hook_inventory
    SOURCES hook_inventory_tests.cpp
    LIBS tessera_jsx_frontend
    DEFS TESSERA_HOOKS_MANIFEST="${PROJECT_SOURCE_DIR}/src/compiler/analyzer/hooks-manifest.json")

tessera_add_test_executable(lowering_behaviors_tests TEST lowering_behaviors
    SOURCES lowering_behaviors_tests.cpp
    LIBS tessera_lowering)

# Issue #656 (ADR-067): the front end of pending UI, <Suspense>, lazy and useTransition.
tessera_add_test_executable(lowering_pending_tests TEST lowering_pending
    SOURCES lowering_pending_tests.cpp
    LIBS tessera_lowering tessera_ir_ids
    DEFS
        TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")

# ADR-081 (issues #1048, #1059): the declarative <Overlay> element, front end and validator.
tessera_add_test_executable(lowering_overlay_tests TEST lowering_overlay
    SOURCES lowering_overlay_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids
    DEFS
        TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")

# Issue #1616: the `Overlay` stable-id anchor, missing-anchor fallback and spotlight props.
tessera_add_test_executable(lowering_overlay_spotlight_tests TEST lowering_overlay_spotlight
    SOURCES lowering_overlay_spotlight_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

# ADR-100: `e.stopPropagation()` from TSX: lowering, validator, codegen.
tessera_add_test_executable(lowering_stop_propagation_tests TEST lowering_stop_propagation
    SOURCES lowering_stop_propagation_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

# Issue #656 slice 3: `useResource` and `useDeferredValue` from TSX (analysis, lowering, validator).
tessera_add_test_executable(lowering_resource_tests TEST lowering_resource
    SOURCES lowering_resource_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

# Issue #1525: `useResource` data of a list, record or optional record.
tessera_add_test_executable(lowering_resource_data_tests TEST lowering_resource_data
    SOURCES lowering_resource_data_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

# Issue #1525 (ADR-115): `useMutation` rules, lowering and validation.
tessera_add_test_executable(lowering_mutation_tests TEST lowering_mutation
    SOURCES lowering_mutation_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

tessera_add_test_executable(lowering_hooks_reject_tests TEST lowering_hooks_reject
    SOURCES lowering_hooks_reject_tests.cpp
    LIBS tessera_lowering)

add_executable(lowering_hooks_determinism_tests
    lowering_hooks_determinism_tests.cpp)

target_link_libraries(lowering_hooks_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_hooks_determinism COMMAND lowering_hooks_determinism_tests)

tessera_add_test_executable(lowering_nodes_tests TEST lowering_nodes
    SOURCES lowering_nodes_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_media_html_tests TEST lowering_media_html
    SOURCES lowering_media_html_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_html_attr_tests TEST lowering_html_attr
    SOURCES lowering_html_attr_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_media_props_tests TEST lowering_media_props
    SOURCES lowering_media_props_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_canvas_tests TEST lowering_canvas
    SOURCES lowering_canvas_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_nodes_role_tests TEST lowering_nodes_role
    SOURCES lowering_nodes_role_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_nodes_focus_group_tests TEST lowering_nodes_focus_group
    SOURCES lowering_nodes_focus_group_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_style_keys_tests TEST lowering_style_keys
    SOURCES lowering_style_keys_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_animation_events_tests TEST lowering_animation_events
    SOURCES lowering_animation_events_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_markdown_tests TEST lowering_markdown
    SOURCES lowering_markdown_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_gesture_events_tests TEST lowering_gesture_events
    SOURCES lowering_gesture_events_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_nodes_reject_tests TEST lowering_nodes_reject
    SOURCES lowering_nodes_reject_tests.cpp
    LIBS tessera_lowering)

# Issue #1432 slice 6: `<CustomElement>` lowering against the project manifest.
tessera_add_test_executable(lowering_custom_element_tests TEST lowering_custom_element
    SOURCES lowering_custom_element_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

add_executable(lowering_nodes_determinism_tests
    lowering_nodes_determinism_tests.cpp)

target_link_libraries(lowering_nodes_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_nodes_determinism COMMAND lowering_nodes_determinism_tests)

tessera_add_test_executable(lowering_control_tests TEST lowering_control
    SOURCES lowering_control_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_presence_tests TEST lowering_presence
    SOURCES lowering_presence_tests.cpp
    LIBS tessera_lowering
    DEFS
        TESSERA_LOWERING_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/lowering")

tessera_add_test_executable(lowering_shared_element_tests TEST lowering_shared_element
    SOURCES lowering_shared_element_tests.cpp
    LIBS tessera_lowering)

# ADR-111 item 2: block-body `useMemo` folded before lowering.
tessera_add_test_executable(lowering_block_memo_tests TEST lowering_block_memo
    SOURCES lowering_block_memo_tests.cpp
    LIBS tessera_lowering)

# ADR-111 items 1, 3, 4: handler for...of, array spread and Set state.
tessera_add_test_executable(lowering_handler_lang_tests TEST lowering_handler_lang
    SOURCES lowering_handler_lang_tests.cpp
    LIBS tessera_lowering)

# ADR-111 item 4: `Record<string, T>` / `Map` state as the `map<string,T>` type and its calls.
tessera_add_test_executable(lowering_map_tests TEST lowering_map
    SOURCES lowering_map_tests.cpp
    LIBS tessera_lowering)

# Issue #1533: handler `switch`/`forEach`/fields and map and set iteration, as front-end rewrites.
tessera_add_test_executable(lowering_iteration_tests TEST lowering_iteration
    SOURCES lowering_iteration_tests.cpp
    LIBS tessera_lowering)

# Slice 8 virtual collections, split from `lowering_control_tests` when that file reached the
# 500-line limit.
tessera_add_test_executable(lowering_virtual_control_tests TEST lowering_virtual_control
    SOURCES lowering_virtual_control_tests.cpp
    LIBS tessera_lowering)

# ADR-066 item 2: control flow in a handler body (`if`/`else`, `const`, an early `return`).
tessera_add_test_executable(lowering_handler_control_tests TEST lowering_handler_control
    SOURCES lowering_handler_control_tests.cpp
    LIBS tessera_lowering)

# ADR-066 item 4: the `useReducer` lowering: one state cell, one handler per case, and a
# `dispatch({ type: "x" })` that becomes a `Dispatch` action.
tessera_add_test_executable(lowering_reducer_tests TEST lowering_reducer
    SOURCES lowering_reducer_tests.cpp
    LIBS tessera_lowering)

# ADR-066 item 2, the generated C++ half: an `If` action becomes a real `if`/`else`.
tessera_add_test_executable(codegen_gesture_props_tests TEST codegen_gesture_props
    SOURCES codegen_gesture_props_tests.cpp
    LIBS tessera_codegen)

tessera_add_test_executable(codegen_handler_control_tests TEST codegen_handler_control
    SOURCES codegen_handler_control_tests.cpp
    LIBS tessera_codegen)

# ADR-066 item 4, the generated C++ half: a `Dispatch` action becomes a call of the handler its
# case became, resolved through the state's dispatch table at generation time.
tessera_add_test_executable(codegen_reducer_tests TEST codegen_reducer
    SOURCES codegen_reducer_tests.cpp
    LIBS tessera_codegen)

# Issue #1887 slice 5a: the explicit numeric conversions `int32_t(x)`, `double(x)` ... lower, validate,
# generate a `static_cast` and evaluate (wrapping, truncating, reporting what C++ leaves undefined).
tessera_add_test_executable(codegen_numeric_cast_tests TEST codegen_numeric_cast
    SOURCES codegen_numeric_cast_tests.cpp
    LIBS tessera_codegen tessera_lowering tessera_ir_eval)

# Issue #1250: `length(x)` generates for a string and a list receiver, types as an `int`, and the
# helper the generated code calls agrees with the IR evaluator for multi-byte text.
tessera_add_test_executable(codegen_length_tests TEST codegen_length
    SOURCES codegen_length_tests.cpp
    LIBS tessera_codegen tessera_ir_eval)

# Issue #1250: `+` with a string operand concatenates (ir-v1-expr.md section 4.1), in a text child
# and in an `aria-*` prop, while `int + int` stays arithmetic; the evaluator agrees.
tessera_add_test_executable(codegen_string_concat_tests TEST codegen_string_concat
    SOURCES codegen_string_concat_tests.cpp
    LIBS tessera_codegen tessera_ir_eval)

# ADR-149 Phase 0 (issue #1893): a fully static View/Text subtree becomes one constexpr
# ComponentTemplateNode table, and every ineligible node keeps the straight-line construction.
tessera_add_test_executable(codegen_template_tests TEST codegen_template
    SOURCES codegen_template_tests.cpp
    LIBS tessera_codegen)

# Issue #1610, ADR-134: list indexing and record lists as prop arguments, through the front end.
add_executable(lowering_list_index_tests lowering_list_index_tests.cpp)
target_link_libraries(lowering_list_index_tests PRIVATE tessera_lowering tessera_ir_ids)
add_test(NAME lowering_list_index COMMAND lowering_list_index_tests)

# ADR-066 item 3: `filter`, `slice`, `.length` and the total string methods.
tessera_add_test_executable(lowering_list_ops_tests TEST lowering_list_ops
    SOURCES lowering_list_ops_tests.cpp
    LIBS tessera_lowering)

# Issue #1618: record-list map initials, record-list concat setters and conditional list initials.
tessera_add_test_executable(lowering_record_list_tests TEST lowering_record_list
    SOURCES lowering_record_list_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

# Issue #1884: `/pattern/.test(text)` lowers to the pure `regexTest` call.
tessera_add_test_executable(lowering_regex_tests TEST lowering_regex
    SOURCES lowering_regex_tests.cpp
    LIBS tessera_lowering)
# Issue #803: the strict whole-string parse behind parseIntOr/parseFloatOr. These are the C++
# pins; `ir_eval` pins the same rule for the evaluator, so the two cannot drift.
tessera_add_test_executable(parse_number_or_tests TEST parse_number_or
    SOURCES parse_number_or_tests.cpp
    LIBS tessera_scene)
# Issue #802: the static context form. The rules/lowering half; `codegen_context_runtime` covers
# the generated C++ (the provider push and the default fallback).
tessera_add_test_executable(lowering_context_tests TEST lowering_context
    SOURCES lowering_context_tests.cpp
    LIBS tessera_lowering)

# React porting gaps (#1533), from source text through code generation.
tessera_add_test_executable(react_porting_gap_tests TEST react_porting_gap
    SOURCES react_porting_gap_tests.cpp
    LIBS tessera_lowering tessera_codegen)

# Narrowing of nullable values (#1533): the refused reads and the evaluator's agreement.
tessera_add_test_executable(narrowing_tests TEST narrowing
    SOURCES narrowing_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_eval)

tessera_add_test_executable(lowering_control_reject_tests TEST lowering_control_reject
    SOURCES lowering_control_reject_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_local_inline_tests TEST lowering_local_inline
    SOURCES lowering_local_inline_tests.cpp
    LIBS tessera_lowering)

add_executable(lowering_control_determinism_tests
    lowering_control_determinism_tests.cpp)

target_link_libraries(lowering_control_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_control_determinism COMMAND lowering_control_determinism_tests)

tessera_add_test_executable(lowering_module_tests TEST lowering_module
    SOURCES lowering_module_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_module_package_tests TEST lowering_module_package
    SOURCES lowering_module_package_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_tag_controls_tests TEST lowering_tag_controls
    SOURCES lowering_tag_controls_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_dialog_tag_tests TEST lowering_dialog_tag
    SOURCES lowering_dialog_tag_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_form_value_tags_tests TEST lowering_form_value_tags
    SOURCES lowering_form_value_tags_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_field_array_tests TEST lowering_field_array
    SOURCES lowering_field_array_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_native_field_tests TEST lowering_native_field
    SOURCES lowering_native_field_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_module_reject_tests TEST lowering_module_reject
    SOURCES lowering_module_reject_tests.cpp
    LIBS tessera_lowering)

# ADR-131: named and indexed slots through lowering, validation and codegen.
tessera_add_test_executable(lowering_named_slots_tests TEST lowering_named_slots
    SOURCES lowering_named_slots_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

tessera_add_test_executable(ir_validate_slots_tests TEST ir_validate_slots
    SOURCES ir_validate_slots_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

# Issue #1610, ADR-134: the IR rules of `listIndex`, one mutation per rule.
add_executable(ir_validate_list_index_tests ir_validate_list_index_tests.cpp)
target_link_libraries(ir_validate_list_index_tests PRIVATE tessera_lowering tessera_ir_ids)
add_test(NAME ir_validate_list_index COMMAND ir_validate_list_index_tests)

# ADR-133: multi-root components through lowering and validation.
tessera_add_test_executable(lowering_multi_root_tests TEST lowering_multi_root
    SOURCES lowering_multi_root_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

tessera_add_test_executable(ir_validate_multi_root_tests TEST ir_validate_multi_root
    SOURCES ir_validate_multi_root_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

tessera_add_test_executable(lowering_module_stylesheet_tests TEST lowering_module_stylesheet
    SOURCES lowering_module_stylesheet_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

add_executable(lowering_module_determinism_tests
    lowering_module_determinism_tests.cpp)

target_link_libraries(lowering_module_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_module_determinism COMMAND lowering_module_determinism_tests)

# Field/Form are authored as real TSX sources (issue #70): the build lowers the two files under
# packages/tessera-ui/ into library_components_generated.cpp, and this test re-lowers the committed
# sources in-process to prove the embedded declaration is not stale and cannot drift.
tessera_add_test_executable(library_tsx_parity_tests TEST library_tsx_parity
    SOURCES library_tsx_parity_tests.cpp
    LIBS tessera_lowering
    DEFS
        TESSERA_LIBRARY_TSX_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")

# The build-time IR writer's expression encoder (issue #1378): each `ir::make_*` constructor has its
# own arity, and a mismatch is only caught when the generated unit is compiled. This pins the
# emitted argument shape per expression kind.
add_executable(library_emit_tests
    library_emit_tests.cpp)
target_link_libraries(library_emit_tests PRIVATE tessera_codegen_driver tessera_lowering)

target_include_directories(library_emit_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(library_emit_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME library_emit COMMAND library_emit_tests)

add_executable(paint_pass_tests
    paint_pass_tests.cpp)

target_link_libraries(paint_pass_tests PRIVATE
    tessera_scene_style
    tessera_paint
    tessera_rhi_null)

add_test(NAME paint_pass COMMAND paint_pass_tests)

# Retained draw list per clean subtree (issue #476 slice 1): a clean subtree replays as one flat list
# byte-identically, a change under it or another cull rect never replays a stale one, and budget 0
# turns it off. Pure CPU.
add_executable(subtree_paint_cache_tests
    subtree_paint_cache_tests.cpp)

target_link_libraries(subtree_paint_cache_tests PRIVATE tessera_style_assign
    tessera_paint)

add_test(NAME subtree_paint_cache COMMAND subtree_paint_cache_tests)

# Paint-pass culling (issue #487): a node whose painted reach misses PaintContext::cull skips its
# style read and emission, a clip-bounded subtree is skipped whole, and the pixels inside the rect
# (deterministic CPU canvas) and the emitted commands are identical to an unculled paint. Text that
# leaves its own box, transform frames and non-clipping parents are never culled. Pure CPU.
add_executable(paint_cull_tests
    paint_cull_tests.cpp)

target_link_libraries(paint_cull_tests PRIVATE tessera_style_assign
    tessera_paint
    tessera_software)

add_test(NAME paint_cull COMMAND paint_cull_tests)

# The cache half of the cull rules (issue #257), split from paint_cull_tests for the size limit.
add_executable(paint_cull_records_tests
    paint_cull_records_tests.cpp)

target_link_libraries(paint_cull_records_tests PRIVATE tessera_style_assign
    tessera_paint
    tessera_software)

add_test(NAME paint_cull_records COMMAND paint_cull_records_tests)

# The paint side of layout's text-fit hint (issue #490): `Node::text_fits_box` lets the paint-pass cull
# bound a plain-text payload by its box, so a fitting text node outside the rect is skipped and counted.
# Every payload paint adds on top of the plain text layout measured (spans, decoration, `max_lines`, a
# font override) and any rect that is not the layout box stays unbounded. Pure CPU, stub metrics.
add_executable(paint_cull_text_fit_tests
    paint_cull_text_fit_tests.cpp)

target_link_libraries(paint_cull_text_fit_tests PRIVATE
    tessera_frame
    tessera_paint
    tessera_software)

add_test(NAME paint_cull_text_fit COMMAND paint_cull_text_fit_tests)

# Subtree cull (issue #735, slice C): `Node::subtree_paint_bounds` caches the union of a subtree's
# painted boxes so the paint pass rejects a whole subtree at its root in O(1) instead of visiting
# every node in it. The cache is invalidated by every mutation that moves a painted pixel (through
# `mark_dirty`, plus the two writes that mark no dirty domain), an unbounded subtree is never culled,
# and a culled pass emits exactly the ops the unculled pass emitted inside the rect. Pure CPU.
add_executable(paint_subtree_cull_tests
    paint_subtree_cull_tests.cpp)

target_link_libraries(paint_subtree_cull_tests PRIVATE tessera_style_assign
    tessera_paint)

add_test(NAME paint_subtree_cull COMMAND paint_subtree_cull_tests)

# The wide-parent side table (docs/design/dirty-rendering.md): the dirty list the collect, clear and
# refresh read instead of every child, checked against a brute-force walk through a random mutation
# sequence, and the vertical index the paint pass binary-searches, checked against the same scene
# walked in full. Pure CPU.
# ChildList, the 16-byte owned-children list of a node: growth, insert, remove and destruction checked
# against a plain vector. Pure CPU.
# NodeParts, the block of 64-byte slots behind a node: every insertion order keeps every value, absent
# slots read as defaults, slots sit on cache lines. Pure CPU.
tessera_add_test_executable(node_parts_block_tests TEST node_parts_block
    SOURCES node_parts_block_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(child_list_tests TEST child_list
    SOURCES child_list_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(wide_children_tests TEST wide_children
    SOURCES wide_children_tests.cpp
    LIBS tessera_scene)

add_executable(paint_wide_cull_tests
    paint_wide_cull_tests.cpp)

target_link_libraries(paint_wide_cull_tests PRIVATE tessera_style_assign
    tessera_paint)

add_test(NAME paint_wide_cull COMMAND paint_wide_cull_tests)

# Effective opacity (#227): the ancestor product multiplies each emitted primitive (box visuals and
# text/vector/image content), an animated ancestor fade repaints the subtree, and the paint cache
# never replays a record under a different inherited product.
add_executable(paint_opacity_tests
    paint_opacity_tests.cpp)

target_link_libraries(paint_opacity_tests PRIVATE
    tessera_frame
    tessera_runtime)

add_test(NAME paint_opacity COMMAND paint_opacity_tests)

# The canvas background: the app root view's opaque colour is laid over the whole window, as a
# browser propagates the root/body background to the canvas, without changing the view's box.
add_executable(paint_canvas_background_tests
    paint_canvas_background_tests.cpp)

target_link_libraries(paint_canvas_background_tests PRIVATE
    tessera_frame
    tessera_runtime)

add_test(NAME paint_canvas_background COMMAND paint_canvas_background_tests)

# Per-run LCD eligibility at the paint seam (#471): the window permission, the per-node narrowing
# (opacity 1, translate-only) and the paint cache's record/replay of the mark.
tessera_add_test_executable(paint_lcd_eligibility_tests TEST paint_lcd_eligibility
    SOURCES paint_lcd_eligibility_tests.cpp
    LIBS tessera_style_assign tessera_paint)

tessera_add_test_executable(z_order_tests TEST z_order
    SOURCES z_order_tests.cpp
    LIBS tessera_style_assign tessera_paint)

tessera_add_test_executable(transform_tests TEST transform
    SOURCES transform_tests.cpp
    LIBS tessera_style_transform tessera_style_values)

tessera_add_test_executable(individual_transform_scroll_snap_tests TEST individual_transform_scroll_snap
    SOURCES individual_transform_scroll_snap_tests.cpp
    LIBS tessera_style_properties)

add_executable(paint_shadow_tests
    paint_shadow_tests.cpp)

target_include_directories(paint_shadow_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/paint)
target_link_libraries(paint_shadow_tests PRIVATE tessera_style_assign tessera_paint)

add_test(NAME paint_shadow COMMAND paint_shadow_tests)

tessera_add_test_executable(paint_shadow_overlay_tests TEST paint_shadow_overlay
    SOURCES paint_shadow_overlay_tests.cpp
    LIBS tessera_frame tessera_paint)

tessera_add_test_executable(paint_transform_tests TEST paint_transform
    SOURCES paint_transform_tests.cpp
    LIBS tessera_style_assign tessera_paint)

tessera_add_test_executable(scene_sticky_tests TEST scene_sticky
    SOURCES scene_sticky_tests.cpp
    LIBS tessera_style_assign tessera_paint)

tessera_add_test_executable(scene_style_sync_tests TEST scene_style_sync
    SOURCES scene_style_sync_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_layout)

tessera_add_test_executable(paint_clip_tests TEST paint_clip
    SOURCES paint_clip_tests.cpp
    LIBS tessera_style_assign tessera_paint)

# The isolated-layer sink seam (issue #227 slice 1): default off, forwarded by the recorder, stored as
# a push op plus a pop flag (per node) or a pop op (subtree list).
tessera_add_test_executable(paint_layer_tests TEST paint_layer
    SOURCES paint_layer_tests.cpp
    LIBS tessera_paint)

# The isolated-layer producer in the paint pass (issue #227 slice 4): a faded group becomes one layer
# when asked and supported, the opacity moves to the layer, the cache replays it and keys on it.
tessera_add_test_executable(paint_layer_pass_tests TEST paint_layer_pass
    SOURCES paint_layer_pass_tests.cpp
    LIBS tessera_paint tessera_style_properties)

# `mask-image` in the paint pass (issue #617 slice 3): a masked node paints as one layer with its
# mask after the children, every degraded case stays balanced, the per-node cache never replays a
# stale record for it, and a subtree draw list replays the mask only on a sink that can mask.
tessera_add_test_executable(paint_mask_tests TEST paint_mask
    SOURCES paint_mask_tests.cpp
    LIBS tessera_paint tessera_style_properties)

# `background-image: url()` and `background-clip: text`: emission order, fallbacks and grammar.
tessera_add_test_executable(paint_background_clip_tests TEST paint_background_clip
    SOURCES paint_background_clip_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_properties tessera_style_stylesheet)

tessera_add_test_executable(overflow_scroll_tests TEST overflow_scroll
    SOURCES overflow_scroll_tests.cpp
    LIBS tessera_app tessera_runtime)

tessera_add_test_executable(overflow_hit_tests TEST overflow_hit
    SOURCES overflow_hit_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_properties tessera_style_stylesheet)

# `mix-blend-mode` in the paint pass: isolation, the mode in the layer push, cache exclusion and
# subtree replay (offscreen-layers.md section 5.2g).
tessera_add_test_executable(paint_blend_tests TEST paint_blend
    SOURCES paint_blend_tests.cpp
    LIBS tessera_paint tessera_style_properties)

# The mask geometry longhands and the mask shorthand (issue #617): parsers, per-layer lists, the
# registry's grammar check and the shorthand expansion.
tessera_add_test_executable(mask_layers_tests TEST mask_layers
    SOURCES mask_layers_tests.cpp
    LIBS tessera_style_properties)

# Background layer geometry longhands and shorthand (issue #1883 slice 5).
tessera_add_test_executable(background_geometry_tests TEST background_geometry
    SOURCES background_geometry_tests.cpp
    LIBS tessera_style_stylesheet)

# Length-list interpolation of `background-size` / `background-position` (issue #1883 slice 5).
tessera_add_test_executable(background_geometry_interpolation_tests
    TEST background_geometry_interpolation
    SOURCES background_geometry_interpolation_tests.cpp
    LIBS tessera_animation)

# Per-layer background geometry in the paint pass (issue #1883 slice 5): size, position, repeat,
# tiling/clipping and the tile cap, through the paint stream and the deterministic CPU canvas.
tessera_add_test_executable(paint_background_geometry_tests
    TEST paint_background_geometry
    SOURCES paint_background_geometry_tests.cpp
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/poc/batched2d
    LIBS tessera_paint tessera_software tessera_style_stylesheet tessera_frame)

# Where each mask layer's gradient is drawn: size, position, repeat/space/round, the box clip, layer
# cycling, the tile cap and luminance stops, checked against the paint stream.
# Retained layers in the paint pass (issue #617, offscreen-layers-retention.md): the question before
# the layer, the skip on yes, the keys, the dirty contract, culling, and the subtree list.
tessera_add_test_executable(paint_layer_retain_tests TEST paint_layer_retain
    SOURCES paint_layer_retain_tests.cpp
    LIBS tessera_paint tessera_style_properties)
# Retention must not defeat viewport culling: a dirty off-screen subtree with no retained layer is
# not painted (issue #617; the cpu_benchmark and alloc budgets caught it once).
tessera_add_test_executable(paint_retain_cull_tests TEST paint_retain_cull
    SOURCES paint_retain_cull_tests.cpp
    LIBS tessera_paint tessera_style_properties)
tessera_add_test_executable(paint_mask_geometry_tests TEST paint_mask_geometry
    SOURCES paint_mask_geometry_tests.cpp
    LIBS tessera_paint tessera_style_properties)

# `filter` (issue #617): the grammar, the registry diagnostic and `@supports`.
tessera_add_test_executable(filter_value_tests TEST filter_value
    SOURCES filter_value_tests.cpp
    LIBS tessera_style_stylesheet)

# `calc()`/`min()`/`max()`/`clamp()` as a filter argument (issue #1309).
add_executable(filter_calc_tests filter_calc_tests.cpp)
target_link_libraries(filter_calc_tests PRIVATE tessera_style_values)
add_test(NAME filter_calc COMMAND filter_calc_tests)

# hwb()/lab()/lch()/oklab()/oklch()/color() (issue #1309).
add_executable(color_spaces_tests color_spaces_tests.cpp)
target_link_libraries(color_spaces_tests PRIVATE tessera_style_color)
add_test(NAME color_spaces COMMAND color_spaces_tests)

# `filter` in the paint pass: the layer chain, the cache and replay, the sync's reach.
tessera_add_test_executable(paint_filter_tests TEST paint_filter
    SOURCES paint_filter_tests.cpp
    LIBS tessera_paint tessera_style_properties)

# The CSS colour filter functions of `filter` (issue #617), held to Chromium measurements.
add_executable(filter_color_tests
    filter_color_tests.cpp)
target_include_directories(filter_color_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/paint
    ${PROJECT_SOURCE_DIR}/tests/fixtures)
target_link_libraries(filter_color_tests PRIVATE tessera_paint tessera_style_properties)
add_test(NAME filter_color COMMAND filter_color_tests)

# `clip-path` basic shapes (ADR-068 slice 4, issue #672): the parser, the record it produces, and
# the coverage rule the CPU reference and the shader share.
tessera_add_test_executable(clip_path_tests TEST clip_path
    SOURCES clip_path_tests.cpp
    LIBS tessera_paint tessera_software tessera_style_values)

# `clip-path: polygon()` (ADR-068 slice 5, issue #673): the parser, the record, and the fill-rule
# coverage the CPU reference and the shader share.
tessera_add_test_executable(clip_polygon_tests TEST clip_polygon
    SOURCES clip_polygon_tests.cpp
    LIBS tessera_paint tessera_software tessera_style_values)

tessera_add_test_executable(paint_text_tests TEST paint_text
    SOURCES paint_text_tests.cpp
    LIBS tessera_paint tessera_frame tessera_runtime)

# `text-shadow` (issue #616): grammar, paint order behind every glyph of the block (spans
# included), the bounded blur stack, the opacity fold, and the layout/ink-box invariants.
tessera_add_test_executable(paint_text_shadow_tests TEST paint_text_shadow
    SOURCES paint_text_shadow_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_scene)

# Issue #1252 item 3: a long Text in a column Stack/card must wrap at the container width, and
# paint must draw the line boxes layout measured. Runs the real layout engine, applies its boxes,
# then paints.
add_executable(layout_paint_text_wrap_tests
    layout_paint_text_wrap_tests.cpp)

target_link_libraries(layout_paint_text_wrap_tests PRIVATE tessera_style_assign tessera_paint tessera_layout
    tessera_scene tessera_text)

add_test(NAME layout_paint_text_wrap COMMAND layout_paint_text_wrap_tests)

tessera_add_test_executable(paint_text_wrap_tests TEST paint_text_wrap
    SOURCES paint_text_wrap_tests.cpp
    LIBS tessera_paint tessera_frame tessera_runtime)

# Issue #1310: `text-align` and `text-align-last` line origins (split from paint_text_wrap when it
# reached the 500-line limit).
tessera_add_test_executable(paint_text_align_tests TEST paint_text_align
    SOURCES paint_text_align_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_scene tessera_text)

tessera_add_test_executable(cpu_canvas_tests TEST cpu_canvas
    SOURCES cpu_canvas_tests.cpp
    LIBS tessera_software)

# The CPU twin of isolated layers and layer masks (issue #617): alpha from the black/white pair, the
# composite, nesting and the mask step on exact bytes.
tessera_add_test_executable(cpu_layer_tests TEST cpu_layer
    SOURCES cpu_layer_tests.cpp
    LIBS tessera_software)

# `mix-blend-mode` on the CPU twin: the blend table against hand-computed Compositing 1 values and
# `composite_blend_layer` over the black/white pair on exact bytes.
tessera_add_test_executable(cpu_blend_tests TEST cpu_blend
    SOURCES cpu_blend_tests.cpp
    LIBS tessera_software)

# Deterministic CPU-canvas golden corpus: every primitive the software backend implements (solid
# quads, coverage blend, textured quads) plus boundary geometry, asserted on exact RGBA8 bytes. The
# second executable covers the sink-level primitives (clip stacks, translate/rotation, rounded
# bounds, damage-scissored replays). No GPU, lavapipe, font, clock, or network.
tessera_add_test_executable(cpu_canvas_corpus_tests TEST cpu_canvas_corpus
    SOURCES cpu_canvas_corpus_tests.cpp
    LIBS tessera_software)

add_executable(cpu_canvas_scene_corpus_tests
    cpu_canvas_scene_corpus_tests.cpp)

target_link_libraries(cpu_canvas_scene_corpus_tests PRIVATE tessera_style_assign
    tessera_paint
    tessera_software)

add_test(NAME cpu_canvas_scene_corpus COMMAND cpu_canvas_scene_corpus_tests)

# Vulkan-free dirty-only == full-redraw equivalence: damage plan -> damage-clipped paint ->
# deterministic CPU canvas pixels. Runs on every platform; no GPU/lavapipe required.
add_executable(damage_equivalence_cpu_tests
    damage_equivalence_cpu_tests.cpp)
target_link_libraries(damage_equivalence_cpu_tests PRIVATE
    tessera_frame
    tessera_paint
    tessera_software
    tessera_runtime)
add_test(NAME damage_equivalence_cpu COMMAND damage_equivalence_cpu_tests)

add_executable(paint_text_decoration_tests
    paint_text_decoration_tests.cpp)

target_link_libraries(paint_text_decoration_tests PRIVATE
    tessera_paint tessera_frame tessera_runtime)

add_test(NAME paint_text_decoration COMMAND paint_text_decoration_tests)

add_executable(paint_text_decoration_extra_tests
    paint_text_decoration_extra_tests.cpp)

target_link_libraries(paint_text_decoration_extra_tests PRIVATE
    tessera_paint tessera_frame tessera_runtime)

add_test(NAME paint_text_decoration_extra COMMAND paint_text_decoration_extra_tests)
add_executable(paint_text_preedit_tests
    paint_text_preedit_tests.cpp)

target_link_libraries(paint_text_preedit_tests PRIVATE tessera_style_assign
    tessera_paint tessera_text_edit)

add_test(NAME paint_text_preedit COMMAND paint_text_preedit_tests)

# The caret box paint draws, exposed so a platform IME can answer `requestCursorUpdates` with the
# SAME geometry (issue #189, android-lane.md section 3.18). Pure over a laid-out `TextLayout`, so it
# runs on every lane with no GPU and no device.
add_executable(paint_caret_box_tests
    paint_caret_box_tests.cpp)

target_link_libraries(paint_caret_box_tests PRIVATE
    tessera_paint)

add_test(NAME paint_caret_box COMMAND paint_caret_box_tests)

tessera_add_test_executable(forms_model_tests TEST forms_model
    SOURCES forms_model_tests.cpp
    LIBS tessera_forms)

tessera_add_test_executable(forms_async_tests TEST forms_async
    SOURCES forms_async_tests.cpp
    LIBS tessera_forms tessera_runtime)

# useForm/zod bridge (ADR-107): schema import, field arrays, formState facade.
foreach(forms_bridge_test forms_schema_import forms_field_array forms_session)
    add_executable(${forms_bridge_test}_tests ${forms_bridge_test}_tests.cpp)
    target_link_libraries(${forms_bridge_test}_tests PRIVATE tessera_forms)
    add_test(NAME ${forms_bridge_test} COMMAND ${forms_bridge_test}_tests)
endforeach()

tessera_add_test_executable(input_pipeline_tests TEST input_pipeline
    SOURCES input_pipeline_tests.cpp
    LIBS tessera_input_pump)

# Issue #1183: the pump reports fired accelerators and runs the owner's post-dispatch hook.
tessera_add_test_executable(input_pump_behavior_tests TEST input_pump_behavior
    SOURCES input_pump_behavior_tests.cpp
    LIBS tessera_input_pump)

# In-app drag and drop (ADR-091, docs/specs/drag-and-drop-v1.md).
tessera_add_test_executable(drag_drop_tests TEST drag_drop
    SOURCES drag_drop_tests.cpp
    LIBS tessera_input_pump)

# Files dragged in from the operating system (drag-and-drop-v1.md section 9).
tessera_add_test_executable(file_drop_tests TEST file_drop
    SOURCES file_drop_tests.cpp
    LIBS tessera_input_pump tessera_behavior)

tessera_add_test_executable(file_dialog_tests TEST file_dialog
    SOURCES file_dialog_tests.cpp
    LIBS tessera_behavior tessera_testing)

if (TARGET tessera_app_window)
    tessera_add_test_executable(app_file_dialogs_tests TEST app_file_dialogs
        SOURCES app_file_dialogs_tests.cpp
        LIBS tessera_app_window tessera_appfw_shell tessera_testing
        INCLUDES ${PROJECT_SOURCE_DIR}/src/app)
endif()

tessera_add_test_executable(input_hover_tests TEST input_hover
    SOURCES input_hover_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(input_text_tests TEST input_text
    SOURCES input_text_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(input_accelerator_tests TEST input_accelerator
    SOURCES input_accelerator_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(key_binding_matches_tests TEST key_binding_matches
    SOURCES key_binding_matches_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(scroll_tests TEST scroll_core
    SOURCES scroll_tests.cpp
    LIBS tessera_style_assign tessera_scene tessera_paint tessera_layout)

tessera_add_test_executable(scroll_pan_tests TEST scroll_pan
    SOURCES scroll_pan_tests.cpp
    LIBS tessera_input_pump)

tessera_add_test_executable(scroll_zoom_tests TEST scroll_zoom
    SOURCES scroll_zoom_tests.cpp
    LIBS tessera_input_pump)

tessera_add_test_executable(scroll_zoom_double_tap_tests TEST scroll_zoom_double_tap
    SOURCES scroll_zoom_double_tap_tests.cpp
    LIBS tessera_input_pump)

tessera_add_test_executable(touch_action_tests TEST touch_action
    SOURCES touch_action_tests.cpp
    LIBS tessera_input_pump tessera_style_apply tessera_style_properties)

tessera_add_test_executable(scroll_focus_tests TEST scroll_focus
    SOURCES scroll_focus_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(scroll_insets_tests TEST scroll_insets
    SOURCES scroll_insets_tests.cpp
    LIBS tessera_style_assign tessera_scene tessera_paint)

tessera_add_test_executable(a11y_tree_tests TEST a11y_tree
    SOURCES a11y_tree_tests.cpp a11y_semantics_tests.cpp
    LIBS tessera_style_assign tessera_accessibility)

# A hosted custom element in the a11y tree (issue #1432 slice 4, spec section 10): the bridge's
# semantics source wired into build_a11y_tree - role/name/value/description precedence,
# presentation skip, truncation, focus states, parked/disabled/detached answers. Shares the
# scene-suite fixtures (separate target so the a11y suite above stays element-free).
add_executable(a11y_custom_element_tests
    a11y_custom_element_tests.cpp)

target_include_directories(a11y_custom_element_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
target_link_libraries(a11y_custom_element_tests PRIVATE
    tessera_accessibility tessera_element_scene tessera_element tessera_runtime)

add_test(NAME a11y_custom_element COMMAND a11y_custom_element_tests)

# Live regions: aria-live resolution in the builder and snapshot-diff announcements.
tessera_add_test_executable(a11y_live_tests TEST a11y_live
    SOURCES a11y_live_tests.cpp
    LIBS tessera_accessibility)

add_executable(aria_modal_tests
    aria_modal_tests.cpp)

target_link_libraries(aria_modal_tests PRIVATE tessera_accessibility)

target_compile_features(aria_modal_tests PRIVATE cxx_std_23)

add_test(NAME aria_modal COMMAND aria_modal_tests)

tessera_add_test_executable(schema_tests TEST schema_table
    SOURCES schema_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(schema_markdown_tests TEST schema_markdown
    SOURCES schema_markdown_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(schema_alias_tests TEST schema_alias
    SOURCES schema_alias_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(schema_types_tests TEST schema_types
    SOURCES schema_types_tests.cpp
    LIBS tessera_schema)

# The project-file policy the MCP server and the Wasm module share (designer-studio-v1.md section 7).
tessera_add_test_executable(schema_project_files_tests TEST schema_project_files
    SOURCES schema_project_files_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(schema_layering_tests TEST schema_layering
    SOURCES schema_layering_tests.cpp
    LIBS tessera_schema
    DEFS
        TESSERA_SCHEMA_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/schema")

tessera_add_test_executable(schema_alias_status_tests TEST schema_alias_status
    SOURCES schema_alias_status_tests.cpp
    LIBS tessera_schema
    DEFS
        TESSERA_ALIASES_DOC="${PROJECT_SOURCE_DIR}/docs/specs/jsx-intrinsics-v1/html-aliases.md")

tessera_add_test_executable(schema_focus_group_tests TEST schema_focus_group
    SOURCES schema_focus_group_tests.cpp
    LIBS tessera_schema)

tessera_add_test_executable(schema_golden_tests TEST schema_golden
    SOURCES schema_golden_tests.cpp
    LIBS tessera_schema_dump_core
    DEFS
        TESSERA_SCHEMA_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/schema")

tessera_add_test_executable(gesture_arena_tests TEST gesture_arena
    SOURCES gesture_arena_tests.cpp
    LIBS tessera_input)

tessera_add_test_executable(gesture_recognizer_tests TEST gesture_recognizers
    SOURCES gesture_recognizer_tests.cpp
    LIBS tessera_input)

tessera_add_test_executable(gesture_pipeline_tests TEST gesture_pipeline
    SOURCES gesture_pipeline_tests.cpp
    LIBS tessera_input_pump)

tessera_add_test_executable(gesture_scene_tests TEST gesture_scene
    SOURCES gesture_scene_tests.cpp
    LIBS tessera_input_pump tessera_style_layout)

# Headless generated-UI integration demo (task-56). The canonical target definition lives in
# tests/integration/CMakeLists.txt; this include is the build fallback until the root CMakeLists
# (Lead-owned) adds tests/integration. Both paths are guarded to stay idempotent.
include(${PROJECT_SOURCE_DIR}/tests/integration/CMakeLists.txt)

tessera_add_test_executable(image_diff_tests TEST image_diff
    SOURCES image_diff_tests.cpp
    LIBS tessera_golden)

tessera_add_test_executable(layout_scheduler_tests TEST layout_scheduler
    SOURCES layout_scheduler_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(layout_signature_tests TEST layout_signature
    SOURCES layout_signature_tests.cpp
    LIBS tessera_style_assign tessera_layout)

# The cached "no absolute descendant" fact must drop on every edit that could add one (docs/design/
# performance-findings.md 3.4b).
tessera_add_test_executable(layout_absolute_cache_tests TEST layout_absolute_cache
    SOURCES layout_absolute_cache_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(layout_block_fill_tests TEST layout_block_fill
    SOURCES layout_block_fill_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(layout_grid_aspect_ratio_tests TEST layout_grid_aspect_ratio
    SOURCES layout_grid_aspect_ratio_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(scroll_content_tests TEST scroll_content
    SOURCES scroll_content_tests.cpp
    LIBS tessera_style_assign tessera_layout)

tessera_add_test_executable(paint_wrap_policy_tests TEST paint_wrap_policy
    SOURCES paint_wrap_policy_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(swapchain_tests TEST swapchain
    SOURCES swapchain_tests.cpp
    LIBS tessera_rhi_null)

# RHI 1.30 pipeline cache blob on the null backend (ADR-144, issue #1860): identity, round trip,
# corrupt and mismatched blob drops.
tessera_add_test_executable(pipeline_cache_tests TEST pipeline_cache
    SOURCES pipeline_cache_tests.cpp
    LIBS tessera_rhi_null tessera_testing)

# The shared retire rule (ADR-053 decision 2): backend-independent, so it runs on every platform
# with a fake completion source and needs no GPU.
tessera_add_test_executable(retire_queue_tests TEST retire_queue
    SOURCES retire_queue_tests.cpp
    LIBS tessera_rhi_shared)

# The RHI -> Metal mapping tables (ADR-053). API-free, so they run on every host; the device half
# is Apple-only and gated in src/rendering/backend/metal/CMakeLists.txt.
tessera_add_test_executable(metal_mapping_tests TEST metal_mapping
    SOURCES metal_mapping_tests.cpp
    LIBS tessera_metal_mapping)

# The MSL shader table (ADR-053 decision 2). API-free; the table is populated only when the build
# embedded cross-compiled MSL, and both states are covered.
tessera_add_test_executable(metal_shader_registry_tests TEST metal_shader_registry
    SOURCES metal_shader_registry_tests.cpp
    LIBS tessera_metal_mapping)

tessera_add_test_executable(io_executor_tests TEST io_executor
    SOURCES io_executor_tests.cpp
    LIBS tessera_runtime)

# Prefetch on reactivation (#1859, ADR-147 decision 4): bounded single-flight worker prefetch,
# coalescing, executor/registration bounds, cancellation and the platform page hint, all through
# ManualIoExecutor with an injected prefetch arm.
tessera_add_test_executable(reactivation_prefetch_tests TEST reactivation_prefetch
    SOURCES reactivation_prefetch_tests.cpp
    LIBS tessera_runtime)

# Each subsystem below keeps its test registration in its own folder so two slices never edit this
# list at the same time; add_subdirectory stays here so the list remains the single index.
add_subdirectory(automation)
add_subdirectory(virtual)
add_subdirectory(boundary)
add_subdirectory(a11y)
add_subdirectory(harness)
add_subdirectory(manifest)
add_subdirectory(scale)
# The live-connection TSX test (ADR-114) runs under TestApp; its target is declared with the other
# generated-component tests in src/compiler/codegen, which must not link the kit itself.
if (TARGET codegen_live_tsx_runtime_tests AND TARGET tessera_testing)
    target_link_libraries(codegen_live_tsx_runtime_tests PRIVATE tessera_testing)
endif ()
if (TARGET library_pininput_runtime_tests AND TARGET tessera_testing)
    target_link_libraries(library_pininput_runtime_tests PRIVATE tessera_testing)
endif ()
if (TARGET library_bottomsheet_switcher_runtime_tests AND TARGET tessera_testing)
    target_link_libraries(library_bottomsheet_switcher_runtime_tests PRIVATE tessera_testing)
endif ()

if (TARGET library_tour_runtime_tests AND TARGET tessera_testing)
    target_link_libraries(library_tour_runtime_tests PRIVATE tessera_testing)
endif ()
if (TARGET library_topnav_runtime_tests AND TARGET tessera_testing)
    target_link_libraries(library_topnav_runtime_tests PRIVATE tessera_testing)
endif ()

# App-level test support (issue #454): the `tessera_testing` kit's own contract and its acceptance
# tests. Own directory for the same reason as the others: one `add_subdirectory` here keeps this file
# the single index while the slice owns its own registrations.
add_subdirectory(testing)
add_subdirectory(forms_rhf)
add_subdirectory(row_instances)
add_subdirectory(field_array_app)

# The photo-viewer sample (issue #1861): its base is generated from the shipped TSX by the host CLI.
if (TARGET tessera_codegen_cli AND TARGET tessera_testing AND NOT CMAKE_CROSSCOMPILING)
    set(_photo_viewer_dir ${PROJECT_SOURCE_DIR}/samples/photo-viewer)
    set(_photo_viewer_gen ${CMAKE_CURRENT_BINARY_DIR}/photo_viewer)
    add_custom_command(
        OUTPUT ${_photo_viewer_gen}/PhotoViewer.g.hpp ${_photo_viewer_gen}/PhotoViewer.hpp
               ${_photo_viewer_gen}/PhotoViewer.cpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_photo_viewer_gen}
        COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                --out ${_photo_viewer_gen} --namespace photo_viewer
                ${_photo_viewer_dir}/PhotoViewer.tsx
        DEPENDS tessera_codegen_cli ${_photo_viewer_dir}/PhotoViewer.tsx
                ${_photo_viewer_dir}/photo-viewer.css
        COMMENT "Generating the photo-viewer sample base"
        VERBATIM)
    tessera_add_test_executable(photo_viewer_tests TEST photo_viewer
        SOURCES photo_viewer_tests.cpp ${_photo_viewer_gen}/PhotoViewer.cpp
                ${_photo_viewer_gen}/PhotoViewer.g.hpp
        LIBS tessera_testing tessera_scene tessera_input_pump
        INCLUDES ${_photo_viewer_gen}
        FEATURES cxx_std_23)
    target_compile_definitions(photo_viewer_tests PRIVATE
        TESSERA_PHOTO_VIEWER_CSS="${_photo_viewer_dir}/photo-viewer.css")
endif ()
add_subdirectory(dom_tsx)
# Behaviour of the tessera-ui components, from fixture pages over the shipped TSX.
add_subdirectory(library_behaviour)
# In-app drag and drop from TSX (ADR-091): the sample compiled and driven under TestApp.
add_subdirectory(dnd_tsx)
add_subdirectory(library_sortable)
# The updater (issue #1862).
if (NOT EMSCRIPTEN)
    add_subdirectory(update)
endif ()
# Build-time names and style tables from TSX (ADR-120): generated component under TestApp.
add_subdirectory(static_style)
# Add-on conformance fixture (ADR-082 slice 7): one add-on with element, service and stylesheet.
add_subdirectory(add_on_conformance)
# Add-on WGSL registration (ADR-082 slice 4): the generated table through webgpu::ShaderRegistry.
add_subdirectory(add_on_wgsl)
# Custom-element shader references on the WebGPU lane (issue #1137): the generated element registry
# resolves `acme.uvgradient` to the embedded WGSL module through webgpu::ShaderRegistry.
add_subdirectory(add_on_element_wgsl)

# ICU-backed text tests exist only when the reduced-data option is on (CI keeps it off).
if (TESSERA_ICU_REDUCED_DATA)
    add_subdirectory(icu)
endif()

tessera_add_test_executable(css_module_isolation_tests TEST css_module_isolation
    SOURCES css_module_isolation_tests.cpp
    LIBS tessera_css_module tessera_style_stylesheet)

tessera_add_test_executable(attribute_declarations_tests TEST attribute_declarations
    SOURCES attribute_declarations_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(container_query_tests TEST container_query
    SOURCES container_query_tests.cpp
    LIBS tessera_style_stylesheet)

# Container-query length units (`cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax`): the parser through the
# layout engine, the style sheet's "uses container units" gate, and the settle tracker's
# resize invalidation.
tessera_add_test_executable(container_units_tests TEST container_units
    SOURCES container_units_tests.cpp
    LIBS tessera_layout tessera_style_stylesheet tessera_scene)

tessera_add_test_executable(container_query_settle_tests TEST container_query_settle
    SOURCES container_query_settle_tests.cpp
    LIBS tessera_scene_style tessera_layout)

add_executable(tofu_placeholder_tests
    tofu_placeholder_tests.cpp)

target_link_libraries(tofu_placeholder_tests PRIVATE tessera_text)

add_test(NAME tofu_placeholder COMMAND tofu_placeholder_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/EmptyNotdef.ttf")

# IR expression and action evaluator (docs/specs/ir-v1.md sections 4.1 and 4.2).
tessera_add_test_executable(ir_eval_binary32_tests TEST ir_eval_binary32
    SOURCES ir_eval_binary32_tests.cpp
    LIBS tessera_ir_eval)

tessera_add_test_executable(ir_eval_tests TEST ir_eval
    SOURCES ir_eval_tests.cpp
    LIBS tessera_ir_eval)
# ADR-140 section 5 (#1802): the Evaluator::Budget contract (steps, value bytes, depth).
tessera_add_test_executable(ir_eval_budget_tests TEST ir_eval_budget
    SOURCES ir_eval_budget_tests.cpp
    LIBS tessera_ir_eval)


# Number text and the message read. Split out of ir_eval_tests.cpp (source-size limit).
tessera_add_test_executable(ir_eval_message_tests TEST ir_eval_message
    SOURCES ir_eval_message_tests.cpp
    LIBS tessera_ir_eval)

# The colour conversions behind the colour picker (`hexToHsv`, `hsvToHex`), helpers and evaluator.
tessera_add_test_executable(color_ops_tests TEST color_ops
    SOURCES color_ops_tests.cpp
    LIBS tessera_ir_eval tessera_scene)

# ADR-100: the string predicates of the evaluator. Split out of ir_eval_tests.cpp (source-size limit).
tessera_add_test_executable(ir_eval_string_tests TEST ir_eval_string
    SOURCES ir_eval_string_tests.cpp
    LIBS tessera_ir_eval tessera_scene)

# Issue #1610, ADR-134: the evaluator's `listIndex` (range, path, lazy fallback, scope changes).
add_executable(ir_eval_list_index_tests ir_eval_list_index_tests.cpp)
target_link_libraries(ir_eval_list_index_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_list_index COMMAND ir_eval_list_index_tests)

# Issue #1625: the `list.sort()` forms. Split out of ir_eval_tests.cpp (source-size limit).
tessera_add_test_executable(ir_eval_list_sort_tests TEST ir_eval_list_sort
    SOURCES ir_eval_list_sort_tests.cpp
    LIBS tessera_ir_eval)

# Issue #1533: the evaluator's value `list.map`/`list.reduce` (empty forms, chaining, budget).
add_executable(ir_eval_list_map_reduce_tests ir_eval_list_map_reduce_tests.cpp)
target_link_libraries(ir_eval_list_map_reduce_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_list_map_reduce COMMAND ir_eval_list_map_reduce_tests)

# Issue #1533 slice C: the evaluator's loop jumps and early return (break/continue/return,
# nesting, budget charges, copy-on-success refusal).
add_executable(ir_eval_handler_control_tests ir_eval_handler_control_tests.cpp)
target_link_libraries(ir_eval_handler_control_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_handler_control COMMAND ir_eval_handler_control_tests)

# ADR-111 item 4 / issue #1533: `map<string,V>` values and map-key loop sources in the evaluator.
add_executable(ir_eval_map_tests ir_eval_map_tests.cpp)
target_link_libraries(ir_eval_map_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_map COMMAND ir_eval_map_tests)

# Issue #1533 slice D: the folded block-memo conditional in the evaluator (branch selection,
# guard chains, budget steps of a folded memo read).
add_executable(ir_eval_block_memo_tests ir_eval_block_memo_tests.cpp)
target_link_libraries(ir_eval_block_memo_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_block_memo COMMAND ir_eval_block_memo_tests)

# ADR-051 slice 5: record values in the evaluator. Split out of ir_eval_tests.cpp when that file
# crossed the 500-line hard limit.
tessera_add_test_executable(ir_eval_record_tests TEST ir_eval_record
    SOURCES ir_eval_record_tests.cpp
    LIBS tessera_ir_eval)

# ADR-140 section 2 (#1796): unknown/JSON trees, tuples, narrowing and checked casts.
tessera_add_test_executable(ir_eval_dynamic_tests TEST ir_eval_dynamic
    SOURCES ir_eval_dynamic_tests.cpp
    LIBS tessera_ir_eval)

# ADR-140 sections 1 and 2 (#1796): tier flag, TESSERA_TIER_DYNAMIC_* and dynamicFeatures.
tessera_add_test_executable(interpreter_tier_tests TEST interpreter_tier
    SOURCES interpreter_tier_tests.cpp
    LIBS tessera_lowering tessera_ir_eval tessera_ir_ids)

# ADR-140 section 2 (#1796): dynamic expressions lowered and evaluated (split for size).
tessera_add_test_executable(interpreter_tier_eval_tests TEST interpreter_tier_eval
    SOURCES interpreter_tier_eval_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# ADR-140 section 3.3 (#1798): the interpreter standard library (table-driven per built-in).
tessera_add_test_executable(interpreter_stdlib_eval_tests TEST interpreter_stdlib_eval
    SOURCES interpreter_stdlib_eval_tests.cpp
    LIBS tessera_ir_eval)

# ADR-140 section 3.3 (#1798): Date/Intl/random host seams and the stdlib budget contract.
tessera_add_test_executable(interpreter_stdlib_host_tests TEST interpreter_stdlib_host
    SOURCES interpreter_stdlib_host_tests.cpp
    LIBS tessera_ir_eval tessera_runtime)

# ADR-140 section 3.3 (#1798): interpreted TSX end-to-end for the standard library.
tessera_add_test_executable(interpreter_stdlib_tsx_tests TEST interpreter_stdlib_tsx
    SOURCES interpreter_stdlib_tsx_tests.cpp
    LIBS tessera_scene_preview tessera_lowering tessera_ir_eval tessera_ir_ids)

# ADR-140 sections 3.1 and 3.2 (#1797): function values, closures, dynamic and recursive components.
tessera_add_test_executable(interpreter_functions_tests TEST interpreter_functions
    SOURCES interpreter_function_tests.cpp
    LIBS tessera_scene_preview tessera_lowering tessera_ir_eval tessera_ir_ids)

# ADR-140 (#1796): the IR validation and JSON of dynamic expressions and dynamicFeatures.
add_executable(ir_dynamic_tests ir_dynamic_tests.cpp)
target_link_libraries(ir_dynamic_tests PRIVATE tessera_test_ir_samples tessera_ir)
add_test(NAME ir_dynamic COMMAND ir_dynamic_tests)

# #1069: a scalar callback call hands its evaluated argument to the payload sink.
tessera_add_test_executable(ir_eval_prop_payload_tests TEST ir_eval_prop_payload
    SOURCES ir_eval_prop_payload_tests.cpp
    LIBS tessera_ir_eval)

# Issue #1728: an event callback call hands its whole payload record to the payload sink.
tessera_add_test_executable(ir_eval_prop_event_tests TEST ir_eval_prop_event
    SOURCES ir_eval_prop_event_tests.cpp
    LIBS tessera_ir_eval)

# ADR-067 spike #661: the pending-UI model on its own (Suspense fallback/restore/keep-on-refresh,
# the transition mark's isPending, the stale-epoch drop). Header-only, so it links nothing.
add_executable(pending_model_tests
    pending_model_tests.cpp)

target_include_directories(pending_model_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

add_test(NAME pending_model COMMAND pending_model_tests)

# #656: the ResourceView seam a Suspense boundary reads, over the fake resource and the data store.
tessera_add_test_executable(pending_resource_tests TEST pending_resource
    SOURCES pending_resource_tests.cpp
    LIBS tessera_runtime)

# StateCell helpers behind generated snapshot_state() (issue #7).
add_executable(state_snapshot_tests
    state_snapshot_tests.cpp)

target_include_directories(state_snapshot_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

add_test(NAME state_snapshot COMMAND state_snapshot_tests)

# Numeric identity assignment for the IR (docs/specs/automation-ids-v1.md sections 2-3).
tessera_add_test_executable(ir_ids_tests TEST ir_ids
    SOURCES ir_ids_tests.cpp
    LIBS tessera_ir_ids)

# Stable component identity (docs/specs/automation-ids-v1.md section 2.1): insertion/reorder of
# components keeps or intentionally moves ids, and inserting a library component keeps the
# generated C++ of the untouched components byte-identical.
add_executable(ir_ids_stability_tests
    ir_ids_stability_tests.cpp)

target_link_libraries(ir_ids_stability_tests PRIVATE
    tessera_ir_ids
    tessera_lowering
    tessera_codegen)

target_compile_definitions(ir_ids_stability_tests PRIVATE
    TESSERA_LIBRARY_TSX_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")

add_test(NAME ir_ids_stability COMMAND ir_ids_stability_tests)

tessera_add_test_executable(animation_event_tests TEST animation_event
    SOURCES animation_event_tests.cpp
    LIBS tessera_animation)

# ADR-120 slice 3: symbol overloads of the by-name controls, symbols and ids in events, and the queue
# policy (a terminal event is never dropped). Replaces operator new to prove the controls allocate
# nothing.
tessera_add_test_executable(animation_symbol_tests TEST animation_symbol
    SOURCES animation_symbol_tests.cpp
    LIBS tessera_animation)
tessera_allow_allocator_override(animation_symbol_tests)

tessera_add_test_executable(animation_lifecycle_tests TEST animation_lifecycle
    SOURCES animation_lifecycle_tests.cpp
    LIBS tessera_animation)

tessera_add_test_executable(animation_scene_events_tests TEST animation_scene_events
    SOURCES animation_scene_events_tests.cpp
    LIBS tessera_frame tessera_runtime)

tessera_add_test_executable(frame_pipeline_spring_tests TEST frame_pipeline_spring
    SOURCES frame_pipeline_spring_tests.cpp
    LIBS tessera_frame tessera_runtime)

# TickHost integration (ADR-135): the pipeline advances registered content hosts, pushes reduced
# motion ahead of them, and wakes the loop while a host still owes a frame.
add_executable(frame_pipeline_tick_host_tests
    frame_pipeline_tick_host_tests.cpp)

target_link_libraries(frame_pipeline_tick_host_tests PRIVATE
    tessera_frame tessera_runtime tessera_motion_figure_host)

add_test(NAME frame_pipeline_tick_host COMMAND frame_pipeline_tick_host_tests)

tessera_add_test_executable(webgpu_mapping_tests TEST webgpu_mapping
    SOURCES webgpu_mapping_tests.cpp
    LIBS tessera_webgpu_mapping)

# The FramePipeline/AppHost-owned per-node paint cache (docs/design/dirty-rendering.md 5.4): a
# settled frame replays its records, output stays byte-identical to the uncached pass, and a
# style/tree generation change invalidates instead of replaying the previous generation.
add_executable(frame_paint_cache_tests
    frame_paint_cache_tests.cpp)

target_link_libraries(frame_paint_cache_tests PRIVATE
    tessera_app
    tessera_frame
    tessera_runtime)

add_test(NAME frame_paint_cache COMMAND frame_paint_cache_tests)

# The adaptive render-scale extent consumer (docs/design/performance.md 6.1): the presented extent,
# the quantized device (glyph) scale and the controller's adaptive multiplier turn into the render
# target extent, with fractional rounding, the 1-pixel floor and exact identity at scale 1.0. Pure
# CPU: no GPU, window or clock.
tessera_add_test_executable(render_target_extent_tests TEST render_target_extent
    SOURCES render_target_extent_tests.cpp
    LIBS tessera_scale)

# --- Inline spans in Text (issue #229) ---------------------------------------------------------
tessera_add_test_executable(lowering_document_tag_tests TEST lowering_document_tag
    SOURCES lowering_document_tag_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_inline_span_tests TEST lowering_inline_span
    SOURCES lowering_inline_span_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(lowering_inline_group_tests TEST lowering_inline_group
    SOURCES lowering_inline_group_tests.cpp
    LIBS tessera_lowering)

# `a href` and `label htmlFor` (issue #542).
tessera_add_test_executable(lowering_links_labels_tests TEST lowering_links_labels
    SOURCES lowering_links_labels_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(ir_inline_span_tests TEST ir_inline_span
    SOURCES ir_inline_span_tests.cpp
    LIBS tessera_test_ir_samples tessera_ir)

tessera_add_test_executable(paint_text_span_tests TEST paint_text_span
    SOURCES paint_text_span_tests.cpp
    LIBS tessera_style_assign tessera_paint tessera_scene)

tessera_add_test_executable(list_style_tests TEST list_style
    SOURCES list_style_tests.cpp
    LIBS tessera_paint tessera_scene tessera_style_stylesheet tessera_animation)

tessera_add_test_executable(list_style_marker_tests TEST list_style_marker
    SOURCES list_style_marker_tests.cpp
    LIBS tessera_paint tessera_scene tessera_style_properties)

add_executable(counters_tests counters_tests.cpp)
target_link_libraries(counters_tests PRIVATE tessera_scene tessera_style_stylesheet)
add_test(NAME counters COMMAND counters_tests)

add_executable(list_style_image_tests list_style_image_tests.cpp)
target_link_libraries(list_style_image_tests PRIVATE tessera_paint tessera_scene tessera_style_properties tessera_text)
add_test(NAME list_style_image COMMAND list_style_image_tests)

add_executable(list_style_inside_tests list_style_inside_tests.cpp)
target_link_libraries(list_style_inside_tests PRIVATE tessera_paint tessera_scene tessera_style_properties tessera_text)
add_test(NAME list_style_inside COMMAND list_style_inside_tests)

tessera_add_test_executable(a11y_span_tests TEST a11y_span
    SOURCES a11y_span_tests.cpp
    LIBS tessera_style_assign tessera_accessibility)

tessera_add_test_executable(a11y_table_tests TEST a11y_table
    SOURCES a11y_table_tests.cpp
    LIBS tessera_style_assign tessera_accessibility)

tessera_add_test_executable(a11y_table_grid_tests TEST a11y_table_grid
    SOURCES a11y_table_grid_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(codegen_span_tests TEST codegen_span
    SOURCES codegen_span_tests.cpp
    LIBS tessera_codegen)

# Issue #286: a callback prop forwarded to an event (`onClick={onPress}`) lowers to a `callProp`
# action, validates, and generates a guarded call of the prop's std::function.
tessera_add_test_executable(lowering_callback_forward_tests TEST lowering_callback_forward
    SOURCES lowering_callback_forward_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids
    DEFS
        TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")

# Issue #1069: a callback prop that carries one scalar (`(value: int) => void`).
tessera_add_test_executable(lowering_list_callback_tests TEST lowering_list_callback
    SOURCES lowering_list_callback_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

tessera_add_test_executable(lowering_scalar_callback_tests TEST lowering_scalar_callback
    SOURCES lowering_scalar_callback_tests.cpp
    LIBS tessera_lowering)

# Issue #1728: a callback prop that carries one event payload record (`(e: PointerEvent) => void`).
tessera_add_test_executable(lowering_event_callback_tests TEST lowering_event_callback
    SOURCES lowering_event_callback_tests.cpp
    LIBS tessera_lowering)

# Issue #291: an imported component shadows an intrinsic element of the same name.
tessera_add_test_executable(lowering_import_shadow_tests TEST lowering_import_shadow
    SOURCES lowering_import_shadow_tests.cpp
    LIBS tessera_lowering)

# A component's early `return`, `switch` and chained conditionals lower to conditional roots.
tessera_add_test_executable(lowering_early_return_tests TEST lowering_early_return
    SOURCES lowering_early_return_tests.cpp
    LIBS tessera_lowering)

# Chart series sample storage (issue #182, docs/specs/chart-series-v1.md): fixed capacity,
# overwrite-oldest, logical oldest -> newest iteration. The test replaces the global operator
# new/delete (the technique tests/benchmarks/stylesheet/benchmark_counters.cpp uses) and proves that
# appends, reads, iteration and clear allocate zero blocks and zero bytes after construction.
add_executable(chart_series_ring_tests
    chart_series_ring_tests.cpp
    chart_series_ring_allocation.cpp)

target_include_directories(chart_series_ring_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/include)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(chart_series_ring_tests)

add_test(NAME chart_series_ring COMMAND chart_series_ring_tests)

# Options-object chart API foundations (docs/design/chart-options-api.md): nice/time axis scales,
# bar layout, scatter/bubble layout and their probes. Pure geometry, one executable per area.
foreach (chart_area IN ITEMS chart_scale chart_bar_layout chart_scatter_layout chart_layout_probe
                               chart_pattern chart_gradient chart_shape chart_curve chart_options_fill
                               chart_sankey chart_sankey_draw chart_sankey_tween
                               chart_text chart_text_draw chart_options_text
                               chart_tree_layout chart_tree_edge
                               chart_companion_text chart_sankey_text tree_chart_text
                               chart_map_projection chart_map_arc chart_map_geo chart_map_choropleth
                               chart_map_hex chart_map_cluster)
    add_executable(${chart_area}_tests ${chart_area}_tests.cpp)
    target_link_libraries(${chart_area}_tests PRIVATE tessera_chart)
    add_test(NAME ${chart_area} COMMAND ${chart_area}_tests)
endforeach()

# Time model (docs/design/chart-time-model.md): calendar and value types, strict ISO 8601, zones
# with gap and overlap policies, then the chart view, zone-aware ticks and data-input diagnostics.
foreach (time_area IN ITEMS time_calendar time_iso8601 time_zone calendar_math)
    add_executable(${time_area}_tests ${time_area}_tests.cpp)
    target_link_libraries(${time_area}_tests PRIVATE tessera_time)
    add_test(NAME ${time_area} COMMAND ${time_area}_tests)
endforeach()
foreach (chart_time_area IN ITEMS chart_time_view chart_time_axis chart_time_input)
    add_executable(${chart_time_area}_tests ${chart_time_area}_tests.cpp)
    target_link_libraries(${chart_time_area}_tests PRIVATE tessera_chart)
    add_test(NAME ${chart_time_area} COMMAND ${chart_time_area}_tests)
endforeach()

# Chart interaction foundation (docs/design/chart-interaction.md): viewport, brush, windowing,
# tooltip, legend, keyboard navigation, and the controller wired through the surface and the host.
foreach (chart_interact IN ITEMS chart_viewport chart_tooltip chart_overlay)
    add_executable(${chart_interact}_tests ${chart_interact}_tests.cpp)
    target_link_libraries(${chart_interact}_tests PRIVATE tessera_chart)
    add_test(NAME ${chart_interact} COMMAND ${chart_interact}_tests)
endforeach()
add_executable(chart_interaction_tests chart_interaction_tests.cpp)
target_link_libraries(chart_interaction_tests PRIVATE
    tessera_chart tessera_chart_host tessera_rhi_null tessera_accessibility)
add_test(NAME chart_interaction COMMAND chart_interaction_tests)
# TreeChart scene component: structure, tween, pan/zoom, windowing, keyboard (headless).
add_executable(tree_chart_tests tree_chart_tests.cpp)
target_link_libraries(tree_chart_tests PRIVATE tessera_chart_tree)
add_test(NAME tree_chart COMMAND tree_chart_tests)
# StockChart (docs/design/chart-companion-types.md section 2): glyph layout, indicators against
# hand-computed series, the business-time scale, then the record, scene and streaming raster.
foreach (stock_area IN ITEMS stock_candles stock_indicators stock_calendar stock_chart stock_chart_text)
    add_executable(${stock_area}_tests ${stock_area}_tests.cpp)
    target_link_libraries(${stock_area}_tests PRIVATE tessera_chart)
    add_test(NAME ${stock_area} COMMAND ${stock_area}_tests)
endforeach()
# GanttChart foundation (docs/design/chart-companion-types.md section 4): task model and diagnostics,
# dependency graph and critical path, calendar and timeline, scheduling and editing, layout and
# routing, drawing and the retained raster. Pure units, one executable per area.
foreach (gantt_area IN ITEMS gantt_model gantt_graph gantt_calendar gantt_edit gantt_layout gantt_draw gantt_text)
    add_executable(${gantt_area}_tests ${gantt_area}_tests.cpp)
    target_link_libraries(${gantt_area}_tests PRIVATE tessera_chart)
    add_test(NAME ${gantt_area} COMMAND ${gantt_area}_tests)
endforeach()
set_tests_properties(gantt_layout gantt_graph PROPERTIES TIMEOUT 120)

# ChartTween (docs/design/chart-apexcharts-parity.md section 3): fixed-instant tween tests, the
# idle zero-wake guarantee and the runtime-loop bridge.
add_executable(chart_tween_tests chart_tween_tests.cpp)
target_link_libraries(chart_tween_tests PRIVATE tessera_chart_tween_loop)
add_test(NAME chart_tween COMMAND chart_tween_tests)

# Options record, validation, bar / scatter scene geometry and the options ChartSurface.
add_executable(chart_options_tests chart_options_tests.cpp)
target_link_libraries(chart_options_tests PRIVATE tessera_chart tessera_rhi_null)
add_test(NAME chart_options COMMAND chart_options_tests)

# Options chart animation: initial Grow, set_spec tween, reduced motion, idle zero-wake, host tick.
add_executable(chart_options_animation_tests chart_options_animation_tests.cpp)
target_link_libraries(chart_options_animation_tests PRIVATE
    tessera_chart tessera_chart_host tessera_chart_tween_loop tessera_rhi_null tessera_accessibility)
add_test(NAME chart_options_animation COMMAND chart_options_animation_tests)

# Line, area and pie animation, and hover emphasis of the options chart and pie (parity doc
# section 3): fixed-instant tests, final-frame equality, idle zero-wake, hover tween.
foreach (chart_anim_area IN ITEMS chart_line_anim chart_pie_anim chart_hover)
    add_executable(${chart_anim_area}_tests ${chart_anim_area}_tests.cpp)
    target_link_libraries(${chart_anim_area}_tests PRIVATE
        tessera_chart tessera_chart_host tessera_chart_tween_loop tessera_rhi_null tessera_accessibility)
    add_test(NAME ${chart_anim_area} COMMAND ${chart_anim_area}_tests)
endforeach()

# Polar charts (radialBar, gauge, polarArea, radar, funnel, pyramid; docs/design/chart-polar.md):
# pure layout, drawing and validation units, then the raster (animation, hover, keyboard, legend).
foreach (chart_polar_area IN ITEMS chart_polar chart_polar_draw chart_polar_text chart_polar_anim
                                  chart_polar_ui)
    add_executable(${chart_polar_area}_tests ${chart_polar_area}_tests.cpp)
    target_link_libraries(${chart_polar_area}_tests PRIVATE
        tessera_chart tessera_chart_host tessera_chart_tween_loop tessera_rhi_null tessera_accessibility)
    add_test(NAME ${chart_polar_area} COMMAND ${chart_polar_area}_tests)
endforeach()

# Sankey diagram raster and its ChartSurface factory (issue #1614, sankey_chart.hpp).
add_executable(sankey_chart_tests sankey_chart_tests.cpp)
target_link_libraries(sankey_chart_tests PRIVATE tessera_chart tessera_rhi_null)
add_test(NAME sankey_chart COMMAND sankey_chart_tests)

# Axes and composition (docs/design/chart-axes-composition.md): the axis scales and the rescale tween,
# the composed (mixed) options chart scene, text, animation and tooltip, and the synced charts.
foreach (chart_axes_area IN ITEMS chart_axis chart_composed chart_composed_text chart_composed_anim chart_composed_interact chart_sync)
    add_executable(${chart_axes_area}_tests ${chart_axes_area}_tests.cpp)
    target_link_libraries(${chart_axes_area}_tests PRIVATE tessera_chart)
    add_test(NAME ${chart_axes_area} COMMAND ${chart_axes_area}_tests)
endforeach()

# Issue #239: a `{children}` Slot in a salted project gets a uiId and no automation id.
tessera_add_test_executable(ir_ids_slot_tests TEST ir_ids_slot
    SOURCES ir_ids_slot_tests.cpp
    LIBS tessera_lowering tessera_ir_ids)

# Issue #239: the Button stylesheet compiles cleanly and reads only tokens every Instrument theme
# defines.
tessera_add_test_executable(library_button_style_tests TEST library_button_style
    SOURCES library_button_style_tests.cpp
    LIBS tessera_style_theme
    DEFS
        TESSERA_BUTTON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/button.css"
        TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

# Issue #1183: behaviors forward through composition (static and per-item children). Goldens in
# tests/golden/codegen/behavior_forward/ are owned by `behavior_forward_tests --write`.
add_executable(behavior_forward_tests
    behavior_forward_tests.cpp)
target_link_libraries(behavior_forward_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(behavior_forward_tests PRIVATE
    TESSERA_BUTTON_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Button.tsx"
    TESSERA_SPINNER_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Spinner.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME behavior_forward COMMAND behavior_forward_tests)

# #1527: the host binding supplies the window's layout read model and title sink to the behaviors.
add_executable(host_behavior_binding_tests
    host_behavior_binding_tests.cpp)
target_link_libraries(host_behavior_binding_tests PRIVATE tessera_scene tessera_layout
    tessera_accessibility)
target_compile_features(host_behavior_binding_tests PRIVATE cxx_std_23)
add_test(NAME host_behavior_binding COMMAND host_behavior_binding_tests)

# Issue #239: the library Button lowers, validates under a salt and generates C++.
add_executable(library_button_lowering_tests
    library_button_lowering_tests.cpp)
target_link_libraries(library_button_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_button_lowering_tests PRIVATE
    TESSERA_BUTTON_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Button.tsx"
    TESSERA_SPINNER_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Spinner.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_button_lowering COMMAND library_button_lowering_tests)

# The library PinInput lowers with its demo; `--write` owns the committed goldens under
# tests/golden/codegen/pininput that the runtime test compiles.
add_executable(library_pininput_lowering_tests
    library_pininput_lowering_tests.cpp)
target_link_libraries(library_pininput_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_pininput_lowering_tests PRIVATE
    TESSERA_PININPUT_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/PinInput.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_pininput_lowering COMMAND library_pininput_lowering_tests)

# Issue #1653: the library ScrollSpy composition lowers with its demo; `--write` owns the committed
# goldens under tests/golden/codegen/scrollspy that the runtime test compiles.
add_executable(library_scrollspy_lowering_tests
    library_scrollspy_lowering_tests.cpp)
target_link_libraries(library_scrollspy_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_scrollspy_lowering_tests PRIVATE
    TESSERA_SCROLLSPY_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/ScrollSpy.tsx"
    TESSERA_OUTLINE_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Outline.tsx"
    TESSERA_OUTLINEITEM_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/OutlineItem.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_scrollspy_lowering COMMAND library_scrollspy_lowering_tests)

# Issue #1617: the library Carousel lowers with PageControl page dots; `--write` owns the committed
# goldens under tests/golden/codegen/carousel that the runtime test compiles.
add_executable(library_carousel_lowering_tests
    library_carousel_lowering_tests.cpp)
target_link_libraries(library_carousel_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_carousel_lowering_tests PRIVATE
    TESSERA_CAROUSEL_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Carousel.tsx"
    TESSERA_PAGECONTROL_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/PageControl.tsx"
    TESSERA_PAGECONTROLDOT_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/PageControlDot.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_carousel_lowering COMMAND library_carousel_lowering_tests)

# Issue #1706: the library LineChart composition lowers with its demo; `--write` owns the
# committed goldens under tests/golden/codegen/linechart that the runtime test compiles.
add_executable(library_line_chart_lowering_tests
    library_line_chart_lowering_tests.cpp)
target_link_libraries(library_line_chart_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_line_chart_lowering_tests PRIVATE
    TESSERA_LINE_CHART_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/LineChart.tsx"
    TESSERA_AREA_CHART_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/AreaChart.tsx"
    TESSERA_CHART_AXIS_Y_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/ChartAxisY.tsx"
    TESSERA_CHART_GRID_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/ChartGrid.tsx"
    TESSERA_BAR_CHART_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/BarChart.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_line_chart_lowering COMMAND library_line_chart_lowering_tests)

# Issue #997: the library CapsuleStatus slot content lowers, validates and generates C++.
add_executable(library_capsule_status_tests
    library_capsule_status_tests.cpp)
target_link_libraries(library_capsule_status_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_capsule_status_tests PRIVATE
    TESSERA_CAPSULE_STATUS_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/CapsuleStatus.tsx"
    TESSERA_CAPSULE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/live-capsule.css")
add_test(NAME library_capsule_status COMMAND library_capsule_status_tests)

# ADR-064 tier 3 (docs/specs/components/Indicator.md): Indicator lowers, gets identity, validates
# and generates, and indicator.css styles every class the component can set.
add_executable(library_indicator_tests
    library_indicator_tests.cpp)
target_link_libraries(library_indicator_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_indicator_tests PRIVATE
    TESSERA_INDICATOR_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Indicator.tsx"
    TESSERA_INDICATOR_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/indicator.css")
add_test(NAME library_indicator COMMAND library_indicator_tests)

# ADR-064 tier 3 (docs/specs/components/{PasswordInput,SearchInput}.md): the two field variants,
# stateful, so they lower as projects; `secure` and `inputMode` are their distinguishing props.
add_executable(library_text_variants_tests
    library_text_variants_tests.cpp)
target_link_libraries(library_text_variants_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_text_variants_tests PRIVATE
    TESSERA_PASSWORD_INPUT_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/PasswordInput.tsx"
    TESSERA_SEARCH_INPUT_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/SearchInput.tsx"
    TESSERA_TEXTFIELD_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/textfield.css")
add_test(NAME library_text_variants COMMAND library_text_variants_tests)

# Issue #1090: the library fields forward `readOnly` to the intrinsic, which the generated editor
# wires (`set_read_only`).
add_executable(library_text_field_readonly_tests
    library_text_field_readonly_tests.cpp)
target_link_libraries(library_text_field_readonly_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_text_field_readonly_tests PRIVATE
    TESSERA_TEXT_FIELD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/TextField.tsx"
    TESSERA_TEXT_AREA_FIELD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/TextAreaField.tsx"
    TESSERA_TEXTFIELD_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/textfield.css")
add_test(NAME library_text_field_readonly COMMAND library_text_field_readonly_tests)
# ADR-047 (issue #1246): the single-line `TextField` forwards its payload-free `onSubmit` to the
# `TextInput`, which codegen wires to the editor's Enter dispatch; the multi-line `TextAreaField`
# does not offer it (Enter inserts a newline). Both lower as projects (they keep `useState`).
add_executable(library_text_field_submit_tests
    library_text_field_submit_tests.cpp)
target_link_libraries(library_text_field_submit_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_text_field_submit_tests PRIVATE
    TESSERA_TEXT_FIELD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/TextField.tsx"
    TESSERA_TEXT_AREA_FIELD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/TextAreaField.tsx")
add_test(NAME library_text_field_submit COMMAND library_text_field_submit_tests)

# Issue #1083: the library fields forward onFocus/onBlur on their root box (Focus/Blur bubble from
# the input), so the input keeps its event slots for the editor and `onSubmit`.
add_executable(library_field_focus_tests
    library_field_focus_tests.cpp)
target_link_libraries(library_field_focus_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_field_focus_tests PRIVATE
    TESSERA_TEXT_FIELD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/TextField.tsx"
    TESSERA_TEXT_AREA_FIELD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/TextAreaField.tsx")
add_test(NAME library_field_focus COMMAND library_field_focus_tests)

# ADR-064 tier 1 (docs/specs/components/{Kbd,Code}.md): two label-in-a-box primitives lower, get
# identity, validate and generate, and their sheets use the mono face.
add_executable(library_kbd_code_tests
    library_kbd_code_tests.cpp)
target_link_libraries(library_kbd_code_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_kbd_code_tests PRIVATE
    TESSERA_KBD_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Kbd.tsx"
    TESSERA_CODE_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Code.tsx"
    TESSERA_KBD_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/kbd.css"
    TESSERA_CODE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/code.css")
add_test(NAME library_kbd_code COMMAND library_kbd_code_tests)

# ADR-064 tier 1 (docs/specs/components/{Label,AspectRatio}.md): Label and AspectRatio lower, get
# identity, validate and generate; AspectRatio carries the engine `aspect-ratio` style.
add_executable(library_label_aspect_tests
    library_label_aspect_tests.cpp)
target_link_libraries(library_label_aspect_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_label_aspect_tests PRIVATE
    TESSERA_ASPECT_RATIO_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/AspectRatio.tsx"
    TESSERA_LABEL_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Label.tsx"
    TESSERA_ASPECT_RATIO_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/aspect-ratio.css"
    TESSERA_LABEL_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/label.css")
add_test(NAME library_label_aspect COMMAND library_label_aspect_tests)

# ADR-064 layout and utility components (docs/specs/components/{Center,LineClamp,MetadataList,
# OverflowList,Resizable,MediaTheme,SyntaxTheme}.md): each lowers, gets identity, validates; sheets
# style the public parts.
add_executable(library_layout_utility_tests
    library_layout_utility_tests.cpp)
target_link_libraries(library_layout_utility_tests PRIVATE
    tessera_lowering tessera_ir_ids)
target_compile_definitions(library_layout_utility_tests PRIVATE
    TESSERA_UI_PACKAGE_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_layout_utility COMMAND library_layout_utility_tests)

# Cross-file contracts of packages/tessera-ui: no class styled by two sheets (they share one layer), and
# every icon a component draws itself is in the shipped set.
tessera_add_test_executable(library_sheet_contract_tests
    TEST library_sheet_contract
    SOURCES library_sheet_contract_tests.cpp
    DEFS TESSERA_UI_PACKAGE_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    FEATURES cxx_std_23)

# ADR-064 tier 3 (docs/specs/components/SegmentedControl.md): a controlled one-of-many control with a
# handler, so it lowers as a project, and segmented.css styles the rail and the chosen segment.
add_executable(library_segmented_control_tests
    library_segmented_control_tests.cpp)
target_link_libraries(library_segmented_control_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_segmented_control_tests PRIVATE
    TESSERA_SEGMENTED_CONTROL_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/SegmentedControl.tsx"
    TESSERA_SEGMENTED_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/segmented.css")
add_test(NAME library_segmented_control COMMAND library_segmented_control_tests)

# ADR-064 tier 3 (docs/specs/components/ToggleButton.md): a stateful control, so it lowers as a
# project through the ordinary codegen path, and button.css carries its `tbtn-on` look.
add_executable(library_toggle_button_tests
    library_toggle_button_tests.cpp)
target_link_libraries(library_toggle_button_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_toggle_button_tests PRIVATE
    TESSERA_TOGGLE_BUTTON_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/ToggleButton.tsx"
    TESSERA_BUTTON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/button.css")
add_test(NAME library_toggle_button COMMAND library_toggle_button_tests)

# ADR-064 tier 1 (docs/specs/components/StatusDot.md): StatusDot lowers, gets identity, validates
# and generates, and status-dot.css styles every class the component can set.
add_executable(library_status_dot_tests
    library_status_dot_tests.cpp)
target_link_libraries(library_status_dot_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_status_dot_tests PRIVATE
    TESSERA_STATUS_DOT_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/StatusDot.tsx"
    TESSERA_STATUS_DOT_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/status-dot.css")
add_test(NAME library_status_dot COMMAND library_status_dot_tests)

# ADR-064 tier 5 (docs/specs/components/Item.md): a presentational selectable row whose required
# `onSelect` is one handler, so it lowers through the ordinary codegen path (like Tab and Radio),
# and item.css styles every class the component can set.
add_executable(library_item_tests
    library_item_tests.cpp)
target_link_libraries(library_item_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_item_tests PRIVATE
    TESSERA_ITEM_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Item.tsx"
    TESSERA_ITEM_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/item.css")
add_test(NAME library_item COMMAND library_item_tests)

# ADR-064 tier 3 (docs/specs/components/CheckboxList.md): the group composes a stateful Checkbox, so
# it lowers as a project through the ordinary codegen path rather than the presentational writer.
add_executable(library_checkbox_list_tests
    library_checkbox_list_tests.cpp)
target_link_libraries(library_checkbox_list_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_checkbox_list_tests PRIVATE
    TESSERA_CHECKBOX_LIST_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/CheckboxList.tsx"
    TESSERA_CHECKBOX_LIST_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/checkbox-list.css"
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_checkbox_list COMMAND library_checkbox_list_tests)

# ADR-064 tier 1 (docs/specs/components/ScrollableArea.md): the wrapper over the `Scroll` intrinsic
# lowers, gets identity, validates and generates, exposes a `content` part, and its sheet styles it.
add_executable(library_scrollable_area_tests
    library_scrollable_area_tests.cpp)
target_link_libraries(library_scrollable_area_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_scrollable_area_tests PRIVATE
    TESSERA_SCROLLABLE_AREA_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/ScrollableArea.tsx"
    TESSERA_SCROLLABLE_AREA_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/scrollable-area.css")
add_test(NAME library_scrollable_area COMMAND library_scrollable_area_tests)

# ADR-064 (docs/specs/components/{Grid,NumberInput}.md): Grid is presentational and pinned through
# the ordinary lowering path (its root carries the inline track template); NumberInput keeps state
# and handlers, so it lowers as a project.
add_executable(library_number_grid_tests
    library_number_grid_tests.cpp)
target_link_libraries(library_number_grid_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_number_grid_tests PRIVATE
    TESSERA_GRID_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Grid.tsx"
    TESSERA_NUMBER_INPUT_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/NumberInput.tsx"
    TESSERA_GRID_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/grid.css"
    TESSERA_NUMBER_INPUT_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/number-input.css")
add_test(NAME library_number_grid COMMAND library_number_grid_tests)

# Issue #1063 (docs/specs/components/{Heading,Divider,Spacer,Card,Stack}.md): the stage-1
# foundations and layout components lower, declare their props with defaults, validate and generate
# C++, their sheets style their classes, and the Settings starter consumes them without the old
# fake View classes. The ProgressBar fluid-width note (#1167) is checked here too.
add_executable(library_stage1_tests library_stage1_tests.cpp)
target_link_libraries(library_stage1_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_stage1_tests PRIVATE
    TESSERA_UI_PACKAGE_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_SETTINGS_PAGE="${PROJECT_SOURCE_DIR}/samples/settings/SettingsPage.tsx")
add_test(NAME library_stage1 COMMAND library_stage1_tests)

# Issue #240: the Switch, Checkbox and Radio stylesheets compile, read only theme tokens and name no
# color literal.
tessera_add_test_executable(library_controls_style_tests TEST library_controls_style
    SOURCES library_controls_style_tests.cpp
    LIBS tessera_style_theme
    DEFS
        TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
        TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

# `accent-color`: the cascade publishes the engine-owned `--tessera-accent-color` signal (auto
# absent, currentColor resolved per element), the library's control parts read it with the theme
# `--accent` fallback, and a paint sink observes the changed fill.
add_executable(accent_color_tests
    accent_color_tests.cpp)
target_link_libraries(accent_color_tests PRIVATE
    tessera_paint
    tessera_style_stylesheet)
target_compile_definitions(accent_color_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME accent_color COMMAND accent_color_tests)

# Issue #530: the Icon stylesheet compiles, names no color, and flips only a directional icon.
tessera_add_test_executable(library_icon_style_tests TEST library_icon_style
    SOURCES library_icon_style_tests.cpp
    LIBS tessera_style_stylesheet
    DEFS
        TESSERA_ICON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/icon.css")

# Issue #530: the library Icon lowers with the generated glyph table, validates under a salt and
# generates C++ (the committed Icon goldens under tests/golden/codegen).
add_executable(library_icon_lowering_tests
    library_icon_lowering_tests.cpp)
target_link_libraries(library_icon_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_icon_lowering_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_icon_lowering COMMAND library_icon_lowering_tests)

# SafeArea in the app host (#223): resolved insets become padding or margin before layout, per-edge
# keyboard easing under the manual clock, reduced motion, and no layout for unchanged insets.
tessera_add_test_executable(app_safe_area_tests TEST app_safe_area
    SOURCES app_safe_area_tests.cpp
    LIBS tessera_app tessera_runtime)

# Issue #301: TwoPane under the simulated fold postures (flat, book, tabletop), through a real
# AppHost with the component's stylesheet.
tessera_add_test_executable(library_two_pane_runtime_tests TEST library_two_pane_runtime
    SOURCES library_two_pane_runtime_tests.cpp
    LIBS tessera_app tessera_runtime tessera_hal_window
    DEFS TESSERA_TWO_PANE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/two-pane.css")

# AlertDialog and CommandPalette widths across window sizes.
tessera_add_test_executable(library_dialog_width_tests TEST library_dialog_width
    SOURCES library_dialog_width_tests.cpp
    LIBS tessera_app tessera_runtime tessera_style_theme
    DEFS
        TESSERA_ALERTDIALOG_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/alertdialog.css"
        TESSERA_COMMANDPALETTE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/commandpalette.css"
        TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

# SidebarItem's optional icon, count and level: indent, trailing count and the collapsed rail.
tessera_add_test_executable(library_sidebar_layout_tests TEST library_sidebar_layout
    SOURCES library_sidebar_layout_tests.cpp
    LIBS tessera_app tessera_runtime tessera_style_theme
    DEFS
        TESSERA_SIDEBAR_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/sidebar.css"
        TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

# Issue #302: overlay layers, handles, hit order, modal scrim/focus/semantics through a real AppHost.
tessera_add_test_executable(overlay_host_tests TEST overlay_host
    SOURCES overlay_host_tests.cpp
    LIBS tessera_app tessera_runtime tessera_accessibility)

# Issue #302 slice 2: placement math, anchored placement, dismissal and the input hook.
tessera_add_test_executable(overlay_placement_tests TEST overlay_placement
    SOURCES overlay_placement_tests.cpp
    LIBS tessera_scene)

add_executable(overlay_dismiss_tests
    overlay_dismiss_tests.cpp)

target_link_libraries(overlay_dismiss_tests PRIVATE tessera_app tessera_runtime tessera_accessibility
    tessera_input_pump)

add_test(NAME overlay_dismiss COMMAND overlay_dismiss_tests)

# Issues #1048 and #1059: the engine side of a declarative `<Overlay open anchor>`.
tessera_add_test_executable(overlay_binding_tests TEST overlay_binding
    SOURCES overlay_binding_tests.cpp
    LIBS tessera_app tessera_runtime tessera_accessibility)

# Issue #1616: overlay stable-id anchors, anchor ring and scrim cutout through a real AppHost.
tessera_add_test_executable(overlay_spotlight_tests TEST overlay_spotlight
    SOURCES overlay_spotlight_tests.cpp
    LIBS tessera_app tessera_runtime tessera_accessibility)

# System buttons as normalized events (issue #445, docs/specs/studio-device-profiles-v1.md section 4):
# Back dispatch (overlay, route, unhandled), the Home/Recents/Power mappings, Volume delivery, the
# section 3 ordering, and the saved-state record. Deterministic: the synthetic injector and
# `ManualClock` only.
add_executable(system_buttons_tests
    system_buttons_tests.cpp)

target_include_directories(system_buttons_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/tests/unit)

target_link_libraries(system_buttons_tests PRIVATE tessera_app tessera_runtime tessera_accessibility
    tessera_input_pump tessera_appfw_navigation tessera_hal_window)

add_test(NAME system_buttons COMMAND system_buttons_tests)

# Issue #1654: the library TopNav lowers with its data-driven More menu (useOverflow) and the
# legacy children form; `--write` owns the goldens under tests/golden/codegen/topnav that the
# runtime test compiles.
add_executable(library_topnav_lowering_tests
    library_topnav_lowering_tests.cpp)
target_link_libraries(library_topnav_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_topnav_lowering_tests PRIVATE
    TESSERA_UI_PACKAGE_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_topnav_lowering COMMAND library_topnav_lowering_tests)

# Issue #223: the library SafeArea lowers, validates under a salt and generates C++.
add_executable(library_safe_area_lowering_tests
    library_safe_area_lowering_tests.cpp)
target_link_libraries(library_safe_area_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_safe_area_lowering_tests PRIVATE
    TESSERA_SAFE_AREA_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/SafeArea.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_safe_area_lowering COMMAND library_safe_area_lowering_tests)

# BottomSheetSwitcher FR3: the switcher TSX lowers, validates under a salt and generates C++
# (the panel-scoped focus wiring), and the demo page's goldens feed its runtime test.
add_executable(library_bottomsheet_switcher_lowering_tests
    library_bottomsheet_switcher_lowering_tests.cpp)
target_link_libraries(library_bottomsheet_switcher_lowering_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_bottomsheet_switcher_lowering_tests PRIVATE
    TESSERA_BOTTOMSHEET_SWITCHER_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/BottomSheetSwitcher.tsx"
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME library_bottomsheet_switcher_lowering COMMAND library_bottomsheet_switcher_lowering_tests)

# Issue #1616: Tour.tsx lowers to a modal Overlay anchored by stable element id with ring/cutout,
# record-list steps (ADR-134) and named controls.
add_executable(library_tour_tests
    library_tour_tests.cpp)
target_link_libraries(library_tour_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_tour_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_tour_lowering COMMAND library_tour_tests)

# Border widths snap to whole device pixels at paint time (display-aware-rendering.md S3).
tessera_add_test_executable(paint_border_snap_tests TEST paint_border_snap
    SOURCES paint_border_snap_tests.cpp
    LIBS tessera_style_assign tessera_paint)

# Dashed/dotted border segments along each edge (issue #1885), including the rounded corner clip
# and its device mapping under a transform.
tessera_add_test_executable(paint_border_dash_tests TEST paint_border_dash
    SOURCES paint_border_dash_tests.cpp
    LIBS tessera_style_assign tessera_paint)

# CSS `text-decoration` and `vertical-align` (docs/design/text-decoration.md): value grammar,
# registry/shorthand/@supports, the computed-value mapping, and the painted rules and baseline shift.
tessera_add_test_executable(container_shorthand_tests TEST container_shorthand
    SOURCES container_shorthand_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(text_decoration_tests TEST text_decoration
    SOURCES text_decoration_tests.cpp
    LIBS tessera_paint tessera_text tessera_style_properties)

# The dense per-generation style memo (issue #735, slice G): reference stability across resolves,
# `keep_entries`, the restyle digest record, the outside-the-tree answer and the container-source
# bypass. Registered here, appended, so no existing entry moves.
tessera_add_test_executable(scene_style_memo_tests TEST scene_style_memo
    SOURCES scene_style_memo_tests.cpp
    LIBS tessera_style_stylesheet)

# The foundation value layer alone (ADR-148): links tessera_value and nothing else, so it also proves
# the layer is self-contained. The boundary readers stay empty until a parser installs itself.
tessera_add_test_executable(value_codec_tests TEST value_codec
    SOURCES value_codec_tests.cpp
    LIBS tessera_value)

# The symbol table of ADR-086 (slice 1): idempotent interning, dense stable ids, find without
# interning, and name stability under growth. Appended, so no existing entry moves.
tessera_add_test_executable(symbol_table_tests TEST symbol_table
    SOURCES symbol_table_tests.cpp
    LIBS tessera_scene)

# Selector matching on symbols (ADR-086 slice 3): the symbol matcher and the indexed match agree with
# a plain string comparison over a grid of views and selectors, including a spilled class list.
tessera_add_test_executable(symbol_match_tests TEST symbol_match
    SOURCES symbol_match_tests.cpp
    LIBS tessera_style_selector)

# Build-time names (ADR-120 slice 1): the constexpr symbol and class-list tables a generated module
# installs, the agreement of a constant with the string path, and the zero-allocation proof.
tessera_add_test_executable(static_names_tests TEST static_names
    SOURCES static_names_tests.cpp
    LIBS tessera_scene)

add_executable(static_names_hash_pin_tests
    static_names_hash_pin_tests.cpp)
target_link_libraries(static_names_hash_pin_tests PRIVATE tessera_scene tessera_codegen_plan)
target_include_directories(static_names_hash_pin_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/compiler/codegen/src)
add_test(NAME static_names_hash_pin COMMAND static_names_hash_pin_tests)

# ADR-086 slice 86e: the codegen ARIA key/role tables agree with the engine enums and emit
# constants only for exact canonical spellings (aliases and custom names stay symbol/text).
add_executable(aria_codegen_constants_tests
    aria_codegen_constants_tests.cpp)
target_link_libraries(aria_codegen_constants_tests PRIVATE tessera_scene tessera_codegen_plan)
target_include_directories(aria_codegen_constants_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/compiler/codegen/src)
add_test(NAME aria_codegen_constants COMMAND aria_codegen_constants_tests)

add_executable(codegen_constant_expr_tests
    codegen_constant_expr_tests.cpp)
target_link_libraries(codegen_constant_expr_tests PRIVATE tessera_codegen)
target_include_directories(codegen_constant_expr_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/compiler/codegen/src)
add_test(NAME codegen_constant_expr COMMAND codegen_constant_expr_tests)

tessera_add_test_executable(static_names_allocation TEST static_names_allocation
    SOURCES static_names_allocation.cpp
    LIBS tessera_scene)
tessera_allow_allocator_override(static_names_allocation)

# Selection over static text (issue #279, follow-up of #217): each `user-select` value, the
# ancestor-inherited case, the shapes a drag produces, and the rule that a copy never includes
# `none` text. Appended, so no existing entry moves.
add_executable(selection_controller_tests
    selection_controller_tests.cpp)
# The controller lives beside the editing core (`tessera_text_edit`): it needs `hit_test_point`
# from the text layer and the `UserSelect` value from the scene types, and it must not pull either
# into the shaping layer.
target_link_libraries(selection_controller_tests PRIVATE tessera_text_edit tessera_text)
add_test(NAME selection_controller COMMAND selection_controller_tests)

# Static-text selection through the real router (issue #1326 slice 2): press/drag/release and the
# copy chord over timestamped events, with the bridge in `tessera_app` (the test includes its
# internal header from src/app, like the frame tests include src/ui/frame headers).
add_executable(static_selection_tests
    static_selection_tests.cpp)
target_include_directories(static_selection_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection COMMAND static_selection_tests)

# Slice T4: a lent paint metrics source reaches the bridge through the host's slot - the same
# point lands on different bytes under the stub and under a wide-advance source, clearing the
# lend restores the stub exactly, and the host setter drives the shipped seam. Same link shape.
add_executable(static_selection_metrics_tests
    static_selection_metrics_tests.cpp)
target_include_directories(static_selection_metrics_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_metrics_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard tessera_runtime)
add_test(NAME static_selection_metrics COMMAND static_selection_metrics_tests)

# The scope snapshot collector (issue #1326 slice 3a): capture order/filtering/caps and id+serial
# validation, driven through the bridge's test seam. Same link shape as static_selection above.
add_executable(static_selection_scope_tests
    static_selection_scope_tests.cpp)
target_include_directories(static_selection_scope_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_scope_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection_scope COMMAND static_selection_scope_tests)

# Ctrl+A scope selection (issue #1326 slice 3b): contain plumbing, the run-top scope rule, chord
# priority/spellings/gating and the extent form, through the real router + bridge. Same link
# shape as the two registrations above.
add_executable(static_selection_select_all_tests
    static_selection_select_all_tests.cpp)
target_include_directories(static_selection_select_all_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_select_all_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection_select_all COMMAND static_selection_select_all_tests)

# Cross-node drag, paint fan-out and the extent copy join (issue #1326 slice 3c): same link
# shape as the registrations above. The join/containment cases live in the copy suite (the
# pair would exceed the 500-line source cap).
add_executable(static_selection_cross_node_tests
    static_selection_cross_node_tests.cpp)
target_include_directories(static_selection_cross_node_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_cross_node_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection_cross_node COMMAND static_selection_cross_node_tests)

add_executable(static_selection_cross_node_copy_tests
    static_selection_cross_node_copy_tests.cpp)
target_include_directories(static_selection_cross_node_copy_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_cross_node_copy_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection_cross_node_copy COMMAND static_selection_cross_node_copy_tests)

# The accessibility-facing selection description/update hooks (issue #1326 tail T3b): per-node
# segments, caret tracking, serial validation, and the AT-SPI caret/range install path.
add_executable(static_selection_accessible_tests
    static_selection_accessible_tests.cpp)
target_include_directories(static_selection_accessible_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_accessible_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection_accessible COMMAND static_selection_accessible_tests)

# Drag-select autoscroll (issue #1326 tail): a drag held in a scroll ancestor's edge zone steps it
# every frame, the endpoint follows the moving content, release stops it, and the nearest scroller
# wins without chaining. Same link shape as the static-selection registrations above plus scroll.
add_executable(static_selection_autoscroll_tests
    static_selection_autoscroll_tests.cpp)
target_include_directories(static_selection_autoscroll_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_autoscroll_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard)
add_test(NAME static_selection_autoscroll COMMAND static_selection_autoscroll_tests)

# Touch selection handles + long-press word selection (issue #1326 tail, G-02): handle paint
# gated on a readable selection, an endpoint-only handle drag through the 44 dp target, and the
# pump's long-press translation. Links paint for the handle paint assertions.
add_executable(static_selection_touch_tests
    static_selection_touch_tests.cpp)
target_include_directories(static_selection_touch_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(static_selection_touch_tests PRIVATE tessera_app tessera_text_edit tessera_hal_clipboard tessera_input_pump)
add_test(NAME static_selection_touch COMMAND static_selection_touch_tests)

# The `ui/services.json` reader (docs/specs/services-manifest-v1.md, issue #177).
tessera_add_test_executable(services_manifest_tests TEST services_manifest
    SOURCES services_manifest_tests.cpp
    LIBS tessera_services_manifest)

tessera_add_test_executable(services_typings_tests TEST services_typings
    SOURCES services_typings_tests.cpp
    LIBS tessera_services_manifest)

# The add-on fields of `tessera-package.json` (ADR-082 slice 1, docs/specs/add-on-manifest-v1.md): the
# parser alone, linked from the driver sources it covers.
add_executable(add_on_manifest_tests
    add_on_manifest_tests.cpp)
target_link_libraries(add_on_manifest_tests PRIVATE tessera_codegen_driver tessera_codegen_project tessera_lowering)

target_include_directories(add_on_manifest_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(add_on_manifest_tests PRIVATE tessera_harness)

add_test(NAME add_on_manifest COMMAND add_on_manifest_tests)

# The elements manifest reader and `elements.d.ts` (ADR-082 slice 3).
add_executable(elements_manifest_tests
    elements_manifest_tests.cpp)
target_link_libraries(elements_manifest_tests PRIVATE tessera_codegen_driver tessera_lowering)

target_include_directories(elements_manifest_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(elements_manifest_tests PRIVATE tessera_harness)

add_test(NAME elements_manifest COMMAND elements_manifest_tests)
# Capability vocabulary and acceptance for add-ons (ADR-082 slice 6): the pure checker.
add_executable(add_on_capabilities_tests
    add_on_capabilities_tests.cpp)
target_link_libraries(add_on_capabilities_tests PRIVATE tessera_codegen_driver tessera_lowering)

target_include_directories(add_on_capabilities_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
    ${PROJECT_SOURCE_DIR}/src/compiler/analyzer/include)
target_link_libraries(add_on_capabilities_tests PRIVATE tessera_harness)

add_test(NAME add_on_capabilities COMMAND add_on_capabilities_tests)

# `useService<T>()` from TSX (ADR-050 section 3.1, docs/specs/services-manifest-v1.md, issue #177):
# the rules, the lowering and the evaluator half.
tessera_add_test_executable(services_frontend_tests TEST services_frontend
    SOURCES services_frontend_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# Shim packages (ADR-058 class B; issues #549 and #550): the coverage-table diagnostics and the
# `useNavigate` lowering to the built-in router service.
tessera_add_test_executable(shim_router_tests TEST shim_router
    SOURCES shim_router_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# Nested routes, `Outlet` and `useParams` of the react-router shim (issue #1118).
tessera_add_test_executable(shim_router_nested_tests TEST shim_router_nested
    SOURCES shim_router_nested_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# Cross-file `useOutletContext<T>` (issue #1187 item 1): split from shim_router_nested at the
# source-size gate.
tessera_add_test_executable(shim_router_crossfile_tests TEST shim_router_crossfile
    SOURCES shim_router_crossfile_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# `useBlocker`, `useSearchParams` and `<Navigate>` of the react-router shim (ADR-105, issues #1528, #1529).
tessera_add_test_executable(shim_router_guards_tests TEST shim_router_guards
    SOURCES shim_router_guards_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# ADR-121 (#1563): lazy route elements build on first show, idle hint and ineligibility diagnostic.
tessera_add_test_executable(shim_router_lazy_tests TEST shim_router_lazy
    SOURCES shim_router_lazy_tests.cpp
    LIBS tessera_lowering tessera_codegen tessera_ir_ids)

# `useTimeout`, `useInterval` and `useDebouncedValue` sugar over the timer effects (ADR-104, issue #1526).
tessera_add_test_executable(shim_timer_sugar_tests TEST shim_timer_sugar
    SOURCES shim_timer_sugar_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# ADR-075 (issue #1525): a component with `fetch` chains, generated by codegen_fetch_tsx_emit and
# driven over a TestApp with a FetchHost on a hand-resolved HttpService.
if (TARGET codegen_fetch_tsx_emit AND TARGET tessera_appfw_net)
    set(_tessera_fetch_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_fetch_tsx)
    add_custom_command(
        OUTPUT ${_tessera_fetch_tsx_dir}/Items.g.hpp ${_tessera_fetch_tsx_dir}/Ping.g.hpp
            ${_tessera_fetch_tsx_dir}/Pair.g.hpp ${_tessera_fetch_tsx_dir}/demo_types.hpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_fetch_tsx_dir}
        COMMAND codegen_fetch_tsx_emit ${_tessera_fetch_tsx_dir}
        DEPENDS codegen_fetch_tsx_emit
        VERBATIM)
    add_executable(codegen_fetch_tsx_runtime_tests
        codegen_fetch_tsx_runtime_tests.cpp
        ${_tessera_fetch_tsx_dir}/Items.g.hpp
        ${_tessera_fetch_tsx_dir}/Ping.g.hpp
        ${_tessera_fetch_tsx_dir}/Pair.g.hpp
        ${_tessera_fetch_tsx_dir}/demo_types.hpp)
    target_include_directories(codegen_fetch_tsx_runtime_tests PRIVATE
        ${_tessera_fetch_tsx_dir}
        ${CMAKE_CURRENT_SOURCE_DIR}/codegen_base/fetch_tsx)
    target_link_libraries(codegen_fetch_tsx_runtime_tests PRIVATE
        tessera_testing tessera_scene tessera_appfw_core tessera_appfw_net)
    target_compile_features(codegen_fetch_tsx_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_fetch_tsx_runtime COMMAND codegen_fetch_tsx_runtime_tests)
endif()

# Issue #1524: an async effect that awaits a typed service call (an `async` manifest method) inside
# try/catch/finally, compiled into `Loader.g.hpp`/`Bare.g.hpp` by the emitter of the codegen directory
# and driven over a TestApp, an AsyncEffectHost and a fake Catalog.
if (TARGET codegen_async_service_tsx_emit)
    set(_tessera_async_service_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_async_service_tsx)
    add_custom_command(
        OUTPUT ${_tessera_async_service_tsx_dir}/Loader.g.hpp
            ${_tessera_async_service_tsx_dir}/Bare.g.hpp
            ${_tessera_async_service_tsx_dir}/Fallback.g.hpp
            ${_tessera_async_service_tsx_dir}/TaskLocal.g.hpp
            ${_tessera_async_service_tsx_dir}/Chained.g.hpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_async_service_tsx_dir}
        COMMAND codegen_async_service_tsx_emit ${_tessera_async_service_tsx_dir}
        DEPENDS codegen_async_service_tsx_emit
        VERBATIM)
    add_executable(codegen_async_service_tsx_runtime_tests
        codegen_async_service_tsx_runtime_tests.cpp
        ${_tessera_async_service_tsx_dir}/Loader.g.hpp
        ${_tessera_async_service_tsx_dir}/Bare.g.hpp
        ${_tessera_async_service_tsx_dir}/Fallback.g.hpp
        ${_tessera_async_service_tsx_dir}/TaskLocal.g.hpp
        ${_tessera_async_service_tsx_dir}/Chained.g.hpp)
    target_include_directories(codegen_async_service_tsx_runtime_tests PRIVATE
        ${_tessera_async_service_tsx_dir}
        ${CMAKE_CURRENT_SOURCE_DIR}/codegen_base/async_service_tsx)
    target_link_libraries(codegen_async_service_tsx_runtime_tests PRIVATE
        tessera_testing tessera_scene tessera_appfw_core)
    target_compile_features(codegen_async_service_tsx_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_async_service_tsx_runtime
        COMMAND codegen_async_service_tsx_runtime_tests)
endif()

# ADR-104 follow-up 3 (issue #1611): the library Timer (generated by codegen_clock_tsx_emit) in a
# TestApp whose composition root provides the TimerHost, so the app does no timer wiring; a paused
# Timer and a timer-free app present nothing while time passes.
if (TARGET codegen_clock_tsx_emit AND TARGET tessera_testing)
    set(_tessera_clock_app_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_clock_tsx_app)
    set(_tessera_clock_app_ui ${PROJECT_SOURCE_DIR}/packages/tessera-ui)
    add_custom_command(
        OUTPUT ${_tessera_clock_app_dir}/Timer.g.hpp ${_tessera_clock_app_dir}/Timer.hpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_clock_app_dir}
        COMMAND codegen_clock_tsx_emit ${_tessera_clock_app_ui} ${_tessera_clock_app_dir}
        DEPENDS codegen_clock_tsx_emit ${_tessera_clock_app_ui}/Timer.tsx
                ${_tessera_clock_app_ui}/Timestamp.tsx
        VERBATIM)
    add_executable(codegen_clock_tsx_app_tests
        codegen_clock_tsx_app_tests.cpp ${_tessera_clock_app_dir}/Timer.hpp)
    target_include_directories(codegen_clock_tsx_app_tests PRIVATE ${_tessera_clock_app_dir})
    target_link_libraries(codegen_clock_tsx_app_tests PRIVATE tessera_testing tessera_virtual)
    target_compile_features(codegen_clock_tsx_app_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_clock_tsx_app COMMAND codegen_clock_tsx_app_tests)
endif()

# ADR-124: `.then`/`.catch`/`.finally` chains and an async handler over a typed service, compiled into
# `Reader.g.hpp`/`Saver.g.hpp`/`Runner.g.hpp` and driven over a TestApp, an AsyncEffectHost and a
# fake Remote on the manual clock.
if (TARGET codegen_async_chain_tsx_emit)
    set(_tessera_async_chain_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_async_chain_tsx)
    add_custom_command(
        OUTPUT ${_tessera_async_chain_tsx_dir}/Reader.g.hpp
            ${_tessera_async_chain_tsx_dir}/Saver.g.hpp
            ${_tessera_async_chain_tsx_dir}/Runner.g.hpp
            ${_tessera_async_chain_tsx_dir}/Folder.g.hpp
            ${_tessera_async_chain_tsx_dir}/Rows.g.hpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_async_chain_tsx_dir}
        COMMAND codegen_async_chain_tsx_emit ${_tessera_async_chain_tsx_dir}
        DEPENDS codegen_async_chain_tsx_emit
        VERBATIM)
    add_executable(codegen_async_chain_tsx_runtime_tests
        codegen_async_chain_tsx_runtime_tests.cpp
        ${_tessera_async_chain_tsx_dir}/Reader.g.hpp
        ${_tessera_async_chain_tsx_dir}/Saver.g.hpp
        ${_tessera_async_chain_tsx_dir}/Runner.g.hpp
        ${_tessera_async_chain_tsx_dir}/Folder.g.hpp
        ${_tessera_async_chain_tsx_dir}/Rows.g.hpp)
    target_include_directories(codegen_async_chain_tsx_runtime_tests PRIVATE
        ${_tessera_async_chain_tsx_dir}
        ${CMAKE_CURRENT_SOURCE_DIR}/codegen_base/async_chain_tsx)
    target_link_libraries(codegen_async_chain_tsx_runtime_tests PRIVATE
        tessera_testing tessera_scene tessera_appfw_core)
    target_compile_features(codegen_async_chain_tsx_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_async_chain_tsx_runtime
        COMMAND codegen_async_chain_tsx_runtime_tests)
endif()

# ADR-124 slice 6: `Promise.all/race/allSettled` over service calls, compiled into
# `Fan`/`FanChain`/`FanFail`/`Racer`/`Settler``.g.hpp` and driven over a TestApp and a fake Remote.
if (TARGET codegen_async_join_tsx_emit)
    set(_tessera_async_join_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_async_join_tsx)
    set(_tessera_async_join_tsx_headers)
    foreach (_name Fan FanChain FanFail Racer Settler)
        list(APPEND _tessera_async_join_tsx_headers ${_tessera_async_join_tsx_dir}/${_name}.g.hpp)
    endforeach ()
    add_custom_command(
        OUTPUT ${_tessera_async_join_tsx_headers}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_async_join_tsx_dir}
        COMMAND codegen_async_join_tsx_emit ${_tessera_async_join_tsx_dir}
        DEPENDS codegen_async_join_tsx_emit
        VERBATIM)
    add_executable(codegen_async_join_tsx_runtime_tests
        codegen_async_join_tsx_runtime_tests.cpp
        ${_tessera_async_join_tsx_headers})
    target_include_directories(codegen_async_join_tsx_runtime_tests PRIVATE
        ${_tessera_async_join_tsx_dir}
        ${CMAKE_CURRENT_SOURCE_DIR}/codegen_base/async_join_tsx)
    target_link_libraries(codegen_async_join_tsx_runtime_tests PRIVATE
        tessera_testing tessera_scene tessera_appfw_core)
    target_compile_features(codegen_async_join_tsx_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_async_join_tsx_runtime
        COMMAND codegen_async_join_tsx_runtime_tests)
endif()

# `useQuery` over a typed service method, rewritten onto `useResource` (ADR-075/108, issue #1525).
tessera_add_test_executable(shim_query_tests TEST shim_query
    SOURCES shim_query_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# The react-hook-form / zod shim (ADR-107 follow-up, forms-and-validation-v1.md section 10.4).
tessera_add_test_executable(shim_forms_tests TEST shim_forms
    SOURCES shim_forms_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# The react-hook-form codemod: the shim's edit log applied to the source (same decisions, same IR).
tessera_add_test_executable(forms_codemod_tests TEST forms_codemod
    SOURCES forms_codemod_tests.cpp
    LIBS tessera_lowering tessera_ir_eval)

# The zustand `create` shim, front-end half (issue #1045, docs/design/store-i18n-shims.md).
tessera_add_test_executable(shim_store_tests TEST shim_store
    SOURCES shim_store_tests.cpp
    LIBS tessera_lowering tessera_ir_eval tessera_codegen)

# A store used from another file and an aliased `create` (issues #1113, #1115).
tessera_add_test_executable(shim_store_import_tests TEST shim_store_import
    SOURCES shim_store_import_tests.cpp
    LIBS tessera_lowering tessera_ir_eval tessera_codegen)

# The `react-i18next`/`i18next` shim lowering (store-i18n-shims-v1.md sections 4 and 5, issue #1046):
# `useTranslation`, `t` and `changeLanguage` to the built-in locale service and the IR `message`.
add_executable(shim_i18n_tests
    shim_i18n_tests.cpp)

target_link_libraries(shim_i18n_tests PRIVATE
    tessera_lowering tessera_ir_eval tessera_codegen tessera_ir_ids)

add_test(NAME shim_i18n COMMAND shim_i18n_tests)

# i18n namespaces, typed (literal union) keys and default values (ADR-106, issue #1530).
add_executable(shim_i18n_ns_tests
    shim_i18n_ns_tests.cpp)

target_link_libraries(shim_i18n_ns_tests PRIVATE
    tessera_lowering tessera_ir_eval tessera_codegen tessera_ir_ids)

add_test(NAME shim_i18n_ns COMMAND shim_i18n_ns_tests)

# Catalog import from i18next JSON (ADR-106, issue #1530).
add_executable(i18next_import_tests
    i18next_import_tests.cpp)

target_link_libraries(i18next_import_tests PRIVATE
    tessera_lowering tessera_ir_eval tessera_codegen tessera_ir_ids)

add_test(NAME i18next_import COMMAND i18next_import_tests)

# `useObservable(svc.member)` from TSX (ADR-050 open question 6, docs/design/observable-render-read.md):
# the rules, the lowering, the IR validation, the evaluator and the shape of the generated base.
add_executable(observable_frontend_tests
    observable_frontend_tests.cpp)

target_link_libraries(observable_frontend_tests PRIVATE
    tessera_lowering tessera_ir_eval tessera_codegen tessera_ir_ids)

add_test(NAME observable_frontend COMMAND observable_frontend_tests)

# Issue #1235 verification: an inline effect cleanup, a text field's `e.value` to a service call,
# a `TextSubmitEvent` primary value, and a scalar callback payload, each without a native handler.
add_executable(effect_payload_1235_tests
    effect_payload_1235_tests.cpp)

target_link_libraries(effect_payload_1235_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)

add_test(NAME effect_payload_1235 COMMAND effect_payload_1235_tests)

# Issue #1235 payload fields: readable fields of every event payload record, named diagnostics for
# unsupported payload forms, and scalar callback payloads in service calls and conditions.
add_executable(payload_fields_1235_tests
    payload_fields_1235_tests.cpp)

target_link_libraries(payload_fields_1235_tests PRIVATE
    tessera_lowering tessera_codegen tessera_ir_ids)

add_test(NAME payload_fields_1235 COMMAND payload_fields_1235_tests)

# Generic layer promotion policy and its paint-pass path (issue #967).
tessera_add_test_executable(paint_layer_promotion_tests TEST paint_layer_promotion
    SOURCES paint_layer_promotion_tests.cpp
    LIBS tessera_paint tessera_style_properties)

tessera_add_test_executable(windowing_probe_tests TEST windowing_probe
    SOURCES windowing_probe_tests.cpp
    LIBS tessera_scene)

tessera_add_test_executable(lowering_windowing_tests TEST lowering_windowing
    SOURCES lowering_windowing_tests.cpp
    LIBS tessera_lowering)

tessera_add_test_executable(view_transition_tests TEST view_transition
    SOURCES view_transition_tests.cpp
    LIBS tessera_animation tessera_runtime)
tessera_add_test_executable(view_transition_queue_tests TEST view_transition_queue
    SOURCES view_transition_queue_tests.cpp
    LIBS tessera_animation tessera_runtime)
tessera_add_test_executable(view_transition_shared_tests TEST view_transition_shared
    SOURCES view_transition_shared_tests.cpp
    LIBS tessera_animation tessera_scene tessera_style_properties)

tessera_add_test_executable(view_transition_environment_tests TEST view_transition_environment
    SOURCES view_transition_environment_tests.cpp
    LIBS tessera_animation)
tessera_add_test_executable(shared_element_tests TEST shared_element
    SOURCES shared_element_tests.cpp
    LIBS tessera_animation tessera_scene tessera_style_stylesheet)

tessera_add_test_executable(view_transition_pseudo_style_tests TEST view_transition_pseudo_style
    SOURCES view_transition_pseudo_style_tests.cpp
    LIBS tessera_animation_style)


# View-transition capture and compose (issue #1810) on the null backend: the two images, the old
# capture and the layer composites, then the host driving them from the controller.
tessera_add_test_executable(view_transition_compose_tests TEST view_transition_compose
    SOURCES view_transition_compose_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

tessera_add_test_executable(view_transition_host_tests TEST view_transition_host
    SOURCES view_transition_host_tests.cpp
    LIBS tessera_view_transition_host tessera_gpu tessera_animation tessera_diagnostics
         tessera_rhi_null)

# Host view-transition pipeline (ADR-139 / element-transitions-v1, issue #1811): split update and
# capture around style/layout, the live scene staying on the new UI, and the NavController bridge.
tessera_add_test_executable(app_host_view_transition_tests TEST app_host_view_transition
    SOURCES app_host_view_transition_tests.cpp
    LIBS tessera_app tessera_runtime tessera_appfw_navigation tessera_automation tessera_automation_scene)

tessera_add_test_executable(paint_logical_padding_tests TEST paint_logical_padding
    SOURCES paint_logical_padding_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)

tessera_add_test_executable(outline_paint_tests TEST outline_paint
    SOURCES outline_paint_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)

tessera_add_test_executable(radius_percent_paint_tests TEST radius_percent_paint
    SOURCES radius_percent_paint_tests.cpp
    LIBS tessera_scene_style tessera_paint tessera_style_stylesheet tessera_scene)

tessera_add_test_executable(stylesheet_block_offset_tests TEST stylesheet_block_offset
    SOURCES stylesheet_block_offset_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(ui_misc_style_tests TEST ui_misc_style
    SOURCES ui_misc_style_tests.cpp
    LIBS tessera_style_properties)

# `mix-blend-mode` (Compositing 1 section 5): the keyword grammar shared by the validator,
# `@supports` and paint, plus the cascade through a compiled stylesheet.
tessera_add_test_executable(blend_style_tests TEST blend_style
    SOURCES blend_style_tests.cpp
    LIBS tessera_style_stylesheet)

tessera_add_test_executable(all_shorthand_tests TEST all_shorthand
    SOURCES all_shorthand_tests.cpp
    LIBS tessera_style_properties)

tessera_add_test_executable(font_misc_style_tests TEST font_misc_style
    SOURCES font_misc_style_tests.cpp
    LIBS tessera_style_properties tessera_text)

# The generated `<module>_locales.hpp` (issue #1234): `tessera.json` `i18n` becomes a
# `SupportedLocale` array (tag + direction) plus the default and fallback locale. In process, no
# subprocess: it runs the real `cli::run()` and inspects `Outcome::generated`, so it needs no
# `%TEMP%` write. The driver sources are compiled in, exactly as `codegen_diagnostics_json_tests`
# (src/compiler/codegen/CMakeLists.txt) lists them, because the CLI is not a linkable library.
add_executable(codegen_locales_emit_tests
    codegen_locales_emit_tests.cpp)
target_link_libraries(codegen_locales_emit_tests PRIVATE tessera_codegen_driver tessera_codegen_project tessera_lowering)

target_include_directories(codegen_locales_emit_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)

target_link_libraries(codegen_locales_emit_tests PRIVATE
    tessera_codegen
    tessera_harness
    tessera_services_manifest
    tessera_ir_ids
    tessera_lowering
    tessera_css_module
    tessera_image)

add_test(NAME codegen_locales_emit COMMAND codegen_locales_emit_tests)

# The generated `<module>_config.hpp` (issue #1898), driven the same way as the locales header.
add_executable(codegen_config_emit_tests
    codegen_config_emit_tests.cpp)
target_link_libraries(codegen_config_emit_tests PRIVATE tessera_codegen_driver tessera_codegen_project tessera_lowering)

target_include_directories(codegen_config_emit_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)

target_link_libraries(codegen_config_emit_tests PRIVATE
    tessera_codegen
    tessera_harness
    tessera_services_manifest
    tessera_ir_ids
    tessera_lowering
    tessera_css_module
    tessera_image)

add_test(NAME codegen_config_emit COMMAND codegen_config_emit_tests)

# The optimize stage (ADR-097, slices 0 and 1). The CLI-facing test is optimize_config, registered
# beside the other CLI tests in src/compiler/codegen/CMakeLists.txt.
foreach (_optimize_test pipeline analysis remarks)
    add_executable(optimize_${_optimize_test}_tests optimize_${_optimize_test}_tests.cpp)
    target_link_libraries(optimize_${_optimize_test}_tests PRIVATE tessera_ir)
    add_test(NAME optimize_${_optimize_test} COMMAND optimize_${_optimize_test}_tests)
endforeach ()

add_executable(optimize_windowing_tests optimize_windowing_tests.cpp)
target_link_libraries(optimize_windowing_tests PRIVATE tessera_lowering)
add_test(NAME optimize_windowing COMMAND optimize_windowing_tests)

add_executable(optimize_dead_hooks_tests optimize_dead_hooks_tests.cpp)
target_link_libraries(optimize_dead_hooks_tests PRIVATE tessera_lowering tessera_ir)
add_test(NAME optimize_dead_hooks COMMAND optimize_dead_hooks_tests)

# Image load outcome tracker (issue #1358): one onLoad/onError per resolved selection.
tessera_add_test_executable(image_load_tests TEST image_load
    SOURCES image_load_tests.cpp
    LIBS tessera_paint)

# Overlay and date library components (wave C): each lowers with its page, validates and generates C++.
foreach (library_area IN ITEMS library_menu_select library_calendar_toast library_map library_forms_inputs library_form_selectors library_overlay_family library_slots)
    add_executable(${library_area}_tests ${library_area}_tests.cpp)
    target_link_libraries(${library_area}_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
    target_compile_definitions(${library_area}_tests PRIVATE
        TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
    add_test(NAME ${library_area} COMMAND ${library_area}_tests)
endforeach ()

# Raster map engine (ADR-100, docs/design/map-component.md): tile math and source seam, viewport,
# bounded cache, async loader on a manual executor, MapView input/animation/idle/a11y, and a
# bit-exact CPU golden from procedural tiles (no network, no GPU). Regenerate the golden with
# `map_golden_tests --update-goldens` on the reference host.
foreach (map_area IN ITEMS map_tile_math map_viewport map_tile_cache map_tile_loader map_view)
    add_executable(${map_area}_tests ${map_area}_tests.cpp)
    target_link_libraries(${map_area}_tests PRIVATE tessera_map)
    add_test(NAME ${map_area} COMMAND ${map_area}_tests)
endforeach()
add_executable(map_surface_host_tests map_surface_host_tests.cpp)
target_link_libraries(map_surface_host_tests PRIVATE tessera_map_host tessera_rhi_null)
add_test(NAME map_surface_host COMMAND map_surface_host_tests)
add_executable(map_golden_tests map_golden_tests.cpp)
target_compile_definitions(map_golden_tests PRIVATE
    TESSERA_MAP_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/map")
target_link_libraries(map_golden_tests PRIVATE tessera_map tessera_golden tessera_stb)
add_test(NAME map_golden COMMAND map_golden_tests)
# Data grid models (ADR-109, docs/specs/components/DataGrid.md): paging, sort state, selection by id,
# column sizing, column order and pinning, cell editing, keyboard row and cell movement, and a
# one-million-row check. Pure C++, no scene.
foreach (grid_area IN ITEMS data_grid_page_model data_grid_sort_state data_grid_selection_model data_grid_column_sizing data_grid_row_cursor data_grid_cell_cursor data_grid_column_layout data_grid_column_visibility data_grid_cell_edit data_grid_large)
    add_executable(${grid_area}_tests ${grid_area}_tests.cpp)
    target_link_libraries(${grid_area}_tests PRIVATE tessera_data_grid)
    add_test(NAME ${grid_area} COMMAND ${grid_area}_tests)
endforeach ()
# The DataGrid component set lowers as one project and generates C++ (the compile-time half of its
# verification; the behavior half is gallery_datagrid_runtime).
add_executable(library_data_grid_tests library_data_grid_tests.cpp)
target_link_libraries(library_data_grid_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_data_grid_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_data_grid COMMAND library_data_grid_tests)
# 3D viewer orbit camera math (ADR-099, docs/design/viewer3d.md slice 0): header-only, no GPU.
add_executable(viewer3d_camera_tests viewer3d_camera_tests.cpp)
target_include_directories(viewer3d_camera_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
add_test(NAME viewer3d_camera COMMAND viewer3d_camera_tests)

# Matrix chart group (docs/design/chart-matrix-types.md): heatmap, treemap, box plot, range bar, range
# area and timeline layout units, the scene (text, RTL, keyboard links, a11y) and the raster (reveal,
# update tween, hover, drill-down) over a recording rasterizer.
foreach (chart_matrix_area IN ITEMS chart_heatmap chart_treemap chart_boxplot chart_range_bar
                                    chart_range_area chart_matrix chart_matrix_raster)
    add_executable(${chart_matrix_area}_tests ${chart_matrix_area}_tests.cpp)
    target_link_libraries(${chart_matrix_area}_tests PRIVATE tessera_chart tessera_chart_tween_loop)
    add_test(NAME ${chart_matrix_area} COMMAND ${chart_matrix_area}_tests)
endforeach ()
# Map chart family scene and raster (docs/design/chart-map-family.md section 9): the sample pack,
# choropleth, bubble, tile and arc scenes, and the raster's reveal, morph, drilldown, camera, beads
# and states over a recording rasterizer.
foreach (chart_map_area IN ITEMS chart_map_scene chart_map_raster)
    add_executable(${chart_map_area}_tests ${chart_map_area}_tests.cpp)
    target_link_libraries(${chart_map_area}_tests PRIVATE tessera_chart tessera_chart_tween_loop)
    add_test(NAME ${chart_map_area} COMMAND ${chart_map_area}_tests)
endforeach ()
# Hover and selection states, annotations, spring easing and the animated line, the update API with
# the empty states and responsive rules, and export (parity doc sections 3, 5 and 6). Each test
# executable has one area; the golden is tests/gpu/chart_states_golden_tests.cpp.
foreach (chart_dyn_area IN ITEMS chart_states chart_spring_line chart_update chart_annotations)
    add_executable(${chart_dyn_area}_tests ${chart_dyn_area}_tests.cpp)
    target_link_libraries(${chart_dyn_area}_tests PRIVATE tessera_chart)
    add_test(NAME ${chart_dyn_area} COMMAND ${chart_dyn_area}_tests)
endforeach ()
add_executable(chart_export_tests chart_export_tests.cpp)
target_link_libraries(chart_export_tests PRIVATE tessera_chart tessera_chart_export_png tessera_rhi_null)
add_test(NAME chart_export COMMAND chart_export_tests)
# Map chart export (docs/design/chart-map-family.md section 12): SVG, CSV and PNG of a map.
add_executable(chart_map_export_tests chart_map_export_tests.cpp)
target_link_libraries(chart_map_export_tests PRIVATE tessera_chart tessera_chart_export_png
                                                     tessera_chart_tween_loop)
add_test(NAME chart_map_export COMMAND chart_map_export_tests)
# ADR-103: an object literal (or an array of them) as a prop of a component reference, lowered
# against the callee's record-typed prop and validated by the IR validator.
add_executable(lowering_record_prop_tests lowering_record_prop_tests.cpp)
target_link_libraries(lowering_record_prop_tests PRIVATE tessera_lowering tessera_ir tessera_ir_ids)
add_test(NAME lowering_record_prop COMMAND lowering_record_prop_tests)
# Date range, time and date-time library components (wave C step 2): the compile-time proof and the
# integer arithmetic proof against tessera::time::DateOnly.
add_executable(library_daterange_time_tests library_daterange_time_tests.cpp)
target_link_libraries(library_daterange_time_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_daterange_time_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_daterange_time COMMAND library_daterange_time_tests)
add_executable(range_time_math_tests range_time_math_tests.cpp)
target_link_libraries(range_time_math_tests PRIVATE tessera_time)
add_test(NAME range_time_math COMMAND range_time_math_tests)
# Date views (wave C, step 3): MonthPicker, YearPicker, WeekStrip, HeatmapCalendar. The math test proves the
# TSX integer date arithmetic against tessera::time; the library test lowers, validates and generates C++.
add_executable(date_views_math_tests date_views_math_tests.cpp)
target_link_libraries(date_views_math_tests PRIVATE tessera_time)
add_test(NAME date_views_math COMMAND date_views_math_tests)

add_executable(library_date_views_tests library_date_views_tests.cpp)
target_link_libraries(library_date_views_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_date_views_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_date_views COMMAND library_date_views_tests)
# Creative date components (wave C step 4): BannerCalendar, AgendaCalendar and Countdown lower, validate and
# generate C++ with the calendar rows they compose; countdown_math proves Countdown's TSX integer date
# arithmetic against tessera::time::DateOnly.
add_executable(library_date_creative_tests library_date_creative_tests.cpp)
target_link_libraries(library_date_creative_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_date_creative_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_date_creative COMMAND library_date_creative_tests)

add_executable(countdown_math_tests countdown_math_tests.cpp)
target_link_libraries(countdown_math_tests PRIVATE tessera_time)
add_test(NAME countdown_math COMMAND countdown_math_tests)

# Date core (wave C step 1): Calendar views/week numbers/range contract, presets and the typed
# DatePicker lower with their page; the date arithmetic is proved against tessera::time.
add_executable(library_date_core_tests library_date_core_tests.cpp)
target_link_libraries(library_date_core_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_date_core_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_date_core COMMAND library_date_core_tests)

add_executable(date_core_math_tests date_core_math_tests.cpp)
target_link_libraries(date_core_math_tests PRIVATE tessera_time)
add_test(NAME date_core_math COMMAND date_core_math_tests)

# === appended: codegen hardening (#1474-#1477, #1489, #1502, #1504) ===
add_executable(project_hardening_tests
    project_hardening_tests.cpp)
target_link_libraries(project_hardening_tests PRIVATE tessera_codegen_driver tessera_codegen_project tessera_lowering)

target_include_directories(project_hardening_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)

target_link_libraries(project_hardening_tests PRIVATE
    tessera_codegen
    tessera_harness
    tessera_services_manifest
    tessera_ir_ids
    tessera_lowering
    tessera_css_module
    tessera_image)

add_test(NAME project_hardening COMMAND project_hardening_tests)

# The shared spelling rules (#1474, #1477, #1489, #1502): header-only, so no link line. A type, an
# include path and a C++ string literal that project-derived text is copied into are held to their
# grammar by this one implementation.
add_executable(spelling_tests spelling_tests.cpp)
target_include_directories(spelling_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
add_test(NAME spelling COMMAND spelling_tests)

# Stage (ADR-126): the scene core, tier selection, the element catalog and builder, and the Tier 0
# CPU projection with exact goldens. CPU only, no GPU, window or wall clock.
add_executable(stage_scene_tests stage_scene_tests.cpp)
target_link_libraries(stage_scene_tests PRIVATE tessera_stage)
add_test(NAME stage_scene COMMAND stage_scene_tests)

add_executable(stage_tier_tests stage_tier_tests.cpp)
target_link_libraries(stage_tier_tests PRIVATE tessera_stage)
add_test(NAME stage_tier COMMAND stage_tier_tests)

add_executable(stage_catalog_tests stage_catalog_tests.cpp)
target_link_libraries(stage_catalog_tests PRIVATE tessera_stage)
target_compile_definitions(stage_catalog_tests PRIVATE
    TESSERA_STAGE_CATALOG_FILE="${PROJECT_SOURCE_DIR}/src/stage/stage_elements.json")
add_test(NAME stage_catalog COMMAND stage_catalog_tests)

add_executable(stage_frame_tests stage_frame_tests.cpp)
target_link_libraries(stage_frame_tests PRIVATE tessera_stage)
add_test(NAME stage_frame COMMAND stage_frame_tests)

# ADR-126 slice 1: the TSX front end of the Stage catalog (lowering, validation, golden IR).
add_executable(lowering_stage_tests lowering_stage_tests.cpp)
target_link_libraries(lowering_stage_tests PRIVATE tessera_lowering tessera_ir tessera_ir_ids)
target_compile_definitions(lowering_stage_tests PRIVATE
    TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")
add_test(NAME lowering_stage COMMAND lowering_stage_tests)

# ADR-135: the TSX front end of the motion figure (lowering, validation, containment).
add_executable(flow_figure_lowering_tests flow_figure_lowering_tests.cpp)
target_link_libraries(flow_figure_lowering_tests PRIVATE tessera_lowering tessera_ir tessera_ir_ids)
add_test(NAME flow_figure_lowering COMMAND flow_figure_lowering_tests)

# ADR-135 codegen: the emitted FlowFigureBuilder calls of a tiny `<FlowFigure>`.
add_executable(codegen_flow_figure_tests codegen_flow_figure_tests.cpp)
target_link_libraries(codegen_flow_figure_tests PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
add_test(NAME codegen_flow_figure COMMAND codegen_flow_figure_tests)

add_executable(stage_tier0_tests stage_tier0_tests.cpp)
target_link_libraries(stage_tier0_tests PRIVATE tessera_stage)
add_test(NAME stage_tier0 COMMAND stage_tier0_tests)

# Action and container library components (docs/specs/components/ButtonGroup.md, MoreMenu.md,
# Carousel.md, ClickableCard.md, SelectableCard.md, SelectableCardGroup.md; DropdownMenu is an alias).
add_executable(library_action_container_tests library_action_container_tests.cpp)
target_link_libraries(library_action_container_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_action_container_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_action_container COMMAND library_action_container_tests)
# Content family (docs/design/component-catalogue/content.md): AvatarGroup, Blockquote, Citation,
# CodeBlock, Thumbnail, Timer and Timestamp lower, validate and generate C++.
add_executable(library_content_tests library_content_tests.cpp)
target_link_libraries(library_content_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_content_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_content COMMAND library_content_tests)
# Gap V-38: an app's own component or class with a `tessera-ui` name is neither replaced nor restyled.
add_executable(library_shadowing_tests library_shadowing_tests.cpp)
target_link_libraries(library_shadowing_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids
    tessera_style_stylesheet)
target_compile_definitions(library_shadowing_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_shadowing COMMAND library_shadowing_tests)
# ADR-064 tier 1 (docs/specs/components/{ChartSwatch,ChartErrorBar,ChartCandlestick}.md): the chart marks
# lower, get identity and validate; chart-marks.css styles their parts.
add_executable(library_dataviz_marks_tests library_dataviz_marks_tests.cpp)
target_link_libraries(library_dataviz_marks_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_dataviz_marks_tests PRIVATE
    TESSERA_UI_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_dataviz_marks COMMAND library_dataviz_marks_tests)

# Media components (docs/specs/media-components-v1.md; issue #1793): preload semantics and the
# governor downgrade diagnostic, quality pin/unpin, live-window controls, audio rendition switch,
# the event set and rate limits, and source selection against the deterministic fake provider.
tessera_add_test_executable(media_components_preload_tests TEST media_components_preload
    SOURCES media_components_preload_tests.cpp
    LIBS tessera_media tessera_diagnostics)

tessera_add_test_executable(media_components_playback_tests TEST media_components_playback
    SOURCES media_components_playback_tests.cpp
    LIBS tessera_media tessera_diagnostics)

# Media engine (ADR-138 step 1, issues #1301 and #1303): the capability registry and MediaService,
# and the audio-master clock with the frame scheduler against the manual audio device.
tessera_add_test_executable(media_service_tests TEST media_service
    SOURCES media_service_tests.cpp
    LIBS tessera_media tessera_diagnostics)

tessera_add_test_executable(media_sync_tests TEST media_sync
    SOURCES media_sync_tests.cpp
    LIBS tessera_media tessera_hal_audio tessera_diagnostics)

tessera_add_test_executable(media_audio_device_tests TEST media_audio_device
    SOURCES media_audio_device_tests.cpp
    LIBS tessera_media tessera_hal_audio tessera_diagnostics)

# The buffer and clock of a device stream (#1303); the test plays the device.
tessera_add_test_executable(audio_stream_queue_tests TEST audio_stream_queue
    SOURCES audio_stream_queue_tests.cpp
    LIBS tessera_hal_audio
    INCLUDES ${PROJECT_SOURCE_DIR}/src/hal/audio)

# What the Media Foundation provider says it can play (#1301); a table, so every lane runs it.
tessera_add_test_executable(media_foundation_support_tests TEST media_foundation_support
    SOURCES media_foundation_support_tests.cpp
    LIBS tessera_media_platform
    INCLUDES ${PROJECT_SOURCE_DIR}/src/platform/windows/media)

# The GStreamer capability table (#1301); pure, so every lane runs it.
tessera_add_test_executable(gstreamer_support_tests TEST gstreamer_support
    SOURCES gstreamer_support_tests.cpp
    LIBS tessera_media_platform
    INCLUDES ${PROJECT_SOURCE_DIR}/src/platform/linux/media)

# The GStreamer provider over the installed plugins (#1303); skips without one it needs.
get_property(_tessera_has_gstreamer GLOBAL PROPERTY TESSERA_HAS_GSTREAMER)
if (_tessera_has_gstreamer)
    get_property(_tessera_gst_includes GLOBAL PROPERTY TESSERA_GSTREAMER_INCLUDES)
    tessera_add_test_executable(gstreamer_playback_tests TEST gstreamer_playback
        SOURCES linux/gstreamer_playback_tests.cpp linux/gstreamer_test_clip.cpp
        LIBS tessera_media_platform tessera_hal_audio tessera_diagnostics
        INCLUDES ${PROJECT_SOURCE_DIR}/src/platform/linux/media ${_tessera_gst_includes})
    set_tests_properties(gstreamer_playback PROPERTIES
        SKIP_REGULAR_EXPRESSION "gstreamer_playback: skipped")
endif ()

if (WIN32)
    # The default audio device, at 1% of full scale; skips without one.
    tessera_add_test_executable(wasapi_output_tests TEST wasapi_output
        SOURCES windows/wasapi_output_tests.cpp
        LIBS tessera_hal_audio
        INCLUDES ${PROJECT_SOURCE_DIR}/src/platform/windows/audio
                 ${PROJECT_SOURCE_DIR}/src/hal/audio)
    # Real-time and audible: alone, so a busy machine does not starve it.
    set_tests_properties(wasapi_output PROPERTIES
        SKIP_REGULAR_EXPRESSION "wasapi_output: skipped"
        RUN_SERIAL TRUE)
endif ()

tessera_add_test_executable(media_binding_tests TEST media_binding
    SOURCES media_binding_tests.cpp
    LIBS tessera_media_view tessera_hal_audio tessera_diagnostics tessera_rhi_null)

tessera_add_test_executable(media_surface_tests TEST media_surface
    SOURCES media_surface_tests.cpp
    LIBS tessera_media_view tessera_hal_audio tessera_diagnostics tessera_rhi_null)

tessera_add_test_executable(media_surface_renderer_tests TEST media_surface_renderer
    SOURCES media_surface_renderer_tests.cpp
    LIBS tessera_media_view tessera_hal_audio tessera_diagnostics tessera_gpu tessera_rhi_null)

# Markdown runtime parser (docs/specs/components/Markdown.md): bounded CommonMark subset and
# diagnostics.
tessera_add_test_executable(markdown_parser_tests TEST markdown_parser
    SOURCES markdown_parser_tests.cpp
    LIBS tessera_markdown)

# MarkdownBinding: runtime rendering, source memoization, link activation and runtime Image src /
# load outcome (docs/specs/components/Markdown.md).
tessera_add_test_executable(markdown_binding_tests TEST markdown_binding
    SOURCES markdown_binding_tests.cpp
    LIBS tessera_markdown tessera_scene tessera_paint)

# The window-side OS-layer registry (ADR-146 section 4, landing 5, #1854): layer lifetime, the
# deterministic present order, the idle rule and lazy device-loss recovery, on the fake compositor.
tessera_add_test_executable(window_layer_registry_tests TEST window_layer_registry
    SOURCES window_layer_registry_tests.cpp
    INCLUDES ${PROJECT_SOURCE_DIR}/src/app
    LIBS tessera_hal_platform)

# The layer-only frame shape (ADR-146 landing 5 follow-up, #1854): one dirty layer presents exactly
# one layer and zero UI frames, a settled stack presents nothing, a dirty UI keeps today's shape,
# both present UI then layers in z-order, a hidden layer presents nothing, and the frame pacer gates
# the layer-only frame. The same decision and present helper both window drivers call.
tessera_add_test_executable(window_layer_frame_tests TEST window_layer_frame
    SOURCES window_layer_frame_tests.cpp
    INCLUDES ${PROJECT_SOURCE_DIR}/src/app
    LIBS tessera_hal_platform tessera_frame_graph tessera_scale)

# The app-facing OS-layer producer (ADR-146 section 7, landing 5 follow-up, #1854): a producer
# acquires, renders and presents a layer's target through the null RHI device, then the driver's
# layer-only frame commits it once. Proves a static producer presents nothing, two layers present in
# z-order, hide/show commits, and a resize or device loss recreates the target lazily.
tessera_add_test_executable(compositor_layer_producer_tests TEST compositor_layer_producer
    SOURCES compositor_layer_producer_tests.cpp
    INCLUDES ${PROJECT_SOURCE_DIR}/src/app
    LIBS tessera_hal_platform tessera_rhi_null tessera_frame_graph tessera_scale)

# The app-facing GenUi component (ADR-122, issue #1566): model-written TSX becomes a live scene
# subtree under a TestApp. A good source builds a `tessera-ui` subtree, a rejected source keeps the
# previous tree, the component allow list and every named budget refuse by code, `onAction` reaches
# the host with its payload through the real input router, and a static GenUi idles at zero presents.
tessera_add_test_executable(genui_component_tests TEST genui_component
    SOURCES genui_component_tests.cpp
    LIBS tessera_genui tessera_testing)
# Its lifetime: the scene, a move assignment or `on_action` may end the component in any order. Links
# the library alone, so it also checks that no source-tree path reaches an app.
tessera_add_test_executable(genui_component_lifetime_tests TEST genui_component_lifetime
    SOURCES genui_component_lifetime_tests.cpp
    LIBS tessera_genui)

# Frame handles, sources and the streaming uploader (#1837, docs/design/frame-handles.md).
tessera_add_test_executable(frames_tests TEST frames
    SOURCES frames_tests.cpp
    LIBS tessera_frames)
tessera_add_test_executable(frames_convert_tests TEST frames_convert
    SOURCES frames_convert_tests.cpp
    LIBS tessera_frames_upload tessera_rhi_null)
if (TESSERA_FRAMES_GLSLC)
    target_compile_definitions(frames_convert_tests PRIVATE TESSERA_FRAMES_HAS_KERNEL)
endif()
tessera_add_test_executable(frames_upload_tests TEST frames_upload
    SOURCES frames_upload_tests.cpp
    LIBS tessera_frames_upload tessera_rhi_null)

# `<Lottie>` (#1323, ADR-154): the playback state, the decoder's limits and a golden contact sheet of
# its CPU frames. Regenerate: `lottie_tests --update-goldens`.
tessera_add_test_executable(lottie_tests TEST lottie
    SOURCES lottie_tests.cpp
    LIBS tessera_lottie tessera_lottie_decoder tessera_golden tessera_stb)
target_compile_definitions(lottie_tests PRIVATE
    TESSERA_LOTTIE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/lottie"
    TESSERA_LOTTIE_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/lottie")
if (TESSERA_ENABLE_THORVG)
    target_compile_definitions(lottie_tests PRIVATE TESSERA_HAVE_THORVG=1)
    # The element against a manual worker: nothing runs until the test says so.
    tessera_add_test_executable(lottie_binding_tests TEST lottie_binding
        SOURCES lottie_binding_tests.cpp
        LIBS tessera_lottie tessera_rhi_null tessera_runtime)
    target_compile_definitions(lottie_binding_tests PRIVATE
        TESSERA_LOTTIE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/lottie")
endif()

# The QR encoder behind the TSX builtin `qrPath` (docs/specs/components/QRCode.md).
tessera_add_test_executable(qr_code_tests TEST qr_code
    SOURCES qr_code_tests.cpp
    LIBS tessera_qr)
