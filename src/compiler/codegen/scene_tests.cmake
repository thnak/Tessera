# SPDX-License-Identifier: MIT

# The scene-preview tests (preview builder, session, canvas drivers). Included from
# CMakeLists.txt inside `if (TESSERA_BUILD_TESTS)`, so every variable and the
# tessera_codegen_test() helper defined there are visible here.

# The canvas path's native half (issue #167): prepared scene, recorded command stream, the report
# the page parses, and the tolerance policy the pixel gate uses. Registered here rather than in
# tests/unit/CMakeLists.txt so this lane does not edit the shared registry while other lanes work
# in it - the same pattern src/ui/paint and tests/gpu/backends already use.
#
# Two translation units make one ctest case: `scene_frame_tests.cpp` covers the frame path and
# `scene_frame_text_tests.cpp` covers text with a font (issue #387). They are split for the source
# size limit, share `scene_frame_test_support.hpp`, and are linked into one executable so the
# `scene_frame` case still proves the whole path in one run.
# The shipped font's absolute path: the text cases read the very bytes the page fetches, and ctest
# may run from any directory (the same reason `TESSERA_FONT_FIXTURE` is absolutized elsewhere).
tessera_codegen_test(scene_frame_tests
    TEST scene_frame
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_frame_tests.cpp
            ${PROJECT_SOURCE_DIR}/tests/unit/scene_frame_text_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_load.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${_tessera_preview_text_sources}
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_automation_scene tessera_css_module tessera_forms tessera_golden tessera_gpu tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi_null tessera_scene tessera_schema tessera_style
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit
    DEFS TESSERA_PREVIEW_FONT_PATH="${PROJECT_SOURCE_DIR}/designer/web/public/fonts/IBMPlexSans-Latin.ttf")

# The author stylesheet in the preview (issue #390): the built-in sheet replaced rather than
# layered, `:root` tokens through `var()`, inline `style`/`className` through the same cascade, the
# line/column diagnostics, and -- the reason this is a ctest case and not a manual check -- the
# depth-bound proof that hostile CSS (nested selectors, at-rules and `@supports` conditions, a 7 KB
# file of them) produces a diagnostic instead of a stack overflow. A stack overflow in Wasm aborts
# the module, so this must fail here, where a person sees it, not in a browser.
# Two translation units make one ctest case, split for the source size limit and sharing
# `scene_stylesheet_test_support.hpp` (the same pattern `scene_frame_tests` uses):
# `scene_stylesheet_tests.cpp` covers the sheet compiled as written and
# `scene_stylesheet_module_tests.cpp` covers the `*.module.css` that is scanned first (issue
# #463), so the `scene_stylesheet` case still proves the whole path in one run.
tessera_codegen_test(scene_stylesheet_tests
    TEST scene_stylesheet
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_stylesheet_tests.cpp
            ${PROJECT_SOURCE_DIR}/tests/unit/scene_stylesheet_module_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# A whole project through `evaluate_project` (the studio's project preview): the entry's component,
# only the files and stylesheets the entry reaches, import-graph sheet order, and an error that
# names a file instead of a default one.
tessera_codegen_test(scene_project_tests
    TEST scene_project
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_project_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_evaluate.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_messages.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
    LIBS tessera_message_format tessera_harness tessera_ir_eval tessera_ir_ids tessera_lowering
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# A rejected source is loud (owner decision on bare `number`): the preview CLIs print each
# compiler diagnostic as `file:line:col: error CODE: message (hint: ...)` on stderr while the
# document and the exit code stay as they were. In-process cases plus one run of the real CLI.
add_executable(scene_failure_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/scene_failure_tests.cpp
    # The shared folder loader for the `--project` CLI case (the units the CLI links).
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_load.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_failure.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp)
target_link_libraries(scene_failure_tests PRIVATE tessera_scene_preview)
target_link_libraries(scene_failure_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
target_include_directories(scene_failure_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(scene_failure_tests PRIVATE
    tessera_automation_scene
    tessera_behavior
    tessera_css_module
    tessera_forms
    tessera_ir_eval
    tessera_ir_ids
    tessera_layout
    tessera_lowering
    tessera_scene
    tessera_schema
    tessera_style
    tessera_text_edit)
if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
    target_compile_definitions(scene_failure_tests PRIVATE TESSERA_CLI_TESTS_NO_SUBPROCESS=1)
endif ()
add_dependencies(scene_failure_tests tessera_scene_preview_cli)
add_test(NAME scene_failure
    COMMAND scene_failure_tests $<TARGET_FILE:tessera_scene_preview_cli>
            ${CMAKE_CURRENT_BINARY_DIR}/scene_failure_tests-work)

# Conditional and repeated children in the preview (issue #389): a branch selected by the state the
# session's scope holds, a re-evaluation after a click changes that state, one subtree per list
# item, and the bounds that are reported rather than swallowed. Registered here rather than in
# tests/unit/CMakeLists.txt for the same reason `scene_frame` is: this lane does not edit the
# shared registry while other lanes work in it.
tessera_codegen_test(scene_dynamic_tests
    TEST scene_dynamic
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_dynamic_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# User component instances in the preview (issue #594): props, children splicing, per-instance
# state and nested instances. Registered beside `scene_dynamic`, which it shares fixtures with.
tessera_codegen_test(scene_component_tests
    TEST scene_component
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_component_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen
    DEFS TESSERA_REPO_ROOT="${PROJECT_SOURCE_DIR}")

# An expression `role` follows state in the preview (Item's `as`, FR6), split from
# scene_component_tests by size; same fixtures and link surface.
tessera_codegen_test(scene_role_tests
    TEST scene_role
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_role_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen
    DEFS TESSERA_REPO_ROOT="${PROJECT_SOURCE_DIR}")

# ADR-131: named and indexed slots and slot forwarding in the preview builder.
tessera_codegen_test(scene_slots_tests
    TEST scene_slots
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_slots_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# ADR-133: multi-root components in the preview builder.
tessera_codegen_test(scene_multi_root_tests
    TEST scene_multi_root
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_multi_root_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# Issue #1386: the Field family composes the multi-root FieldLabel and FieldStatus with unchanged
# trees (preview over the package sources).
tessera_codegen_test(library_field_parts_tests
    TEST library_field_parts
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/library_field_parts_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness ${_tessera_scene_test_libs}
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen
    DEFS TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")

# The default-locale catalog in the designer's in-memory path (#1105, #1120): preview text from
# the staged catalog and the key check in the diagnostics. Beside `scene_component`, whose
# fixtures and project plumbing it reuses.
tessera_codegen_test(scene_catalog_tests
    TEST scene_catalog
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_catalog_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_automation_scene tessera_codegen tessera_css_module tessera_forms tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_scene tessera_style
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# A store imported from another file in the whole-project diagnostics (#1121, #1113): the walk
# binds it before the importer's hooks are rewritten. Same plumbing as `scene_catalog`.
tessera_codegen_test(scene_store_import_tests
    TEST scene_store_import
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_store_import_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_automation_scene tessera_codegen tessera_css_module tessera_forms tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_scene tessera_style
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# Behaviors in the preview (ADR-064 item 7, spike #658; behavior-hooks-v1.md section 10): the
# session builds the same registry `Instance` the generated base does, attaches it to the node
# the hook's `ref` resolved to, and drives it with the session's own normalized input. Registered
# here rather than in tests/unit/CMakeLists.txt for the same reason `scene_dynamic` is.
tessera_codegen_test(scene_behavior_tests
    TEST scene_behavior
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_behavior_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_automation_scene tessera_behavior tessera_css_module tessera_forms tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_scene tessera_style
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# The pending UI in the preview (issue #657, pending-ui-v1.md sections 10 and 11): a TSX
# component with a suspending resource, previewed with the resource faked, shows the fallback,
# the content and the pending state. Compiled through the real front end by the #656 fixture.
tessera_codegen_test(scene_pending_tests
    TEST scene_pending
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_pending_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_automation_scene tessera_behavior tessera_css_module tessera_forms tessera_ir_eval tessera_ir_ids tessera_jsx_frontend tessera_layout tessera_lowering tessera_react_rules tessera_scene tessera_services_types tessera_style tessera_text_edit
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# The declarative <Overlay> in the preview (ADR-081): its content is mounted inline under a
# placeholder node. Compiled through the real front end by the #656 fixture's compile helper.
tessera_codegen_test(scene_overlay_tests
    TEST scene_overlay
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_overlay_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_automation_scene tessera_behavior tessera_css_module tessera_forms tessera_ir_eval tessera_ir_ids tessera_jsx_frontend tessera_layout tessera_lowering tessera_react_rules tessera_scene tessera_services_types tessera_style tessera_text_edit
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# The studio's foldable preview (issue #408): a simulated `FoldInfo` reaches the same metrics and
# safe-area path the app runs, a posture change is one layout pass, and the preview's SafeArea
# box equals a real `AppHost`'s for the same snapshot. Registered here rather than in
# tests/unit/CMakeLists.txt for the same reason `scene_frame` is.
tessera_codegen_test(scene_fold_tests
    TEST scene_fold
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_fold_tests.cpp
    LIBS tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_app tessera_automation_scene tessera_css_module tessera_forms tessera_hal_metrics tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_scene tessera_runtime tessera_scene tessera_style
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# The persistent canvas session (issue #388): pointer input into one evaluation, the
# `:hover`/`:active` path through the stylesheet engine, and the on-demand frame accounting.
# Registered here rather than in tests/unit/CMakeLists.txt for the same reason `scene_frame` is:
# this lane does not edit the shared registry while other lanes work in it.
#
# Two executables, split by responsibility (the sources share `scene_canvas_test_support.hpp`):
#   scene_canvas_session  the session's lifecycle + the frame contract (a static scene draws zero)
#   scene_canvas_pointer  the pointer path into the style engine + click synthesis
#   scene_canvas_pick     the picker overlay's query (issue #171): what is under a point, without
#                         changing the scene
#   scene_canvas_style    the style inspector's query (issue #171): computed style, matched rules
#                         with their provenance, and the box, for one node
#   scene_canvas_patch    the commit's edit list (issue #171): `source.patch` for one node and
#                         destination, with the base versions the host compares
#   scene_canvas_patch_session  the same through a real evaluation: the IR span round trip and
#                         the session's own `patch()`, which the fixture tests deliberately skip
#   scene_canvas_override the override layer (issue #536): validate, restyle, undo/redo, and the
#                         commit that makes `source.patch` reachable
#   scene_canvas_override_commit  the commit half of the same layer: token patch, round trip,
#                         mismatch, history rules and report JSON
#   scene_canvas_platform `platform.event` (issue #446): Back, Home, Power, relaunch and the
#                         environment events through the canvas session, and the same script
#                         through the scripted run
#   scene_canvas_text     typed text into a `TextInput` (issue #601): commit, caret keys, IME
#                         composition, selection with copy and cut, the controlled-field rule
#   scene_canvas_hotkey   the behavior callback route (#1178): a chord sent through `key()` runs
#                         `useHotkeys` `onTrigger` with the chord as its payload
#   scene_canvas_text_caret  the caret's painted rectangle (the IME window's place) and the
#                         pointer placing the caret and dragging a selection (issue #980)
#   scene_canvas_motion   the preview animates (issue #603): @keyframes and `:hover` transitions
#                         advance with the page's frame timestamps, idle is zero frames, reduced
#                         motion settles at once, state survives the animation's frames
#   scene_canvas_theme    the project's theme asset applied in the preview (issue #1182): a staged
#                         token resolves, an edit restyles in place, a bad asset keeps the last one
#   scene_canvas_animation_events  `onAnimationStart/End` in the preview (#1318): the motion
#                         driver's events bubble to a handler that runs with the payload record
#   scene_canvas_size_change  `onSizeChange` in the preview (issue #694): the callback fires on
#                         the first layout and after a viewport change, with the real box in its
#                         `SizeChangeEvent` payload
# The headless capture driver behind `tessera_preview` (see scene_capture.hpp): scripted
# clicks and timed captures over one session, on the null backend.
tessera_codegen_test(scene_capture_tests
    TEST scene_capture
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_capture_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_capture.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_load.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${_tessera_preview_text_sources}
    LIBS tessera_canvas_session tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_automation_scene tessera_behavior tessera_css_module tessera_forms tessera_gpu tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi tessera_rhi_null tessera_scene tessera_style tessera_frame tessera_runtime tessera_schema
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

foreach (_canvas_test IN ITEMS scene_canvas_session scene_canvas_pointer scene_canvas_pick
        scene_canvas_style scene_canvas_patch scene_canvas_patch_session scene_canvas_override
        scene_canvas_override_commit scene_canvas_platform scene_canvas_size_change
        scene_canvas_text scene_canvas_text_caret scene_canvas_motion scene_canvas_store
        scene_canvas_theme scene_canvas_hotkey scene_canvas_animation_events)
    add_executable(${_canvas_test}_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/${_canvas_test}_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources})
    target_link_libraries(${_canvas_test}_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    if (_canvas_test STREQUAL "scene_canvas_pointer" OR _canvas_test STREQUAL "scene_canvas_text"
            OR _canvas_test STREQUAL "scene_canvas_text_caret")
        # The key vocabulary the page sends (issue #388, focus) is pure over its arguments.
        target_sources(${_canvas_test}_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_support.cpp)
    endif ()
    target_link_libraries(${_canvas_test}_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(${_canvas_test}_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(${_canvas_test}_tests PRIVATE
        tessera_automation_scene
        tessera_behavior
        tessera_css_module
    tessera_forms
        tessera_gpu
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_paint
        tessera_rhi
        tessera_rhi_null
        tessera_scene
        tessera_style
        tessera_frame
        tessera_runtime)
    add_test(NAME ${_canvas_test} COMMAND ${_canvas_test}_tests)
endforeach ()

# A resize is a layout pass, not a re-run (issue #436): `@media` re-resolves for the new
# viewport, a size that crosses no breakpoint does not rebuild the cascade (the session's
# generation counter), the resize carries state/hover/focus, its frame equals a cold evaluation
# at the same size (snapshot digest), and a real `AppHost` resolves the same fixture the same
# way. Registered here rather than in tests/unit/CMakeLists.txt for the same reason
# `scene_frame` is: this lane does not edit the shared registry while other lanes work in it.
tessera_codegen_test(scene_viewport_tests
    TEST scene_viewport
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_viewport_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${_tessera_preview_text_sources}
    LIBS tessera_canvas_session tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_app tessera_automation_scene tessera_css_module tessera_forms tessera_gpu tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi tessera_rhi_null tessera_scene tessera_style tessera_frame tessera_runtime
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# `useReducedMotion()` in the preview (issue #1316): the canvas's hook, its own `@media` answer
# and a real `AppHost`'s context all follow one flag, and the CSS evaluator agrees with them.
tessera_codegen_test(reduced_motion_parity_tests
    TEST reduced_motion_parity
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/reduced_motion_parity_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${_tessera_preview_text_sources}
    LIBS tessera_canvas_session tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_app tessera_automation_scene tessera_css_module tessera_forms tessera_gpu tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi tessera_rhi_null tessera_scene tessera_style tessera_frame tessera_runtime
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# The canvas viewport limits (issue #690): the one clamp that keeps a typed size, a device
# profile's DPR or a raw `viewport.set` from asking the canvas for a backing store the device
# cannot create. Pure over three numbers, so it links no session, no device and no font: the
# page's half of the same rule is `scripts/ci/preview_viewport_limits.mjs`.
tessera_codegen_test(canvas_viewport_limit_tests
    TEST canvas_viewport_limit
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/canvas_viewport_limit_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_viewport_request.cpp
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/include)

# The debug overlay document (issue #433): the hinge band and the safe areas the previewed tree
# was laid out against. Pure over a `WindowMetrics`, so it links the HAL metric rules and nothing
# else - no device, no session, no font.
tessera_codegen_test(canvas_overlay_tests
    TEST canvas_overlay
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/canvas_overlay_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_overlay_report.cpp
    LIBS tessera_hal_metrics
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)

# ADR-074 in the preview: the simulated posture answers `@media (device-posture)` and the
# viewport-segment features through the host's `with_fold`, a document built at a posture has
# its rules on the first build, and a posture change re-resolves the running tree once per
# answer that flips.
tessera_codegen_test(scene_fold_media_tests
    TEST scene_fold_media
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_fold_media_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${_tessera_preview_text_sources}
    LIBS tessera_canvas_session tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_app tessera_automation_scene tessera_css_module tessera_forms tessera_gpu tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi tessera_rhi_null tessera_scene tessera_style tessera_frame tessera_runtime
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# ADR-074 `env()` in the preview: the simulated device answers the standard variables through the
# host's `window_environment`, and a change re-resolves the running tree only for a variable a
# sheet reads.
tessera_codegen_test(scene_environment_tests
    TEST scene_environment
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_environment_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${_tessera_preview_text_sources}
    LIBS tessera_canvas_session tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_app tessera_automation_scene tessera_css_module tessera_forms tessera_gpu tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi tessera_rhi_null tessera_scene tessera_style tessera_frame tessera_runtime
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)

# The skin's safe area reaching the engine's layout (issue #171's skins slice,
# `designer-studio-v1.md` sections 5.1 and 5.2): non-zero insets pad a `SafeArea`'s content by
# exactly what the skin declared, zero insets leave the frame unchanged, a skin change is one
# layout pass with no stale padding, the cutout rectangle reaches the metrics, and the ABI
# refuses a negative inset with `TESSERA_STUDIO_SKIN`. Registered here rather than in
# tests/unit/CMakeLists.txt for the same reason `scene_fold` is: this lane does not edit the
# shared registry while other lanes work in it.
tessera_codegen_test(scene_skin_geometry_tests
    TEST scene_skin_geometry
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/scene_skin_geometry_tests.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
            ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_safe_area.cpp
            ${_tessera_preview_text_sources}
    LIBS tessera_canvas_session tessera_scene_preview tessera_appfw_core tessera_message_format tessera_harness tessera_behavior tessera_automation_scene tessera_css_module tessera_forms tessera_gpu tessera_hal_metrics tessera_ir_eval tessera_text_edit tessera_ir_ids tessera_layout tessera_lowering tessera_paint tessera_rhi tessera_rhi_null tessera_scene tessera_style tessera_frame tessera_runtime
    INCLUDES ${PROJECT_SOURCE_DIR}/tools/codegen)
