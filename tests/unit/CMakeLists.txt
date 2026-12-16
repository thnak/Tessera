# SPDX-License-Identifier: MIT

# Every test may include `tessera/testing/err_stream.hpp` (the light replacement for <iostream>,
# docs/design/testing.md section 12.2) even when it links no library that exports `include/`.
include_directories(${PROJECT_SOURCE_DIR}/include)

add_executable(jsx_lexer_tests
    jsx_lexer_tests.cpp)

target_link_libraries(jsx_lexer_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_lexer COMMAND jsx_lexer_tests)

add_executable(jsx_expression_tests
    jsx_expression_tests.cpp)

target_link_libraries(jsx_expression_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_expression COMMAND jsx_expression_tests)

add_executable(jsx_parser_tests
    jsx_parser_tests.cpp)

target_link_libraries(jsx_parser_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_parser COMMAND jsx_parser_tests)

add_executable(jsx_type_tests
    jsx_type_tests.cpp)

target_link_libraries(jsx_type_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_type COMMAND jsx_type_tests)

# Symbol and span index (issue #570, ADR-060).
add_executable(analysis_index_tests
    analysis_index_tests.cpp)

target_link_libraries(analysis_index_tests PRIVATE tessera_analysis)

target_compile_definitions(analysis_index_tests PRIVATE
    TESSERA_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/samples"
    TESSERA_CORPUS_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/corpus")

add_test(NAME analysis_index COMMAND analysis_index_tests)

# Project-wide diagnostics and the worker C ABI (issue #568, ADR-060).
add_executable(analysis_diagnostics_tests
    analysis_diagnostics_tests.cpp)

target_link_libraries(analysis_diagnostics_tests PRIVATE tessera_analysis_entry)

add_test(NAME analysis_diagnostics COMMAND analysis_diagnostics_tests)

# Definition, references and hover (issues #571 and #572, ADR-060).
add_executable(analysis_language_tests
    analysis_language_tests.cpp)

target_link_libraries(analysis_language_tests PRIVATE tessera_analysis_entry)

add_test(NAME analysis_language COMMAND analysis_language_tests)

# Completions (#573) and rename (#574), ADR-060.
add_executable(analysis_completion_tests
    analysis_completion_tests.cpp)

target_link_libraries(analysis_completion_tests PRIVATE tessera_analysis_entry)

add_test(NAME analysis_completion COMMAND analysis_completion_tests)

add_executable(analysis_rename_tests
    analysis_rename_tests.cpp)

target_link_libraries(analysis_rename_tests PRIVATE tessera_analysis_entry)

add_test(NAME analysis_rename COMMAND analysis_rename_tests)

add_executable(jsx_module_tests
    jsx_module_tests.cpp)

target_link_libraries(jsx_module_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_module COMMAND jsx_module_tests)

add_executable(jsx_type_forms_tests
    jsx_type_forms_tests.cpp)

target_link_libraries(jsx_type_forms_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_type_forms COMMAND jsx_type_forms_tests)

# ADR-059 group F (issue #545): the `svg` to `Path` and `picture` to `img` rewrite.
add_executable(jsx_svg_tests
    jsx_svg_tests.cpp)

# Also lowering: the `<picture>` shape is pinned end-to-end (rewrite -> lowering), so a change to
# what a picture lowers to is caught here, not only at the rewrite.
target_link_libraries(jsx_svg_tests PRIVATE tessera_jsx_frontend tessera_lowering)

add_test(NAME jsx_svg COMMAND jsx_svg_tests)

add_executable(jsx_type_forms_lowering_tests
    jsx_type_forms_lowering_tests.cpp)

target_link_libraries(jsx_type_forms_lowering_tests PRIVATE tessera_lowering)

add_test(NAME jsx_type_forms_lowering COMMAND jsx_type_forms_lowering_tests)

# ADR-066 item 1: the React spellings a port uses (arrow components, `import React`, `useId`, the
# safe `useMemo`/`useCallback` forms, `??`/`?.`). Split from jsx_module_tests when that file reached
# the 500-line hard limit.
add_executable(jsx_react_core_tests
    jsx_react_core_tests.cpp)

target_link_libraries(jsx_react_core_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_react_core COMMAND jsx_react_core_tests)

# ADR-111 items 1-5: block-body `useMemo` folding, the `number` fix-it hints and the codes and hints
# of the forms that stay rejected (array spread, `Set`, handler loops).
add_executable(jsx_language_gap_tests
    jsx_language_gap_tests.cpp)

target_link_libraries(jsx_language_gap_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_language_gap COMMAND jsx_language_gap_tests)

find_package(Threads REQUIRED)

add_executable(jsx_concurrent_tests
    jsx_concurrent_tests.cpp)

target_link_libraries(jsx_concurrent_tests PRIVATE tessera_jsx_frontend Threads::Threads)

add_test(NAME jsx_concurrent COMMAND jsx_concurrent_tests)

add_executable(jsx_bind_tests
    jsx_bind_tests.cpp)

target_link_libraries(jsx_bind_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_bind COMMAND jsx_bind_tests)

add_executable(jsx_rules_tests
    jsx_rules_tests.cpp)

target_link_libraries(jsx_rules_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_rules COMMAND jsx_rules_tests)

add_executable(jsx_adversarial_tests
    jsx_adversarial_tests.cpp)

target_link_libraries(jsx_adversarial_tests PRIVATE tessera_jsx_frontend)

add_test(NAME jsx_adversarial COMMAND jsx_adversarial_tests)

# The corpus measurement golden (spike #660, ADR-066): the front end and the pipeline over the
# in-repo React fixtures, compared byte for byte with tests/golden/corpus/react-front-end.txt. The
# corpus is written in this repository, so the measurement needs no network and no downloaded code.
add_executable(corpus_measure_tests
    corpus_measure_tests.cpp)

target_link_libraries(corpus_measure_tests PRIVATE tessera_corpus_measure_core)

target_compile_definitions(corpus_measure_tests PRIVATE
    TESSERA_CORPUS_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/corpus/react"
    TESSERA_CORPUS_GOLDEN="${PROJECT_SOURCE_DIR}/tests/golden/corpus/react-front-end.txt")

add_test(NAME corpus_measure COMMAND corpus_measure_tests)

add_executable(ir_authored_class_tests
    ir_authored_class_tests.cpp)

target_link_libraries(ir_authored_class_tests PRIVATE tessera_ir)

add_test(NAME ir_authored_class COMMAND ir_authored_class_tests)

add_executable(ir_json_value_tests
    ir_json_value_tests.cpp)

target_link_libraries(ir_json_value_tests PRIVATE tessera_ir)

add_test(NAME ir_json_value COMMAND ir_json_value_tests)

add_executable(ir_json_tests
    ir_json_tests.cpp
    ir_samples.cpp
    ir_samples_resource.cpp
    ir_samples_rich.cpp)

target_link_libraries(ir_json_tests PRIVATE tessera_ir)

target_compile_definitions(ir_json_tests PRIVATE
    TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")

add_test(NAME ir_json COMMAND ir_json_tests)

add_executable(ir_validate_tests
    ir_validate_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_validate_tests PRIVATE tessera_ir)

add_test(NAME ir_validate COMMAND ir_validate_tests)

add_executable(ir_validate_shape_tests
    ir_validate_shape_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_validate_shape_tests PRIVATE tessera_ir)

add_test(NAME ir_validate_shape COMMAND ir_validate_shape_tests)

add_executable(ir_validate_expr_tests
    ir_validate_expr_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_validate_expr_tests PRIVATE tessera_ir)

add_test(NAME ir_validate_expr COMMAND ir_validate_expr_tests)

add_executable(ir_validate_resource_tests
    ir_validate_resource_tests.cpp
    ir_samples.cpp
    ir_samples_resource.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_validate_resource_tests PRIVATE tessera_ir)

add_test(NAME ir_validate_resource COMMAND ir_validate_resource_tests)

# ADR-111: the forEach action, the listConcat expression and unique, validated and evaluated.
add_executable(ir_handler_lang_tests
    ir_handler_lang_tests.cpp
    ir_samples.cpp
    ir_samples_resource.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_handler_lang_tests PRIVATE tessera_ir tessera_ir_eval)

add_test(NAME ir_handler_lang COMMAND ir_handler_lang_tests)

# ADR-104 (issue #1526): the timer actions of an effect and the rule that an effect owns them.
add_executable(ir_validate_timer_tests
    ir_validate_timer_tests.cpp
    ir_samples.cpp
    ir_samples_resource.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_validate_timer_tests PRIVATE tessera_ir)

add_test(NAME ir_validate_timer COMMAND ir_validate_timer_tests)

# ADR-104 decision 2 (issue #1524): the `await` action of an async effect and where it may appear.
add_executable(ir_validate_async_tests
    ir_validate_async_tests.cpp
    ir_samples.cpp
    ir_samples_resource.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)

target_link_libraries(ir_validate_async_tests PRIVATE tessera_ir)

add_test(NAME ir_validate_async COMMAND ir_validate_async_tests)

# ADR-124 slice 6: `join` actions (`Promise.all/race/allSettled`).
add_executable(ir_validate_join_tests
    ir_validate_join_tests.cpp
    ir_samples.cpp
    ir_samples_resource.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)
target_link_libraries(ir_validate_join_tests PRIVATE tessera_ir)
add_test(NAME ir_validate_join COMMAND ir_validate_join_tests)

add_executable(ir_construct_tests
    ir_construct_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp)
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
add_executable(ir_record_writer_tests
    ir_record_writer_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp
    ir_samples_record.cpp)

target_link_libraries(ir_record_writer_tests PRIVATE tessera_ir)

add_test(NAME ir_record_writer COMMAND ir_record_writer_tests)

add_executable(ir_record_table_tests
    ir_record_table_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp
    ir_samples_record.cpp)

target_link_libraries(ir_record_table_tests PRIVATE tessera_ir)

add_test(NAME ir_record_table COMMAND ir_record_table_tests)

add_executable(ir_record_value_tests
    ir_record_value_tests.cpp
    ir_samples.cpp
    ir_samples_rich.cpp
    ir_samples_valid.cpp
    ir_samples_record.cpp)

target_link_libraries(ir_record_value_tests PRIVATE tessera_ir)

add_test(NAME ir_record_value COMMAND ir_record_value_tests)

add_executable(ir_layering_tests
    ir_layering_tests.cpp)

target_compile_definitions(ir_layering_tests PRIVATE
    TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

add_test(NAME ir_layering COMMAND ir_layering_tests)

add_executable(rules_hooks_tests
    rules_hooks_tests.cpp)

target_link_libraries(rules_hooks_tests PRIVATE tessera_react_rules)

add_test(NAME rules_hooks COMMAND rules_hooks_tests)

add_executable(rules_dom_substitutes_tests
    rules_dom_substitutes_tests.cpp)
target_link_libraries(rules_dom_substitutes_tests PRIVATE tessera_lowering)
add_test(NAME rules_dom_substitutes COMMAND rules_dom_substitutes_tests)

# ADR-120 decision 5: literal querySelector / getElementById / closest resolved against the component.
add_executable(rules_dom_queries_tests
    rules_dom_queries_tests.cpp)
target_link_libraries(rules_dom_queries_tests PRIVATE tessera_lowering)
add_test(NAME rules_dom_queries COMMAND rules_dom_queries_tests)

# ADR-104 decision 2 (issue #1524): `useAsyncEffect` through parse, rules and lowering.
add_executable(lowering_async_effect_tests
    lowering_async_effect_tests.cpp)
target_link_libraries(lowering_async_effect_tests PRIVATE tessera_lowering)
add_test(NAME lowering_async_effect COMMAND lowering_async_effect_tests)

# ADR-124 (issue #1571 slices 1 to 3): async handlers and promise chains through parse, rules and lowering.
add_executable(lowering_async_handler_tests
    lowering_async_handler_tests.cpp)
target_link_libraries(lowering_async_handler_tests PRIVATE tessera_lowering)
add_test(NAME lowering_async_handler COMMAND lowering_async_handler_tests)

# ADR-124 slice 6 (issue #1571): `Promise.all/race/allSettled` through parse, rules and lowering.
add_executable(lowering_async_join_tests
    lowering_async_join_tests.cpp)
target_link_libraries(lowering_async_join_tests PRIVATE tessera_lowering tessera_ir)
add_test(NAME lowering_async_join COMMAND lowering_async_join_tests)

add_executable(rules_timing_api_tests
    rules_timing_api_tests.cpp)
target_link_libraries(rules_timing_api_tests PRIVATE tessera_react_rules)
add_test(NAME rules_timing_api COMMAND rules_timing_api_tests)

# ADR-066 item 4: the `useReducer` form, which is defined by a module-scope helper and the type
# aliases beside it rather than by the component body alone.
add_executable(rules_reducer_tests
    rules_reducer_tests.cpp)

target_link_libraries(rules_reducer_tests PRIVATE tessera_react_rules)

add_test(NAME rules_reducer COMMAND rules_reducer_tests)

add_executable(rules_arrows_tests
    rules_arrows_tests.cpp)

target_link_libraries(rules_arrows_tests PRIVATE tessera_react_rules)

add_test(NAME rules_arrows COMMAND rules_arrows_tests)

add_executable(rules_effect_deps_tests
    rules_effect_deps_tests.cpp)

target_link_libraries(rules_effect_deps_tests PRIVATE tessera_react_rules)

add_test(NAME rules_effect_deps COMMAND rules_effect_deps_tests)

# ADR-104 (issue #1526): timers in an inline effect body.
add_executable(rules_timer_tests
    rules_timer_tests.cpp)

target_link_libraries(rules_timer_tests PRIVATE tessera_react_rules)

add_test(NAME rules_timer COMMAND rules_timer_tests)

# Issue #829: `useMemo`/`useCallback` dependency lists are compared with the inferred set and warn
# on a mismatch (never an error), unlike the exact `useEffect` rule above.
add_executable(rules_memo_deps_tests
    rules_memo_deps_tests.cpp)

target_link_libraries(rules_memo_deps_tests PRIVATE tessera_react_rules)

add_test(NAME rules_memo_deps COMMAND rules_memo_deps_tests)

add_executable(rules_concurrent_tests
    rules_concurrent_tests.cpp)

target_link_libraries(rules_concurrent_tests PRIVATE tessera_react_rules Threads::Threads)

add_test(NAME rules_concurrent COMMAND rules_concurrent_tests)

add_executable(rules_layering_tests
    rules_layering_tests.cpp)

target_compile_definitions(rules_layering_tests PRIVATE
    TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

add_test(NAME rules_layering COMMAND rules_layering_tests)

add_executable(scene_graph_tests
    scene_graph_tests.cpp)

target_link_libraries(scene_graph_tests PRIVATE tessera_scene)

add_test(NAME scene_graph COMMAND scene_graph_tests)

# Issue #1487: tearing down a scene hundreds of thousands deep must not recurse once per level.
add_executable(scene_deep_teardown_tests
    scene_deep_teardown_tests.cpp)

target_link_libraries(scene_deep_teardown_tests PRIVATE tessera_scene)

add_test(NAME scene_deep_teardown COMMAND scene_deep_teardown_tests)

# Issue #1487 follow-on: add_child/insert_child refuse insertions past kMaxSceneDepth, so the
# recursive whole-scene walks are bounded by construction. Builds its chain through the public
# API at cap+50 rather than by hand.
add_executable(scene_depth_cap_tests
    scene_depth_cap_tests.cpp)

target_link_libraries(scene_depth_cap_tests PRIVATE tessera_scene)

add_test(NAME scene_depth_cap COMMAND scene_depth_cap_tests)

# hit_test_deep maps the point one level at a time and prunes by the cached subtree paint box. A
# differential test against the unpruned algorithm over random trees, plus the cases pruning could
# get wrong (children outside the parent, shadows, unbounded text, transforms, a stale cache).
add_executable(scene_hit_test_prune_tests
    scene_hit_test_prune_tests.cpp)

target_link_libraries(scene_hit_test_prune_tests PRIVATE tessera_scene)

add_test(NAME scene_hit_test_prune COMMAND scene_hit_test_prune_tests)

add_executable(scene_world_transform_tests
    scene_world_transform_tests.cpp)

target_link_libraries(scene_world_transform_tests PRIVATE tessera_scene)

add_test(NAME scene_world_transform COMMAND scene_world_transform_tests)

# Node::clear_subtree_dirty (DirtyPass::clear) must leave every node as the per-node clear_dirty walk
# it replaced did, on the cleared subtree and on its ancestors.
add_executable(scene_dirty_clear_tests
    scene_dirty_clear_tests.cpp)

target_link_libraries(scene_dirty_clear_tests PRIVATE tessera_scene)

add_test(NAME scene_dirty_clear COMMAND scene_dirty_clear_tests)

# The small value types Node is composed of: each owns its values and reports "changed".
add_executable(node_parts_tests
    node_parts_tests.cpp)

target_link_libraries(node_parts_tests PRIVATE tessera_scene)

add_test(NAME node_parts COMMAND node_parts_tests)

# The sample framework-linking executable of the release gates (ADR-012, issue #219): it replaces
# the deleted `merger_tests` as the target `check_static_runtime.py`, `check_reproducible.py` and
# `release_rehearsal.py` build and inspect. Registered as a test too, so a broken probe fails the
# normal suite instead of only the release lanes.
add_executable(static_runtime_probe
    static_runtime_probe.cpp)

target_link_libraries(static_runtime_probe PRIVATE tessera_runtime tessera_scene tessera_style)

add_test(NAME static_runtime_probe_links COMMAND static_runtime_probe)

add_executable(input_dispatch_tests
    input_dispatch_tests.cpp)

target_link_libraries(input_dispatch_tests PRIVATE tessera_scene)

add_test(NAME input_dispatch COMMAND input_dispatch_tests)

add_executable(input_router_tests
    input_router_tests.cpp
    input_router_capture_tests.cpp)

target_link_libraries(input_router_tests PRIVATE tessera_scene)

add_test(NAME input_router COMMAND input_router_tests)

add_executable(click_synthesis_tests
    click_synthesis_tests.cpp)

target_link_libraries(click_synthesis_tests PRIVATE tessera_scene)

add_test(NAME click_synthesis COMMAND click_synthesis_tests)

# ADR-100: a binding's read-only event may still be asked to stop propagating.
add_executable(event_stop_propagation_tests
    event_stop_propagation_tests.cpp)

target_link_libraries(event_stop_propagation_tests PRIVATE tessera_scene)

add_test(NAME event_stop_propagation COMMAND event_stop_propagation_tests)

# Focus/Blur bindings bubble to a wrapper (the Tooltip trigger); key bindings stay Target-only.
add_executable(event_focus_bubble_tests
    event_focus_bubble_tests.cpp)

target_link_libraries(event_focus_bubble_tests PRIVATE tessera_scene)

add_test(NAME event_focus_bubble COMMAND event_focus_bubble_tests)

add_executable(double_click_tests
    double_click_tests.cpp)

target_link_libraries(double_click_tests PRIVATE tessera_scene)

add_test(NAME double_click COMMAND double_click_tests)

add_executable(wheel_long_press_tests
    wheel_long_press_tests.cpp)

target_link_libraries(wheel_long_press_tests PRIVATE tessera_input_pump)

add_test(NAME wheel_long_press COMMAND wheel_long_press_tests)

add_executable(focus_tests
    focus_tests.cpp)

target_link_libraries(focus_tests PRIVATE tessera_scene)

add_test(NAME focus COMMAND focus_tests)

# Focus scope (trap and restore) and roving focus (issue #236), headless through the InputRouter.
add_executable(focus_scope_tests
    focus_scope_tests.cpp)

target_link_libraries(focus_scope_tests PRIVATE tessera_scene)

add_test(NAME focus_scope COMMAND focus_scope_tests)

add_executable(focus_policy_tests
    focus_policy_tests.cpp)

target_link_libraries(focus_policy_tests PRIVATE tessera_scene)

add_test(NAME focus_policy COMMAND focus_policy_tests)

add_executable(focus_style_tests
    focus_style_tests.cpp)

target_link_libraries(focus_style_tests PRIVATE tessera_style)

add_test(NAME focus_style COMMAND focus_style_tests)

# :focus-within (issue #1306): selector, matcher, @supports and the FocusManager ancestor chain.
add_executable(focus_within_tests
    focus_within_tests.cpp)

target_link_libraries(focus_within_tests PRIVATE tessera_style)

add_test(NAME focus_within COMMAND focus_within_tests)

add_executable(scene_style_metadata_tests
    scene_style_metadata_tests.cpp)

target_link_libraries(scene_style_metadata_tests PRIVATE tessera_style)

add_test(NAME scene_style_metadata COMMAND scene_style_metadata_tests)

add_executable(app_host_tests
    app_host_tests.cpp)

target_link_libraries(app_host_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host COMMAND app_host_tests)

# The Phase 1 production-diagnostics record: one FrameDiagnosticsSample per end_frame, stage
# durations under a ManualClock, the allocation-hook differencing, and the layout text cache's
# counters in the perf registry (docs/design/perf-diagnostics-wiring.md).
add_executable(app_host_diagnostics_tests
    app_host_diagnostics_tests.cpp)

target_link_libraries(app_host_diagnostics_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_diagnostics COMMAND app_host_diagnostics_tests)

# A host built over an ALREADY SETTLED tree must still paint its first frame (the Android fold
# defect, docs/guides/android-lane.md section 3.19). Destroying and recreating the surface rebuilds
# the host around the shell's live scene, whose nodes are clean, so a damage-only first frame planned
# nothing and the window stayed black. Headless: ManualClock, a counting paint sink.
add_executable(app_host_repaint_tests
    app_host_repaint_tests.cpp)

target_link_libraries(app_host_repaint_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_repaint COMMAND app_host_repaint_tests)

# A state-driven custom property through the production host frame (ADR-113 follow-up, issue #1534):
# a colour property repaints with no layout pass, a width property runs exactly one, an unchanged
# value idles. Headless.
add_executable(app_host_custom_property_tests
    app_host_custom_property_tests.cpp)

target_link_libraries(app_host_custom_property_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_custom_property COMMAND app_host_custom_property_tests)

# Notched-wheel smoothing and the overlay scrollbar through the host's frame (issue #1274): the move
# and the thumb's hold and fade keep the loop awake, then it returns to zero frames. Headless.
add_executable(app_host_scroll_tests
    app_host_scroll_tests.cpp)

target_link_libraries(app_host_scroll_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_scroll COMMAND app_host_scroll_tests)

# Born-parked rows (ADR-087): the first layout of a `content-visibility: auto` list builds the row
# shells only, a wake above the viewport does not move what is in view, scrollIntoView wakes a row.
add_executable(born_parked_tests
    born_parked_tests.cpp)

target_link_libraries(born_parked_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME born_parked COMMAND born_parked_tests)

# The scrollbar hold as a timer wake source (#1404): the loop parks during the hold.
add_executable(app_host_scroll_timer_tests
    app_host_scroll_timer_tests.cpp)

target_link_libraries(app_host_scroll_timer_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_scroll_timer COMMAND app_host_scroll_timer_tests)

# The incremental style and layout paths against a from-scratch pass, over seeded random insert,
# remove, move, class and inline-style changes (AppHost::verify_incremental). Headless.
add_executable(structure_fuzz_tests
    structure_fuzz_tests.cpp)

target_link_libraries(structure_fuzz_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME structure_fuzz COMMAND structure_fuzz_tests)

# The ADR-041 settle loop wired into a real AppHost (issue #693): a `@container` rule that crosses a
# condition re-styles in the same tick as the resize, a resize inside one condition costs no engine
# round, a stylesheet without `@container` pays nothing, and the round budget terminates a
# self-sizing rule instead of hanging the frame. Headless: ManualClock, null paint sink.
add_executable(layout_settle_host_tests
    layout_settle_host_tests.cpp)

target_link_libraries(layout_settle_host_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME layout_settle_host COMMAND layout_settle_host_tests)

# The layout-unchanged gate's acceptance (issue #735, slice A): a frame whose layout pass the gate
# skipped must be byte-identical to a cold layout of the same inputs, over a randomized edit
# sequence that covers every layout input source (longhands, text, shape, viewport).
add_executable(layout_gate_tests
    layout_gate_tests.cpp
    layout_gate_scene.cpp)

target_link_libraries(layout_gate_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME layout_gate COMMAND layout_gate_tests)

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
add_executable(scoped_sync_tests
    scoped_sync_tests.cpp)

target_link_libraries(scoped_sync_tests PRIVATE tessera_paint tessera_style)

add_test(NAME scoped_sync COMMAND scoped_sync_tests)

# SyncMemo's walk bracket: sweep drops exactly the untouched entries, and a walk that touched all of
# them skips the scan without keeping a stale one.
add_executable(sync_memo_tests
    sync_memo_tests.cpp)

target_link_libraries(sync_memo_tests PRIVATE tessera_paint tessera_style)

add_test(NAME sync_memo COMMAND sync_memo_tests)

# The keyed-list reconcile index of generated code: same slot a linear scan would pick, in O(1).
add_executable(list_reconcile_tests
    list_reconcile_tests.cpp)

target_link_libraries(list_reconcile_tests PRIVATE tessera_paint tessera_style)

add_test(NAME list_reconcile COMMAND list_reconcile_tests)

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
add_executable(window_chrome_tests
    window_chrome_tests.cpp)

target_link_libraries(window_chrome_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME window_chrome COMMAND window_chrome_tests)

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
add_executable(app_host_stylesheet_tests
    app_host_stylesheet_tests.cpp)

target_link_libraries(app_host_stylesheet_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_stylesheet COMMAND app_host_stylesheet_tests)

# The capture rig's sheet selection (issue #1251): a PreparedStyleSheet resolves @media against the
# capture rectangle and re-resolves on a breakpoint crossing, where a CompiledStyleSheet keeps its
# frozen default-context answer. Deterministic AppHost only; the painted pixels are the GPU test's
# (app_window_prepared_sheet).
add_executable(app_capture_prepared_sheet_tests
    app_capture_prepared_sheet_tests.cpp)

target_link_libraries(app_capture_prepared_sheet_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_capture_prepared_sheet COMMAND app_capture_prepared_sheet_tests)

# The capture rig's animation advance (issue #1744): `advance_seconds` steps begin_frame in 60 Hz
# frames, and a CSS @keyframes animation must sample at that accumulated time. Driven through a
# real AppHost with no GPU: the runtime elapsed and the pipeline's interpolation view are the
# deterministic witnesses, where pixels would need lavapipe.
add_executable(app_capture_animation_tests
    app_capture_animation_tests.cpp)

target_link_libraries(app_capture_animation_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_capture_animation COMMAND app_capture_animation_tests)

# Embedded theme asset registration (issue #81, ADR-048): the host loads the generated blob, injects
# only the active theme's tokens, switches themes and rejects a corrupt blob without losing the
# current theme. Painting goes through a deterministic CPU sink; no GPU, font or wall clock.
add_executable(app_host_theme_tests
    app_host_theme_tests.cpp)

target_link_libraries(app_host_theme_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_theme COMMAND app_host_theme_tests)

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
add_executable(app_frame_guard_tests
    app_frame_guard_tests.cpp)

target_link_libraries(app_frame_guard_tests PRIVATE tessera_app)

add_test(NAME app_frame_guard COMMAND app_frame_guard_tests)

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
add_executable(app_bench_report_tests
    app_bench_report_tests.cpp)

target_link_libraries(app_bench_report_tests PRIVATE tessera_app)

add_test(NAME app_bench_report COMMAND app_bench_report_tests)

# The window driver idles on the pacer deadline (never a fixed sleep), never sleeps past it, and
# presents only frames whose damage plan has regions.
add_executable(app_idle_tests
    app_idle_tests.cpp)

target_link_libraries(app_idle_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_idle COMMAND app_idle_tests)

# The activity guard beside IdlePolicy (appfw-vs-gpui section 9 item 4): refcounted
# "do not suspend while this runs" holds, the pure park join, snapshot/diagnostics output, and
# a bounded contention smoke. Deterministic counts only - no wall clock.
add_executable(app_activity_tests
    app_activity_tests.cpp)

target_link_libraries(app_activity_tests PRIVATE tessera_app tessera_runtime tessera_diagnostics)

add_test(NAME app_activity COMMAND app_activity_tests)

# Bounded device-loss recovery policy: a transient loss recovers once, a persistent loss stops after
# the explicit attempt budget instead of retrying forever.
add_executable(app_recovery_policy_tests
    app_recovery_policy_tests.cpp)

target_link_libraries(app_recovery_policy_tests PRIVATE tessera_app)

add_test(NAME app_recovery_policy COMMAND app_recovery_policy_tests)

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

add_executable(scene_dirty_tests
    scene_dirty_tests.cpp)

target_link_libraries(scene_dirty_tests PRIVATE tessera_scene)

add_test(NAME scene_dirty COMMAND scene_dirty_tests)

# ADR-094 (Proposed) prototype: the fluent builder produces the hand-written tree.
add_executable(node_builder_tests
    node_builder_tests.cpp)

target_link_libraries(node_builder_tests PRIVATE tessera_scene)

add_test(NAME node_builder COMMAND node_builder_tests)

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

add_executable(update_scheduler_tests
    update_scheduler_tests.cpp)

target_link_libraries(update_scheduler_tests PRIVATE tessera_scene)

add_test(NAME update_scheduler COMMAND update_scheduler_tests)

add_executable(node_size_tests
    node_size_tests.cpp)

target_link_libraries(node_size_tests PRIVATE tessera_scene)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(node_size_tests)

add_test(NAME node_size COMMAND node_size_tests)

# The shared text helpers (issue #733): header-only, so this target exists to compile and exercise
# them on every lane. It links `tessera_style` only to inherit the public include path; the header
# itself has no dependency.
add_executable(text_util_tests
    text_util_tests.cpp)

target_link_libraries(text_util_tests PRIVATE tessera_style)

add_test(NAME text_util COMMAND text_util_tests)

# The paint cache's per-op size budget (issue #731): the assertions are compile-time, so this target
# exists to compile them on every lane.
add_executable(paint_op_size_tests
    paint_op_size_tests.cpp)

target_link_libraries(paint_op_size_tests PRIVATE tessera_paint)

add_test(NAME paint_op_size COMMAND paint_op_size_tests)

# The resolved background-image value's size budget (issue #731): the assertions are compile-time, so
# this target exists to compile them on every lane.
add_executable(background_layer_size_tests
    background_layer_size_tests.cpp)

target_link_libraries(background_layer_size_tests PRIVATE tessera_style)

add_test(NAME background_layer_size COMMAND background_layer_size_tests)

# The internal-padding budget of issue #731: the assertions are compile-time, so this target exists
# to compile them on every lane.
add_executable(padding_size_tests
    padding_size_tests.cpp)

target_link_libraries(padding_size_tests PRIVATE tessera_runtime tessera_scene)

add_test(NAME padding_size COMMAND padding_size_tests)

# BoxedOptional: the pointer-sized optional PaintData keeps its gradient and decoration in.
add_executable(boxed_optional_tests
    boxed_optional_tests.cpp)

target_link_libraries(boxed_optional_tests PRIVATE tessera_scene)

add_test(NAME boxed_optional COMMAND boxed_optional_tests)

# Cache-line layout invariants (security review findings C1, C2, C3, C7): the assertions are
# compile-time, so this target exists to compile them on every lane.
add_executable(cache_line_tests
    cache_line_tests.cpp)

target_link_libraries(cache_line_tests PRIVATE tessera_input tessera_runtime tessera_diagnostics
    tessera_gpu)

add_test(NAME cache_line COMMAND cache_line_tests)

add_executable(style_coverage_tests
    style_coverage_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/style_coverage.cpp)

target_include_directories(style_coverage_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(style_coverage_tests PRIVATE tessera_ir tessera_style)

add_test(NAME style_coverage COMMAND style_coverage_tests)

add_executable(element_kind_tests
    element_kind_tests.cpp)

target_link_libraries(element_kind_tests PRIVATE tessera_scene Threads::Threads)

add_test(NAME element_kind COMMAND element_kind_tests)

add_executable(node_metadata_tests
    node_metadata_tests.cpp)

target_link_libraries(node_metadata_tests PRIVATE tessera_scene tessera_style)

add_test(NAME node_metadata COMMAND node_metadata_tests)

# The `NodeScroll`/`NodeMetadata` split (god-type audit section 3.1, steps 2-3): their own contracts
# - the dirty domain each mutation reports, the scroll clamp, and the node forwarders.
add_executable(node_views_tests
    node_views_tests.cpp)

target_link_libraries(node_views_tests PRIVATE tessera_scene)

add_test(NAME node_views COMMAND node_views_tests)

add_executable(scene_event_binding_tests
    scene_event_binding_tests.cpp)

target_link_libraries(scene_event_binding_tests PRIVATE tessera_scene)

add_test(NAME scene_event_binding COMMAND scene_event_binding_tests)

add_executable(scene_scroll_event_tests
    scene_scroll_event_tests.cpp)

target_link_libraries(scene_scroll_event_tests PRIVATE tessera_scene)

add_test(NAME scene_scroll_event COMMAND scene_scroll_event_tests)

add_executable(context_menu_dispatch_tests
    context_menu_dispatch_tests.cpp)

target_link_libraries(context_menu_dispatch_tests PRIVATE tessera_input_pump)

add_test(NAME context_menu_dispatch COMMAND context_menu_dispatch_tests)

# Issue #1327: the AppHost/DefaultContextMenu integration -- a surviving context-menu request
# opens the default menu, Copy/Paste round-trip through the window clipboard, user-select:none
# and secure fields trim it, and a keyboard request anchors at the node centre.
add_executable(host_context_menu_tests
    host_context_menu_tests.cpp)

target_link_libraries(host_context_menu_tests PRIVATE tessera_app tessera_runtime tessera_text_edit
    tessera_hal_clipboard)

add_test(NAME host_context_menu COMMAND host_context_menu_tests)

add_executable(ref_scroll_tests
    ref_scroll_tests.cpp)

target_link_libraries(ref_scroll_tests PRIVATE tessera_scene)

add_test(NAME ref_scroll COMMAND ref_scroll_tests)

add_executable(dirty_pass_tests
    dirty_pass_tests.cpp)

target_link_libraries(dirty_pass_tests PRIVATE tessera_scene)

add_test(NAME dirty_pass COMMAND dirty_pass_tests)

add_executable(fixed_step_tests
    fixed_step_tests.cpp)

target_link_libraries(fixed_step_tests PRIVATE tessera_runtime)

add_test(NAME fixed_step COMMAND fixed_step_tests)

add_executable(clock_tests
    clock_tests.cpp)

target_link_libraries(clock_tests PRIVATE tessera_runtime)

add_test(NAME clock COMMAND clock_tests)

add_executable(hal_timer_tests
    hal_timer_tests.cpp)

target_link_libraries(hal_timer_tests PRIVATE tessera_runtime tessera_hal_timer)

add_test(NAME hal_timer COMMAND hal_timer_tests)

add_executable(window_metrics_tests
    window_metrics_tests.cpp)

target_include_directories(window_metrics_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/include)

add_test(NAME window_metrics COMMAND window_metrics_tests)

# Full-screen state machine and caption hit regions (#232), the platform-neutral half. Pure CPU and
# display-free: the Win32/X11 backends are covered by window_win32/window_x11 and lavapipe smoke.
add_executable(window_fullscreen_tests
    window_fullscreen_tests.cpp)

target_link_libraries(window_fullscreen_tests PRIVATE tessera_hal_window)

add_test(NAME window_fullscreen COMMAND window_fullscreen_tests)

# The normalized OS event model (docs/specs/os-events-v1.md sections 2-3, ADR-023 rules 5 and 7):
# display-capability value rules and fallbacks, event-reason merging, the taxonomy's category/order/
# coalescing/wake rules, the sequential staleness rule, and the total window-path mapping.
# Pure CPU and display-free, so it runs identically on the Windows and Linux gating lanes.
add_executable(os_event_tests
    os_event_tests.cpp)

target_link_libraries(os_event_tests PRIVATE tessera_hal_window)

add_test(NAME os_event COMMAND os_event_tests)

# The X11/Wayland subpixel sources -> PixelGeometry (issue #504). Pure CPU and display-free.
add_executable(subpixel_geometry_tests
    subpixel_geometry_tests.cpp)

target_link_libraries(subpixel_geometry_tests PRIVATE tessera_hal_window)

add_test(NAME subpixel_geometry COMMAND subpixel_geometry_tests)

# The CSS cursor grammar and its diagnostics (issue #191, window-chrome-v1.md section 8.5). Pure CPU
# and display-free: the real native cursor is covered by window_win32/window_x11 and the fake round
# trip by window_cursor_fake.
add_executable(window_cursor_tests
    window_cursor_tests.cpp)

target_link_libraries(window_cursor_tests PRIVATE tessera_style)

add_test(NAME window_cursor COMMAND window_cursor_tests)

# The OS appearance model and the freedesktop settings-portal rules (issue #187, os-events-v1.md
# sections 2 and 5): the normalized color-scheme/reduced-motion snapshot and its documented
# fallbacks with assumption bits, the portal value mapping (including the enable-animations
# inversion), the `Read` reply and `SettingChanged` decoders built with the real message writer, and
# the GTK settings.ini fallback. Pure CPU with no bus, socket, clock or desktop, so it runs
# identically on the Windows and Linux gating lanes; the live portal path is covered by
# `appearance_portal` over a deterministic loopback bus.
add_executable(hal_appearance_tests
    hal_appearance_tests.cpp)

target_link_libraries(hal_appearance_tests PRIVATE tessera_hal_window tessera_dbus)

add_test(NAME hal_appearance COMMAND hal_appearance_tests)

if (WIN32)
    add_executable(window_win32_tests
        window_win32_tests.cpp)

    target_link_libraries(window_win32_tests PRIVATE tessera_hal_window)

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
        window_win32_input_tests.cpp)

    target_link_libraries(window_win32_input_tests PRIVATE tessera_hal_window tessera_input)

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

    add_executable(window_wait_tests
        window_wait_tests.cpp)

    target_link_libraries(window_wait_tests PRIVATE tessera_hal_window)

    add_test(NAME window_wait COMMAND window_wait_tests)
endif()

if (TESSERA_X11_FOUND)
    add_executable(window_x11_tests
        window_x11_tests.cpp)

    target_link_libraries(window_x11_tests PRIVATE
        tessera_hal_window
        X11::X11)

    add_test(NAME window_x11 COMMAND window_x11_tests)

    # Xft.rgba -> pixel_geometry end to end (issue #504); skips without an X server.
    add_executable(window_x11_subpixel_tests
        window_x11_subpixel_tests.cpp)

    target_link_libraries(window_x11_subpixel_tests PRIVATE
        tessera_hal_window
        X11::X11)

    add_test(NAME window_x11_subpixel COMMAND window_x11_subpixel_tests)

    add_executable(window_x11_input_tests
        window_x11_input_tests.cpp)

    target_link_libraries(window_x11_input_tests PRIVATE
        tessera_hal_window
        tessera_input
        X11::X11)

    add_test(NAME window_x11_input COMMAND window_x11_input_tests)

    # Real server-generated input through the XTEST extension (issue #10); needs libXtst.
    if (TARGET X11::Xtst)
        add_executable(window_x11_real_input_tests
            window_x11_real_input_tests.cpp)

        target_link_libraries(window_x11_real_input_tests PRIVATE
            tessera_hal_window
            tessera_input
            X11::X11
            X11::Xtst)

        add_test(NAME window_x11_real_input COMMAND window_x11_real_input_tests)
    endif()
endif()

# Wayland window smoke (issue #155): open -> first configure -> redraw/close. Skips with a
# diagnostic on a box without a compositor (WAYLAND_DISPLAY unset or unreachable), so the same ctest
# entry is meaningful on a Wayland desktop, under a headless weston, and in CI where it skips.
if (TESSERA_WAYLAND_FOUND)
    add_executable(window_wayland_tests
        window_wayland_tests.cpp)

    target_link_libraries(window_wayland_tests PRIVATE
        tessera_hal_window)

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
                 window_wayland_input window_wayland_touch_cursor window_wayland_text_input)
            add_executable(${wl_test}_tests ${wl_test}_tests.cpp)

            target_include_directories(${wl_test}_tests PRIVATE
                ${TESSERA_WAYLAND_SERVER_INCLUDE_DIRS})
            target_link_directories(${wl_test}_tests PRIVATE
                ${TESSERA_WAYLAND_SERVER_LIBRARY_DIRS})
            target_link_libraries(${wl_test}_tests PRIVATE
                tessera_hal_window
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

add_executable(runtime_loop_tests
    runtime_loop_tests.cpp)

target_link_libraries(runtime_loop_tests PRIVATE tessera_runtime)

add_test(NAME runtime_loop COMMAND runtime_loop_tests)

add_executable(runtime_loop_async_tests
    runtime_loop_async_tests.cpp)

target_link_libraries(runtime_loop_async_tests PRIVATE tessera_runtime)

add_test(NAME runtime_loop_async COMMAND runtime_loop_async_tests)

add_executable(runtime_device_recovery_tests
    runtime_device_recovery_tests.cpp)

target_link_libraries(runtime_device_recovery_tests PRIVATE tessera_runtime)

add_test(NAME runtime_device_recovery COMMAND runtime_device_recovery_tests)

add_executable(clip_math_tests
    clip_math_tests.cpp)

target_link_libraries(clip_math_tests PRIVATE tessera_rhi)

add_test(NAME clip_math COMMAND clip_math_tests)

# Android presentation family (VK_KHR_android_surface): the enumerator is additive, distinct from
# every desktop family, and `DeviceDesc` still defaults to Auto. Links only the RHI seam, so it runs
# on every lane including a null-backend build with no Vulkan SDK.
add_executable(android_surface_platform_tests
    android_surface_platform_tests.cpp)

target_link_libraries(android_surface_platform_tests PRIVATE tessera_rhi)

add_test(NAME android_surface_platform COMMAND android_surface_platform_tests)

# Android window backend (issue #189): the density arithmetic and the family enumerator. Links only
# the HAL window seam, so it runs on every lane; the extent/scale setters need a real ANativeWindow
# and are covered by the emulator lane.
add_executable(android_window_tests
    hal/android_window_tests.cpp)

target_link_libraries(android_window_tests PRIVATE tessera_hal_window)

add_test(NAME android_window COMMAND android_window_tests)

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

add_executable(diagnostics_crash_tests
    diagnostics_crash_tests.cpp)

target_link_libraries(diagnostics_crash_tests PRIVATE tessera_diagnostics)

add_test(NAME diagnostics_crash COMMAND diagnostics_crash_tests)

add_executable(diagnostics_tests
    diagnostics_tests.cpp)

target_link_libraries(diagnostics_tests PRIVATE tessera_runtime)

add_test(NAME diagnostics COMMAND diagnostics_tests)

add_executable(diagnostics_log_tests
    diagnostics_log_tests.cpp)

target_link_libraries(diagnostics_log_tests PRIVATE tessera_diagnostics)

add_test(NAME diagnostics_log COMMAND diagnostics_log_tests)

add_executable(diagnostics_metrics_tests
    diagnostics_metrics_tests.cpp)

target_link_libraries(diagnostics_metrics_tests PRIVATE tessera_diagnostics)

add_test(NAME diagnostics_metrics COMMAND diagnostics_metrics_tests)

# The offscreen pool's observable fallback: counter, gauges and one warning per run
# (offscreen-layers.md section 5e). Pure CPU.
add_executable(diagnostics_offscreen_tests
    diagnostics_offscreen_tests.cpp)

target_link_libraries(diagnostics_offscreen_tests PRIVATE tessera_diagnostics)

add_test(NAME diagnostics_offscreen COMMAND diagnostics_offscreen_tests)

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

add_executable(diagnostics_trace_tests
    diagnostics_trace_tests.cpp)

target_link_libraries(diagnostics_trace_tests PRIVATE tessera_diagnostics)

add_test(NAME diagnostics_trace COMMAND diagnostics_trace_tests)

# Byte-level guarantee that the production profile ships no tracing code: the test reads the
# tessera_diagnostics archive and fails if the recorder's own markers are in it while
# TESSERA_ENABLE_TRACING=OFF (and proves it can see them when the option is ON). This is what turns
# "the linker happened to drop trace.obj" into a contract (ADR-022 decision 11).
add_executable(tracing_strip_tests
    tracing_strip_tests.cpp)

target_link_libraries(tracing_strip_tests PRIVATE tessera_diagnostics)

add_test(NAME tracing_strip COMMAND tracing_strip_tests $<TARGET_FILE:tessera_diagnostics>)

add_executable(diagnostics_overlay_tests
    diagnostics_overlay_tests.cpp)

target_link_libraries(diagnostics_overlay_tests PRIVATE tessera_diagnostics)

add_test(NAME diagnostics_overlay COMMAND diagnostics_overlay_tests)

add_executable(async_tests
    async_tests.cpp)

target_link_libraries(async_tests PRIVATE tessera_runtime)

add_test(NAME async COMMAND async_tests)

add_executable(completion_queue_tests
    completion_queue_tests.cpp)

target_link_libraries(completion_queue_tests PRIVATE tessera_runtime)

add_test(NAME completion_queue COMMAND completion_queue_tests)

add_executable(data_store_tests
    data_store_tests.cpp)

target_link_libraries(data_store_tests PRIVATE tessera_runtime)
tessera_allow_allocator_override(data_store_tests)

add_test(NAME data_store COMMAND data_store_tests)

add_executable(worker_executor_tests
    worker_executor_tests.cpp)

target_link_libraries(worker_executor_tests PRIVATE tessera_runtime)

add_test(NAME worker_executor COMMAND worker_executor_tests)

add_executable(task_tests
    task_tests.cpp)

target_link_libraries(task_tests PRIVATE tessera_runtime)

add_test(NAME task COMMAND task_tests)

# Issues #843, #845 and #842: an undroppable resume, cancellation reasons/linked sources/deadlines,
# and the one-wake-per-edge hook. Split from `task_tests` so neither file passes the 500-line limit.
add_executable(task_cancellation_tests
    task_cancellation_tests.cpp)

target_link_libraries(task_cancellation_tests PRIVATE tessera_runtime)

add_test(NAME task_cancellation COMMAND task_cancellation_tests)

# Issue #844: the task combinators (when_all/when_any/when_any_value) and the time helpers
# (delay/timeout), including the eager-cancellation wakeup they lean on. Split from `task_tests`
# so neither file passes the 500-line limit.
add_executable(task_combinator_tests
    task_combinator_tests.cpp)

target_link_libraries(task_combinator_tests PRIVATE tessera_runtime)

add_test(NAME task_combinators COMMAND task_combinator_tests)
# The time-based combinator tests (issue #844): delay, timeout and the eager-cancellation
# wakeup, split from task_combinator_tests to keep both under the source-size limit.
add_executable(task_time_tests
    task_time_tests.cpp)

target_link_libraries(task_time_tests PRIVATE tessera_runtime)

add_test(NAME task_time COMMAND task_time_tests)

add_executable(frame_pacer_tests
    frame_pacer_tests.cpp)

target_link_libraries(frame_pacer_tests PRIVATE tessera_runtime)

add_test(NAME frame_pacer COMMAND frame_pacer_tests)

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
add_executable(runtime_config_tests
    runtime_config_tests.cpp)

target_link_libraries(runtime_config_tests PRIVATE tessera_runtime)

add_test(NAME runtime_config COMMAND runtime_config_tests)

add_executable(runtime_config_wide_tests
    runtime_config_wide_tests.cpp)
target_link_libraries(runtime_config_wide_tests PRIVATE tessera_runtime)
add_test(NAME runtime_config_wide COMMAND runtime_config_wide_tests)

# The one JSON failure vocabulary (god-type audit section 4.4): every code has a distinct non-empty
# description with no generic fallthrough, and the harness's public alias is that same type rather
# than a private copy. The schema reader is excluded on purpose -- it is a leaf library that may
# include no project header, enforced by schema_layering.
add_executable(json_error_vocabulary_tests
    json_error_vocabulary_tests.cpp)

target_link_libraries(json_error_vocabulary_tests PRIVATE
    tessera_harness)

add_test(NAME json_error_vocabulary COMMAND json_error_vocabulary_tests)

add_executable(input_tests
    input_tests.cpp)

target_link_libraries(input_tests PRIVATE tessera_input)

add_test(NAME input COMMAND input_tests)

add_executable(damage_tests
    damage_tests.cpp)

target_link_libraries(damage_tests PRIVATE tessera_damage)

add_test(NAME damage COMMAND damage_tests)

add_executable(damage_clear_tests
    damage_clear_tests.cpp)

target_link_libraries(damage_clear_tests PRIVATE tessera_damage)

add_test(NAME damage_clear COMMAND damage_clear_tests)

add_executable(redraw_plan_tests
    redraw_plan_tests.cpp)

target_link_libraries(redraw_plan_tests PRIVATE tessera_damage)

add_test(NAME redraw_plan COMMAND redraw_plan_tests)

add_executable(tokenizer_tests
    tokenizer_tests.cpp)

target_link_libraries(tokenizer_tests PRIVATE tessera_style)

add_test(NAME tokenizer COMMAND tokenizer_tests)

add_executable(parser_tests
    parser_tests.cpp)

target_link_libraries(parser_tests PRIVATE tessera_style)

add_test(NAME parser COMMAND parser_tests)

add_executable(selector_tests
    selector_tests.cpp)

target_link_libraries(selector_tests PRIVATE tessera_style)

add_test(NAME selector COMMAND selector_tests)

add_executable(selector_match_tests
    selector_match_tests.cpp)

target_link_libraries(selector_match_tests PRIVATE tessera_style)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(selector_match_tests)

add_test(NAME selector_match COMMAND selector_match_tests)

# `:has()` and `@scope` (issue #622): the selector half (parse, match, specificity, `@supports`) and
# the at-rule half (a rule applies only inside the region), plus their composition with `@layer`.
add_executable(theme_scoping_tests
    theme_scoping_tests.cpp)

target_link_libraries(theme_scoping_tests PRIVATE tessera_style)

add_test(NAME theme_scoping COMMAND theme_scoping_tests)

add_executable(cascade_tests
    cascade_tests.cpp)

target_link_libraries(cascade_tests PRIVATE tessera_style)

add_test(NAME cascade COMMAND cascade_tests)

# The rewritten style hot paths keep their results: is_inherited_property truth table and the
# layout digest cursor walk (docs/design/performance-findings.md).
add_executable(style_hot_path_tests
    style_hot_path_tests.cpp)

target_link_libraries(style_hot_path_tests PRIVATE tessera_style)

add_test(NAME style_hot_path COMMAND style_hot_path_tests)

# Equal computed styles share storage (docs/design/performance-findings.md 3.4c).
add_executable(style_interner_tests
    style_interner_tests.cpp)

target_link_libraries(style_interner_tests PRIVATE tessera_style)

add_test(NAME style_interner COMMAND style_interner_tests)

# Nodes that match the same rules under the same parent share one resolve (3.4g).
add_executable(style_matched_memo_tests
    style_matched_memo_tests.cpp)

target_link_libraries(style_matched_memo_tests PRIVATE tessera_style)

add_test(NAME style_matched_memo COMMAND style_matched_memo_tests)

add_executable(style_var_tests
    style_var_tests.cpp)

target_link_libraries(style_var_tests PRIVATE tessera_style)

add_test(NAME style_var COMMAND style_var_tests)

# Typed `@property` computed values (stylesheet-v1 section 10, V1.1): syntax validation, canonical
# serialization, the registered initial-value fallback and `inherits: false`.
add_executable(style_property_typed_tests
    style_property_typed_tests.cpp)

target_link_libraries(style_property_typed_tests PRIVATE tessera_style)

add_test(NAME style_property_typed COMMAND style_property_typed_tests)

# Dynamic style values through inline custom properties (ADR-113, issue #1534).
add_executable(style_custom_dynamic_tests
    style_custom_dynamic_tests.cpp)

target_link_libraries(style_custom_dynamic_tests PRIVATE tessera_style)

add_test(NAME style_custom_dynamic COMMAND style_custom_dynamic_tests)

# The computed style's representation (issue #735, slices E and F): a delta over the registry's
# shared initial values, with a stable small id per registered longhand.
add_executable(perf_counters_tests
    perf_counters_tests.cpp)
target_include_directories(perf_counters_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_compile_features(perf_counters_tests PRIVATE cxx_std_23)
add_test(NAME perf_counters COMMAND perf_counters_tests)

add_executable(style_delta_tests
    style_delta_tests.cpp)

target_link_libraries(style_delta_tests PRIVATE tessera_style)

add_test(NAME style_delta COMMAND style_delta_tests)

add_executable(typed_style_consumers_tests
    typed_style_consumers_tests.cpp)
target_link_libraries(typed_style_consumers_tests PRIVATE
    tessera_layout
    tessera_paint
    tessera_style
    tessera_text)
target_compile_features(typed_style_consumers_tests PRIVATE cxx_std_23)
add_test(NAME typed_style_consumers COMMAND typed_style_consumers_tests)

add_executable(typed_aggregate_tests
    typed_aggregate_tests.cpp)
target_link_libraries(typed_aggregate_tests PRIVATE
    tessera_paint
    tessera_scene
    tessera_style)
target_compile_features(typed_aggregate_tests PRIVATE cxx_std_23)
add_test(NAME typed_aggregates COMMAND typed_aggregate_tests)

add_executable(typed_inline_style_tests
    typed_inline_style_tests.cpp)
target_link_libraries(typed_inline_style_tests PRIVATE
    tessera_scene
    tessera_style)
target_compile_features(typed_inline_style_tests PRIVATE cxx_std_23)
add_test(NAME typed_inline_style COMMAND typed_inline_style_tests)

add_executable(typed_theme_token_tests
    typed_theme_token_tests.cpp)
target_link_libraries(typed_theme_token_tests PRIVATE tessera_style)
target_compile_features(typed_theme_token_tests PRIVATE cxx_std_23)
add_test(NAME typed_theme_tokens COMMAND typed_theme_token_tests)

# The custom properties of a style are one block shared with every descendant that declares none.
add_executable(style_custom_block_tests
    style_custom_block_tests.cpp)
target_link_libraries(style_custom_block_tests PRIVATE tessera_style)
add_test(NAME style_custom_block COMMAND style_custom_block_tests)

# `StyleValue`, the nullable view `ComputedStyle::find` returns.
add_executable(style_value_tests
    style_value_tests.cpp)
target_link_libraries(style_value_tests PRIVATE tessera_style)
add_test(NAME style_value COMMAND style_value_tests)

# `InlineList` and `StableVector`, the containers behind the per-node allocation cuts of a capture.
add_executable(style_small_containers_tests
    style_small_containers_tests.cpp)
target_link_libraries(style_small_containers_tests PRIVATE tessera_style)
add_test(NAME style_small_containers COMMAND style_small_containers_tests)

add_executable(compiled_stylesheet_tests
    compiled_stylesheet_tests.cpp)

target_link_libraries(compiled_stylesheet_tests PRIVATE tessera_style)

add_test(NAME compiled_stylesheet COMMAND compiled_stylesheet_tests)

add_executable(ua_stylesheet_tests
    ua_stylesheet_tests.cpp)
target_include_directories(ua_stylesheet_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(ua_stylesheet_tests PRIVATE tessera_style)
add_test(NAME ua_stylesheet COMMAND ua_stylesheet_tests)

add_executable(scene_style_attributes_tests
    scene_style_attributes_tests.cpp)
target_include_directories(scene_style_attributes_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(scene_style_attributes_tests PRIVATE tessera_style tessera_scene)
add_test(NAME scene_style_attributes COMMAND scene_style_attributes_tests)

add_executable(scene_style_reconcile_tests
    scene_style_reconcile_tests.cpp)
target_include_directories(scene_style_reconcile_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(scene_style_reconcile_tests PRIVATE tessera_style tessera_scene)
add_test(NAME scene_style_reconcile COMMAND scene_style_reconcile_tests)

add_executable(selection_style_tests
    selection_style_tests.cpp)
target_link_libraries(selection_style_tests PRIVATE tessera_paint tessera_style tessera_scene)
add_test(NAME selection_style COMMAND selection_style_tests)

add_executable(stylesheet_blob_tests
    stylesheet_blob_tests.cpp)

target_link_libraries(stylesheet_blob_tests PRIVATE tessera_style)

add_test(NAME stylesheet_blob COMMAND stylesheet_blob_tests)

# Theme asset model (issue #81, ADR-048; stylesheet-v1.md section 9.1): the build-time parse with
# the spec's typed errors, the token-missing warning, and the deterministic blob round-trip.
add_executable(theme_asset_tests
    theme_asset_tests.cpp)

target_link_libraries(theme_asset_tests PRIVATE tessera_style)

add_test(NAME theme_asset COMMAND theme_asset_tests)

# Theme versions and pins (issue #237, ADR-047 item 4): themeVersions parse, the SemVer pin rule,
# TESSERA_THEME_VERSION_PIN, and the version surviving the blob round trip.
add_executable(theme_version_tests
    theme_version_tests.cpp)

target_link_libraries(theme_version_tests PRIVATE tessera_style)

add_test(NAME theme_version COMMAND theme_version_tests)

# The Instrument theme asset (issue #237, ADR-047 item 5): clean parse, identical token sets,
# version 1.0.0, and WCAG 2.2 AA contrast for every text and indicator pair of every theme.
add_executable(instrument_theme_tests
    instrument_theme_tests.cpp)

target_link_libraries(instrument_theme_tests PRIVATE tessera_style)

target_compile_definitions(instrument_theme_tests PRIVATE
    TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

add_test(NAME instrument_theme COMMAND instrument_theme_tests)

# The bundled font pack (issue #280): manifest, pinned hashes, the themes' pack pin, and the
# recorded tabular-number gap.
add_executable(font_pack_tests
    font_pack_tests.cpp)

target_link_libraries(font_pack_tests PRIVATE tessera_style tessera_automation tessera_text)

target_compile_definitions(font_pack_tests PRIVATE
    TESSERA_FONT_PACK_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex"
    TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")

add_test(NAME font_pack COMMAND font_pack_tests)

add_executable(property_registry_tests
    property_registry_tests.cpp)

target_link_libraries(property_registry_tests PRIVATE tessera_style)

add_test(NAME property_registry COMMAND property_registry_tests)

# The `-webkit-mask*` alias family (#617's last item): the prefixed spelling must expand to exactly
# the unprefixed one's declarations, through the same shorthand parser, so the two cannot disagree.
add_executable(webkit_mask_alias_tests
    webkit_mask_alias_tests.cpp)

target_link_libraries(webkit_mask_alias_tests PRIVATE tessera_style)

add_test(NAME webkit_mask_alias COMMAND webkit_mask_alias_tests)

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
    tessera_style
    tessera_text)

add_test(NAME property_effects COMMAND property_effects_tests)

# The per-property status table in docs/specs/stylesheet-property-status-v1.md covers exactly the
# registry's longhands, and every `applied` row names a test (issue #213). The doc path is a compile
# definition so the cross-check reads the real file.
add_executable(property_status_tests
    property_status_tests.cpp)

target_link_libraries(property_status_tests PRIVATE tessera_style tessera_animation)

target_compile_definitions(property_status_tests PRIVATE
    TESSERA_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs"
    TESSERA_TESTS_DIR="${PROJECT_SOURCE_DIR}/tests/unit")

add_test(NAME property_status COMMAND property_status_tests)

add_executable(logical_properties_tests
    logical_properties_tests.cpp)

target_link_libraries(logical_properties_tests PRIVATE tessera_paint tessera_style)

add_test(NAME logical_properties COMMAND logical_properties_tests)

add_executable(media_query_tests
    media_query_tests.cpp)

target_link_libraries(media_query_tests PRIVATE tessera_style)

add_test(NAME media_query COMMAND media_query_tests)

add_executable(style_environment_tests
    style_environment_tests.cpp)

target_link_libraries(style_environment_tests PRIVATE tessera_style)

add_test(NAME style_environment COMMAND style_environment_tests)

add_executable(viewport_units_tests
    viewport_units_tests.cpp)

target_link_libraries(viewport_units_tests PRIVATE tessera_style)

add_test(NAME viewport_units COMMAND viewport_units_tests)

add_executable(spec_units_tests
    spec_units_tests.cpp)

target_link_libraries(spec_units_tests PRIVATE tessera_style)

add_test(NAME spec_units COMMAND spec_units_tests)

add_executable(keyframes_tests
    keyframes_tests.cpp)

target_link_libraries(keyframes_tests PRIVATE tessera_style)

add_test(NAME keyframes COMMAND keyframes_tests)

add_executable(supports_tests
    supports_tests.cpp)

target_link_libraries(supports_tests PRIVATE tessera_style)

add_test(NAME supports COMMAND supports_tests)

# `@import` inlined at build time (ADR-141 section 1, issue #1804).
add_executable(css_import_tests
    css_import_tests.cpp)

target_link_libraries(css_import_tests PRIVATE tessera_style)

add_test(NAME css_import COMMAND css_import_tests)

# `:scope` and the prelude-less `@scope { }` (ADR-141 section 2, issue #1805).
add_executable(scope_pseudo_tests
    scope_pseudo_tests.cpp)

target_link_libraries(scope_pseudo_tests PRIVATE tessera_style)

add_test(NAME scope_pseudo COMMAND scope_pseudo_tests)

# Attached stylesheets (ADR-141 section 2, issue #1805).
add_executable(scene_style_attach_tests
    scene_style_attach_tests.cpp)

target_link_libraries(scene_style_attach_tests PRIVATE tessera_style)

add_test(NAME scene_style_attach COMMAND scene_style_attach_tests)

add_executable(app_host_attached_sheet_tests
    app_host_attached_sheet_tests.cpp)

target_link_libraries(app_host_attached_sheet_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_host_attached_sheet COMMAND app_host_attached_sheet_tests)

add_executable(color_tests
    color_tests.cpp)

target_link_libraries(color_tests PRIVATE tessera_style)

add_test(NAME color COMMAND color_tests)

add_executable(parse_counters_tests
    parse_counters_tests.cpp)

target_link_libraries(parse_counters_tests PRIVATE tessera_style)

target_compile_features(parse_counters_tests PRIVATE cxx_std_23)

add_test(NAME parse_counters COMMAND parse_counters_tests)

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

target_link_libraries(dormancy_tests PRIVATE tessera_frame tessera_style)

target_compile_features(dormancy_tests PRIVATE cxx_std_23)

add_test(NAME dormancy COMMAND dormancy_tests)

add_executable(heap_trim_tests
    heap_trim_tests.cpp)

target_link_libraries(heap_trim_tests PRIVATE tessera_runtime)

target_compile_features(heap_trim_tests PRIVATE cxx_std_23)

add_test(NAME heap_trim COMMAND heap_trim_tests)

add_executable(slot_index_tests
    slot_index_tests.cpp)

target_link_libraries(slot_index_tests PRIVATE tessera_style)

target_compile_features(slot_index_tests PRIVATE cxx_std_23)

add_test(NAME slot_index COMMAND slot_index_tests)

add_executable(property_id_tests
    property_id_tests.cpp)

target_link_libraries(property_id_tests PRIVATE tessera_style)

target_compile_features(property_id_tests PRIVATE cxx_std_23)

add_test(NAME property_id COMMAND property_id_tests)

add_executable(computed_value_tests
    computed_value_tests.cpp)

target_link_libraries(computed_value_tests PRIVATE tessera_style)

target_compile_features(computed_value_tests PRIVATE cxx_std_23)

add_test(NAME computed_value COMMAND computed_value_tests)

# `light-dark()` and `color-mix()` (issues #620, #621): the two colour functions that take other
# colours as arguments, plus the computed-value-time substitution that resolves them inside a larger
# value and the `color-scheme` property they read.
add_executable(color_functions_tests
    color_functions_tests.cpp)

target_link_libraries(color_functions_tests PRIVATE tessera_style)

add_test(NAME color_functions COMMAND color_functions_tests)

add_executable(animation_tests
    animation_tests.cpp)

target_link_libraries(animation_tests PRIVATE tessera_animation)

add_test(NAME animation COMMAND animation_tests)

# The motion timeline (ADR-135): pure-time track sampling, envelopes, stagger and playback state.
add_executable(animation_timeline_tests
    animation_timeline_tests.cpp)

target_link_libraries(animation_timeline_tests PRIVATE tessera_animation)

add_test(NAME animation_timeline COMMAND animation_timeline_tests)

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
add_executable(motion_path_tests
    motion_path_tests.cpp)

target_link_libraries(motion_path_tests PRIVATE tessera_animation)

add_test(NAME motion_path COMMAND motion_path_tests)

# Golden frames of a dot travelling a MotionPath: the track sample is the path progress.
# Regenerate: `motion_path_golden_tests --update-goldens`.
add_executable(motion_path_golden_tests
    motion_path_golden_tests.cpp)

target_compile_definitions(motion_path_golden_tests PRIVATE
    TESSERA_MOTION_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/motion_timeline")

target_link_libraries(motion_path_golden_tests PRIVATE
    tessera_animation tessera_software tessera_golden tessera_stb)

add_test(NAME motion_path_golden COMMAND motion_path_golden_tests)

add_executable(box_shadow_interpolation_tests
    box_shadow_interpolation_tests.cpp)

target_link_libraries(box_shadow_interpolation_tests PRIVATE tessera_animation)

add_test(NAME box_shadow_interpolation COMMAND box_shadow_interpolation_tests)

# `transform` interpolation (issue #1068): function-by-function blending, `none` as identity and the
# discrete fallback for shapes that need matrix decomposition.
add_executable(transform_interpolation_tests
    transform_interpolation_tests.cpp)

target_link_libraries(transform_interpolation_tests PRIVATE tessera_animation)

add_test(NAME transform_interpolation COMMAND transform_interpolation_tests)

# `text-shadow` interpolation (issue #616): the same layer walk without spread/inset, and the
# emitted value stays parseable by the paint pass.
add_executable(text_shadow_interpolation_tests
    text_shadow_interpolation_tests.cpp)

target_link_libraries(text_shadow_interpolation_tests PRIVATE tessera_animation)

add_test(NAME text_shadow_interpolation COMMAND text_shadow_interpolation_tests)

# `background-image` gradient interpolation (issue #613): linear and radial stop/geometry blending,
# the discrete shape and repeating mismatches, and the endpoints.
add_executable(gradient_interpolation_tests
    gradient_interpolation_tests.cpp)

target_link_libraries(gradient_interpolation_tests PRIVATE tessera_animation)

add_test(NAME gradient_interpolation COMMAND gradient_interpolation_tests)

# `clip-path` shape interpolation (ADR-068 slice 6, issue #674): same-kind shapes blend, anything else
# stays discrete, and the paint parser reads every result.
add_executable(clip_path_interpolation_tests
    clip_path_interpolation_tests.cpp)

target_link_libraries(clip_path_interpolation_tests PRIVATE tessera_animation tessera_paint)

add_test(NAME clip_path_interpolation COMMAND clip_path_interpolation_tests)

add_executable(animation_quality_pause_tests
    animation_quality_pause_tests.cpp)

target_link_libraries(animation_quality_pause_tests PRIVATE tessera_animation)

add_test(NAME animation_quality_pause COMMAND animation_quality_pause_tests)

add_executable(animation_runtime_tests
    animation_runtime_tests.cpp)

target_link_libraries(animation_runtime_tests PRIVATE tessera_animation)

add_test(NAME animation_runtime COMMAND animation_runtime_tests)

add_executable(scroll_timeline_tests
    scroll_timeline_tests.cpp)

target_link_libraries(scroll_timeline_tests PRIVATE tessera_animation)

add_test(NAME scroll_timeline COMMAND scroll_timeline_tests)

add_executable(scroll_timeline_wake_tests
    scroll_timeline_wake_tests.cpp)

target_link_libraries(scroll_timeline_wake_tests PRIVATE tessera_animation)

add_test(NAME scroll_timeline_wake COMMAND scroll_timeline_wake_tests)

add_executable(scroll_css_tests
    scroll_css_tests.cpp)

target_link_libraries(scroll_css_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME scroll_css COMMAND scroll_css_tests)

add_executable(view_timeline_tests
    view_timeline_tests.cpp)

target_link_libraries(view_timeline_tests PRIVATE tessera_animation)

add_test(NAME view_timeline COMMAND view_timeline_tests)

add_executable(view_css_tests
    view_css_tests.cpp)

target_link_libraries(view_css_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME view_css COMMAND view_css_tests)

add_executable(view_css_lifecycle_tests
    view_css_lifecycle_tests.cpp)

target_link_libraries(view_css_lifecycle_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME view_css_lifecycle COMMAND view_css_lifecycle_tests)

add_executable(animation_pause_tests
    animation_pause_tests.cpp)

target_link_libraries(animation_pause_tests PRIVATE tessera_animation)

add_test(NAME animation_pause COMMAND animation_pause_tests)

add_executable(animation_stop_tests
    animation_stop_tests.cpp)

target_link_libraries(animation_stop_tests PRIVATE tessera_animation)

add_test(NAME animation_stop COMMAND animation_stop_tests)

add_executable(animation_fill_tests
    animation_fill_tests.cpp)

target_link_libraries(animation_fill_tests PRIVATE tessera_animation)

add_test(NAME animation_fill COMMAND animation_fill_tests)

add_executable(animation_stop_name_tests
    animation_stop_name_tests.cpp)

target_link_libraries(animation_stop_name_tests PRIVATE tessera_animation)

add_test(NAME animation_stop_name COMMAND animation_stop_name_tests)

add_executable(animation_restart_tests
    animation_restart_tests.cpp)

target_link_libraries(animation_restart_tests PRIVATE tessera_animation)

add_test(NAME animation_restart COMMAND animation_restart_tests)

add_executable(animation_pause_name_tests
    animation_pause_name_tests.cpp)

target_link_libraries(animation_pause_name_tests PRIVATE tessera_animation)

add_test(NAME animation_pause_name COMMAND animation_pause_name_tests)

add_executable(animation_state_tests
    animation_state_tests.cpp)

target_link_libraries(animation_state_tests PRIVATE tessera_animation)

add_test(NAME animation_state COMMAND animation_state_tests)

add_executable(animation_play_state_tests
    animation_play_state_tests.cpp)

target_link_libraries(animation_play_state_tests PRIVATE tessera_animation)

add_test(NAME animation_play_state COMMAND animation_play_state_tests)

add_executable(animation_ensure_tests
    animation_ensure_tests.cpp)

target_link_libraries(animation_ensure_tests PRIVATE tessera_animation)

add_test(NAME animation_ensure COMMAND animation_ensure_tests)

add_executable(animation_sync_tests
    animation_sync_tests.cpp)

target_link_libraries(animation_sync_tests PRIVATE tessera_animation)

add_test(NAME animation_sync COMMAND animation_sync_tests)

add_executable(animation_loop_tests
    animation_loop_tests.cpp)

target_link_libraries(animation_loop_tests PRIVATE tessera_animation_loop)

add_test(NAME animation_loop COMMAND animation_loop_tests)

# TimelinePlayer + the timeline loop bridge (ADR-135 slice 3a): wake, visibility hold and poster.
add_executable(timeline_player_tests
    timeline_player_tests.cpp)

target_link_libraries(timeline_player_tests PRIVATE tessera_animation_loop)

add_test(NAME timeline_player COMMAND timeline_player_tests)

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
add_executable(flow_figure_routes_tests
    flow_figure_routes_tests.cpp)
target_link_libraries(flow_figure_routes_tests PRIVATE tessera_flow_figure)
add_test(NAME flow_figure_routes COMMAND flow_figure_routes_tests)

add_executable(flow_figure_build_tests
    flow_figure_build_tests.cpp)

target_link_libraries(flow_figure_build_tests PRIVATE tessera_flow_figure)

add_test(NAME flow_figure_build COMMAND flow_figure_build_tests)

# FlowFigure painting: recording-sink order, opacity folding, sampled frame states.
add_executable(flow_figure_paint_tests
    flow_figure_paint_tests.cpp)

target_link_libraries(flow_figure_paint_tests PRIVATE tessera_flow_figure)

add_test(NAME flow_figure_paint COMMAND flow_figure_paint_tests)

add_executable(flow_figure_paint_fit_pattern_tests
    flow_figure_paint_fit_pattern_tests.cpp)
target_include_directories(flow_figure_paint_fit_pattern_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
target_link_libraries(flow_figure_paint_fit_pattern_tests PRIVATE tessera_flow_figure)
add_test(NAME flow_figure_paint_fit_pattern COMMAND flow_figure_paint_fit_pattern_tests)

# PaintHookMux (ADR-135): registered hooks forward in add order, then the direct hook, both
# directly and through FramePipeline's paint_frame.
add_executable(paint_hook_mux_tests
    paint_hook_mux_tests.cpp)

target_link_libraries(paint_hook_mux_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME paint_hook_mux COMMAND paint_hook_mux_tests)

add_executable(animation_callback_tests
    animation_callback_tests.cpp)

target_link_libraries(animation_callback_tests PRIVATE tessera_animation)

add_test(NAME animation_callback COMMAND animation_callback_tests)

add_executable(animation_restart_id_tests
    animation_restart_id_tests.cpp)

target_link_libraries(animation_restart_id_tests PRIVATE tessera_animation)

add_test(NAME animation_restart_id COMMAND animation_restart_id_tests)

add_executable(animation_tick_reentrancy_tests
    animation_tick_reentrancy_tests.cpp)

target_link_libraries(animation_tick_reentrancy_tests PRIVATE tessera_animation)

add_test(NAME animation_tick_reentrancy COMMAND animation_tick_reentrancy_tests)

add_executable(animation_reduced_motion_tests
    animation_reduced_motion_tests.cpp)

target_link_libraries(animation_reduced_motion_tests PRIVATE tessera_animation)

add_test(NAME animation_reduced_motion COMMAND animation_reduced_motion_tests)

add_executable(animated_scalar_tests
    animated_scalar_tests.cpp)

target_link_libraries(animated_scalar_tests PRIVATE tessera_animation)

add_test(NAME animated_scalar COMMAND animated_scalar_tests)

add_executable(easing_tests
    easing_tests.cpp)

target_link_libraries(easing_tests PRIVATE tessera_animation)

add_test(NAME easing COMMAND easing_tests)

add_executable(easing_linear_tests
    easing_linear_tests.cpp)

target_link_libraries(easing_linear_tests PRIVATE tessera_animation)

add_test(NAME easing_linear COMMAND easing_linear_tests)

add_executable(spring_tests
    spring_tests.cpp)

target_link_libraries(spring_tests PRIVATE tessera_animation)

add_test(NAME spring COMMAND spring_tests)

add_executable(spring_runtime_tests
    spring_runtime_tests.cpp)

target_link_libraries(spring_runtime_tests PRIVATE tessera_animation)

add_test(NAME spring_runtime COMMAND spring_runtime_tests)

add_executable(animation_overlay_tests
    animation_overlay_tests.cpp)

target_link_libraries(animation_overlay_tests PRIVATE tessera_animation)

add_test(NAME animation_overlay COMMAND animation_overlay_tests)

add_executable(transition_tests
    transition_tests.cpp)

target_link_libraries(transition_tests PRIVATE tessera_animation)

add_test(NAME transition COMMAND transition_tests)

add_executable(transition_runtime_tests
    transition_runtime_tests.cpp)

target_link_libraries(transition_runtime_tests PRIVATE tessera_animation)

add_test(NAME transition_runtime COMMAND transition_runtime_tests)

add_executable(transition_lifecycle_tests
    transition_lifecycle_tests.cpp)

target_link_libraries(transition_lifecycle_tests PRIVATE tessera_animation)

add_test(NAME transition_lifecycle COMMAND transition_lifecycle_tests)

add_executable(transition_longhand_tests
    transition_longhand_tests.cpp)

target_link_libraries(transition_longhand_tests PRIVATE tessera_animation)

add_test(NAME transition_longhand COMMAND transition_longhand_tests)

add_executable(transition_behavior_tests
    transition_behavior_tests.cpp)

target_link_libraries(transition_behavior_tests PRIVATE tessera_animation tessera_style)

add_test(NAME transition_behavior COMMAND transition_behavior_tests)

add_executable(animation_composition_tests
    animation_composition_tests.cpp)

target_link_libraries(animation_composition_tests PRIVATE tessera_animation)

add_test(NAME animation_composition COMMAND animation_composition_tests)

add_executable(transition_pipeline_tests
    transition_pipeline_tests.cpp)

target_link_libraries(transition_pipeline_tests PRIVATE tessera_animation)

add_test(NAME transition_pipeline COMMAND transition_pipeline_tests)

add_executable(animation_shorthand_tests
    animation_shorthand_tests.cpp)

target_link_libraries(animation_shorthand_tests PRIVATE tessera_animation)

add_test(NAME animation_shorthand COMMAND animation_shorthand_tests)

add_executable(animation_start_tests
    animation_start_tests.cpp)

target_link_libraries(animation_start_tests PRIVATE tessera_animation)

add_test(NAME animation_start COMMAND animation_start_tests)

add_executable(animation_longhand_tests
    animation_longhand_tests.cpp)

target_link_libraries(animation_longhand_tests PRIVATE tessera_animation)

add_test(NAME animation_longhand COMMAND animation_longhand_tests)

add_executable(animation_lookup_tests
    animation_lookup_tests.cpp)

target_link_libraries(animation_lookup_tests PRIVATE tessera_animation)

add_test(NAME animation_lookup COMMAND animation_lookup_tests)

add_executable(animation_pipeline_tests
    animation_pipeline_tests.cpp)

target_link_libraries(animation_pipeline_tests PRIVATE tessera_animation)

add_test(NAME animation_pipeline COMMAND animation_pipeline_tests)

# Typed animation of registered `@property` custom properties (stylesheet-v1 section 10).
add_executable(animation_custom_property_tests
    animation_custom_property_tests.cpp)

target_link_libraries(animation_custom_property_tests PRIVATE tessera_animation_loop)

add_test(NAME animation_custom_property COMMAND animation_custom_property_tests)

add_executable(animation_style_tests
    animation_style_tests.cpp)

target_link_libraries(animation_style_tests PRIVATE tessera_animation)

add_test(NAME animation_style COMMAND animation_style_tests)

add_executable(yoga_node_arena_tests
    yoga_node_arena_tests.cpp)

target_link_libraries(yoga_node_arena_tests PRIVATE tessera_yoga)
add_test(NAME yoga_node_arena COMMAND yoga_node_arena_tests)

# The display:contents count of a Yoga node stays exact when an attached child's display changes in
# place (third_party/yoga patch 13).
add_executable(yoga_contents_count_tests
    yoga_contents_count_tests.cpp)

target_link_libraries(yoga_contents_count_tests PRIVATE tessera_yoga)
add_test(NAME yoga_contents_count COMMAND yoga_contents_count_tests)

# A column container whose dirty children are size-stable keeps its last pass and lays out only
# those children (third_party/yoga patch 14); equivalence against a from-scratch layout.
add_executable(yoga_clean_children_tests
    yoga_clean_children_tests.cpp
    yoga_clean_children_fuzz.cpp)

target_link_libraries(yoga_clean_children_tests PRIVATE tessera_yoga)
add_test(NAME yoga_clean_children COMMAND yoga_clean_children_tests)

# Patch 17: the patch-14 keep extended to row direction (no baseline term anywhere under a dirty
# child); equivalence against a from-scratch layout, as the column suite.
add_executable(yoga_clean_children_row_tests
    yoga_clean_children_row_tests.cpp
    yoga_clean_children_row_fuzz.cpp)

target_link_libraries(yoga_clean_children_row_tests PRIVATE tessera_yoga)
add_test(NAME yoga_clean_children_row COMMAND yoga_clean_children_row_tests)

# The role types of a Yoga node (third_party/yoga patch 16): size gate and field round trips.
add_executable(yoga_node_roles_tests
    yoga_node_roles_tests.cpp)

target_link_libraries(yoga_node_roles_tests PRIVATE tessera_yoga)
add_test(NAME yoga_node_roles COMMAND yoga_node_roles_tests)

# The cache-line groups of a Yoga node (third_party/yoga patch 16): sizes, address math, slot reuse.
add_executable(yoga_node_groups_tests
    yoga_node_groups_tests.cpp)

target_link_libraries(yoga_node_groups_tests PRIVATE tessera_yoga)
add_test(NAME yoga_node_groups COMMAND yoga_node_groups_tests)

add_executable(layout_tests
    layout_tests.cpp)

target_link_libraries(layout_tests PRIVATE tessera_layout)

add_test(NAME layout COMMAND layout_tests)

add_executable(logical_layout_tests
    logical_layout_tests.cpp)

target_link_libraries(logical_layout_tests PRIVATE tessera_layout tessera_style)

add_test(NAME logical_layout COMMAND logical_layout_tests)

add_executable(layout_cache_tests
    layout_cache_tests.cpp)

target_link_libraries(layout_cache_tests PRIVATE tessera_layout)

add_test(NAME layout_cache COMMAND layout_cache_tests)

# Layout's text-fit fact (issue #490): a node's plain-text payload provably stays inside the content
# box paint uses (the border box minus the `padding-*` longhands, with paint's own wrap decision), so
# the paint-pass cull can stop refusing every text node. Fits / Overflows / Unknown, the padding-only
# content box, and `apply_layout` copying the fact onto the node. Pure CPU, stub text metrics.
add_executable(layout_text_fit_tests
    layout_text_fit_tests.cpp)

target_link_libraries(layout_text_fit_tests PRIVATE
    tessera_layout
    tessera_text)

add_test(NAME layout_text_fit COMMAND layout_text_fit_tests)

add_executable(text_measure_tests
    text_measure_tests.cpp)

target_link_libraries(text_measure_tests PRIVATE tessera_text)

add_test(NAME text_measure COMMAND text_measure_tests)

add_executable(text_measure_cache_tests
    text_measure_cache_tests.cpp)

target_link_libraries(text_measure_cache_tests PRIVATE tessera_text)

add_test(NAME text_measure_cache COMMAND text_measure_cache_tests)

# Long-run cache bound (issue #706, memory-model-v1 section 10): a scrolling list plus a per-frame
# restyle for 600 frames, asserting the measure cache stays within its capacity and does not keep
# climbing. A bound, not a benchmark, so it runs on every lane.
add_executable(cache_growth_tests
    cache_growth_tests.cpp)

target_link_libraries(cache_growth_tests PRIVATE tessera_text)

add_test(NAME cache_growth COMMAND cache_growth_tests)

add_executable(font_metrics_tests
    font_metrics_tests.cpp)

target_link_libraries(font_metrics_tests PRIVATE tessera_text)

add_test(NAME font_metrics COMMAND font_metrics_tests)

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

target_link_libraries(text_measure_paint_tests PRIVATE tessera_layout tessera_text)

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

target_link_libraries(font_features_tests PRIVATE tessera_paint tessera_text)

add_test(NAME font_features COMMAND font_features_tests "${TESSERA_FONT_FIXTURE}")

target_link_libraries(font_features_caps_tests PRIVATE tessera_paint tessera_text)
add_test(NAME font_features_caps COMMAND font_features_caps_tests "${TESSERA_FONT_FIXTURE}")

# `@font-feature-values` name resolution (issue #1031 part 1): rule parsing, the retained per-family
# table, the alternates name lookup, and the text-layer seam. No font file needed.
add_executable(font_feature_values_tests
    font_feature_values_tests.cpp)

target_link_libraries(font_feature_values_tests PRIVATE tessera_text tessera_style)

add_test(NAME font_feature_values COMMAND font_feature_values_tests)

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

add_executable(text_layout_tests
    text_layout_tests.cpp)

target_link_libraries(text_layout_tests PRIVATE tessera_text)

add_test(NAME text_layout COMMAND text_layout_tests)

add_executable(text_size_runs_tests
    text_size_runs_tests.cpp)

target_link_libraries(text_size_runs_tests PRIVATE tessera_text)

add_test(NAME text_size_runs COMMAND text_size_runs_tests)

# Per-span OpenType feature runs (issue #1031): intern table, wrap splitting, cache key, alias table.
add_executable(text_feature_runs_tests
    text_feature_runs_tests.cpp)

target_link_libraries(text_feature_runs_tests PRIVATE tessera_text tessera_style)

add_test(NAME text_feature_runs COMMAND text_feature_runs_tests)

# The app layout input carries a Text's inline-span runs end to end (issues #1004/#1031).
add_executable(text_span_layout_tests
    text_span_layout_tests.cpp)

target_link_libraries(text_span_layout_tests PRIVATE tessera_app)

add_test(NAME text_span_layout COMMAND text_span_layout_tests)

add_executable(text_paint_tests
    text_paint_tests.cpp)

target_link_libraries(text_paint_tests PRIVATE tessera_text)

add_test(NAME text_paint COMMAND text_paint_tests)

# CSS `word-spacing` (docs/design/text.md section 6.4): computed-value mapping, the separator
# counter, both measure paths, both cache keys, the paint advance sum, and determinism.
add_executable(word_spacing_tests
    word_spacing_tests.cpp)

target_link_libraries(word_spacing_tests PRIVATE tessera_paint tessera_text)

add_test(NAME word_spacing COMMAND word_spacing_tests)

# `text-overflow: ellipsis` (docs/design/text.md section 6.3): registry/cascade value, the fit rules
# at the text layer, layout invariance, and the end-to-end paint path.
add_executable(text_overflow_tests
    text_overflow_tests.cpp)

target_link_libraries(text_overflow_tests PRIVATE tessera_paint tessera_text)

add_test(NAME text_overflow COMMAND text_overflow_tests)

# The line-breaking properties (docs/design/text-line-flow.md).
add_executable(text_flow_tests
    text_flow_tests.cpp)

target_link_libraries(text_flow_tests PRIVATE tessera_paint tessera_text)

add_test(NAME text_flow COMMAND text_flow_tests)

# CSS `text-transform` (docs/design/text.md section 6.5): the computed-value mapping, the shared
# ASCII 1:1 transform, the layout/measure seam, hit testing, both cache keys, and the end-to-end
# painted output. `text_wrap.hpp` is internal to the text module.
add_executable(text_transform_tests
    text_transform_tests.cpp)

target_link_libraries(text_transform_tests PRIVATE tessera_paint tessera_text)

target_include_directories(text_transform_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/text)

add_test(NAME text_transform COMMAND text_transform_tests)

add_executable(text_bidi_tests
    text_bidi_tests.cpp)

target_link_libraries(text_bidi_tests PRIVATE tessera_text)

add_test(NAME text_bidi COMMAND text_bidi_tests)

add_executable(text_hit_test_tests
    text_hit_test_tests.cpp)

target_link_libraries(text_hit_test_tests PRIVATE tessera_text_edit)

add_test(NAME text_hit_test COMMAND text_hit_test_tests)

add_executable(paint_bidi_tests
    paint_bidi_tests.cpp)

target_link_libraries(paint_bidi_tests PRIVATE tessera_paint tessera_text)

add_test(NAME paint_bidi COMMAND paint_bidi_tests)

add_executable(paint_gradient_tests
    paint_gradient_tests.cpp)

target_link_libraries(paint_gradient_tests PRIVATE tessera_paint tessera_text)

add_test(NAME paint_gradient COMMAND paint_gradient_tests)

# Gradient colour-stop positions (#617, CSS Images 4 section 3.5): two positions, px lengths, conic
# angles, out-of-range fractions and what paint hands the renderer for a repeating ramp.
add_executable(gradient_stop_positions_tests
    gradient_stop_positions_tests.cpp)
target_link_libraries(gradient_stop_positions_tests PRIVATE tessera_paint tessera_text tessera_style)
add_test(NAME gradient_stop_positions COMMAND gradient_stop_positions_tests)

add_executable(background_image_tests
    background_image_tests.cpp)

target_link_libraries(background_image_tests PRIVATE tessera_paint tessera_text tessera_style)

add_test(NAME background_image COMMAND background_image_tests)

# Several background layers (issue #614): the `background-image` layer list, the `background`
# shorthand that produces it, the CSS bottom-to-top paint order, and the layer-wise interpolation.
add_executable(background_layers_tests
    background_layers_tests.cpp)

target_link_libraries(background_layers_tests PRIVATE tessera_paint tessera_text tessera_style)

add_test(NAME background_layers COMMAND background_layers_tests)

add_executable(text_edit_tests
    text_edit_tests.cpp)

target_link_libraries(text_edit_tests PRIVATE tessera_text)

add_test(NAME text_edit COMMAND text_edit_tests)

add_executable(edit_position_cache_tests
    edit_position_cache_tests.cpp)

target_link_libraries(edit_position_cache_tests PRIVATE tessera_text)

target_include_directories(edit_position_cache_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/text)

add_test(NAME edit_position_cache COMMAND edit_position_cache_tests)

add_executable(text_edit_controller_tests
    text_edit_controller_tests.cpp)

target_link_libraries(text_edit_controller_tests PRIVATE tessera_text_edit)

add_test(NAME text_edit_controller COMMAND text_edit_controller_tests)
add_executable(text_input_runtime_tests
    text_input_runtime_tests.cpp)

target_link_libraries(text_input_runtime_tests PRIVATE tessera_text_edit)

add_test(NAME text_input_runtime COMMAND text_input_runtime_tests)

# Issue #1246: submit-on-Enter on a single-line controlled field (the TextSubmit scene event).
add_executable(text_input_submit_tests
    text_input_submit_tests.cpp)

target_link_libraries(text_input_submit_tests PRIVATE tessera_text_edit)

add_test(NAME text_input_submit COMMAND text_input_submit_tests)

# Single-line horizontal scroll following the caret (text-editing-v1 section 7): split out of
# text_input_runtime_tests.cpp so each file stays within the source-size limit.
add_executable(text_input_scroll_tests
    text_input_scroll_tests.cpp)

target_link_libraries(text_input_scroll_tests PRIVATE tessera_text_edit)

add_test(NAME text_input_scroll COMMAND text_input_scroll_tests)
add_executable(caret_blink_tests
    caret_blink_tests.cpp)

target_link_libraries(caret_blink_tests PRIVATE tessera_text_edit)

add_test(NAME caret_blink COMMAND caret_blink_tests)
add_executable(text_edit_history_tests
    text_edit_history_tests.cpp)

target_link_libraries(text_edit_history_tests PRIVATE tessera_text_edit)

add_test(NAME text_edit_history COMMAND text_edit_history_tests)
add_executable(text_undo_tests
    text_undo_tests.cpp)

target_link_libraries(text_undo_tests PRIVATE tessera_text_edit)

add_test(NAME text_undo COMMAND text_undo_tests)

add_executable(text_edit_clipboard_tests
    text_edit_clipboard_tests.cpp)

target_link_libraries(text_edit_clipboard_tests PRIVATE tessera_text_edit tessera_hal_clipboard)

add_test(NAME text_edit_clipboard COMMAND text_edit_clipboard_tests)

add_executable(layout_apply_tests
    layout_apply_tests.cpp)

target_link_libraries(layout_apply_tests PRIVATE tessera_layout)

add_test(NAME layout_apply COMMAND layout_apply_tests)

# The incremental box path against the from-scratch one over a random edit sequence (3.4i).
add_executable(layout_incremental_tests
    layout_incremental_tests.cpp)

target_link_libraries(layout_incremental_tests PRIVATE tessera_layout)

add_test(NAME layout_incremental COMMAND layout_incremental_tests)

add_executable(layout_splice_tests
    layout_splice_tests.cpp)

target_link_libraries(layout_splice_tests PRIVATE tessera_layout)

target_compile_features(layout_splice_tests PRIVATE cxx_std_23)

add_test(NAME layout_splice COMMAND layout_splice_tests)

# A percentage width resolves against the containing block's content box (issue #791 part 2). The
# Android shell's card has `padding: 24px` and its children ask for `width: 100%`; resolving against
# the padding box makes every child end at the card's border edge, so the right padding is never
# subtracted and the children overflow. This goes through the real path - a compiled stylesheet plus
# inline declarations - because the pure LayoutInput path takes longhands that are already expanded.
add_executable(layout_percent_content_box_tests
    layout_percent_content_box_tests.cpp)

target_link_libraries(layout_percent_content_box_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME layout_percent_content_box COMMAND layout_percent_content_box_tests)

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

add_executable(layout_observer_settle_tests
    layout_observer_settle_tests.cpp)

target_link_libraries(layout_observer_settle_tests PRIVATE tessera_layout)

add_test(NAME layout_observer_settle COMMAND layout_observer_settle_tests)

add_executable(layout_read_model_tests
    layout_read_model_tests.cpp)

target_link_libraries(layout_read_model_tests PRIVATE tessera_layout)

add_test(NAME layout_read_model COMMAND layout_read_model_tests)

add_executable(pixel_snap_tests
    pixel_snap_tests.cpp)

target_link_libraries(pixel_snap_tests PRIVATE tessera_layout)

add_test(NAME pixel_snap COMMAND pixel_snap_tests)

add_executable(damage_pass_tests
    damage_pass_tests.cpp)

target_link_libraries(damage_pass_tests PRIVATE tessera_layout)

add_test(NAME damage_pass COMMAND damage_pass_tests)

add_executable(damage_tracker_tests
    damage_tracker_tests.cpp)

target_link_libraries(damage_tracker_tests PRIVATE tessera_layout)

add_test(NAME damage_tracker COMMAND damage_tracker_tests)

add_executable(frame_pipeline_tests
    frame_pipeline_tests.cpp)

target_link_libraries(frame_pipeline_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline COMMAND frame_pipeline_tests)
add_executable(frame_node_lookup_tests
    frame_node_lookup_tests.cpp)

target_include_directories(frame_node_lookup_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/frame)
target_link_libraries(frame_node_lookup_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_node_lookup COMMAND frame_node_lookup_tests)

add_executable(frame_pipeline_overflow_tests
    frame_pipeline_overflow_tests.cpp)

target_link_libraries(frame_pipeline_overflow_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline_overflow COMMAND frame_pipeline_overflow_tests)

add_executable(frame_pipeline_interpolation_suppress_tests
    frame_pipeline_interpolation_suppress_tests.cpp)

target_link_libraries(frame_pipeline_interpolation_suppress_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline_interpolation_suppress COMMAND frame_pipeline_interpolation_suppress_tests)

add_executable(frame_pipeline_style_sync_tests
    frame_pipeline_style_sync_tests.cpp)

target_link_libraries(frame_pipeline_style_sync_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline_style_sync COMMAND frame_pipeline_style_sync_tests)

add_executable(frame_pipeline_interpolation_tests
    frame_pipeline_interpolation_tests.cpp)

target_link_libraries(frame_pipeline_interpolation_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline_interpolation COMMAND frame_pipeline_interpolation_tests)

add_executable(frame_pipeline_shadow_damage_tests
    frame_pipeline_shadow_damage_tests.cpp)

target_link_libraries(frame_pipeline_shadow_damage_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline_shadow_damage COMMAND frame_pipeline_shadow_damage_tests)

# Transition and animation declarations reach the frame pipeline (issue #271): a stylesheet
# `transition: opacity 200ms linear` starts an AnimationId from `FramePipeline::sync_style` and the
# sampled overlay moves the computed value, and the same call drives the `animation-*` bridge.
add_executable(transition_wiring_tests
    transition_wiring_tests.cpp)

target_link_libraries(transition_wiring_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME transition_wiring COMMAND transition_wiring_tests)

# The scoped interaction sync and transition bridge walk only the restyled roots, and fall back to
# the whole tree after a visible() flip or a shape change (issue #735).
add_executable(scoped_style_sync_tests
    scoped_style_sync_tests.cpp)

target_link_libraries(scoped_style_sync_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME scoped_style_sync COMMAND scoped_style_sync_tests)

add_executable(lowering_expression_tests
    lowering_expression_tests.cpp)

target_link_libraries(lowering_expression_tests PRIVATE tessera_lowering)

add_test(NAME lowering_expression COMMAND lowering_expression_tests)

add_executable(lowering_reject_tests
    lowering_reject_tests.cpp)

target_link_libraries(lowering_reject_tests PRIVATE tessera_lowering)

add_test(NAME lowering_reject COMMAND lowering_reject_tests)

add_executable(lowering_span_tests
    lowering_span_tests.cpp)

target_link_libraries(lowering_span_tests PRIVATE tessera_lowering)

add_test(NAME lowering_span COMMAND lowering_span_tests)

add_executable(lowering_determinism_tests
    lowering_determinism_tests.cpp)

target_link_libraries(lowering_determinism_tests PRIVATE tessera_lowering)

add_test(NAME lowering_determinism COMMAND lowering_determinism_tests)

add_executable(lowering_golden_tests
    lowering_golden_tests.cpp)

target_link_libraries(lowering_golden_tests PRIVATE tessera_lowering)

target_compile_definitions(lowering_golden_tests PRIVATE
    TESSERA_LOWERING_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/lowering")

add_test(NAME lowering_golden COMMAND lowering_golden_tests)

add_executable(lowering_props_tests
    lowering_props_tests.cpp)

target_link_libraries(lowering_props_tests PRIVATE tessera_lowering)

add_test(NAME lowering_props COMMAND lowering_props_tests)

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
add_executable(lowering_anonymous_record_tests
    lowering_anonymous_record_tests.cpp)

target_link_libraries(lowering_anonymous_record_tests PRIVATE tessera_lowering)

add_test(NAME lowering_anonymous_record COMMAND lowering_anonymous_record_tests)

# Issue #1392: TESSERA_IR_LARGE_RECORD, the cost warning of a record big by value.
add_executable(lowering_large_record_tests
    lowering_large_record_tests.cpp)

target_link_libraries(lowering_large_record_tests PRIVATE tessera_lowering)

add_test(NAME lowering_large_record COMMAND lowering_large_record_tests)

# Issue #70 cross-file props aliases: the same alias imported from another file must lower to the
# same records (and the same generated C++) as the inline alias.
add_executable(lowering_props_alias_tests
    lowering_props_alias_tests.cpp)

target_link_libraries(lowering_props_alias_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)

add_test(NAME lowering_props_alias COMMAND lowering_props_alias_tests)

add_executable(lowering_layering_tests
    lowering_layering_tests.cpp)

target_link_libraries(lowering_layering_tests PRIVATE tessera_lowering)

target_compile_definitions(lowering_layering_tests PRIVATE
    TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

add_test(NAME lowering_layering COMMAND lowering_layering_tests)

add_executable(lowering_hooks_tests
    lowering_hooks_tests.cpp)

target_link_libraries(lowering_hooks_tests PRIVATE tessera_lowering)

add_test(NAME lowering_hooks COMMAND lowering_hooks_tests)

# ADR-104 (issue #1526): timers in an inline effect lower to `startTimer` / `clearTimer`.
add_executable(lowering_timer_tests
    lowering_timer_tests.cpp)

target_link_libraries(lowering_timer_tests PRIVATE tessera_lowering)

add_test(NAME lowering_timer COMMAND lowering_timer_tests)

# `environment` hook lowering (docs/specs/jsx-subset-v1.md section 7.1, issue #692): a TSX
# `useBreakpoint()`/`useTheme()` call becomes an IR `environment[]` entry with the provider, the type
# and whether it is writable.
add_executable(lowering_environment_tests
    lowering_environment_tests.cpp)

target_link_libraries(lowering_environment_tests PRIVATE tessera_lowering)

add_test(NAME lowering_environment COMMAND lowering_environment_tests)

# Spike #659 (ADR-065): the custom-hook expansion pass, off by default. The differential test needs
# the whole front end plus lowering, because it compares two components' IR.
add_executable(hook_expansion_differential_tests
    hook_expansion_differential_tests.cpp)

target_link_libraries(hook_expansion_differential_tests PRIVATE tessera_lowering)

add_test(NAME hook_expansion_differential COMMAND hook_expansion_differential_tests)

add_executable(hook_expansion_tests
    hook_expansion_tests.cpp)

target_link_libraries(hook_expansion_tests PRIVATE tessera_lowering)

add_test(NAME hook_expansion COMMAND hook_expansion_tests)

add_executable(lowering_behaviors_tests
    lowering_behaviors_tests.cpp)

target_link_libraries(lowering_behaviors_tests PRIVATE tessera_lowering)

add_test(NAME lowering_behaviors COMMAND lowering_behaviors_tests)

# Issue #656 (ADR-067): the front end of pending UI, <Suspense>, lazy and useTransition.
add_executable(lowering_pending_tests
    lowering_pending_tests.cpp)

target_link_libraries(lowering_pending_tests PRIVATE tessera_lowering tessera_ir_ids)

target_compile_definitions(lowering_pending_tests PRIVATE
    TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")

add_test(NAME lowering_pending COMMAND lowering_pending_tests)

# ADR-081 (issues #1048, #1059): the declarative <Overlay> element, front end and validator.
add_executable(lowering_overlay_tests
    lowering_overlay_tests.cpp)

target_link_libraries(lowering_overlay_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)

target_compile_definitions(lowering_overlay_tests PRIVATE
    TESSERA_IR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/ir")

add_test(NAME lowering_overlay COMMAND lowering_overlay_tests)

# ADR-100: `e.stopPropagation()` from TSX: lowering, validator, codegen.
add_executable(lowering_stop_propagation_tests
    lowering_stop_propagation_tests.cpp)

target_link_libraries(lowering_stop_propagation_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)

add_test(NAME lowering_stop_propagation COMMAND lowering_stop_propagation_tests)

# Issue #656 slice 3: `useResource` and `useDeferredValue` from TSX (analysis, lowering, validator).
add_executable(lowering_resource_tests
    lowering_resource_tests.cpp)

target_link_libraries(lowering_resource_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME lowering_resource COMMAND lowering_resource_tests)

# Issue #1525: `useResource` data of a list, record or optional record.
add_executable(lowering_resource_data_tests
    lowering_resource_data_tests.cpp)

target_link_libraries(lowering_resource_data_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME lowering_resource_data COMMAND lowering_resource_data_tests)

# Issue #1525 (ADR-115): `useMutation` rules, lowering and validation.
add_executable(lowering_mutation_tests
    lowering_mutation_tests.cpp)

target_link_libraries(lowering_mutation_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME lowering_mutation COMMAND lowering_mutation_tests)

add_executable(lowering_hooks_reject_tests
    lowering_hooks_reject_tests.cpp)

target_link_libraries(lowering_hooks_reject_tests PRIVATE tessera_lowering)

add_test(NAME lowering_hooks_reject COMMAND lowering_hooks_reject_tests)

add_executable(lowering_hooks_determinism_tests
    lowering_hooks_determinism_tests.cpp)

target_link_libraries(lowering_hooks_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_hooks_determinism COMMAND lowering_hooks_determinism_tests)

add_executable(lowering_nodes_tests
    lowering_nodes_tests.cpp)

target_link_libraries(lowering_nodes_tests PRIVATE tessera_lowering)

add_test(NAME lowering_nodes COMMAND lowering_nodes_tests)

add_executable(lowering_video_poster_tests
    lowering_video_poster_tests.cpp)

target_link_libraries(lowering_video_poster_tests PRIVATE tessera_lowering)

add_test(NAME lowering_video_poster COMMAND lowering_video_poster_tests)

add_executable(lowering_canvas_tests
    lowering_canvas_tests.cpp)

target_link_libraries(lowering_canvas_tests PRIVATE tessera_lowering)

add_test(NAME lowering_canvas COMMAND lowering_canvas_tests)

add_executable(lowering_nodes_role_tests
    lowering_nodes_role_tests.cpp)

target_link_libraries(lowering_nodes_role_tests PRIVATE tessera_lowering)

add_test(NAME lowering_nodes_role COMMAND lowering_nodes_role_tests)

add_executable(lowering_style_keys_tests
    lowering_style_keys_tests.cpp)

target_link_libraries(lowering_style_keys_tests PRIVATE tessera_lowering)

add_test(NAME lowering_style_keys COMMAND lowering_style_keys_tests)

add_executable(lowering_animation_events_tests
    lowering_animation_events_tests.cpp)

target_link_libraries(lowering_animation_events_tests PRIVATE tessera_lowering)

add_test(NAME lowering_animation_events COMMAND lowering_animation_events_tests)

add_executable(lowering_gesture_events_tests
    lowering_gesture_events_tests.cpp)

target_link_libraries(lowering_gesture_events_tests PRIVATE tessera_lowering)

add_test(NAME lowering_gesture_events COMMAND lowering_gesture_events_tests)

add_executable(lowering_nodes_reject_tests
    lowering_nodes_reject_tests.cpp)

target_link_libraries(lowering_nodes_reject_tests PRIVATE tessera_lowering)

add_test(NAME lowering_nodes_reject COMMAND lowering_nodes_reject_tests)

add_executable(lowering_nodes_determinism_tests
    lowering_nodes_determinism_tests.cpp)

target_link_libraries(lowering_nodes_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_nodes_determinism COMMAND lowering_nodes_determinism_tests)

add_executable(lowering_control_tests
    lowering_control_tests.cpp)

target_link_libraries(lowering_control_tests PRIVATE tessera_lowering)

add_test(NAME lowering_control COMMAND lowering_control_tests)

add_executable(lowering_presence_tests
    lowering_presence_tests.cpp)

target_link_libraries(lowering_presence_tests PRIVATE tessera_lowering)

target_compile_definitions(lowering_presence_tests PRIVATE
    TESSERA_LOWERING_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/lowering")

add_test(NAME lowering_presence COMMAND lowering_presence_tests)

# ADR-111 item 2: block-body `useMemo` folded before lowering.
add_executable(lowering_block_memo_tests
    lowering_block_memo_tests.cpp)

target_link_libraries(lowering_block_memo_tests PRIVATE tessera_lowering)

add_test(NAME lowering_block_memo COMMAND lowering_block_memo_tests)

# ADR-111 items 1, 3, 4: handler for...of, array spread and Set state.
add_executable(lowering_handler_lang_tests
    lowering_handler_lang_tests.cpp)

target_link_libraries(lowering_handler_lang_tests PRIVATE tessera_lowering)

add_test(NAME lowering_handler_lang COMMAND lowering_handler_lang_tests)

# ADR-111 item 4: `Record<string, T>` / `Map` state as the `map<string,T>` type and its calls.
add_executable(lowering_map_tests
    lowering_map_tests.cpp)

target_link_libraries(lowering_map_tests PRIVATE tessera_lowering)

add_test(NAME lowering_map COMMAND lowering_map_tests)

# Slice 8 virtual collections, split from `lowering_control_tests` when that file reached the
# 500-line limit.
add_executable(lowering_virtual_control_tests
    lowering_virtual_control_tests.cpp)

target_link_libraries(lowering_virtual_control_tests PRIVATE tessera_lowering)

add_test(NAME lowering_virtual_control COMMAND lowering_virtual_control_tests)

# ADR-066 item 2: control flow in a handler body (`if`/`else`, `const`, an early `return`).
add_executable(lowering_handler_control_tests
    lowering_handler_control_tests.cpp)

target_link_libraries(lowering_handler_control_tests PRIVATE tessera_lowering)

add_test(NAME lowering_handler_control COMMAND lowering_handler_control_tests)

# ADR-066 item 4: the `useReducer` lowering: one state cell, one handler per case, and a
# `dispatch({ type: "x" })` that becomes a `Dispatch` action.
add_executable(lowering_reducer_tests
    lowering_reducer_tests.cpp)

target_link_libraries(lowering_reducer_tests PRIVATE tessera_lowering)

add_test(NAME lowering_reducer COMMAND lowering_reducer_tests)

# ADR-066 item 2, the generated C++ half: an `If` action becomes a real `if`/`else`.
add_executable(codegen_handler_control_tests
    codegen_handler_control_tests.cpp)

target_link_libraries(codegen_handler_control_tests PRIVATE tessera_codegen)

add_test(NAME codegen_handler_control COMMAND codegen_handler_control_tests)

# ADR-066 item 4, the generated C++ half: a `Dispatch` action becomes a call of the handler its
# case became, resolved through the state's dispatch table at generation time.
add_executable(codegen_reducer_tests
    codegen_reducer_tests.cpp)

target_link_libraries(codegen_reducer_tests PRIVATE tessera_codegen)

add_test(NAME codegen_reducer COMMAND codegen_reducer_tests)

# Issue #1250: `length(x)` generates for a string and a list receiver, types as an `int`, and the
# helper the generated code calls agrees with the IR evaluator for multi-byte text.
add_executable(codegen_length_tests
    codegen_length_tests.cpp)

target_link_libraries(codegen_length_tests PRIVATE tessera_codegen tessera_ir_eval)

add_test(NAME codegen_length COMMAND codegen_length_tests)

# Issue #1250: `+` with a string operand concatenates (ir-v1-expr.md section 4.1), in a text child
# and in an `aria-*` prop, while `int + int` stays arithmetic; the evaluator agrees.
add_executable(codegen_string_concat_tests
    codegen_string_concat_tests.cpp)

target_link_libraries(codegen_string_concat_tests PRIVATE tessera_codegen tessera_ir_eval)

add_test(NAME codegen_string_concat COMMAND codegen_string_concat_tests)

# Issue #1610, ADR-134: list indexing and record lists as prop arguments, through the front end.
add_executable(lowering_list_index_tests lowering_list_index_tests.cpp)
target_link_libraries(lowering_list_index_tests PRIVATE tessera_lowering tessera_ir_ids)
add_test(NAME lowering_list_index COMMAND lowering_list_index_tests)

# ADR-066 item 3: `filter`, `slice`, `.length` and the total string methods.
add_executable(lowering_list_ops_tests
    lowering_list_ops_tests.cpp)

target_link_libraries(lowering_list_ops_tests PRIVATE tessera_lowering)

add_test(NAME lowering_list_ops COMMAND lowering_list_ops_tests)
# Issue #803: the strict whole-string parse behind parseIntOr/parseFloatOr. These are the C++
# pins; `ir_eval` pins the same rule for the evaluator, so the two cannot drift.
add_executable(parse_number_or_tests
    parse_number_or_tests.cpp)

target_link_libraries(parse_number_or_tests PRIVATE tessera_scene)

add_test(NAME parse_number_or COMMAND parse_number_or_tests)
# Issue #802: the static context form. The rules/lowering half; `codegen_context_runtime` covers
# the generated C++ (the provider push and the default fallback).
add_executable(lowering_context_tests
    lowering_context_tests.cpp)

target_link_libraries(lowering_context_tests PRIVATE tessera_lowering)

add_test(NAME lowering_context COMMAND lowering_context_tests)

add_executable(lowering_control_reject_tests
    lowering_control_reject_tests.cpp)

target_link_libraries(lowering_control_reject_tests PRIVATE tessera_lowering)

add_test(NAME lowering_control_reject COMMAND lowering_control_reject_tests)

add_executable(lowering_local_inline_tests
    lowering_local_inline_tests.cpp)

target_link_libraries(lowering_local_inline_tests PRIVATE tessera_lowering)

add_test(NAME lowering_local_inline COMMAND lowering_local_inline_tests)

add_executable(lowering_control_determinism_tests
    lowering_control_determinism_tests.cpp)

target_link_libraries(lowering_control_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_control_determinism COMMAND lowering_control_determinism_tests)

add_executable(lowering_module_tests
    lowering_module_tests.cpp)

target_link_libraries(lowering_module_tests PRIVATE tessera_lowering)

add_test(NAME lowering_module COMMAND lowering_module_tests)

add_executable(lowering_module_package_tests
    lowering_module_package_tests.cpp)

target_link_libraries(lowering_module_package_tests PRIVATE tessera_lowering)

add_test(NAME lowering_module_package COMMAND lowering_module_package_tests)

add_executable(lowering_tag_controls_tests
    lowering_tag_controls_tests.cpp)

target_link_libraries(lowering_tag_controls_tests PRIVATE tessera_lowering)

add_test(NAME lowering_tag_controls COMMAND lowering_tag_controls_tests)

add_executable(lowering_native_field_tests
    lowering_native_field_tests.cpp)

target_link_libraries(lowering_native_field_tests PRIVATE tessera_lowering)

add_test(NAME lowering_native_field COMMAND lowering_native_field_tests)

add_executable(lowering_module_reject_tests
    lowering_module_reject_tests.cpp)

target_link_libraries(lowering_module_reject_tests PRIVATE tessera_lowering)

add_test(NAME lowering_module_reject COMMAND lowering_module_reject_tests)

# ADR-131: named and indexed slots through lowering, validation and codegen.
add_executable(lowering_named_slots_tests
    lowering_named_slots_tests.cpp)

target_link_libraries(lowering_named_slots_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)

add_test(NAME lowering_named_slots COMMAND lowering_named_slots_tests)

add_executable(ir_validate_slots_tests
    ir_validate_slots_tests.cpp)

target_link_libraries(ir_validate_slots_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME ir_validate_slots COMMAND ir_validate_slots_tests)

# Issue #1610, ADR-134: the IR rules of `listIndex`, one mutation per rule.
add_executable(ir_validate_list_index_tests ir_validate_list_index_tests.cpp)
target_link_libraries(ir_validate_list_index_tests PRIVATE tessera_lowering tessera_ir_ids)
add_test(NAME ir_validate_list_index COMMAND ir_validate_list_index_tests)

# ADR-133: multi-root components through lowering and validation.
add_executable(lowering_multi_root_tests
    lowering_multi_root_tests.cpp)

target_link_libraries(lowering_multi_root_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME lowering_multi_root COMMAND lowering_multi_root_tests)

add_executable(ir_validate_multi_root_tests
    ir_validate_multi_root_tests.cpp)

target_link_libraries(ir_validate_multi_root_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME ir_validate_multi_root COMMAND ir_validate_multi_root_tests)

add_executable(lowering_module_stylesheet_tests
    lowering_module_stylesheet_tests.cpp)

target_link_libraries(lowering_module_stylesheet_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)

add_test(NAME lowering_module_stylesheet COMMAND lowering_module_stylesheet_tests)

add_executable(lowering_module_determinism_tests
    lowering_module_determinism_tests.cpp)

target_link_libraries(lowering_module_determinism_tests PRIVATE
    tessera_lowering
    Threads::Threads)

add_test(NAME lowering_module_determinism COMMAND lowering_module_determinism_tests)

# Field/Form are authored as real TSX sources (issue #70): the build lowers the two files under
# packages/tessera-ui/ into library_components_generated.cpp, and this test re-lowers the committed
# sources in-process to prove the embedded declaration is not stale and cannot drift.
add_executable(library_tsx_parity_tests
    library_tsx_parity_tests.cpp)

target_link_libraries(library_tsx_parity_tests PRIVATE tessera_lowering)

target_compile_definitions(library_tsx_parity_tests PRIVATE
    TESSERA_LIBRARY_TSX_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")

add_test(NAME library_tsx_parity COMMAND library_tsx_parity_tests)

# The build-time IR writer's expression encoder (issue #1378): each `ir::make_*` constructor has its
# own arity, and a mismatch is only caught when the generated unit is compiled. This pins the
# emitted argument shape per expression kind.
add_executable(library_emit_tests
    library_emit_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/emit_library_components.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/emit_library_components_expr.cpp)

target_include_directories(library_emit_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(library_emit_tests PRIVATE tessera_lowering tessera_ir_ids)

add_test(NAME library_emit COMMAND library_emit_tests)

add_executable(paint_pass_tests
    paint_pass_tests.cpp)

target_link_libraries(paint_pass_tests PRIVATE
    tessera_paint
    tessera_rhi_null)

add_test(NAME paint_pass COMMAND paint_pass_tests)

# Retained draw list per clean subtree (issue #476 slice 1): a clean subtree replays as one flat list
# byte-identically, a change under it or another cull rect never replays a stale one, and budget 0
# turns it off. Pure CPU.
add_executable(subtree_paint_cache_tests
    subtree_paint_cache_tests.cpp)

target_link_libraries(subtree_paint_cache_tests PRIVATE
    tessera_paint)

add_test(NAME subtree_paint_cache COMMAND subtree_paint_cache_tests)

# Paint-pass culling (issue #487): a node whose painted reach misses PaintContext::cull skips its
# style read and emission, a clip-bounded subtree is skipped whole, and the pixels inside the rect
# (deterministic CPU canvas) and the emitted commands are identical to an unculled paint. Text that
# leaves its own box, transform frames and non-clipping parents are never culled. Pure CPU.
add_executable(paint_cull_tests
    paint_cull_tests.cpp)

target_link_libraries(paint_cull_tests PRIVATE
    tessera_paint
    tessera_software)

add_test(NAME paint_cull COMMAND paint_cull_tests)

# The cache half of the cull rules (issue #257), split from paint_cull_tests for the size limit.
add_executable(paint_cull_records_tests
    paint_cull_records_tests.cpp)

target_link_libraries(paint_cull_records_tests PRIVATE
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

target_link_libraries(paint_subtree_cull_tests PRIVATE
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
add_executable(node_parts_block_tests
    node_parts_block_tests.cpp)

target_link_libraries(node_parts_block_tests PRIVATE tessera_scene)

add_test(NAME node_parts_block COMMAND node_parts_block_tests)

add_executable(child_list_tests
    child_list_tests.cpp)

target_link_libraries(child_list_tests PRIVATE tessera_scene)

add_test(NAME child_list COMMAND child_list_tests)

add_executable(wide_children_tests
    wide_children_tests.cpp)

target_link_libraries(wide_children_tests PRIVATE tessera_scene)

add_test(NAME wide_children COMMAND wide_children_tests)

add_executable(paint_wide_cull_tests
    paint_wide_cull_tests.cpp)

target_link_libraries(paint_wide_cull_tests PRIVATE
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
add_executable(paint_lcd_eligibility_tests
    paint_lcd_eligibility_tests.cpp)

target_link_libraries(paint_lcd_eligibility_tests PRIVATE tessera_paint)

add_test(NAME paint_lcd_eligibility COMMAND paint_lcd_eligibility_tests)

add_executable(z_order_tests
    z_order_tests.cpp)

target_link_libraries(z_order_tests PRIVATE tessera_paint)

add_test(NAME z_order COMMAND z_order_tests)

add_executable(transform_tests
    transform_tests.cpp)

target_link_libraries(transform_tests PRIVATE tessera_style)

add_test(NAME transform COMMAND transform_tests)

add_executable(individual_transform_scroll_snap_tests
    individual_transform_scroll_snap_tests.cpp)

target_link_libraries(individual_transform_scroll_snap_tests PRIVATE tessera_style)

add_test(NAME individual_transform_scroll_snap COMMAND individual_transform_scroll_snap_tests)

add_executable(paint_shadow_tests
    paint_shadow_tests.cpp)

target_include_directories(paint_shadow_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/paint)
target_link_libraries(paint_shadow_tests PRIVATE tessera_paint)

add_test(NAME paint_shadow COMMAND paint_shadow_tests)

add_executable(paint_shadow_overlay_tests
    paint_shadow_overlay_tests.cpp)

target_link_libraries(paint_shadow_overlay_tests PRIVATE tessera_frame tessera_paint)

add_test(NAME paint_shadow_overlay COMMAND paint_shadow_overlay_tests)

add_executable(paint_transform_tests
    paint_transform_tests.cpp)

target_link_libraries(paint_transform_tests PRIVATE tessera_paint)

add_test(NAME paint_transform COMMAND paint_transform_tests)

add_executable(scene_style_sync_tests
    scene_style_sync_tests.cpp)

target_link_libraries(scene_style_sync_tests PRIVATE tessera_paint tessera_layout)

add_test(NAME scene_style_sync COMMAND scene_style_sync_tests)

add_executable(paint_clip_tests
    paint_clip_tests.cpp)

target_link_libraries(paint_clip_tests PRIVATE tessera_paint)

add_test(NAME paint_clip COMMAND paint_clip_tests)

# The isolated-layer sink seam (issue #227 slice 1): default off, forwarded by the recorder, stored as
# a push op plus a pop flag (per node) or a pop op (subtree list).
add_executable(paint_layer_tests
    paint_layer_tests.cpp)

target_link_libraries(paint_layer_tests PRIVATE tessera_paint)

add_test(NAME paint_layer COMMAND paint_layer_tests)

# The isolated-layer producer in the paint pass (issue #227 slice 4): a faded group becomes one layer
# when asked and supported, the opacity moves to the layer, the cache replays it and keys on it.
add_executable(paint_layer_pass_tests
    paint_layer_pass_tests.cpp)

target_link_libraries(paint_layer_pass_tests PRIVATE tessera_paint tessera_style)

add_test(NAME paint_layer_pass COMMAND paint_layer_pass_tests)

# `mask-image` in the paint pass (issue #617 slice 3): a masked node paints as one layer with its
# mask after the children, every degraded case stays balanced, the per-node cache never replays a
# stale record for it, and a subtree draw list replays the mask only on a sink that can mask.
add_executable(paint_mask_tests
    paint_mask_tests.cpp)

target_link_libraries(paint_mask_tests PRIVATE tessera_paint tessera_style)

add_test(NAME paint_mask COMMAND paint_mask_tests)

# `mix-blend-mode` in the paint pass: isolation, the mode in the layer push, cache exclusion and
# subtree replay (offscreen-layers.md section 5.2g).
add_executable(paint_blend_tests
    paint_blend_tests.cpp)

target_link_libraries(paint_blend_tests PRIVATE tessera_paint tessera_style)

add_test(NAME paint_blend COMMAND paint_blend_tests)

# The mask geometry longhands and the mask shorthand (issue #617): parsers, per-layer lists, the
# registry's grammar check and the shorthand expansion.
add_executable(mask_layers_tests
    mask_layers_tests.cpp)

target_link_libraries(mask_layers_tests PRIVATE tessera_style)

add_test(NAME mask_layers COMMAND mask_layers_tests)

# Where each mask layer's gradient is drawn: size, position, repeat/space/round, the box clip, layer
# cycling, the tile cap and luminance stops, checked against the paint stream.
# Retained layers in the paint pass (issue #617, offscreen-layers-retention.md): the question before
# the layer, the skip on yes, the keys, the dirty contract, culling, and the subtree list.
add_executable(paint_layer_retain_tests
    paint_layer_retain_tests.cpp)
target_link_libraries(paint_layer_retain_tests PRIVATE tessera_paint tessera_style)
add_test(NAME paint_layer_retain COMMAND paint_layer_retain_tests)
# Retention must not defeat viewport culling: a dirty off-screen subtree with no retained layer is
# not painted (issue #617; the cpu_benchmark and alloc budgets caught it once).
add_executable(paint_retain_cull_tests
    paint_retain_cull_tests.cpp)
target_link_libraries(paint_retain_cull_tests PRIVATE tessera_paint tessera_style)
add_test(NAME paint_retain_cull COMMAND paint_retain_cull_tests)
add_executable(paint_mask_geometry_tests
    paint_mask_geometry_tests.cpp)

target_link_libraries(paint_mask_geometry_tests PRIVATE tessera_paint tessera_style)

add_test(NAME paint_mask_geometry COMMAND paint_mask_geometry_tests)

# `filter` (issue #617): the grammar, the registry diagnostic and `@supports`.
add_executable(filter_value_tests
    filter_value_tests.cpp)
target_link_libraries(filter_value_tests PRIVATE tessera_style)
add_test(NAME filter_value COMMAND filter_value_tests)

# `calc()`/`min()`/`max()`/`clamp()` as a filter argument (issue #1309).
add_executable(filter_calc_tests filter_calc_tests.cpp)
target_link_libraries(filter_calc_tests PRIVATE tessera_style)
add_test(NAME filter_calc COMMAND filter_calc_tests)

# hwb()/lab()/lch()/oklab()/oklch()/color() (issue #1309).
add_executable(color_spaces_tests color_spaces_tests.cpp)
target_link_libraries(color_spaces_tests PRIVATE tessera_style)
add_test(NAME color_spaces COMMAND color_spaces_tests)

# `filter` in the paint pass: the layer chain, the cache and replay, the sync's reach.
add_executable(paint_filter_tests
    paint_filter_tests.cpp)
target_link_libraries(paint_filter_tests PRIVATE tessera_paint tessera_style)
add_test(NAME paint_filter COMMAND paint_filter_tests)

# The CSS colour filter functions of `filter` (issue #617), held to Chromium measurements.
add_executable(filter_color_tests
    filter_color_tests.cpp)
target_include_directories(filter_color_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/paint
    ${PROJECT_SOURCE_DIR}/tests/fixtures)
target_link_libraries(filter_color_tests PRIVATE tessera_paint tessera_style)
add_test(NAME filter_color COMMAND filter_color_tests)

# `clip-path` basic shapes (ADR-068 slice 4, issue #672): the parser, the record it produces, and
# the coverage rule the CPU reference and the shader share.
add_executable(clip_path_tests
    clip_path_tests.cpp)

target_link_libraries(clip_path_tests PRIVATE tessera_paint tessera_software)

add_test(NAME clip_path COMMAND clip_path_tests)

# `clip-path: polygon()` (ADR-068 slice 5, issue #673): the parser, the record, and the fill-rule
# coverage the CPU reference and the shader share.
add_executable(clip_polygon_tests
    clip_polygon_tests.cpp)

target_link_libraries(clip_polygon_tests PRIVATE tessera_paint tessera_software)

add_test(NAME clip_polygon COMMAND clip_polygon_tests)

add_executable(paint_text_tests
    paint_text_tests.cpp)

target_link_libraries(paint_text_tests PRIVATE tessera_paint tessera_frame tessera_runtime)

add_test(NAME paint_text COMMAND paint_text_tests)

# `text-shadow` (issue #616): grammar, paint order behind every glyph of the block (spans
# included), the bounded blur stack, the opacity fold, and the layout/ink-box invariants.
add_executable(paint_text_shadow_tests
    paint_text_shadow_tests.cpp)

target_link_libraries(paint_text_shadow_tests PRIVATE tessera_paint tessera_scene)

add_test(NAME paint_text_shadow COMMAND paint_text_shadow_tests)

# Issue #1252 item 3: a long Text in a column Stack/card must wrap at the container width, and
# paint must draw the line boxes layout measured. Runs the real layout engine, applies its boxes,
# then paints.
add_executable(layout_paint_text_wrap_tests
    layout_paint_text_wrap_tests.cpp)

target_link_libraries(layout_paint_text_wrap_tests PRIVATE tessera_paint tessera_layout
    tessera_scene tessera_text)

add_test(NAME layout_paint_text_wrap COMMAND layout_paint_text_wrap_tests)

add_executable(paint_text_wrap_tests
    paint_text_wrap_tests.cpp)

target_link_libraries(paint_text_wrap_tests PRIVATE tessera_paint tessera_frame tessera_runtime)

add_test(NAME paint_text_wrap COMMAND paint_text_wrap_tests)

# Issue #1310: `text-align` and `text-align-last` line origins (split from paint_text_wrap when it
# reached the 500-line limit).
add_executable(paint_text_align_tests
    paint_text_align_tests.cpp)

target_link_libraries(paint_text_align_tests PRIVATE tessera_paint tessera_scene tessera_text)

add_test(NAME paint_text_align COMMAND paint_text_align_tests)

add_executable(cpu_canvas_tests
    cpu_canvas_tests.cpp)

target_link_libraries(cpu_canvas_tests PRIVATE tessera_software)

add_test(NAME cpu_canvas COMMAND cpu_canvas_tests)

# The CPU twin of isolated layers and layer masks (issue #617): alpha from the black/white pair, the
# composite, nesting and the mask step on exact bytes.
add_executable(cpu_layer_tests
    cpu_layer_tests.cpp)
target_link_libraries(cpu_layer_tests PRIVATE tessera_software)
add_test(NAME cpu_layer COMMAND cpu_layer_tests)

# `mix-blend-mode` on the CPU twin: the blend table against hand-computed Compositing 1 values and
# `composite_blend_layer` over the black/white pair on exact bytes.
add_executable(cpu_blend_tests
    cpu_blend_tests.cpp)
target_link_libraries(cpu_blend_tests PRIVATE tessera_software)
add_test(NAME cpu_blend COMMAND cpu_blend_tests)

# Deterministic CPU-canvas golden corpus: every primitive the software backend implements (solid
# quads, coverage blend, textured quads) plus boundary geometry, asserted on exact RGBA8 bytes. The
# second executable covers the sink-level primitives (clip stacks, translate/rotation, rounded
# bounds, damage-scissored replays). No GPU, lavapipe, font, clock, or network.
add_executable(cpu_canvas_corpus_tests
    cpu_canvas_corpus_tests.cpp)

target_link_libraries(cpu_canvas_corpus_tests PRIVATE tessera_software)

add_test(NAME cpu_canvas_corpus COMMAND cpu_canvas_corpus_tests)

add_executable(cpu_canvas_scene_corpus_tests
    cpu_canvas_scene_corpus_tests.cpp)

target_link_libraries(cpu_canvas_scene_corpus_tests PRIVATE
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

add_executable(paint_text_layout_cache_tests
    paint_text_layout_cache_tests.cpp)

target_link_libraries(paint_text_layout_cache_tests PRIVATE tessera_paint tessera_text)

add_test(NAME paint_text_layout_cache COMMAND paint_text_layout_cache_tests)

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

target_link_libraries(paint_text_preedit_tests PRIVATE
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

add_executable(forms_model_tests
    forms_model_tests.cpp)

target_link_libraries(forms_model_tests PRIVATE tessera_forms)

add_test(NAME forms_model COMMAND forms_model_tests)

add_executable(forms_async_tests
    forms_async_tests.cpp)

target_link_libraries(forms_async_tests PRIVATE tessera_forms tessera_runtime)

add_test(NAME forms_async COMMAND forms_async_tests)

# useForm/zod bridge (ADR-107): schema import, field arrays, formState facade.
foreach(forms_bridge_test forms_schema_import forms_field_array forms_session)
    add_executable(${forms_bridge_test}_tests ${forms_bridge_test}_tests.cpp)
    target_link_libraries(${forms_bridge_test}_tests PRIVATE tessera_forms)
    add_test(NAME ${forms_bridge_test} COMMAND ${forms_bridge_test}_tests)
endforeach()

add_executable(input_pipeline_tests
    input_pipeline_tests.cpp)

target_link_libraries(input_pipeline_tests PRIVATE tessera_input_pump)

add_test(NAME input_pipeline COMMAND input_pipeline_tests)

# Issue #1183: the pump reports fired accelerators and runs the owner's post-dispatch hook.
add_executable(input_pump_behavior_tests
    input_pump_behavior_tests.cpp)

target_link_libraries(input_pump_behavior_tests PRIVATE tessera_input_pump)

add_test(NAME input_pump_behavior COMMAND input_pump_behavior_tests)

add_executable(input_hover_tests
    input_hover_tests.cpp)

target_link_libraries(input_hover_tests PRIVATE tessera_scene)

add_test(NAME input_hover COMMAND input_hover_tests)

add_executable(input_text_tests
    input_text_tests.cpp)

target_link_libraries(input_text_tests PRIVATE tessera_scene)

add_test(NAME input_text COMMAND input_text_tests)

add_executable(input_accelerator_tests
    input_accelerator_tests.cpp)

target_link_libraries(input_accelerator_tests PRIVATE tessera_scene)

add_test(NAME input_accelerator COMMAND input_accelerator_tests)

add_executable(key_binding_matches_tests
    key_binding_matches_tests.cpp)

target_link_libraries(key_binding_matches_tests PRIVATE tessera_scene)

add_test(NAME key_binding_matches COMMAND key_binding_matches_tests)

add_executable(scroll_tests
    scroll_tests.cpp)

target_link_libraries(scroll_tests PRIVATE tessera_scene tessera_paint tessera_layout)

add_test(NAME scroll_core COMMAND scroll_tests)

add_executable(scroll_pan_tests
    scroll_pan_tests.cpp)

target_link_libraries(scroll_pan_tests PRIVATE tessera_input_pump)

add_test(NAME scroll_pan COMMAND scroll_pan_tests)

add_executable(touch_action_tests
    touch_action_tests.cpp)

target_link_libraries(touch_action_tests PRIVATE tessera_input_pump tessera_style)

add_test(NAME touch_action COMMAND touch_action_tests)

add_executable(scroll_focus_tests
    scroll_focus_tests.cpp)

target_link_libraries(scroll_focus_tests PRIVATE tessera_scene)

add_test(NAME scroll_focus COMMAND scroll_focus_tests)

add_executable(scroll_insets_tests
    scroll_insets_tests.cpp)

target_link_libraries(scroll_insets_tests PRIVATE tessera_scene tessera_paint)

add_test(NAME scroll_insets COMMAND scroll_insets_tests)

add_executable(a11y_tree_tests
    a11y_tree_tests.cpp
    a11y_semantics_tests.cpp)

target_link_libraries(a11y_tree_tests PRIVATE tessera_accessibility)

add_test(NAME a11y_tree COMMAND a11y_tree_tests)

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
add_executable(a11y_live_tests
    a11y_live_tests.cpp)

target_link_libraries(a11y_live_tests PRIVATE tessera_accessibility)

add_test(NAME a11y_live COMMAND a11y_live_tests)

add_executable(aria_modal_tests
    aria_modal_tests.cpp)

target_link_libraries(aria_modal_tests PRIVATE tessera_accessibility)

target_compile_features(aria_modal_tests PRIVATE cxx_std_23)

add_test(NAME aria_modal COMMAND aria_modal_tests)

add_executable(schema_tests
    schema_tests.cpp)

target_link_libraries(schema_tests PRIVATE tessera_schema)

add_test(NAME schema_table COMMAND schema_tests)

add_executable(schema_types_tests
    schema_types_tests.cpp)

target_link_libraries(schema_types_tests PRIVATE tessera_schema)

add_test(NAME schema_types COMMAND schema_types_tests)

# The project-file policy the MCP server and the Wasm module share (designer-studio-v1.md section 7).
add_executable(schema_project_files_tests
    schema_project_files_tests.cpp)

target_link_libraries(schema_project_files_tests PRIVATE tessera_schema)

add_test(NAME schema_project_files COMMAND schema_project_files_tests)

add_executable(schema_layering_tests
    schema_layering_tests.cpp)

target_link_libraries(schema_layering_tests PRIVATE tessera_schema)

target_compile_definitions(schema_layering_tests PRIVATE
    TESSERA_SCHEMA_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/schema")

add_test(NAME schema_layering COMMAND schema_layering_tests)

add_executable(schema_alias_status_tests
    schema_alias_status_tests.cpp)

target_link_libraries(schema_alias_status_tests PRIVATE tessera_schema)

target_compile_definitions(schema_alias_status_tests PRIVATE
    TESSERA_ALIASES_DOC="${PROJECT_SOURCE_DIR}/docs/specs/jsx-intrinsics-v1/html-aliases.md")

add_test(NAME schema_alias_status COMMAND schema_alias_status_tests)

add_executable(schema_golden_tests
    schema_golden_tests.cpp)

target_link_libraries(schema_golden_tests PRIVATE tessera_schema_dump_core)

target_compile_definitions(schema_golden_tests PRIVATE
    TESSERA_SCHEMA_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/schema")

add_test(NAME schema_golden COMMAND schema_golden_tests)

add_executable(gesture_arena_tests
    gesture_arena_tests.cpp)

target_link_libraries(gesture_arena_tests PRIVATE tessera_input)

add_test(NAME gesture_arena COMMAND gesture_arena_tests)

add_executable(gesture_recognizer_tests
    gesture_recognizer_tests.cpp)

target_link_libraries(gesture_recognizer_tests PRIVATE tessera_input)

add_test(NAME gesture_recognizers COMMAND gesture_recognizer_tests)

add_executable(gesture_pipeline_tests
    gesture_pipeline_tests.cpp)

target_link_libraries(gesture_pipeline_tests PRIVATE tessera_input_pump)

add_test(NAME gesture_pipeline COMMAND gesture_pipeline_tests)

# Headless generated-UI integration demo (task-56). The canonical target definition lives in
# tests/integration/CMakeLists.txt; this include is the build fallback until the root CMakeLists
# (Lead-owned) adds tests/integration. Both paths are guarded to stay idempotent.
include(${PROJECT_SOURCE_DIR}/tests/integration/CMakeLists.txt)

add_executable(image_diff_tests
    image_diff_tests.cpp)

target_link_libraries(image_diff_tests PRIVATE tessera_golden)

add_test(NAME image_diff COMMAND image_diff_tests)

add_executable(layout_scheduler_tests
    layout_scheduler_tests.cpp)

target_link_libraries(layout_scheduler_tests PRIVATE tessera_layout)

add_test(NAME layout_scheduler COMMAND layout_scheduler_tests)

add_executable(layout_signature_tests
    layout_signature_tests.cpp)

target_link_libraries(layout_signature_tests PRIVATE tessera_layout)

add_test(NAME layout_signature COMMAND layout_signature_tests)

# Yoga's cached "no absolute descendant" must drop on every edit that could add one (third_party
# patch, docs/design/performance-findings.md 3.4b).
add_executable(layout_absolute_cache_tests
    layout_absolute_cache_tests.cpp)

target_link_libraries(layout_absolute_cache_tests PRIVATE tessera_layout)

add_test(NAME layout_absolute_cache COMMAND layout_absolute_cache_tests)

add_executable(layout_block_fill_tests
    layout_block_fill_tests.cpp)

target_link_libraries(layout_block_fill_tests PRIVATE tessera_layout)

add_test(NAME layout_block_fill COMMAND layout_block_fill_tests)

add_executable(paint_wrap_policy_tests
    paint_wrap_policy_tests.cpp)

target_link_libraries(paint_wrap_policy_tests PRIVATE tessera_scene)

add_test(NAME paint_wrap_policy COMMAND paint_wrap_policy_tests)

add_executable(swapchain_tests
    swapchain_tests.cpp)

target_link_libraries(swapchain_tests PRIVATE tessera_rhi_null)

add_test(NAME swapchain COMMAND swapchain_tests)

# The shared retire rule (ADR-053 decision 2): backend-independent, so it runs on every platform
# with a fake completion source and needs no GPU.
add_executable(retire_queue_tests
    retire_queue_tests.cpp)

target_link_libraries(retire_queue_tests PRIVATE tessera_rhi_shared)

add_test(NAME retire_queue COMMAND retire_queue_tests)

# The RHI -> Metal mapping tables (ADR-053). API-free, so they run on every host; the device half
# is Apple-only and gated in src/rendering/backend/metal/CMakeLists.txt.
add_executable(metal_mapping_tests
    metal_mapping_tests.cpp)

target_link_libraries(metal_mapping_tests PRIVATE tessera_metal_mapping)

add_test(NAME metal_mapping COMMAND metal_mapping_tests)

# The MSL shader table (ADR-053 decision 2). API-free; the table is populated only when the build
# embedded cross-compiled MSL, and both states are covered.
add_executable(metal_shader_registry_tests
    metal_shader_registry_tests.cpp)

target_link_libraries(metal_shader_registry_tests PRIVATE tessera_metal_mapping)

add_test(NAME metal_shader_registry COMMAND metal_shader_registry_tests)

add_executable(frame_wait_tests
    frame_wait_tests.cpp)

target_link_libraries(frame_wait_tests PRIVATE tessera_runtime)

add_test(NAME frame_wait COMMAND frame_wait_tests)

add_executable(io_executor_tests
    io_executor_tests.cpp)

target_link_libraries(io_executor_tests PRIVATE tessera_runtime)

add_test(NAME io_executor COMMAND io_executor_tests)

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
if (TARGET library_topnav_runtime_tests AND TARGET tessera_testing)
    target_link_libraries(library_topnav_runtime_tests PRIVATE tessera_testing)
endif ()

# App-level test support (issue #454): the `tessera_testing` kit's own contract and its acceptance
# tests. Own directory for the same reason as the others: one `add_subdirectory` here keeps this file
# the single index while the slice owns its own registrations.
add_subdirectory(testing)
add_subdirectory(forms_rhf)
add_subdirectory(dom_tsx)
# Build-time names and style tables from TSX (ADR-120): generated component under TestApp.
add_subdirectory(static_style)

# ICU-backed text tests exist only when the reduced-data option is on (CI keeps it off).
if (TESSERA_ICU_REDUCED_DATA)
    add_subdirectory(icu)
endif()

add_executable(css_module_isolation_tests
    css_module_isolation_tests.cpp)

target_link_libraries(css_module_isolation_tests PRIVATE tessera_css_module tessera_style)

add_test(NAME css_module_isolation COMMAND css_module_isolation_tests)

add_executable(container_query_tests
    container_query_tests.cpp)

target_link_libraries(container_query_tests PRIVATE tessera_style)

add_test(NAME container_query COMMAND container_query_tests)

# Container-query length units (`cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax`): the parser through the
# layout engine, the style sheet's "uses container units" gate, and the settle tracker's
# resize invalidation.
add_executable(container_units_tests
    container_units_tests.cpp)

target_link_libraries(container_units_tests PRIVATE tessera_layout tessera_style tessera_scene)

add_test(NAME container_units COMMAND container_units_tests)

add_executable(container_query_settle_tests
    container_query_settle_tests.cpp)

target_link_libraries(container_query_settle_tests PRIVATE tessera_layout)

add_test(NAME container_query_settle COMMAND container_query_settle_tests)

add_executable(tofu_placeholder_tests
    tofu_placeholder_tests.cpp)

target_link_libraries(tofu_placeholder_tests PRIVATE tessera_text)

add_test(NAME tofu_placeholder COMMAND tofu_placeholder_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/EmptyNotdef.ttf")

# IR expression and action evaluator (docs/specs/ir-v1.md sections 4.1 and 4.2).
add_executable(ir_eval_tests
    ir_eval_tests.cpp)

target_link_libraries(ir_eval_tests PRIVATE tessera_ir_eval)

add_test(NAME ir_eval COMMAND ir_eval_tests)

# ADR-100: the string predicates of the evaluator. Split out of ir_eval_tests.cpp (source-size limit).
add_executable(ir_eval_string_tests
    ir_eval_string_tests.cpp)

target_link_libraries(ir_eval_string_tests PRIVATE tessera_ir_eval tessera_scene)

add_test(NAME ir_eval_string COMMAND ir_eval_string_tests)

# Issue #1610, ADR-134: the evaluator's `listIndex` (range, path, lazy fallback, scope changes).
add_executable(ir_eval_list_index_tests ir_eval_list_index_tests.cpp)
target_link_libraries(ir_eval_list_index_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_list_index COMMAND ir_eval_list_index_tests)

# Issue #1625: the `list.sort()` forms. Split out of ir_eval_tests.cpp (source-size limit).
add_executable(ir_eval_list_sort_tests
    ir_eval_list_sort_tests.cpp)

target_link_libraries(ir_eval_list_sort_tests PRIVATE tessera_ir_eval)

add_test(NAME ir_eval_list_sort COMMAND ir_eval_list_sort_tests)

# Issue #1533: the evaluator's value `list.map`/`list.reduce` (empty forms, chaining, budget).
add_executable(ir_eval_list_map_reduce_tests ir_eval_list_map_reduce_tests.cpp)
target_link_libraries(ir_eval_list_map_reduce_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_list_map_reduce COMMAND ir_eval_list_map_reduce_tests)

# Issue #1533 slice C: the evaluator's loop jumps and early return (break/continue/return,
# nesting, budget charges, copy-on-success refusal).
add_executable(ir_eval_handler_control_tests ir_eval_handler_control_tests.cpp)
target_link_libraries(ir_eval_handler_control_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_handler_control COMMAND ir_eval_handler_control_tests)

# Issue #1533 slice D: the folded block-memo conditional in the evaluator (branch selection,
# guard chains, budget steps of a folded memo read).
add_executable(ir_eval_block_memo_tests ir_eval_block_memo_tests.cpp)
target_link_libraries(ir_eval_block_memo_tests PRIVATE tessera_ir_eval)
add_test(NAME ir_eval_block_memo COMMAND ir_eval_block_memo_tests)

# ADR-051 slice 5: record values in the evaluator. Split out of ir_eval_tests.cpp when that file
# crossed the 500-line hard limit.
add_executable(ir_eval_record_tests
    ir_eval_record_tests.cpp)

target_link_libraries(ir_eval_record_tests PRIVATE tessera_ir_eval)

add_test(NAME ir_eval_record COMMAND ir_eval_record_tests)

# #1069: a scalar callback call hands its evaluated argument to the payload sink.
add_executable(ir_eval_prop_payload_tests
    ir_eval_prop_payload_tests.cpp)

target_link_libraries(ir_eval_prop_payload_tests PRIVATE tessera_ir_eval)

add_test(NAME ir_eval_prop_payload COMMAND ir_eval_prop_payload_tests)

# Issue #1728: an event callback call hands its whole payload record to the payload sink.
add_executable(ir_eval_prop_event_tests
    ir_eval_prop_event_tests.cpp)

target_link_libraries(ir_eval_prop_event_tests PRIVATE tessera_ir_eval)

add_test(NAME ir_eval_prop_event COMMAND ir_eval_prop_event_tests)

# ADR-067 spike #661: the pending-UI model on its own (Suspense fallback/restore/keep-on-refresh,
# the transition mark's isPending, the stale-epoch drop). Header-only, so it links nothing.
add_executable(pending_model_tests
    pending_model_tests.cpp)

target_include_directories(pending_model_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

add_test(NAME pending_model COMMAND pending_model_tests)

# #656: the ResourceView seam a Suspense boundary reads, over the fake resource and the data store.
add_executable(pending_resource_tests
    pending_resource_tests.cpp)

target_link_libraries(pending_resource_tests PRIVATE tessera_runtime)

add_test(NAME pending_resource COMMAND pending_resource_tests)

# StateCell helpers behind generated snapshot_state() (issue #7).
add_executable(state_snapshot_tests
    state_snapshot_tests.cpp)

target_include_directories(state_snapshot_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

add_test(NAME state_snapshot COMMAND state_snapshot_tests)

# Numeric identity assignment for the IR (docs/specs/automation-ids-v1.md sections 2-3).
add_executable(ir_ids_tests
    ir_ids_tests.cpp)

target_link_libraries(ir_ids_tests PRIVATE tessera_ir_ids)

add_test(NAME ir_ids COMMAND ir_ids_tests)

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

add_executable(animation_event_tests
    animation_event_tests.cpp)

target_link_libraries(animation_event_tests PRIVATE tessera_animation)

add_test(NAME animation_event COMMAND animation_event_tests)

# ADR-120 slice 3: symbol overloads of the by-name controls, symbols and ids in events, and the queue
# policy (a terminal event is never dropped). Replaces operator new to prove the controls allocate
# nothing.
add_executable(animation_symbol_tests
    animation_symbol_tests.cpp)
target_link_libraries(animation_symbol_tests PRIVATE tessera_animation)
add_test(NAME animation_symbol COMMAND animation_symbol_tests)

add_executable(animation_lifecycle_tests
    animation_lifecycle_tests.cpp)

target_link_libraries(animation_lifecycle_tests PRIVATE tessera_animation)

add_test(NAME animation_lifecycle COMMAND animation_lifecycle_tests)

add_executable(animation_scene_events_tests
    animation_scene_events_tests.cpp)

target_link_libraries(animation_scene_events_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME animation_scene_events COMMAND animation_scene_events_tests)

add_executable(frame_pipeline_spring_tests
    frame_pipeline_spring_tests.cpp)

target_link_libraries(frame_pipeline_spring_tests PRIVATE tessera_frame tessera_runtime)

add_test(NAME frame_pipeline_spring COMMAND frame_pipeline_spring_tests)

# TickHost integration (ADR-135): the pipeline advances registered content hosts, pushes reduced
# motion ahead of them, and wakes the loop while a host still owes a frame.
add_executable(frame_pipeline_tick_host_tests
    frame_pipeline_tick_host_tests.cpp)

target_link_libraries(frame_pipeline_tick_host_tests PRIVATE
    tessera_frame tessera_runtime tessera_motion_figure_host)

add_test(NAME frame_pipeline_tick_host COMMAND frame_pipeline_tick_host_tests)

add_executable(webgpu_mapping_tests
    webgpu_mapping_tests.cpp)

target_link_libraries(webgpu_mapping_tests PRIVATE tessera_webgpu_mapping)

add_test(NAME webgpu_mapping COMMAND webgpu_mapping_tests)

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
add_executable(render_target_extent_tests
    render_target_extent_tests.cpp)

target_link_libraries(render_target_extent_tests PRIVATE tessera_scale)

add_test(NAME render_target_extent COMMAND render_target_extent_tests)

# --- Inline spans in Text (issue #229) ---------------------------------------------------------
add_executable(lowering_document_tag_tests
    lowering_document_tag_tests.cpp)
target_link_libraries(lowering_document_tag_tests PRIVATE tessera_lowering)
add_test(NAME lowering_document_tag COMMAND lowering_document_tag_tests)

add_executable(lowering_inline_span_tests
    lowering_inline_span_tests.cpp)
target_link_libraries(lowering_inline_span_tests PRIVATE tessera_lowering)
add_test(NAME lowering_inline_span COMMAND lowering_inline_span_tests)

add_executable(lowering_inline_group_tests
    lowering_inline_group_tests.cpp)
target_link_libraries(lowering_inline_group_tests PRIVATE tessera_lowering)
add_test(NAME lowering_inline_group COMMAND lowering_inline_group_tests)

# `a href` and `label htmlFor` (issue #542).
add_executable(lowering_links_labels_tests
    lowering_links_labels_tests.cpp)
target_link_libraries(lowering_links_labels_tests PRIVATE tessera_lowering)
add_test(NAME lowering_links_labels COMMAND lowering_links_labels_tests)

add_executable(ir_inline_span_tests
    ir_inline_span_tests.cpp
    ir_samples.cpp)
target_link_libraries(ir_inline_span_tests PRIVATE tessera_ir)
add_test(NAME ir_inline_span COMMAND ir_inline_span_tests)

add_executable(paint_text_span_tests
    paint_text_span_tests.cpp)
target_link_libraries(paint_text_span_tests PRIVATE tessera_paint tessera_scene)
add_test(NAME paint_text_span COMMAND paint_text_span_tests)

add_executable(list_style_tests
    list_style_tests.cpp)
target_link_libraries(list_style_tests PRIVATE tessera_paint tessera_scene tessera_style tessera_animation)
add_test(NAME list_style COMMAND list_style_tests)

add_executable(list_style_marker_tests
    list_style_marker_tests.cpp)
target_link_libraries(list_style_marker_tests PRIVATE tessera_paint tessera_scene tessera_style)
add_test(NAME list_style_marker COMMAND list_style_marker_tests)

add_executable(counters_tests counters_tests.cpp)
target_link_libraries(counters_tests PRIVATE tessera_scene tessera_style)
add_test(NAME counters COMMAND counters_tests)

add_executable(list_style_image_tests list_style_image_tests.cpp)
target_link_libraries(list_style_image_tests PRIVATE tessera_paint tessera_scene tessera_style tessera_text)
add_test(NAME list_style_image COMMAND list_style_image_tests)

add_executable(list_style_inside_tests list_style_inside_tests.cpp)
target_link_libraries(list_style_inside_tests PRIVATE tessera_paint tessera_scene tessera_style tessera_text)
add_test(NAME list_style_inside COMMAND list_style_inside_tests)

add_executable(a11y_span_tests
    a11y_span_tests.cpp)
target_link_libraries(a11y_span_tests PRIVATE tessera_accessibility)
add_test(NAME a11y_span COMMAND a11y_span_tests)

add_executable(a11y_table_tests
    a11y_table_tests.cpp)
target_link_libraries(a11y_table_tests PRIVATE tessera_accessibility)
add_test(NAME a11y_table COMMAND a11y_table_tests)

add_executable(a11y_table_grid_tests
    a11y_table_grid_tests.cpp)
target_link_libraries(a11y_table_grid_tests PRIVATE tessera_accessibility)
add_test(NAME a11y_table_grid COMMAND a11y_table_grid_tests)

add_executable(codegen_span_tests
    codegen_span_tests.cpp)
target_link_libraries(codegen_span_tests PRIVATE tessera_codegen)
add_test(NAME codegen_span COMMAND codegen_span_tests)

# Issue #286: a callback prop forwarded to an event (`onClick={onPress}`) lowers to a `callProp`
# action, validates, and generates a guarded call of the prop's std::function.
add_executable(lowering_callback_forward_tests
    lowering_callback_forward_tests.cpp)
target_link_libraries(lowering_callback_forward_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(lowering_callback_forward_tests PRIVATE
    TESSERA_CODEGEN_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/codegen")
add_test(NAME lowering_callback_forward COMMAND lowering_callback_forward_tests)

# Issue #1069: a callback prop that carries one scalar (`(value: int) => void`).
add_executable(lowering_list_callback_tests
    lowering_list_callback_tests.cpp)
target_link_libraries(lowering_list_callback_tests PRIVATE tessera_lowering tessera_ir_ids)
add_test(NAME lowering_list_callback COMMAND lowering_list_callback_tests)

add_executable(lowering_scalar_callback_tests
    lowering_scalar_callback_tests.cpp)
target_link_libraries(lowering_scalar_callback_tests PRIVATE tessera_lowering)
add_test(NAME lowering_scalar_callback COMMAND lowering_scalar_callback_tests)

# Issue #1728: a callback prop that carries one event payload record (`(e: PointerEvent) => void`).
add_executable(lowering_event_callback_tests
    lowering_event_callback_tests.cpp)
target_link_libraries(lowering_event_callback_tests PRIVATE tessera_lowering)
add_test(NAME lowering_event_callback COMMAND lowering_event_callback_tests)

# Issue #291: an imported component shadows an intrinsic element of the same name.
add_executable(lowering_import_shadow_tests
    lowering_import_shadow_tests.cpp)
target_link_libraries(lowering_import_shadow_tests PRIVATE tessera_lowering)
add_test(NAME lowering_import_shadow COMMAND lowering_import_shadow_tests)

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
add_executable(ir_ids_slot_tests
    ir_ids_slot_tests.cpp)
target_link_libraries(ir_ids_slot_tests PRIVATE tessera_lowering tessera_ir_ids)
add_test(NAME ir_ids_slot COMMAND ir_ids_slot_tests)

# Issue #239: the Button stylesheet compiles cleanly and reads only tokens every Instrument theme
# defines.
add_executable(library_button_style_tests
    library_button_style_tests.cpp)
target_link_libraries(library_button_style_tests PRIVATE tessera_style)
target_compile_definitions(library_button_style_tests PRIVATE
    TESSERA_BUTTON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/button.css"
    TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")
add_test(NAME library_button_style COMMAND library_button_style_tests)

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
target_link_libraries(host_behavior_binding_tests PRIVATE tessera_scene tessera_layout)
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

# Issue #240: the Switch, Checkbox and Radio stylesheets compile, read only theme tokens and name no
# color literal.
add_executable(library_controls_style_tests
    library_controls_style_tests.cpp)
target_link_libraries(library_controls_style_tests PRIVATE tessera_style)
target_compile_definitions(library_controls_style_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_INSTRUMENT_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")
add_test(NAME library_controls_style COMMAND library_controls_style_tests)

# `accent-color`: the cascade publishes the engine-owned `--tessera-accent-color` signal (auto
# absent, currentColor resolved per element), the library's control parts read it with the theme
# `--accent` fallback, and a paint sink observes the changed fill.
add_executable(accent_color_tests
    accent_color_tests.cpp)
target_link_libraries(accent_color_tests PRIVATE
    tessera_paint
    tessera_style)
target_compile_definitions(accent_color_tests PRIVATE
    TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME accent_color COMMAND accent_color_tests)

# Issue #530: the Icon stylesheet compiles, names no color, and flips only a directional icon.
add_executable(library_icon_style_tests
    library_icon_style_tests.cpp)
target_link_libraries(library_icon_style_tests PRIVATE tessera_style)
target_compile_definitions(library_icon_style_tests PRIVATE
    TESSERA_ICON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/icon.css")
add_test(NAME library_icon_style COMMAND library_icon_style_tests)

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
add_executable(app_safe_area_tests
    app_safe_area_tests.cpp)

target_link_libraries(app_safe_area_tests PRIVATE tessera_app tessera_runtime)

add_test(NAME app_safe_area COMMAND app_safe_area_tests)

# Issue #302: overlay layers, handles, hit order, modal scrim/focus/semantics through a real AppHost.
add_executable(overlay_host_tests
    overlay_host_tests.cpp)

target_link_libraries(overlay_host_tests PRIVATE tessera_app tessera_runtime tessera_accessibility)

add_test(NAME overlay_host COMMAND overlay_host_tests)

# Issue #302 slice 2: placement math, anchored placement, dismissal and the input hook.
add_executable(overlay_placement_tests
    overlay_placement_tests.cpp)

target_link_libraries(overlay_placement_tests PRIVATE tessera_scene)

add_test(NAME overlay_placement COMMAND overlay_placement_tests)

add_executable(overlay_dismiss_tests
    overlay_dismiss_tests.cpp)

target_link_libraries(overlay_dismiss_tests PRIVATE tessera_app tessera_runtime tessera_accessibility
    tessera_input_pump)

add_test(NAME overlay_dismiss COMMAND overlay_dismiss_tests)

# Issues #1048 and #1059: the engine side of a declarative `<Overlay open anchor>`.
add_executable(overlay_binding_tests
    overlay_binding_tests.cpp)

target_link_libraries(overlay_binding_tests PRIVATE tessera_app tessera_runtime tessera_accessibility)

add_test(NAME overlay_binding COMMAND overlay_binding_tests)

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

# Border widths snap to whole device pixels at paint time (display-aware-rendering.md S3).
add_executable(paint_border_snap_tests
    paint_border_snap_tests.cpp)

target_link_libraries(paint_border_snap_tests PRIVATE tessera_paint)

add_test(NAME paint_border_snap COMMAND paint_border_snap_tests)

# CSS `text-decoration` and `vertical-align` (docs/design/text-decoration.md): value grammar,
# registry/shorthand/@supports, the computed-value mapping, and the painted rules and baseline shift.
add_executable(container_shorthand_tests
    container_shorthand_tests.cpp)
target_link_libraries(container_shorthand_tests PRIVATE tessera_style)
add_test(NAME container_shorthand COMMAND container_shorthand_tests)

add_executable(text_decoration_tests
    text_decoration_tests.cpp)
target_link_libraries(text_decoration_tests PRIVATE tessera_paint tessera_text tessera_style)
add_test(NAME text_decoration COMMAND text_decoration_tests)

# The dense per-generation style memo (issue #735, slice G): reference stability across resolves,
# `keep_entries`, the restyle digest record, the outside-the-tree answer and the container-source
# bypass. Registered here, appended, so no existing entry moves.
add_executable(scene_style_memo_tests
    scene_style_memo_tests.cpp)
target_link_libraries(scene_style_memo_tests PRIVATE tessera_style)
add_test(NAME scene_style_memo COMMAND scene_style_memo_tests)

# The symbol table of ADR-086 (slice 1): idempotent interning, dense stable ids, find without
# interning, and name stability under growth. Appended, so no existing entry moves.
add_executable(symbol_table_tests
    symbol_table_tests.cpp)
target_link_libraries(symbol_table_tests PRIVATE tessera_style)
add_test(NAME symbol_table COMMAND symbol_table_tests)

# Selector matching on symbols (ADR-086 slice 3): the symbol matcher and the indexed match agree with
# a plain string comparison over a grid of views and selectors, including a spilled class list.
add_executable(symbol_match_tests
    symbol_match_tests.cpp)
target_link_libraries(symbol_match_tests PRIVATE tessera_style)
add_test(NAME symbol_match COMMAND symbol_match_tests)

# Build-time names (ADR-120 slice 1): the constexpr symbol and class-list tables a generated module
# installs, the agreement of a constant with the string path, and the zero-allocation proof.
add_executable(static_names_tests
    static_names_tests.cpp)
target_link_libraries(static_names_tests PRIVATE tessera_scene)
add_test(NAME static_names COMMAND static_names_tests)

add_executable(static_names_hash_pin_tests
    static_names_hash_pin_tests.cpp)
target_link_libraries(static_names_hash_pin_tests PRIVATE tessera_scene tessera_codegen)
target_include_directories(static_names_hash_pin_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/compiler/codegen/src)
add_test(NAME static_names_hash_pin COMMAND static_names_hash_pin_tests)

add_executable(static_names_allocation
    static_names_allocation.cpp)
target_link_libraries(static_names_allocation PRIVATE tessera_scene)
add_test(NAME static_names_allocation COMMAND static_names_allocation)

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
add_executable(services_manifest_tests
    services_manifest_tests.cpp)

target_link_libraries(services_manifest_tests PRIVATE tessera_services_manifest)

add_test(NAME services_manifest COMMAND services_manifest_tests)

add_executable(services_typings_tests
    services_typings_tests.cpp)

target_link_libraries(services_typings_tests PRIVATE tessera_services_manifest)

add_test(NAME services_typings COMMAND services_typings_tests)

# The add-on fields of `tessera-package.json` (ADR-082 slice 1, docs/specs/add-on-manifest-v1.md): the
# parser alone, linked from the driver sources it covers.
add_executable(add_on_manifest_tests
    add_on_manifest_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp)

target_include_directories(add_on_manifest_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(add_on_manifest_tests PRIVATE tessera_harness)

add_test(NAME add_on_manifest COMMAND add_on_manifest_tests)

# The elements manifest reader and `elements.d.ts` (ADR-082 slice 3).
add_executable(elements_manifest_tests
    elements_manifest_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/elements_manifest.cpp)

target_include_directories(elements_manifest_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(elements_manifest_tests PRIVATE tessera_harness)

add_test(NAME elements_manifest COMMAND elements_manifest_tests)
# Capability vocabulary and acceptance for add-ons (ADR-082 slice 6): the pure checker.
add_executable(add_on_capabilities_tests
    add_on_capabilities_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_capabilities.cpp)

target_include_directories(add_on_capabilities_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
    ${PROJECT_SOURCE_DIR}/src/compiler/analyzer/include)
target_link_libraries(add_on_capabilities_tests PRIVATE tessera_harness)

add_test(NAME add_on_capabilities COMMAND add_on_capabilities_tests)

# `useService<T>()` from TSX (ADR-050 section 3.1, docs/specs/services-manifest-v1.md, issue #177):
# the rules, the lowering and the evaluator half.
add_executable(services_frontend_tests
    services_frontend_tests.cpp)

target_link_libraries(services_frontend_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME services_frontend COMMAND services_frontend_tests)

# Shim packages (ADR-058 class B; issues #549 and #550): the coverage-table diagnostics and the
# `useNavigate` lowering to the built-in router service.
add_executable(shim_router_tests
    shim_router_tests.cpp)

target_link_libraries(shim_router_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_router COMMAND shim_router_tests)

# Nested routes, `Outlet` and `useParams` of the react-router shim (issue #1118).
add_executable(shim_router_nested_tests
    shim_router_nested_tests.cpp)

target_link_libraries(shim_router_nested_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_router_nested COMMAND shim_router_nested_tests)

# Cross-file `useOutletContext<T>` (issue #1187 item 1): split from shim_router_nested at the
# source-size gate.
add_executable(shim_router_crossfile_tests
    shim_router_crossfile_tests.cpp)

target_link_libraries(shim_router_crossfile_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_router_crossfile COMMAND shim_router_crossfile_tests)

# `useBlocker`, `useSearchParams` and `<Navigate>` of the react-router shim (ADR-105, issues #1528, #1529).
add_executable(shim_router_guards_tests
    shim_router_guards_tests.cpp)

target_link_libraries(shim_router_guards_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_router_guards COMMAND shim_router_guards_tests)

# `useTimeout`, `useInterval` and `useDebouncedValue` sugar over the timer effects (ADR-104, issue #1526).
add_executable(shim_timer_sugar_tests
    shim_timer_sugar_tests.cpp)

target_link_libraries(shim_timer_sugar_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_timer_sugar COMMAND shim_timer_sugar_tests)

# Issue #1524: an async effect that awaits a typed service call (an `async` manifest method) inside
# try/catch/finally, compiled into `Loader.g.hpp`/`Bare.g.hpp` by the emitter of the codegen directory
# and driven over a TestApp, an AsyncEffectHost and a fake Catalog.
if (TARGET codegen_async_service_tsx_emit)
    set(_tessera_async_service_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_async_service_tsx)
    add_custom_command(
        OUTPUT ${_tessera_async_service_tsx_dir}/Loader.g.hpp
            ${_tessera_async_service_tsx_dir}/Bare.g.hpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_async_service_tsx_dir}
        COMMAND codegen_async_service_tsx_emit ${_tessera_async_service_tsx_dir}
        DEPENDS codegen_async_service_tsx_emit
        VERBATIM)
    add_executable(codegen_async_service_tsx_runtime_tests
        codegen_async_service_tsx_runtime_tests.cpp
        ${_tessera_async_service_tsx_dir}/Loader.g.hpp
        ${_tessera_async_service_tsx_dir}/Bare.g.hpp)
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
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_async_chain_tsx_dir}
        COMMAND codegen_async_chain_tsx_emit ${_tessera_async_chain_tsx_dir}
        DEPENDS codegen_async_chain_tsx_emit
        VERBATIM)
    add_executable(codegen_async_chain_tsx_runtime_tests
        codegen_async_chain_tsx_runtime_tests.cpp
        ${_tessera_async_chain_tsx_dir}/Reader.g.hpp
        ${_tessera_async_chain_tsx_dir}/Saver.g.hpp
        ${_tessera_async_chain_tsx_dir}/Runner.g.hpp)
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
add_executable(shim_query_tests
    shim_query_tests.cpp)

target_link_libraries(shim_query_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_query COMMAND shim_query_tests)

# The react-hook-form / zod shim (ADR-107 follow-up, forms-and-validation-v1.md section 10.4).
add_executable(shim_forms_tests
    shim_forms_tests.cpp)

target_link_libraries(shim_forms_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME shim_forms COMMAND shim_forms_tests)

# The react-hook-form codemod: the shim's edit log applied to the source (same decisions, same IR).
add_executable(forms_codemod_tests
    forms_codemod_tests.cpp)

target_link_libraries(forms_codemod_tests PRIVATE tessera_lowering tessera_ir_eval)

add_test(NAME forms_codemod COMMAND forms_codemod_tests)

# The zustand `create` shim, front-end half (issue #1045, docs/design/store-i18n-shims.md).
add_executable(shim_store_tests
    shim_store_tests.cpp)

target_link_libraries(shim_store_tests PRIVATE tessera_lowering tessera_ir_eval tessera_codegen)

add_test(NAME shim_store COMMAND shim_store_tests)

# A store used from another file and an aliased `create` (issues #1113, #1115).
add_executable(shim_store_import_tests
    shim_store_import_tests.cpp)

target_link_libraries(shim_store_import_tests PRIVATE tessera_lowering tessera_ir_eval tessera_codegen)

add_test(NAME shim_store_import COMMAND shim_store_import_tests)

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

# Generic layer promotion policy and its paint-pass path (issue #967).
add_executable(paint_layer_promotion_tests
    paint_layer_promotion_tests.cpp)
target_link_libraries(paint_layer_promotion_tests PRIVATE tessera_paint tessera_style)
add_test(NAME paint_layer_promotion COMMAND paint_layer_promotion_tests)

add_executable(windowing_probe_tests
    windowing_probe_tests.cpp)

target_link_libraries(windowing_probe_tests PRIVATE tessera_scene)

add_test(NAME windowing_probe COMMAND windowing_probe_tests)

add_executable(lowering_windowing_tests
    lowering_windowing_tests.cpp)

target_link_libraries(lowering_windowing_tests PRIVATE tessera_lowering)

add_test(NAME lowering_windowing COMMAND lowering_windowing_tests)

add_executable(view_transition_tests
    view_transition_tests.cpp)

target_link_libraries(view_transition_tests PRIVATE tessera_animation tessera_runtime)

add_test(NAME view_transition COMMAND view_transition_tests)

add_executable(outline_paint_tests
    outline_paint_tests.cpp)
target_link_libraries(outline_paint_tests PRIVATE tessera_paint tessera_style tessera_scene)
add_test(NAME outline_paint COMMAND outline_paint_tests)

add_executable(ui_misc_style_tests
    ui_misc_style_tests.cpp)
target_link_libraries(ui_misc_style_tests PRIVATE tessera_style)
add_test(NAME ui_misc_style COMMAND ui_misc_style_tests)

# `mix-blend-mode` (Compositing 1 section 5): the keyword grammar shared by the validator,
# `@supports` and paint, plus the cascade through a compiled stylesheet.
add_executable(blend_style_tests
    blend_style_tests.cpp)
target_link_libraries(blend_style_tests PRIVATE tessera_style)
add_test(NAME blend_style COMMAND blend_style_tests)

add_executable(all_shorthand_tests
    all_shorthand_tests.cpp)
target_link_libraries(all_shorthand_tests PRIVATE tessera_style)
add_test(NAME all_shorthand COMMAND all_shorthand_tests)

add_executable(font_misc_style_tests
    font_misc_style_tests.cpp)
target_link_libraries(font_misc_style_tests PRIVATE tessera_style tessera_text)
add_test(NAME font_misc_style COMMAND font_misc_style_tests)

# The generated `<module>_locales.hpp` (issue #1234): `tessera.json` `i18n` becomes a
# `SupportedLocale` array (tag + direction) plus the default and fallback locale. In process, no
# subprocess: it runs the real `cli::run()` and inspects `Outcome::generated`, so it needs no
# `%TEMP%` write. The driver sources are compiled in, exactly as `codegen_diagnostics_json_tests`
# (src/compiler/codegen/CMakeLists.txt) lists them, because the CLI is not a linkable library.
add_executable(codegen_locales_emit_tests
    codegen_locales_emit_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_source_file.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_inputs.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_stylesheets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_text.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_assets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/css_import_resolver.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_images.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_locales.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_emit.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/style_coverage.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_developer.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/package_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_load.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_merge.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_resources.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_shaders.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_emit.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/elements_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_capabilities.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/emit_library_components.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/emit_library_components_expr.cpp)

target_include_directories(codegen_locales_emit_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)

target_link_libraries(codegen_locales_emit_tests PRIVATE
    tessera_codegen
    tessera_harness
    tessera_services_manifest
    tessera_ir_ids
    tessera_lowering
    tessera_css_module
    tessera_style
    tessera_image)

add_test(NAME codegen_locales_emit COMMAND codegen_locales_emit_tests)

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

# Image load outcome tracker (issue #1358): one onLoad/onError per resolved selection.
add_executable(image_load_tests
    image_load_tests.cpp)

target_link_libraries(image_load_tests PRIVATE tessera_paint)

add_test(NAME image_load COMMAND image_load_tests)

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
    project_hardening_tests.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_source_file.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_inputs.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_stylesheets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_text.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_assets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/css_import_resolver.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_images.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_locales.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_emit.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/style_coverage.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_developer.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/package_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_load.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_merge.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_resources.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_shaders.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_emit.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/elements_manifest.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/add_on_capabilities.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/emit_library_components.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/emit_library_components_expr.cpp)

target_include_directories(project_hardening_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)

target_link_libraries(project_hardening_tests PRIVATE
    tessera_codegen
    tessera_harness
    tessera_services_manifest
    tessera_ir_ids
    tessera_lowering
    tessera_css_module
    tessera_style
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
# ADR-064 tier 1 (docs/specs/components/{ChartSwatch,ChartErrorBar,ChartCandlestick}.md): the chart marks
# lower, get identity and validate; chart-marks.css styles their parts.
add_executable(library_dataviz_marks_tests library_dataviz_marks_tests.cpp)
target_link_libraries(library_dataviz_marks_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
target_compile_definitions(library_dataviz_marks_tests PRIVATE
    TESSERA_UI_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
add_test(NAME library_dataviz_marks COMMAND library_dataviz_marks_tests)
